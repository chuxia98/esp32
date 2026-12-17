#!/usr/bin/env python3
# Mac 本地服务器：托管控制页 + 代理 /api 到空调板/门禁板 + 接收设备日志
# 运行：python3 serve.py
# 控制页：http://<Mac的局域网IP>:8080     日志：http://<Mac的局域网IP>:8080/logs
# 门禁页：http://<Mac的局域网IP>:8080/gate
# 环境变量：IR_DEVICE=192.168.1.4  GATE_DEVICE=192.168.1.5（mDNS 失败时的兜底）

import json
import os
import socket
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

BASE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(BASE, "web")
LOG_FILE = os.path.join(BASE, "logs", "ir_device.log")
PORT = int(os.environ.get("PORT", "8080"))
LOG_TCP_PORT = int(os.environ.get("LOG_PORT", "8765"))
MAX_LINES = 5000

_devices = {
    "ac": {
        "host": "ir.local",
        "fallback": os.environ.get("IR_DEVICE", "192.168.1.4"),
        "label": "空调板",
    },
    "gate": {
        "host": "gate.local",
        "fallback": os.environ.get("GATE_DEVICE", "gate.local"),
        "label": "门禁板",
    },
}
for _d in _devices.values():
    _d.update(ip=_d["fallback"], ts=0.0)

_log_lock = threading.Lock()
_logs = []          # 最近日志行
_log_total = 0      # 累计收到的行数
_online = False     # 板子是否连着日志通道


def device_ip(kind, force=False):
    """优先通过 mDNS 找对应板子，失败时用上次/兜底 IP"""
    d = _devices[kind]
    if not force and time.time() - d["ts"] < 20:
        return d["ip"]
    ip = d["ip"]
    try:
        ip = socket.gethostbyname(d["host"])
    except OSError:
        ip = d["fallback"]
    d.update(ip=ip, ts=time.time())
    return ip


def local_ip():
    # 连板子所在的局域网地址，拿到真正的 Wi-Fi 网卡 IP（避免取到 VPN 地址）
    for target in (device_ip("ac"), "8.8.8.8"):
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.connect((target, 80))
            ip = s.getsockname()[0]
            s.close()
            if not ip.startswith("127."):
                return ip
        except OSError:
            pass
    return "127.0.0.1"


LOG_PAGE = """<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 日志</title>
<style>
  body{margin:0;background:#0b1220;color:#cbd5e1;
       font-family:ui-monospace,Menlo,monospace;font-size:12px}
  header{position:sticky;top:0;display:flex;gap:14px;align-items:center;
         padding:10px 14px;background:#111c31;border-bottom:1px solid #1e293b}
  .dot{width:9px;height:9px;border-radius:50%;background:#22c55e}
  .dot.off{background:#ef4444}
  .t{color:#94a3b8}
  a{margin-left:auto;color:#60a5fa;text-decoration:none}
  pre{margin:0;padding:12px 14px;line-height:1.65;white-space:pre-wrap}
</style></head>
<body>
<header><span class="dot" id="dot"></span><b id="st">等待连接</b>
  <span class="t" id="cnt"></span><a href="/">控制页</a></header>
<pre id="out"></pre>
<script>
let idx=0;
async function poll(){
  try{
    const r=await fetch('/logs/tail?from='+idx);
    const j=await r.json();
    if(j.lines.length){
      const out=document.getElementById('out');
      const atBottom=window.innerHeight+window.scrollY>=document.body.scrollHeight-40;
      out.textContent+=j.lines.join('\\n')+'\\n';
      idx=j.total;
      if(atBottom) window.scrollTo(0,document.body.scrollHeight);
    }
    document.getElementById('dot').className='dot'+(j.online?'':' off');
    document.getElementById('st').textContent=j.online?'设备已连接':'等待连接';
    document.getElementById('cnt').textContent=j.total+' 行';
  }catch(e){}
}
poll();setInterval(poll,1000);
</script>
</body></html>
"""


