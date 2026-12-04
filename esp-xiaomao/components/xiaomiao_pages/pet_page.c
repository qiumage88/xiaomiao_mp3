#include "pet_page.h"
#include "pet_icons.h"
#include "pet_sprites.h"
#include "pet_act_anims.h"

#include "app_i18n.h"
#include "app_prefs.h"
#include "board_time.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"

#include <stdio.h>
#include <string.h>

#define PET_HUNGER_FULL_SEC   (8 * 3600)
#define PET_MOOD_FULL_SEC     (6 * 3600)
#define PET_CLEAN_FULL_SEC    (12 * 3600)
#define PET_FIT_FULL_SEC      (10 * 3600)
#define PET_TRAVEL_FULL_SEC   (18 * 3600)
#define PET_STAGE_CHILD_SEC   (24 * 3600)
#define PET_STAGE_TEEN_SEC    (3 * 24 * 3600)
#define PET_STAGE_ADULT_SEC   (7 * 24 * 3600)

/* Tamagotchi-style care loop (real-time seconds). */
#define PET_ATTENTION_THRESH       25
#define PET_ATTENTION_TO_SICK_SEC  (30 * 60)
#define PET_SLEEP_MIN_SEC          (15 * 60)
#define PET_WAKE_MOOD_PENALTY_PCT  30

#define PET_CANVAS_W          64
#define PET_CANVAS_H          64
#define PET_ANIM_PERIOD_MS    110
#define PET_ACTION_FALLBACK_TICKS  28  /* if SD anim missing */

#define PET_HUD_Y             2
#define PET_HUD_H             22
#define PET_ICON_SIZE         20
#define PET_ICON_GAP          3
#define PET_CANVAS_Y          30
#define PET_META_Y            96
#define PET_ACT_Y             110
#define PET_TOAST_Y           96
#define PET_BG_WHITE          0xFFFFFF
#define PET_TEXT_DARK         0x222222
#define PET_TEXT_MUTED        0x666666
#define PET_COL_HUNGER        0xFF8A4C
#define PET_COL_MOOD          0xFF6B9D
#define PET_COL_CLEAN         0x4FC3F7
#define PET_COL_HEALTH        0x66BB6A
#define PET_COL_FIT           0x7E57C2
#define PET_COL_TRAVEL        0x42A5F5

typedef struct {
    const char *id; /* /sdcard/pet/<id>.bin */
    const char *name_zh;
    const char *name_en;
    const char *toast_zh;
    const char *toast_en;
    uint8_t bump_feed;
    uint8_t bump_mood;
    uint8_t bump_clean;
    uint8_t bump_fit;
    uint8_t bump_travel;
    uint8_t ok_when_sick;   /* feed/clean/medicine/lights */
    uint8_t ok_when_sleep;  /* only lights */
    uint8_t is_medicine;
    uint8_t is_lights;
    pet_sprite_id_t spr; /* fallback pose if flash anim index missing */
} pet_act_def_t;

/* One row = one unique on-screen FX; frames from embedded pet_act_anims. */
static const pet_act_def_t s_act_defs[] = {
    { "feed",     "喂食", "Feed",   "吃饱啦!",     "Yummy!",      1, 0, 0, 0, 0, 1, 0, 0, 0, PET_SPR_FEED },
    { "play",     "玩耍", "Play",   "真开心!",     "Fun!",        0, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "clean",    "清洁", "Clean",  "好干净!",     "Fresh!",      0, 0, 1, 0, 0, 1, 0, 0, 0, PET_SPR_CLEAN },
    { "medicine", "吃药", "Meds",   "药吃完了!",   "All better!", 0, 1, 0, 0, 0, 1, 0, 1, 0, PET_SPR_CLEAN },
    { "lights",   "关灯", "Lights", "关灯睡觉~",   "Lights out!", 0, 0, 0, 0, 0, 1, 1, 0, 1, PET_SPR_IDLE },
    { "nap",      "午睡", "Nap",    "呼呼大睡~",   "Zzz...",      0, 1, 0, 1, 0, 0, 0, 0, 0, PET_SPR_IDLE },
    { "fish",     "钓鱼", "Fish",   "钓到小鱼!",   "Caught one!", 1, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "read",     "读书", "Read",   "涨知识啦",    "Learned!",    0, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_IDLE },
    { "bath",     "泡澡", "Bath",   "泡得暖暖的",  "So cozy!",    0, 1, 1, 0, 0, 1, 0, 0, 0, PET_SPR_CLEAN },
    { "shop",     "逛街", "Shop",   "买到小礼物",  "Souvenir!",   0, 1, 0, 0, 1, 0, 0, 0, 0, PET_SPR_PLAY },
    { "picnic",   "野餐", "Picnic", "野餐真美味",  "Picnic yum!", 1, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_FEED },
    { "sing",     "唱歌", "Sing",   "喵呜~",       "La la la!",   0, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "stretch",  "伸展", "Stretch","筋骨活络!",   "Limber!",     0, 1, 0, 1, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "fit",      "健身", "Fit",    "练够啦!",     "Pumped!",     0, 1, 0, 1, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "travel",   "旅行", "Trip",   "旅途愉快!",   "Bon voyage!", 0, 1, 0, 0, 1, 0, 0, 0, 0, PET_SPR_PLAY },
};
#define PET_ACT_COUNT  ((int)(sizeof(s_act_defs) / sizeof(s_act_defs[0])))

