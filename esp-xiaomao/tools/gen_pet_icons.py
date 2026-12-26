#!/usr/bin/env python3
"""Generate crisp 16x16 full-colour pet HUD icons + C blitter.

The icons are pixel art (RGBA previews under img/img_pet/icons/hud_*.png) and
are packed into `pet_icons.c` as RGB565 chroma-keyed (0x07E0) bitmaps.
"""
from __future__ import annotations

from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
PNG_DIR = ROOT / "img" / "img_pet" / "icons"
OUT_C = ROOT / "components" / "xiaomiao_pages" / "pet_icons.c"
OUT_H = ROOT / "components" / "xiaomiao_pages" / "pet_icons.h"
CHROMA = 0x07E0

# Palette shared by the icon maps: char -> RGBA
PAL = {
    "o": (78, 52, 46, 255),      # dark outline
    "W": (255, 255, 255, 255),   # rice / cross white
    "s": (224, 224, 224, 255),   # rice shade
    "N": (27, 94, 32, 255),      # nori dark green
    "n": (56, 142, 60, 255),     # nori shine
    "R": (255, 92, 138, 255),    # heart pink
    "H": (255, 209, 220, 255),   # heart highlight
    "D": (214, 51, 108, 255),    # heart shade
    "O": (74, 20, 140, 255),     # bolt outline (deep purple)
    "Y": (255, 213, 79, 255),    # bolt yellow
    "y": (255, 179, 0, 255),     # bolt amber shade
    "L": (255, 249, 196, 255),   # bolt highlight
    "B": (41, 182, 246, 255),    # water blue
    "b": (2, 136, 209, 255),     # water shade
    "w": (179, 229, 252, 255),   # water highlight
    "d": (13, 71, 161, 255),     # water outline
    "G": (102, 187, 106, 255),   # health green
    "g": (56, 142, 60, 255),     # health green shade
    "h": (178, 223, 138, 255),   # health highlight
    "E": (27, 94, 32, 255),      # health outline
}

# 16x16 pixel maps, one string per row.
ICONS = {
    "hunger": [
        "................",
        "......oooo......",
        ".....oWWWWo.....",
        "....oWWWWWWo....",
        "....oWWWWsWo....",
        "...oWWWWWWsWo...",
        "...oWWWWWWsWo...",
        "..oWWWWWWWsWWo..",
        "..oWWWWWWWsWWo..",
        "..oWWWNNnNWWWo..",
        "..oWWWNNnNWWWo..",
        "..oWWWNNnNWWWo..",
        "..oWWWNNnNWWWo..",
        "..oooooooooooo..",
        "................",
        "................",
    ],
    "mood": [
        "................",
        "..ooo.....ooo...",
        ".oRRRo...oRRRo..",
        "oRRHRRo.oRRRRRo.",
        "oRHRRRRoRRRRRRo.",
        "oRHRRRRRRRRRRRo.",
        "oRRRRRRRRRRRRDo.",
        ".oRRRRRRRRRRDo..",
        "..oRRRRRRRRDo...",
        "...oRRRRRRDo....",
        "....oRRRRDo.....",
        ".....oRRDo......",
        "......oDo.......",
        ".......o........",
        "................",
        "................",
    ],
    "stamina": [
        "................",
        ".......OOOO.....",
        "......OYYLYO....",
        ".....OYYLYO.....",
        "....OYYLYO......",
        "...OYYLYO.......",
        "..OYYYYOOOO.....",
        "..OYYYYYYYO.....",
        "..OOOOOYYYO.....",
        "......OYYO......",
        ".....OYYYO......",
        "....OYYyO.......",
        "...OYYyO........",
        "..OYYO..........",
        "..OOO...........",
        "................",
    ],
    "clean": [
        "................",
        ".......dd.......",
        "......dwBd......",
        "......dwBd......",
        ".....dwBBBd.....",
        ".....dwBBBd.....",
        "....dwBBBBBd....",
        "...dwBBBBBBd....",
        "...dwBBBBBBd....",
        "..dwBBBBBBBBd...",
        "..dwBBBBBBBBd...",
        "..dBBBBBBBBBBd..",
        "...dBBBBBBBbd...",
        "....dBBBBBbd....",
        ".....dddddd.....",
        "................",
    ],
    "health": [
        "................",
        "..EEEEEEEEEEEE..",
        ".EhhGGGGGGGGggE.",
        ".EhGGGGWWGGGGgE.",
        ".EGGGGGWWGGGGgE.",
        ".EGGGGGWWGGGGgE.",
        ".EGGWWWWWWWWGgE.",
        ".EGGWWWWWWWWGgE.",
        ".EGGWWWWWWWWGgE.",
        ".EGGWWWWWWWWGgE.",
        ".EGGGGGWWGGGGgE.",
        ".EGGGGGWWGGGGgE.",
        ".EGGGGGWWGGGGgE.",
        ".EGgggggggggggE.",
        "..EEEEEEEEEEEE..",
        "................",
    ],
}


def rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def parse(name: str) -> list[bytes]:
    rows = ICONS[name]
    if len(rows) != 16:
        raise SystemExit(f"{name}: expected 16 rows, got {len(rows)}")
    data = bytearray()
    for ri, row in enumerate(rows):
        if len(row) != 16:
            raise SystemExit(f"{name} row {ri}: len {len(row)} != 16")
        for ch in row:
            if ch == ".":
                v = CHROMA
            else:
                if ch not in PAL:
                    raise SystemExit(f"{name}: unknown palette char {ch!r}")
                r, g, b, _a = PAL[ch]
                v = rgb565(r, g, b)
                if v == CHROMA:
                    v = 0x07E1
            data.append(v & 0xFF)
            data.append((v >> 8) & 0xFF)
    return [bytes(data)]  # one frame per icon


def preview(name: str) -> Image.Image:
    im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    for y, row in enumerate(ICONS[name]):
        for x, ch in enumerate(row):
            if ch != ".":
                im.putpixel((x, y), PAL[ch])
    return im


def c_array(name: str, data: bytes) -> str:
    lines = [f"const uint8_t {name}[{len(data)}] = {{"]
    row: list[str] = []
    for b in data:
        row.append(f"0x{b:02x}")
        if len(row) == 16:
            lines.append("    " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("    " + ", ".join(row) + ",")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    names = ["hunger", "mood", "stamina", "clean", "health"]
    PNG_DIR.mkdir(parents=True, exist_ok=True)
    blobs = {n: parse(n)[0] for n in names}
    for n in names:
        p = PNG_DIR / f"hud_{n}.png"
        preview(n).save(p)
        print("wrote", p.name)

    hdr = '''/**
 * @file pet_icons.h
 * @brief 16x16 pixel-art HUD stat icons (RGB565 chroma-keyed).
 * Auto-generated by tools/gen_pet_icons.py - do not edit manually.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PET_HUD_ICON_W 16
#define PET_HUD_ICON_H 16

typedef enum {
    PET_HUD_ICON_HUNGER = 0,
    PET_HUD_ICON_MOOD,
    PET_HUD_ICON_STAMINA,
    PET_HUD_ICON_CLEAN,
    PET_HUD_ICON_HEALTH,
    PET_HUD_ICON_COUNT
} pet_hud_icon_t;

/** Blit a 16x16 stat icon onto an RGB565 buffer (chroma 0x07E0 skipped). */
void pet_icon_blit(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_hud_icon_t id);

#ifdef __cplusplus
}
#endif
'''
    OUT_H.write_text(hdr, encoding="utf-8", newline="\n")

    arrs = []
    for n in names:
        arrs.append(c_array(f"pet_icon_{n}_map", blobs[n]))

    c = f'''#include "pet_icons.h"

#include <stdint.h>

{chr(10).join(arrs)}

static const uint8_t *const s_icon_maps[PET_HUD_ICON_COUNT] = {{
    pet_icon_hunger_map,
    pet_icon_mood_map,
    pet_icon_stamina_map,
    pet_icon_clean_map,
    pet_icon_health_map,
}};

void pet_icon_blit(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_hud_icon_t id)
{{
    if (!buf || (unsigned)id >= PET_HUD_ICON_COUNT) {{
        return;
    }}
    const uint8_t *src = s_icon_maps[id];
    for (int y = 0; y < PET_HUD_ICON_H; y++) {{
        int ty = dy + y;
        if (ty < 0 || ty >= bh) {{
            continue;
        }}
        for (int x = 0; x < PET_HUD_ICON_W; x++) {{
            int tx = dx + x;
            if (tx < 0 || tx >= bw) {{
                continue;
            }}
            int pi = (y * PET_HUD_ICON_W + x) * 2;
            uint16_t raw = (uint16_t)src[pi] | ((uint16_t)src[pi + 1] << 8);
            if (raw == 0x07E0u) {{
                continue;
            }}
            buf[ty * bw + tx].full = raw;
        }}
    }}
}}
'''
    OUT_C.write_text(c, encoding="utf-8", newline="\n")
    print("wrote", OUT_C.name, OUT_H.name)


if __name__ == "__main__":
    main()
