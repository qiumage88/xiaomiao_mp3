#!/usr/bin/env python3
"""Generate lv_font_ipa_12.c from DejaVuSans + IPA symbol list.

Important: use --no-compress because LV_USE_FONT_COMPRESSED is off in lv_conf.
Compressed fonts otherwise render as blank glyphs.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOLS = Path(__file__).resolve().parent
FONT_TTF = TOOLS / "fonts" / "DejaVuSans.ttf"
SYM_FILE = TOOLS / "fonts" / "ipa_symbols.txt"
CONV = TOOLS / "lv_font_conv" / "lv_font_conv_pkg" / "lv_font_conv.js"
OUT = ROOT / "components" / "xiaomiao_ui" / "lv_font_ipa_12.c"


def find_node() -> str:
    portable = TOOLS / "fonts" / "node" / "node.exe"
    if portable.is_file():
        return str(portable)
    return "node"


def main() -> int:
    if not FONT_TTF.is_file() or FONT_TTF.stat().st_size < 100000:
        print("missing", FONT_TTF, file=sys.stderr)
        return 1
    if not SYM_FILE.is_file():
        print("missing", SYM_FILE, file=sys.stderr)
        return 1
    if not CONV.is_file():
        print("missing", CONV, file=sys.stderr)
        return 1

    symbols = SYM_FILE.read_text(encoding="utf-8").replace("\n", "").replace("\r", "")
    symbols = symbols.replace("\u200b", "").replace("\ufeff", "")
    for ch in "/()[]-,.;:ˈˌː ":
        if ch not in symbols:
            symbols += ch

    OUT.parent.mkdir(parents=True, exist_ok=True)
    node = find_node()
    cmd = [
        node,
        str(CONV),
        "--font",
        str(FONT_TTF),
        "--size",
        "12",
        "--bpp",
        "4",
        "--format",
        "lvgl",
        "--lv-include",
        "lvgl.h",
        "--no-compress",
        "--lv-fallback",
        "lv_font_montserrat_12",
        "--symbols",
        symbols,
        "-o",
        str(OUT),
    ]
    print("node=", node, flush=True)
    subprocess.check_call(cmd)
    text = OUT.read_text(encoding="utf-8", errors="replace")
    if "bitmap_format = 1" in text or "bitmap_format = 1," in text:
        print("WARN: font still compressed", file=sys.stderr)
        return 2
    print("wrote", OUT, "size", OUT.stat().st_size, flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
