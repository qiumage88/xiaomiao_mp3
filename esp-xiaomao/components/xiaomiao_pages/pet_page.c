#include "pet_page.h"
#include "pet_fx.h"
#include "pet_icons.h"
#include "pet_scenes.h"
#include "pet_sprites.h"
#include "pet_act_anims.h"
#include "pet_life.h"
#include "pet_sv_atlas.h"

#include "app_i18n.h"
#include "app_prefs.h"
#include "board_time.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define PET_HUNGER_FULL_SEC    (8 * 3600)
#define PET_ENERGY_FULL_SEC    (6 * 3600)
#define PET_STAMINA_FULL_SEC   (10 * 3600)
#define PET_CLEAN_FULL_SEC     (12 * 3600)
#define PET_TRAVEL_FULL_SEC    (18 * 3600)
#define PET_MOOD_FULL_SEC      PET_ENERGY_FULL_SEC /* legacy alias */
#define PET_FIT_FULL_SEC       PET_STAMINA_FULL_SEC
#define PET_STAGE_CHILD_SEC    (24 * 3600)
#define PET_STAGE_TEEN_SEC     (3 * 24 * 3600)
#define PET_STAGE_ADULT_SEC    (7 * 24 * 3600)

/* Tamagotchi-style care loop (real-time seconds). */
#define PET_ATTENTION_THRESH       25
#define PET_ATTENTION_TO_SICK_SEC  (30 * 60)
#define PET_SLEEP_MIN_SEC          (15 * 60)
#define PET_WAKE_ENERGY_PENALTY_PCT 30
#define PET_STAMINA_FOOD_CAP       70
#define PET_HUNGER_OK_REST         40
#define PET_DUTY_TICK_SEC          600
#define PET_WORK_PAY_MIN           4
#define PET_WORK_PAY_MAX           12
#define PET_JOB_PAY                18
#define PET_JOB_COST_ENERGY        25
#define PET_JOB_COST_STAMINA       30

/* Local-time schedule (minutes from midnight). */
#define PET_SLEEP_START_MIN        (22 * 60)
#define PET_SLEEP_END_MIN          (7 * 60)
#define PET_SCHOOL_START_MIN       (8 * 60)
#define PET_SCHOOL_END_MIN         (16 * 60)
#define PET_WORK_START_MIN         (9 * 60)
#define PET_WORK_END_MIN           (17 * 60)
#define PET_MEAL_BF_LO             (7 * 60)
#define PET_MEAL_BF_HI             (9 * 60)
#define PET_MEAL_LU_LO             (11 * 60 + 30)
#define PET_MEAL_LU_HI             (13 * 60 + 30)
#define PET_MEAL_DI_LO             (17 * 60 + 30)
#define PET_MEAL_DI_HI             (19 * 60 + 30)

#define PET_CANVAS_W          64
#define PET_CANVAS_H          64
#define PET_ANIM_PERIOD_MS    110
#define PET_ACTION_FALLBACK_TICKS  28  /* if SD anim missing */

#define PET_HUD_Y             2
#define PET_HUD_H             22
#define PET_ICON_SIZE         20
#define PET_ICON_GAP          3
#define PET_BUFF_STRIP_Y      24
#define PET_BUFF_STRIP_W      54
#define PET_BUFF_STRIP_H      18
#define PET_BUFF_SLOTS        3
#define PET_CANVAS_Y          30
#define PET_META_Y            96
#define PET_ACT_Y             110
#define PET_TOAST_Y           96
#define PET_BG_WHITE          0xFFFFFF
#define PET_TEXT_DARK         0x222222
#define PET_TEXT_MUTED        0x666666
#define PET_COL_HUNGER        0xFF8A4C
#define PET_COL_ENERGY        0xFF6B9D
#define PET_COL_STAMINA       0x7E57C2
#define PET_COL_HEALTH        0x66BB6A
#define PET_COL_CLEAN         0x4FC3F7
#define PET_COL_MOOD          PET_COL_ENERGY
#define PET_COL_FIT           PET_COL_STAMINA
#define PET_COL_TRAVEL        0x42A5F5

typedef struct {
    const char *id; /* /sdcard/pet/<id>.bin */
    const char *name_zh;
    const char *name_en;
    const char *toast_zh;
    const char *toast_en;
    uint8_t bump_feed;     /* satiety; stamina +cap */
    uint8_t bump_energy;   /* recreation */
    uint8_t bump_clean;
    uint8_t bump_stamina;  /* rest (full) */
    uint8_t bump_travel;
    uint8_t cost_stamina;  /* exercise drains stamina */
    uint8_t ok_when_sick;
    uint8_t ok_when_sleep;
    uint8_t ok_on_duty;    /* allowed while school/work */
    uint8_t is_medicine;
    uint8_t is_lights;
    uint8_t is_job;        /* part-time earn */
    pet_sprite_id_t spr;
} pet_act_def_t;

