// NodeCore · ESP32 设备外壳组件
// 组合 NodeWifi + WebServer，统一处理根页面、BOOT 长按清配网、状态灯和 JSON/页面响应
// 空调板和门禁板共用，避免每个固件重复写同一套样板代码
#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <functional>

#include "NodeWifi.h"

class NodeCore {
 public:
  NodeCore(const char* apSsid, const char* hostname, uint8_t ledPin = 2,
           uint8_t bootPin = 0);

  void setLogger(std::function<void(const String&)> logger);

  void begin();   // 初始化引脚和 Wi-Fi
  void start();   // 注册公共路由并启动 WebServer
  void loop();    // Wi-Fi、WebServer、BOOT、状态灯

  WebServer& server() { return server_; }
  NodeWifi& wifi() { return wifi_; }

  // STA 模式下访问 / 时调用；AP 模式下始终显示配网页
  void setRootHandler(std::function<void()> handler);

  void setHeartbeat(bool on);
  bool heartbeat() const { return heartbeat_; }

  void sendPage(const char* page);
  void sendJson(int code, const String& body);
  static String jsonEsc(const String& in);

 private:
  void handleRoot();
  void handleBoot();
  void updateLed();

  NodeWifi wifi_;
  WebServer server_;
  std::function<void(const String&)> logger_;
  std::function<void()> rootHandler_;

  uint8_t ledPin_;
  uint8_t bootPin_;
  bool heartbeat_ = true;
  uint32_t ledLast_ = 0;
  bool ledState_ = false;
  uint32_t bootDown_ = 0;
};
