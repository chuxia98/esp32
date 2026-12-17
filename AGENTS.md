# AGENTS.md

本文件是给 AI 协作者和后续维护者的项目维护指南。改代码前先读这里。

## 项目概览

两块独立 ESP32，共用同一个仓库、同一套网页源码，但固件和库是分开的：

- **空调板**：`arduino-cli/ir_web`，红外控制 TCL112AC。
- **门禁板**：`arduino-cli/ir_gate`，433/868MHz 学习回放 + 继电器。
- 公共能力抽在 `libraries/`，业务固件只写业务逻辑。

```
esp32/
├── arduino-cli/
│   ├── ir_web/          # 空调固件（红外业务 + 日志推送）
│   └── ir_gate/         # 门禁固件（RfGate 业务）
├── libraries/
│   ├── NodeWifi/        # 配网：STA/AP、/scan、/save、mDNS、重连
│   ├── NodeCore/        # 设备外壳：WebServer、根页面、BOOT 长按、状态灯、JSON/页面响应
│   ├── NodeCloud/       # 云端：wss 连接、心跳、重连、状态上报、命令分发
│   └── RfGate/          # 门禁：RMT 学习/回放、继电器、NVS、/gate 页面
├── web/                 # 页面唯一真源（index/debug/setup/gate）
├── cloud/               # 云端中继 relay.py、systemd 单元、Caddy 片段
├── tools/build_pages.py # 把 web/ 嵌入固件或库
├── tools/deploy_cloud.sh # 部署云端中继
├── serve.py             # Mac 端：页面 + 双设备 /api 代理 + 日志
└── 实现与使用.md         # 主要文档，改架构时同步更新
```

## 分层约定

- `NodeCore` 负责设备外壳，`NodeWifi` 只负责配网，`RfGate` 只负责门禁；不要把这些逻辑写回 `*.ino`。
- 固件里的重复样板（WebServer、根页面、BOOT、LED、JSON 响应）一律用 `NodeCore`，不要各自复制。
- 门禁固件不编译红外库；空调固件不依赖 `RfGate`。两个库之间不要互相 include。
- 新增公共能力先判断归属：配网 → `NodeWifi`，设备外壳 → `NodeCore`，门禁 → `RfGate`。

## 生成文件（勿手改）

以下文件由 `python3 tools/build_pages.py` 生成：

- `arduino-cli/ir_web/pages.h`
- `libraries/NodeWifi/src/NodeWifiPage.h`
- `libraries/RfGate/src/RfGatePage.h`

改 `web/` 下任意页面后必须重新生成，再编译对应固件。

`arduino-cli/ir_web/secrets.h`、`arduino-cli/ir_gate/secrets.h` 是本机私有配置（日志服务器、云端地址与 token），已被 `.gitignore` 忽略，不要提交。

## 云端远控

链路：`浏览器 → Caddy:443（basic auth）→ relay.py:127.0.0.1:18080 → wss /remote/acws → 设备`。

- 设备只出站，`NodeCloud` 负责握手、25 秒 ping、指数退避重连、30 秒状态上报、命令分发。
- TLS 用自写的 `NodeTls`（raw mbedtls）：**不发 SNI、不校验证书**，安全依赖 `X-Device-Token`。
- 设备凭证只在两块板的 `secrets.h`；服务端只存 SHA-256（`/etc/esp32-relay.env`）。
- 部分网络会按域名 SNI 重置 TLS：设备端用 `CLOUD_IP` 直连 + `CLOUD_DNS1/2` 覆盖被污染 DNS；Caddy 用全局 `default_sni` + 仅设备的站点承接。
- 部署必须显式传服务器：`HOST=ubuntu@<your-server-ip> ./tools/deploy_cloud.sh`。
- 控制接口只收 `POST` + `X-Requested-With: fetch`；`GET` 仅空查询（门禁页轮询），用于防 CSRF。
- `/health` 也在 basic auth 之后；Caddy 401 日志由 fail2ban `caddy-auth` jail 限速封禁。
- 详见 `实现与使用.md` 第 10 节。

## 构建与验证

项目内库必须通过 `--libraries libraries` 参与编译；`arduino-cli upload` 不支持该参数。

```bash
# 页面有改动时
python3 tools/build_pages.py

# 编译两套固件（提交前都要过）
# 空调板是 ESP32-S3，必须带 CDCOnBoot=cdc
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc --libraries libraries arduino-cli/ir_web
arduino-cli compile --fqbn esp32:esp32:esp32 --libraries libraries arduino-cli/ir_gate

# Python 脚本语法检查
python3 -m py_compile serve.py tools/build_pages.py cloud/relay.py

# relay UT（需要 aiohttp；Mac 没装时在云端 VM 跑）
python3 -m unittest tests/test_relay.py
```

没有接硬件时，结论要明确写成“仅编译验证”，不要声称实机可用。

## Git 规范

- **所有 commit message 必须用英文**，采用 Conventional Commits：`feat:`、`fix:`、`docs:`、`refactor:`、`chore:`。
- 示例：
  - `feat: split gate firmware and extract shared device libraries`
  - `fix: keep gate page link pointing to the AC board`
  - `docs: update build steps for NodeCore`
- 一次提交只做一类改动；不要混入无关格式化。
- 开发从 `main` 拉功能分支，例如 `feature/split-device-firmware`。
- 不主动 push、不 force push、不改写历史，除非用户明确要求。

## 改动检查清单

1. 改页面了吗？→ 跑 `build_pages.py`。
2. 改公共库 API 了吗？→ 两套固件一起编译，并同步 `实现与使用.md` 第 3.8 节。
3. 改引脚或配网名了吗？→ 同步 `实现与使用.md` 第 2 节和 `README.md`。
4. 改 `serve.py` 路由了吗？→ 跑 `py_compile`，确认 `/api/gate` 优先于 `/api/` 匹配。
5. 提交前 `git status` 确认没有 `secrets.h`、日志、构建产物。
6. 改 `cloud/` 了吗？→ `py_compile` + 跑 relay UT，并确认部署脚本可用。
7. 文档/脚本里不要写真实域名、IP、token，统一用 `<your-domain>`、`<your-server-ip>` 占位符。
8. 推送前扫历史，确认没有敏感信息：`git grep -nE '<真实域名>|<真实IP>' $(git rev-list main HEAD)`。

## 常见坑

- ESP32 只支持 2.4GHz Wi-Fi。
- 空调板是 ESP32-S3，编译必须 `esp32:esp32:esp32s3:CDCOnBoot=cdc`；换成普通 `esp32` 目标会烧错固件。
- `WiFiClientSecure` 传空 hostname 会发送非法空 SNI，被 Caddy/Go TLS 拒绝；设备端统一用 `NodeTls`。
- 本地网络可能按域名 SNI 重置 TLS，表现为 mbedtls `-80 CONN_RESET`；用 `CLOUD_IP` 直连可绕过。
- `NodeTls` 不校验证书，token 泄露等于设备可被冒充，不要进日志或提交。
- 门禁接收模块若为 5V 输出，必须分压到 3.3V 再进 GPIO34。
- 滚动码遥控器无法简单录制回放。
- 门禁页在门禁板上打开时，“返回空调”应指向 `http://ir.local/`，不要写相对 `/`。