/* Indices match pet_act_anims[]; shop slot doubles as part-time job. */
static const pet_act_def_t s_act_defs[] = {
    /* id, zh, en, toast_zh, toast_en, feed, energy, clean, stamina, travel, cost_sta, sick, sleep, duty, med, lights, job, spr */
    /* duty=1: care allowed during school/work (must be able to feed). */
    { "feed",     "喂食", "Feed",   "吃饱啦!",     "Yummy!",      1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_FEED },
    { "play",     "玩耍", "Play",   "精神多了!",   "Energized!",  0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "clean",    "清洁", "Clean",  "好干净!",     "Fresh!",      0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_CLEAN },
    { "medicine", "吃药", "Meds",   "药吃完了!",   "All better!", 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 0, 0, PET_SPR_CLEAN },
    { "lights",   "关灯", "Lights", "关灯睡觉~",   "Lights out!", 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, PET_SPR_IDLE },
    { "nap",      "午睡", "Nap",    "体力回来了",  "Rested!",     0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, PET_SPR_IDLE },
    { "fish",     "钓鱼", "Fish",   "去钓鱼吧",    "Go fish!",    0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, PET_SPR_PLAY },
    { "read",     "读书", "Read",   "放松一下",    "Relaxed!",    0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, PET_SPR_IDLE },
    { "bath",     "泡澡", "Bath",   "泡得暖暖的",  "So cozy!",    0, 1, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_CLEAN },
    { "shop",     "兼职", "Job",    "赚到金币啦!", "Earned!",     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, PET_SPR_PLAY },
    { "picnic",   "野餐", "Picnic", "野餐真美味",  "Picnic yum!", 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, PET_SPR_FEED },
    { "sing",     "唱歌", "Sing",   "心情不错",    "La la la!",   0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "stretch",  "伸展", "Stretch","精神一振!",   "Limber!",     0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "fit",      "健身", "Fit",    "出了身汗!",   "Pumped!",     0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "travel",   "旅行", "Trip",   "旅途愉快!",   "Bon voyage!", 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
    { "warehouse","仓库", "Storage","仓库",        "Storage",     0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_IDLE },
    { "farm",     "农场", "Farm",   "农场",        "Farm",        0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_PLAY },
    { "market",   "超市", "Market", "超市",        "Market",      0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, PET_SPR_PLAY },
    { "cook",     "做饭", "Cook",   "做饭",        "Cook",        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, PET_SPR_FEED },
};
#define PET_ACT_COUNT       ((int)(sizeof(s_act_defs) / sizeof(s_act_defs[0])))
#define PET_ACT_DETAIL_IDX  PET_ACT_COUNT

/* Two-level menu: root categories → actions (keeps s_act_defs indices for anims). */
typedef enum {
    PET_MG_ROOT = 0,
    PET_MG_CARE,
    PET_MG_FUN,
    PET_MG_OUT,
    PET_MG_HOME,
} pet_menu_group_t;

#define PET_MENU_OPEN_CARE   (-10)
#define PET_MENU_OPEN_FUN    (-11)
#define PET_MENU_OPEN_OUT    (-12)
#define PET_MENU_OPEN_HOME   (-13)
#define PET_MENU_DETAIL      (-2)

static const int8_t s_menu_root[] = {
    PET_MENU_OPEN_CARE, PET_MENU_OPEN_FUN, PET_MENU_OPEN_OUT, PET_MENU_OPEN_HOME, PET_MENU_DETAIL
};
/* feed play clean med lights nap bath */
static const int8_t s_menu_care[] = { 0, 1, 2, 3, 4, 5, 8 };
/* read sing stretch fit picnic */
static const int8_t s_menu_fun[]  = { 7, 11, 12, 13, 10 };
/* fish job travel */
static const int8_t s_menu_out[]  = { 6, 9, 14 };
/* warehouse farm market cook */
#define PET_MENU_SHIP  (-20)
static const int8_t s_menu_home[] = { 15, 16, 17, 18, PET_MENU_SHIP };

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
    PET_STAT_ENERGY,
    PET_STAT_STAMINA,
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
static lv_obj_t *s_buff_canvas;
static lv_obj_t *s_meta;
static lv_obj_t *s_acts;
static lv_obj_t *s_toast;
static pet_stat_hud_t s_hud[PET_STAT_COUNT];
static const lv_font_t *s_font;

static lv_color_t s_cbuf[PET_CANVAS_W * PET_CANVAS_H];
static lv_color_t s_buff_cbuf[PET_BUFF_STRIP_W * PET_BUFF_STRIP_H];
static lv_draw_rect_dsc_t s_rect;
static lv_draw_line_dsc_t s_line;

static app_pet_state_t s_pet;
static int s_act; /* legacy; menu uses s_menu_g / s_menu_i */
static pet_menu_group_t s_menu_g;
static int s_menu_i;
static pet_vis_t s_vis;
static app_pet_stage_t s_stage;
static int s_pct[PET_STAT_COUNT];
static int s_clean_pct;
static int s_travel_pct;
static bool s_detail_mode;
static lv_obj_t *s_detail;

typedef enum {
    PET_MODE_HOME = 0,
    PET_MODE_DETAIL,
    PET_MODE_RIVER,
    PET_MODE_FISH,
    PET_MODE_WAREHOUSE,
    PET_MODE_FARM,
    PET_MODE_SEED,
    PET_MODE_SHOP,
    PET_MODE_COOK,
} pet_ui_mode_t;

static pet_ui_mode_t s_mode;
static app_pet_eco_t s_eco;
static int s_mode_sel;
static int s_fish_cursor;
static int s_fish_zone;
static int s_fish_dir;
static int s_fish_ticks;
static uint8_t s_wh_idx[PET_WH_SLOTS];
static int s_wh_n;
static uint8_t s_pending_animal;
static uint8_t s_seed_list[4];
static int s_seed_n;
static int s_seed_plot;
static int s_farm_buff_ticks;
static bool s_qty_pick;
static bool s_qty_sell;
static int s_qty;
static int s_qty_max;
static uint8_t s_qty_slot;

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
static void do_action(int act);
static void eco_save(void);
static const char *menu_label(void);
static void menu_enter_item(void);
static int menu_count(void);
static void fill_mode_panel(void);
static void redraw_farm_map(void);
static void qty_cancel(void);
static void qty_confirm(void);
static void qty_adjust(int dir);
static const char *farm_sel_status(void);
static void refresh_detail_panel(uint32_t now);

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

static void set_pct_epoch(uint32_t *last, uint32_t now, uint32_t full_sec, int pct)
{
    if (!last || full_sec == 0) {
        return;
    }
    if (pct >= 100) {
        *last = now;
        return;
    }
    if (pct <= 0) {
        *last = (now > full_sec) ? (now - full_sec) : 1;
        return;
    }
    uint32_t back = (uint32_t)((100 - pct) * (uint64_t)full_sec / 100u);
    *last = (now > back) ? (now - back) : 1;
}

static void add_pct_epoch(uint32_t *last, uint32_t now, uint32_t full_sec, int add, int cap)
{
    int cur = decay_pct(now, *last, full_sec);
    int next = cur + add;
    if (next > cap) {
        next = cap;
    }
    if (next < 0) {
        next = 0;
    }
    set_pct_epoch(last, now, full_sec, next);
}

static void drain_pct_epoch(uint32_t *last, uint32_t now, uint32_t full_sec, int lose)
{
    add_pct_epoch(last, now, full_sec, -lose, 100);
}

static bool pet_at_school(void)
{
    return pet_flag(APP_PET_FLAG_AT_SCHOOL);
}

static bool pet_at_work(void)
{
    return pet_flag(APP_PET_FLAG_AT_WORK);
}

static bool pet_on_duty(void)
{
    return pet_at_school() || pet_at_work();
}

static bool local_hm(int *out_hm, int *out_wday, uint8_t *out_day_key)
{
    struct tm tm_now;
    if (!board_time_get_local(&tm_now)) {
        return false;
    }
    if (out_hm) {
        *out_hm = tm_now.tm_hour * 60 + tm_now.tm_min;
    }
    if (out_wday) {
        *out_wday = tm_now.tm_wday;
    }
    if (out_day_key) {
        *out_day_key = (uint8_t)(((tm_now.tm_mon & 0x0F) << 4) | (tm_now.tm_mday & 0x0F));
    }
    return true;
}

static uint8_t meal_bit_for_hm(int hm)
{
    if (hm >= PET_MEAL_BF_LO && hm < PET_MEAL_BF_HI) {
        return APP_PET_MEAL_BREAKFAST;
    }
    if (hm >= PET_MEAL_LU_LO && hm < PET_MEAL_LU_HI) {
        return APP_PET_MEAL_LUNCH;
    }
    if (hm >= PET_MEAL_DI_LO && hm < PET_MEAL_DI_HI) {
        return APP_PET_MEAL_DINNER;
    }
    return 0;
}

static bool in_sleep_hours(int hm)
{
    return (hm >= PET_SLEEP_START_MIN || hm < PET_SLEEP_END_MIN);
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
    if (act == PET_ACT_DETAIL_IDX) {
        return i18n_pet_act_detail();
    }
    if (act < 0 || act >= PET_ACT_COUNT) {
        return "?";
    }
    if (s_act_defs[act].is_lights) {
        return pet_is_sleeping() ? i18n_pet_act_lights_on() : i18n_pet_act_lights_off();
    }
    if (s_act_defs[act].is_medicine) {
        return i18n_pet_act_medicine();
    }
    if (s_act_defs[act].is_job) {
        if (s_stage == APP_PET_STAGE_BABY || s_stage == APP_PET_STAGE_CHILD) {
            return pet_pick("逛街", "Shop");
        }
        return i18n_pet_act_job();
    }
    return pet_pick(s_act_defs[act].name_zh, s_act_defs[act].name_en);
}


static int menu_count(void)
{
    switch (s_menu_g) {
    case PET_MG_CARE: return (int)(sizeof(s_menu_care) / sizeof(s_menu_care[0]));
    case PET_MG_FUN:  return (int)(sizeof(s_menu_fun) / sizeof(s_menu_fun[0]));
    case PET_MG_OUT:  return (int)(sizeof(s_menu_out) / sizeof(s_menu_out[0]));
    case PET_MG_HOME: return (int)(sizeof(s_menu_home) / sizeof(s_menu_home[0]));
    default:          return (int)(sizeof(s_menu_root) / sizeof(s_menu_root[0]));
    }
}

static int8_t menu_item_code(int idx)
{
    int n = menu_count();
    if (idx < 0 || idx >= n) {
        return PET_MENU_DETAIL;
    }
    switch (s_menu_g) {
    case PET_MG_CARE: return s_menu_care[idx];
    case PET_MG_FUN:  return s_menu_fun[idx];
    case PET_MG_OUT:  return s_menu_out[idx];
    case PET_MG_HOME: return s_menu_home[idx];
    default:          return s_menu_root[idx];
    }
}

static const char *menu_group_name(pet_menu_group_t g)
{
    switch (g) {
    case PET_MG_CARE: return pet_pick("照顾", "Care");
    case PET_MG_FUN:  return pet_pick("休闲", "Fun");
    case PET_MG_OUT:  return pet_pick("外出", "Out");
    case PET_MG_HOME: return pet_pick("家园", "Home");
    default:          return pet_pick("菜单", "Menu");
    }
}

static const char *menu_label(void)
{
    int8_t code = menu_item_code(s_menu_i);
    if (code == PET_MENU_OPEN_CARE) return pet_pick("照顾", "Care");
    if (code == PET_MENU_OPEN_FUN)  return pet_pick("休闲", "Fun");
    if (code == PET_MENU_OPEN_OUT)  return pet_pick("外出", "Out");
    if (code == PET_MENU_OPEN_HOME) return pet_pick("家园", "Home");
    if (code == PET_MENU_DETAIL)    return i18n_pet_act_detail();
    if (code == PET_MENU_SHIP)      return i18n_pet_ship();
    if (code >= 0 && code < PET_ACT_COUNT) {
        return act_name((int)code);
    }
    return "?";
}

static void menu_enter_item(void)
{
    int8_t code = menu_item_code(s_menu_i);
    if (code == PET_MENU_OPEN_CARE) {
        s_menu_g = PET_MG_CARE;
        s_menu_i = 0;
        refresh_stats_labels();
        return;
    }
    if (code == PET_MENU_OPEN_FUN) {
        s_menu_g = PET_MG_FUN;
        s_menu_i = 0;
        refresh_stats_labels();
        return;
    }
    if (code == PET_MENU_OPEN_OUT) {
        s_menu_g = PET_MG_OUT;
        s_menu_i = 0;
        refresh_stats_labels();
        return;
    }
    if (code == PET_MENU_OPEN_HOME) {
        s_menu_g = PET_MG_HOME;
        s_menu_i = 0;
        refresh_stats_labels();
        return;
    }
    if (code == PET_MENU_DETAIL) {
        do_action(PET_ACT_DETAIL_IDX);
        return;
    }
    if (code == PET_MENU_SHIP) {
        int coins = pet_life_ship_bin(&s_eco);
        if (coins <= 0) {
            show_toast(pet_pick("没什么可卖", "Nothing to ship"), 1400);
        } else {
            s_pet.money += coins;
            eco_save();
            app_prefs_pet_set(&s_pet);
            char msg[40];
            snprintf(msg, sizeof(msg), "+$%d", coins);
            show_toast(msg, 1800);
            refresh_stats_labels();
        }
        return;
    }
    if (code >= 0 && code < PET_ACT_COUNT) {
        do_action((int)code);
    }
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
        || s_clean_pct < 20) {
        return PET_VIS_SICK;
    }
    if (pet_is_sleeping()) {
        return PET_VIS_SAD;
    }
    if (s_pct[PET_STAT_ENERGY] >= 70 && s_pct[PET_STAT_HUNGER] >= 50
        && s_pct[PET_STAT_STAMINA] >= 50 && s_pct[PET_STAT_HEALTH] >= 60) {
        return PET_VIS_HAPPY;
    }
    if (s_pct[PET_STAT_ENERGY] < 30 || s_pct[PET_STAT_STAMINA] < 25
        || pet_wants_attention()) {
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
    s_pet.money = 20;
    s_pet.meal_day = 0;
    s_pet.meal_mask = 0;
    s_pet.total_work = 0;
    s_pet.last_duty_epoch = now;
    app_prefs_pet_set(&s_pet);
}

static const char *attention_call_msg(void)
{
    if (s_pct[PET_STAT_HUNGER] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_hungry();
    }
    if (s_clean_pct < PET_ATTENTION_THRESH) {
        return i18n_pet_call_dirty();
    }
    if (s_pct[PET_STAT_STAMINA] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_tired();
    }
    if (s_pct[PET_STAT_ENERGY] < PET_ATTENTION_THRESH) {
        return i18n_pet_call_bored();
    }
    return i18n_pet_call_bored();
}

static void update_care_flags(uint32_t now)
{
    bool need = (!pet_is_sick() && !pet_is_sleeping() && !pet_on_duty()
                 && (s_pct[PET_STAT_HUNGER] < PET_ATTENTION_THRESH
                     || s_pct[PET_STAT_ENERGY] < PET_ATTENTION_THRESH
                     || s_pct[PET_STAT_STAMINA] < PET_ATTENTION_THRESH
                     || s_clean_pct < PET_ATTENTION_THRESH));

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

static pet_emote_id_t pick_emote(void)
{
    if (pet_is_sleeping()) {
        return PET_EMOTE_SLEEP;
    }
    if (pet_is_sick()) {
        return PET_EMOTE_ANGRY;
    }
    if (pet_at_work()) {
        return PET_EMOTE_COIN;
    }
    if (pet_at_school()) {
        return PET_EMOTE_QUESTION;
    }
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT) {
        const pet_act_def_t *d = &s_act_defs[s_action_idx];
        if (d->is_job) {
            return PET_EMOTE_COIN;
        }
        if (d->id && strcmp(d->id, "sing") == 0) {
            return PET_EMOTE_MUSIC;
        }
        if (d->id && strcmp(d->id, "play") == 0) {
            return PET_EMOTE_GAME;
        }
        if (d->id && strcmp(d->id, "fish") == 0) {
            return PET_EMOTE_HOOK;
        }
        if (d->bump_feed) {
            return PET_EMOTE_HEART;
        }
        if (d->bump_clean) {
            return PET_EMOTE_SMILE;
        }
    }
    if (pet_wants_attention()) {
        if (s_pct[PET_STAT_HUNGER] < PET_ATTENTION_THRESH) {
            return PET_EMOTE_SWEAT;
        }
        if (s_clean_pct < PET_ATTENTION_THRESH) {
            return PET_EMOTE_ANGRY;
        }
        if (s_pct[PET_STAT_STAMINA] < PET_ATTENTION_THRESH) {
            return PET_EMOTE_TEAR;
        }
        return PET_EMOTE_BANG;
    }
    if (s_vis == PET_VIS_HAPPY) {
        return (s_anim_tick & 32) ? PET_EMOTE_HEART : PET_EMOTE_SMILE;
    }
    if (s_vis == PET_VIS_SAD) {
        return PET_EMOTE_TEAR;
    }
    if (s_pct[PET_STAT_ENERGY] < 40) {
        return PET_EMOTE_SWEAT;
    }
    return (pet_emote_id_t)PET_EMOTE_NONE;
}

static int collect_buffs(pet_buff_id_t out[PET_BUFF_SLOTS])
{
    int n = 0;
    if (pet_at_school() && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_LEVELUP;
    }
    if (pet_at_work() && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_COFFEE;
    }
    if (s_is_away && !pet_on_duty() && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_TREE;
    }
    if (s_pct[PET_STAT_ENERGY] >= 70 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_GLOW;
    } else if (s_pct[PET_STAT_ENERGY] < 35 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_COFFEE;
    }
    if (s_pct[PET_STAT_STAMINA] >= 70 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_SPEED;
    }
    if (s_pct[PET_STAT_HEALTH] >= 70 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_SHIELD;
    }
    if (s_clean_pct < 40 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_STINK;
    }
    if (s_clean_pct >= 80 && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_BUBBLE;
    }
    if ((s_farm_buff_ticks > 0 || s_pct[PET_STAT_HUNGER] >= 70) && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_FARM;
    }
    if (pet_is_sick() && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_MONSTER;
    }
    if (pet_is_sleeping() && n < PET_BUFF_SLOTS) {
        out[n++] = PET_BUFF_DARK;
    }
    if (n > PET_BUFF_SLOTS) {
        n = PET_BUFF_SLOTS;
    }
    return n;
}

static void refresh_buff_strip(void)
{
    if (!s_buff_canvas) {
        return;
    }
    /* Clear to chroma so strip is transparent between icons. */
    for (int i = 0; i < PET_BUFF_STRIP_W * PET_BUFF_STRIP_H; i++) {
        s_buff_cbuf[i].full = LV_COLOR_CHROMA_KEY.full;
    }
    pet_buff_id_t ids[PET_BUFF_SLOTS];
    int n = collect_buffs(ids);
    for (int i = 0; i < n; i++) {
        pet_fx_blit_buff(s_buff_cbuf, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H,
                         1 + i * (PET_FX_CELL + 1), 1, ids[i]);
    }
    lv_obj_invalidate(s_buff_canvas);
}

static pet_scene_id_t pick_scene(void)
{
    if (s_mode == PET_MODE_FISH || s_mode == PET_MODE_RIVER) {
        return PET_SCENE_RIVER;
    }
    if (s_mode == PET_MODE_FARM) {
        return PET_SCENE_FARM;
    }
    if (s_mode == PET_MODE_SHOP) {
        return PET_SCENE_SHOP;
    }
    if (pet_is_sleeping()) {
        return PET_SCENE_SLEEP;
    }
    if (pet_at_school()) {
        return PET_SCENE_SCHOOL;
    }
    if (pet_at_work()) {
        return PET_SCENE_SHOP;
    }
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT
        && s_act_defs[s_action_idx].is_job) {
        return PET_SCENE_SHOP;
    }
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT) {
        const pet_act_def_t *d = &s_act_defs[s_action_idx];
        if (d->id && strcmp(d->id, "farm") == 0) {
            return PET_SCENE_FARM;
        }
        if (d->id && (strcmp(d->id, "market") == 0 || strcmp(d->id, "cook") == 0)) {
            return PET_SCENE_SHOP;
        }
        if (d->bump_travel || (d->id && (strcmp(d->id, "picnic") == 0
                                         || strcmp(d->id, "fish") == 0))) {
            return PET_SCENE_PARK;
        }
    }
    if (s_is_away) {
        return PET_SCENE_PARK;
    }
    return PET_SCENE_HOME;
}

