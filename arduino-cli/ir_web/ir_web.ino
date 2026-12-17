// ESP32 红外空调控制 · TCL112AC
// 功能：AP 配网（IR-Setup）+ 网页控制 + 协议测试页 /debug
// 接线：GPIO4 -> 1kΩ -> SS8050(B)；SS8050 C -> 红外LED -> 100Ω -> 5V；E -> GND
// 配网：首次上电或长按 BOOT 5 秒进入热点 IR-Setup，手机连上后选 Wi-Fi 并输入密码

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRac.h>
#include <IRutils.h>
#include "secrets.h"
#include "pages.h"
#include "NodeCore.h"
#include <NodeCloud.h>

const uint16_t kIrLedPin = 4;
const uint16_t kRecvPin = 5;  // 红外接收头 OUT，自测/学习用
const uint16_t kCaptureBufferSize = 1024;
const uint8_t kTimeout = 50;  // ms
const uint8_t kLedPin = 2;    // 板载 LED
const uint8_t kBootPin = 0;   // BOOT 键，长按 5 秒清除配网
const char* kApSsid = "IR-Setup";
const char* kHostname = "ir";
const char* kGateHost = "gate.local";  // 门禁独立设备

IRac ac(kIrLedPin);
IRrecv irrecv(kRecvPin, kCaptureBufferSize, kTimeout);
Preferences prefs;
decode_results gLastIr;
bool gHasIr = false;
NodeCore core(kApSsid, kHostname, kLedPin, kBootPin);
WebServer& server = core.server();
NodeWifi& wifi = core.wifi();
NodeCloud cloud;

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

int runHb(const std::function<String(const char*)>& arg, String& out) {
  bool on = (arg("on") == "1");
  core.setHeartbeat(on);
  out = "{\"ok\":true,\"heartbeat\":";
  out += on ? "true" : "false";
  out += "}";
  logLine(String("心跳灯 ") + (on ? "开启" : "关闭"));
  return 200;
}

// /api/net：排查云端连接问题（DNS、解析结果、TCP 443、剩余内存）
void handleNet() {
  IPAddress d1 = WiFi.dnsIP(0);
  IPAddress d2 = WiFi.dnsIP(1);
  IPAddress ip;
  uint32_t t0 = millis();
  bool resolved = WiFi.hostByName(CLOUD_HOST, ip);
  uint32_t dnsMs = millis() - t0;

  WiFiClient tcp;
  t0 = millis();
  bool ok = resolved && tcp.connect(ip, CLOUD_PORT, 3000);
  uint32_t tcpMs = millis() - t0;
  if (ok) tcp.stop();

  String j = "{\"ok\":true,\"dns1\":\"" + d1.toString() + "\",\"dns2\":\"" + d2.toString() + "\"";
  j += ",\"resolved\":" + String(resolved ? "true" : "false");
  j += ",\"cloudip\":\"" + ip.toString() + "\"";
  j += ",\"dnsms\":" + String(dnsMs);
  j += ",\"tcp\":" + String(ok ? "true" : "false");
  j += ",\"tcpms\":" + String(tcpMs);
  j += ",\"heap\":" + String(ESP.getFreeHeap());
  j += "}";
  core.sendJson(200, j);
}

void handleHb() {
  String body;
  int code = runHb([&](const char* k) { return server.arg(k); }, body);
  core.sendJson(code, body);
}

