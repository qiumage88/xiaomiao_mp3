#include "pet_scenes.h"
#include "pet_life.h"
#include "pet_sv_atlas.h"
#include "pet_scenes_int.h"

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

/* ------------------------------------------------------------------ */
/* Shared access for the tile-based farm / ranch / pond renderer.      */

lv_color_t *pet_scenes_buf(void)
{
    return s_pix;
}

void pet_scenes_invalidate(void)
{
    s_last_frame = -1; /* force next show() refresh */
    if (s_img) {
        lv_obj_invalidate(s_img);
    }
}

void pet_scenes_set_current(pet_scene_id_t id)
{
    s_cur = id;
}

void pet_scenes_apply_ambiance(int frame)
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
        pet_scenes_farm_demo(frame);
        break;
    case PET_SCENE_RIVER:
        pet_scenes_fish_idle(frame);
        break;
    default:
        scene_home(frame);
        break;
    }

    pet_scenes_apply_ambiance(frame);

    if (s_img) {
        lv_obj_invalidate(s_img);
    }
}

pet_scene_id_t pet_scenes_current(void)
{
    return s_cur;
}
