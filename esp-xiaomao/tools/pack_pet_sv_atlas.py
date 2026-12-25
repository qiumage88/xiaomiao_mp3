# -*- coding: utf-8 -*-
"""Crop Stardew Valley sheets into a compact RGB565 atlas for the pet life-sim."""
from __future__ import annotations

from pathlib import Path

from PIL import Image

ROOT = Path(r"d:/ESP32/xiaomao-main/esp-xiaomao")
SV = (
    Path(r"D:/ESP32/StardewValley-Assets-main/StardewValley-Assets-main")
    / "星露谷物语素材"
    / "星露谷物语素材"
    / "Stardew valley"
)
PAGES = ROOT / "components" / "xiaomiao_pages"
PREV = ROOT / "img" / "img_pet" / "sv_atlas"
PREV.mkdir(parents=True, exist_ok=True)

CHROMA = 0x07E0


def rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def encode_rgba(im: Image.Image, chroma_black: bool = True) -> bytes:
    im = im.convert("RGBA")
    w, h = im.size
    out = bytearray(w * h * 2)
    px = im.load()
    i = 0
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 16 or (chroma_black and r < 12 and g < 12 and b < 12):
                v = CHROMA
            else:
                v = rgb565(r, g, b)
                if v == CHROMA:
                    v = 0x07E1
            out[i] = v & 0xFF
            out[i + 1] = (v >> 8) & 0xFF
            i += 2
    return bytes(out)


def open_png(rel: str) -> Image.Image:
    p = SV / rel
    if not p.exists():
        raise FileNotFoundError(p)
    return Image.open(p).convert("RGBA")


def crop16(im: Image.Image, col: int, row: int, tw: int = 16, th: int = 16) -> Image.Image:
    x, y = col * tw, row * th
    return im.crop((x, y, x + tw, y + th))


def resize_nn(im: Image.Image, size: tuple[int, int]) -> Image.Image:
    return im.resize(size, Image.NEAREST)


