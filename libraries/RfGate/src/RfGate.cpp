#include "RfGate.h"
#include "RfGatePage.h"

#include <WebServer.h>
#include <Preferences.h>
#include <driver/rmt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/ringbuf.h>

// RMT 通道：0/1 通常被红外等占用，这里用 4/5
static const rmt_channel_t kRxChannel = RMT_CHANNEL_4;
static const rmt_channel_t kTxChannel = RMT_CHANNEL_5;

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

RfGate::RfGate(uint8_t rxPin, uint8_t txPin, uint8_t relayPin,
               bool relayActiveLow, const char* nvsNamespace)
    : rxPin_(rxPin),
      txPin_(txPin),
      relayPin_(relayPin),
      relayActiveLow_(relayActiveLow),
      ns_(nvsNamespace) {}

void RfGate::setLogger(std::function<void(const String&)> logger) {
  logger_ = logger;
}

void RfGate::setLast(const String& msg) {
  last_ = msg;
  lastMs_ = millis();
  if (logger_) {
    logger_(msg);
  } else {
    Serial.printf("[RfGate] %s\n", msg.c_str());
  }
}

static const char* modeName(uint8_t m) {
  switch (m) {
    case 1: return "relay";
    case 2: return "both";
    default: return "rf";
  }
}

static bool modeFromName(const String& s, uint8_t& out) {
  if (s == "rf") { out = 0; return true; }
  if (s == "relay") { out = 1; return true; }
  if (s == "both") { out = 2; return true; }
  return false;
}

// ---- NVS ----

void RfGate::loadConfig() {
  Preferences prefs;
  prefs.begin(ns_, false);
  uint8_t m = prefs.getUChar("mode", 0);
  mode_ = (m <= 2) ? m : 0;
  pulseMs_ = prefs.getUShort("pulse", kDefaultPulseMs);
  if (pulseMs_ < 100 || pulseMs_ > 5000) pulseMs_ = kDefaultPulseMs;

  uint16_t n = prefs.getUShort("n", 0);
  if (n >= kMinEdges && n <= kMaxEdges) {
    size_t rd = prefs.getBytes("durs", dur_, n * sizeof(uint16_t));
    size_t rl = prefs.getBytes("lvls", lvl_, n);
    if (rd == n * sizeof(uint16_t) && rl == n) edgeCount_ = n;
  }
  prefs.end();
}

void RfGate::saveCode() {
  Preferences prefs;
  prefs.begin(ns_, false);
  prefs.putUShort("n", edgeCount_);
  if (edgeCount_) {
    prefs.putBytes("durs", dur_, edgeCount_ * sizeof(uint16_t));
    prefs.putBytes("lvls", lvl_, edgeCount_);
  }
  prefs.end();
}

void RfGate::saveConfig() {
  Preferences prefs;
  prefs.begin(ns_, false);
  prefs.putUChar("mode", mode_);
  prefs.putUShort("pulse", pulseMs_);
  prefs.end();
}

// ---- RMT ----

void RfGate::drainRx() {
  if (!rxRing_) return;
  size_t len = 0;
  void* p = nullptr;
  while ((p = xRingbufferReceive((RingbufHandle_t)rxRing_, &len, 0)) != nullptr) {
    vRingbufferReturnItem((RingbufHandle_t)rxRing_, p);
  }
}

void RfGate::armReceive() {
  if (!rfReady_) return;
  rmt_rx_start(kRxChannel, true);
}

void RfGate::stopReceive() {
  if (!rfReady_) return;
  rmt_rx_stop(kRxChannel);
  drainRx();
}

bool RfGate::rfBegin() {
  rmt_config_t rx = RMT_DEFAULT_CONFIG_RX((gpio_num_t)rxPin_, kRxChannel);
  rx.mem_block_num = 4;  // 4 x 64 item = 最多 512 个边沿
  rx.rx_config.filter_en = true;
  rx.rx_config.filter_ticks_thresh = 50;  // 滤掉 <50us 的毛刺
  rx.rx_config.idle_threshold = 8000;     // 8ms 无跳变视为一帧结束
  if (rmt_config(&rx) != ESP_OK) return false;
  if (rmt_driver_install(kRxChannel, 4096, 0) != ESP_OK) return false;
  RingbufHandle_t rb = nullptr;
  if (rmt_get_ringbuf_handle(kRxChannel, &rb) != ESP_OK) return false;
  rxRing_ = rb;

  rmt_config_t tx = RMT_DEFAULT_CONFIG_TX((gpio_num_t)txPin_, kTxChannel);
  tx.tx_config.carrier_en = false;  // OOK：直接高低电平，不加 38kHz 载波
  tx.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
  if (rmt_config(&tx) != ESP_OK) return false;
  if (rmt_driver_install(kTxChannel, 0, 0) != ESP_OK) return false;
  return true;
}

