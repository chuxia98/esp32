// ESP32 门禁控制 · 433/868MHz 射频学习回放
// 独立固件：只包含 Wi-Fi 配网 + 门禁模块，不依赖空调项目
// 接线：接收 OUT→GPIO34，发射 DATA→GPIO25，继电器 IN→GPIO26
// 配网：首次上电或长按 BOOT 5 秒进入热点 Gate-Setup，连接后访问 http://192.168.4.1/

#include <WiFi.h>
#include <NodeCore.h>
#include <NodeCloud.h>
#include <RfGate.h>
#include "secrets.h"

const uint8_t kLedPin = 2;
const uint8_t kBootPin = 0;
const char* kApSsid = "Gate-Setup";
const char* kHostname = "gate";

NodeCore core(kApSsid, kHostname, kLedPin, kBootPin);
WebServer& server = core.server();
RfGate gate;  // 默认 GPIO34/25/26，继电器高电平有效
NodeCloud cloud;

// 云端下发：{"id":"..","ep":"gate","q":"a=open"}
String onCloudCommand(const String& ep, const String& q, int& code) {
  if (ep != "gate") {
    code = 404;
    return "{\"ok\":false,\"error\":\"unknown endpoint\"}";
  }
  return gate.executeAction(NodeCloud::arg(q, "a"), NodeCloud::arg(q, "m"),
                            NodeCloud::arg(q, "ms").toInt(), code);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("=== ESP32 门禁控制 · RfGate ===");

  core.setLogger([](const String& msg) { Serial.println(msg); });
  core.setRootHandler([]() { gate.sendPage(server); });
  core.begin();

  gate.setLogger([](const String& msg) { Serial.println("[门禁] " + msg); });
  gate.begin();
  gate.registerRoutes(server);

  core.start();

#if CLOUD_ENABLED
  cloud.configure(CLOUD_HOST, CLOUD_PORT, "/remote/acws", "gate", CLOUD_TOKEN);
  cloud.setStateProvider([]() { return gate.stateJson(); });
  cloud.setCommandHandler(onCloudCommand);
  cloud.setLogger([](const String& msg) { Serial.println("[云端] " + msg); });
  cloud.begin();
#endif

  Serial.println("网页服务已启动");
}

void loop() {
  core.loop();
  gate.loop();
  cloud.loop(!core.wifi().isApMode() && WiFi.status() == WL_CONNECTED);
}