static const char *const s_trip_zh[] = {
    "去了海边捡贝壳",
    "爬山看云海",
    "逛了夜市吃烤串",
    "寄回一张明信片",
    "在公园晒太阳",
    "遇见了老朋友",
    "采到三叶草!",
    "迷路后又回来了",
    "看了一场小雨",
    "带回一颗小石子",
};
static const char *const s_trip_en[] = {
    "Shells by the sea",
    "Climbed for clouds",
    "Night-market snacks",
    "Sent a postcard",
    "Sunbathed in park",
    "Met an old friend",
    "Found a clover!",
    "Got lost, came back",
    "Watched a shower",
    "Brought a pebble",
};
#define PET_TRIP_N  ((int)(sizeof(s_trip_zh) / sizeof(s_trip_zh[0])))

static const char *const s_away_go_zh[] = {
    "出门兜风去了...",
    "突然想去散步...",
    "背着小包出发了...",
};
static const char *const s_away_go_en[] = {
    "Went for a ride...",
    "Felt like a walk...",
    "Packed up and left...",
};
#define PET_AWAY_GO_N ((int)(sizeof(s_away_go_zh) / sizeof(s_away_go_zh[0])))

static const char *const s_away_back_zh[] = {
    "回来了!带了三叶草",
    "寄来一封短信",
    "带回路边的花",
    "说外面风很舒服",
    "口袋里有颗糖",
};
static const char *const s_away_back_en[] = {
    "Back! Found clover",
    "Sent a short note",
    "Brought a wildflower",
    "Says the breeze felt nice",
    "Pocket candy!",
};
#define PET_AWAY_BACK_N ((int)(sizeof(s_away_back_zh) / sizeof(s_away_back_zh[0])))

typedef enum {
    PET_VIS_HAPPY = 0,
    PET_VIS_NORMAL,
    PET_VIS_SAD,
    PET_VIS_SICK,
} pet_vis_t;

typedef enum {
    PET_STAT_HUNGER = 0,
    PET_STAT_MOOD,
    PET_STAT_CLEAN,
    PET_STAT_HEALTH,
    PET_STAT_COUNT,
} pet_stat_id_t;

typedef struct {
    lv_obj_t *icon;
    uint32_t color;
    const lv_img_dsc_t *levels[4];
} pet_stat_hud_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_canvas;
static lv_obj_t *s_meta;
static lv_obj_t *s_acts;
static lv_obj_t *s_toast;
static pet_stat_hud_t s_hud[PET_STAT_COUNT];
static const lv_font_t *s_font;

static lv_color_t s_cbuf[PET_CANVAS_W * PET_CANVAS_H];
static lv_draw_rect_dsc_t s_rect;
static lv_draw_line_dsc_t s_line;

static app_pet_state_t s_pet;
static int s_act; /* index into s_act_defs */
static pet_vis_t s_vis;
static app_pet_stage_t s_stage;
static int s_pct[PET_STAT_COUNT];

static uint16_t s_anim_tick;
static int16_t s_action_left; /* anim ticks of one-shot action; <0 = idle */
static int s_action_idx; /* which act FX is playing */
static int s_action_elapsed; /* ticks since action start */
static int64_t s_toast_until_us;
static int64_t s_last_stat_us;
static int64_t s_next_event_us;
static int64_t s_away_until_us;
static bool s_is_away;
static lv_anim_t s_bob_anim;
static bool s_bob_running;

static void show_toast(const char *msg, int ms);
static void start_bob_anim(void);
static void stop_bob_anim(void);
static void recompute_state(void);
static void refresh_stats_labels(void);
static void redraw_pet(void);

static void clear_action_anim(void)
{
    s_action_elapsed = 0;
}

static const char *pet_pick(const char *zh, const char *en)
{
    return app_prefs_get_lang() == APP_LANG_EN ? en : zh;
}

static bool pet_flag(uint32_t bit)
{
    return (s_pet.flags & bit) != 0;
}

static void pet_flag_set(uint32_t bit, bool on)
{
    if (on) {
        s_pet.flags |= bit;
    } else {
        s_pet.flags &= ~bit;
    }
}

static bool pet_is_sick(void)
{
    return pet_flag(APP_PET_FLAG_SICK);
}

static bool pet_is_sleeping(void)
{
    return pet_flag(APP_PET_FLAG_LIGHTS_OFF);
}

static bool pet_wants_attention(void)
{
    return pet_flag(APP_PET_FLAG_ATTENTION);
}

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static int decay_pct(uint32_t now, uint32_t last, uint32_t full_sec)
{
    if (full_sec == 0 || last == 0 || now < last) {
        return 0;
    }
    uint32_t elapsed = now - last;
    if (elapsed >= full_sec) {
        return 0;
    }
    return (int)(100u - (elapsed * 100u) / full_sec);
}

static int pct_to_level(int pct)
{
    pct = (int)clamp_u32((uint32_t)pct, 0, 100);
    if (pct <= 12) {
        return 0;
    }
    if (pct <= 37) {
        return 1;
    }
    if (pct <= 62) {
        return 2;
    }
    return 3;
}

static app_pet_stage_t pet_stage(uint32_t now, const app_pet_state_t *st)
{
    /* Egg stage removed — hatch immediately on adopt. */
    if (!st || st->birth_epoch == 0 || now < st->birth_epoch) {
        return APP_PET_STAGE_BABY;
    }
    uint32_t age = now - st->birth_epoch;
    if (age < PET_STAGE_CHILD_SEC) {
        return APP_PET_STAGE_BABY;
    }
    if (age < PET_STAGE_TEEN_SEC) {
        return APP_PET_STAGE_CHILD;
    }
    if (age < PET_STAGE_ADULT_SEC) {
        return APP_PET_STAGE_TEEN;
    }
    return APP_PET_STAGE_ADULT;
}

