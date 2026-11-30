#!/usr/bin/env python3
# 把 web/ 下的页面嵌入固件或库：
#   arduino-cli/ir_web/pages.h              空调控制页 + 测试页
#   libraries/NodeWifi/src/NodeWifiPage.h   通用配网页
#   libraries/RfGate/src/RfGatePage.h       门禁控制页

import os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(BASE, "web")

# (变量名, 页面文件, 输出路径)
PAGES = [
    ("kPageIndex", "index.html", "arduino-cli/ir_web/pages.h"),
    ("kPageDebug", "debug.html", "arduino-cli/ir_web/pages.h"),
    ("kNodeSetupPage", "setup.html", "libraries/NodeWifi/src/NodeWifiPage.h"),
    ("kRfGatePage", "gate.html", "libraries/RfGate/src/RfGatePage.h"),
]

HEADER = """// 由 tools/build_pages.py 生成，请勿手改
#pragma once

"""


def main():
    groups = {}
    for var, name, out in PAGES:
        groups.setdefault(out, []).append((var, name))

    for out_name, items in groups.items():
        parts = [HEADER]
        for var, name in items:
            path = os.path.join(WEB, name)
            with open(path, "r", encoding="utf-8") as f:
                html = f.read()
            if ")PAGERAW\"" in html:
                raise SystemExit(f"{name} 含有保留分隔符 )PAGERAW\"")
            parts.append(f'const char {var}[] PROGMEM = R"PAGERAW({html})PAGERAW";\n\n')
        out = os.path.join(BASE, out_name)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "w", encoding="utf-8") as f:
            f.write("".join(parts))
        print(f"已生成 {out}")


if __name__ == "__main__":
    main()
