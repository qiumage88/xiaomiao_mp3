#!/usr/bin/env python3
"""Convert PNG icons to LVGL ALPHA_1BIT C arrays."""

from __future__ import annotations

import argparse
import re
from pathlib import Path

from PIL import Image


def png_to_alpha1_map(path: Path, size: int, alpha_threshold: int = 64) -> tuple[list[int], int, int]:
    img = Image.open(path).convert("RGBA")
    img = img.resize((size, size), Image.Resampling.LANCZOS)

    row_bytes = (size + 7) // 8
    out: list[int] = []

    for y in range(size):
        row = 0
        bit = 7
        byte = 0
        for x in range(size):
            r, g, b, a = img.getpixel((x, y))
            # Use alpha as silhouette so black icons on transparent still convert.
            on = a > alpha_threshold
            if on:
                byte |= 1 << bit
            bit -= 1
            if bit < 0:
                out.append(byte)
                byte = 0
                bit = 7
        if bit != 7:
            out.append(byte)

    assert len(out) == row_bytes * size
    return out, size, size


def c_name(name: str) -> str:
    name = re.sub(r"[^a-zA-Z0-9]+", "_", name).strip("_").lower()
    if not name:
        raise ValueError("empty symbol name")
    if name[0].isdigit():
        name = f"img_{name}"
    return name


def emit_icon(name: str, data: list[int], w: int, h: int) -> str:
    sym = c_name(name)
    u = sym.upper()
    lines = [
        f"#ifndef LV_ATTRIBUTE_IMG_{u}",
        f"#define LV_ATTRIBUTE_IMG_{u}",
        "#endif",
        "",
        f"const LV_ATTRIBUTE_MEM_ALIGN LV_ATTRIBUTE_LARGE_CONST LV_ATTRIBUTE_IMG_{u} "
        f"uint8_t {sym}_map[] = {{",
    ]
    row_bytes = (w + 7) // 8
    for i in range(0, len(data), row_bytes):
        chunk = data[i : i + row_bytes]
        lines.append("\t" + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    lines += [
        "};",
        "",
        f"const lv_img_dsc_t {sym} = {{",
        "\t.header.cf = LV_IMG_CF_ALPHA_1BIT,",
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


def generate_c_file(icons: list[tuple[str, Path, int]], header_guard: str) -> tuple[str, str]:
    body_parts = [
        "#ifdef __has_include",
        "#if __has_include(\"lvgl.h\")",
        "#ifndef LV_LVGL_H_INCLUDE_SIMPLE",
        "#define LV_LVGL_H_INCLUDE_SIMPLE",
        "#endif",
        "#endif",
        "#endif",
        "",
        "#include \"lvgl.h\"",
        "",
        "#ifndef LV_ATTRIBUTE_MEM_ALIGN",
        "#define LV_ATTRIBUTE_MEM_ALIGN",
        "#endif",
        "",
    ]

    decls = []
    for name, path, size in icons:
        data, w, h = png_to_alpha1_map(path, size)
        body_parts.append(emit_icon(name, data, w, h))
        decls.append(f"extern const lv_img_dsc_t {c_name(name)};")

    h_body = [
        "#pragma once",
        "",
        "#include \"lvgl.h\"",
        "",
    ] + decls + [""]
    return "\n".join(h_body), "\n".join(body_parts)


def main() -> None:
    root = Path(__file__).resolve().parents[1]

    statebar_dir = root / "img" / "img_statebar"
    music_dir = root / "img" / "img_music"
    pet_icon_dir = root / "img" / "img_pet" / "icons"

    statebar_map = {
        "battery_charge_fill": "battery-charge-fill.png",
        "battery_fill": "battery-fill.png",
        "battery_line": "battery-line.png",
        "battery_low_fill": "battery-low-fill.png",
        "bt": "bt.png",
        "lock": "lock.png",
        "music_note": "music.png",
        "clock": "rock.png",
        "unlock": "unlock.png",
        "volume": "volume.png",
        "wifi": "wifi.png",
    }

    music_map = {
        "music_prev": "\u4e0a\u4e00\u9996.png",
        "music_next": "\u4e0b\u4e00\u9996.png",
        "music_play": "\u64ad\u653e.png",
        "music_pause": "\u6682\u505c.png",
    }

    pet_map = {}
    for kind in ("hunger", "mood", "clean", "health"):
        for lv in range(4):
            name = f"pet_icon_{kind}_{lv}"
            pet_map[name] = f"{name}.png"

    sb_icons = [(n, statebar_dir / f, 16) for n, f in statebar_map.items()]
    mu_icons = [(n, music_dir / f, 20) for n, f in music_map.items()]
    pet_icons = [(n, pet_icon_dir / f, 20) for n, f in pet_map.items()]

    sb_h, sb_c = generate_c_file(sb_icons, "STATUS_BAR_ICONS_H")
    mu_h, mu_c = generate_c_file(mu_icons, "MUSIC_ICONS_H")
    pet_h, pet_c = generate_c_file(pet_icons, "PET_ICONS_H")

    sb_h_path = root / "components" / "xiaomiao_ui" / "status_bar_icons.h"
    sb_c_path = root / "components" / "xiaomiao_ui" / "status_bar_icons.c"
    mu_h_path = root / "components" / "xiaomiao_pages" / "music" / "music_icons.h"
    mu_c_path = root / "components" / "xiaomiao_pages" / "music" / "music_icons.c"
    pet_h_path = root / "components" / "xiaomiao_pages" / "pet_icons.h"
    pet_c_path = root / "components" / "xiaomiao_pages" / "pet_icons.c"

    sb_h_path.write_text(sb_h, encoding="utf-8")
    sb_c_path.write_text(sb_c, encoding="utf-8")
    mu_h_path.write_text(mu_h, encoding="utf-8")
    mu_c_path.write_text(mu_c, encoding="utf-8")
    pet_h_path.write_text(pet_h, encoding="utf-8")
    pet_c_path.write_text(pet_c, encoding="utf-8")

    print(f"Wrote {sb_h_path}")
    print(f"Wrote {sb_c_path}")
    print(f"Wrote {mu_h_path}")
    print(f"Wrote {mu_c_path}")
    print(f"Wrote {pet_h_path}")
    print(f"Wrote {pet_c_path}")


if __name__ == "__main__":
    main()