static const char *act_name(int act)
{
    if (act < 0 || act >= PET_ACT_COUNT) {
        return "?";
    }
    if (s_act_defs[act].is_lights) {
        return pet_is_sleeping() ? i18n_pet_act_lights_on() : i18n_pet_act_lights_off();
    }
    if (s_act_defs[act].is_medicine) {
        return i18n_pet_act_medicine();
    }
    return pet_pick(s_act_defs[act].name_zh, s_act_defs[act].name_en);
}

static const char *stage_label(void)
{
    switch (s_stage) {
    case APP_PET_STAGE_BABY:  return i18n_pet_stage_baby();
    case APP_PET_STAGE_CHILD: return i18n_pet_stage_child();
    case APP_PET_STAGE_TEEN:  return i18n_pet_stage_teen();
    case APP_PET_STAGE_ADULT: return i18n_pet_stage_adult();
    default:                  return i18n_pet_stage_baby();
    }
}

static pet_vis_t vis_from_stats(void)
{
    if (pet_is_sick()
        || s_pct[PET_STAT_HEALTH] < 25
        || s_pct[PET_STAT_HUNGER] < 20
        || s_pct[PET_STAT_CLEAN] < 20) {
        return PET_VIS_SICK;
    }
    if (pet_is_sleeping()) {
        return PET_VIS_SAD;
    }
    if (s_pct[PET_STAT_MOOD] >= 70 && s_pct[PET_STAT_HUNGER] >= 50
        && s_pct[PET_STAT_HEALTH] >= 60) {
        return PET_VIS_HAPPY;
    }
    if (s_pct[PET_STAT_MOOD] < 30 || pet_wants_attention()) {
        return PET_VIS_SAD;
    }
    return PET_VIS_NORMAL;
}

static void ensure_adopted(uint32_t now)
{
    if (s_pet.magic == APP_PET_MAGIC && s_pet.birth_epoch != 0) {
        return;
    }
    memset(&s_pet, 0, sizeof(s_pet));
    s_pet.magic = APP_PET_MAGIC;
    s_pet.birth_epoch = now;
    s_pet.last_feed_epoch = now;
    s_pet.last_play_epoch = now;
    s_pet.last_clean_epoch = now;
    s_pet.last_fit_epoch = now;
    s_pet.last_travel_epoch = now;
    s_pet.last_medicine_epoch = now;
    s_pet.last_sleep_epoch = now;
    s_pet.flags = 0;
    s_pet.attention_since_epoch = 0;
    s_pet.sleep_start_epoch = 0;
    app_prefs_pet_set(&s_pet);
}

static const char *attention_call_msg(void)
{
    if (s_pct[PET_STAT_HUNGER] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_hungry();
    }
    if (s_pct[PET_STAT_CLEAN] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_dirty();
    }
    if (s_pct[PET_STAT_MOOD] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_bored();
    }
    return i18n_pet_call_bored();
}

static void update_care_flags(uint32_t now)
{
    bool need = (!pet_is_sick() && !pet_is_sleeping()
                 && (s_pct[PET_STAT_HUNGER] < PET_ATTENTION_THRESH
                     || s_pct[PET_STAT_MOOD] < PET_ATTENTION_THRESH
                     || s_pct[PET_STAT_CLEAN] < PET_ATTENTION_THRESH));

    if (need) {
        if (!pet_wants_attention()) {
            pet_flag_set(APP_PET_FLAG_ATTENTION, true);
            s_pet.attention_since_epoch = now;
            app_prefs_pet_set(&s_pet);
        } else if (s_pet.attention_since_epoch != 0
                   && now > s_pet.attention_since_epoch
                   && (now - s_pet.attention_since_epoch) >= PET_ATTENTION_TO_SICK_SEC) {
            pet_flag_set(APP_PET_FLAG_SICK, true);
            pet_flag_set(APP_PET_FLAG_ATTENTION, false);
            s_pet.attention_since_epoch = 0;
            app_prefs_pet_set(&s_pet);
            show_toast(i18n_pet_sick(), 2000);
        }
    } else if (pet_wants_attention() && !pet_is_sick()) {
        /* Stats recovered (e.g. after care) — drop the call. */
        pet_flag_set(APP_PET_FLAG_ATTENTION, false);
        s_pet.attention_since_epoch = 0;
        app_prefs_pet_set(&s_pet);
    }
}

static void show_toast(const char *msg, int ms)
{
    if (!s_toast || !msg) {
        return;
    }
    lv_label_set_text(s_toast, msg);
    lv_obj_clear_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    if (s_meta) {
        lv_obj_add_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
    }
    s_toast_until_us = esp_timer_get_time() + (int64_t)ms * 1000;
}

static void clear_toast(void)
{
    if (s_toast) {
        lv_label_set_text(s_toast, "");
        lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_meta) {
        lv_obj_clear_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
    }
    s_toast_until_us = 0;
}

/** Fill with chroma key so transparent pixels dissolve into the white page. */
static void canvas_clear_transparent(void)
{
    lv_canvas_fill_bg(s_canvas, LV_COLOR_CHROMA_KEY, LV_OPA_COVER);
}

static void draw_fill(lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, lv_color_t c)
{
    s_rect.bg_color = c;
    s_rect.bg_opa = LV_OPA_COVER;
    s_rect.border_opa = LV_OPA_TRANSP;
    s_rect.radius = 0;
    lv_canvas_draw_rect(s_canvas, x, y, w, h, &s_rect);
}

