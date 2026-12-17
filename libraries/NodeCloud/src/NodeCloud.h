// NodeCloud · ESP32 云端 WebSocket 客户端
// 板子主动连 wss://<host><path>，云端下发命令，板子回 ack 并上报状态
// TLS 由 NodeTls（raw mbedtls，不发 SNI）负责，不引入第三方库
#pragma once

#include <Arduino.h>
#include "NodeTls.h"
#include <functional>

class NodeCloud {
 public:
  // ep: 接口名（ac/gate/hb），q: 查询串，code: 返回状态码，返回值: JSON 响应体
  using CommandHandler = std::function<String(const String& ep, const String& q, int& code)>;
  using StateProvider = std::function<String()>;

  void configure(const char* host, uint16_t port, const char* path,
                 const char* device, const char* token,
                 const char* ip = nullptr);
  void setStateProvider(StateProvider provider) { stateProvider_ = provider; }
  void setCommandHandler(CommandHandler handler) { handler_ = handler; }
  void setLogger(std::function<void(const String&)> logger) { logger_ = logger; }

  void begin();
  void loop(bool wifiReady);

  bool connected() const { return connected_; }
  void sendState();  // 主动上报一次状态

  // 从 a=1&b=2 查询串中取值（值不做 URL 解码）
  static String arg(const String& query, const char* key);

 private:
  static const size_t kMaxPayload = 4096;

  bool connect();
  void disconnect();
  bool readFrame();
  bool readExact(uint8_t* buf, size_t len, uint32_t timeoutMs);
  bool sendFrame(uint8_t opcode, const uint8_t* data, size_t len);
  bool sendText(const String& text);
  void handleText(const String& text);
  String readLine(uint32_t timeoutMs);
  void log(const String& msg);

  String host_;
  String ip_;
  String path_;
  String device_;
  String token_;
  uint16_t port_ = 443;

  NodeTls client_;
  bool enabled_ = false;
  bool connected_ = false;
  uint32_t lastTry_ = 0;
  uint32_t backoff_ = 2000;
  uint32_t lastPing_ = 0;
  uint32_t lastRx_ = 0;
  uint32_t lastState_ = 0;

  StateProvider stateProvider_;
  CommandHandler handler_;
  std::function<void(const String&)> logger_;
};
