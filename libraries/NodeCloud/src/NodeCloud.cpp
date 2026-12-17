#include "NodeCloud.h"

#include <esp_system.h>
#include <mbedtls/base64.h>

// 取 JSON 字符串字段：只处理转义引号/反斜杠/换行，够用即可
// 允许冒号后带空格（python json.dumps 默认输出 "t": "cmd"）
static String jsonStr(const String& src, const char* key) {
  String pat = String("\"") + key + "\"";
  int i = src.indexOf(pat);
  if (i < 0) return "";
  i += pat.length();
  while (i < (int)src.length() && src[i] != ':') i++;
  if (i >= (int)src.length()) return "";
  i++;
  while (i < (int)src.length() && (src[i] == ' ' || src[i] == '\t')) i++;
  if (i >= (int)src.length() || src[i] != '"') return "";
  i++;
  String out;
  while (i < (int)src.length()) {
    char c = src[i++];
    if (c == '\\' && i < (int)src.length()) {
      char e = src[i++];
      if (e == 'n') out += '\n';
      else if (e == 'r') out += '\r';
      else if (e == 't') out += '\t';
      else out += e;
    } else if (c == '"') {
      break;
    } else {
      out += c;
    }
  }
  return out;
}

void NodeCloud::configure(const char* host, uint16_t port, const char* path,
                          const char* device, const char* token,
                          const char* ip) {
  host_ = host ? host : "";
  ip_ = ip ? ip : "";
  port_ = port;
  path_ = path ? path : "/";
  device_ = device ? device : "";
  token_ = token ? token : "";
  enabled_ = host_.length() && token_.length();
}

void NodeCloud::log(const String& msg) {
  if (logger_) logger_(msg);
}

void NodeCloud::begin() {
  // 首次 loop 立即尝试连接
  lastTry_ = millis() - backoff_;
  if (!enabled_) {
    log("云端未配置，跳过连接");
  }
}

bool NodeCloud::connect() {
  client_.stop();

  bool ok;
  if (ip_.length()) {
    IPAddress addr;
    if (!addr.fromString(ip_)) {
      log("云端 IP 无效 " + ip_);
      return false;
    }
    ok = client_.connect(addr, port_, 8000);
  } else {
    ok = client_.connect(host_.c_str(), port_, 8000);
  }

  if (!ok) {
    char err[128] = {0};
    int code = client_.lastError(err, sizeof(err));
    log("云端连接失败 " + host_ + " (" + String(code) + ") " + String(err));
    return false;
  }

  uint8_t rnd[16];
  for (uint8_t i = 0; i < sizeof(rnd); i++) rnd[i] = (uint8_t)esp_random();
  unsigned char key[32];
  size_t keyLen = 0;
  if (mbedtls_base64_encode(key, sizeof(key), &keyLen, rnd, sizeof(rnd)) != 0) {
    client_.stop();
    return false;
  }
  key[keyLen] = 0;

  // 中继从查询参数取设备名，例如 /remote/acws?device=ac
  String reqPath = path_;
  if (device_.length()) {
    reqPath += (reqPath.indexOf('?') >= 0) ? "&" : "?";
    reqPath += "device=" + device_;
  }

  String req = "GET " + reqPath + " HTTP/1.1\r\n";
  req += "Host: " + host_ + "\r\n";
  req += "Upgrade: websocket\r\n";
  req += "Connection: Upgrade\r\n";
  req += "Sec-WebSocket-Key: " + String((char*)key) + "\r\n";
  req += "Sec-WebSocket-Version: 13\r\n";
  req += "X-Device-Token: " + token_ + "\r\n";
  req += "X-Device-Name: " + device_ + "\r\n";
  req += "User-Agent: esp32-nodecloud\r\n\r\n";
  client_.write((const uint8_t*)req.c_str(), req.length());

  uint32_t start = millis();
  String status;
  while (millis() - start < 8000) {
    if (client_.available()) {
      status = readLine(1500);
      if (status.length()) break;
    }
    if (!client_.connected()) break;
    delay(10);
  }
  if (!status.startsWith("HTTP/1.1 101")) {
    log("WS 握手失败: " + status);
    client_.stop();
    return false;
  }

  // 读完剩余响应头
  while (client_.connected() && millis() - start < 10000) {
    if (!client_.available()) {
      delay(5);
      continue;
    }
    String line = readLine(2000);
    if (line.isEmpty()) break;
  }

  connected_ = true;
  log("已连接云端 " + host_);
  return true;
}

String NodeCloud::readLine(uint32_t timeoutMs) {
  String line;
  uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    if (!client_.available()) {
      if (!client_.connected()) break;
      delay(1);
      continue;
    }
    uint8_t c = 0;
    if (client_.read(&c, 1) == 1) {
      line += (char)c;
      if (c == '\n') break;
      start = millis();  // 收到数据后重新计时
    }
  }
  line.trim();
  return line;
}

void NodeCloud::disconnect() {
  client_.stop();
  connected_ = false;
}