static void draw_round(lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, lv_coord_t r, lv_color_t c)
{
    s_rect.bg_color = c;
    s_rect.bg_opa = LV_OPA_COVER;
    s_rect.border_opa = LV_OPA_TRANSP;
    s_rect.radius = r;
    lv_canvas_draw_rect(s_canvas, x, y, w, h, &s_rect);
}

static void draw_outline(lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, lv_coord_t r,
                         lv_color_t c, lv_coord_t bw)
{
    s_rect.bg_opa = LV_OPA_TRANSP;
    s_rect.border_color = c;
    s_rect.border_opa = LV_OPA_COVER;
    s_rect.border_width = bw;
    s_rect.radius = r;
    lv_canvas_draw_rect(s_canvas, x, y, w, h, &s_rect);
}

static void draw_line(lv_coord_t x1, lv_coord_t y1, lv_coord_t x2, lv_coord_t y2, lv_color_t c, lv_coord_t w)
{
    s_line.color = c;
    s_line.width = w;
    s_line.opa = LV_OPA_COVER;
    s_line.round_start = 1;
    s_line.round_end = 1;
    lv_point_t pts[2] = { { x1, y1 }, { x2, y2 } };
    lv_canvas_draw_line(s_canvas, pts, 2, &s_line);
}

static int stage_scale(void)
{
    switch (s_stage) {
    case APP_PET_STAGE_BABY:  return 0;
    case APP_PET_STAGE_CHILD: return 1;
    case APP_PET_STAGE_TEEN:  return 2;
    case APP_PET_STAGE_ADULT: return 3;
    default:                  return 1;
    }
}

static bool sprite_alpha_on(const uint8_t *alpha, int x, int y)
{
    int i = y * PET_SPRITE_W + x;
    return (alpha[i >> 3] & (uint8_t)(1u << (7 - (i & 7)))) != 0;
}

static void blit_sprite(pet_sprite_id_t id, int ox, int oy)
{
    if (id >= PET_SPR_COUNT) {
        id = PET_SPR_IDLE;
    }
    const pet_sprite_t *sp = &pet_sprites[id];
    const int base_x = (PET_CANVAS_W - PET_SPRITE_W) / 2 + ox;
    const int base_y = (PET_CANVAS_H - PET_SPRITE_H) / 2 + oy;
    for (int y = 0; y < PET_SPRITE_H; y++) {
        for (int x = 0; x < PET_SPRITE_W; x++) {
            if (!sprite_alpha_on(sp->alpha, x, y)) {
                continue;
            }
            int dx = base_x + x;
            int dy = base_y + y;
            if (dx < 0 || dy < 0 || dx >= PET_CANVAS_W || dy >= PET_CANVAS_H) {
                continue;
            }
            int pi = (y * PET_SPRITE_W + x) * 2;
            uint16_t raw = (uint16_t)sp->rgb[pi] | ((uint16_t)sp->rgb[pi + 1] << 8);
            if (raw == LV_COLOR_CHROMA_KEY.full) {
                continue;
            }
            lv_color_t c;
            c.full = raw;
            s_cbuf[dy * PET_CANVAS_W + dx] = c;
        }
    }
}

static void blit_rgb565_frame(const uint8_t *rgb, int fw, int fh, int ox, int oy)
{
    if (!rgb || fw <= 0 || fh <= 0) {
        return;
    }
    const int base_x = (PET_CANVAS_W - fw) / 2 + ox;
    const int base_y = (PET_CANVAS_H - fh) / 2 + oy;
    for (int y = 0; y < fh; y++) {
        for (int x = 0; x < fw; x++) {
            int dx = base_x + x;
            int dy = base_y + y;
            if (dx < 0 || dy < 0 || dx >= PET_CANVAS_W || dy >= PET_CANVAS_H) {
                continue;
            }
            int pi = (y * fw + x) * 2;
            uint16_t raw = (uint16_t)rgb[pi] | ((uint16_t)rgb[pi + 1] << 8);
            if (raw == LV_COLOR_CHROMA_KEY.full) {
                continue;
            }
            lv_color_t c;
            c.full = raw;
            s_cbuf[dy * PET_CANVAS_W + dx] = c;
        }
    }
}

static pet_sprite_id_t pick_sprite(int frame)
{
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT) {
        return s_act_defs[s_action_idx].spr;
    }
    if (pet_is_sleeping()) {
        return PET_SPR_SAD;
    }
    if (s_vis == PET_VIS_SAD || s_vis == PET_VIS_SICK) {
        return PET_SPR_SAD;
    }
    if ((frame % 28) >= 25) {
        return PET_SPR_BLINK;
    }
    return PET_SPR_IDLE;
}

static void draw_attention_mark(int frame)
{
    if (!pet_wants_attention() || pet_is_sleeping() || (frame % 8) >= 4) {
        return;
    }
    lv_color_t warn = ui_color(0xE53935);
    draw_round(48, 6, 6, 10, 2, warn);
    draw_fill(50, 18, 2, 2, warn);
}

