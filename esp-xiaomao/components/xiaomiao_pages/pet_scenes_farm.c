/**
 * @file pet_scenes_farm.c
 * @brief Farm field, ranch and fishing-pond scenes assembled from Stardew
 *        Valley tiles (pet_sv_atlas) instead of flat procedural shapes.
 *
 * Layout notes (160x128):
 *  - rows 0..21  : pet care HUD (pet_page) + farm badge HUD drawn here
 *  - rows 22..95 : world
 *  - rows 96..127: status / action labels (pet_page)
 */
#include "pet_scenes.h"
#include "pet_scenes_int.h"
#include "pet_sv_atlas.h"
#include "pet_life.h"

#include <string.h>

#define W 160
#define H 128

/* ---- field ---------------------------------------------------------- */
#define SOIL_BX 24            /* left of the NW border tile */
#define SOIL_BY 16            /* top of the NW border tile */
#define SOIL_CX (SOIL_BX + 16) /* first crop column */
#define SOIL_CY (SOIL_BY + 16) /* first crop row */

/* ---- ranch ---------------------------------------------------------- */
#define RANCH_PEN_Y  58
#define RANCH_PEN_H  40
#define RANCH_PEN_W  64

/* ---- pond ----------------------------------------------------------- */
#define POND_X 40
#define POND_Y 30   /* keeps the jetty above the 96px status labels */
#define POND_TW 5
#define POND_TH 3

static lv_color_t C(uint32_t rgb)
{
    return lv_color_hex(rgb);
}

static void fill(int x, int y, int w, int h, lv_color_t c)
{
    lv_color_t *buf = pet_scenes_buf();
    if (!buf || w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > W) {
        w = W - x;
    }
    if (y + h > H) {
        h = H - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    for (int yy = y; yy < y + h; yy++) {
        lv_color_t *row = &buf[yy * W + x];
        for (int xx = 0; xx < w; xx++) {
            row[xx] = c;
        }
    }
}

static void hline(int x, int y, int w, lv_color_t c)
{
    fill(x, y, w, 1, c);
}

static void vline(int x, int y, int h, lv_color_t c)
{
    fill(x, y, 1, h, c);
}

static void rect_outline(int x, int y, int w, int h, lv_color_t c)
{
    hline(x, y, w, c);
    hline(x, y + h - 1, w, c);
    vline(x, y, h, c);
    vline(x + w - 1, y, h, c);
}

static void px(int x, int y, lv_color_t c)
{
    lv_color_t *buf = pet_scenes_buf();
    if (!buf || (unsigned)x >= W || (unsigned)y >= H) {
        return;
    }
    buf[y * W + x] = c;
}

static void blit(pet_sv_id_t id, int x, int y)
{
    pet_sv_blit(pet_scenes_buf(), W, H, x, y, id);
}

/* Blit a source sub-rectangle of a sprite (for tiling rails / posts). */
static void blit_part(pet_sv_id_t id, int dx, int dy, int sx, int sy, int w, int h)
{
    if ((unsigned)id >= PET_SV_COUNT || w <= 0 || h <= 0) {
        return;
    }
    const pet_sv_sprite_t *sp = &pet_sv_sprites[id];
    const uint8_t *src = &pet_sv_atlas[sp->offset];
    lv_color_t *buf = pet_scenes_buf();
    if (!buf) {
        return;
    }
    for (int yy = 0; yy < h; yy++) {
        int y2 = sy + yy;
        int dy2 = dy + yy;
        if (y2 >= sp->h || dy2 < 0 || dy2 >= H) {
            continue;
        }
        for (int xx = 0; xx < w; xx++) {
            int x2 = sx + xx;
            int dx2 = dx + xx;
            if (x2 >= sp->w || dx2 < 0 || dx2 >= W) {
                continue;
            }
            int pi = (y2 * sp->w + x2) * 2;
            uint16_t raw = (uint16_t)src[pi] | ((uint16_t)src[pi + 1] << 8);
            if (raw == PET_SV_CHROMA) {
                continue;
            }
            buf[dy2 * W + dx2].full = raw;
        }
    }
}

/* Deterministic 2D hash so the meadow looks the same every frame. */
static uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)(x * 374761393 + y * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* -------------------- meadow / ground -------------------- */

static void grass_tiles(int x0, int y0, int cols, int rows, int salt)
{
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int v = (int)(hash2(c + salt * 31, r + salt) % 100u);
            pet_sv_id_t id;
            if (v < 46) {
                id = PET_SV_T_GRASS_A;
            } else if (v < 76) {
                id = PET_SV_T_GRASS_B;
            } else if (v < 90) {
                id = PET_SV_T_GRASS_C;
            } else if (v < 96) {
                id = PET_SV_T_GRASS_D;
            } else {
                id = PET_SV_T_GRASS_E;
            }
            blit(id, x0 + c * 16, y0 + r * 16);
        }
    }
}

