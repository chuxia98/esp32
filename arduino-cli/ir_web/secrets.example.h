// 本文件是模板：复制为同目录下的 secrets.h 后再按自己的环境修改
//   cp arduino-cli/ir_web/secrets.example.h arduino-cli/ir_web/secrets.h
// secrets.h 已被 .gitignore 忽略，不会提交到仓库

// 日志服务器（可选）：Mac 上运行 python3 serve.py，板子会把运行日志主动推过去
// 这里填 Mac 的局域网 IP；日志页在 http://<Mac IP>:8080/logs
#define LOG_HOST "192.168.1.5"
#define LOG_PORT 8765

// Wi-Fi 已改为网页配网（热点 IR-Setup），不再在这里填写