static void draw_cat(int frame)
{
    const ui_theme_t *th = ui_theme_get();
    lv_color_t dim = ui_color(th->text_dim);

    canvas_clear_transparent();

    if (pet_is_sleeping()) {
        /* Dim night pad behind sleeping pet. */
        draw_fill(0, 0, PET_CANVAS_W, PET_CANVAS_H, ui_color(0x1A1A2E));
    }

    /* Playing an action: flash-embedded keyframes. */
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_ANIM_COUNT) {
        int hold = PET_ACT_HOLD_TICKS > 0 ? PET_ACT_HOLD_TICKS : 1;
        int fi = s_action_elapsed / hold;
        if (fi >= PET_ACT_ANIM_FRAMES) {
            fi = PET_ACT_ANIM_FRAMES - 1;
        }
        if (fi < 0) {
            fi = 0;
        }
        const uint8_t *rgb = pet_act_anims[s_action_idx].frames[fi];
        int bob = ((frame / 2) % 2) ? 0 : -1;
        blit_rgb565_frame(rgb, PET_ACT_FRAME_W, PET_ACT_FRAME_H, 0, bob);
        return;
    }

    int bob = ((frame / 4) % 2) ? -1 : 1;
    if (pet_is_sleeping()) {
        bob = ((frame / 10) % 2) ? 0 : 1;
    } else if (s_vis == PET_VIS_SAD || s_vis == PET_VIS_SICK) {
        bob = ((frame / 6) % 2) ? 0 : 1;
    } else if (s_vis == PET_VIS_HAPPY) {
        bob = ((frame / 3) % 2) ? -2 : 1;
    }

    int sc = stage_scale();
    int oy = bob + (sc < 2 ? 2 : 0);
    int ox = 0;
    if (pet_wants_attention() && !pet_is_sleeping()) {
        ox = ((frame / 3) % 2) ? -1 : 1; /* gentle shake when calling */
    }
    /* Action without SD: hold fallback pose. */
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT) {
        blit_sprite(s_act_defs[s_action_idx].spr, ox, oy);
        return;
    }
    blit_sprite(pick_sprite(frame), ox, oy);

    if (s_vis == PET_VIS_SICK && (frame % 10) < 5) {
        draw_round(40, 18, 3, 5, 1, dim);
    }
    draw_attention_mark(frame);
}

static void draw_away_scene(int frame)
{
    const ui_theme_t *th = ui_theme_get();
    lv_color_t dim = ui_color(th->text_dim);
    lv_color_t accent = ui_color(th->accent);
    canvas_clear_transparent();
    /* Tiny empty pad + bouncing dust — pet is out. */
    draw_round(18, 40, 28, 10, 4, dim);
    draw_fill(22, 38, 4, 2, accent);
    draw_fill(38, 38, 4, 2, accent);
    int ox = ((frame / 4) % 5) - 2;
    draw_fill(30 + ox, 28, 2, 2, accent);
    draw_fill(34 + ox, 24, 2, 2, accent);
}

static void redraw_pet(void)
{
    if (!s_canvas) {
        return;
    }
    if (s_is_away) {
        draw_away_scene(s_anim_tick);
    } else {
        draw_cat(s_anim_tick);
    }
}

static void stop_bob_anim(void)
{
    if (s_bob_running && s_canvas) {
        lv_anim_del(s_canvas, NULL);
        s_bob_running = false;
    }
}

static void anim_set_y(void *obj, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)obj, (lv_coord_t)v);
}

static void start_bob_anim(void)
{
    if (!s_canvas || s_is_away || pet_is_sleeping()) {
        stop_bob_anim();
        if (s_canvas && pet_is_sleeping()) {
            lv_obj_set_y(s_canvas, PET_CANVAS_Y);
        }
        return;
    }
    stop_bob_anim();
    /* Keep bob within the pet band — never into the top HUD. */
    lv_anim_init(&s_bob_anim);
    lv_anim_set_var(&s_bob_anim, s_canvas);
    lv_anim_set_values(&s_bob_anim, PET_CANVAS_Y, PET_CANVAS_Y - 2);
    lv_anim_set_time(&s_bob_anim, (s_vis == PET_VIS_HAPPY) ? 450 : 700);
    lv_anim_set_playback_time(&s_bob_anim, (s_vis == PET_VIS_HAPPY) ? 450 : 700);
    lv_anim_set_repeat_count(&s_bob_anim, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&s_bob_anim, lv_anim_path_ease_in_out);
    lv_anim_set_exec_cb(&s_bob_anim, anim_set_y);
    lv_anim_start(&s_bob_anim);
    s_bob_running = true;
}

static void hud_set_level(pet_stat_hud_t *hud, int pct)
{
    if (!hud || !hud->icon) {
        return;
    }
    int lv = pct_to_level(pct);
    lv_img_set_src(hud->icon, hud->levels[lv]);
    lv_obj_set_style_img_recolor(hud->icon, ui_color(hud->color), 0);
    lv_obj_set_style_img_recolor_opa(hud->icon, LV_OPA_COVER, 0);
}

static void refresh_stats_labels(void)
{
    char line[40];

    if (s_meta) {
        if (s_is_away) {
            lv_label_set_text(s_meta, pet_pick("出门中...", "Away..."));
        } else if (pet_is_sleeping()) {
            lv_label_set_text(s_meta, i18n_pet_sleeping());
        } else if (pet_is_sick()) {
            lv_label_set_text(s_meta, i18n_pet_sick());
        } else if (pet_wants_attention()) {
            lv_label_set_text(s_meta, attention_call_msg());
        } else {
            snprintf(line, sizeof(line), "%s · %s", i18n_pet_name(), stage_label());
            lv_label_set_text(s_meta, line);
        }
    }

    for (int i = 0; i < PET_STAT_COUNT; i++) {
        hud_set_level(&s_hud[i], s_pct[i]);
    }

    if (s_acts) {
        snprintf(line, sizeof(line), "< %s >", act_name(s_act));
        lv_label_set_text(s_acts, line);
    }

    if (s_toast_until_us > 0 && esp_timer_get_time() >= s_toast_until_us) {
        clear_toast();
    }
}