static void path_tiles(int x0, int y0, int cols, int rows)
{
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            blit((hash2(c + 3, r + 5) & 1u) ? PET_SV_T_PATH_A : PET_SV_T_PATH_B,
                 x0 + c * 16, y0 + r * 16);
        }
    }
}

/* Full-screen meadow with a deterministic sprinkle of blossoms and weeds. */
static void meadow(int salt)
{
    grass_tiles(0, 22, 10, 7, salt);
    static const pet_sv_id_t weeds[4] = {
        PET_SV_T_WEED_A, PET_SV_T_WEED_B, PET_SV_T_WEED_C, PET_SV_T_WEED_D,
    };
    for (int i = 0; i < 14; i++) {
        uint32_t h = hash2(i + salt * 7, salt);
        int x = (int)(h % 148u);
        int y = 24 + (int)((h >> 8) % 100u);
        blit(weeds[(h >> 3) & 3u], x, y - 18);
    }
    for (int i = 0; i < 6; i++) {
        uint32_t h = hash2(i + 40 + salt, salt * 3);
        int x = (int)(h % 9u) * 16;
        int y = 24 + (int)((h >> 5) % 5u) * 16;
        blit(((i & 1) ? PET_SV_T_GRASS_FLW : PET_SV_T_GRASS_FLW_B), x, y);
    }
}

static void butterfly(int x, int y, int frame, lv_color_t c)
{
    int flap = (frame / 3) % 2;
    px(x, y + flap, c);
    px(x + 2, y + flap, c);
    px(x + 1, y, C(0x4E342E));
    px(x + 1, y + 1, C(0x4E342E));
    if (((frame / 3) % 4) < 2) {
        px(x, y + 1, c);
        px(x + 2, y + 1, c);
    }
}

/* -------------------- tiny HUD font / widgets -------------------- */

static void farm_draw_digit(int x, int y, int d, lv_color_t c)
{
    if (d < 0 || d > 9) {
        return;
    }
    static const uint8_t rows[10][5] = {
        { 0x7, 0x5, 0x5, 0x5, 0x7 }, { 0x2, 0x6, 0x2, 0x2, 0x7 }, { 0x7, 0x1, 0x7, 0x4, 0x7 },
        { 0x7, 0x1, 0x7, 0x1, 0x7 }, { 0x5, 0x5, 0x7, 0x1, 0x1 }, { 0x7, 0x4, 0x7, 0x1, 0x7 },
        { 0x7, 0x4, 0x7, 0x5, 0x7 }, { 0x7, 0x1, 0x1, 0x2, 0x2 }, { 0x7, 0x5, 0x7, 0x5, 0x7 },
        { 0x7, 0x5, 0x7, 0x1, 0x7 },
    };
    for (int ry = 0; ry < 5; ry++) {
        for (int rx = 0; rx < 3; rx++) {
            if (rows[d][ry] & (1 << (2 - rx))) {
                px(x + rx, y + ry, c);
            }
        }
    }
}

static void farm_draw_num(int x, int y, int num, int max_w, lv_color_t c)
{
    if (num < 0) {
        num = 0;
    }
    int tmp[8];
    int n = 0;
    if (num == 0) {
        tmp[n++] = 0;
    } else {
        int v = num;
        while (v > 0 && n < 8) {
            tmp[n++] = v % 10;
            v /= 10;
        }
    }
    for (int i = n - 1; i >= 0; i--) {
        farm_draw_digit(x, y, tmp[i], c);
        x += 4;
        if (x > max_w) {
            break;
        }
    }
}

static void farm_badge(int x, int y, int w, int h)
{
    fill(x, y + 1, w, h - 2, C(0x5D4037));
    fill(x + 1, y, w - 2, h, C(0x5D4037));
    fill(x + 1, y + 1, w - 2, h - 2, C(0xFFF3C4));
    hline(x + 2, y + 1, w - 4, C(0xFFFDE7));
}

static void farm_draw_coin(int x, int y)
{
    blit(PET_SV_STAR, x - 3, y - 3); /* reuse the gold star sprite as coin face */
    px(x, y - 1, C(0xFFF59D));
}

