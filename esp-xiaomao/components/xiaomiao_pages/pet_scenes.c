#include "pet_scenes.h"
#include "pet_sv_atlas.h"

#include "esp_heap_caps.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "pet_scenes";

#define SC_W 160
#define SC_H 128
#define SC_BYTES ((size_t)SC_W * (size_t)SC_H * sizeof(lv_color_t))

static lv_color_t *s_pix;
static lv_img_dsc_t s_dsc;
static lv_obj_t *s_img;
static pet_scene_id_t s_cur = PET_SCENE_COUNT;
static int s_last_frame = -1;
static int s_amb_hour = 12;
static bool s_amb_rain = false;

static lv_color_t C(uint32_t rgb)
{
    return lv_color_hex(rgb);
}

static void px(int x, int y, lv_color_t c)
{
    if ((unsigned)x >= SC_W || (unsigned)y >= SC_H || !s_pix) {
        return;
    }
    s_pix[y * SC_W + x] = c;
}

static void fill(int x, int y, int w, int h, lv_color_t c)
{
    if (!s_pix || w <= 0 || h <= 0) {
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
    if (x + w > SC_W) {
        w = SC_W - x;
    }
    if (y + h > SC_H) {
        h = SC_H - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    for (int yy = y; yy < y + h; yy++) {
        lv_color_t *row = &s_pix[yy * SC_W + x];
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

static void disc(int cx, int cy, int r, lv_color_t c)
{
    int r2 = r * r;
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            if (x * x + y * y <= r2) {
                px(cx + x, cy + y, c);
            }
        }
    }
}

static void draw_window(int x, int y, int w, int h, lv_color_t glass, lv_color_t frame,
                        bool night, int frame_n)
{
    fill(x, y, w, h, frame);
    fill(x + 2, y + 2, w - 4, h - 4, glass);
    vline(x + w / 2, y + 2, h - 4, frame);
    hline(x + 2, y + h / 2, w - 4, frame);
    if (night) {
        disc(x + w / 2 + 6, y + h / 2 - 4, 4, C(0xFFF59D));
        if ((frame_n / 6) % 2 == 0) {
            px(x + 5, y + 5, C(0xFFFFFF));
            px(x + w - 7, y + 8, C(0xFFFFFF));
        } else {
            px(x + 8, y + 7, C(0xFFFFFF));
            px(x + w - 6, y + 5, C(0xFFFFFF));
        }
    } else {
        fill(x + 3, y + 3, 4, 4, C(0xE3F2FD));
    }
}

static void draw_plant(int x, int y)
{
    fill(x + 2, y + 10, 8, 6, C(0x8D6E63));
    fill(x + 1, y + 9, 10, 2, C(0x6D4C41));
    disc(x + 6, y + 4, 5, C(0x66BB6A));
    disc(x + 3, y + 6, 3, C(0x43A047));
    disc(x + 9, y + 6, 3, C(0x81C784));
}

static void scene_home(int frame)
{
    (void)frame;
    fill(0, 0, SC_W, 78, C(0xFFF3E0));
    fill(0, 78, SC_W, SC_H - 78, C(0xD7CCC8));
    hline(0, 78, SC_W, C(0xA1887F));
    hline(0, 79, SC_W, C(0xBCAAA4));
    for (int y = 86; y < SC_H; y += 6) {
        hline(0, y, SC_W, C(0xBCAAA4));
    }
    draw_window(14, 18, 36, 34, C(0x81D4FA), C(0x5D4037), false, frame);
    fill(12, 16, 5, 40, C(0xEF9A9A));
    fill(48, 16, 5, 40, C(0xEF9A9A));
    fill(100, 20, 28, 22, C(0x6D4C41));
    fill(103, 23, 22, 16, C(0xBBDEFB));
    disc(114, 30, 3, C(0xFFCC80));
    fill(95, 48, 50, 3, C(0x8D6E63));
    fill(100, 42, 8, 6, C(0xCE93D8));
    fill(112, 40, 10, 8, C(0x90CAF9));
    fill(128, 43, 7, 5, C(0xA5D6A7));
    draw_plant(64, 58);
    fill(48, 92, 64, 18, C(0xFFCDD2));
    fill(52, 95, 56, 12, C(0xEF9A9A));
    fill(148, 40, 12, 38, C(0xA1887F));
    disc(151, 58, 1, C(0xFFD54F));
}

static void scene_sleep(int frame)
{
    fill(0, 0, SC_W, 82, C(0x1A237E));
    fill(0, 82, SC_W, SC_H - 82, C(0x263238));
    hline(0, 82, SC_W, C(0x37474F));
    for (int i = 0; i < 12; i++) {
        int sx = (i * 37 + 11) % 150 + 4;
        int sy = (i * 19 + 7) % 50 + 4;
        if (((frame / 5) + i) % 3 != 0) {
            px(sx, sy, C(0xFFFFFF));
        }
    }
    draw_window(14, 16, 36, 34, C(0x0D47A1), C(0x37474F), true, frame);
    fill(88, 70, 60, 8, C(0x5D4037));
    fill(92, 58, 52, 14, C(0xE8EAF6));
    fill(92, 52, 18, 10, C(0xC5CAE9));
    fill(110, 54, 28, 6, C(0x9FA8DA));
    fill(70, 72, 14, 10, C(0x4E342E));
    fill(74, 60, 6, 12, C(0xFFECB3));
    disc(77, 58, 5, C(0xFFF59D));
    if ((frame / 4) % 2 == 0) {
        disc(77, 58, 7, C(0xFFE082));
    }
    draw_plant(40, 64);
    fill(40, 96, 70, 16, C(0x455A64));
}

static void scene_school(int frame)
{
    (void)frame;
    fill(0, 0, SC_W, 70, C(0xE8F5E9));
    fill(0, 70, SC_W, SC_H - 70, C(0xBCAAA4));
    hline(0, 70, SC_W, C(0x8D6E63));
    fill(28, 10, 104, 42, C(0x5D4037));
    fill(32, 14, 96, 34, C(0x2E7D32));
    hline(40, 24, 20, C(0xE8F5E9));
    hline(40, 30, 28, C(0xC8E6C9));
    hline(40, 36, 16, C(0xE8F5E9));
    disc(110, 28, 2, C(0xFFEB3B));
    disc(118, 34, 2, C(0xFFEB3B));
    fill(48, 42, 3, 4, C(0xFFFFFF));
    fill(54, 42, 3, 4, C(0xFFFFFF));
    fill(60, 42, 3, 4, C(0xFFFFFF));
    draw_window(132, 12, 22, 28, C(0x81D4FA), C(0x6D4C41), false, 0);
    fill(20, 78, 50, 6, C(0x8D6E63));
    fill(24, 84, 6, 10, C(0x6D4C41));
    fill(60, 84, 6, 10, C(0x6D4C41));
    fill(90, 78, 50, 6, C(0x8D6E63));
    fill(94, 84, 6, 10, C(0x6D4C41));
    fill(130, 84, 6, 10, C(0x6D4C41));
    fill(30, 72, 10, 6, C(0xEF5350));
    fill(42, 72, 8, 6, C(0x42A5F5));
    fill(100, 72, 12, 6, C(0xAB47BC));
    disc(16, 22, 8, C(0xECEFF1));
    rect_outline(8, 14, 17, 17, C(0x455A64));
    vline(16, 16, 6, C(0x37474F));
    hline(16, 22, 5, C(0x37474F));
}

static void scene_shop(int frame)
{
    int cloud = (frame / 3) % 20;
    fill(0, 0, SC_W, 70, C(0x81D4FA));
    fill(0, 70, SC_W, 18, C(0xFFE0B2));
    fill(0, 88, SC_W, SC_H - 88, C(0x78909C));
    for (int x = 4 + cloud; x < SC_W; x += 24) {
        fill(x, 104, 12, 3, C(0xFFEE58));
    }
    disc(30 + cloud, 18, 8, C(0xFFFFFF));
    disc(42 + cloud, 16, 10, C(0xFFFFFF));
    disc(54 + cloud, 18, 7, C(0xFFFFFF));
    fill(8, 28, 54, 42, C(0xFFCCBC));
    fill(8, 28, 54, 8, C(0xE64A19));
    for (int x = 10; x < 58; x += 8) {
        fill(x, 36, 6, 6, C(0xFF7043));
    }
    fill(16, 48, 18, 16, C(0x4FC3F7));
    rect_outline(16, 48, 18, 16, C(0x37474F));
    fill(40, 48, 14, 22, C(0x6D4C41));
    disc(50, 60, 1, C(0xFFD54F));
    fill(14, 22, 40, 8, C(0xFFF176));
    rect_outline(14, 22, 40, 8, C(0xF9A825));
    fill(90, 24, 62, 46, C(0xC5E1A5));
    fill(90, 24, 62, 8, C(0x558B2F));
    fill(100, 40, 20, 14, C(0x81D4FA));
    fill(128, 40, 16, 30, C(0x8D6E63));
    vline(78, 40, 40, C(0x546E7A));
    disc(78, 38, 4, C(0xFFF59D));
    fill(66, 62, 14, 8, C(0x8D6E63));
    disc(73, 58, 5, C(0x66BB6A));
}

/* --- Farm map helpers (QQ farm: bright flat cartoon, thick outlines) --- */
static void farm_fence_post(int x, int y)
{
    fill(x, y, 3, 10, C(0x8D5A2B));
    fill(x - 1, y + 2, 5, 2, C(0xB57B45));
    fill(x - 1, y + 6, 5, 2, C(0xB57B45));
}

/* chunky rounded coin for QQ top bar */
static void farm_draw_coin(int x, int y)
{
    disc(x, y, 5, C(0xFFC93C));
    disc(x, y, 3, C(0xFFD54F));
    px(x - 1, y, C(0xFFF59D));
    px(x + 1, y, C(0xE8A100));
}

/* tiny 3x5 digit font for top bar money/day */
static void farm_draw_digit(int x, int y, int d, lv_color_t c)
{
    if (d < 0 || d > 9) return;
    /* Simple 3x5 pixel font rows (3 bits used, row-major) */
    static const uint8_t rows[10][5] = {
        {0x7, 0x5, 0x5, 0x5, 0x7}, /* 0 */
        {0x2, 0x6, 0x2, 0x2, 0x7}, /* 1 */
        {0x7, 0x1, 0x7, 0x4, 0x7}, /* 2 */
        {0x7, 0x1, 0x7, 0x1, 0x7}, /* 3 */
        {0x5, 0x5, 0x7, 0x1, 0x1}, /* 4 */
        {0x7, 0x4, 0x7, 0x1, 0x7}, /* 5 */
        {0x7, 0x4, 0x7, 0x5, 0x7}, /* 6 */
        {0x7, 0x1, 0x1, 0x2, 0x2}, /* 7 */
        {0x7, 0x5, 0x7, 0x5, 0x7}, /* 8 */
        {0x7, 0x5, 0x7, 0x1, 0x7}, /* 9 */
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
    if (num < 0) num = 0;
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
        if (x > max_w) break;
    }
}

static void farm_draw_tree(int x, int y, uint32_t dark, uint32_t light)
{
    fill(x + 4, y + 8, 4, 8, C(0x8D5A2B));
    disc(x + 6, y + 6, 7, C(dark));
    disc(x + 3, y + 8, 5, C(light));
    disc(x + 9, y + 8, 5, C(light));
    disc(x + 6, y + 3, 4, C(light));
}

static void farm_draw_barn(int x, int y)
{
    fill(x + 4, y + 10, 36, 22, C(0xA1887F));
    fill(x, y + 4, 44, 10, C(0xC62828));
    /* roof peak */
    for (int i = 0; i < 8; i++) {
        fill(x + 8 + i, y + 4 - i, 28 - i * 2, 1, C(0xB71C1C));
    }
    fill(x + 18, y + 18, 10, 14, C(0x5D4037));
    fill(x + 8, y + 16, 8, 6, C(0xFFE082));
    fill(x + 30, y + 16, 8, 6, C(0xFFE082));
    vline(x + 12, y + 16, 6, C(0x8D6E63));
    hline(x + 8, y + 19, 8, C(0x8D6E63));
}

static void farm_draw_silo(int x, int y)
{
    fill(x, y + 6, 14, 26, C(0x90A4AE));
    fill(x - 1, y + 4, 16, 4, C(0x78909C));
    disc(x + 7, y + 4, 7, C(0x607D8B));
    fill(x + 4, y + 14, 6, 8, C(0x455A64));
}

static lv_color_t farm_crop_color(uint8_t seed, uint8_t stage)
{
    if (stage <= 1) {
        return C(0xA5D6A7);
    }
    switch (seed) {
    case 30: /* potato seed */
        return stage >= 3 ? C(0xD7CCC8) : C(0x81C784);
    case 31: /* tomato */
        return stage >= 3 ? C(0xEF5350) : C(0x66BB6A);
    case 32: /* wheat */
        return stage >= 3 ? C(0xFFEE58) : C(0x9CCC65);
    case 33: /* corn */
        return stage >= 3 ? C(0xFFCA28) : C(0x7CB342);
    default:
        return stage >= 3 ? C(0xFFEE58) : C(0x66BB6A);
    }
}

static void farm_draw_crop(int cx, int cy, uint8_t seed, uint8_t stage, int frame)
{
    if (stage == 0) {
        return;
    }
    lv_color_t leaf = farm_crop_color(seed, stage);
    if (stage == 1) {
        fill(cx, cy + 4, 2, 4, C(0x558B2F));
        disc(cx + 1, cy + 3, 2, leaf);
        return;
    }
    if (stage == 2) {
        fill(cx, cy + 2, 2, 8, C(0x558B2F));
        disc(cx - 2, cy + 2, 3, leaf);
        disc(cx + 3, cy + 3, 3, leaf);
        disc(cx + 1, cy, 2, leaf);
        return;
    }
    /* ripe */
    fill(cx, cy, 2, 10, C(0x558B2F));
    disc(cx - 3, cy + 1, 4, leaf);
    disc(cx + 4, cy + 2, 4, leaf);
    disc(cx + 1, cy - 2, 3, leaf);
    if ((frame / 4) % 2 == 0) {
        px(cx - 4, cy - 1, C(0xFFFFFF));
        px(cx + 5, cy, C(0xFFFFFF));
    }
}

static void farm_draw_plot(int x, int y, int w, int h, uint8_t seed, uint8_t stage,
                           uint8_t watered, bool selected, int frame)
{
    /* outer thick wood frame, inner dirt fill (QQ flat look) */
    fill(x, y, w, h, C(0x6D3F1B));
    fill(x + 2, y + 2, w - 4, h - 4, C(0x8D5A2B));
    fill(x + 3, y + 3, w - 6, h - 6, watered ? C(0x8A5A32) : C(0xC8905A));
    /* lighter inner highlight */
    fill(x + 4, y + 4, w - 8, 2, watered ? C(0x9C6A3E) : C(0xDEA96E));
    /* dirt rows */
    for (int ry = y + 6; ry < y + h - 4; ry += 6) {
        hline(x + 4, ry, w - 8, watered ? C(0x7A4C28) : C(0xB57B45));
    }
    int cx = x + w / 2 - 8;
    int cy = y + h / 2 - 8;
    if (stage > 0 && seed) {
        pet_sv_id_t crop = pet_sv_crop_sprite(seed, stage);
        pet_sv_blit(s_pix, SC_W, SC_H, cx, cy, crop);
        if (stage >= 3 && (frame / 4) % 2 == 0) {
            pet_sv_blit(s_pix, SC_W, SC_H, x + w - 16, y + 2, PET_SV_STAR);
            pet_sv_blit(s_pix, SC_W, SC_H, x + 2, y + 2, PET_SV_STAR);
        }
    } else {
        /* empty plot: big flat plus */
        fill(x + w / 2 - 1, y + 6, 3, h - 12, C(0xFFF3C4));
        fill(x + 6, y + h / 2 - 1, w - 12, 3, C(0xFFF3C4));
        fill(x + w / 2, y + 7, 1, h - 14, C(0x8D5A2B));
        fill(x + 7, y + h / 2, w - 14, 1, C(0x8D5A2B));
    }
    if (selected) {
        lv_color_t c = ((frame / 3) % 2 == 0) ? C(0xFFCA28) : C(0xFFF176);
        rect_outline(x - 2, y - 2, w + 4, h + 4, c);
        rect_outline(x - 1, y - 1, w + 2, h + 2, c);
        rect_outline(x, y, w, h, c);
    }
}

static void farm_draw_chicken(int x, int y, int frame)
{
    int bob = (frame / 4) % 2;
    fill(x + 4, y + 6 + bob, 10, 7, C(0xFFF176));
    disc(x + 9, y + 5 + bob, 4, C(0xFFEE58));
    fill(x + 12, y + 6 + bob, 3, 2, C(0xEF5350)); /* beak */
    px(x + 8, y + 4 + bob, C(0x212121));
    fill(x + 6, y + 2 + bob, 4, 3, C(0xE53935)); /* comb */
    fill(x + 5, y + 13 + bob, 2, 3, C(0xFFCC80));
    fill(x + 10, y + 13 + bob, 2, 3, C(0xFFCC80));
}

static void farm_draw_cow(int x, int y, int frame)
{
    int bob = (frame / 5) % 2;
    fill(x + 2, y + 6 + bob, 16, 9, C(0xFAFAFA));
    disc(x + 5, y + 5 + bob, 4, C(0xEEEEEE));
    fill(x + 14, y + 7 + bob, 5, 4, C(0xFAFAFA)); /* head */
    px(x + 16, y + 8 + bob, C(0x212121));
    fill(x + 6, y + 8 + bob, 4, 3, C(0x795548)); /* spot */
    fill(x + 11, y + 10 + bob, 3, 2, C(0x6D4C41));
    fill(x + 4, y + 14 + bob, 2, 3, C(0xBDBDBD));
    fill(x + 8, y + 14 + bob, 2, 3, C(0xBDBDBD));
    fill(x + 12, y + 14 + bob, 2, 3, C(0xBDBDBD));
    fill(x + 15, y + 14 + bob, 2, 3, C(0xBDBDBD));
}

static void farm_draw_pen(int x, int y, int w, int h, uint8_t animal, uint8_t ready,
                          bool selected, int frame)
{
    /* QQ flat pen: rounded grass pad, thick wood frame, centered big animal */
    fill(x, y, w, h, C(0x6D3F1B));
    fill(x + 2, y + 2, w - 4, h - 4, C(0x8D5A2B));
    fill(x + 3, y + 3, w - 6, h - 6, C(0x9CCC65));
    fill(x + 4, y + 4, w - 8, 2, C(0xB9DB8A));
    int bob = (frame / 4) % 2;
    int ax = x + w / 2 - 8;
    int ay = y + h / 2 - 9 + bob;
    if (animal == 1) {
        pet_sv_blit(s_pix, SC_W, SC_H, ax, ay, PET_SV_CHICKEN);
    } else if (animal == 2) {
        pet_sv_blit(s_pix, SC_W, SC_H, ax, ay, PET_SV_COW);
    } else {
        /* empty pen: soft nest */
        fill(x + w / 2 - 6, y + h / 2, 12, 5, C(0xFFF3C4));
        hline(x + w / 2 - 6, y + h / 2 + 1, 12, C(0xFFE082));
    }
    if (ready) {
        int fy = y + 3 + ((frame / 3) % 3);
        int ic = (animal == 1) ? PET_SV_IT_EGG : PET_SV_IT_MILK;
        /* bubble */
        fill(x + w - 15, fy - 1, 13, 13, C(0xFFFFFF));
        rect_outline(x + w - 15, fy - 1, 13, 13, C(0x6D3F1B));
        pet_sv_blit(s_pix, SC_W, SC_H, x + w - 14, fy, (pet_sv_id_t)ic);
        if ((frame / 4) % 2 == 0) {
            pet_sv_blit(s_pix, SC_W, SC_H, x + w - 9, fy - 3, PET_SV_STAR);
        }
    }
    if (selected) {
        lv_color_t c = ((frame / 3) % 2 == 0) ? C(0xFFCA28) : C(0xFFF176);
        rect_outline(x - 2, y - 2, w + 4, h + 4, c);
        rect_outline(x - 1, y - 1, w + 2, h + 2, c);
    }
}

static void scene_farm_view(const pet_farm_view_t *view, int frame)
{
    int cloud = (frame / 5) % 40;
    bool ranch = view && view->ranch;
    bool in_ranch = ranch || (view && view->sel >= 6);

    /* bright QQ sky: flat blue + sun + clouds */
    fill(0, 0, SC_W, 22, C(0x4FC3F7));
    fill(0, 0, SC_W, 2, C(0x29B6F6));
    disc(146, 11, 7, C(0xFFEE58));
    disc(146, 11, 5, C(0xFFF176));
    disc(16 + cloud, 8, 5, C(0xFFFFFF));
    disc(22 + cloud, 7, 6, C(0xFFFFFF));
    disc(18 + cloud, 10, 6, C(0xFFFFFF));

    /* grass field */
    fill(0, 22, SC_W, SC_H - 22, C(0x8BC34A));
    fill(0, 22, SC_W, 3, C(0x7CB342));
    /* soft highlight bands */
    fill(0, 34, SC_W, 5, C(0xA2D24E));
    fill(0, 76, SC_W, 5, C(0x9CD06F));

    /* center dirt path (separates ranch top / farm bottom) */
    fill(72, 22, 16, 40, C(0xD8B48A));
    for (int y = 22; y < 62; y++) {
        int half = 8 + (62 - y) / 6;
        fill(80 - half, y, half * 2, 1, C(0xC9A06A));
    }

    /* ---- ranch top: farmhouse centered over path, pens left/right ---- */
    /* big farmhouse with thatched roof */
    fill(64, 34, 32, 18, C(0xFFCC80));
    fill(62, 30, 36, 7, C(0xF4B04C));
    /* roof peak */
    for (int i = 0; i < 7; i++) {
        fill(66 + i, 30 - i, 28 - i * 2, 1, C(0xE8A33D));
    }
    fill(78, 44, 8, 8, C(0x8D5A2B));
    fill(68, 38, 7, 5, C(0xFFF3C4));
    fill(87, 38, 7, 5, C(0xFFF3C4));
    /* chimney */
    fill(86, 26, 5, 6, C(0xB57B45));
    if ((frame / 6) % 2 == 0) {
        disc(89, 23, 2, C(0xECEFF1));
    }

    /* apple tree left of house */
    farm_draw_tree(46, 40, 0x43A047, 0x66BB6A);
    disc(50, 42, 2, C(0xE53935));
    disc(55, 44, 2, C(0xE53935));

    /* two ranch pens flanking the house */
    int pen_w = 34, pen_h = 26;
    farm_draw_pen(4, 30, pen_w, pen_h,
                  view ? view->pen_animal[0] : 0,
                  view ? view->pen_ready[0] : 0,
                  in_ranch && view && view->sel == 6, frame);
    farm_draw_pen(122, 30, pen_w, pen_h,
                  view ? view->pen_animal[1] : 0,
                  view ? view->pen_ready[1] : 0,
                  in_ranch && view && view->sel == 7, frame);

    /* ---- farm bottom: 2x3 big crop plots with wood frame ---- */
    fill(4, 62, 152, 50, C(0x6D3F1B));
    fill(6, 64, 148, 46, C(0x8D5A2B));
    fill(8, 66, 144, 42, C(0xC8905A));
    fill(8, 66, 144, 42, C(0xB57B45));
    fill(8, 66, 144, 3, C(0xDEA96E));
    /* divider strip label gap */
    fill(8, 64, 144, 2, C(0x8D5A2B));

    const int pw = 46, ph = 20;
    for (int i = 0; i < 6; i++) {
        int col = i % 3;
        int row = i / 3;
        int px0 = 10 + col * (pw + 1);
        int py0 = 67 + row * (ph + 1);
        uint8_t st = view ? view->plot_stage[i] : 0;
        uint8_t sd = view ? view->plot_seed[i] : 0;
        uint8_t wt = view ? view->plot_watered[i] : 0;
        farm_draw_plot(px0, py0, pw, ph, sd, st, wt,
                       !in_ranch && view && view->sel == i, frame);
    }

    /* bottom tool bar: rounded wood strip */
    fill(2, 112, 156, 14, C(0x6D3F1B));
    fill(4, 114, 152, 10, C(0x8D5A2B));
    fill(5, 115, 150, 8, C(0xB57B45));
    /* tool icons left */
    pet_sv_blit(s_pix, SC_W, SC_H, 10, 114, PET_SV_TOOL_CAN);
    pet_sv_blit(s_pix, SC_W, SC_H, 30, 114, PET_SV_TOOL_HOE);
    pet_sv_blit(s_pix, SC_W, SC_H, 50, 114, PET_SV_IT_SEED_WHEAT);
    /* mode chip right: farm (crop) / ranch (animal) */
    if (!in_ranch) {
        fill(122, 114, 32, 10, C(0xFFF3C4));
        rect_outline(122, 114, 32, 10, C(0x6D3F1B));
        pet_sv_blit(s_pix, SC_W, SC_H, 124, 113, PET_SV_CROP_WHEAT_2);
        pet_sv_blit(s_pix, SC_W, SC_H, 138, 113, PET_SV_CROP_TOMATO_2);
    } else {
        fill(122, 114, 32, 10, C(0xFFF3C4));
        rect_outline(122, 114, 32, 10, C(0x6D3F1B));
        pet_sv_blit(s_pix, SC_W, SC_H, 124, 113, PET_SV_CHICKEN);
        pet_sv_blit(s_pix, SC_W, SC_H, 138, 113, PET_SV_COW);
    }
    /* hint underline under tool for selected plot */
    if (!in_ranch && view && view->sel >= 0 && view->sel < 6) {
        int st = view->plot_stage[view->sel];
        pet_sv_id_t tool = (st == 0) ? PET_SV_TOOL_HOE
            : (st >= 3 ? PET_SV_IT_SEED_WHEAT : PET_SV_TOOL_CAN);
        hline(66, 116, 16, C(0xFFCA28));
        pet_sv_blit(s_pix, SC_W, SC_H, 66, 112, tool);
    }

    /* coin + money top-left */
    fill(6, 4, 46, 13, C(0x6D3F1B));
    fill(7, 5, 44, 11, C(0xFFF3C4));
    farm_draw_coin(13, 10);
    farm_draw_num(22, 8, view ? view->money : 0, 46, C(0x5D4037));
    /* day badge top-center */
    fill(64, 4, 26, 13, C(0x6D3F1B));
    fill(65, 5, 24, 11, C(0xFFF3C4));
    int day = view ? view->day : 1;
    fill(68, 7, 1, 7, C(0x5D4037));
    fill(69, 7, 3, 1, C(0x5D4037));
    fill(69, 13, 3, 1, C(0x5D4037));
    fill(72, 8, 1, 5, C(0x5D4037));
    farm_draw_num(75, 8, day, 88, C(0x5D4037));
}

static void scene_farm(int frame)
{
    pet_farm_view_t demo;
    memset(&demo, 0, sizeof(demo));
    demo.plot_stage[0] = 1;
    demo.plot_seed[0] = 30;
    demo.plot_stage[1] = 2;
    demo.plot_seed[1] = 31;
    demo.plot_stage[2] = 3;
    demo.plot_seed[2] = 32;
    demo.plot_stage[4] = 2;
    demo.plot_seed[4] = 33;
    demo.pen_animal[0] = 1;
    demo.pen_ready[0] = (frame / 8) % 2;
    demo.plot_watered[1] = 1;
    demo.plot_watered[2] = 1;
    demo.pen_animal[1] = 2;
    demo.sel = -1;
    scene_farm_view(&demo, frame);
}


static void apply_ambiance(int frame)
{
    if (!s_pix) {
        return;
    }
    if (s_amb_hour >= 19 || s_amb_hour < 6) {
        for (int i = 0; i < SC_W * SC_H; i++) {
            uint16_t c = s_pix[i].full;
            uint8_t r = (c >> 11) & 0x1F;
            uint8_t g = (c >> 5) & 0x3F;
            uint8_t b = c & 0x1F;
            r = (uint8_t)((r * 12) / 32);
            g = (uint8_t)((g * 14) / 64);
            b = (uint8_t)((b * 18) / 32);
            if (r > 31) r = 31;
            if (g > 63) g = 63;
            if (b > 31) b = 31;
            s_pix[i].full = (uint16_t)((r << 11) | (g << 5) | b);
        }
    } else if (s_amb_hour >= 17) {
        for (int i = 0; i < SC_W * SC_H; i++) {
            uint16_t c = s_pix[i].full;
            uint8_t r = (c >> 11) & 0x1F;
            uint8_t g = (c >> 5) & 0x3F;
            uint8_t b = c & 0x1F;
            r = (uint8_t)((r * 28) / 32);
            if (r > 31) r = 31;
            g = (uint8_t)((g * 22) / 64);
            b = (uint8_t)((b * 18) / 32);
            s_pix[i].full = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
    if (s_amb_rain) {
        int phase = frame % 7;
        for (int i = 0; i < 18; i++) {
            int x = (i * 17 + phase * 3) % SC_W;
            int y = (i * 11 + phase * 5) % SC_H;
            hline(x, y, 3, C(0xB3E5FC));
            hline(x + 1, y + 1, 2, C(0xE1F5FE));
        }
    }
}

void pet_scenes_set_ambiance(int hour, bool rain)
{
    if (hour < 0) hour = 0;
    if (hour > 23) hour = 23;
    s_amb_hour = hour;
    s_amb_rain = rain;
}

void pet_scenes_show_farm_view(const pet_farm_view_t *view, int frame)
{
    if (!s_pix) {
        if (!pet_scenes_init()) {
            return;
        }
    }
    scene_farm_view(view, frame);
    apply_ambiance(frame);
    s_cur = PET_SCENE_FARM;
    s_last_frame = -1; /* force next show() refresh */
    if (s_img) {
        lv_obj_invalidate(s_img);
    }
}

static void scene_river(int frame)
{
    int wave = (frame / 3) % 8;
    fill(0, 0, SC_W, 50, C(0x4FC3F7));
    disc(130, 16, 9, C(0xFFF59D));
    fill(0, 50, SC_W, 30, C(0x81C784));
    fill(0, 70, SC_W, SC_H - 70, C(0x29B6F6));
    for (int y = 78; y < SC_H; y += 6) {
        hline(10 + ((y + wave) % 10), y, 40, C(0xE1F5FE));
        hline(70 + ((y + wave * 2) % 12), y + 2, 36, C(0xB3E5FC));
    }
    fill(20, 40, 8, 30, C(0x5D4037));
    fill(18, 36, 30, 6, C(0x6D4C41));
    fill(44, 38, 2, 20, C(0x8D6E63));
    if ((frame / 4) % 2 == 0) {
        disc(100, 90, 3, C(0xFFF176));
    } else {
        disc(108, 96, 2, C(0xFFE082));
    }
}

static void scene_park(int frame)
{
    int cloud = (frame / 4) % 30;
    fill(0, 0, SC_W, 72, C(0x81D4FA));
    disc(130, 22, 12, C(0xFFEE58));
    disc(130, 22, 8, C(0xFFF176));
    disc(20 + cloud, 20, 7, C(0xFFFFFF));
    disc(30 + cloud, 18, 9, C(0xFFFFFF));
    disc(80 - cloud / 2, 28, 6, C(0xE3F2FD));
    fill(0, 72, SC_W, SC_H - 72, C(0x81C784));
    fill(0, 72, SC_W, 4, C(0x66BB6A));
    for (int y = 80; y < SC_H; y++) {
        int mid = 80 + (y - 80) / 3;
        int half = 10 + (y - 80) / 4;
        fill(mid - half, y, half * 2, 1, C(0xD7CCC8));
    }
    fill(18, 58, 6, 22, C(0x6D4C41));
    disc(21, 50, 14, C(0x2E7D32));
    disc(14, 54, 8, C(0x43A047));
    disc(28, 54, 8, C(0x66BB6A));
    fill(138, 60, 6, 20, C(0x5D4037));
    disc(141, 52, 12, C(0x388E3C));
    disc(134, 56, 7, C(0x66BB6A));
    fill(70, 86, 40, 4, C(0x8D6E63));
    fill(72, 90, 4, 10, C(0x6D4C41));
    fill(104, 90, 4, 10, C(0x6D4C41));
    fill(70, 82, 40, 3, C(0xA1887F));
    fill(30, 100, 36, 16, C(0x4FC3F7));
    fill(34, 104, 28, 8, C(0x29B6F6));
    if ((frame / 5) % 2 == 0) {
        hline(40, 108, 8, C(0xE1F5FE));
    } else {
        hline(48, 110, 8, C(0xE1F5FE));
    }
    disc(60, 78, 2, C(0xEF5350));
    disc(66, 76, 2, C(0xFFEE58));
    disc(120, 80, 2, C(0xAB47BC));
    disc(126, 78, 2, C(0xEC407A));
}

bool pet_scenes_init(void)
{
    if (s_pix) {
        return true;
    }
    s_pix = (lv_color_t *)heap_caps_malloc(SC_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_pix) {
        s_pix = (lv_color_t *)heap_caps_malloc(SC_BYTES, MALLOC_CAP_DEFAULT);
    }
    if (!s_pix) {
        ESP_LOGE(TAG, "no mem for scene (%u)", (unsigned)SC_BYTES);
        return false;
    }
    memset(&s_dsc, 0, sizeof(s_dsc));
    s_dsc.header.always_zero = 0;
    s_dsc.header.w = SC_W;
    s_dsc.header.h = SC_H;
    s_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    s_dsc.data_size = SC_BYTES;
    s_dsc.data = (const uint8_t *)s_pix;
    s_cur = PET_SCENE_COUNT;
    ESP_LOGI(TAG, "scene buffer %u bytes", (unsigned)SC_BYTES);
    return true;
}

void pet_scenes_deinit(void)
{
    s_img = NULL;
    s_cur = PET_SCENE_COUNT;
    s_last_frame = -1;
}

lv_obj_t *pet_scenes_attach(lv_obj_t *scr)
{
    if (!scr || !pet_scenes_init()) {
        return NULL;
    }
    s_img = lv_img_create(scr);
    lv_img_set_src(s_img, &s_dsc);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_set_size(s_img, SC_W, SC_H);
    lv_obj_clear_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_background(s_img);
    pet_scenes_show(PET_SCENE_HOME, 0);
    return s_img;
}

void pet_scenes_show(pet_scene_id_t id, int frame)
{
    if (!s_pix || id >= PET_SCENE_COUNT) {
        return;
    }
    int f4 = frame / 4;
    if (id == s_cur && f4 == s_last_frame) {
        return;
    }
    s_cur = id;
    s_last_frame = f4;

    switch (id) {
    case PET_SCENE_HOME:
        scene_home(frame);
        break;
    case PET_SCENE_SLEEP:
        scene_sleep(frame);
        break;
    case PET_SCENE_SCHOOL:
        scene_school(frame);
        break;
    case PET_SCENE_SHOP:
        scene_shop(frame);
        break;
    case PET_SCENE_PARK:
        scene_park(frame);
        break;
    case PET_SCENE_FARM:
        scene_farm(frame);
        break;
    case PET_SCENE_RIVER:
        scene_river(frame);
        break;
    default:
        scene_home(frame);
        break;
    }

    apply_ambiance(frame);

    if (s_img) {
        lv_obj_invalidate(s_img);
    }
}

pet_scene_id_t pet_scenes_current(void)
{
    return s_cur;
}
