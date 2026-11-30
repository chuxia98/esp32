// 红外发射电路自检：GPIO4 -> 1kΩ -> SS8050(B)，C -> LED -> 100Ω -> 5V，E -> GND
// 作用：周期性点亮红外 LED，用手机摄像头观察是否闪烁，验证三极管开关电路

const uint8_t kTxPin = 4;
const uint32_t kOnMs = 500;    // 点亮时长
const uint32_t kOffMs = 1500;  // 熄灭时长

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(kTxPin, OUTPUT);
  digitalWrite(kTxPin, LOW);

  Serial.println();
  Serial.println("=== 红外发射电路自检 ===");
  Serial.printf("发射脚: GPIO%d\n", kTxPin);
  Serial.println("用手机摄像头对准红外 LED，看到闪烁即电路正常");
}

void loop() {
  digitalWrite(kTxPin, HIGH);
  Serial.println("LED ON  (500ms)");
  delay(kOnMs);

  digitalWrite(kTxPin, LOW);
  Serial.println("LED OFF (1500ms)");
  delay(kOffMs);
}