static bool scene_shows_pet(pet_scene_id_t sc)
{
    return (sc == PET_SCENE_HOME || sc == PET_SCENE_SLEEP);
}

static void apply_scene_chrome(pet_scene_id_t sc)
{
    /* Readable labels over dark / busy scenes. */
    bool dark = (sc == PET_SCENE_SLEEP);
    lv_color_t txt = ui_color(dark ? 0xECEFF1 : PET_TEXT_DARK);
    lv_color_t muted = ui_color(dark ? 0xB0BEC5 : PET_TEXT_MUTED);
    if (s_meta) {
        lv_obj_set_style_text_color(s_meta, muted, 0);
        lv_obj_set_style_bg_color(s_meta, ui_color(dark ? 0x000000 : 0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(s_meta, dark ? LV_OPA_50 : LV_OPA_40, 0);
        lv_obj_set_style_pad_hor(s_meta, 2, 0);
    }
    if (s_acts) {
        lv_obj_set_style_text_color(s_acts, txt, 0);
        lv_obj_set_style_bg_color(s_acts, ui_color(dark ? 0x000000 : 0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(s_acts, dark ? LV_OPA_50 : LV_OPA_40, 0);
        lv_obj_set_style_pad_hor(s_acts, 2, 0);
    }
    if (s_toast) {
        lv_obj_set_style_bg_color(s_toast, ui_color(0x000000), 0);
        lv_obj_set_style_bg_opa(s_toast, LV_OPA_50, 0);
    }
}

static void draw_cat(int frame)
{
    const ui_theme_t *th = ui_theme_get();
    lv_color_t dim = ui_color(th->text_dim);

    canvas_clear_transparent();

    /* Playing an action: flash-embedded keyframes over full-screen scene. */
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
        pet_emote_id_t em = pick_emote();
        if (em != (pet_emote_id_t)PET_EMOTE_NONE) {
            pet_fx_blit_emote(s_cbuf, PET_CANVAS_W, PET_CANVAS_H,
                              (PET_CANVAS_W - PET_FX_CELL) / 2, 0, em,
                              (frame / 3) % PET_EMOTE_FRAMES);
        }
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
        ox = ((frame / 3) % 2) ? -1 : 1;
    }
    if (s_action_left >= 0 && s_action_idx >= 0 && s_action_idx < PET_ACT_COUNT) {
        blit_sprite(s_act_defs[s_action_idx].spr, ox, oy);
        return;
    }
    blit_sprite(pick_sprite(frame), ox, oy);

    if (s_vis == PET_VIS_SICK && (frame % 10) < 5) {
        draw_round(40, 18, 3, 5, 1, dim);
    }

    /* Emote bubble above head (Stardew-style sheet). */
    {
        pet_emote_id_t em = pick_emote();
        if (em != (pet_emote_id_t)PET_EMOTE_NONE) {
            int eframe = (frame / 3) % PET_EMOTE_FRAMES;
            int ex = (PET_CANVAS_W - PET_FX_CELL) / 2 + ox;
            int ey = 0 + (pet_is_sleeping() ? 1 : 0);
            if (ey < 0) {
                ey = 0;
            }
            pet_fx_blit_emote(s_cbuf, PET_CANVAS_W, PET_CANVAS_H, ex, ey, em, eframe);
        }
    }
}

static void redraw_pet(void)
{
    if (!s_canvas) {
        return;
    }
    pet_scene_id_t sc = pick_scene();
    pet_scenes_show(sc, s_anim_tick);
    apply_scene_chrome(sc);

    /* Show pet at home/sleep, or while an action anim plays (e.g. feed at school). */
    if (scene_shows_pet(sc) || s_action_left >= 0) {
        lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
        draw_cat(s_anim_tick);
    } else {
        /* Full-screen location only (school / shop / park outing). */
        canvas_clear_transparent();
        lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    refresh_buff_strip();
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

static void format_age(char *buf, size_t len, uint32_t now)
{
    if (!buf || len == 0 || s_pet.birth_epoch == 0 || now < s_pet.birth_epoch) {
        snprintf(buf, len, "-");
        return;
    }
    uint32_t age = now - s_pet.birth_epoch;
    uint32_t days = age / 86400u;
    uint32_t hours = (age % 86400u) / 3600u;
    if (days > 0) {
        snprintf(buf, len, "%lu%s%lu%s",
                 (unsigned long)days, i18n_pet_day_unit(),
                 (unsigned long)hours, i18n_pet_hour_unit());
    } else {
        snprintf(buf, len, "%lu%s",
                 (unsigned long)(age / 3600u), i18n_pet_hour_unit());
    }
}

static void meal_marks(char *buf, size_t len)
{
    const char *b = (s_pet.meal_mask & APP_PET_MEAL_BREAKFAST) ? "早Y" : "早N";
    const char *l = (s_pet.meal_mask & APP_PET_MEAL_LUNCH) ? "午Y" : "午N";
    const char *d = (s_pet.meal_mask & APP_PET_MEAL_DINNER) ? "晚Y" : "晚N";
    if (app_prefs_get_lang() == APP_LANG_EN) {
        b = (s_pet.meal_mask & APP_PET_MEAL_BREAKFAST) ? "B+" : "B-";
        l = (s_pet.meal_mask & APP_PET_MEAL_LUNCH) ? "L+" : "L-";
        d = (s_pet.meal_mask & APP_PET_MEAL_DINNER) ? "D+" : "D-";
    }
    snprintf(buf, len, "%s %s %s", b, l, d);
}

static void refresh_detail_panel(uint32_t now)
{
    if (!s_detail) {
        return;
    }
    char age[24];
    char meals[24];
    char line[160];
    format_age(age, sizeof(age), now);
    meal_marks(meals, sizeof(meals));
    const char *status = i18n_pet_idle();
    if (pet_is_sick()) {
        status = i18n_pet_sick();
    } else if (pet_is_sleeping()) {
        status = i18n_pet_sleeping();
    } else if (pet_at_school()) {
        status = i18n_pet_at_school();
    } else if (pet_at_work()) {
        status = i18n_pet_at_work();
    } else if (s_is_away) {
        status = pet_pick("出门中", "Away");
    }
    snprintf(line, sizeof(line),
             "%s %s\n%s %s\n%s %ld\n%s%d %s%d\n%s%d %s%d\n%s\n%s",
             i18n_pet_name(), stage_label(),
             i18n_pet_age(), age,
             i18n_pet_money(), (long)s_pet.money,
             i18n_pet_hunger(), s_pct[PET_STAT_HUNGER],
             i18n_pet_energy(), s_pct[PET_STAT_ENERGY],
             i18n_pet_stamina(), s_pct[PET_STAT_STAMINA],
             i18n_pet_clean(), s_clean_pct,
             meals, status);
    lv_label_set_text(s_detail, line);
}


static bool mode_is_panel(void)
{
    return s_mode == PET_MODE_DETAIL || s_mode == PET_MODE_RIVER
        || s_mode == PET_MODE_FISH
        || s_mode == PET_MODE_WAREHOUSE || s_mode == PET_MODE_FARM || s_mode == PET_MODE_SEED
        || s_mode == PET_MODE_SHOP || s_mode == PET_MODE_COOK;
}

static bool lang_zh(void)
{
    return app_prefs_get_lang() != APP_LANG_EN;
}

static void eco_save(void)
{
    pet_life_eco_save(&s_eco);
}

static void refresh_wh_list(void)
{
    s_wh_n = pet_life_wh_list(&s_eco, s_wh_idx, PET_WH_SLOTS);
    if (s_mode_sel >= s_wh_n) {
        s_mode_sel = s_wh_n > 0 ? s_wh_n - 1 : 0;
    }
}

static int wh_space_for(uint8_t id)
{
    int space = 0;
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (s_eco.slots[i].id == id && s_eco.slots[i].quality == 0
            && s_eco.slots[i].count > 0 && s_eco.slots[i].count < 99) {
            space += 99 - s_eco.slots[i].count;
        } else if (s_eco.slots[i].id == PET_IT_NONE || s_eco.slots[i].count == 0) {
            space += 99;
        }
    }
    return space;
}

static bool wh_take_slot(uint8_t slot, uint8_t n)
{
    if (slot >= PET_WH_SLOTS || n == 0) {
        return false;
    }
    pet_wh_slot_t *sl = &s_eco.slots[slot];
    if (sl->id == PET_IT_NONE || sl->count < n) {
        return false;
    }
    sl->count = (uint8_t)(sl->count - n);
    if (sl->count == 0) {
        sl->id = PET_IT_NONE;
        sl->quality = 0;
    }
    return true;
}

static void qty_cancel(void)
{
    s_qty_pick = false;
    s_qty = 1;
    fill_mode_panel();
    refresh_stats_labels();
}

static void qty_adjust(int dir)
{
    if (!s_qty_pick || s_qty_max < 1) {
        return;
    }
    s_qty += dir;
    if (s_qty < 1) {
        s_qty = 1;
    }
    if (s_qty > s_qty_max) {
        s_qty = s_qty_max;
    }
    fill_mode_panel();
    refresh_stats_labels();
}

static bool qty_begin_buy(void)
{
    const pet_shop_def_t *sh = pet_life_shop(s_mode_sel);
    if (!sh || sh->kind != 0 || sh->price <= 0) {
        return false;
    }
    int by_money = s_pet.money / sh->price;
    int by_space = wh_space_for(sh->ref);
    int maxn = by_money < by_space ? by_money : by_space;
    if (maxn > 99) {
        maxn = 99;
    }
    if (by_money < 1) {
        show_toast(i18n_pet_no_money(), 1400);
        return true;
    }
    if (by_space < 1 || maxn < 1) {
        show_toast(i18n_pet_wh_full(), 1400);
        return true;
    }
    s_qty_pick = true;
    s_qty_sell = false;
    s_qty = 1;
    s_qty_max = maxn;
    fill_mode_panel();
    refresh_stats_labels();
    return true;
}

static bool qty_begin_sell(void)
{
    bool zh = lang_zh();
    refresh_wh_list();
    if (s_wh_n <= 0) {
        show_toast(zh ? "仓库是空的" : "Empty", 1200);
        return true;
    }
    uint8_t si = s_wh_idx[s_mode_sel];
    const pet_item_def_t *it = pet_life_item(s_eco.slots[si].id);
    if (it && it->kind == PET_KIND_DISH) {
        return false;
    }
    int maxn = s_eco.slots[si].count;
    if (maxn < 1) {
        return true;
    }
    s_qty_pick = true;
    s_qty_sell = true;
    s_qty_slot = si;
    s_qty = 1;
    s_qty_max = maxn;
    fill_mode_panel();
    refresh_stats_labels();
    return true;
}

static void qty_confirm(void)
{
    bool zh = lang_zh();
    if (!s_qty_pick || s_qty < 1) {
        return;
    }
    if (!s_qty_sell) {
        const pet_shop_def_t *sh = pet_life_shop(s_mode_sel);
        if (!sh || sh->kind != 0) {
            qty_cancel();
            return;
        }
        int cost = (int)sh->price * s_qty;
        if (s_pet.money < cost) {
            show_toast(i18n_pet_no_money(), 1400);
            return;
        }
        if (!pet_life_wh_add(&s_eco, sh->ref, (uint8_t)s_qty)) {
            show_toast(i18n_pet_wh_full(), 1400);
            return;
        }
        s_pet.money -= cost;
        eco_save();
        app_prefs_pet_set(&s_pet);
        char msg[40];
        snprintf(msg, sizeof(msg), "%s x%d -$%d", i18n_pet_buy(), s_qty, cost);
        s_qty_pick = false;
        show_toast(msg, 1400);
        fill_mode_panel();
        refresh_stats_labels();
        return;
    }
    uint8_t id = s_eco.slots[s_qty_slot].id;
    uint8_t q = s_eco.slots[s_qty_slot].quality;
    int price = pet_life_item_sell_price(id, q);
    if (!wh_take_slot(s_qty_slot, (uint8_t)s_qty)) {
        qty_cancel();
        return;
    }
    int gain = price * s_qty;
    s_pet.money += gain;
    eco_save();
    app_prefs_pet_set(&s_pet);
    char msg[40];
    snprintf(msg, sizeof(msg), "%s x%d +$%d", zh ? "卖出" : "Sold", s_qty, gain);
    s_qty_pick = false;
    refresh_wh_list();
    show_toast(msg, 1400);
    fill_mode_panel();
    refresh_stats_labels();
}

static void set_ui_mode(pet_ui_mode_t mode)
{
    s_qty_pick = false;
    s_mode = mode;
    s_detail_mode = (mode == PET_MODE_DETAIL);
    s_mode_sel = 0;
    if (mode == PET_MODE_WAREHOUSE || mode == PET_MODE_COOK) {
        refresh_wh_list();
    }
    if (mode == PET_MODE_RIVER) {
        s_mode_sel = s_eco.river_sel < PET_RIVER_COUNT ? s_eco.river_sel : 0;
    }
    if (mode == PET_MODE_FISH) {
        s_fish_cursor = 0;
        s_fish_dir = 1;
        s_fish_ticks = 0;
        s_fish_zone = (int)(esp_random() % 30u) + 8;
    }
    if (s_detail) {
        if (mode_is_panel()) {
            lv_obj_clear_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
            if (s_canvas && mode != PET_MODE_FISH) {
                lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            if (s_canvas && mode == PET_MODE_FISH) {
                lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            stop_bob_anim();
            if (mode == PET_MODE_FARM) {
                if (s_detail) {
                    lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
                }
                redraw_farm_map();
            } else if (mode == PET_MODE_SEED) {
                if (s_canvas) {
                    lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
                }
                fill_mode_panel();
            } else if (mode == PET_MODE_DETAIL) {
                refresh_detail_panel((uint32_t)board_time_get_epoch());
            } else {
                fill_mode_panel();
            }
        } else {
            lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
            if (s_meta) {
                lv_obj_clear_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_pos(s_meta, 4, PET_META_Y);
                lv_obj_set_width(s_meta, 152);
            }
            if (s_acts) {
                lv_obj_clear_flag(s_acts, LV_OBJ_FLAG_HIDDEN);
            }
            if (s_canvas) {
                lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            if (s_buff_canvas) {
                lv_obj_clear_flag(s_buff_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            for (int i = 0; i < PET_STAT_COUNT; i++) {
                if (s_hud[i].icon) {
                    lv_obj_clear_flag(s_hud[i].icon, LV_OBJ_FLAG_HIDDEN);
                }
            }
            if (!pet_is_sleeping() && !pet_on_duty()) {
                start_bob_anim();
            }
            redraw_pet();
        }
    }
}

static void fill_mode_panel(void)
{
    char line[256];
    bool zh = lang_zh();
    if (!s_detail) {
        return;
    }
    if (s_qty_pick) {
        const char *name = "?";
        int unit = 0;
        if (!s_qty_sell) {
            const pet_shop_def_t *sh = pet_life_shop(s_mode_sel);
            if (sh) {
                name = zh ? sh->name_zh : sh->name_en;
                unit = sh->price;
            }
        } else if (s_qty_slot < PET_WH_SLOTS) {
            name = pet_life_item_name(s_eco.slots[s_qty_slot].id, zh);
            unit = pet_life_item_sell_price(s_eco.slots[s_qty_slot].id,
                                            s_eco.slots[s_qty_slot].quality);
        }
        snprintf(line, sizeof(line), "%s %s\n%s %d/%d\n%s $%d\nU/D  B:%s  A:%s",
                 s_qty_sell ? (zh ? "卖出" : "Sell") : (zh ? "购买" : "Buy"),
                 name,
                 zh ? "数量" : "Qty", s_qty, s_qty_max,
                 zh ? "合计" : "Total", unit * s_qty,
                 zh ? "确认" : "OK",
                 zh ? "取消" : "Back");
        lv_label_set_text(s_detail, line);
        return;
    }
    if (s_mode == PET_MODE_RIVER) {
        const pet_river_def_t *r = pet_life_river((uint8_t)s_mode_sel);
        snprintf(line, sizeof(line), "%s\n<%s>\n%s\nB:%s",
                 i18n_pet_river(),
                 r ? (zh ? r->name_zh : r->name_en) : "?",
                 r ? (zh ? r->hint_zh : r->hint_en) : "",
                 i18n_pet_hook());
        lv_label_set_text(s_detail, line);
        return;
    }
    if (s_mode == PET_MODE_WAREHOUSE) {
        refresh_wh_list();
        if (s_wh_n <= 0) {
            snprintf(line, sizeof(line), "%s\n(%s)\nB:%s / %s",
                     i18n_pet_warehouse(), zh ? "空" : "Empty",
                     i18n_pet_sell(), i18n_pet_eat());
        } else {
            uint8_t si = s_wh_idx[s_mode_sel];
            const pet_wh_slot_t *sl = &s_eco.slots[si];
            int price = pet_life_item_sell_price(sl->id, sl->quality);
            const char *qmark = (sl->quality >= 2) ? "***" : (sl->quality == 1 ? "**" : "");
            snprintf(line, sizeof(line), "%s %d/%d\n>%s%s x%d\n$%d  B:%s/%s",
                     i18n_pet_warehouse(), s_mode_sel + 1, s_wh_n,
                     pet_life_item_name(sl->id, zh), qmark, sl->count,
                     price, i18n_pet_sell(), i18n_pet_eat());
        }
        lv_label_set_text(s_detail, line);
        return;
    }
    if (s_mode == PET_MODE_FARM) {
        if (s_detail) {
            lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
        }
        redraw_farm_map();
        return;
    }
    if (s_mode == PET_MODE_SEED) {
        if (s_seed_n <= 0) {
            lv_label_set_text(s_detail, zh ? "无种子" : "No seeds");
        } else {
            int si = s_mode_sel < s_seed_n ? s_mode_sel : 0;
            uint8_t sid = s_seed_list[si];
            snprintf(line, sizeof(line), "%s\n>%s x%d\nB:%s",
                     zh ? "选种子" : "Pick seed",
                     pet_life_item_name(sid, zh),
                     pet_life_wh_count(&s_eco, sid),
                     i18n_pet_plant());
            lv_label_set_text(s_detail, line);
        }
        if (s_detail) {
            lv_obj_clear_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    if (s_mode == PET_MODE_SHOP) {
        const pet_shop_def_t *sh = pet_life_shop(s_mode_sel);
        snprintf(line, sizeof(line), "%s $%ld\n>%s\n$%d\nB:%s",
                 i18n_pet_market(), (long)s_pet.money,
                 sh ? (zh ? sh->name_zh : sh->name_en) : "?",
                 sh ? sh->price : 0, i18n_pet_buy());
        lv_label_set_text(s_detail, line);
        return;
    }
    if (s_mode == PET_MODE_COOK) {
        const pet_recipe_def_t *rc = pet_life_recipe((uint8_t)s_mode_sel);
        bool ok = rc && pet_life_can_cook(&s_eco, (uint8_t)s_mode_sel);
        bool un = rc && pet_life_recipe_unlocked(&s_eco, (uint8_t)s_mode_sel);
        snprintf(line, sizeof(line), "%s %d/%d\n>%s\n%s\nB:%s",
                 i18n_pet_cook(), s_mode_sel + 1, pet_life_recipe_count(),
                 rc ? (zh ? rc->name_zh : rc->name_en) : "?",
                 !un ? (zh ? "未解锁" : "Locked") : (ok ? (zh ? "可做" : "Ready") : (zh ? "缺材料" : "Need items")),
                 i18n_pet_cook());
        lv_label_set_text(s_detail, line);
        return;
    }
    if (s_mode == PET_MODE_FISH) {
        snprintf(line, sizeof(line), "%s\n%s", i18n_pet_hook(),
                 zh ? "绿区按B提竿" : "Press B in green");
        lv_label_set_text(s_detail, line);
        return;
    }
}


static void farm_fill_view(pet_farm_view_t *v)
{
    memset(v, 0, sizeof(*v));
    for (int i = 0; i < PET_FARM_PLOTS; i++) {
        v->plot_stage[i] = s_eco.plots[i].stage;
        v->plot_seed[i] = s_eco.plots[i].crop_seed;
        v->plot_watered[i] = s_eco.plots[i].watered;
    }
    for (int i = 0; i < PET_FARM_PENS; i++) {
        v->pen_animal[i] = s_eco.pens[i].animal;
        v->pen_ready[i] = s_eco.pens[i].ready;
    }
    v->sel = (int8_t)s_mode_sel;
    v->money = s_pet.money;
    v->ranch = (s_mode_sel >= PET_FARM_PLOTS) ? 1 : 0;
    uint8_t dk = 0;
    if (local_hm(NULL, NULL, &dk)) {
        v->day = dk;
    } else {
        v->day = 1;
    }
}

static void redraw_farm_map(void)
{
    pet_farm_view_t v;
    farm_fill_view(&v);
    pet_scenes_show_farm_view(&v, s_anim_tick);
    apply_scene_chrome(PET_SCENE_FARM);
    if (s_canvas) {
        lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_detail) {
        lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_buff_canvas) {
        lv_obj_add_flag(s_buff_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_meta) {
        lv_obj_clear_flag(s_meta, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_meta, 2, 114);
        lv_obj_set_width(s_meta, 156);
        lv_obj_set_style_text_color(s_meta, ui_color(0x3E2723), 0);
        lv_obj_set_style_bg_color(s_meta, ui_color(0xFFF8E1), 0);
        lv_obj_set_style_bg_opa(s_meta, LV_OPA_80, 0);
        lv_label_set_text(s_meta, farm_sel_status());
    }
    if (s_acts) {
        lv_obj_add_flag(s_acts, LV_OBJ_FLAG_HIDDEN);
    }
    /* Full-bleed farm map: hide care HUD icons. */
    for (int i = 0; i < PET_STAT_COUNT; i++) {
        if (s_hud[i].icon) {
            lv_obj_add_flag(s_hud[i].icon, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static const char *farm_sel_status(void)
{
    static char buf[72];
    bool zh = lang_zh();
    if (s_mode_sel < PET_FARM_PLOTS) {
        const pet_plot_t *p = &s_eco.plots[s_mode_sel];
        if (p->crop_seed == 0 || p->stage == 0) {
            snprintf(buf, sizeof(buf), "%s  %s",
                     zh ? "空地" : "Empty",
                     zh ? "按B种植" : "B plant");
        } else {
            uint8_t crop_id = pet_life_seed_to_crop(p->crop_seed);
            const char *crop = pet_life_item_name(crop_id, zh);
            if (p->stage >= PET_CROP_STAGE_MAX) {
                snprintf(buf, sizeof(buf), "%s  %s%d  %s",
                         crop, zh ? "阶段" : "St", (int)p->stage,
                         zh ? "已成熟" : "Ripe");
            } else {
                uint32_t need = pet_life_grow_sec(p->crop_seed);
                uint32_t left = (p->grow_accum >= need) ? 0 : (need - p->grow_accum);
                snprintf(buf, sizeof(buf), "%s  %s%d  %s %lu:%02lu",
                         crop, zh ? "阶段" : "St", (int)p->stage,
                         zh ? "成熟" : "Ripe",
                         (unsigned long)(left / 60),
                         (unsigned long)(left % 60));
            }
        }
    } else {
        int pen = s_mode_sel - PET_FARM_PLOTS;
        const pet_pen_t *p = &s_eco.pens[pen];
        const char *an = zh ? "空栏" : "Empty";
        if (p->animal == PET_ANIMAL_CHICKEN) an = zh ? "鸡笼" : "Chicken";
        else if (p->animal == PET_ANIMAL_COW) an = zh ? "牛栏" : "Cow";
        const char *st = p->ready ? (zh ? "可收!" : "Ready!")
            : (p->animal ? (zh ? "养殖中" : "Raising") : (zh ? "待安置" : "Place"));
        const char *act = p->ready ? i18n_pet_collect()
            : ((s_pending_animal && !p->animal) ? (zh ? "安置" : "Place")
               : (zh ? "查看" : "OK"));
        snprintf(buf, sizeof(buf), "%s%d %s %s|B:%s",
                 zh ? "栏" : "Pen", pen + 1, an, st, act);
    }
    return buf;
}

static void draw_fish_minigame(void)
{
    if (!s_canvas || s_mode != PET_MODE_FISH) {
        return;
    }
    canvas_clear_transparent();
    int bar_x = 4, bar_y = 28, bar_w = 56, bar_h = 10;
    s_rect.bg_color = ui_color(0x37474F);
    s_rect.bg_opa = LV_OPA_COVER;
    s_rect.border_width = 0;
    lv_canvas_draw_rect(s_canvas, bar_x, bar_y, bar_w, bar_h, &s_rect);
    int zw = pet_life_fish_zone_w(s_eco.river_sel);
    if (s_fish_zone + zw > bar_w) {
        s_fish_zone = bar_w - zw;
    }
    s_rect.bg_color = ui_color(0x66BB6A);
    lv_canvas_draw_rect(s_canvas, bar_x + s_fish_zone, bar_y, zw, bar_h, &s_rect);
    pet_sv_blit(s_cbuf, PET_CANVAS_W, PET_CANVAS_H,
                bar_x + s_fish_zone + (zw > 24 ? (zw - 24) / 2 : 0), bar_y + 1, PET_SV_FISH_BAR);
    int cx = s_fish_cursor;
    if (cx < 0) cx = 0;
    if (cx > bar_w - 12) cx = bar_w - 12;
    pet_sv_blit(s_cbuf, PET_CANVAS_W, PET_CANVAS_H, bar_x + cx, bar_y - 6, PET_SV_FISH_MARKER);
    pet_sv_blit(s_cbuf, PET_CANVAS_W, PET_CANVAS_H, 24, 8, PET_SV_TOOL_ROD);
    lv_obj_invalidate(s_canvas);
}

static void tick_fish_minigame(void)
{
    if (s_mode != PET_MODE_FISH) {
        return;
    }
    s_fish_ticks++;
    s_fish_cursor += s_fish_dir * (1 + (int)s_eco.river_sel);
    if (s_fish_cursor >= 53) {
        s_fish_cursor = 53;
        s_fish_dir = -1;
    } else if (s_fish_cursor <= 0) {
        s_fish_cursor = 0;
        s_fish_dir = 1;
    }
    /* drift green zone slowly */
    if ((s_fish_ticks % 8) == 0) {
        int zw = pet_life_fish_zone_w(s_eco.river_sel);
        s_fish_zone += ((int)(esp_random() % 3u) - 1);
        if (s_fish_zone < 0) s_fish_zone = 0;
        if (s_fish_zone + zw > 56) s_fish_zone = 56 - zw;
    }
    draw_fish_minigame();
}

static void finish_fish_attempt(bool success)
{
    if (!success) {
        show_toast(i18n_pet_fish_fail(), 1600);
        set_ui_mode(PET_MODE_HOME);
        refresh_stats_labels();
        return;
    }
    int hm = 0;
    local_hm(&hm, NULL, NULL);
    uint8_t fish = pet_life_roll_fish_tod(s_eco.river_sel, hm);
    uint8_t q = pet_life_roll_quality(fish);
    if (!pet_life_wh_add_q(&s_eco, fish, 1, q)) {
        show_toast(i18n_pet_wh_full(), 1600);
        set_ui_mode(PET_MODE_HOME);
        refresh_stats_labels();
        return;
    }
    eco_save();
    char msg[56];
    const char *stars = (q >= 2) ? "***" : (q == 1 ? "**" : "*");
    snprintf(msg, sizeof(msg), "%s %s %s",
             lang_zh() ? "钓到" : "Caught",
             pet_life_item_name(fish, lang_zh()), stars);
    show_toast(msg, 2200);
    /* light energy bump for the outing */
    uint32_t now = (uint32_t)board_time_get_epoch();
    if (now) {
        add_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, 10, 100);
        drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 8);
        app_prefs_pet_set(&s_pet);
    }
    set_ui_mode(PET_MODE_HOME);
    recompute_state();
    refresh_stats_labels();
    redraw_pet();
}

static void try_hook_fish(void)
{
    int zw = pet_life_fish_zone_w(s_eco.river_sel);
    bool hit = (s_fish_cursor >= s_fish_zone && s_fish_cursor <= s_fish_zone + zw);
    finish_fish_attempt(hit);
}

static void mode_enter_action(void)
{
    uint32_t now = (uint32_t)board_time_get_epoch();
    bool zh = lang_zh();
    if (s_mode == PET_MODE_RIVER) {
        s_eco.river_sel = (uint8_t)s_mode_sel;
        eco_save();
        set_ui_mode(PET_MODE_FISH);
        fill_mode_panel();
        draw_fish_minigame();
        show_toast(i18n_pet_hook(), 1200);
        return;
    }
    if (s_mode == PET_MODE_FISH) {
        try_hook_fish();
        return;
    }
    if (s_mode == PET_MODE_WAREHOUSE) {
        if (qty_begin_sell()) {
            return;
        }
        refresh_wh_list();
        if (s_wh_n <= 0) {
            show_toast(zh ? "仓库是空的" : "Empty", 1200);
            return;
        }
        uint8_t si = s_wh_idx[s_mode_sel];
        const pet_item_def_t *it = pet_life_item(s_eco.slots[si].id);
        uint8_t id = s_eco.slots[si].id;
        if (it && it->kind == PET_KIND_DISH) {
            if (!pet_life_wh_take(&s_eco, id, 1)) {
                return;
            }
            eco_save();
            if (now) {
                int bump = pet_life_dish_feed_pct(id);
                add_pct_epoch(&s_pet.last_feed_epoch, now, PET_HUNGER_FULL_SEC, bump, 100);
                add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, bump / 2, PET_STAMINA_FOOD_CAP);
                s_pet.last_play_epoch = now;
                s_pet.total_feed++;
                int hm = 0;
                uint8_t meal = 0;
                if (local_hm(&hm, NULL, NULL)) {
                    meal = meal_bit_for_hm(hm);
                }
                if (meal) {
                    s_pet.meal_mask |= meal;
                }
                app_prefs_pet_set(&s_pet);
            }
            show_toast(i18n_pet_eat(), 1600);
            fill_mode_panel();
            recompute_state();
            refresh_stats_labels();
            return;
        }
        return;
    }
    if (s_mode == PET_MODE_SEED) {
        uint8_t day_key = 0;
        int hm = 0;
        local_hm(&hm, NULL, &day_key);
        if (s_seed_n <= 0 || s_mode_sel >= s_seed_n) {
            set_ui_mode(PET_MODE_FARM);
            return;
        }
        uint8_t seed = s_seed_list[s_mode_sel];
        if (decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC) < 8) {
            show_toast(i18n_pet_job_tired(), 1400);
            return;
        }
        if (pet_life_plant(&s_eco, s_seed_plot, seed, now, day_key)) {
            drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 8);
            eco_save();
            app_prefs_pet_set(&s_pet);
            show_toast(i18n_pet_plant(), 1400);
            s_farm_buff_ticks = 40;
            set_ui_mode(PET_MODE_FARM);
            s_mode_sel = s_seed_plot;
            redraw_farm_map();
            refresh_stats_labels();
        } else {
            show_toast(zh ? "种不了" : "Can't plant", 1200);
        }
        return;
    }
    if (s_mode == PET_MODE_FARM) {
        if (s_mode_sel < PET_FARM_PLOTS) {
            int plot = s_mode_sel;
            uint8_t day_key = 0;
            int hm = 0;
            local_hm(&hm, NULL, &day_key);
            if (s_eco.plots[plot].stage >= PET_CROP_STAGE_MAX) {
                if (pet_life_harvest(&s_eco, plot)) {
                    eco_save();
                    show_toast(i18n_pet_harvest(), 1400);
                } else {
                    show_toast(i18n_pet_wh_full(), 1400);
                }
            } else if (s_eco.plots[plot].stage == 0 || s_eco.plots[plot].crop_seed == 0) {
                s_seed_n = pet_life_list_seeds(&s_eco, s_seed_list, 4);
                if (s_seed_n <= 0) {
                    show_toast(zh ? "没有种子" : "No seeds", 1400);
                } else {
                    s_seed_plot = plot;
                    set_ui_mode(PET_MODE_SEED);
                    fill_mode_panel();
                    refresh_stats_labels();
                    return;
                }
            } else if (!s_eco.plots[plot].watered || s_eco.plots[plot].water_day != day_key) {
                if (decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC) < 5) {
                    show_toast(i18n_pet_job_tired(), 1400);
                } else if (pet_life_water(&s_eco, plot, day_key)) {
                    drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 5);
                    eco_save();
                    app_prefs_pet_set(&s_pet);
                    show_toast(i18n_pet_water(), 1200);
                    s_farm_buff_ticks = 30;
                } else {
                    show_toast(zh ? "已经浇过" : "Already wet", 1000);
                }
            } else {
                show_toast(zh ? "今日已浇,生长中" : "Growing...", 1200);
            }
        } else {
            int pen = s_mode_sel - PET_FARM_PLOTS;
            if (s_pending_animal && s_eco.pens[pen].animal == PET_ANIMAL_NONE) {
                if (pet_life_place_animal(&s_eco, pen, s_pending_animal, now)) {
                    s_pending_animal = 0;
                    eco_save();
                    show_toast(zh ? "安置好了" : "Placed!", 1400);
                }
            } else if (s_eco.pens[pen].ready) {
                if (pet_life_collect_animal(&s_eco, pen, now)) {
                    eco_save();
                    show_toast(i18n_pet_collect(), 1400);
                } else {
                    show_toast(i18n_pet_wh_full(), 1400);
                }
            } else {
                show_toast(zh ? "还没有产物" : "Nothing yet", 1200);
            }
        }
        redraw_farm_map();
        refresh_stats_labels();
        return;
    }
    if (s_mode == PET_MODE_SHOP) {
        const pet_shop_def_t *sh = pet_life_shop(s_mode_sel);
        if (!sh) return;
        if (sh->kind == 0) {
            qty_begin_buy();
            return;
        }
        if (s_pet.money < sh->price) {
            show_toast(i18n_pet_no_money(), 1400);
            return;
        }
        if (sh->kind == 1) {
            s_pending_animal = sh->ref;
            show_toast(zh ? "去农场安置" : "Place on farm", 1800);
        } else if (sh->kind == 2) {
            if (pet_life_recipe_unlocked(&s_eco, sh->ref)) {
                show_toast(zh ? "已有菜谱" : "Owned", 1200);
                return;
            }
            pet_life_recipe_unlock(&s_eco, sh->ref);
        } else if (sh->kind == 3) {
            s_eco.unlocked_sauce = 1;
            pet_life_wh_add(&s_eco, PET_IT_SAUCE, 1);
            pet_life_wh_add(&s_eco, PET_IT_OIL, 1);
        }
        s_pet.money -= sh->price;
        eco_save();
        app_prefs_pet_set(&s_pet);
        show_toast(i18n_pet_buy(), 1400);
        fill_mode_panel();
        refresh_stats_labels();
        return;
    }
    if (s_mode == PET_MODE_COOK) {
        uint8_t rid = (uint8_t)s_mode_sel;
        if (!pet_life_recipe_unlocked(&s_eco, rid)) {
            show_toast(zh ? "菜谱未解锁" : "Locked", 1400);
            return;
        }
        if (!pet_life_cook(&s_eco, rid)) {
            show_toast(zh ? "缺材料" : "Need items", 1400);
            return;
        }
        eco_save();
        const pet_recipe_def_t *rc = pet_life_recipe(rid);
        /* Offer instant eat: apply feed bump from dish */
        if (rc) {
            uint8_t dish = rc->out_id;
            int feed = pet_life_dish_feed_pct(dish);
            if (feed > 0 && now) {
                /* keep one dish in warehouse; optional eat via warehouse.
                   Here just toast cooked. */
            }
            char msg[40];
            snprintf(msg, sizeof(msg), "%s!", pet_life_item_name(rc->out_id, zh));
            show_toast(msg, 1800);
        }
        fill_mode_panel();
        return;
    }
}


static void set_detail_mode(bool on)
{
    if (on) {
        set_ui_mode(PET_MODE_DETAIL);
        refresh_detail_panel((uint32_t)board_time_get_epoch());
    } else {
        set_ui_mode(PET_MODE_HOME);
    }
}

static void refresh_stats_labels(void)
{
    char line[48];

    if (s_mode == PET_MODE_DETAIL) {
        refresh_detail_panel((uint32_t)board_time_get_epoch());
    } else if (mode_is_panel()) {
        fill_mode_panel();
    }

    if (s_meta) {
        if (s_mode == PET_MODE_DETAIL) {
            lv_label_set_text(s_meta, i18n_pet_act_detail());
        } else if (s_mode == PET_MODE_FARM) {
            lv_label_set_text(s_meta, farm_sel_status());
        } else if (mode_is_panel()) {
            lv_label_set_text(s_meta, act_name(s_act));
        } else if (s_is_away || pet_on_duty()) {
            if (pet_at_school()) {
                lv_label_set_text(s_meta, i18n_pet_at_school());
            } else if (pet_at_work()) {
                lv_label_set_text(s_meta, i18n_pet_at_work());
            } else {
                lv_label_set_text(s_meta, pet_pick("出门中...", "Away..."));
            }
        } else if (pet_is_sleeping()) {
            lv_label_set_text(s_meta, i18n_pet_sleeping());
        } else if (pet_is_sick()) {
            lv_label_set_text(s_meta, i18n_pet_sick());
        } else if (pet_wants_attention()) {
            lv_label_set_text(s_meta, attention_call_msg());
        } else {
            snprintf(line, sizeof(line), "%s · %s  $%ld",
                     i18n_pet_name(), stage_label(), (long)s_pet.money);
            lv_label_set_text(s_meta, line);
        }
    }

    for (int i = 0; i < PET_STAT_COUNT; i++) {
        hud_set_level(&s_hud[i], s_pct[i]);
    }

    if (s_acts) {
        if (s_mode == PET_MODE_FISH) {
            snprintf(line, sizeof(line), "< %s >", i18n_pet_hook());
        } else if (s_mode == PET_MODE_FARM) {
            snprintf(line, sizeof(line), "< %s >", lang_zh() ? "农场 L/R选格" : "Farm L/R tile");
        } else if (s_qty_pick) {
            snprintf(line, sizeof(line), "U/D  B:%s  A:%s",
                     lang_zh() ? "确认" : "OK",
                     lang_zh() ? "取消" : "Back");
        } else if (mode_is_panel()) {
            snprintf(line, sizeof(line), "L/R  B:%s  A", lang_zh() ? "确认" : "OK");
        } else if (s_menu_g != PET_MG_ROOT) {
            snprintf(line, sizeof(line), "<%s·%s>", menu_group_name(s_menu_g), menu_label());
        } else {
            snprintf(line, sizeof(line), "< %s >", menu_label());
        }
        lv_label_set_text(s_acts, line);
    }

    if (s_toast_until_us > 0 && esp_timer_get_time() >= s_toast_until_us) {
        clear_toast();
    }
}

static void sync_daily_life(uint32_t now)
{
    int hm = 0;
    int wday = 0;
    uint8_t day_key = 0;
    if (!local_hm(&hm, &wday, &day_key)) {
        return;
    }
    bool dirty = false;
    (void)wday;

    if (s_pet.meal_day != day_key) {
        s_pet.meal_day = day_key;
        s_pet.meal_mask = 0;
        dirty = true;
    }

    /* Missed meal penalties once past each window. */
    static uint8_t s_miss_day;
    static uint8_t s_miss_noted;
    if (s_miss_day != day_key) {
        s_miss_day = day_key;
        s_miss_noted = 0;
    }
    struct {
        int end;
        uint8_t bit;
    } meals[] = {
        { PET_MEAL_BF_HI, APP_PET_MEAL_BREAKFAST },
        { PET_MEAL_LU_HI, APP_PET_MEAL_LUNCH },
        { PET_MEAL_DI_HI, APP_PET_MEAL_DINNER },
    };
    for (int i = 0; i < 3; i++) {
        if (hm >= meals[i].end
            && !(s_pet.meal_mask & meals[i].bit)
            && !(s_miss_noted & meals[i].bit)) {
            s_miss_noted |= meals[i].bit;
            drain_pct_epoch(&s_pet.last_feed_epoch, now, PET_HUNGER_FULL_SEC, 20);
            dirty = true;
            show_toast(i18n_pet_meal_miss(), 1600);
        }
    }

    /* Night auto-sleep / morning auto-wake. */
    if (in_sleep_hours(hm)) {
        if (!pet_is_sleeping() && !pet_is_sick()) {
            pet_flag_set(APP_PET_FLAG_LIGHTS_OFF, true);
            pet_flag_set(APP_PET_FLAG_AUTO_SLEEP, true);
            pet_flag_set(APP_PET_FLAG_AT_SCHOOL, false);
            pet_flag_set(APP_PET_FLAG_AT_WORK, false);
            s_pet.sleep_start_epoch = now;
            s_pet.last_sleep_epoch = now;
            if (s_pct[PET_STAT_HUNGER] >= PET_HUNGER_OK_REST) {
                s_pet.last_play_epoch = now;
            }
            add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 15, 100);
            dirty = true;
            stop_bob_anim();
        }
    } else if (pet_is_sleeping()) {
        /* Morning wake (auto night sleep or leftover lights-off). */
        uint32_t slept = 0;
        if (s_pet.sleep_start_epoch != 0 && now > s_pet.sleep_start_epoch) {
            slept = now - s_pet.sleep_start_epoch;
        }
        if (slept >= PET_SLEEP_MIN_SEC || pet_flag(APP_PET_FLAG_AUTO_SLEEP)) {
            pet_flag_set(APP_PET_FLAG_LIGHTS_OFF, false);
            pet_flag_set(APP_PET_FLAG_AUTO_SLEEP, false);
            s_pet.sleep_start_epoch = 0;
            s_pet.last_sleep_epoch = now;
            add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 40, 100);
            if (decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC) >= PET_HUNGER_OK_REST) {
                s_pet.last_play_epoch = now;
            }
            dirty = true;
            if (!s_detail_mode) {
                start_bob_anim();
            }
        }
    }

    /* Auto school/work schedule disabled — home/farm always reachable. */
    if (pet_at_school() || pet_at_work()) {
        pet_flag_set(APP_PET_FLAG_AT_SCHOOL, false);
        pet_flag_set(APP_PET_FLAG_AT_WORK, false);
        if (s_is_away && s_away_until_us == 0) {
            s_is_away = false;
            start_bob_anim();
        }
        dirty = true;
    }

    /* Periodic drain / pay while on duty (manual job only). */
    if (pet_on_duty()) {
        if (s_pet.last_duty_epoch == 0) {
            s_pet.last_duty_epoch = now;
            dirty = true;
        } else if (now > s_pet.last_duty_epoch
                   && (now - s_pet.last_duty_epoch) >= PET_DUTY_TICK_SEC) {
            uint32_t ticks = (now - s_pet.last_duty_epoch) / PET_DUTY_TICK_SEC;
            if (ticks > 12) {
                ticks = 12;
            }
            for (uint32_t t = 0; t < ticks; t++) {
                drain_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, 8);
                drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 10);
                if (pet_at_work()) {
                    int pay = PET_WORK_PAY_MIN
                        + (int)(esp_random() % (uint32_t)(PET_WORK_PAY_MAX - PET_WORK_PAY_MIN + 1));
                    s_pet.money += pay;
                    s_pet.total_work++;
                }
            }
            s_pet.last_duty_epoch = now;
            dirty = true;
        }
    }

    {
        uint8_t day_key = 0;
        int hm = 0;
        if (local_hm(&hm, NULL, &day_key) && pet_life_farm_tick(&s_eco, now, day_key)) {
            eco_save();
            dirty = true;
        }
        pet_scenes_set_ambiance(hm / 60, (hm / 60 >= 14 && hm / 60 <= 16));
    }
    if (s_pending_animal && s_mode == PET_MODE_HOME) {
        /* keep pending until placed on farm */
    }
    if (dirty) {
        app_prefs_pet_set(&s_pet);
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
    s_stage = pet_stage(now, &s_pet);

    s_pct[PET_STAT_HUNGER] = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
    s_pct[PET_STAT_ENERGY] = decay_pct(now, s_pet.last_play_epoch, PET_ENERGY_FULL_SEC);
    s_pct[PET_STAT_STAMINA] = decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC);
    s_clean_pct = decay_pct(now, s_pet.last_clean_epoch, PET_CLEAN_FULL_SEC);
    s_travel_pct = decay_pct(now, s_pet.last_travel_epoch, PET_TRAVEL_FULL_SEC);

    sync_daily_life(now);

    /* Refresh after duty / recess changes. */
    s_pct[PET_STAT_HUNGER] = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
    s_pct[PET_STAT_ENERGY] = decay_pct(now, s_pet.last_play_epoch, PET_ENERGY_FULL_SEC);
    s_pct[PET_STAT_STAMINA] = decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC);
    s_clean_pct = decay_pct(now, s_pet.last_clean_epoch, PET_CLEAN_FULL_SEC);
    s_travel_pct = decay_pct(now, s_pet.last_travel_epoch, PET_TRAVEL_FULL_SEC);

    /* Low food / stamina drag energy. */
    s_pct[PET_STAT_ENERGY] -= (100 - s_pct[PET_STAT_HUNGER]) / 5;
    s_pct[PET_STAT_ENERGY] -= (100 - s_pct[PET_STAT_STAMINA]) / 6;
    if (s_pct[PET_STAT_ENERGY] < 0) {
        s_pct[PET_STAT_ENERGY] = 0;
    }

    /* Health: hunger weighs heavily; starvation actively tanks health. */
    int hunger = s_pct[PET_STAT_HUNGER];
    int health = (hunger * 40
                  + s_pct[PET_STAT_ENERGY] * 18
                  + s_pct[PET_STAT_STAMINA] * 18
                  + s_clean_pct * 14
                  + s_travel_pct * 10) / 100;
    if (hunger < 50) {
        health -= (50 - hunger);
    }
    if (hunger < 25) {
        health = health * 55 / 100;
    }
    if (hunger < 10 && health > 12) {
        health = 12;
    }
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

    update_care_flags(now);

    pet_vis_t next = vis_from_stats();
    bool vis_changed = (next != s_vis);
    s_vis = next;
    if (vis_changed && s_action_left < 0 && !pet_is_sleeping() && !pet_on_duty()
        && !s_detail_mode) {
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

    /* Full-screen life scene under HUD + pet. */
    pet_scenes_attach(scr);

    /* Top HUD: food / energy / stamina / health (reuse mood/clean art). */
    make_stat_icon(scr, &s_hud[PET_STAT_HUNGER], 0, PET_COL_HUNGER,
                   &pet_icon_hunger_0, &pet_icon_hunger_1,
                   &pet_icon_hunger_2, &pet_icon_hunger_3);
    make_stat_icon(scr, &s_hud[PET_STAT_ENERGY], 1, PET_COL_ENERGY,
                   &pet_icon_mood_0, &pet_icon_mood_1,
                   &pet_icon_mood_2, &pet_icon_mood_3);
    make_stat_icon(scr, &s_hud[PET_STAT_STAMINA], 2, PET_COL_STAMINA,
                   &pet_icon_clean_0, &pet_icon_clean_1,
                   &pet_icon_clean_2, &pet_icon_clean_3);
    make_stat_icon(scr, &s_hud[PET_STAT_HEALTH], 3, PET_COL_HEALTH,
                   &pet_icon_health_0, &pet_icon_health_1,
                   &pet_icon_health_2, &pet_icon_health_3);

    /* Status buff strip (farm/coffee/stink/...) under HUD. */
    s_buff_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_buff_canvas, s_buff_cbuf, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H,
                         LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED);
    lv_obj_set_size(s_buff_canvas, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H);
    lv_obj_set_pos(s_buff_canvas, LV_HOR_RES - PET_BUFF_STRIP_W - 2, PET_BUFF_STRIP_Y);
    lv_obj_set_style_bg_opa(s_buff_canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_buff_canvas, 0, 0);
    lv_obj_set_style_pad_all(s_buff_canvas, 0, 0);

    s_detail = lv_label_create(scr);
    lv_obj_set_style_text_font(s_detail, s_font, 0);
    lv_obj_set_style_text_color(s_detail, ui_color(PET_TEXT_DARK), 0);
    lv_obj_set_style_text_line_space(s_detail, -2, 0);
    lv_obj_set_width(s_detail, LV_HOR_RES - 8);
    lv_label_set_long_mode(s_detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_detail, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(s_detail, 4, PET_CANVAS_Y - 2);
    lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);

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
    lv_obj_set_style_text_color(s_toast, ui_color(PET_COL_ENERGY), 0);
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
    s_buff_canvas = NULL;
    s_meta = NULL;
    s_acts = NULL;
    s_toast = NULL;
    s_detail = NULL;
    s_detail_mode = false;
    s_mode = PET_MODE_HOME;
    s_qty_pick = false;
    memset(s_hud, 0, sizeof(s_hud));
    lv_obj_del_async(old);
    pet_scenes_deinit();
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
        /* Food restores stamina but cannot fully refill it. */
        add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 28, PET_STAMINA_FOOD_CAP);
        uint8_t meal = 0;
        int hm = 0;
        if (local_hm(&hm, NULL, NULL)) {
            meal = meal_bit_for_hm(hm);
        }
        if (meal) {
            if (s_pet.meal_mask & meal) {
                /* already counted this slot */
            } else {
                s_pet.meal_mask |= meal;
            }
        }
    }
    if (def->bump_energy) {
        s_pet.last_play_epoch = now;
        s_pet.total_play++;
    }
    if (def->bump_clean) {
        s_pet.last_clean_epoch = now;
        s_pet.total_clean++;
    }
    if (def->bump_stamina) {
        /* Rest: stamina up; energy only if satiety is OK. */
        s_pet.last_fit_epoch = now;
        s_pet.total_fit++;
        int hunger = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
        if (hunger >= PET_HUNGER_OK_REST) {
            add_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, 35, 100);
        }
    }
    if (def->cost_stamina) {
        drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 18);
        s_pet.total_fit++;
    }
    if (def->bump_travel) {
        s_pet.last_travel_epoch = now;
        s_pet.total_travel++;
    }
}

