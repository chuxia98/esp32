#include "NodeCore.h"

NodeCore::NodeCore(const char* apSsid, const char* hostname, uint8_t ledPin,
                   uint8_t bootPin)
    : wifi_(apSsid, hostname),
      server_(80),
      ledPin_(ledPin),
      bootPin_(bootPin) {}

void NodeCore::setLogger(std::function<void(const String&)> logger) {
  logger_ = logger;
  wifi_.setLogger(logger);
}

String NodeCore::jsonEsc(const String& in) {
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

void NodeCore::begin() {
  pinMode(ledPin_, OUTPUT);
  digitalWrite(ledPin_, LOW);
  pinMode(bootPin_, INPUT_PULLUP);

  wifi_.setLogger(logger_);
  wifi_.begin();
}

void NodeCore::start() {
  wifi_.registerRoutes(server_);
  server_.on("/", [this]() { handleRoot(); });
  server_.begin();
}

void NodeCore::setRootHandler(std::function<void()> handler) {
  rootHandler_ = handler;
}

void NodeCore::setHeartbeat(bool on) {
  heartbeat_ = on;
  if (!on) {
    ledState_ = false;
    digitalWrite(ledPin_, LOW);
  }
}

void NodeCore::sendPage(const char* page) {
  server_.sendHeader("Cache-Control", "no-store");
  server_.send_P(200, "text/html; charset=utf-8", page);
}

void NodeCore::sendJson(int code, const String& body) {
  server_.sendHeader("Access-Control-Allow-Origin", "*");
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(code, "application/json; charset=utf-8", body);
}

void NodeCore::handleRoot() {
  if (wifi_.isApMode()) {
    sendPage(wifi_.setupPage());
  } else if (rootHandler_) {
    rootHandler_();
  } else {
    sendJson(404, "{\"ok\":false,\"error\":\"not found\"}");
  }
}

void NodeCore::handleBoot() {
  if (digitalRead(bootPin_) == LOW) {
    if (bootDown_ == 0) bootDown_ = millis();
    if (bootDown_ && millis() - bootDown_ > 5000) {
      if (logger_) logger_(String("BOOT 长按：清除 Wi-Fi 配置"));
      wifi_.clearCredentials();
      delay(200);
      ESP.restart();
    }
  } else {
    bootDown_ = 0;
  }
}

void NodeCore::updateLed() {
  if (wifi_.isApMode() || heartbeat_) {
    uint32_t interval = wifi_.isApMode() ? 200 : 500;
    if (millis() - ledLast_ >= interval) {
      ledLast_ = millis();
      ledState_ = !ledState_;
      digitalWrite(ledPin_, ledState_);
    }
  } else if (ledState_) {
    ledState_ = false;
    digitalWrite(ledPin_, LOW);
  }
}

void NodeCore::loop() {
  wifi_.loop();
  server_.handleClient();
  handleBoot();
  updateLed();
}