static void farm_draw_calendar(int x, int y, lv_color_t c)
{
    rect_outline(x, y + 1, 7, 6, c);
    fill(x + 1, y + 2, 5, 2, c);
    px(x + 1, y, c);
    px(x + 5, y, c);
    px(x + 2, y + 5, c);
    px(x + 4, y + 5, c);
}

static void farm_draw_clock(int x, int y, int hh, int mm, lv_color_t c)
{
    if (hh < 0) hh = 0;
    if (hh > 23) hh = 23;
    if (mm < 0) mm = 0;
    if (mm > 59) mm = 59;
    farm_draw_digit(x, y, hh / 10, c);
    farm_draw_digit(x + 4, y, hh % 10, c);
    px(x + 8, y + 1, c);
    px(x + 8, y + 3, c);
    farm_draw_digit(x + 10, y, mm / 10, c);
    farm_draw_digit(x + 14, y, mm % 10, c);
}

static void farm_draw_weather_icon(int x, int y, int hour, bool rain)
{
    if (rain) {
        fill(x, y + 1, 7, 3, C(0xCFD8DC));
        fill(x + 1, y, 5, 1, C(0xECEFF1));
        fill(x + 1, y + 4, 5, 1, C(0x90A4AE));
        px(x + 1, y + 6, C(0x1E88E5));
        px(x + 4, y + 6, C(0x1E88E5));
    } else if (hour >= 19 || hour < 6) {
        fill(x + 1, y + 1, 5, 5, C(0xFFB300));
        fill(x + 2, y, 3, 1, C(0xFFB300));
        fill(x + 2, y + 6, 3, 1, C(0xFFB300));
        fill(x, y + 2, 1, 3, C(0xFFB300));
        fill(x + 6, y + 2, 1, 3, C(0xFFB300));
        px(x + 2, y + 2, C(0xFFF3C4));
    } else {
        fill(x + 1, y + 2, 5, 3, C(0xFFCA28));
        fill(x + 2, y + 1, 3, 5, C(0xFFCA28));
        fill(x + 2, y + 2, 3, 2, C(0xFFE082));
        px(x + 3, y, C(0xFF8F00));
        px(x + 3, y + 6, C(0xFF8F00));
        px(x, y + 3, C(0xFF8F00));
        px(x + 6, y + 3, C(0xFF8F00));
    }
}

static void farm_draw_pbar(int x, int y, int w, int pct, lv_color_t fill_c)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    fill(x, y, w, 3, C(0x3E2723));
    int iw = ((w - 2) * pct) / 100;
    if (iw > 0) {
        fill(x + 1, y + 1, iw, 1, fill_c);
    }
}

static void farm_draw_corners(int x, int y, int w, int h, lv_color_t c)
{
    const int arm = 4;
    hline(x, y, arm, c);
    vline(x, y, arm, c);
    hline(x + w - arm, y, arm, c);
    vline(x + w - 1, y, arm, c);
    hline(x, y + h - 1, arm, c);
    vline(x, y + h - arm, arm, c);
    hline(x + w - arm, y + h - 1, arm, c);
    vline(x + w - 1, y + h - arm, arm, c);
}

static void farm_draw_drop(int x, int y, bool bright)
{
    lv_color_t c = bright ? C(0x29B6F6) : C(0x4FC3F7);
    px(x + 2, y, c);
    fill(x + 1, y + 1, 3, 2, c);
    fill(x + 2, y + 3, 1, 1, c);
    px(x + 1, y + 4, c);
    px(x + 2, y + 4, c);
    px(x + 3, y + 4, c);
    px(x + 1, y + 1, bright ? C(0xE1F5FE) : C(0xB3E5FC));
}

static void farm_draw_hud(const pet_farm_view_t *view, int frame)
{
    int money = view ? view->money : 0;
    int day = view ? (int)view->day : 1;
    int hh = view ? (int)view->hour : 12;
    int mm = view ? (int)view->minute : 0;
    bool rain = view && view->rain != 0;

    farm_badge(4, 4, 46, 13);
    farm_draw_coin(11, 11);
    farm_draw_num(19, 8, money, 48, C(0x5D4037));

    farm_badge(52, 4, 26, 13);
    farm_draw_calendar(55, 6, C(0x5D4037));
    farm_draw_num(64, 8, day, 76, C(0x5D4037));

    if (view && view->ready_count > 0) {
        farm_badge(80, 4, 26, 13);
        blit(PET_SV_STAR, 82, 6);
        farm_draw_num(92, 8, (int)view->ready_count, 104, C(0xB71C1C));
        if (((frame / 4) % 2) == 0) {
            hline(81, 16, 24, C(0xFFCA28));
        }
    }

    farm_badge(110, 4, 46, 13);
    farm_draw_weather_icon(113, 7, hh, rain);
    farm_draw_clock(125, 8, hh, mm, C(0x5D4037));
}