static void recompute_state(void)
{
    uint32_t now = (uint32_t)board_time_get_epoch();
    if (now == 0) {
        if (s_meta) {
            lv_label_set_text(s_meta, i18n_pet_need_time());
            lv_obj_clear_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    ensure_adopted(now);

    s_pct[PET_STAT_HUNGER] = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
    s_pct[PET_STAT_MOOD] = decay_pct(now, s_pet.last_play_epoch, PET_MOOD_FULL_SEC);
    s_pct[PET_STAT_CLEAN] = decay_pct(now, s_pet.last_clean_epoch, PET_CLEAN_FULL_SEC);
    int fit = decay_pct(now, s_pet.last_fit_epoch, PET_FIT_FULL_SEC);
    int travel = decay_pct(now, s_pet.last_travel_epoch, PET_TRAVEL_FULL_SEC);

    /* Hunger / fitness drag mood down. */
    s_pct[PET_STAT_MOOD] -= (100 - s_pct[PET_STAT_HUNGER]) / 4;
    s_pct[PET_STAT_MOOD] -= (100 - fit) / 6;
    if (s_pct[PET_STAT_MOOD] < 0) {
        s_pct[PET_STAT_MOOD] = 0;
    }

    /* Health blends vitals; fitness & travel raise it. */
    int health = (s_pct[PET_STAT_HUNGER] * 28
                  + s_pct[PET_STAT_MOOD] * 22
                  + s_pct[PET_STAT_CLEAN] * 22
                  + fit * 14
                  + travel * 14) / 100;
    if (pet_is_sick()) {
        health = health * 45 / 100;
        if (health > 35) {
            health = 35;
        }
    }
    if (health < 0) {
        health = 0;
    }
    if (health > 100) {
        health = 100;
    }
    s_pct[PET_STAT_HEALTH] = health;

    s_stage = pet_stage(now, &s_pet);
    update_care_flags(now);

    pet_vis_t next = vis_from_stats();
    bool vis_changed = (next != s_vis);
    s_vis = next;
    if (vis_changed && s_action_left < 0 && !pet_is_sleeping()) {
        start_bob_anim();
    }
}

static void refresh_ui(void)
{
    if (!s_scr) {
        return;
    }
    recompute_state();
    refresh_stats_labels();
    redraw_pet();
}

static void make_stat_icon(lv_obj_t *scr, pet_stat_hud_t *hud, int index,
                           uint32_t color,
                           const lv_img_dsc_t *l0, const lv_img_dsc_t *l1,
                           const lv_img_dsc_t *l2, const lv_img_dsc_t *l3)
{
    hud->color = color;
    hud->levels[0] = l0;
    hud->levels[1] = l1;
    hud->levels[2] = l2;
    hud->levels[3] = l3;

    hud->icon = lv_img_create(scr);
    lv_img_set_src(hud->icon, l0);
    lv_obj_set_size(hud->icon, PET_ICON_SIZE, PET_ICON_SIZE);
    lv_obj_set_pos(hud->icon, 4 + index * (PET_ICON_SIZE + PET_ICON_GAP), PET_HUD_Y + 1);
    lv_obj_set_style_img_recolor(hud->icon, ui_color(color), 0);
    lv_obj_set_style_img_recolor_opa(hud->icon, LV_OPA_COVER, 0);
}

static lv_obj_t *create_screen(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(PET_BG_WHITE), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Top HUD: hunger / mood / clean / health (20px icons). */
    make_stat_icon(scr, &s_hud[PET_STAT_HUNGER], 0, PET_COL_HUNGER,
                   &pet_icon_hunger_0, &pet_icon_hunger_1,
                   &pet_icon_hunger_2, &pet_icon_hunger_3);
    make_stat_icon(scr, &s_hud[PET_STAT_MOOD], 1, PET_COL_MOOD,
                   &pet_icon_mood_0, &pet_icon_mood_1,
                   &pet_icon_mood_2, &pet_icon_mood_3);
    make_stat_icon(scr, &s_hud[PET_STAT_CLEAN], 2, PET_COL_CLEAN,
                   &pet_icon_clean_0, &pet_icon_clean_1,
                   &pet_icon_clean_2, &pet_icon_clean_3);
    make_stat_icon(scr, &s_hud[PET_STAT_HEALTH], 3, PET_COL_HEALTH,
                   &pet_icon_health_0, &pet_icon_health_1,
                   &pet_icon_health_2, &pet_icon_health_3);

    s_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_canvas, s_cbuf, PET_CANVAS_W, PET_CANVAS_H,
                         LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED);
    lv_obj_set_size(s_canvas, PET_CANVAS_W, PET_CANVAS_H);
    lv_obj_set_pos(s_canvas, (LV_HOR_RES - PET_CANVAS_W) / 2, PET_CANVAS_Y);
    lv_obj_set_style_bg_opa(s_canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_canvas, 0, 0);
    lv_obj_set_style_pad_all(s_canvas, 0, 0);
    lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_SCROLLABLE);

    lv_draw_rect_dsc_init(&s_rect);
    lv_draw_line_dsc_init(&s_line);

    s_meta = lv_label_create(scr);
    lv_obj_set_style_text_font(s_meta, s_font, 0);
    lv_obj_set_style_text_color(s_meta, ui_color(PET_TEXT_MUTED), 0);
    lv_obj_set_width(s_meta, LV_HOR_RES - 8);
    lv_label_set_long_mode(s_meta, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_meta, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_meta, 4, PET_META_Y);

    s_toast = lv_label_create(scr);
    lv_label_set_text(s_toast, "");
    lv_obj_set_style_text_font(s_toast, s_font, 0);
    lv_obj_set_style_text_color(s_toast, ui_color(PET_COL_MOOD), 0);
    lv_obj_set_width(s_toast, LV_HOR_RES - 8);
    lv_label_set_long_mode(s_toast, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_toast, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_toast, 4, PET_TOAST_Y);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);

    s_acts = lv_label_create(scr);
    lv_obj_set_style_text_font(s_acts, s_font, 0);
    lv_obj_set_style_text_color(s_acts, ui_color(PET_TEXT_DARK), 0);
    lv_obj_set_width(s_acts, LV_HOR_RES - 8);
    lv_label_set_long_mode(s_acts, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_acts, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_acts, 4, PET_ACT_Y);

    return scr;
}

