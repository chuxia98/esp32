#include "NodeTls.h"

#include <WiFi.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>

int NodeTls::bioSend(void* ctx, const unsigned char* buf, size_t len) {
  NodeTls* self = (NodeTls*)ctx;
  if (!self->tcp_.connected()) return MBEDTLS_ERR_NET_CONN_RESET;
  int n = self->tcp_.write(buf, len);
  if (n <= 0) return MBEDTLS_ERR_NET_SEND_FAILED;
  return n;
}

int NodeTls::bioRecv(void* ctx, unsigned char* buf, size_t len) {
  NodeTls* self = (NodeTls*)ctx;
  int avail = self->tcp_.available();
  if (avail > 0) {
    size_t ask = (size_t)avail < len ? (size_t)avail : len;
    int n = self->tcp_.read(buf, ask);
    if (n > 0) return n;
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  if (!self->tcp_.connected()) return MBEDTLS_ERR_NET_CONN_RESET;
  return MBEDTLS_ERR_SSL_WANT_READ;
}

void NodeTls::setError(int code, const char* text) {
  lastError_ = code;
  if (code != 0 && code != -1) {
    char mbed[80] = {0};
    mbedtls_strerror(code, mbed, sizeof(mbed));
    if (mbed[0]) {
      snprintf(errText_, sizeof(errText_), "%s: %s", text, mbed);
      return;
    }
  }
  if (code == -1) snprintf(errText_, sizeof(errText_), "%s", text);
  else snprintf(errText_, sizeof(errText_), "%s (%d)", text, code);
}

int NodeTls::lastError(char* buf, size_t len) {
  if (buf && len) {
    strncpy(buf, errText_, len - 1);
    buf[len - 1] = 0;
  }
  return lastError_;
}

bool NodeTls::handshake(uint32_t timeoutMs) {
  mbedtls_ssl_init(&ssl_);
  mbedtls_ssl_config_init(&conf_);
  mbedtls_entropy_init(&entropy_);
  mbedtls_ctr_drbg_init(&drbg_);
  inited_ = true;

  static const unsigned char kPers[] = "esp32-nodetls";
  int ret = mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_,
                                  kPers, sizeof(kPers) - 1);
  if (ret != 0) {
    setError(ret, "drbg seed failed");
    return false;
  }

  ret = mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT);
  if (ret != 0) {
    setError(ret, "config defaults failed");
    return false;
  }

  // 不校验证书链：链路靠 X-Device-Token 鉴权，也省 Flash
  mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_NONE);
  mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
  // 故意不调用 mbedtls_ssl_set_hostname：不发送 SNI，避开按域名重置

  ret = mbedtls_ssl_setup(&ssl_, &conf_);
  if (ret != 0) {
    setError(ret, "ssl setup failed");
    return false;
  }
  mbedtls_ssl_set_bio(&ssl_, this, bioSend, bioRecv, nullptr);

  uint32_t start = millis();
  while (true) {
    ret = mbedtls_ssl_handshake(&ssl_);
    if (ret == 0) break;
    if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
      setError(ret, "handshake failed");
      return false;
    }
    if (millis() - start > timeoutMs) {
      setError(ret, "handshake timeout");
      return false;
    }
    delay(5);
  }

  ready_ = true;
  return true;
}

bool NodeTls::connect(IPAddress ip, uint16_t port, uint32_t timeoutMs) {
  stop();
  lastError_ = 0;
  errText_[0] = 0;
  setTimeout(timeoutMs);

  if (!tcp_.connect(ip, port, timeoutMs)) {
    setError(-1, "tcp connect failed");
    return false;
  }
  tcp_.setNoDelay(true);

  if (!handshake(timeoutMs)) {
    stop();
    return false;
  }
  return true;
}

bool NodeTls::connect(const char* host, uint16_t port, uint32_t timeoutMs) {
  IPAddress ip;
  if (!host || !WiFi.hostByName(host, ip)) {
    setError(-1, "dns resolve failed");
    return false;
  }
  return connect(ip, port, timeoutMs);
}

int NodeTls::read(uint8_t* buf, size_t len) {
  if (!ready_ || !len) return 0;
  int ret = mbedtls_ssl_read(&ssl_, buf, len);
  if (ret > 0) return ret;
  if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
  if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0) {
    stop();
    return 0;
  }
  setError(ret, "read failed");
  stop();
  return 0;
}

size_t NodeTls::write(const uint8_t* buf, size_t len) {
  if (!ready_) return 0;
  size_t off = 0;
  uint32_t start = millis();
  while (off < len) {
    int ret = mbedtls_ssl_write(&ssl_, buf + off, len - off);
    if (ret > 0) {
      off += ret;
      continue;
    }
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
      if (millis() - start > timeoutMs_) {
        setError(ret, "write timeout");
        stop();
        break;
      }
      delay(1);
      continue;
    }
    setError(ret, "write failed");
    stop();
    break;
  }
  return off;
}

int NodeTls::available() {
  if (!ready_) return 0;
  size_t buffered = mbedtls_ssl_get_bytes_avail(&ssl_);
  if (buffered > 0) return (int)buffered;
  return tcp_.available();
}

bool NodeTls::connected() {
  return ready_ && tcp_.connected();
}

void NodeTls::stop() {
  if (inited_) {
    if (ready_) mbedtls_ssl_close_notify(&ssl_);
    mbedtls_ssl_free(&ssl_);
    mbedtls_ssl_config_free(&conf_);
    mbedtls_ctr_drbg_free(&drbg_);
    mbedtls_entropy_free(&entropy_);
  }
  inited_ = false;
  ready_ = false;
  tcp_.stop();
}
