// ESP32 红外空调控制 · TCL112AC
// 功能：AP 配网（IR-Setup）+ 网页控制 + 协议测试页 /debug
// 接线：GPIO4 -> 1kΩ -> SS8050(B)；SS8050 C -> 红外LED -> 100Ω -> 5V；E -> GND
// 配网：首次上电或长按 BOOT 5 秒进入热点 IR-Setup，手机连上后选 Wi-Fi 并输入密码

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRac.h>
#include <IRutils.h>
#include "secrets.h"
#include "pages.h"

const uint16_t kIrLedPin = 4;
const uint8_t kLedPin = 2;    // 板载 LED
const uint8_t kBootPin = 0;   // BOOT 键，长按 5 秒清除配网
const char* kApSsid = "IR-Setup";
const char* kHostname = "ir";

IRac ac(kIrLedPin);
WebServer server(80);
DNSServer dns;
Preferences prefs;

bool gApMode = false;
String gSsid;
String gPass;

bool gHeartbeat = true;
bool gLedState = false;
uint32_t gLastBeat = 0;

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

String jsonEsc(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') {
      o += '\\';
      o += c;
    } else if (c == '\n') {
      o += "\\n";
    } else if ((uint8_t)c < 0x20) {
      o += ' ';
    } else {
      o += c;
    }
  }
  return o;
}

void sendJson(int code, const String& body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json; charset=utf-8", body);
}

void sendPage(const char* page) {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html; charset=utf-8", page);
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
    s += ",\"error\":\"" + jsonEsc(err) + "\"}";
    return s;
  }
  IPAddress ip = gApMode ? WiFi.softAPIP() : WiFi.localIP();
  s += ",\"protocol\":\"" + String(typeToString(gProtocol)) + "\"";
  s += ",\"power\":" + String(gPower ? "true" : "false");
  s += ",\"degrees\":" + String(gDegrees);
  s += ",\"mode\":\"" + String(modeName(gMode)) + "\"";
  s += ",\"fan\":\"" + String(fanName(gFan)) + "\"";
  s += ",\"swing\":" + String(gSwing ? "true" : "false");
  s += ",\"apmode\":" + String(gApMode ? "true" : "false");
  s += ",\"ip\":\"" + ip.toString() + "\"";
  s += ",\"ssid\":\"" + jsonEsc(gSsid) + "\"";
  s += ",\"rssi\":" + String(gApMode ? 0 : WiFi.RSSI());
  s += ",\"uptime\":" + String(millis() / 1000);
  s += ",\"heartbeat\":" + String(gHeartbeat ? "true" : "false");
  s += "}";
  return s;
}

void handleRoot() {
  sendPage(gApMode ? kPageSetup : kPageIndex);
}

void handleDebug() {
  sendPage(kPageDebug);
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
      s += "\"" + jsonEsc(gLogs[idx]) + "\"";
    }
    s += "]}";
  }
  sendJson(200, s);
}

void handleHb() {
  gHeartbeat = (server.arg("on") == "1");
  if (!gHeartbeat) {
    gLedState = false;
    digitalWrite(kLedPin, LOW);
  }
  String j = "{\"ok\":true,\"heartbeat\":";
  j += gHeartbeat ? "true" : "false";
  j += "}";
  sendJson(200, j);
  logLine(String("心跳灯 ") + (gHeartbeat ? "开启" : "关闭"));
}

void handleAc() {
  String a = server.arg("a");
  if (a.isEmpty()) {
    sendJson(400, stateJson(false, "缺少动作参数"));
    return;
  }

  // 协议默认 TCL112AC；/debug 页可临时指定其他协议
  decode_type_t proto = gProtocol;
  String p = server.arg("p");
  if (!p.isEmpty()) {
    decode_type_t t = strToDecodeType(p.c_str());
    if (t == decode_type_t::UNKNOWN) {
      sendJson(400, stateJson(false, "未知协议"));
      return;
    }
    if (!IRac::isProtocolSupported(t)) {
      sendJson(400, stateJson(false, "该协议不支持发送"));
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
    sendJson(400, stateJson(false, "未知动作"));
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
  sendJson(200, stateJson(true));
}

void handleScan() {
  int n = WiFi.scanNetworks();
  String j = "{\"ok\":true,\"networks\":[";
  String seen[24];
  uint8_t seenCount = 0;
  bool first = true;
  for (int i = 0; i < n && seenCount < 24; i++) {
    String ssid = WiFi.SSID(i);
    ssid.trim();
    if (ssid.isEmpty()) continue;
    bool dup = false;
    for (uint8_t k = 0; k < seenCount; k++) {
      if (seen[k] == ssid) { dup = true; break; }
    }
    if (dup) continue;
    seen[seenCount++] = ssid;
    if (!first) j += ",";
    first = false;
    j += "{\"ssid\":\"" + jsonEsc(ssid) + "\"";
    j += ",\"rssi\":" + String(WiFi.RSSI(i));
    j += ",\"secure\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    j += "}";
  }
  WiFi.scanDelete();
  j += "]}";
  sendJson(200, j);
}

void handleSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();
  if (ssid.isEmpty()) {
    sendJson(400, "{\"ok\":false,\"error\":\"Wi-Fi 名称不能为空\"}");
    return;
  }
  if (ssid.length() > 32 || pass.length() > 64) {
    sendJson(400, "{\"ok\":false,\"error\":\"名称或密码过长\"}");
    return;
  }
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
  logLine("已保存 Wi-Fi: " + ssid + "，即将重启");
  sendJson(200, "{\"ok\":true}");
  delay(800);
  ESP.restart();
}