// 本地 HTTP 和云端命令共用同一套动作逻辑
int runAc(const std::function<String(const char*)>& arg, String& out) {
  String a = arg("a");
  if (a.isEmpty()) {
    out = stateJson(false, "缺少动作参数");
    return 400;
  }

  // 协议默认 TCL112AC；/debug 页可临时指定其他协议
  decode_type_t proto = gProtocol;
  String p = arg("p");
  if (!p.isEmpty()) {
    decode_type_t t = strToDecodeType(p.c_str());
    if (t == decode_type_t::UNKNOWN) {
      out = stateJson(false, "未知协议");
      return 400;
    }
    if (!IRac::isProtocolSupported(t)) {
      out = stateJson(false, "该协议不支持发送");
      return 400;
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
    int t = arg("t").toInt();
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
    gFan = fanFromName(arg("f"));
  } else if (a == "swing") {
    gSwing = (arg("s") == "1");
  } else {
    out = stateJson(false, "未知动作");
    return 400;
  }

  int rep = arg("r").toInt();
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
  out = stateJson(true);
  return 200;
}

void handleAc() {
  String body;
  int code = runAc([&](const char* k) { return server.arg(k); }, body);
  core.sendJson(code, body);
}

// 云端下发：{"id":"..","ep":"ac|hb","q":"a=power"}
String onCloudCommand(const String& ep, const String& q, int& code) {
  auto arg = [&](const char* k) { return NodeCloud::arg(q, k); };
  String body;
  if (ep == "ac") {
    code = runAc(arg, body);
  } else if (ep == "hb") {
    code = runHb(arg, body);
  } else {
    code = 404;
    body = stateJson(false, "云端接口不存在");
  }
  return body;
}

// 轮询接收头，收到一帧就记下来
bool pollIr() {
  if (!irrecv.decode(&gLastIr)) return false;
  gHasIr = true;
  char buf[96];
  snprintf(buf, sizeof(buf), "收到 %s 0x%llX %dbit",
           typeToString(gLastIr.decode_type).c_str(),
           (unsigned long long)gLastIr.value, gLastIr.bits);
  logLine(buf);
  irrecv.resume();
  return true;
}

// /api/ir?wait=3000 最多等 3 秒；?clear=1 读完清掉标记
void handleIr() {
  // ?pin=1 只读接收脚实时电平，用于不接万用表时排查接线
  if (server.arg("pin") == "1") {
    String j = "{\"ok\":true,\"pin\":";
    j += String(kRecvPin);
    j += ",\"level\":";
    j += digitalRead(kRecvPin) ? "\"HIGH\"" : "\"LOW\"";
    j += "}";
    core.sendJson(200, j);
    return;
  }

  // ?raw=1 输出最近一帧的原始时序（微秒），前 64 段
  if (server.arg("raw") == "1") {
    String j = "{\"ok\":true,\"rawlen\":";
    j += String(gLastIr.rawlen);
    j += ",\"overflow\":";
    j += gLastIr.overflow ? "true" : "false";
    j += ",\"raw\":[";
    int n = gLastIr.rawlen;
    if (n > 64) n = 64;
    for (int i = 1; i < n; i++) {
      if (i > 1) j += ",";
      j += String((uint32_t)gLastIr.rawbuf[i] * 50);
    }
    j += "]}";
    core.sendJson(200, j);
    return;
  }

  uint32_t wait = server.arg("wait").toInt();
  if (wait > 8000) wait = 8000;
  uint32_t t0 = millis();
  while (wait && !gHasIr && millis() - t0 < wait) {
    pollIr();
    delay(2);
  }

  String j = "{\"ok\":true,\"received\":";
  if (!gHasIr) {
    j += "false,\"hint\":\"没有收到红外帧：检查接收头接线、LED 是否对准接收头、U 口是否在发射\"}";
  } else {
    char hex[24];
    snprintf(hex, sizeof(hex), "0x%llX", (unsigned long long)gLastIr.value);
    j += "true,\"protocol\":\"";
    j += typeToString(gLastIr.decode_type);
    j += "\",\"value\":\"";
    j += hex;
    j += "\",\"bits\":";
    j += String(gLastIr.bits);
    j += "}";
  }
  core.sendJson(200, j);
  if (server.arg("clear") == "1") gHasIr = false;
}

// /api/led?beacon=毫秒  持续输出 38kHz 载波，用来确认发射电路是不是真的在发光
void handleLed() {
  uint32_t ms = server.arg("beacon").toInt();
  if (ms > 8000) ms = 8000;
  IRsend tx(kIrLedPin);
  tx.begin();
  tx.enableIROut(38, 50);
  uint32_t t0 = millis();
  int total = 0, low = 0;
  while (millis() - t0 < ms) {
    tx.mark(20000);
    total++;
    if (digitalRead(kRecvPin) == LOW) low++;
  }
  tx.space(0);
  String j = "{\"ok\":true,\"beacon_ms\":";
  j += String(ms);
  j += ",\"samples\":";
  j += String(total);
  j += ",\"low_samples\":";
  j += String(low);
  j += "}";
  core.sendJson(200, j);
}

void registerRoutes() {
  server.on("/debug", handleDebug);
  server.on("/api/ac", handleAc);
  server.on("/api/state", handleState);
  server.on("/api/hb", handleHb);
  server.on("/api/net", handleNet);
  server.on("/api/ir", handleIr);
  server.on("/api/led", handleLed);
  server.on("/gate", handleGateRedirect);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== ESP32 空调控制 · TCL112AC ===");

  loadAcState();
  irrecv.enableIRIn();
  core.setLogger(logLine);
  core.setRootHandler([]() { core.sendPage(kPageIndex); });
#ifdef CLOUD_DNS1
  wifi.setDns(CLOUD_DNS1, CLOUD_DNS2);
#endif
  core.begin();

  registerRoutes();
  core.start();

#if CLOUD_ENABLED
  cloud.configure(CLOUD_HOST, CLOUD_PORT, "/remote/acws", "ac", CLOUD_TOKEN, CLOUD_IP);
  cloud.setStateProvider([]() { return stateJson(true); });
  cloud.setCommandHandler(onCloudCommand);
  cloud.setLogger(logLine);
  cloud.begin();
#endif

  Serial.println("网页服务已启动");
}

void loop() {
  core.loop();
  pollIr();
  cloud.loop(!wifi.isApMode() && WiFi.status() == WL_CONNECTED);

  if (!wifi.isApMode()) {
    // 日志推送到 Mac（可选）
    if (WiFi.status() == WL_CONNECTED && millis() - gLastLogTry > 10000) {
      gLastLogTry = millis();
      if (!gLogClient.connected()) gLogClient.connect(LOG_HOST, LOG_PORT, 1000);
      flushLog();
    }
  }
}
