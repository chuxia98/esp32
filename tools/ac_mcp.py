#!/usr/bin/env python3
# 空调 MCP 服务（stdio）：给 OpenClaw 提供 ac_status / ac_set 两个工具
# 由 OpenClaw 通过 openclaw mcp add 注册，进程按需启动，不常驻
# 依赖：Python 3.9+ 标准库；底层调用 Mac 上的 8080 服务（serve.py）或直连 ir.local

import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

SERVER_NAME = "ac-control"
SERVER_VERSION = "1.0.0"
SUPPORTED_PROTOCOLS = ("2025-06-18", "2025-03-26", "2024-11-05")

# 优先走 Mac 的 serve.py（会自动发现板子），失败再直连板子
BASES = [os.environ["AC_BASE"]] if os.environ.get("AC_BASE") else [
    "http://127.0.0.1:8080",
    "http://ir.local",
]

MODE_CN = {"cool": "制冷", "heat": "制热", "dry": "除湿", "fan": "送风", "auto": "自动"}
FAN_CN = {"auto": "自动", "low": "低", "medium": "中", "high": "高"}

MODE_ALIAS = {
    "cool": "cool", "制冷": "cool",
    "heat": "heat", "制热": "heat",
    "dry": "dry", "除湿": "dry",
    "fan": "fan", "送风": "fan",
}
FAN_ALIAS = {
    "auto": "auto", "自动": "auto",
    "low": "low", "低": "low",
    "medium": "medium", "中": "medium",
    "high": "high", "高": "high",
}


def log(msg):
    # 只能写 stderr，stdout 是协议通道
    print("[ac-mcp] %s" % msg, file=sys.stderr, flush=True)


def http_get(path, timeout=6):
    """依次尝试候选地址，返回解析后的 JSON"""
    last = None
    for base in BASES:
        try:
            with urllib.request.urlopen(base + path, timeout=timeout) as r:
                return json.loads(r.read().decode("utf-8"))
        except urllib.error.HTTPError as e:
            try:
                body = json.loads(e.read().decode("utf-8"))
                if isinstance(body, dict) and body.get("error"):
                    raise RuntimeError(body["error"])
            except RuntimeError:
                raise
            except Exception:
                pass
            last = e
        except Exception as e:
            last = e
    raise RuntimeError("连不上空调服务（serve.py 是否在运行？板子是否在线？）：%s" % last)


def api(action=None, **params):
    query = []
    if action:
        query.append("a=" + urllib.parse.quote(action))
    for k, v in params.items():
        query.append("%s=%s" % (k, urllib.parse.quote(str(v))))
    data = http_get("/api/ac?" + "&".join(query))
    if not data.get("ok"):
        raise RuntimeError(data.get("error") or "操作失败")
    return data


def describe(state):
    power = "开机" if state.get("power") else "关机"
    mode = MODE_CN.get(state.get("mode", ""), state.get("mode", "?"))
    fan = FAN_CN.get(state.get("fan", ""), state.get("fan", "?"))
    swing = "开" if state.get("swing") else "关"
    text = "%s · %s · %s℃ · 风速%s · 摆风%s" % (
        power, mode, state.get("degrees", "?"), fan, swing)
    if state.get("ip"):
        text += " · 设备 %s" % state["ip"]
    return text


def normalize_power(v):
    if v is None:
        return None
    v = str(v).strip().lower()
    if v in ("on", "1", "true", "开", "开启", "开机"):
        return "on"
    if v in ("off", "0", "false", "关", "关闭", "关机"):
        return "off"
    raise RuntimeError("power 只能是 on 或 off")


def tool_status(_args):
    state = http_get("/api/state")
    return describe(state)


