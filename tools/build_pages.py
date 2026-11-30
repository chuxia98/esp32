#!/usr/bin/env python3
# 把 web/ 下的页面嵌入固件：生成 arduino-cli/ir_web/pages.h
# 运行：python3 tools/build_pages.py

import os

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(BASE, "web")
OUT = os.path.join(BASE, "arduino-cli", "ir_web", "pages.h")

PAGES = [
    ("kPageIndex", "index.html"),
    ("kPageDebug", "debug.html"),
    ("kPageSetup", "setup.html"),
]

HEADER = """// 由 tools/build_pages.py 生成，请勿手改
#pragma once

"""


def main():
    parts = [HEADER]
    for var, name in PAGES:
        path = os.path.join(WEB, name)
        with open(path, "r", encoding="utf-8") as f:
            html = f.read()
        if ")PAGERAW\"" in html:
            raise SystemExit(f"{name} 含有保留分隔符 )PAGERAW\"")
        parts.append(f'const char {var}[] PROGMEM = R"PAGERAW({html})PAGERAW";\n\n')
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("".join(parts))
    print(f"已生成 {OUT}")


if __name__ == "__main__":
    main()