bool RfGate::buildFrame(void* items, size_t count) {
  rmt_item32_t* it = (rmt_item32_t*)items;
  uint16_t cnt = 0;
  uint32_t total = 0;
  for (size_t i = 0; i < count; i++) {
    if (it[i].duration0 > 0) {
      if (cnt >= kMaxEdges) return false;
      tmpDur_[cnt] = (uint16_t)it[i].duration0;
      tmpLvl_[cnt] = (uint8_t)it[i].level0;
      total += it[i].duration0;
      cnt++;
    }
    if (it[i].duration1 > 0) {
      if (cnt >= kMaxEdges) return false;
      tmpDur_[cnt] = (uint16_t)it[i].duration1;
      tmpLvl_[cnt] = (uint8_t)it[i].level1;
      total += it[i].duration1;
      cnt++;
    }
  }
  if (cnt < kMinEdges) return false;
  if (total < 2000 || total > 200000) return false;
  tmpCount_ = cnt;
  return true;
}

void RfGate::pollLearning() {
  if (!learning_) return;
  if (millis() - learnStart_ > kLearnTimeoutMs) {
    learning_ = false;
    stopReceive();
    setLast("learn timeout");
    return;
  }
  if (!rxRing_) return;

  size_t len = 0;
  void* p = xRingbufferReceive((RingbufHandle_t)rxRing_, &len, 0);
  if (p == nullptr) return;

  bool ok = buildFrame(p, len / sizeof(rmt_item32_t));
  vRingbufferReturnItem((RingbufHandle_t)rxRing_, p);
  armReceive();  // 驱动收到一帧后会停，继续监听

  if (!ok) return;

  memcpy(dur_, tmpDur_, tmpCount_ * sizeof(uint16_t));
  memcpy(lvl_, tmpLvl_, tmpCount_);
  edgeCount_ = tmpCount_;
  saveCode();
  learning_ = false;
  stopReceive();
  setLast("learn ok " + String(edgeCount_));
}

bool RfGate::replayFrame() {
  if (!rfReady_) {
    setLast("rf not ready");
    return false;
  }
  if (edgeCount_ == 0) {
    setLast("no code");
    return false;
  }

  static rmt_item32_t items[kMaxEdges / 2 + 1];
  uint16_t k = 0;
  uint16_t i = 0;
  while (i < edgeCount_) {
    uint16_t d0 = dur_[i];
    uint8_t l0 = lvl_[i];
    i++;
    uint16_t d1 = 0;
    uint8_t l1 = l0;
    if (i < edgeCount_) {
      d1 = dur_[i];
      l1 = lvl_[i];
      i++;
    }
    items[k].duration0 = d0;
    items[k].level0 = l0;
    items[k].duration1 = d1;
    items[k].level1 = l1;
    k++;
  }

  if (rmt_write_items(kTxChannel, items, k, true) != ESP_OK) {
    setLast("rf tx error");
    return false;
  }
  return true;
}

// ---- 继电器 ----

void RfGate::relayWrite(bool on) {
  bool level = relayActiveLow_ ? !on : on;
  digitalWrite(relayPin_, level ? HIGH : LOW);
}

void RfGate::startRelayPulse() {
  relayWrite(true);
  relayOn_ = true;
  relayStart_ = millis();
}

// ---- 开门 ----

bool RfGate::openGate() {
  if (learning_) {
    setLast("busy learning");
    return false;
  }

  bool wantRf = (mode_ == 0 || mode_ == 2);
  bool wantRelay = (mode_ == 1 || mode_ == 2);
  String how;

  if (wantRf) {
    if (edgeCount_ == 0) {
      if (!wantRelay) {
        setLast("no code");
        return false;
      }
    } else if (replayFrame()) {
      how = "rf";
    }
  }
  if (wantRelay) {
    startRelayPulse();
    how += how.length() ? "+relay" : "relay";
  }
  if (!how.length()) return false;

  openCount_++;
  setLast("open " + how);
  return true;
}