/* -------------------- field -------------------- */

/* One tilled-soil block: hoeDirt 3x3 border around the per-plot centre tiles. */
static void soil_block(const pet_farm_view_t *view)
{
    const int cols = PET_FARM_VIEW_COLS;
    const int rows = PET_FARM_VIEW_ROWS;
    for (int c = 0; c < cols; c++) {
        blit(PET_SV_SOIL_D_N, SOIL_BX + 16 * (c + 1), SOIL_BY);
        blit(PET_SV_SOIL_D_S, SOIL_BX + 16 * (c + 1), SOIL_BY + 16 * (rows + 1));
    }
    for (int r = 0; r < rows; r++) {
        blit(PET_SV_SOIL_D_W, SOIL_BX, SOIL_BY + 16 * (r + 1));
        blit(PET_SV_SOIL_D_E, SOIL_BX + 16 * (cols + 1), SOIL_BY + 16 * (r + 1));
    }
    blit(PET_SV_SOIL_D_NW, SOIL_BX, SOIL_BY);
    blit(PET_SV_SOIL_D_NE, SOIL_BX + 16 * (cols + 1), SOIL_BY);
    blit(PET_SV_SOIL_D_SW, SOIL_BX, SOIL_BY + 16 * (rows + 1));
    blit(PET_SV_SOIL_D_SE, SOIL_BX + 16 * (cols + 1), SOIL_BY + 16 * (rows + 1));

    for (int i = 0; i < PET_FARM_VIEW_PLOTS; i++) {
        int col = i % cols;
        int row = i / cols;
        bool wet = view && view->plot_watered[i];
        blit(wet ? PET_SV_DIRT_WET : PET_SV_DIRT_DRY,
             SOIL_CX + col * 16, SOIL_CY + row * 16);
    }
}

static void crop_on_tile(int x, int y, uint8_t seed, uint8_t stage, uint8_t watered,
                         uint8_t pct, int frame)
{
    if (stage == 0 || seed == 0) {
        return;
    }
    blit(pet_sv_crop_sprite(seed, stage), x, y - 16);
    if (stage >= 6) {
        if ((frame / 4) % 2 == 0) {
            blit(PET_SV_STAR, x + 8, y - 16);
        }
        return;
    }
    farm_draw_pbar(x + 2, y + 13, 12, pct, watered ? C(0x80DEEA) : C(0xB0BEC5));
    if (!watered) {
        bool bright = ((frame / 5) % 2) == 0;
        farm_draw_drop(x + 11, y - 3 + (bright ? 1 : 0), bright);
    }
}

static void plot_cursor(int x, int y, uint8_t stage, int frame)
{
    lv_color_t c = ((frame / 3) % 2 == 0) ? C(0xFFEB3B) : C(0xFFFFFF);
    /* dark under-stroke keeps the corners readable on light soil */
    farm_draw_corners(x - 2, y - 2, 20, 20, C(0x3E2723));
    farm_draw_corners(x - 1, y - 1, 18, 18, c);
    blit((stage >= 6) ? PET_SV_HAND : PET_SV_MOUSE, x, y - ((frame / 4) % 2));
}

static void world_field(const pet_farm_view_t *view, int frame)
{
    /* left margin: well + flower pot, right margin: silo + barrel */
    blit(PET_SV_T_WELL, 0, 30);
    blit(PET_SV_T_FLOWERPOT, 4, 74);
    blit(PET_SV_T_SILO, 134, 22);
    blit(PET_SV_T_BARREL, 140, 90);

    soil_block(view);

    for (int row = 0; row < PET_FARM_VIEW_ROWS; row++) {
        for (int col = 0; col < PET_FARM_VIEW_COLS; col++) {
            int i = row * PET_FARM_VIEW_COLS + col;
            crop_on_tile(SOIL_CX + col * 16, SOIL_CY + row * 16,
                         view ? view->plot_seed[i] : 0,
                         view ? view->plot_stage[i] : 0,
                         view ? view->plot_watered[i] : 0,
                         view ? view->plot_pct[i] : 0, frame);
        }
    }
    if (view && view->sel >= 0 && view->sel < PET_FARM_VIEW_PLOTS) {
        int col = view->sel % PET_FARM_VIEW_COLS;
        int row = view->sel / PET_FARM_VIEW_COLS;
        plot_cursor(SOIL_CX + col * 16, SOIL_CY + row * 16, view->plot_stage[view->sel], frame);
    }
    butterfly(6 + (frame / 6) % 14, 88 + ((frame / 9) % 6), frame, C(0xFFF176));
    butterfly(140 + (frame / 7) % 12, 84 + ((frame / 8) % 5), frame, C(0xF48FB1));
}