def log_tcp_server():
    global _online, _log_total
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", LOG_TCP_PORT))
    s.listen(5)
    print(f"[日志] 监听 {LOG_TCP_PORT} 端口，等待板子连接…", flush=True)
    while True:
        conn, addr = s.accept()
        print(f"[日志] 板子接入 {addr[0]}", flush=True)
        _online = True
        threading.Thread(target=handle_log_conn, args=(conn,), daemon=True).start()


def handle_log_conn(conn):
    global _online, _log_total
    buf = b""
    with conn:
        while True:
            data = conn.recv(2048)
            if not data:
                break
            buf += data
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                text = raw.decode("utf-8", "replace").rstrip()
                if not text:
                    continue
                with _log_lock:
                    _logs.append(text)
                    _log_total += 1
                    if len(_logs) > MAX_LINES:
                        del _logs[:1000]
                with open(LOG_FILE, "a", encoding="utf-8") as f:
                    f.write(text + "\n")
                print(text, flush=True)
    _online = False
    print("[日志] 板子断开", flush=True)


def log_tail(start):
    with _log_lock:
        total = _log_total
        avail_start = total - len(_logs)
        if start < avail_start:
            start = avail_start
        chunk = _logs[start - avail_start:] if start < total else []
    return {"online": _online, "total": total, "lines": chunk}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        u = urlparse(self.path)
        if u.path == "/":
            self.send_file("index.html")
        elif u.path == "/debug":
            self.send_file("debug.html")
        elif u.path == "/gate":
            self.send_file("gate.html")
        elif u.path == "/logs":
            self._send(200, "text/html; charset=utf-8", LOG_PAGE.encode("utf-8"))
        elif u.path == "/logs/tail":
            try:
                start = int(parse_qs(u.query).get("from", ["0"])[0])
            except ValueError:
                start = 0
            body = json.dumps(log_tail(start), ensure_ascii=False).encode("utf-8")
            self._send(200, "application/json; charset=utf-8", body)
        elif u.path.startswith("/api/gate"):
            self.proxy("gate")
        elif u.path.startswith("/api/"):
            self.proxy("ac")
        elif u.path == "/favicon.ico":
            self._send(204, "text/plain", b"")
        else:
            self.send_error(404)

    def send_file(self, name):
        try:
            with open(os.path.join(WEB, name), "rb") as f:
                body = f.read()
        except OSError:
            self.send_error(404)
            return
        self._send(200, "text/html; charset=utf-8", body)

    def proxy(self, kind):
        d = _devices[kind]
        last_err = None
        for force in (False, True):
            ip = device_ip(kind, force=force)
            url = "http://%s%s" % (ip, self.path)
            try:
                with urllib.request.urlopen(url, timeout=4) as r:
                    body = r.read()
                    self._send(
                        r.status,
                        r.headers.get("Content-Type", "application/json; charset=utf-8"),
                        body,
                    )
                    return
            except Exception as e:  # 连不上就换一次 IP 再试
                last_err = e
        body = json.dumps(
            {"ok": False, "error": "%s未连接（%s）" % (d["label"], device_ip(kind))},
            ensure_ascii=False,
        ).encode("utf-8")
        self._send(502, "application/json; charset=utf-8", body)

    def _send(self, code, ctype, body):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)


def main():
    os.makedirs(os.path.dirname(LOG_FILE), exist_ok=True)
    threading.Thread(target=log_tcp_server, daemon=True).start()
    print("[网页] Mac 服务器已启动", flush=True)
    print(f"[网页] 控制页   http://localhost:{PORT}", flush=True)
    print(f"[网页] 同一 Wi-Fi http://{local_ip()}:{PORT}", flush=True)
    print(f"[网页] 门禁页   http://localhost:{PORT}/gate", flush=True)
    print(f"[网页] 日志页   http://localhost:{PORT}/logs", flush=True)
    print(f"[网页] 空调板   {device_ip('ac', force=True)}（mDNS: ir.local）", flush=True)
    print(f"[网页] 门禁板   {device_ip('gate', force=True)}（mDNS: gate.local）", flush=True)
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()


if __name__ == "__main__":
    main()
