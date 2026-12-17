// NodeTls · 最小 TLS 客户端（mbedtls）
// 与 WiFiClientSecure 的区别：不调用 mbedtls_ssl_set_hostname，因此不发送 SNI。
// 用于部分网络按域名 SNI 重置 TLS 的场景；证书校验关闭，安全依赖上层 token。
#pragma once

#include <Arduino.h>
#include <WiFiClient.h>
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>

class NodeTls {
 public:
  ~NodeTls() { stop(); }

  bool connect(IPAddress ip, uint16_t port, uint32_t timeoutMs);
  bool connect(const char* host, uint16_t port, uint32_t timeoutMs);

  int read(uint8_t* buf, size_t len);
  size_t write(const uint8_t* buf, size_t len);
  int available();
  bool connected();
  void stop();
  void setTimeout(uint32_t ms) { timeoutMs_ = ms; }

  // 最近一次错误：返回错误码，并把可读信息写入 buf
  int lastError(char* buf, size_t len);
  int lastError() const { return lastError_; }

 private:
  static int bioSend(void* ctx, const unsigned char* buf, size_t len);
  static int bioRecv(void* ctx, unsigned char* buf, size_t len);
  bool handshake(uint32_t timeoutMs);
  void setError(int code, const char* text);

  WiFiClient tcp_;
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config conf_;
  mbedtls_entropy_context entropy_;
  mbedtls_ctr_drbg_context drbg_;
  bool inited_ = false;   // ssl_ / conf_ / entropy_ / drbg_ 已初始化
  bool ready_ = false;    // TLS 握手完成
  uint32_t timeoutMs_ = 3000;
  int lastError_ = 0;
  char errText_[96] = {0};
};