/* -------------------- ranch -------------------- */

static void ranch_pen(int x, int y, int w, int h, uint8_t animal, uint8_t ready,
                      uint8_t pct, bool selected, bool pending, int frame, int salt)
{
    /* fenced pad: grass inside, Stardew wood rail along top and bottom */
    grass_tiles(x + 2, y + 4, (w - 4) / 16, (h - 10) / 16, salt);
    const int rail_y_top = y;
    const int rail_y_bot = y + h - 12;
    for (int rx = x; rx < x + w; rx += 48) {
        blit_part(PET_SV_T_FENCE_H, rx, rail_y_top, 0, 0, (x + w - rx) < 48 ? (x + w - rx) : 48, 16);
        blit_part(PET_SV_T_FENCE_H, rx, rail_y_bot, 0, 0, (x + w - rx) < 48 ? (x + w - rx) : 48, 16);
    }
    int cx = x + w / 2;
    int cy = y + h / 2 + 2;
    int bob = (frame / 5) % 2;
    if (animal == 1 || animal == 2) {
        fill(cx - 7, cy + 9, 14, 2, C(0x3E6B1F)); /* soft ground shadow */
        blit(animal == 1 ? PET_SV_CHICKEN : PET_SV_COW, cx - 8, cy - 8 + bob);
    } else {
        /* empty: straw nest */
        fill(cx - 10, cy + 2, 20, 6, C(0xE8C170));
        fill(cx - 8, cy + 3, 16, 4, C(0xF6E2A8));
        hline(cx - 9, cy + 6, 18, C(0xC9A24B));
    }
    if (ready) {
        int fy = y + 4 + ((frame / 3) % 2);
        fill(x + w - 23, fy, 20, 20, C(0x6D3F1B));
        fill(x + w - 22, fy + 1, 18, 18, C(0xFFFFFF));
        blit(animal == 1 ? PET_SV_IT_EGG : PET_SV_IT_MILK, x + w - 21, fy + 2);
        if ((frame / 4) % 2 == 0) {
            blit(PET_SV_STAR, x + w - 27, fy - 3);
        }
    } else if (animal != 0) {
        farm_draw_pbar(x + 12, y + h - 9, w - 24, pct, C(0xFFD54F));
    }
    if (pending) {
        lv_color_t c = ((frame / 3) % 2 == 0) ? C(0xFFFFFF) : C(0x2E7D32);
        fill(cx - 1, cy - 20, 3, 8, c);
        hline(cx - 6, cy - 13, 13, c);
        hline(cx - 4, cy - 12, 9, c);
        hline(cx - 2, cy - 11, 5, c);
    }
    if (selected) {
        lv_color_t c = ((frame / 3) % 2 == 0) ? C(0xFFEB3B) : C(0xFFFFFF);
        farm_draw_corners(x - 2, y - 2, w + 4, h + 4, C(0x3E2723));
        farm_draw_corners(x - 1, y - 1, w + 2, h + 2, c);
    }
}

static void world_ranch(const pet_farm_view_t *view, int frame)
{
    /* coop · tree · farmhouse · well · barn across the top, pens below */
    blit(PET_SV_COOP, 0, 18);
    blit(PET_SV_T_TREE_A, 36, 8);
    blit(PET_SV_T_SHED, 64, 14);
    blit(PET_SV_T_WELL, 104, 20);
    blit(PET_SV_BARN, 118, 21);

    /* single dirt track from the farmhouse door down between the pens */
    path_tiles(76, 60, 1, 4);

    for (int i = 0; i < 2; i++) {
        int x0 = (i == 0) ? 2 : 94;
        ranch_pen(x0, RANCH_PEN_Y, RANCH_PEN_W, RANCH_PEN_H,
                  view ? view->pen_animal[i] : 0,
                  view ? view->pen_ready[i] : 0,
                  view ? view->pen_pct[i] : 0,
                  view && view->sel == PET_FARM_VIEW_PLOTS + i,
                  view && view->pending_pen == i, frame, 30 + i);
    }
    /* trough and hay between the pens and the labels */
    fill(74, 104, 20, 3, C(0x8D5A2B));
    blit(PET_SV_T_BUSH_A, 68, 84);
    blit(PET_SV_T_BUSH_B, 150, 84);
    blit(PET_SV_T_FLOWERPOT, 70, 44);
    butterfly(70 + (frame / 6) % 12, 52 + ((frame / 9) % 5), frame, C(0xFFF176));
}