def tool_set(args):
    power = normalize_power(args.get("power"))
    mode = args.get("mode")
    fan = args.get("fan")
    swing = args.get("swing")
    degrees = args.get("degrees")

    if mode is not None:
        mode = MODE_ALIAS.get(str(mode).strip().lower(), MODE_ALIAS.get(str(mode).strip()))
        if not mode:
            raise RuntimeError("mode 只能是 cool/heat/dry/fan")
    if fan is not None:
        fan = FAN_ALIAS.get(str(fan).strip().lower(), FAN_ALIAS.get(str(fan).strip()))
        if not fan:
            raise RuntimeError("fan 只能是 auto/low/medium/high")
    if degrees is not None:
        try:
            degrees = int(degrees)
        except (TypeError, ValueError):
            raise RuntimeError("degrees 必须是 16~30 的整数")
        if degrees < 16 or degrees > 30:
            raise RuntimeError("degrees 必须在 16~30 之间")
    if swing is not None:
        swing = bool(swing)

    if power is None and mode is None and fan is None and swing is None and degrees is None:
        raise RuntimeError("没有可执行的参数")

    done = []
    if power == "off":
        api("off")
        done.append("关机")
    else:
        # 模式/温度会自动开机；只指定开机时单独发 on
        if power == "on" and mode is None and degrees is None:
            api("on")
            done.append("开机")
        if mode:
            api(mode)
            done.append(MODE_CN[mode])
        if degrees is not None:
            api("temp", t=degrees)
            done.append("%d℃" % degrees)
        if fan:
            api("fan_speed", f=fan)
            done.append("风速" + FAN_CN[fan])
        if swing is not None:
            api("swing", s=1 if swing else 0)
            done.append("摆风" + ("开" if swing else "关"))

    state = http_get("/api/state")
    text = "已执行：" + "、".join(done) + "\n当前：" + describe(state)
    return text


TOOLS = [
    {
        "name": "ac_status",
        "description": "查询空调当前状态（开关、模式、温度、风速、摆风、设备地址）。用户问空调现在什么状态时调用。",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
    },
    {
        "name": "ac_set",
        "description": (
            "控制空调（TCL112AC 红外）。可组合设置：电源、模式、温度、风速、摆风。"
            "例如“开空调制冷25度”传 {power:on, mode:cool, degrees:25}；"
            "“关空调”传 {power:off}；只调温度可不传 power。"
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "power": {
                    "type": "string",
                    "enum": ["on", "off"],
                    "description": "电源开关",
                },
                "mode": {
                    "type": "string",
                    "enum": ["cool", "heat", "dry", "fan"],
                    "description": "模式：制冷/制热/除湿/送风，设置后会自动开机",
                },
                "degrees": {
                    "type": "integer",
                    "minimum": 16,
                    "maximum": 30,
                    "description": "目标温度（摄氏度）",
                },
                "fan": {
                    "type": "string",
                    "enum": ["auto", "low", "medium", "high"],
                    "description": "风速：自动/低/中/高",
                },
                "swing": {
                    "type": "boolean",
                    "description": "摆风开关",
                },
            },
            "additionalProperties": False,
        },
    },
]


def call_tool(name, args):
    if name == "ac_status":
        return tool_status(args)
    if name == "ac_set":
        return tool_set(args)
    raise RuntimeError("未知工具：%s" % name)


def reply(msg_id, result=None, error=None):
    msg = {"jsonrpc": "2.0", "id": msg_id}
    if error is not None:
        msg["error"] = error
    else:
        msg["result"] = result
    line = json.dumps(msg, ensure_ascii=False)
    sys.stdout.write(line + "\n")
    sys.stdout.flush()


def handle(req):
    method = req.get("method")
    msg_id = req.get("id")
    params = req.get("params") or {}

    if method == "initialize":
        want = params.get("protocolVersion")
        version = want if want in SUPPORTED_PROTOCOLS else SUPPORTED_PROTOCOLS[0]
        reply(msg_id, {
            "protocolVersion": version,
            "capabilities": {"tools": {"listChanged": False}},
            "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
        })
    elif method == "tools/list":
        reply(msg_id, {"tools": TOOLS})
    elif method == "tools/call":
        name = params.get("name", "")
        args = params.get("arguments") or {}
        try:
            text = call_tool(name, args)
            reply(msg_id, {"content": [{"type": "text", "text": text}], "isError": False})
        except Exception as e:
            reply(msg_id, {
                "content": [{"type": "text", "text": "操作失败：%s" % e}],
                "isError": True,
            })
    elif method == "ping":
        reply(msg_id, {})
    elif method in ("notifications/initialized", "notifications/cancelled"):
        return
    else:
        if msg_id is not None:
            reply(msg_id, error={"code": -32601, "message": "Method not found: %s" % method})


def main():
    log("start, bases=%s" % BASES)
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except json.JSONDecodeError:
            reply(None, error={"code": -32700, "message": "Parse error"})
            continue
        if isinstance(req, list):
            for item in req:
                handle(item)
        else:
            handle(req)


if __name__ == "__main__":
    main()
