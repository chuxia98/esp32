// ESP32 红外验证：启动信息 + 板载 LED 心跳 + 红外接收解码
// 硬件：ESP32-D0WD-V3 (WROOM-32E, 4MB Flash)
// 接线：VS1838B/KY-022  OUT -> GPIO27, VCC -> 3.3V, GND -> GND

#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>

const uint16_t kRecvPin = 27;
const uint16_t kCaptureBufferSize = 1024;  // 空调帧较长
const uint8_t kTimeout = 50;               // ms
const uint16_t kLedPin = 2;                // 板载 LED

IRrecv irrecv(kRecvPin, kCaptureBufferSize, kTimeout, true);
decode_results results;

uint32_t lastHeartbeat = 0;
bool ledState = false;
bool irReady = false;

void setup() {
  pinMode(kLedPin, OUTPUT);
  Serial.begin(115200);
  delay(300);

  Serial.println();
  Serial.println("=== ESP32 红外验证 ===");
  Serial.printf("芯片: %s rev%d\n", ESP.getChipModel(), ESP.getChipRevision());
  Serial.printf("核心: %d, 主频 %lu MHz\n", ESP.getChipCores(), ESP.getCpuFreqMHz());
  Serial.printf("Flash: %lu KB\n", ESP.getFlashChipSize() / 1024);
  Serial.printf("MAC: %012llX\n", ESP.getEfuseMac());
  Serial.printf("接收脚: GPIO%d\n", kRecvPin);

  irrecv.enableIRIn();
  irReady = true;
  Serial.println("等待红外信号，请用遥控器对准接收头...");
}

void loop() {
  if (irReady && irrecv.decode(&results)) {
    Serial.println("---- 收到红外信号 ----");
    Serial.print(resultToHumanReadableBasic(&results));
    Serial.println(resultToSourceCode(&results));
    irrecv.resume();
  }

  uint32_t now = millis();
  if (now - lastHeartbeat >= 2000) {
    lastHeartbeat = now;
    ledState = !ledState;
    digitalWrite(kLedPin, ledState);
    Serial.printf("[%lus] 运行中，尚未收到红外\n", now / 1000);
  }
}
