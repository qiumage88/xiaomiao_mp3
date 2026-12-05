#!/usr/bin/env python3
"""Pack buff/emote sheets to RGB565 C arrays (black -> chroma 0x07E0)."""
from __future__ import annotations
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
FX = ROOT / "img" / "img_pet" / "fx"
OUT_H = ROOT / "components" / "xiaomiao_pages" / "pet_fx.h"
OUT_C = ROOT / "components" / "xiaomiao_pages" / "pet_fx.c"
CHROMA = 0x07E0  # LV_COLOR_CHROMA_KEY green


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def encode(im: Image.Image) -> bytes:
    im = im.convert("RGBA")
    w, h = im.size
    out = bytearray(w * h * 2)
    px = im.load()
    i = 0
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 16 or (r < 12 and g < 12 and b < 12):
                v = CHROMA
            else:
                v = rgb565(r, g, b)
                if v == CHROMA:
                    v = 0x07E1  # avoid accidental chroma
            out[i] = v & 0xFF
            out[i + 1] = (v >> 8) & 0xFF
            i += 2
    return bytes(out)


def c_array(name: str, data: bytes, w: int, h: int) -> str:
    lines = [f"const uint8_t {name}[{len(data)}] = {{"]
    row = []
    for i, b in enumerate(data):
        row.append(f"0x{b:02x}")
        if len(row) == 16:
            lines.append("    " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("    " + ", ".join(row) + ",")
    lines.append("};")
    lines.append("")
    lines.append(f"const int {name}_w = {w};")
    lines.append(f"const int {name}_h = {h};")
    return "\n".join(lines)


def main():
    buff = Image.open(FX / "buffs.png")
    emote = Image.open(FX / "emotes.png")
    bd = encode(buff)
    ed = encode(emote)

    header = '''/**
 * @file pet_fx.h
 * @brief Stardew-style buff icons + emote bubbles for the pet page.
 */
#pragma once

#include "lvgl.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_FX_CELL        16
#define PET_BUFF_COLS      12
#define PET_BUFF_ROWS      2
#define PET_BUFF_COUNT     (PET_BUFF_COLS * PET_BUFF_ROWS)
#define PET_EMOTE_FRAMES   4
#define PET_EMOTE_COUNT    16

typedef enum {
    PET_BUFF_FARM = 0,
    PET_BUFF_FISH,
    PET_BUFF_MINE,
    PET_BUFF_DIG,
    PET_BUFF_COFFEE,
    PET_BUFF_TREE,
    PET_BUFF_LIGHT,
    PET_BUFF_UNSTONE,
    PET_BUFF_MAGNET,
    PET_BUFF_SPEED,
    PET_BUFF_SHIELD,
    PET_BUFF_ATTACK,
    PET_BUFF_MONSTER,
    PET_BUFF_DARK,
    PET_BUFF_EYE,
    PET_BUFF_BURROW,
    PET_BUFF_LEVELUP,
    PET_BUFF_BUBBLE,
    PET_BUFF_SHADOW,
    PET_BUFF_WATER,
    PET_BUFF_SWORDS,
    PET_BUFF_GLOW,
    PET_BUFF_STINK,
    PET_BUFF_STINK2,
} pet_buff_id_t;

typedef enum {
    PET_EMOTE_SWEAT = 0,
    PET_EMOTE_QUESTION,
    PET_EMOTE_ANGRY,
    PET_EMOTE_BANG,
    PET_EMOTE_HEART,
    PET_EMOTE_SLEEP,
    PET_EMOTE_TEAR,
    PET_EMOTE_SMILE,
    PET_EMOTE_NO,
    PET_EMOTE_DOTS,
    PET_EMOTE_HOOK,
    PET_EMOTE_COIN,
    PET_EMOTE_GAME,
    PET_EMOTE_MUSIC,
    PET_EMOTE_BLUSH,
    PET_EMOTE_NONE = 15,
} pet_emote_id_t;

extern const uint8_t pet_fx_buffs[];
extern const int pet_fx_buffs_w;
extern const int pet_fx_buffs_h;
extern const uint8_t pet_fx_emotes[];
extern const int pet_fx_emotes_w;
extern const int pet_fx_emotes_h;

/** Blit one 16x16 buff into RGB565 canvas buffer (chroma skipped). */
void pet_fx_blit_buff(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_buff_id_t id);

/** Blit emote bubble frame (0..3) into canvas buffer. */
void pet_fx_blit_emote(lv_color_t *buf, int bw, int bh, int dx, int dy,
                       pet_emote_id_t id, int frame);

#ifdef __cplusplus
}
#endif
'''

    body = f'''#include "pet_fx.h"

{c_array("pet_fx_buffs", bd, buff.size[0], buff.size[1])}

{c_array("pet_fx_emotes", ed, emote.size[0], emote.size[1])}

static void blit_cell(lv_color_t *buf, int bw, int bh, int dx, int dy,
                      const uint8_t *sheet, int sw, int cell_x, int cell_y)
{{
    if (!buf || !sheet) {{
        return;
    }}
    const int cw = PET_FX_CELL;
    const int ch = PET_FX_CELL;
    for (int y = 0; y < ch; y++) {{
        int sy = cell_y * ch + y;
        int dy2 = dy + y;
        if ((unsigned)dy2 >= (unsigned)bh || (unsigned)sy >= (unsigned)pet_fx_buffs_h && sheet == pet_fx_buffs) {{
            /* bounds checked below per sheet height via sw path */
        }}
        if (dy2 < 0 || dy2 >= bh) {{
            continue;
        }}
        for (int x = 0; x < cw; x++) {{
            int sx = cell_x * cw + x;
            int dx2 = dx + x;
            if (dx2 < 0 || dx2 >= bw) {{
                continue;
            }}
            int pi = (sy * sw + sx) * 2;
            uint16_t raw = (uint16_t)sheet[pi] | ((uint16_t)sheet[pi + 1] << 8);
            if (raw == 0x07E0) {{
                continue;
            }}
            lv_color_t c;
            c.full = raw;
            buf[dy2 * bw + dx2] = c;
        }}
    }}
}}

void pet_fx_blit_buff(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_buff_id_t id)
{{
    if ((unsigned)id >= PET_BUFF_COUNT) {{
        return;
    }}
    int col = (int)id % PET_BUFF_COLS;
    int row = (int)id / PET_BUFF_COLS;
    blit_cell(buf, bw, bh, dx, dy, pet_fx_buffs, pet_fx_buffs_w, col, row);
}}

void pet_fx_blit_emote(lv_color_t *buf, int bw, int bh, int dx, int dy,
                       pet_emote_id_t id, int frame)
{{
    if ((unsigned)id >= PET_EMOTE_COUNT || id == PET_EMOTE_NONE) {{
        return;
    }}
    if (frame < 0) {{
        frame = 0;
    }}
    frame %= PET_EMOTE_FRAMES;
    blit_cell(buf, bw, bh, dx, dy, pet_fx_emotes, pet_fx_emotes_w, frame, (int)id);
}}
'''
    # Fix the messy blit_cell - rewrite cleaner in file after
    OUT_H.write_text(header, encoding="utf-8", newline="\n")
    # write cleaner C manually below via second write
    print("header", OUT_H)
    print("buff bytes", len(bd), "emote", len(ed))
    # store raw for second step
    (FX / "_buff.bin").write_bytes(bd)
    (FX / "_emote.bin").write_bytes(ed)
    (FX / "_meta.txt").write_text(f"{buff.size[0]} {buff.size[1]} {emote.size[0]} {emote.size[1]} {len(bd)} {len(ed)}\n", encoding="utf-8")
    print("bins ready")

if __name__ == "__main__":
    main()
