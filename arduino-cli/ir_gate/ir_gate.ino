// ESP32 门禁控制 · 433/868MHz 射频学习回放
// 独立固件：只包含 Wi-Fi 配网 + 门禁模块，不依赖空调项目
// 接线：接收 OUT→GPIO34，发射 DATA→GPIO25，继电器 IN→GPIO26
// 配网：首次上电或长按 BOOT 5 秒进入热点 Gate-Setup，连接后访问 http://192.168.4.1/

#include <NodeCore.h>
#include <RfGate.h>

const uint8_t kLedPin = 2;
const uint8_t kBootPin = 0;
const char* kApSsid = "Gate-Setup";
const char* kHostname = "gate";

NodeCore core(kApSsid, kHostname, kLedPin, kBootPin);
WebServer& server = core.server();
RfGate gate;  // 默认 GPIO34/25/26，继电器高电平有效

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
  Serial.println("网页服务已启动");
}

void loop() {
  core.loop();
  gate.loop();
}