void NodeCloud::loop(bool wifiReady) {
  if (!enabled_) return;

  uint32_t now = millis();
  if (!connected_) {
    if (!wifiReady) return;
    if (now - lastTry_ < backoff_) return;
    lastTry_ = now;
    if (!connect()) {
      backoff_ *= 2;
      if (backoff_ > 60000) backoff_ = 60000;
      return;
    }
    backoff_ = 2000;
    lastPing_ = lastState_ = lastRx_ = millis();
    sendState();
    return;
  }

  if (client_.available() > 0 && !readFrame()) {
    disconnect();
    log("云端连接断开");
    return;
  }

  if (millis() - lastPing_ >= 25000) {
    lastPing_ = millis();
    static const uint8_t kEmpty = 0;
    sendFrame(0x9, &kEmpty, 0);
  }
  if (millis() - lastRx_ > 75000) {
    log("云端心跳超时，重连");
    disconnect();
    return;
  }
  if (millis() - lastState_ >= 30000) {
    lastState_ = millis();
    sendState();
  }
}

bool NodeCloud::readExact(uint8_t* buf, size_t len, uint32_t timeoutMs) {
  size_t got = 0;
  uint32_t start = millis();
  while (got < len) {
    if (client_.available()) {
      int n = client_.read(buf + got, len - got);
      if (n > 0) got += n;
    } else if (!client_.connected()) {
      return false;
    } else if (millis() - start > timeoutMs) {
      return false;
    } else {
      delay(1);
    }
  }
  return true;
}

bool NodeCloud::readFrame() {
  uint8_t h[2];
  if (!readExact(h, 2, 1500)) return false;

  uint8_t opcode = h[0] & 0x0F;
  bool masked = (h[1] & 0x80) != 0;
  uint64_t len = h[1] & 0x7F;

  if (len == 126) {
    uint8_t e[2];
    if (!readExact(e, 2, 1500)) return false;
    len = ((uint16_t)e[0] << 8) | e[1];
  } else if (len == 127) {
    return false;  // 服务端不会发超大帧，直接断开重连
  }
  if (len > kMaxPayload) return false;

  uint8_t mask[4] = {0, 0, 0, 0};
  if (masked && !readExact(mask, 4, 1500)) return false;

  uint8_t buf[kMaxPayload + 1];
  if (len && !readExact(buf, (size_t)len, 3000)) return false;
  if (masked) {
    for (size_t i = 0; i < (size_t)len; i++) buf[i] ^= mask[i & 3];
  }
  lastRx_ = millis();

  if (opcode == 0x8) return false;  // close
  if (opcode == 0x9) {              // ping -> pong
    sendFrame(0xA, buf, (size_t)len);
    return true;
  }
  if (opcode == 0xA) return true;   // pong
  if (opcode == 0x1) {              // 文本（aiohttp 不下发分片）
    buf[len] = 0;
    handleText(String((char*)buf));
  }
  return true;
}

bool NodeCloud::sendFrame(uint8_t opcode, const uint8_t* data, size_t len) {
  if (!connected_) return false;

  uint8_t hdr[8];
  size_t hlen;
  hdr[0] = 0x80 | opcode;
  if (len < 126) {
    hdr[1] = 0x80 | (uint8_t)len;
    hlen = 2;
  } else {
    hdr[1] = 0x80 | 126;
    hdr[2] = (len >> 8) & 0xFF;
    hdr[3] = len & 0xFF;
    hlen = 4;
  }

  uint8_t mask[4];
  for (uint8_t i = 0; i < 4; i++) mask[i] = (uint8_t)esp_random();
  memcpy(hdr + hlen, mask, 4);
  hlen += 4;

  if (client_.write(hdr, hlen) != hlen) return false;

  uint8_t buf[64];
  size_t off = 0;
  while (off < len) {
    size_t n = len - off;
    if (n > sizeof(buf)) n = sizeof(buf);
    for (size_t i = 0; i < n; i++) buf[i] = data[off + i] ^ mask[(off + i) & 3];
    if (client_.write(buf, n) != n) return false;
    off += n;
  }
  return true;
}

bool NodeCloud::sendText(const String& text) {
  return sendFrame(0x1, (const uint8_t*)text.c_str(), text.length());
}

void NodeCloud::sendState() {
  if (!connected_ || !stateProvider_) return;
  String st = stateProvider_();
  if (!st.length()) return;
  sendText("{\"t\":\"state\",\"state\":" + st + "}");
}

void NodeCloud::handleText(const String& text) {
  if (jsonStr(text, "t") != "cmd") return;
  String id = jsonStr(text, "id");
  String ep = jsonStr(text, "ep");
  String q = jsonStr(text, "q");

  int code = 200;
  String body = handler_ ? handler_(ep, q, code)
                         : "{\"ok\":false,\"error\":\"no handler\"}";
  if (!body.length()) body = "{\"ok\":false,\"error\":\"empty\"}";

  String msg = "{\"t\":\"ack\",\"id\":\"" + id + "\",\"code\":" + String(code) +
               ",\"body\":" + body + "}";
  sendText(msg);
  sendState();
}

String NodeCloud::arg(const String& query, const char* key) {
  String k(key);
  int i = 0;
  while (i < (int)query.length()) {
    int eq = query.indexOf('=', i);
    if (eq < 0) return "";
    if (query.substring(i, eq) == k) {
      int end = query.indexOf('&', eq + 1);
      if (end < 0) end = query.length();
      return query.substring(eq + 1, end);
    }
    int amp = query.indexOf('&', eq);
    if (amp < 0) return "";
    i = amp + 1;
  }
  return "";
}
