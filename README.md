
## 主题 

使用 手机 控制 ESP32 发送 红外信号

## 问题

1. 是否可以本地局域网连接发送指令？

2. 是否可以蓝牙连接发送指令？

3. 可不可以设置配对码或者授权码，允许的才被访问发送指令

4. 支持手机控制

5. 开发后的硬件（比如板子）放需要控制的空调/卷帘门旁边，通过本地WiFi连接控制

## 当前范围

- 空调与门禁用两块独立 ESP32，分别烧录 `ir_web` 和 `ir_gate`；共用本地 Wi-Fi 和网页控制。
- 配对码/授权后置：先把红外和网页控制调通，再加访问控制。
- 卷帘门/门禁：独立门禁板 + 独立固件 `ir_gate`，射频逻辑封装在 Arduino 库 `libraries/RfGate`（433/868MHz 学习回放 + 继电器点动）；两块板共用 `libraries/NodeWifi`（配网）和 `libraries/NodeCore`（WebServer、根页面、BOOT 长按、状态灯）公共组件，滚动码遥控无法简单回放。
- 蓝牙二期再适配，首版不包含蓝牙。
- 先用 ESP32 开发板 + 面包板调通，再做最终硬件。

## 板子状态检查

插上 USB 后按顺序查：

```bash
# 1. 串口与板子识别（ESP32-S3 常显示 Unknown，属正常）
arduino-cli board list
ls -l /dev/cu.*

# 2. 芯片型号 / MAC / Flash 容量（esptool 会自动把板子复位进下载模式）
ES=~/Library/Arduino15/packages/esp32/tools/esptool_py/4.5.1/esptool
$ES --port /dev/cu.wchusbserial210 chip_id
$ES --port /dev/cu.wchusbserial210 flash_id

# 3. 串口日志（115200），Ctrl+C 退出
arduino-cli monitor -p /dev/cu.wchusbserial210 -c baudrate=115200

# 4. 网络侧状态（已配网才通）
curl -s http://ir.local/api/state
curl -s http://gate.local/api/gate
```

- 板子处于配网模式时连不上 `ir.local`，先连热点 `IR-Setup`，再访问 `http://192.168.4.1`。
- 读 Flash 报 `Corrupt data` 是串口速率过高，加 `--baud 115200` 或分段读取。
- ESP32-S3 编译/烧录要带板型参数：`--fqbn "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=no_ota"`。

## 红外接收头接线（VS1838B）

引脚排列：**黑色凸起受光面朝自己、引脚朝下，从左到右为 `OUT` / `GND` / `VCC`**（平面印型号的那面朝外）。接反会瞬间发热烧毁，通电前务必确认顺序。

| 接收头 | 接到 ESP32-S3（USB-C 朝下看左排针） |
|---|---|
| OUT | `5`（左排第 5 针，紧挨着 `4`） |
| GND | 左排最后一针 `GND` |
| VCC | 顶部 `3V3`，严禁接 `5V0` |

可选：VCC 串 `100Ω`、VCC-GND 并 `100µF` 去耦，能降低上电浪涌和噪声误触发。

`ir_web` 自带的诊断接口：

```bash
curl -s "http://ir.local/api/ir?pin=1"         # 接收脚实时电平，待机应为 HIGH
curl -s "http://ir.local/api/ir?raw=1"         # 最近一帧原始时序（µs，最多 64 段）
curl -s "http://ir.local/api/ir?wait=3000"     # 最多等 3 秒读一帧，加 ?clear=1 读完清标记
curl -s "http://ir.local/api/led?beacon=5000"  # GPIO4 连发 5 秒 38kHz，并统计接收脚低电平采样数
```

`/api/led` 返回的 `low_samples` 接近 `samples` 说明 LED 正对接收头且在工作；接近 0 说明发射端没发光。

## 云端控制

外网页面（Caddy basic auth，用户名 `admin`）：

- 空调：`https://<your-domain>/remote/ac/`
- 门禁：`https://<your-domain>/remote/gate`

板子通过 `libraries/NodeCloud` 主动连 `wss://<your-domain>/remote/acws`，云端中继在 `cloud/relay.py`，部署用 `./tools/deploy_cloud.sh`。云端 token 写在 `arduino-cli/*/secrets.h`（已 gitignore），服务端只保存其 SHA-256；局域网直连方式不变。

## 相关文档

- [实现与使用说明](./实现与使用.md)
- [硬件选型与开发板调试](./硬件选型与调试.md)
- [空调遥控知识](./空调遥控知识.md)
