// NodeWifi · ESP32 Wi-Fi 配网与重连
// 优先 STA 连接 NVS 中保存的 Wi-Fi；失败或没有配置时开启 AP 强制门户
// 提供 /scan、/save 和通用配网页；mDNS 名称、热点名由项目传入
#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <IPAddress.h>
#include <functional>

class NodeWifi {
 public:
  NodeWifi(const char* apSsid, const char* hostname);

  void setLogger(std::function<void(const String&)> logger);
  void setDns(IPAddress dns1, IPAddress dns2);   // 覆盖 DHCP 下发的 DNS，缓解本地 DNS 污染

  void begin();                                  // 读取 NVS、连接 STA，失败则开 AP
  void loop();                                   // DNS、断线重连
  void registerRoutes(WebServer& server);        // /scan、/save、404

  bool isApMode() const { return apMode_; }
  String ip() const;
  String ssid() const { return ssid_; }
  int rssi() const;
  const char* setupPage() const;                 // 通用配网页
  void clearCredentials();

 private:
  void loadCreds();
  bool connectSta(uint32_t timeoutMs);
  void startAp();
  void startSta();
  void applyDns();
  void handleScan();
  void handleSave();
  void handleNotFound();
  void sendJson(int code, const String& body);
  void log(const String& msg);

  const char* apSsid_;
  const char* hostname_;
  WebServer* server_ = nullptr;
  DNSServer dns_;
  std::function<void(const String&)> logger_;

  bool apMode_ = false;
  String ssid_;
  String pass_;

  uint32_t lastCheck_ = 0;
  uint32_t downSince_ = 0;
  uint32_t lastDns_ = 0;
  IPAddress dns1_;
  IPAddress dns2_;
  bool hasDns_ = false;
};