static void ensure_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    stop_bob_anim();
    clear_action_anim();
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_canvas = NULL;
    s_meta = NULL;
    s_acts = NULL;
    s_toast = NULL;
    memset(s_hud, 0, sizeof(s_hud));
    lv_obj_del_async(old);
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    ensure_font();
    s_scr = create_screen();
}

static void apply_act_bumps(const pet_act_def_t *def, uint32_t now)
{
    if (def->bump_feed) {
        s_pet.last_feed_epoch = now;
        s_pet.total_feed++;
    }
    if (def->bump_mood) {
        s_pet.last_play_epoch = now;
        s_pet.total_play++;
    }
    if (def->bump_clean) {
        s_pet.last_clean_epoch = now;
        s_pet.total_clean++;
    }
    if (def->bump_fit) {
        s_pet.last_fit_epoch = now;
        s_pet.total_fit++;
    }
    if (def->bump_travel) {
        s_pet.last_travel_epoch = now;
        s_pet.total_travel++;
    }
}

static void start_away(void)
{
    if (pet_is_sick() || pet_wants_attention() || pet_is_sleeping()) {
        return;
    }
    uint32_t r = esp_random();
    int gi = (int)(r % (uint32_t)PET_AWAY_GO_N);
    s_is_away = true;
    s_away_until_us = esp_timer_get_time()
        + (int64_t)(8000 + (r % 7000)) * 1000; /* 8–15s */
    s_action_left = -1;
    s_action_idx = -1;
    clear_action_anim();
    stop_bob_anim();
    show_toast(pet_pick(s_away_go_zh[gi], s_away_go_en[gi]), 1800);
    if (s_meta) {
        lv_label_set_text(s_meta, pet_pick("出门中...", "Away..."));
        lv_obj_clear_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
    }
    redraw_pet();
}

static void finish_away(void)
{
    uint32_t now = (uint32_t)board_time_get_epoch();
    uint32_t r = esp_random();
    int bi = (int)(r % (uint32_t)PET_AWAY_BACK_N);
    s_is_away = false;
    s_away_until_us = 0;
    if (now != 0) {
        ensure_adopted(now);
        s_pet.last_travel_epoch = now;
        s_pet.total_travel++;
        s_pet.last_play_epoch = now;
        app_prefs_pet_set(&s_pet);
    }
    show_toast(pet_pick(s_away_back_zh[bi], s_away_back_en[bi]), 2200);
    recompute_state();
    refresh_stats_labels();
    start_bob_anim();
    redraw_pet();
}

static void do_lights_toggle(uint32_t now)
{
    if (pet_is_sleeping()) {
        uint32_t slept = 0;
        if (s_pet.sleep_start_epoch != 0 && now > s_pet.sleep_start_epoch) {
            slept = now - s_pet.sleep_start_epoch;
        }
        pet_flag_set(APP_PET_FLAG_LIGHTS_OFF, false);
        s_pet.sleep_start_epoch = 0;
        if (slept < PET_SLEEP_MIN_SEC) {
            /* Early wake mood penalty. */
            uint32_t back = (PET_MOOD_FULL_SEC * PET_WAKE_MOOD_PENALTY_PCT) / 100u;
            if (back > now) {
                s_pet.last_play_epoch = 1;
            } else {
                s_pet.last_play_epoch = now - back;
            }
            show_toast(i18n_pet_wake_early(), 2200);
        } else {
            s_pet.last_play_epoch = now;
            s_pet.last_fit_epoch = now;
            s_pet.last_sleep_epoch = now;
            show_toast(i18n_pet_lights_on(), 1800);
        }
        app_prefs_pet_set(&s_pet);
        start_bob_anim();
        return;
    }

    pet_flag_set(APP_PET_FLAG_LIGHTS_OFF, true);
    s_pet.sleep_start_epoch = now;
    s_pet.last_sleep_epoch = now;
    /* Rest recovers mood / fitness a bit. */
    s_pet.last_play_epoch = now;
    s_pet.last_fit_epoch = now;
    app_prefs_pet_set(&s_pet);
    stop_bob_anim();
    show_toast(i18n_pet_lights_off(), 1800);
}