// ---- HTTP ----

String RfGate::stateJson() {
  String s = "{\"ok\":true,\"mode\":\"";
  s += modeName(mode_);
  s += "\",\"learned\":";
  s += edgeCount_ ? "true" : "false";
  s += ",\"edges\":" + String(edgeCount_);
  s += ",\"pulse\":" + String(pulseMs_);
  s += ",\"learning\":" + String(learning_ ? "true" : "false");
  s += ",\"relay\":" + String(relayOn_ ? "true" : "false");
  s += ",\"rf\":" + String(rfReady_ ? "true" : "false");
  s += ",\"opens\":" + String(openCount_);
  s += ",\"last\":\"" + jsonEsc(last_) + "\"";
  s += ",\"lastms\":" + String(lastMs_);
  s += ",\"uptime\":" + String(millis() / 1000);
  s += "}";
  return s;
}

void RfGate::sendJson(int code, const String& body) {
  server_->sendHeader("Access-Control-Allow-Origin", "*");
  server_->sendHeader("Cache-Control", "no-store");
  server_->send(code, "application/json; charset=utf-8", body);
}

String RfGate::executeAction(const String& a, const String& modeArg, int pulseArg,
                             int& code) {
  code = 200;
  if (a.isEmpty() || a == "state") return stateJson();

  if (a == "open") {
    if (!openGate()) {
      code = 400;
      return "{\"ok\":false,\"error\":\"" + jsonEsc(last_) + "\"}";
    }
  } else if (a == "learn") {
    if (!rfReady_) {
      code = 503;
      return "{\"ok\":false,\"error\":\"rf not ready\"}";
    }
    learning_ = true;
    learnStart_ = millis();
    drainRx();
    armReceive();
    setLast("learning");
  } else if (a == "cancel") {
    if (learning_) {
      learning_ = false;
      stopReceive();
      setLast("learn canceled");
    }
  } else if (a == "clear") {
    learning_ = false;
    stopReceive();
    edgeCount_ = 0;
    saveCode();
    setLast("cleared");
  } else if (a == "mode") {
    uint8_t m = 0;
    if (!modeFromName(modeArg, m)) {
      code = 400;
      return "{\"ok\":false,\"error\":\"unknown mode\"}";
    }
    mode_ = m;
    saveConfig();
    setLast(String("mode ") + modeName(mode_));
  } else if (a == "pulse") {
    int ms = pulseArg;
    if (ms < 100 || ms > 5000) {
      code = 400;
      return "{\"ok\":false,\"error\":\"pulse 100-5000\"}";
    }
    pulseMs_ = (uint16_t)ms;
    saveConfig();
    setLast("pulse " + String(pulseMs_));
  } else if (a == "relay") {
    startRelayPulse();
    setLast("relay test");
  } else if (a == "rf") {
    if (!replayFrame()) {
      code = 400;
      return "{\"ok\":false,\"error\":\"" + jsonEsc(last_) + "\"}";
    }
    setLast("replay ok");
  } else {
    code = 400;
    return "{\"ok\":false,\"error\":\"unknown action\"}";
  }

  return stateJson();
}

void RfGate::handleApi() {
  int code = 200;
  String body = executeAction(server_->arg("a"), server_->arg("m"),
                              server_->arg("ms").toInt(), code);
  sendJson(code, body);
}

// ---- 对外接口 ----

void RfGate::sendPage(WebServer& server) {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html; charset=utf-8", kRfGatePage);
}

void RfGate::registerRoutes(WebServer& server) {
  server_ = &server;
  server.on("/gate", [this]() { sendPage(*server_); });
  server.on("/api/gate", [this]() { handleApi(); });
}

void RfGate::begin() {
  pinMode(relayPin_, OUTPUT);
  relayWrite(false);

  loadConfig();
  rfReady_ = rfBegin();
  setLast(rfReady_ ? "ready" : "rf init failed");
}

void RfGate::loop() {
  if (relayOn_ && millis() - relayStart_ >= pulseMs_) {
    relayWrite(false);
    relayOn_ = false;
  }
  pollLearning();
}
