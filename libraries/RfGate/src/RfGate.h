// RfGate · ESP32 433/868MHz 射频学习回放门禁库
// 通过 RMT 采集原遥控器 OOK 波形，存 NVS，再用发射模块回放；同时支持继电器点动
// 不依赖任何具体项目，引脚、NVS 命名空间、继电器极性均可配置
#pragma once

#include <Arduino.h>
#include <functional>

class WebServer;

class RfGate {
 public:
  // rxPin: 接收模块 OUT；txPin: 发射模块 DATA；relayPin: 继电器 IN
  // relayActiveLow: true 表示低电平触发；nvsNamespace: 最多 15 字符
  RfGate(uint8_t rxPin = 34, uint8_t txPin = 25, uint8_t relayPin = 26,
         bool relayActiveLow = false, const char* nvsNamespace = "gate");

  void setLogger(std::function<void(const String&)> logger);

  void begin();
  void loop();

  // 注册 /gate 页面和 /api/gate 接口
  void registerRoutes(WebServer& server);

  // 供项目根路径复用门禁页面
  void sendPage(WebServer& server);

  String stateJson();

  // 本地 HTTP 与云端命令共用的动作入口；code 返回状态码，返回 JSON 响应体
  String executeAction(const String& action, const String& modeArg, int pulseArg,
                       int& code);

 private:
  static const uint16_t kMaxEdges = 512;
  static const uint16_t kMinEdges = 16;
  static const uint32_t kLearnTimeoutMs = 15000;
  static const uint16_t kDefaultPulseMs = 500;

  enum Mode : uint8_t { kModeRf = 0, kModeRelay = 1, kModeBoth = 2 };

  void loadConfig();
  void saveCode();
  void saveConfig();

  bool rfBegin();
  void drainRx();
  void armReceive();
  void stopReceive();
  bool buildFrame(void* items, size_t count);
  void pollLearning();

  bool replayFrame();
  void relayWrite(bool on);
  void startRelayPulse();
  bool openGate();

  void handleApi();
  void sendJson(int code, const String& body);
  void setLast(const String& msg);

  uint8_t rxPin_;
  uint8_t txPin_;
  uint8_t relayPin_;
  bool relayActiveLow_;
  const char* ns_;

  WebServer* server_ = nullptr;
  std::function<void(const String&)> logger_;

  bool rfReady_ = false;
  void* rxRing_ = nullptr;

  uint16_t dur_[kMaxEdges];
  uint8_t lvl_[kMaxEdges];
  uint16_t edgeCount_ = 0;

  uint16_t tmpDur_[kMaxEdges];
  uint8_t tmpLvl_[kMaxEdges];
  uint16_t tmpCount_ = 0;

  uint8_t mode_ = kModeRf;
  uint16_t pulseMs_ = kDefaultPulseMs;

  bool learning_ = false;
  uint32_t learnStart_ = 0;

  bool relayOn_ = false;
  uint32_t relayStart_ = 0;

  uint32_t openCount_ = 0;
  String last_ = "ready";
  uint32_t lastMs_ = 0;
};
