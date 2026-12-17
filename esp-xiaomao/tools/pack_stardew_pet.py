# -*- coding: utf-8 -*-
"""Pack Stardew Valley assets into pet_fx / pet_scenes / HUD icons."""
from __future__ import annotations
from pathlib import Path
from PIL import Image, ImageEnhance

ROOT = Path(r"d:/ESP32/xiaomao-main/esp-xiaomao")
SV = Path(r"D:/ESP32/StardewValley-Assets-main/StardewValley-Assets-main") / "星露谷物语素材" / "星露谷物语素材" / "Stardew valley"
PAGES = ROOT / "components" / "xiaomiao_pages"
FX_DIR = ROOT / "img" / "img_pet" / "fx"
FX_DIR.mkdir(parents=True, exist_ok=True)

CHROMA = 0x07E0
W, H = 160, 128


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def encode_rgba(im: Image.Image, chroma_black=True) -> bytes:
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


def arr(name, data):
    lines = ["const uint8_t %s[%d] = {" % (name, len(data))]
    row = []
    for b in data:
        row.append("0x%02x" % b)
        if len(row) == 16:
            lines.append("    " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("    " + ", ".join(row) + ",")
    lines.append("};")
    return "\n".join(lines)


def open_png(rel):
    p = SV / rel
    if not p.exists():
        raise FileNotFoundError(p)
    return Image.open(p).convert("RGBA")


def crop_scale(im, box, size):
    return im.crop(box).resize(size, Image.NEAREST)


def compose_scenes():
    daybg = open_png("LooseSprites/daybg..png")
    nightbg = open_png("LooseSprites/nightbg..png")
    farm = open_png("Maps/FarmhouseTiles..png")
    town = open_png("Maps/spring_town..png")
    indoors = open_png("Maps/townInterior..png")
    town_in = open_png("Maps/TownIndoors..png")
    outdoors = open_png("Maps/spring_outdoorsTileSheet..png")

    scenes = {}

    # HOME: farmhouse interior (dense furniture region)
    home = crop_scale(farm, (256, 320, 256 + 160, 320 + 128), (W, H))
    scenes["home"] = home

    # SLEEP: night sky bg + farmhouse bed area darkened
    sleep = nightbg.resize((W, H), Image.NEAREST)
    room = crop_scale(farm, (256, 320, 256 + 160, 320 + 128), (W, H))
    room = ImageEnhance.Brightness(room).enhance(0.45)
    sleep = Image.blend(sleep.convert("RGBA"), room, 0.65)
    scenes["sleep"] = sleep

    # SCHOOL: dense townInterior band (desks / boards)
    school = crop_scale(indoors, (0, 768, 160, 768 + 128), (W, H))
    scenes["school"] = school

    # SHOP: spring town street / storefront
    shop = crop_scale(town, (32, 192, 32 + 160, 192 + 128), (W, H))
    scenes["shop"] = shop

    # PARK: lush outdoors tiles
    park = crop_scale(outdoors, (32, 896, 32 + 160, 896 + 128), (W, H))
    scenes["park"] = park

    # Optional nicer indoor shop if town crop is sparse
    if np_alive(shop) < 0.5:
        shop = crop_scale(town_in, (0, 192, 160, 192 + 128), (W, H))
        scenes["shop"] = shop

    out = {}
    for k, im in scenes.items():
        path = FX_DIR / ("scene_%s.png" % k)
        im.convert("RGBA").save(path)
        out[k] = encode_rgba(im.convert("RGBA"), chroma_black=False)
        print("scene", k, path, len(out[k]), "alive", round(np_alive(im), 3))
    return out


def np_alive(im):
    import numpy as np
    a = np.array(im.convert("RGBA"))
    rgb = a[:, :, :3].astype(int)
    alpha = a[:, :, 3]
    return float(((alpha > 200) & (rgb.max(axis=2) > 25)).mean())


def pack_fx_sheets():
    buff = open_png("TileSheets/BuffsIcons..png")
    emote = open_png("TileSheets/emotes..png")
    buff.save(FX_DIR / "buffs.png")
    emote.save(FX_DIR / "emotes.png")
    return encode_rgba(buff), buff.size, encode_rgba(emote), emote.size


def make_hud_icons():
    """Build 20x20 TRUE_COLOR icons for hunger/energy/stamina/health x 4 levels."""
    objs = open_png("Maps/springobjects..png")
    buffs = open_png("TileSheets/BuffsIcons..png")
    emotes = open_png("TileSheets/emotes..png")
    cursors = open_png("LooseSprites/Cursors..png")

    # object tiles are 16x16 in springobjects
    def obj(col, row):
        x, y = col * 16, row * 16
        return objs.crop((x, y, x + 16, y + 16)).resize((20, 20), Image.NEAREST)

    def buff(idx):
        col, row = idx % 12, idx // 12
        x, y = col * 16, row * 16
        return buffs.crop((x, y, x + 16, y + 16)).resize((20, 20), Image.NEAREST)

    def emote_still(row):
        # frame 1 of emote row
        return emotes.crop((16, row * 16, 32, row * 16 + 16)).resize((20, 20), Image.NEAREST)

    # Hunger: cooked food / salad-ish — springobjects has many foods; use approx popular tile
    # Energy: coffee buff (4) or energy
    # Stamina: speed buff (9) / dig
    # Health: heart emote (row 4)
    # Hunger: food; Energy: coffee buff; Stamina: farm buff; Health: shield buff
    bases = {
        "hunger": obj(19, 13),
        "energy": buff(4),
        "stamina": buff(0),
        "health": buff(10),
    }

    icons = {}
    for kind, base in bases.items():
        for lv in range(4):
            im = base.copy()
            # dim for lower levels
            factor = [0.35, 0.55, 0.78, 1.0][lv]
            im = ImageEnhance.Brightness(im).enhance(factor)
            # ensure opaque pixels stay; black -> chroma when encoding
            data = encode_rgba(im, chroma_black=True)
            icons[(kind, lv)] = (im, data)
            im.save(FX_DIR / ("hud_%s_%d.png" % (kind, lv)))
    return icons


def write_pet_fx(bd, bsz, ed, esz):
    # keep existing header; rewrite .c arrays + blit (reuse previous blit code)
    header = (PAGES / "pet_fx.h").read_text(encoding="utf-8")
    # ensure header exists
    c = []
    c.append('#include "pet_fx.h"')
    c.append("")
    c.append(arr("pet_fx_buffs", bd))
    c.append("")
    c.append("const int pet_fx_buffs_w = %d;" % bsz[0])
    c.append("const int pet_fx_buffs_h = %d;" % bsz[1])
    c.append("")
    c.append(arr("pet_fx_emotes", ed))
    c.append("")
    c.append("const int pet_fx_emotes_w = %d;" % esz[0])
    c.append("const int pet_fx_emotes_h = %d;" % esz[1])
    c.append("")
    c.append(r'''
static void blit_cell(lv_color_t *buf, int bw, int bh, int dx, int dy,
                      const uint8_t *sheet, int sw, int sh, int cell_x, int cell_y)
{
    if (!buf || !sheet) {
        return;
    }
    const int cw = PET_FX_CELL;
    const int ch = PET_FX_CELL;
    for (int y = 0; y < ch; y++) {
        int sy = cell_y * ch + y;
        int dy2 = dy + y;
        if (sy < 0 || sy >= sh || dy2 < 0 || dy2 >= bh) {
            continue;
        }
        for (int x = 0; x < cw; x++) {
            int sx = cell_x * cw + x;
            int dx2 = dx + x;
            if (sx < 0 || sx >= sw || dx2 < 0 || dx2 >= bw) {
                continue;
            }
            int pi = (sy * sw + sx) * 2;
            uint16_t raw = (uint16_t)sheet[pi] | ((uint16_t)sheet[pi + 1] << 8);
            if (raw == 0x07E0) {
                continue;
            }
            lv_color_t c;
            c.full = raw;
            buf[dy2 * bw + dx2] = c;
        }
    }
}

void pet_fx_blit_buff(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_buff_id_t id)
{
    if ((unsigned)id >= (unsigned)PET_BUFF_COUNT) {
        return;
    }
    int col = (int)id % PET_BUFF_COLS;
    int row = (int)id / PET_BUFF_COLS;
    blit_cell(buf, bw, bh, dx, dy, pet_fx_buffs, pet_fx_buffs_w, pet_fx_buffs_h, col, row);
}

void pet_fx_blit_emote(lv_color_t *buf, int bw, int bh, int dx, int dy,
                       pet_emote_id_t id, int frame)
{
    if (id == (pet_emote_id_t)PET_EMOTE_NONE || (unsigned)id >= (unsigned)PET_EMOTE_COUNT) {
        return;
    }
    if (frame < 0) {
        frame = 0;
    }
    frame %= PET_EMOTE_FRAMES;
    blit_cell(buf, bw, bh, dx, dy, pet_fx_emotes, pet_fx_emotes_w, pet_fx_emotes_h,
              frame, (int)id);
}
'''.strip())
    (PAGES / "pet_fx.c").write_bytes(("\n".join(c) + "\n").encode("utf-8"))
    print("wrote pet_fx.c", (PAGES / "pet_fx.c").stat().st_size)


def write_scenes(scenes_bin: dict):
    order = ["home", "sleep", "school", "shop", "park"]
    h = r'''/**
 * @file pet_scenes.h
 * @brief Full-screen (160x128) pet life scenes (Stardew tiles).
 */
#pragma once

#include "lvgl.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PET_SCENE_HOME = 0,
    PET_SCENE_SLEEP,
    PET_SCENE_SCHOOL,
    PET_SCENE_SHOP,
    PET_SCENE_PARK,
    PET_SCENE_COUNT
} pet_scene_id_t;

bool pet_scenes_init(void);
void pet_scenes_deinit(void);
lv_obj_t *pet_scenes_attach(lv_obj_t *scr);
void pet_scenes_show(pet_scene_id_t id, int frame);
pet_scene_id_t pet_scenes_current(void);

#ifdef __cplusplus
}
#endif
'''
    (PAGES / "pet_scenes.h").write_text(h, encoding="utf-8", newline="\n")

    parts = ['#include "pet_scenes.h"', '#include "esp_heap_caps.h"', '#include "esp_log.h"',
             '#include <string.h>', '', 'static const char *TAG = "pet_scenes";',
             '#define SC_W 160', '#define SC_H 128',
             '#define SC_BYTES ((size_t)SC_W * (size_t)SC_H * sizeof(lv_color_t))', '']
    for name in order:
        parts.append(arr("pet_scene_%s_map" % name, scenes_bin[name]))
        parts.append("")
    # descriptors
    for name in order:
        parts.append(
            "static const lv_img_dsc_t pet_scene_%s_dsc = {\n"
            "    .header.cf = LV_IMG_CF_TRUE_COLOR,\n"
            "    .header.always_zero = 0,\n"
            "    .header.reserved = 0,\n"
            "    .header.w = SC_W,\n"
            "    .header.h = SC_H,\n"
            "    .data_size = %d,\n"
            "    .data = pet_scene_%s_map,\n"
            "};\n" % (name, len(scenes_bin[name]), name)
        )
    parts.append("static const lv_img_dsc_t *const s_scene_dsc[PET_SCENE_COUNT] = {")
    for name in order:
        parts.append("    &pet_scene_%s_dsc," % name)
    parts.append("};")
    parts.append(r'''
static lv_obj_t *s_img;
static pet_scene_id_t s_cur = PET_SCENE_COUNT;

bool pet_scenes_init(void)
{
    return true;
}

void pet_scenes_deinit(void)
{
    s_img = NULL;
    s_cur = PET_SCENE_COUNT;
}

lv_obj_t *pet_scenes_attach(lv_obj_t *scr)
{
    if (!scr) {
        return NULL;
    }
    s_img = lv_img_create(scr);
    lv_img_set_src(s_img, s_scene_dsc[PET_SCENE_HOME]);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_set_size(s_img, SC_W, SC_H);
    lv_obj_clear_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_background(s_img);
    s_cur = PET_SCENE_HOME;
    ESP_LOGI(TAG, "stardew scenes ready");
    return s_img;
}

void pet_scenes_show(pet_scene_id_t id, int frame)
{
    (void)frame;
    if (!s_img || id >= PET_SCENE_COUNT) {
        return;
    }
    if (id == s_cur) {
        return;
    }
    s_cur = id;
    lv_img_set_src(s_img, s_scene_dsc[id]);
}

pet_scene_id_t pet_scenes_current(void)
{
    return s_cur;
}
'''.strip())
    (PAGES / "pet_scenes.c").write_bytes(("\n".join(parts) + "\n").encode("utf-8"))
    print("wrote pet_scenes.c", (PAGES / "pet_scenes.c").stat().st_size)


def write_hud_icons(icons):
    # Generate pet_icons replacement as TRUE_COLOR chroma keyed 20x20
    kinds = ["hunger", "energy", "stamina", "health"]
    # Map energy/stamina names: pet_page still uses pet_icon_mood_* and pet_icon_clean_*
    file_map = {
        "hunger": "hunger",
        "energy": "mood",    # existing symbol names
        "stamina": "clean",
        "health": "health",
    }
    h_lines = ['#pragma once', '', '#include "lvgl.h"', '']
    c_lines = [
        '#include "lvgl.h"',
        '#ifndef LV_ATTRIBUTE_MEM_ALIGN',
        '#define LV_ATTRIBUTE_MEM_ALIGN',
        '#endif',
        '',
    ]
    for kind in kinds:
        sym = file_map[kind]
        for lv in range(4):
            name = "pet_icon_%s_%d" % (sym, lv)
            _, data = icons[(kind, lv)]
            h_lines.append("extern const lv_img_dsc_t %s;" % name)
            c_lines.append(arr(name + "_map", data))
            c_lines.append("")
            c_lines.append("const lv_img_dsc_t %s = {" % name)
            c_lines.append("    .header.cf = LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED,")
            c_lines.append("    .header.always_zero = 0,")
            c_lines.append("    .header.reserved = 0,")
            c_lines.append("    .header.w = 20,")
            c_lines.append("    .header.h = 20,")
            c_lines.append("    .data_size = %d," % len(data))
            c_lines.append("    .data = %s_map," % name)
            c_lines.append("};")
            c_lines.append("")
    (PAGES / "pet_icons.h").write_text("\n".join(h_lines) + "\n", encoding="utf-8", newline="\n")
    (PAGES / "pet_icons.c").write_bytes(("\n".join(c_lines) + "\n").encode("utf-8"))
    print("wrote pet_icons", (PAGES / "pet_icons.c").stat().st_size)


def main():
    print("SV", SV, "exists", SV.is_dir())
    bd, bsz, ed, esz = pack_fx_sheets()
    write_pet_fx(bd, bsz, ed, esz)
    # Scenes stay procedural in pet_scenes.c (Stardew map crops looked worse on 160x128).
    icons = make_hud_icons()
    write_hud_icons(icons)
    print("DONE (fx+hud only; scenes unchanged)")


if __name__ == "__main__":
    main()
