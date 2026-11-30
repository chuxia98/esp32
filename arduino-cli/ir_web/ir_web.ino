// ESP32 红外空调控制 · TCL112AC
// 功能：AP 配网（IR-Setup）+ 网页控制 + 协议测试页 /debug
// 接线：GPIO4 -> 1kΩ -> SS8050(B)；SS8050 C -> 红外LED -> 100Ω -> 5V；E -> GND
// 配网：首次上电或长按 BOOT 5 秒进入热点 IR-Setup，手机连上后选 Wi-Fi 并输入密码

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRac.h>
#include <IRutils.h>
#include "secrets.h"
#include "pages.h"
#include "NodeCore.h"

const uint16_t kIrLedPin = 4;
const uint8_t kLedPin = 2;    // 板载 LED
const uint8_t kBootPin = 0;   // BOOT 键，长按 5 秒清除配网
const char* kApSsid = "IR-Setup";
const char* kHostname = "ir";
const char* kGateHost = "gate.local";  // 门禁独立设备

IRac ac(kIrLedPin);
Preferences prefs;
NodeCore core(kApSsid, kHostname, kLedPin, kBootPin);
WebServer& server = core.server();
NodeWifi& wifi = core.wifi();

// 当前状态：TCL112AC 每次发送完整状态帧
decode_type_t gProtocol = decode_type_t::TCL112AC;
bool gPower = false;
int gDegrees = 24;
stdAc::opmode_t gMode = stdAc::opmode_t::kCool;
stdAc::fanspeed_t gFan = stdAc::fanspeed_t::kAuto;
bool gSwing = false;

// 开发模式：1 = 允许 /api/state?logs=1 回传设备日志；发布版改为 0
#define AC_DEV_BUILD 1

// 环形日志缓冲
const uint8_t kLogMax = 40;
String gLogs[kLogMax];
uint8_t gLogIdx = 0;
uint8_t gLogCount = 0;
uint32_t gLogTotal = 0;
uint32_t gLogSent = 0;
WiFiClient gLogClient;
uint32_t gLastLogTry = 0;

void flushLog() {
  if (!gLogClient.connected()) return;
  if (gLogTotal - gLogSent > gLogCount) gLogSent = gLogTotal - gLogCount;
  while (gLogSent < gLogTotal) {
    uint8_t idx = (gLogIdx + kLogMax - (gLogTotal - gLogSent)) % kLogMax;
    gLogClient.print(gLogs[idx]);
    gLogClient.print('\n');
    gLogSent++;
  }
}

void logLine(const String& msg) {
  String line = "[" + String(millis() / 1000) + "s] " + msg;
  gLogs[gLogIdx] = line;
  gLogIdx = (gLogIdx + 1) % kLogMax;
  if (gLogCount < kLogMax) gLogCount++;
  gLogTotal++;
  Serial.println(line);
  flushLog();
}

const char* modeName(stdAc::opmode_t m) {
  switch (m) {
    case stdAc::opmode_t::kCool: return "cool";
    case stdAc::opmode_t::kHeat: return "heat";
    case stdAc::opmode_t::kDry: return "dry";
    case stdAc::opmode_t::kFan: return "fan";
    case stdAc::opmode_t::kAuto: return "auto";
    default: return "?";
  }
}

const char* fanName(stdAc::fanspeed_t f) {
  switch (f) {
    case stdAc::fanspeed_t::kLow: return "low";
    case stdAc::fanspeed_t::kMedium: return "medium";
    case stdAc::fanspeed_t::kHigh: return "high";
    default: return "auto";
  }
}

stdAc::fanspeed_t fanFromName(const String& s) {
  if (s == "low") return stdAc::fanspeed_t::kLow;
  if (s == "medium") return stdAc::fanspeed_t::kMedium;
  if (s == "high") return stdAc::fanspeed_t::kHigh;
  return stdAc::fanspeed_t::kAuto;
}

