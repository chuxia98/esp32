#include "NodeWifi.h"
#include "NodeWifiPage.h"

#include <Preferences.h>
#include <ESPmDNS.h>
#include <esp_netif.h>

static String jsonEsc(const String& in) {
  String o;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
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

NodeWifi::NodeWifi(const char* apSsid, const char* hostname)
    : apSsid_(apSsid), hostname_(hostname) {}

void NodeWifi::setLogger(std::function<void(const String&)> logger) {
  logger_ = logger;
}

void NodeWifi::setDns(IPAddress dns1, IPAddress dns2) {
  dns1_ = dns1;
  dns2_ = dns2;
  hasDns_ = ((uint32_t)dns1_) != 0;
}

void NodeWifi::applyDns() {
  if (!hasDns_) return;
  esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!netif) return;

  esp_netif_dns_info_t info = {};
  info.ip.type = ESP_IPADDR_TYPE_V4;
  info.ip.u_addr.ip4.addr = (uint32_t)dns1_;
  esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &info);
  if (((uint32_t)dns2_) != 0) {
    info.ip.u_addr.ip4.addr = (uint32_t)dns2_;
    esp_netif_set_dns_info(netif, ESP_NETIF_DNS_BACKUP, &info);
  }
  lastDns_ = millis();
}

void NodeWifi::log(const String& msg) {
  if (logger_) {
    logger_(msg);
  } else {
    Serial.println(msg);
  }
}

void NodeWifi::sendJson(int code, const String& body) {
  server_->sendHeader("Access-Control-Allow-Origin", "*");
  server_->sendHeader("Cache-Control", "no-store");
  server_->send(code, "application/json; charset=utf-8", body);
}

// ---- 启动 ----

void NodeWifi::loadCreds() {
  Preferences prefs;
  prefs.begin("wifi", true);
  ssid_ = prefs.getString("ssid", "");
  pass_ = prefs.getString("pass", "");
  prefs.end();
}

bool NodeWifi::connectSta(uint32_t timeoutMs) {
  if (ssid_.isEmpty()) {
    log("未保存 Wi-Fi 配置");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostname_);
  WiFi.setSleep(false);
  WiFi.begin(ssid_.c_str(), pass_.c_str());
  log("连接 Wi-Fi: " + ssid_);

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(400);
  }
  if (WiFi.status() == WL_CONNECTED) return true;
  log("Wi-Fi 连接失败");
  return false;
}

void NodeWifi::startAp() {
  apMode_ = true;
  // AP_STA：保持热点同时可以扫描周边 Wi-Fi
  WiFi.mode(WIFI_AP_STA);
  // 停止用旧凭据无限重连：STA 一直处于 connecting 时扫描会返回空
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  WiFi.softAP(apSsid_);  // 开放热点，方便首次配置
  dns_.start(53, "*", WiFi.softAPIP());
  Serial.printf("配网热点: %s  地址: http://%s\n", apSsid_,
                WiFi.softAPIP().toString().c_str());
  log(String("进入配网模式，热点 ") + apSsid_);
}

void NodeWifi::startSta() {
  apMode_ = false;
  Serial.printf("Wi-Fi 已连接，IP: %s\n", WiFi.localIP().toString().c_str());
  log("Wi-Fi 已连接 " + WiFi.localIP().toString());
  applyDns();
  if (MDNS.begin(hostname_)) {
    Serial.printf("mDNS: http://%s.local\n", hostname_);
  }
}

void NodeWifi::begin() {
  loadCreds();
  if (connectSta(20000)) {
    startSta();
  } else {
    startAp();
  }
}

void NodeWifi::loop() {
  if (apMode_) {
    dns_.processNextRequest();
    return;
  }

  if (millis() - lastCheck_ > 5000) {
    lastCheck_ = millis();
    if (WiFi.status() == WL_CONNECTED) {
      downSince_ = 0;
      // DHCP 续约可能覆盖 DNS，定期重新写入
      if (hasDns_ && millis() - lastDns_ > 10000) applyDns();
    } else if (downSince_ == 0) {
      downSince_ = millis();
      Serial.println("Wi-Fi 断开，重连中…");
      log("Wi-Fi 断开，重连中");
      WiFi.reconnect();
    } else if (millis() - downSince_ > 180000) {
      ESP.restart();
    }
  }
}

// ---- 查询 ----

String NodeWifi::ip() const {
  return apMode_ ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}

int NodeWifi::rssi() const {
  return apMode_ ? 0 : WiFi.RSSI();
}

const char* NodeWifi::setupPage() const {
  return kNodeSetupPage;
}

void NodeWifi::clearCredentials() {
  Preferences prefs;
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
}

// ---- HTTP ----

void NodeWifi::handleScan() {
  int n = WiFi.scanNetworks(false, true);
  log("扫描到 " + String(n) + " 个 Wi-Fi");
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

void NodeWifi::handleSave() {
  String ssid = server_->arg("ssid");
  String pass = server_->arg("pass");
  ssid.trim();
  if (ssid.isEmpty()) {
    sendJson(400, "{\"ok\":false,\"error\":\"Wi-Fi 名称不能为空\"}");
    return;
  }
  if (ssid.length() > 32 || pass.length() > 64) {
    sendJson(400, "{\"ok\":false,\"error\":\"名称或密码过长\"}");
    return;
  }
  // 先用新凭据实际连接一次，成功后才写入 NVS，避免密码错误把配置覆盖掉
  log("验证 Wi-Fi: " + ssid);
  WiFi.disconnect(false, false);  // 只断开 STA，保留配网热点
  delay(100);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    log("Wi-Fi 验证失败: " + ssid);
    sendJson(400, "{\"ok\":false,\"error\":\"连接失败，请检查密码是否正确（仅支持 2.4GHz）\"}");
    return;
  }

  Preferences prefs;
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();

  log("已保存 Wi-Fi: " + ssid + "，即将重启");
  sendJson(200, "{\"ok\":true}");
  delay(800);
  ESP.restart();
}

void NodeWifi::handleNotFound() {
  if (apMode_) {
    // 强制门户：任意域名都跳回配网页
    server_->sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    server_->send(302, "text/plain", "");
  } else {
    sendJson(404, "{\"ok\":false,\"error\":\"not found\"}");
  }
}

void NodeWifi::registerRoutes(WebServer& server) {
  server_ = &server;
  server.on("/scan", [this]() { handleScan(); });
  server.on("/save", [this]() { handleSave(); });
  server.onNotFound([this]() { handleNotFound(); });
}