static void start_away(void)
{
    if (pet_is_sick() || pet_wants_attention() || pet_is_sleeping()
        || pet_on_duty() || s_mode != PET_MODE_HOME) {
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
        pet_flag_set(APP_PET_FLAG_AUTO_SLEEP, false);
        s_pet.sleep_start_epoch = 0;
        if (slept < PET_SLEEP_MIN_SEC) {
            uint32_t back = (PET_ENERGY_FULL_SEC * PET_WAKE_ENERGY_PENALTY_PCT) / 100u;
            if (back > now) {
                s_pet.last_play_epoch = 1;
            } else {
                s_pet.last_play_epoch = now - back;
            }
            show_toast(i18n_pet_wake_early(), 2200);
        } else {
            int hunger = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
            s_pet.last_fit_epoch = now;
            if (hunger >= PET_HUNGER_OK_REST) {
                s_pet.last_play_epoch = now;
            } else {
                add_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, 20, 100);
            }
            s_pet.last_sleep_epoch = now;
            show_toast(i18n_pet_lights_on(), 1800);
        }
        app_prefs_pet_set(&s_pet);
        start_bob_anim();
        return;
    }

    pet_flag_set(APP_PET_FLAG_LIGHTS_OFF, true);
    pet_flag_set(APP_PET_FLAG_AUTO_SLEEP, false);
    s_pet.sleep_start_epoch = now;
    s_pet.last_sleep_epoch = now;
    /* Rest: stamina recovers; energy if food OK. */
    add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 25, 100);
    if (decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC) >= PET_HUNGER_OK_REST) {
        add_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, 25, 100);
    }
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
    if (act == PET_ACT_DETAIL_IDX) {
        set_detail_mode(!s_detail_mode);
        refresh_stats_labels();
        return;
    }
    if (act < 0 || act >= PET_ACT_COUNT) {
        return;
    }
    ensure_adopted(now);

    const pet_act_def_t *def = &s_act_defs[act];

    if (s_detail_mode) {
        set_detail_mode(false);
    }

    if (pet_on_duty() && !def->ok_on_duty) {
        show_toast(i18n_pet_duty_block(), 1400);
        return;
    }
    if (s_is_away && !pet_on_duty()) {
        show_toast(pet_pick("还在外面呢...", "Still out..."), 1200);
        return;
    }
    if (pet_is_sleeping() && !def->ok_when_sleep) {
        show_toast(i18n_pet_sleep_block(), 1400);
        return;
    }
    if (pet_is_sick() && !def->ok_when_sick) {
        show_toast(i18n_pet_need_medicine(), 1600);
        return;
    }

    if (def->id && strcmp(def->id, "fish") == 0) {
        set_ui_mode(PET_MODE_RIVER);
        refresh_stats_labels();
        redraw_pet();
        return;
    }
    if (def->id && strcmp(def->id, "warehouse") == 0) {
        set_ui_mode(PET_MODE_WAREHOUSE);
        refresh_stats_labels();
        redraw_pet();
        return;
    }
    if (def->id && strcmp(def->id, "farm") == 0) {
        set_ui_mode(PET_MODE_FARM);
        refresh_stats_labels();
        redraw_pet();
        return;
    }
    if (def->id && strcmp(def->id, "market") == 0) {
        set_ui_mode(PET_MODE_SHOP);
        refresh_stats_labels();
        redraw_pet();
        return;
    }
    if (def->id && strcmp(def->id, "cook") == 0) {
        set_ui_mode(PET_MODE_COOK);
        refresh_stats_labels();
        redraw_pet();
        return;
    }

    if (def->is_lights) {
        do_lights_toggle(now);
        recompute_state();
        refresh_stats_labels();
        redraw_pet();
        return;
    }

    if (def->is_job) {
        if (s_stage == APP_PET_STAGE_BABY || s_stage == APP_PET_STAGE_CHILD) {
            /* Young: treat as shopping outing — energy only. */
            s_pet.last_play_epoch = now;
            s_pet.total_play++;
            app_prefs_pet_set(&s_pet);
            show_toast(pet_pick("买到小礼物", "Souvenir!"), 2000);
        } else {
            int energy = decay_pct(now, s_pet.last_play_epoch, PET_ENERGY_FULL_SEC);
            int stamina = decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC);
            if (energy < PET_JOB_COST_ENERGY || stamina < PET_JOB_COST_STAMINA) {
                show_toast(i18n_pet_job_tired(), 1800);
                return;
            }
            drain_pct_epoch(&s_pet.last_play_epoch, now, PET_ENERGY_FULL_SEC, PET_JOB_COST_ENERGY);
            drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, PET_JOB_COST_STAMINA);
            s_pet.money += PET_JOB_PAY;
            s_pet.total_work++;
            app_prefs_pet_set(&s_pet);
            show_toast(i18n_pet_job_ok(), 2200);
        }
    } else if (def->is_medicine) {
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
        if (def->bump_feed) {
            uint8_t meal = 0;
            int hm = 0;
            if (local_hm(&hm, NULL, NULL)) {
                meal = meal_bit_for_hm(hm);
            }
            if (meal && (s_pet.meal_mask & meal)) {
                show_toast(i18n_pet_meal_done(), 1400);
                /* still allow snack top-up but weaker */
                add_pct_epoch(&s_pet.last_feed_epoch, now, PET_HUNGER_FULL_SEC, 15, 100);
                add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 8, PET_STAMINA_FOOD_CAP);
                app_prefs_pet_set(&s_pet);
            } else {
                apply_act_bumps(def, now);
                app_prefs_pet_set(&s_pet);
                show_toast(pet_pick(def->toast_zh, def->toast_en), 2200);
            }
        } else {
            apply_act_bumps(def, now);
            if (def->bump_feed || def->bump_clean || def->bump_energy || def->bump_stamina) {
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
        if (def->bump_feed || def->bump_clean || def->bump_energy || def->bump_stamina) {
            pet_flag_set(APP_PET_FLAG_ATTENTION, false);
            s_pet.attention_since_epoch = 0;
            app_prefs_pet_set(&s_pet);
        }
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
    pet_life_eco_load(&s_eco);
    s_mode = PET_MODE_HOME;
    s_qty_pick = false;
    s_pending_animal = 0;
    s_act = 0;
    s_menu_g = PET_MG_ROOT;
    s_menu_i = 0;
    s_action_left = -1;
    s_action_idx = -1;
    clear_action_anim();
    s_anim_tick = 0;
    s_toast_until_us = 0;
    s_last_stat_us = 0;
    s_is_away = false;
    s_away_until_us = 0;
    s_detail_mode = false;
    s_next_event_us = 0;
    s_vis = PET_VIS_NORMAL;
    ensure_ui();
    lv_scr_load(s_scr);
    refresh_ui();
    if (!pet_on_duty() && !pet_is_sleeping()) {
        start_bob_anim();
    }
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
                if (s_mode == PET_MODE_HOME) {
                    start_bob_anim();
                }
            }
        }
        if (s_farm_buff_ticks > 0) {
            s_farm_buff_ticks--;
        }
        if (s_mode == PET_MODE_FISH) {
            tick_fish_minigame();
        } else if (s_mode == PET_MODE_FARM) {
            redraw_farm_map();
        } else {
            redraw_pet();
        }
    }

    if (s_is_away && s_away_until_us > 0 && now_us >= s_away_until_us) {
        finish_away();
    }
    /* Auto random outing disabled — travel only via menu. */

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
        if (s_qty_pick) {
            qty_cancel();
            return;
        }
        if (s_mode != PET_MODE_HOME) {
            if (s_mode == PET_MODE_FISH) {
                set_ui_mode(PET_MODE_RIVER);
            } else if (s_mode == PET_MODE_SEED) {
                set_ui_mode(PET_MODE_FARM);
            } else {
                set_ui_mode(PET_MODE_HOME);
            }
            refresh_stats_labels();
            redraw_pet();
            return;
        }
        if (s_menu_g != PET_MG_ROOT) {
            s_menu_g = PET_MG_ROOT;
            s_menu_i = 0;
            refresh_stats_labels();
            return;
        }
        page_back();
        return;
    }
    if (s_qty_pick) {
        if (key == LV_KEY_UP) {
            qty_adjust(1);
            return;
        }
        if (key == LV_KEY_DOWN) {
            qty_adjust(-1);
            return;
        }
        if (key == LV_KEY_ENTER) {
            qty_confirm();
            return;
        }
        return;
    }
    if (s_mode != PET_MODE_HOME && s_mode != PET_MODE_DETAIL) {
        if (key == LV_KEY_LEFT || key == LV_KEY_RIGHT) {
            int dir = (key == LV_KEY_LEFT) ? -1 : 1;
            int maxn = 1;
            if (s_mode == PET_MODE_RIVER) maxn = pet_life_river_count();
            else if (s_mode == PET_MODE_WAREHOUSE) {
                refresh_wh_list();
                maxn = s_wh_n > 0 ? s_wh_n : 1;
            } else if (s_mode == PET_MODE_FARM) maxn = PET_FARM_PLOTS + PET_FARM_PENS;
            else if (s_mode == PET_MODE_SEED) maxn = s_seed_n > 0 ? s_seed_n : 1;
            else if (s_mode == PET_MODE_SHOP) maxn = pet_life_shop_count();
            else if (s_mode == PET_MODE_COOK) maxn = pet_life_recipe_count();
            else if (s_mode == PET_MODE_FISH) maxn = 1;
            if (maxn < 1) maxn = 1;
            s_mode_sel = (s_mode_sel + dir + maxn) % maxn;
            if (s_mode == PET_MODE_FARM) {
                redraw_farm_map();
            } else {
                fill_mode_panel();
            }
            refresh_stats_labels();
            return;
        }
        if (key == LV_KEY_ENTER) {
            mode_enter_action();
            return;
        }
        return;
    }
    if (key == LV_KEY_LEFT) {
        int n = menu_count();
        if (n > 0) {
            s_menu_i = (s_menu_i + n - 1) % n;
        }
        refresh_stats_labels();
        return;
    }
    if (key == LV_KEY_RIGHT) {
        int n = menu_count();
        if (n > 0) {
            s_menu_i = (s_menu_i + 1) % n;
        }
        refresh_stats_labels();
        return;
    }
    if (key == LV_KEY_ENTER) {
        menu_enter_item();
    }
}

const page_interface_t page_pet_interface = {
    .id = PAGE_PET,
    .init = pet_page_enter,
    .update = pet_page_update,
    .exit = pet_page_exit,
};