// 记住上次的模式/温度/风速/摆风，重启后恢复
void loadAcState() {
  prefs.begin("ac", true);
  int deg = prefs.getInt("deg", 0);
  int mode = prefs.getInt("mode", -1);
  int fan = prefs.getInt("fan", -1);
  bool swing = prefs.getBool("swing", false);
  prefs.end();
  if (deg >= 16 && deg <= 30) gDegrees = deg;
  switch (mode) {
    case (int)stdAc::opmode_t::kCool: gMode = stdAc::opmode_t::kCool; break;
    case (int)stdAc::opmode_t::kHeat: gMode = stdAc::opmode_t::kHeat; break;
    case (int)stdAc::opmode_t::kDry: gMode = stdAc::opmode_t::kDry; break;
    case (int)stdAc::opmode_t::kFan: gMode = stdAc::opmode_t::kFan; break;
    case (int)stdAc::opmode_t::kAuto: gMode = stdAc::opmode_t::kAuto; break;
    default: break;
  }
  switch (fan) {
    case (int)stdAc::fanspeed_t::kLow: gFan = stdAc::fanspeed_t::kLow; break;
    case (int)stdAc::fanspeed_t::kMedium: gFan = stdAc::fanspeed_t::kMedium; break;
    case (int)stdAc::fanspeed_t::kHigh: gFan = stdAc::fanspeed_t::kHigh; break;
    case (int)stdAc::fanspeed_t::kAuto: gFan = stdAc::fanspeed_t::kAuto; break;
    default: break;
  }
  gSwing = swing;
}

void saveAcState() {
  prefs.begin("ac", false);
  prefs.putInt("deg", gDegrees);
  prefs.putInt("mode", (int)gMode);
  prefs.putInt("fan", (int)gFan);
  prefs.putBool("swing", gSwing ? 1 : 0);
  prefs.end();
}

void sendAc() {
  ac.next.protocol = gProtocol;
  ac.next.power = gPower;
  ac.next.mode = gMode;
  ac.next.degrees = gDegrees;
  ac.next.fanspeed = gFan;
  ac.next.swingv = gSwing ? stdAc::swingv_t::kAuto : stdAc::swingv_t::kOff;
  ac.next.swingh = stdAc::swingh_t::kOff;
  ac.next.quiet = false;
  ac.next.turbo = false;
  ac.next.econo = false;
  ac.next.light = false;
  ac.next.filter = false;
  ac.next.clean = false;
  ac.next.beep = false;
  ac.next.sleep = -1;
  ac.next.clock = -1;
  ac.sendAc();
}

String stateJson(bool ok, const String& err = "") {
  String s = "{\"ok\":";
  s += ok ? "true" : "false";
  if (!ok) {
    s += ",\"error\":\"" + NodeCore::jsonEsc(err) + "\"}";
    return s;
  }
  s += ",\"protocol\":\"" + String(typeToString(gProtocol)) + "\"";
  s += ",\"power\":" + String(gPower ? "true" : "false");
  s += ",\"degrees\":" + String(gDegrees);
  s += ",\"mode\":\"" + String(modeName(gMode)) + "\"";
  s += ",\"fan\":\"" + String(fanName(gFan)) + "\"";
  s += ",\"swing\":" + String(gSwing ? "true" : "false");
  s += ",\"apmode\":" + String(wifi.isApMode() ? "true" : "false");
  s += ",\"ip\":\"" + wifi.ip() + "\"";
  s += ",\"ssid\":\"" + NodeCore::jsonEsc(wifi.ssid()) + "\"";
  s += ",\"rssi\":" + String(wifi.rssi());
  s += ",\"uptime\":" + String(millis() / 1000);
  s += ",\"heartbeat\":" + String(core.heartbeat() ? "true" : "false");
  s += "}";
  return s;
}

// 空调板上访问 /gate 时跳到独立门禁设备；Mac 页面的 /gate 由 serve.py 本地提供
void handleGateRedirect() {
  String url = String("http://") + kGateHost + "/gate";
  server.sendHeader("Location", url, true);
  server.send(302, "text/plain", "");
}

void handleDebug() {
  core.sendPage(kPageDebug);
}

void handleState() {
  String s = stateJson(true);
  // 日志只在开发版 + 显式请求 ?logs=1 时回传（/debug 页用），控制页轮询不带
  if (AC_DEV_BUILD && server.arg("logs") == "1") {
    s.remove(s.length() - 1);
    s += ",\"logs\":[";
    for (uint8_t i = 0; i < gLogCount; i++) {
      uint8_t idx = (gLogIdx + kLogMax - gLogCount + i) % kLogMax;
      if (i) s += ",";
      s += "\"" + NodeCore::jsonEsc(gLogs[idx]) + "\"";
    }
    s += "]}";
  }
  core.sendJson(200, s);
}