void handleNotFound() {
  if (gApMode) {
    // 强制门户：任意域名都跳回配网页
    server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
  } else {
    sendJson(404, "{\"ok\":false,\"error\":\"not found\"}");
  }
}

void loadCreds() {
  prefs.begin("wifi", true);
  gSsid = prefs.getString("ssid", "");
  gPass = prefs.getString("pass", "");
  prefs.end();
}

bool connectSta(uint32_t timeoutMs) {
  if (gSsid.isEmpty()) return false;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(kHostname);
  WiFi.setSleep(false);
  WiFi.begin(gSsid.c_str(), gPass.c_str());
  Serial.printf("连接 Wi-Fi: %s", gSsid.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(400);
    Serial.print(".");
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

void startAp() {
  gApMode = true;
  // AP_STA：保持热点同时可以扫描周边 Wi-Fi
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(kApSsid);  // 开放热点，方便首次配置
  dns.start(53, "*", WiFi.softAPIP());
  Serial.printf("配网热点: %s  地址: http://%s\n", kApSsid,
                WiFi.softAPIP().toString().c_str());
  logLine(String("进入配网模式，热点 ") + kApSsid);
}

void startSta() {
  gApMode = false;
  Serial.printf("Wi-Fi 已连接，IP: %s\n", WiFi.localIP().toString().c_str());
  logLine("Wi-Fi 已连接 " + WiFi.localIP().toString());
  if (MDNS.begin(kHostname)) Serial.println("mDNS: http://ir.local");
}

void registerRoutes() {
  server.on("/", handleRoot);
  server.on("/debug", handleDebug);
  server.on("/api/ac", handleAc);
  server.on("/api/state", handleState);
  server.on("/api/hb", handleHb);
  server.on("/scan", handleScan);
  server.on("/save", handleSave);
  server.onNotFound(handleNotFound);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== ESP32 空调控制 · TCL112AC ===");
  pinMode(kLedPin, OUTPUT);
  pinMode(kBootPin, INPUT_PULLUP);
  digitalWrite(kLedPin, LOW);

  loadCreds();
  loadAcState();
  bool connected = connectSta(20000);
  if (connected) {
    startSta();
  } else {
    logLine("Wi-Fi 连接失败，进入配网模式");
    startAp();
  }

  registerRoutes();
  server.begin();
  Serial.println("网页服务已启动");
}

void loop() {
  if (gApMode) dns.processNextRequest();
  server.handleClient();

  // BOOT 长按 5 秒：清除 Wi-Fi 配置并重启进入配网
  static uint32_t bootDown = 0;
  if (digitalRead(kBootPin) == LOW) {
    if (bootDown == 0) bootDown = millis();
    if (bootDown && millis() - bootDown > 5000) {
      Serial.println("BOOT 长按：清除 Wi-Fi 配置");
      prefs.begin("wifi", false);
      prefs.clear();
      prefs.end();
      delay(200);
      ESP.restart();
    }
  } else {
    bootDown = 0;
  }

  // 状态灯：配网模式快闪，正常模式按心跳慢闪
  uint32_t beatInterval = gApMode ? 200 : 500;
  if (gApMode || gHeartbeat) {
    if (millis() - gLastBeat >= beatInterval) {
      gLastBeat = millis();
      gLedState = !gLedState;
      digitalWrite(kLedPin, gLedState);
    }
  }

  if (!gApMode) {
    // 断线重连；持续 3 分钟连不上则重启（重启后仍失败会自动回到配网模式）
    static uint32_t lastCheck = 0;
    static uint32_t downSince = 0;
    if (millis() - lastCheck > 5000) {
      lastCheck = millis();
      if (WiFi.status() == WL_CONNECTED) {
        downSince = 0;
      } else if (downSince == 0) {
        downSince = millis();
        Serial.println("Wi-Fi 断开，重连中…");
        logLine("Wi-Fi 断开，重连中");
        WiFi.reconnect();
      } else if (millis() - downSince > 180000) {
        ESP.restart();
      }
    }

    // 日志推送到 Mac（可选）
    if (WiFi.status() == WL_CONNECTED && millis() - gLastLogTry > 10000) {
      gLastLogTry = millis();
      if (!gLogClient.connected()) gLogClient.connect(LOG_HOST, LOG_PORT, 1000);
      flushLog();
    }
  }
}