static void scene_farm_world(const pet_farm_view_t *view, int frame)
{
    bool ranch = view && (view->ranch || view->sel >= PET_FARM_VIEW_PLOTS);
    meadow(ranch ? 5 : 2);
    if (ranch) {
        world_ranch(view, frame);
    } else {
        world_field(view, frame);
    }
}

void pet_scenes_show_farm_view(const pet_farm_view_t *view, int frame)
{
    if (!pet_scenes_buf() && !pet_scenes_init()) {
        return;
    }
    scene_farm_world(view, frame);
    pet_scenes_apply_ambiance(frame); /* night / rain tint on the world only */
    farm_draw_hud(view, frame);       /* HUD stays bright */
    pet_scenes_set_current(PET_SCENE_FARM);
    pet_scenes_invalidate();
}

/* Menu thumbnail: a few demo plots and animals. */
void pet_scenes_farm_demo(int frame)
{
    pet_farm_view_t demo;
    memset(&demo, 0, sizeof(demo));
    static const uint8_t seed[15] = { 1, 0, 2, 0, 3, 0, 0, 4, 0, 0, 2, 0, 0, 1, 0 };
    static const uint8_t stage[15] = { 2, 0, 4, 0, 6, 0, 0, 3, 0, 0, 6, 0, 0, 1, 0 };
    for (int i = 0; i < PET_FARM_VIEW_PLOTS; i++) {
        demo.plot_seed[i] = seed[i] ? (uint8_t)(PET_IT_SEED_POTATO + seed[i] - 1) : 0;
        demo.plot_stage[i] = stage[i];
        demo.plot_watered[i] = stage[i] ? 1 : 0;
        demo.plot_pct[i] = stage[i] >= 6 ? 100 : (uint8_t)(stage[i] * 16);
    }
    demo.sel = 7;
    demo.money = 128;
    demo.day = 26;
    demo.hour = 10;
    demo.minute = 30;
    scene_farm_world(&demo, frame);
    pet_scenes_apply_ambiance(frame);
    farm_draw_hud(&demo, frame);
}

/* -------------------- fishing pond -------------------- */

/* Rounded bank: grass is clipped back over the four corner tips, then a pale
 * foam rim with drifting flecks separates meadow and water. */
static void pond_edges(int frame)
{
    const int x0 = POND_X;
    const int y0 = POND_Y;
    const int x1 = POND_X + POND_TW * 16;
    const int y1 = POND_Y + POND_TH * 16;
    const int cut = 5;

    blit_part(PET_SV_T_GRASS_A, x0, y0, 0, 0, cut, cut);
    blit_part(PET_SV_T_GRASS_A, x1 - cut, y0, 16 - cut, 0, cut, cut);
    blit_part(PET_SV_T_GRASS_A, x0, y1 - cut, 0, 16 - cut, cut, cut);
    blit_part(PET_SV_T_GRASS_A, x1 - cut, y1 - cut, 16 - cut, 16 - cut, cut, cut);

    lv_color_t foam = C(0xBFE9F2);
    hline(x0 + cut, y0, x1 - x0 - cut * 2, foam);
    hline(x0 + cut, y1 - 1, x1 - x0 - cut * 2, foam);
    vline(x0, y0 + cut, y1 - y0 - cut * 2, foam);
    vline(x1 - 1, y0 + cut, y1 - y0 - cut * 2, foam);
    for (int i = 1; i < cut; i++) {
        px(x0 + cut - i, y0 + i - 1, foam);
        px(x1 - cut + i - 1, y0 + i - 1, foam);
        px(x0 + cut - i, y1 - i, foam);
        px(x1 - cut + i - 1, y1 - i, foam);
    }
    /* bright flecks travel along the rim */
    int t = frame / 3;
    for (int i = 0; i < 4; i++) {
        int fx = x0 + 10 + ((i * 23 + t * 2) % (x1 - x0 - 20));
        int fy = y0 + 8 + ((i * 13 + t) % (y1 - y0 - 16));
        bool top = (i & 1) != 0;
        hline(fx, top ? y0 : y1 - 1, 3, C(0xF2FDFF));
        vline((i & 2) ? x0 : x1 - 1, fy, 3, C(0xF2FDFF));
    }
}

