#!/usr/bin/env python3
# 云端中继：设备 wss + 外网 HTTP API
# 设备连 /remote/acws，网页请求 /remote/api/*，Caddy 负责 HTTPS 和口令
# 只监听 127.0.0.1:18080，由 Caddy 反向代理

import asyncio
import hashlib
import hmac
import json
import logging
import os
import time
import uuid

from aiohttp import WSMsgType, web

BASE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(BASE, "web")
if not os.path.isdir(WEB):  # 仓库内直接运行时用源页面
    WEB = os.path.abspath(os.path.join(BASE, "..", "web"))
TOKEN_SHA256 = os.environ.get("RELAY_TOKEN_SHA256", "").lower()
PORT = int(os.environ.get("RELAY_PORT", "18080"))
OFFLINE_AFTER = 90  # 秒，超过视为离线
COMMAND_TIMEOUT = float(os.environ.get("RELAY_COMMAND_TIMEOUT", "8"))  # 秒

DEVICES = {"ac": None, "gate": None}
STATE = {"ac": None, "gate": None}
LAST_SEEN = {"ac": 0.0, "gate": 0.0}
PENDING = {}  # 命令 id -> Future

log = logging.getLogger("relay")


def online(dev):
    ws = DEVICES.get(dev)
    return bool(ws is not None and not ws.closed
                and time.time() - LAST_SEEN.get(dev, 0) < OFFLINE_AFTER)


def json_resp(code, body):
    return web.json_response(body, status=code, dumps=lambda o: json.dumps(o, ensure_ascii=False))


async def acws(request):
    dev = request.query.get("device", "")
    token = request.headers.get("X-Device-Token", "")
    digest = hashlib.sha256(token.encode()).hexdigest()
    if dev not in DEVICES or not TOKEN_SHA256 or not hmac.compare_digest(digest, TOKEN_SHA256):
        log.warning("拒绝设备连接 device=%s ip=%s", dev, request.remote)
        return web.Response(status=403, text="forbidden")

    ws = web.WebSocketResponse(heartbeat=30, receive_timeout=90)
    await ws.prepare(request)

    old = DEVICES.get(dev)
    DEVICES[dev] = ws
    LAST_SEEN[dev] = time.time()
    log.info("设备上线 %s %s", dev, request.remote)

    try:
        async for msg in ws:
            if msg.type == WSMsgType.TEXT:
                LAST_SEEN[dev] = time.time()
                try:
                    data = json.loads(msg.data)
                except ValueError:
                    continue
                t = data.get("t")
                if t == "state" and isinstance(data.get("state"), dict):
                    STATE[dev] = data["state"]
                elif t == "ack":
                    fut = PENDING.pop(data.get("id"), None)
                    if fut and not fut.done():
                        fut.set_result((int(data.get("code", 200)),
                                        data.get("body") or {"ok": False, "error": "empty"}))
            elif msg.type == WSMsgType.ERROR:
                break
    finally:
        if DEVICES.get(dev) is ws:
            DEVICES[dev] = None
        if old is not None and old is not ws:
            await old.close()
        log.info("设备下线 %s", dev)

    return ws


async def send_command(dev, ep, query, timeout=None):
    label = "空调板" if dev == "ac" else "门禁板"
    if not online(dev):
        return 502, {"ok": False, "error": label + "离线"}

    if timeout is None:
        timeout = COMMAND_TIMEOUT
    cid = uuid.uuid4().hex
    fut = asyncio.get_running_loop().create_future()
    PENDING[cid] = fut
    try:
        await DEVICES[dev].send_str(json.dumps(
            {"t": "cmd", "id": cid, "ep": ep, "q": query}, ensure_ascii=False))
        code, body = await asyncio.wait_for(fut, timeout)
        return code, body
    except asyncio.TimeoutError:
        log.warning("命令超时 %s %s?%s", dev, ep, query)
        return 504, {"ok": False, "error": label + "响应超时"}
    except Exception as exc:  # 连接刚好断开
        log.warning("命令失败 %s: %s", dev, exc)
        return 502, {"ok": False, "error": label + "连接异常"}
    finally:
        PENDING.pop(cid, None)


async def api(request):
    tail = request.match_info.get("tail", "")
    query = request.query_string

    if tail == "state":
        if request.method != "GET":
            return json_resp(405, {"ok": False, "error": "状态查询只支持 GET"})
        if not online("ac"):
            return json_resp(502, {"ok": False, "error": "空调板离线"})
        st = STATE.get("ac")
        if st is None:
            return json_resp(502, {"ok": False, "error": "空调状态未同步"})
        return json_resp(200, st)

    # 控制接口：GET 只允许空查询（门禁页轮询状态）；动作必须 POST + 自定义头，
    # 自定义头会让浏览器跨域请求先发 preflight，从而挡掉 CSRF
    if request.method == "GET":
        if query:
            return json_resp(405, {"ok": False, "error": "控制接口请用 POST"})
    elif request.method == "POST":
        if request.headers.get("X-Requested-With") != "fetch":
            return json_resp(403, {"ok": False, "error": "缺少 CSRF 头"})
    else:
        return json_resp(405, {"ok": False, "error": "method not allowed"})

    if tail == "ac":
        code, body = await send_command("ac", "ac", query)
    elif tail == "hb":
        code, body = await send_command("ac", "hb", query)
    elif tail == "gate":
        code, body = await send_command("gate", "gate", query)
    else:
        return json_resp(404, {"ok": False, "error": "未知接口"})

    return json_resp(code, body)


async def page_index(request):
    return web.FileResponse(os.path.join(WEB, "index.html"),
                            headers={"Cache-Control": "no-store"})


async def page_gate(request):
    return web.FileResponse(os.path.join(WEB, "gate.html"),
                            headers={"Cache-Control": "no-store"})


async def ac_redirect(request):
    raise web.HTTPFound("/remote/ac/")


async def health(request):
    return json_resp(200, {"ok": True, "ac": online("ac"), "gate": online("gate")})


def create_app():
    app = web.Application(client_max_size=64 * 1024)
    app.router.add_get("/remote/acws", acws)
    app.router.add_get("/remote", ac_redirect)
    app.router.add_get("/remote/", ac_redirect)
    app.router.add_get("/remote/ac", ac_redirect)
    app.router.add_get("/remote/ac/", page_index)
    app.router.add_get("/remote/gate", page_gate)
    app.router.add_route("*", "/remote/api/{tail:.*}", api)
    app.router.add_get("/health", health)
    return app


def main():
    if not TOKEN_SHA256:
        raise SystemExit("RELAY_TOKEN_SHA256 未配置")

    logging.basicConfig(level=logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s")
    web.run_app(create_app(), host="127.0.0.1", port=PORT, print=None)


if __name__ == "__main__":
    main()
