#!/usr/bin/env python3
"""Convert an image to an LVGL TRUE_COLOR (RGB565) C array for 160x128 wallpaper."""

from __future__ import annotations

import argparse
import re
from pathlib import Path

from PIL import Image


def c_name(name: str) -> str:
    name = re.sub(r"[^a-zA-Z0-9]+", "_", name).strip("_").lower()
    if not name:
        raise ValueError("empty symbol name")
    if name[0].isdigit():
        name = f"img_{name}"
    return name


def to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def convert(path: Path, w: int, h: int) -> list[int]:
    img = Image.open(path).convert("RGB")
    img = img.resize((w, h), Image.Resampling.LANCZOS)
    data: list[int] = []
    for y in range(h):
        for x in range(w):
            r, g, b = img.getpixel((x, y))
            px = to_rgb565(r, g, b)
            # LV_COLOR_16_SWAP=0 → native little-endian uint16
            data.append(px & 0xFF)
            data.append((px >> 8) & 0xFF)
    return data


def emit(sym: str, data: list[int], w: int, h: int) -> str:
    u = sym.upper()
    lines = [
        f"#ifndef LV_ATTRIBUTE_IMG_{u}",
        f"#define LV_ATTRIBUTE_IMG_{u}",
        "#endif",
        "",
        f"const LV_ATTRIBUTE_MEM_ALIGN LV_ATTRIBUTE_LARGE_CONST LV_ATTRIBUTE_IMG_{u} "
        f"uint8_t {sym}_map[] = {{",
    ]
    # 16 bytes per line
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        lines.append("\t" + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    lines += [
        "};",
        "",
        f"const lv_img_dsc_t {sym} = {{",
        "\t.header.cf = LV_IMG_CF_TRUE_COLOR,",
        "\t.header.always_zero = 0,",
        "\t.header.reserved = 0,",
        f"\t.header.w = {w},",
        f"\t.header.h = {h},",
        f"\t.data_size = {len(data)},",
        f"\t.data = {sym}_map,",
        "};",
        "",
    ]
    return "\n".join(lines)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("src", type=Path)
    ap.add_argument("-o", "--out-c", type=Path, required=True)
    ap.add_argument("--header", type=Path, required=True)
    ap.add_argument("--name", default="home_wallpaper_default")
    ap.add_argument("--width", type=int, default=160)
    ap.add_argument("--height", type=int, default=128)
    ap.add_argument("--save-png", type=Path, default=None)
    args = ap.parse_args()

    sym = c_name(args.name)
    data = convert(args.src, args.width, args.height)

    if args.save_png:
        args.save_png.parent.mkdir(parents=True, exist_ok=True)
        Image.open(args.src).convert("RGB").resize(
            (args.width, args.height), Image.Resampling.LANCZOS
        ).save(args.save_png)

    body = emit(sym, data, args.width, args.height)
    args.out_c.parent.mkdir(parents=True, exist_ok=True)
    args.out_c.write_text(
        '#include "home_wallpaper.h"\n\n'
        "#include \"lvgl.h\"\n\n"
        f"{body}",
        encoding="utf-8",
    )
    args.header.write_text(
        "#pragma once\n\n"
        "#include \"lvgl.h\"\n\n"
        f"#define HOME_WALLPAPER_W  {args.width}\n"
        f"#define HOME_WALLPAPER_H  {args.height}\n\n"
        f"extern const lv_img_dsc_t {sym};\n\n"
        "/** Active wallpaper (default embedded; SD path later). */\n"
        "const lv_img_dsc_t *home_wallpaper_get(void);\n"
        "/** Re-read prefs and refresh cached source (no-op until FS loader). */\n"
        "void home_wallpaper_reload(void);\n",
        encoding="utf-8",
    )
    print(f"Wrote {args.out_c} ({len(data)} bytes pixel data)")


if __name__ == "__main__":
    main()