/* A fish silhouette gliding under the surface (dotted = seen through water). */
static void pond_fish_shadow(int frame, int idx)
{
    int period = 140;
    int t = (frame + idx * 70) % period;
    if (t > 70) {
        return; /* off-screen half of the cycle */
    }
    int dir = (idx & 1) ? 1 : -1;
    int x = (idx & 1) ? (POND_X - 20 + t) : (POND_X + POND_TW * 16 - 4 - t);
    int y = POND_Y + 10 + idx * 12 + ((frame / 7) % 3);
    uint16_t c = C(0x1C6E8A).full;
    lv_color_t *buf = pet_scenes_buf();
    if (!buf) {
        return;
    }
    for (int yy = 0; yy < 5; yy++) {
        for (int xx = 0; xx < 12; xx++) {
            int sx = dir > 0 ? xx : 11 - xx;
            bool body = (yy > 0 && yy < 4 && sx < 8) || (sx >= 8 && (yy == 1 || yy == 3));
            if (body && (((xx + yy) & 1) == 0)) {
                int dx = x + xx;
                int dy = y + yy;
                if (dx > POND_X + 4 && dx < POND_X + POND_TW * 16 - 4
                    && dy > POND_Y + 6 && dy < POND_Y + POND_TH * 16 - 6) {
                    buf[dy * W + dx].full = c;
                }
            }
        }
    }
}

static void pond_world(int frame)
{
    meadow(11);
    blit(PET_SV_T_TREE_A, 2, 20);
    blit(PET_SV_T_CATTAIL, 26, 16);
    blit(PET_SV_T_REED, 26, 50);
    blit(PET_SV_T_DOCK, 56, 82);
    blit(PET_SV_T_BUSH_A, 122, 82);
    blit(PET_SV_T_BARREL, 144, 62);

    for (int r = 0; r < POND_TH; r++) {
        for (int c = 0; c < POND_TW; c++) {
            blit(PET_SV_T_WATER_A, POND_X + c * 16, POND_Y + r * 16);
        }
    }

    /* drifting sun glints */
    int step = frame / 6;
    for (int i = 0; i < 5; i++) {
        uint32_t h = hash2(i + 3, step);
        int x = POND_X + 6 + (int)(h % (POND_TW * 16 - 16));
        int y = POND_Y + 6 + (int)((h >> 7) % (POND_TH * 16 - 14));
        hline(x, y, 3, C(0xD8F7F2));
        px(x + 1, y - 1, C(0xBFF0EC));
    }
    pond_fish_shadow(frame, 0);
    pond_fish_shadow(frame, 1);
    pond_edges(frame);
    butterfly(120 + (frame / 8) % 10, 24 + ((frame / 9) % 4), frame, C(0xF48FB1));
}

static void pond_bobber(int frame, uint8_t phase)
{
    if (phase == PET_FISH_REEL) {
        return; /* line is tight, bobber pulled up to the rod tip */
    }
    int x = PET_FISH_BOB_X;
    int y = PET_FISH_BOB_Y;
    if (phase == PET_FISH_WAIT) {
        y += ((frame / 6) & 1);
    } else if (phase == PET_FISH_BITE) {
        y += 3 + ((frame / 2) & 1);
    }
    if (phase == PET_FISH_BITE) {
        /* expanding ripple rings */
        int r = (frame / 2) % 3;
        rect_outline(x - 5 - r * 2, y - 2 - r, 14 + r * 4, 8 + r * 2, C(0xEAFBF8));
    }
    if (phase != PET_FISH_CAUGHT) {
        fill(x - 2, y + 6, 10, 2, C(0x1D6F86));
        fill(x + 1, y, 5, 3, C(0xE53935));
        px(x, y + 1, C(0xE53935));
        px(x + 6, y + 1, C(0xE53935));
        fill(x + 1, y + 3, 5, 3, C(0xF5F5F5));
        hline(x + 2, y + 5, 3, C(0xBDBDBD));
    }
    if (phase == PET_FISH_BITE) {
        blit(PET_SV_T_EMO_EXCL, x - 6, y - 22 - ((frame / 2) % 2));
    }
}