def c_arr(name: str, data: bytes) -> str:
    lines = ["const uint8_t %s[%d] = {" % (name, len(data))]
    row: list[str] = []
    for b in data:
        row.append("0x%02x" % b)
        if len(row) == 16:
            lines.append("    " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("    " + ", ".join(row) + ",")
    lines.append("};")
    return "\n".join(lines)


# Sprite id order must match pet_sv_atlas.h enum.
SPRITE_NAMES = [
    # dirt
    "DIRT_DRY",
    "DIRT_WET",
    # crops: potato/tomato/wheat/corn x stages 0..5
    "CROP_POTATO_0",
    "CROP_POTATO_1",
    "CROP_POTATO_2",
    "CROP_POTATO_3",
    "CROP_POTATO_4",
    "CROP_POTATO_5",
    "CROP_TOMATO_0",
    "CROP_TOMATO_1",
    "CROP_TOMATO_2",
    "CROP_TOMATO_3",
    "CROP_TOMATO_4",
    "CROP_TOMATO_5",
    "CROP_WHEAT_0",
    "CROP_WHEAT_1",
    "CROP_WHEAT_2",
    "CROP_WHEAT_3",
    "CROP_WHEAT_4",
    "CROP_WHEAT_5",
    "CROP_CORN_0",
    "CROP_CORN_1",
    "CROP_CORN_2",
    "CROP_CORN_3",
    "CROP_CORN_4",
    "CROP_CORN_5",
    # items (16x16) — fish
    "IT_FISH_CARP",
    "IT_FISH_BREAM",
    "IT_FISH_CATFISH",
    "IT_FISH_TROUT",
    "IT_FISH_SALMON",
    "IT_FISH_SARDINE",
    "IT_FISH_TUNA",
    "IT_FISH_EEL",
    "IT_FISH_CRAB",
    "IT_FISH_LEGEND",
    # crops / seeds / products
    "IT_POTATO",
    "IT_TOMATO",
    "IT_WHEAT",
    "IT_CORN",
    "IT_SEED_POTATO",
    "IT_SEED_TOMATO",
    "IT_SEED_WHEAT",
    "IT_SEED_CORN",
    "IT_EGG",
    "IT_MILK",
    "IT_SAUCE",
    "IT_OIL",
    "IT_SPICE",
    "IT_DISH_GRILL",
    "IT_DISH_SOUP",
    "IT_DISH_SEA_RICE",
    "IT_DISH_TOMATO_EGG",
    "IT_DISH_MILK_PORRIDGE",
    "IT_DISH_CORN_SOUP",
    # animals (16x16)
    "CHICKEN",
    "COW",
    # tools / ui
    "TOOL_HOE",
    "TOOL_CAN",
    "TOOL_ROD",
    "FISH_BAR",
    "FISH_MARKER",
    "STAR",
    "MOUSE",
    "HAND",
    # buildings (scaled small)
    "COOP",
    "BARN",
]


def build_sprites() -> list[tuple[str, Image.Image]]:
    crops = open_png("TileSheets/crops..png")
    objs = open_png("Maps/springobjects..png")
    dirt = open_png("TerrainFeatures/hoeDirt..png")
    chicken = open_png("Animals/White Chicken..png")
    cow = open_png("Animals/Brown Cow..png")
    tools = open_png("TileSheets/tools..png")
    cursors = open_png("LooseSprites/Cursors..png")
    coop = open_png("Buildings/Coop..png")
    barn = open_png("Buildings/Barn..png")

    out: list[tuple[str, Image.Image]] = []

    # hoeDirt 8x4 of 16x16. Center fill tiles (not the isolated blob at 0,0).
    out.append(("DIRT_DRY", crop16(dirt, 2, 1)))
    out.append(("DIRT_WET", crop16(dirt, 6, 1)))

    # crops.png: each crop is 8 frames of 16x32. Two crops per 32px row.
    # left strip cols 0-7, right strip cols 8-15.
    # potato=right row1, tomato=left row3, wheat=right row5, corn=right row7.
    crop_src = {
        "POTATO": (8, 1),
        "TOMATO": (0, 3),
        "WHEAT": (8, 5),
        "CORN": (8, 7),
    }
    def frame_opaque(im: Image.Image) -> int:
        n = 0
        for r, g, b, a in im.convert("RGBA").getdata():
            if a >= 16 and not (r < 12 and g < 12 and b < 12):
                n += 1
        return n

    for name, (col0, row) in crop_src.items():
        frames: list[Image.Image] = []
        for f in range(8):
            x = (col0 + f) * 16
            y = row * 32
            im = crops.crop((x, y, x + 16, y + 32))
            if frame_opaque(im) > 0:
                frames.append(im)
        if len(frames) < 6:
            raise SystemExit("%s has only %d visible frames" % (name, len(frames)))
        # 6 growth stages across visible frames (skip empty tail frames).
        n = len(frames)
        picks = [int(round(i * (n - 1) / 5.0)) for i in range(6)]
        for st, idx in enumerate(picks):
            out.append(("CROP_%s_%d" % (name, st), frames[idx]))

    # springobjects 16x16 — pick distinctive fish / food tiles
    # (col, row) approx; variety matters more than exact wiki index.
    fish_tiles = [
        (0, 5),   # carp-ish
        (1, 5),
        (2, 5),
        (3, 5),
        (4, 5),
        (5, 5),
        (6, 5),
        (7, 5),
        (8, 5),
        (9, 5),
    ]
    fish_names = [
        "IT_FISH_CARP",
        "IT_FISH_BREAM",
        "IT_FISH_CATFISH",
        "IT_FISH_TROUT",
        "IT_FISH_SALMON",
        "IT_FISH_SARDINE",
        "IT_FISH_TUNA",
        "IT_FISH_EEL",
        "IT_FISH_CRAB",
        "IT_FISH_LEGEND",
    ]
    for name, (c, r) in zip(fish_names, fish_tiles):
        out.append((name, crop16(objs, c, r)))

    item_tiles = {
        "IT_POTATO": (0, 12),
        "IT_TOMATO": (1, 12),
        "IT_WHEAT": (2, 12),
        "IT_CORN": (3, 12),
        "IT_SEED_POTATO": (0, 10),
        "IT_SEED_TOMATO": (1, 10),
        "IT_SEED_WHEAT": (2, 10),
        "IT_SEED_CORN": (3, 10),
        "IT_EGG": (4, 11),
        "IT_MILK": (5, 11),
        "IT_SAUCE": (6, 13),
        "IT_OIL": (7, 13),
        "IT_SPICE": (8, 13),
        "IT_DISH_GRILL": (10, 14),
        "IT_DISH_SOUP": (11, 14),
        "IT_DISH_SEA_RICE": (12, 14),
        "IT_DISH_TOMATO_EGG": (13, 14),
        "IT_DISH_MILK_PORRIDGE": (14, 14),
        "IT_DISH_CORN_SOUP": (15, 14),
    }
    for name, (c, r) in item_tiles.items():
        out.append((name, crop16(objs, c, r)))

    out.append(("CHICKEN", resize_nn(chicken.crop((0, 0, 16, 16)), (16, 16))))
    out.append(("COW", resize_nn(cow.crop((0, 0, 32, 32)), (16, 16))))

    # tools: hoe / can / rod — sample left columns
    out.append(("TOOL_HOE", resize_nn(tools.crop((0, 0, 16, 16)), (16, 16))))
    out.append(("TOOL_CAN", resize_nn(tools.crop((32, 0, 48, 16)), (16, 16))))
    out.append(("TOOL_ROD", resize_nn(tools.crop((80, 0, 96, 16)), (16, 16))))

    # fishing UI pieces from Cursors — green bar strip + fish marker
    bar = cursors.crop((610, 40, 610 + 24, 40 + 8)).resize((24, 8), Image.NEAREST)
    marker = cursors.crop((614, 0, 614 + 12, 12)).resize((12, 12), Image.NEAREST)
    star = cursors.crop((338, 400, 338 + 10, 400 + 10)).resize((8, 8), Image.NEAREST)
    mouse = cursors.crop((0, 0, 16, 16))
    hand = cursors.crop((32, 0, 48, 16))
    out.append(("FISH_BAR", bar))
    out.append(("FISH_MARKER", marker))
    out.append(("STAR", star))
    out.append(("MOUSE", mouse))
    out.append(("HAND", hand))

    out.append(("COOP", resize_nn(coop, (32, 40))))
    out.append(("BARN", resize_nn(barn, (36, 40))))

    # Validate order
    names = [n for n, _ in out]
    if names != SPRITE_NAMES:
        missing = set(SPRITE_NAMES) - set(names)
        extra = set(names) - set(SPRITE_NAMES)
        raise SystemExit("sprite order mismatch missing=%s extra=%s" % (missing, extra))
    return out


def main() -> None:
    sprites = build_sprites()
    blobs: list[bytes] = []
    metas: list[tuple[int, int, int]] = []  # offset, w, h
    offset = 0
    total = 0
    for name, im in sprites:
        data = encode_rgba(im, chroma_black=True)
        w, h = im.size
        metas.append((offset, w, h))
        blobs.append(data)
        offset += len(data)
        total += len(data)
        im.save(PREV / ("%s.png" % name.lower()))
        print("%s %dx%d %dB" % (name, w, h, len(data)))

    atlas = b"".join(blobs)
    print("ATLAS total", len(atlas), "bytes", "(%.1f KB)" % (len(atlas) / 1024.0))

    h_lines = [
        "/**",
        " * @file pet_sv_atlas.h",
        " * @brief Compact Stardew-derived RGB565 sprites for pet life-sim.",
        " * Auto-generated by tools/pack_pet_sv_atlas.py — do not edit.",
        " */",
        "#pragma once",
        "",
        '#include "lvgl.h"',
        "",
        "#include <stdint.h>",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        "#define PET_SV_CHROMA  0x07E0u",
        "",
        "typedef enum {",
    ]
    for i, name in enumerate(SPRITE_NAMES):
        comma = "," if i + 1 < len(SPRITE_NAMES) else ""
        h_lines.append("    PET_SV_%s = %d%s" % (name, i, comma))
    h_lines += [
        "} pet_sv_id_t;",
        "",
        "#define PET_SV_COUNT  %d" % len(SPRITE_NAMES),
        "",
        "typedef struct {",
        "    uint16_t offset;",
        "    uint8_t w;",
        "    uint8_t h;",
        "} pet_sv_sprite_t;",
        "",
        "extern const uint8_t pet_sv_atlas[];",
        "extern const pet_sv_sprite_t pet_sv_sprites[PET_SV_COUNT];",
        "",
        "/** Blit sprite onto RGB565 buffer (chroma skipped). */",
        "void pet_sv_blit(lv_color_t *buf, int bw, int bh,",
        "                 int dx, int dy, pet_sv_id_t id);",
        "",
        "/** Map pet_life item id → atlas icon (or -1). */",
        "int pet_sv_icon_for_item(uint8_t item_id);",
        "",
        "/** Crop stage sprite for seed id + stage 1..6 (0 empty → dirt). */",
        "pet_sv_id_t pet_sv_crop_sprite(uint8_t seed_id, uint8_t stage);",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ]
    (PAGES / "pet_sv_atlas.h").write_text("\n".join(h_lines), encoding="utf-8")

    c_lines = [
        '#include "pet_sv_atlas.h"',
        "",
        '#include "pet_life.h"',
        "",
        c_arr("pet_sv_atlas", atlas),
        "",
        "const pet_sv_sprite_t pet_sv_sprites[PET_SV_COUNT] = {",
    ]
    for off, w, h in metas:
        c_lines.append("    { %du, %du, %du }," % (off, w, h))
    c_lines += [
        "};",
        "",
        "void pet_sv_blit(lv_color_t *buf, int bw, int bh,",
        "                 int dx, int dy, pet_sv_id_t id)",
        "{",
        "    if (!buf || (unsigned)id >= PET_SV_COUNT) {",
        "        return;",
        "    }",
        "    const pet_sv_sprite_t *sp = &pet_sv_sprites[id];",
        "    const uint8_t *src = &pet_sv_atlas[sp->offset];",
        "    for (int y = 0; y < sp->h; y++) {",
        "        int dy2 = dy + y;",
        "        if (dy2 < 0 || dy2 >= bh) {",
        "            continue;",
        "        }",
        "        for (int x = 0; x < sp->w; x++) {",
        "            int dx2 = dx + x;",
        "            if (dx2 < 0 || dx2 >= bw) {",
        "                continue;",
        "            }",
        "            int pi = (y * sp->w + x) * 2;",
        "            uint16_t raw = (uint16_t)src[pi] | ((uint16_t)src[pi + 1] << 8);",
        "            if (raw == PET_SV_CHROMA) {",
        "                continue;",
        "            }",
        "            buf[dy2 * bw + dx2].full = raw;",
        "        }",
        "    }",
        "}",
        "",
        "int pet_sv_icon_for_item(uint8_t item_id)",
        "{",
        "    switch (item_id) {",
        "    case PET_IT_FISH_CARP: return PET_SV_IT_FISH_CARP;",
        "    case PET_IT_FISH_BREAM: return PET_SV_IT_FISH_BREAM;",
        "    case PET_IT_FISH_CATFISH: return PET_SV_IT_FISH_CATFISH;",
        "    case PET_IT_FISH_TROUT: return PET_SV_IT_FISH_TROUT;",
        "    case PET_IT_FISH_SALMON: return PET_SV_IT_FISH_SALMON;",
        "    case PET_IT_FISH_SARDINE: return PET_SV_IT_FISH_SARDINE;",
        "    case PET_IT_FISH_TUNA: return PET_SV_IT_FISH_TUNA;",
        "    case PET_IT_FISH_EEL: return PET_SV_IT_FISH_EEL;",
        "    case PET_IT_FISH_CRAB: return PET_SV_IT_FISH_CRAB;",
        "    case PET_IT_FISH_LEGEND: return PET_SV_IT_FISH_LEGEND;",
        "    case PET_IT_POTATO: return PET_SV_IT_POTATO;",
        "    case PET_IT_TOMATO: return PET_SV_IT_TOMATO;",
        "    case PET_IT_WHEAT: return PET_SV_IT_WHEAT;",
        "    case PET_IT_CORN: return PET_SV_IT_CORN;",
        "    case PET_IT_SEED_POTATO: return PET_SV_IT_SEED_POTATO;",
        "    case PET_IT_SEED_TOMATO: return PET_SV_IT_SEED_TOMATO;",
        "    case PET_IT_SEED_WHEAT: return PET_SV_IT_SEED_WHEAT;",
        "    case PET_IT_SEED_CORN: return PET_SV_IT_SEED_CORN;",
        "    case PET_IT_EGG: return PET_SV_IT_EGG;",
        "    case PET_IT_MILK: return PET_SV_IT_MILK;",
        "    case PET_IT_SAUCE: return PET_SV_IT_SAUCE;",
        "    case PET_IT_OIL: return PET_SV_IT_OIL;",
        "    case PET_IT_SPICE: return PET_SV_IT_SPICE;",
        "    case PET_IT_DISH_GRILL: return PET_SV_IT_DISH_GRILL;",
        "    case PET_IT_DISH_SOUP: return PET_SV_IT_DISH_SOUP;",
        "    case PET_IT_DISH_SEA_RICE: return PET_SV_IT_DISH_SEA_RICE;",
        "    case PET_IT_DISH_TOMATO_EGG: return PET_SV_IT_DISH_TOMATO_EGG;",
        "    case PET_IT_DISH_MILK_PORRIDGE: return PET_SV_IT_DISH_MILK_PORRIDGE;",
        "    case PET_IT_DISH_CORN_SOUP: return PET_SV_IT_DISH_CORN_SOUP;",
        "    default: return -1;",
        "    }",
        "}",
        "",
        "pet_sv_id_t pet_sv_crop_sprite(uint8_t seed_id, uint8_t stage)",
        "{",
        "    int st = (int)stage - 1;",
        "    if (st < 0) st = 0;",
        "    if (st > 5) st = 5;",
        "    switch (seed_id) {",
        "    case PET_IT_SEED_POTATO: return (pet_sv_id_t)(PET_SV_CROP_POTATO_0 + st);",
        "    case PET_IT_SEED_TOMATO: return (pet_sv_id_t)(PET_SV_CROP_TOMATO_0 + st);",
        "    case PET_IT_SEED_WHEAT:  return (pet_sv_id_t)(PET_SV_CROP_WHEAT_0 + st);",
        "    case PET_IT_SEED_CORN:   return (pet_sv_id_t)(PET_SV_CROP_CORN_0 + st);",
        "    default: return PET_SV_CROP_POTATO_0;",
        "    }",
        "}",
        "",
    ]
    (PAGES / "pet_sv_atlas.c").write_text("\n".join(c_lines), encoding="utf-8")
    print("wrote", PAGES / "pet_sv_atlas.c")


if __name__ == "__main__":
    main()