static void do_action(int act)
{
    uint32_t now = (uint32_t)board_time_get_epoch();
    if (now == 0) {
        show_toast(i18n_pet_need_time(), 1500);
        return;
    }
    if (s_is_away) {
        show_toast(pet_pick("还在外面呢...", "Still out..."), 1200);
        return;
    }
    if (act < 0 || act >= PET_ACT_COUNT) {
        return;
    }
    ensure_adopted(now);

    const pet_act_def_t *def = &s_act_defs[act];

    if (pet_is_sleeping() && !def->ok_when_sleep) {
        show_toast(i18n_pet_sleep_block(), 1400);
        return;
    }
    if (pet_is_sick() && !def->ok_when_sick) {
        show_toast(i18n_pet_need_medicine(), 1600);
        return;
    }

    if (def->is_lights) {
        do_lights_toggle(now);
        recompute_state();
        refresh_stats_labels();
        redraw_pet();
        return;
    }

    if (def->is_medicine) {
        if (!pet_is_sick()) {
            show_toast(pet_pick("现在很健康", "Already healthy"), 1400);
            return;
        }
        pet_flag_set(APP_PET_FLAG_SICK, false);
        pet_flag_set(APP_PET_FLAG_ATTENTION, false);
        s_pet.attention_since_epoch = 0;
        s_pet.last_medicine_epoch = now;
        s_pet.last_play_epoch = now;
        apply_act_bumps(def, now);
        app_prefs_pet_set(&s_pet);
        show_toast(i18n_pet_medicine_ok(), 2200);
    } else {
        apply_act_bumps(def, now);
        /* Care that fixes a low need clears the call sooner. */
        if (def->bump_feed || def->bump_clean || def->bump_mood) {
            pet_flag_set(APP_PET_FLAG_ATTENTION, false);
            s_pet.attention_since_epoch = 0;
        }
        app_prefs_pet_set(&s_pet);

        const char *toast = pet_pick(def->toast_zh, def->toast_en);
        if (def->bump_travel) {
            int ti = (int)(esp_random() % (uint32_t)PET_TRIP_N);
            toast = pet_pick(s_trip_zh[ti], s_trip_en[ti]);
        }
        show_toast(toast, 2200);
    }

    clear_action_anim();
    s_action_idx = act;
    s_action_elapsed = 0;
    {
        int hold = PET_ACT_HOLD_TICKS > 0 ? PET_ACT_HOLD_TICKS : 1;
        if (act < PET_ACT_ANIM_COUNT) {
            s_action_left = PET_ACT_ANIM_FRAMES * hold;
            if (def->bump_travel) {
                s_action_left += hold * 2;
            }
        } else {
            s_action_left = PET_ACTION_FALLBACK_TICKS + (def->bump_travel ? 6 : 0);
        }
    }
    stop_bob_anim();
    recompute_state();
    refresh_stats_labels();
    redraw_pet();
}

void pet_page_build(void)
{
    ensure_font();
}

static void pet_page_enter(void)
{
    app_prefs_pet_get(&s_pet);
    s_act = 0;
    s_action_left = -1;
    s_action_idx = -1;
    clear_action_anim();
    s_anim_tick = 0;
    s_toast_until_us = 0;
    s_last_stat_us = 0;
    s_is_away = false;
    s_away_until_us = 0;
    s_next_event_us = esp_timer_get_time() + 15000000LL; /* first outing chance ~15s */
    s_vis = PET_VIS_NORMAL;
    ensure_ui();
    lv_scr_load(s_scr);
    refresh_ui();
    start_bob_anim();
    lv_refr_now(lv_disp_get_default());
}

static void pet_page_update(void)
{
    if (!s_scr) {
        return;
    }

    int64_t now_us = esp_timer_get_time();

    static int64_t s_last_anim_us;
    if (now_us - s_last_anim_us >= (int64_t)PET_ANIM_PERIOD_MS * 1000) {
        s_last_anim_us = now_us;
        s_anim_tick++;
        if (s_action_left >= 0) {
            s_action_elapsed++;
            s_action_left--;
            if (s_action_left < 0) {
                clear_action_anim();
                s_action_idx = -1;
                start_bob_anim();
            }
        }
        redraw_pet();
    }

    if (s_is_away && s_away_until_us > 0 && now_us >= s_away_until_us) {
        finish_away();
    } else if (!s_is_away && s_action_left < 0 && now_us >= s_next_event_us) {
        /* Travel-frog idle: random outing while hanging around. */
        s_next_event_us = now_us + (int64_t)(18000 + (esp_random() % 22000)) * 1000;
        if (!pet_is_sick() && !pet_wants_attention() && !pet_is_sleeping()
            && (esp_random() % 100u) < 40u) {
            start_away();
        }
    }

    if (now_us - s_last_stat_us >= 1000000LL) {
        s_last_stat_us = now_us;
        recompute_state();
        refresh_stats_labels();
    } else if (s_toast_until_us > 0 && now_us >= s_toast_until_us) {
        clear_toast();
    }
}

static void pet_page_exit(void)
{
    destroy_ui();
}

void pet_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        page_back();
        return;
    }
    if (key == LV_KEY_LEFT) {
        s_act = (s_act + PET_ACT_COUNT - 1) % PET_ACT_COUNT;
        refresh_stats_labels();
        return;
    }
    if (key == LV_KEY_RIGHT) {
        s_act = (s_act + 1) % PET_ACT_COUNT;
        refresh_stats_labels();
        return;
    }
    if (key == LV_KEY_ENTER) {
        do_action(s_act);
    }
}

const page_interface_t page_pet_interface = {
    .id = PAGE_PET,
    .init = pet_page_enter,
    .update = pet_page_update,
    .exit = pet_page_exit,
};