/* Stardew-style vertical reel gauge on the right-hand grass. */
static void reel_ui(const pet_fish_view_t *v, int frame)
{
    if (v->phase != PET_FISH_REEL) {
        return;
    }
    const int tx = PET_FISH_TRACK_X;
    const int ty = PET_FISH_TRACK_Y;
    const int tw = PET_FISH_TRACK_W;
    const int th = PET_FISH_TRACK_H;

    fill(tx - 3, ty - 3, tw + 10, th + 6, C(0x5D4037));
    fill(tx - 2, ty - 2, tw + 8, th + 4, C(0xFFF3C4));
    fill(tx, ty, tw, th, C(0x8ED8E8));
    /* water sheen */
    vline(tx + 1, ty + 1, th - 2, C(0xBDEBF4));

    int zh = v->zone_h;
    if (zh < 6) zh = 6;
    if (zh > th) zh = th;
    int by = v->bar_y;
    if (by > th - zh) by = th - zh;
    fill(tx + 2, ty + by, tw - 4, zh, C(0x1EB53A));
    vline(tx + 3, ty + by + 1, zh - 2, C(0x7CEB8E));
    vline(tx + tw - 3, ty + by + 1, zh - 2, C(0x13912B));
    hline(tx + 2, ty + by, tw - 4, C(0xA5F3B0));

    int fy = v->fish_y;
    if (fy > th - 14) fy = th - 14;
    /* fish icon + a small arrow so the target reads at a glance */
    blit(PET_SV_FISH_MARKER, tx + 3, ty + fy);
    (void)frame;

    /* progress column beside the track, growing from the middle */
    const int gx = tx + tw + 4;
    fill(gx - 1, ty - 1, 5, th + 2, C(0x3E2723));
    fill(gx, ty, 3, th, C(0x8D6E63));
    int half = (th / 2) * (int)v->progress / 100;
    lv_color_t pc = (v->progress < 30) ? C(0xE53935)
                   : (v->progress < 60) ? C(0xFFC107) : C(0x43D647);
    if (half < 1) half = 1;
    fill(gx, ty + th / 2 - half, 3, half * 2, pc);
    hline(gx - 1, ty + th / 2, 5, C(0x3E2723));
}

static void pond_result(const pet_fish_view_t *v, int frame)
{
    if (v->phase == PET_FISH_CAUGHT) {
        int jump = (frame / 2) % 6;
        static const int jt[6] = { 0, 4, 8, 10, 9, 6 };
        int y = PET_FISH_BOB_Y - jt[jump] - 14;
        /* splash */
        int r = (frame / 2) % 4;
        rect_outline(PET_FISH_BOB_X - 8 - r * 2, PET_FISH_BOB_Y + 2 - r, 20 + r * 4, 6 + r * 2,
                     C(0xEAFBF8));
        if ((frame / 2) % 3 < 2) {
            px(PET_FISH_BOB_X - 10 - r, PET_FISH_BOB_Y - 4 - r, C(0xD8F7F2));
            px(PET_FISH_BOB_X + 14 + r, PET_FISH_BOB_Y - 3 - r, C(0xD8F7F2));
        }
        blit(v->fish_icon ? (pet_sv_id_t)v->fish_icon : PET_SV_FISH_MARKER,
             PET_FISH_BOB_X - 2, y);
        if ((frame / 3) % 2 == 0) {
            blit(PET_SV_STAR, PET_FISH_BOB_X + 10, y - 6);
        }
    } else if (v->phase == PET_FISH_ESCAPED) {
        blit(PET_SV_T_EMO_QUEST, PET_FISH_BOB_X - 8, PET_FISH_BOB_Y - 30);
    }
}

void pet_scenes_show_fish_view(const pet_fish_view_t *view, int frame)
{
    if (!pet_scenes_buf() && !pet_scenes_init()) {
        return;
    }
    pond_world(frame);
    if (view) {
        pond_bobber(frame, view->phase);
        pond_result(view, frame);
    }
    pet_scenes_apply_ambiance(frame);
    reel_ui(view, frame); /* gauge stays readable at night */
    pet_scenes_set_current(PET_SCENE_RIVER);
    pet_scenes_invalidate();
}

void pet_scenes_fish_idle(int frame)
{
    if (!pet_scenes_buf()) {
        return;
    }
    pond_world(frame);
    pet_scenes_apply_ambiance(frame);
}