void handleHb() {
  bool on = (server.arg("on") == "1");
  core.setHeartbeat(on);
  String j = "{\"ok\":true,\"heartbeat\":";
  j += on ? "true" : "false";
  j += "}";
  core.sendJson(200, j);
  logLine(String("心跳灯 ") + (on ? "开启" : "关闭"));
}

void handleAc() {
  String a = server.arg("a");
  if (a.isEmpty()) {
    core.sendJson(400, stateJson(false, "缺少动作参数"));
    return;
  }

  // 协议默认 TCL112AC；/debug 页可临时指定其他协议
  decode_type_t proto = gProtocol;
  String p = server.arg("p");
  if (!p.isEmpty()) {
    decode_type_t t = strToDecodeType(p.c_str());
    if (t == decode_type_t::UNKNOWN) {
      core.sendJson(400, stateJson(false, "未知协议"));
      return;
    }
    if (!IRac::isProtocolSupported(t)) {
      core.sendJson(400, stateJson(false, "该协议不支持发送"));
      return;
    }
    proto = t;
  }
  gProtocol = proto;

  bool remember = true;
  if (a == "power") {
    gPower = !gPower;
    remember = false;
  } else if (a == "on") {
    gPower = true;
    remember = false;
  } else if (a == "off") {
    gPower = false;
    remember = false;
  } else if (a == "temp_up") {
    if (gDegrees < 30) gDegrees++;
    gPower = true;
  } else if (a == "temp_down") {
    if (gDegrees > 16) gDegrees--;
    gPower = true;
  } else if (a == "temp") {
    int t = server.arg("t").toInt();
    if (t >= 16 && t <= 30) gDegrees = t;
    gPower = true;
  } else if (a == "cool") {
    gMode = stdAc::opmode_t::kCool;
    gPower = true;
  } else if (a == "heat") {
    gMode = stdAc::opmode_t::kHeat;
    gPower = true;
  } else if (a == "dry") {
    gMode = stdAc::opmode_t::kDry;
    gPower = true;
  } else if (a == "fan") {
    gMode = stdAc::opmode_t::kFan;
    gPower = true;
  } else if (a == "fan_speed") {
    gFan = fanFromName(server.arg("f"));
  } else if (a == "swing") {
    gSwing = (server.arg("s") == "1");
  } else {
    core.sendJson(400, stateJson(false, "未知动作"));
    return;
  }

  int rep = server.arg("r").toInt();
  if (rep < 1) rep = 1;
  if (rep > 3) rep = 3;
  for (int i = 0; i < rep; i++) {
    sendAc();
    if (i + 1 < rep) delay(120);
  }
  if (remember) saveAcState();

  char buf[150];
  snprintf(buf, sizeof(buf), "发送 %s | %s | power=%d temp=%d mode=%s fan=%s swing=%d x%d",
           typeToString(gProtocol).c_str(), a.c_str(), gPower, gDegrees,
           modeName(gMode), fanName(gFan), gSwing, rep);
  logLine(buf);
  core.sendJson(200, stateJson(true));
}

void registerRoutes() {
  server.on("/debug", handleDebug);
  server.on("/api/ac", handleAc);
  server.on("/api/state", handleState);
  server.on("/api/hb", handleHb);
  server.on("/gate", handleGateRedirect);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== ESP32 空调控制 · TCL112AC ===");

  loadAcState();
  core.setLogger(logLine);
  core.setRootHandler([]() { core.sendPage(kPageIndex); });
  core.begin();

  registerRoutes();
  core.start();
  Serial.println("网页服务已启动");
}

void loop() {
  core.loop();

  if (!wifi.isApMode()) {
    // 日志推送到 Mac（可选）
    if (WiFi.status() == WL_CONNECTED && millis() - gLastLogTry > 10000) {
      gLastLogTry = millis();
      if (!gLogClient.connected()) gLogClient.connect(LOG_HOST, LOG_PORT, 1000);
      flushLog();
    }
  }
}
