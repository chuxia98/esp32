
### 列出连接的 ESP 板子

```
/dev/cu.*
```

```
/dev/cu.Bluetooth-Incoming-Port	/dev/cu.debug-console		
/dev/cu.wchusbserial10 // ESP名
```

### 芯片型号 + 版本 + MAC

```
python3 -m esptool --port /dev/cu.wchusbserial10 chip_id
```

实际输出（当前这块板子）：

```
Chip is ESP32-D0WD-V3 (revision v3.1)
Features: WiFi, BT, Dual Core, 240MHz, VRef calibration in efuse, Coding Scheme None
Crystal is 40MHz
MAC: xx:xx:xx:xx:xx:xx
```

### 关于 revision v3.1

- `revision v3.1` 是**芯片硅片修订版（silicon revision）**，出厂固定，烧录改不了。
- 它不是 ESP-IDF / Arduino core 的软件版本，也不是文档手册的版本号。
- 型号里的 `V3` 是大版本，`v3.1` 是更细的修订号，两者不冲突。
- 芯片仍属**经典 ESP32 系列**（非 S/C/H/P），模组通常是 ESP32-WROOM-32E。
- 新版本 ESP-IDF / Arduino ESP32 core 都支持 v3.x，基本无需关心。

### Flash 容量和厂商

```
python3 -m esptool --port /dev/cu.wchusbserial10 flash_id
```


### 不烧录、只看 boot 信息，用串口监视器

```
python3 -m serial.tools.miniterm /dev/cu.wchusbserial10 115200
```

### 串口监视器退出

按 `Ctrl + ]` 退出。这是它固定的退出键。


### 进程卡死

```
pkill -f miniterm
```

### 注意

串口监视器没退出时，`esptool` 烧录或读信息会报端口占用，必须先 `Ctrl + ]` 退出。