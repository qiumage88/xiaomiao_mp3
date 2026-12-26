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

#define PET_CANVAS_W          80
#define PET_CANVAS_H          80
#define PET_ANIM_PERIOD_MS    110
#define PET_ACTION_FALLBACK_TICKS  30  /* if SD anim missing */

#define PET_HUD_BAR_W         160
#define PET_HUD_BAR_H         22
#define PET_HUD_BAR_Y         1
#define PET_HUD_STAT_N        5
#define PET_BUFF_STRIP_W      18
#define PET_BUFF_STRIP_H      54
#define PET_BUFF_STRIP_X      3
#define PET_BUFF_STRIP_Y      27
#define PET_BUFF_SLOTS        3
#define PET_CANVAS_Y          24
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
    { "stretch",  "伸展", "Stretch","精神一振!",   "Limber!",     0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, PET_SPR_PLAY },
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

static lv_obj_t *s_scr;
static lv_obj_t *s_hud_canvas;
static lv_obj_t *s_canvas;
static lv_obj_t *s_buff_canvas;
static lv_obj_t *s_meta;
static lv_obj_t *s_acts;
static lv_obj_t *s_toast;
static const lv_font_t *s_font;

static lv_color_t s_hud_cbuf[PET_HUD_BAR_W * PET_HUD_BAR_H];
static lv_color_t s_cbuf[PET_CANVAS_W * PET_CANVAS_H];
static lv_color_t s_buff_cbuf[PET_BUFF_STRIP_W * PET_BUFF_STRIP_H];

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
/* Fishing state machine (see fish_tick): wait → bite → reel bar → result. */
static uint8_t s_fish_phase;
static int s_fish_ticks;       /* animation ticks spent in the current phase */
static int s_fish_bite_at;     /* WAIT: tick on which the fish bites */
static int s_fish_bar_y;       /* REEL: top of the green bar inside the track */
static int s_fish_bar_v;       /* REEL: vertical velocity of the bar */
static int s_fish_fish_y;      /* REEL: top of the fish icon inside the track */
static int s_fish_fish_target; /* REEL: where the fish is heading */
static int s_fish_progress;    /* REEL: 0 = escape, 100 = landed */
static uint8_t s_fish_icon;    /* atlas id of the hooked fish (result pose) */
static uint8_t s_fish_catch;   /* item id rolled when the fish was landed */

static void fish_fill_view(pet_fish_view_t *v);
static void fish_begin(void);
static void draw_fishing_cat(int frame);
static uint8_t s_wh_idx[PET_WH_SLOTS];
static int s_wh_n;
static uint8_t s_pending_animal;
static uint8_t s_seed_list[4];
static int s_seed_n;
static int s_seed_plot;
static int s_farm_buff_ticks;
static uint32_t s_eco_save_epoch;
static bool s_eco_loaded;
static bool s_qty_pick;
static bool s_qty_sell;
static int s_qty;
static int s_qty_max;
static uint8_t s_qty_slot;

static uint16_t s_anim_tick;
static int16_t s_action_left; /* anim ticks of one-shot action; <0 = idle */
static int s_action_idx; /* which act FX is playing */
static int s_action_elapsed; /* ticks since action start */
static int s_idle_mode;      /* pet_idle_t */
static int s_idle_elapsed;
static int s_idle_dur;
static int s_idle_rest;
static int s_idle_ox;
static int s_idle_to;
static bool s_idle_flip;
static int64_t s_toast_until_us;
static int64_t s_last_stat_us;
static int64_t s_next_event_us;
static int64_t s_away_until_us;
static bool s_is_away;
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

static bool farm_is_raining(int hm)
{
    /* Afternoon shower: 14:00-16:59 local time. */
    int h = hm / 60;
    return h >= 14 && h <= 16;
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
    if (s_pct[PET_STAT_HEALTH] < 22) {
        return pet_pick("身体不舒服...", "Not feeling well...");
    }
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
                     || s_pct[PET_STAT_HEALTH] < 22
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

static bool sprite_alpha_on(const uint8_t *alpha, int x, int y)
{
    int i = y * PET_SPRITE_W + x;
    return (alpha[i >> 3] & (uint8_t)(1u << (7 - (i & 7)))) != 0;
}

static void cpx(int x, int y, lv_color_t c)
{
    if ((unsigned)x < PET_CANVAS_W && (unsigned)y < PET_CANVAS_H) {
        s_cbuf[y * PET_CANVAS_W + x] = c;
    }
}

/* Scaled / mirrored sprite blit anchored at the feet (cx, bottom_y). */
static void blit_sprite_ex(pet_sprite_id_t id, int cx, int bottom_y, bool flip, int dst_h)
{
    if (id >= PET_SPR_COUNT) {
        id = PET_SPR_IDLE;
    }
    if (dst_h < 1) {
        dst_h = 1;
    }
    if (dst_h > PET_CANVAS_H) {
        dst_h = PET_CANVAS_H;
    }
    const pet_sprite_t *sp = &pet_sprites[id];
    const int left = cx - PET_SPRITE_W / 2;
    const int top = bottom_y - dst_h;
    for (int dy = 0; dy < dst_h; dy++) {
        int sy = (dy * PET_SPRITE_H) / dst_h;
        int ty = top + dy;
        if (ty < 0 || ty >= PET_CANVAS_H) {
            continue;
        }
        for (int dx = 0; dx < PET_SPRITE_W; dx++) {
            int sx = flip ? (PET_SPRITE_W - 1 - dx) : dx;
            int tx = left + dx;
            if (tx < 0 || tx >= PET_CANVAS_W) {
                continue;
            }
            if (!sprite_alpha_on(sp->alpha, sx, sy)) {
                continue;
            }
            int pi = (sy * PET_SPRITE_W + sx) * 2;
            uint16_t raw = (uint16_t)sp->rgb[pi] | ((uint16_t)sp->rgb[pi + 1] << 8);
            if (raw == LV_COLOR_CHROMA_KEY.full) {
                continue;
            }
            lv_color_t c;
            c.full = raw;
            s_cbuf[ty * PET_CANVAS_W + tx] = c;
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

/* Dithered pixel shadow under the pet's feet (chroma leaves scene visible). */
static void draw_shadow(int cx, int bottom_y)
{
    static const uint8_t half_w[5] = { 6, 10, 12, 10, 6 };
    lv_color_t c_dark = ui_color(0x3E2723);
    lv_color_t c_soft = ui_color(0x5D4037);
    for (int row = 0; row < 5; row++) {
        int y = bottom_y - 2 + row;
        if (y < 0 || y >= PET_CANVAS_H) {
            continue;
        }
        for (int dx = -half_w[row]; dx <= half_w[row]; dx++) {
            if (row != 2 && ((dx + row) & 1) != 0) {
                continue;
            }
            cpx(cx + dx, y, (row == 0 || row == 4) ? c_soft : c_dark);
        }
    }
}

/* ---------------- tiny pixel particles for actions & idle ---------------- */

typedef enum {
    PFX_HEART = 0,
    PFX_STAR,
    PFX_BUBBLE,
    PFX_NOTE,
    PFX_COIN,
    PFX_DROP,
    PFX_ZZZ,
    PFX_PLUS,
    PFX_DUST,
} pet_pfx_t;

static void draw_bitmap_px(int x, int y, int w, int h, const uint8_t *rows,
                           lv_color_t main_c, lv_color_t hi_c, int hx, int hy)
{
    for (int ry = 0; ry < h; ry++) {
        uint8_t bits = rows[ry];
        for (int rx = 0; rx < w; rx++) {
            if (bits & (1u << (w - 1 - rx))) {
                cpx(x + rx, y + ry, (rx == hx && ry == hy) ? hi_c : main_c);
            }
        }
    }
}

static void draw_pfx_shape(int kind, int x, int y)
{
    static const uint8_t heart[5] = { 0x0A, 0x1F, 0x1F, 0x0E, 0x04 };
    static const uint8_t star[5] = { 0x04, 0x0E, 0x1F, 0x0E, 0x04 };
    static const uint8_t plus[5] = { 0x04, 0x04, 0x1F, 0x04, 0x04 };
    static const uint8_t coin[5] = { 0x0E, 0x1F, 0x1F, 0x1F, 0x0E };
    static const uint8_t bubble[4] = { 0x06, 0x09, 0x09, 0x06 };
    static const uint8_t drop[5] = { 0x02, 0x06, 0x0F, 0x0F, 0x06 };
    static const uint8_t note[6] = { 0x07, 0x03, 0x02, 0x02, 0x0E, 0x0C };
    static const uint8_t zz[4] = { 0x0F, 0x02, 0x04, 0x0F };
    switch (kind) {
    case PFX_HEART:
        draw_bitmap_px(x - 2, y - 2, 5, 5, heart, ui_color(0xFF5C8A), ui_color(0xFFD1DC), 1, 1);
        break;
    case PFX_STAR:
        draw_bitmap_px(x - 2, y - 2, 5, 5, star, ui_color(0xFFD54F), ui_color(0xFFFFFF), 2, 2);
        break;
    case PFX_PLUS:
        draw_bitmap_px(x - 2, y - 2, 5, 5, plus, ui_color(0x81C784), ui_color(0xE8F5E9), 2, 2);
        break;
    case PFX_COIN:
        draw_bitmap_px(x - 2, y - 2, 5, 5, coin, ui_color(0xFFD54F), ui_color(0xFFF9C4), 1, 1);
        break;
    case PFX_BUBBLE:
        draw_bitmap_px(x - 2, y - 2, 4, 4, bubble, ui_color(0xB3E5FC), ui_color(0xFFFFFF), 1, 1);
        break;
    case PFX_DROP:
        draw_bitmap_px(x - 2, y - 2, 4, 5, drop, ui_color(0x4FC3F7), ui_color(0xE1F5FE), 1, 2);
        break;
    case PFX_NOTE:
        draw_bitmap_px(x - 2, y - 3, 5, 6, note, ui_color(0xB39DDB), ui_color(0xF3E5F5), 3, 0);
        break;
    case PFX_ZZZ:
        draw_bitmap_px(x - 2, y - 2, 4, 4, zz, ui_color(0xE1F5FE), ui_color(0xFFFFFF), 0, 0);
        break;
    case PFX_DUST:
        cpx(x, y, ui_color(0xD7CCC8));
        cpx(x + 1, y, ui_color(0xBCAAA4));
        cpx(x, y + 1, ui_color(0xBCAAA4));
        break;
    default:
        break;
    }
}

static void draw_particles(int kind, int elapsed, int ox, int oy, int count)
{
    static const int spread[8] = { -24, -16, 17, 24, -9, 10, -29, 29 };
    for (int i = 0; i < count; i++) {
        int life = 18 + (i & 3) * 3;
        int t = (elapsed + i * 7) % life;
        int sx = 40 + ox + spread[i & 7];
        int sy;
        if (kind == PFX_DUST) {
            int side = (i & 1) ? 1 : -1;
            sx = 40 + ox + side * (7 + (t * 14) / life + (i >> 1) * 4);
            sy = 67 + oy - (t / 4);
        } else if (kind == PFX_ZZZ) {
            sx = 40 + ox + ((i & 1) ? 11 : -13) + (i / 2) * 4;
            sy = 28 + oy - (t * 22) / life;
        } else {
            sx += ((t / 4 + i) & 1) ? -2 : 2;
            sy = 56 + oy - (t * 40) / life;
        }
        draw_pfx_shape(kind, sx, sy);
    }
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
        if (d->id && strcmp(d->id, "read") == 0) {
            return PET_EMOTE_DOTS;
        }
        if (d->id && (strcmp(d->id, "stretch") == 0 || strcmp(d->id, "fit") == 0)) {
            return PET_EMOTE_SWEAT;
        }
        if (d->id && strcmp(d->id, "nap") == 0) {
            return PET_EMOTE_SLEEP;
        }
        if (d->id && strcmp(d->id, "travel") == 0) {
            return PET_EMOTE_HEART;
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
        /* Vertical column along the left edge so it never covers the pet. */
        pet_fx_blit_buff(s_buff_cbuf, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H,
                         1, 1 + i * (PET_FX_CELL + 1), ids[i]);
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
    lv_color_t txt = ui_color(dark ? 0xECEFF1 : 0x3E2723);
    lv_color_t muted = ui_color(dark ? 0xB0BEC5 : 0x5D4037);
    if (s_meta) {
        lv_obj_set_style_text_color(s_meta, muted, 0);
        lv_obj_set_style_bg_color(s_meta, ui_color(dark ? 0x000000 : 0xFFF8E1), 0);
        lv_obj_set_style_bg_opa(s_meta, dark ? LV_OPA_50 : LV_OPA_80, 0);
        lv_obj_set_style_radius(s_meta, 5, 0);
        lv_obj_set_style_pad_hor(s_meta, 3, 0);
    }
    if (s_acts) {
        lv_obj_set_style_text_color(s_acts, txt, 0);
        lv_obj_set_style_bg_color(s_acts, ui_color(dark ? 0x000000 : 0xFFF8E1), 0);
        lv_obj_set_style_bg_opa(s_acts, dark ? LV_OPA_50 : LV_OPA_80, 0);
        lv_obj_set_style_radius(s_acts, 5, 0);
        lv_obj_set_style_pad_hor(s_acts, 3, 0);
    }
    if (s_toast) {
        lv_obj_set_style_bg_color(s_toast, ui_color(0x000000), 0);
        lv_obj_set_style_bg_opa(s_toast, LV_OPA_50, 0);
    }
}

static void action_motion(int idx, int elapsed, int hold,
                          int *ox, int *oy, bool *flip)
{
    static const int hop_play[10] = { 0, 1, 2, 3, 4, 4, 3, 2, 1, 0 };
    static const int hop_shop[8] = { 0, 1, 2, 2, 1, 0, 0, 0 };
    static const int sway_sing[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
    static const int hop_fit[8] = { 0, 2, 4, 5, 4, 2, 0, 0 };
    *ox = 0;
    *oy = 0;
    *flip = false;
    switch (idx) {
    case 0: /* feed */
    case 10: /* picnic */
    case 7: /* read */
    case 3: /* medicine */
        *oy = ((elapsed / 3) & 1) ? 0 : -1;
        break;
    case 1: /* play */
        *oy = -hop_play[elapsed % 10];
        break;
    case 2: /* clean */
    case 8: /* bath */
        *ox = ((elapsed / 2) & 1) ? -1 : 1;
        break;
    case 4: /* lights */
    case 5: /* nap */
        *oy = ((elapsed / 5) & 1) ? 0 : -1;
        break;
    case 6: /* fish */
        *ox = ((elapsed / 3) & 1) ? 1 : 0;
        break;
    case 9: /* shop */
        *oy = -hop_shop[elapsed % 8];
        break;
    case 11: /* sing */
        *ox = sway_sing[elapsed % 8];
        break;
    case 12: /* stretch */
    case 13: /* fit */
        *oy = -hop_fit[elapsed % 8];
        break;
    case 14: { /* travel: walk right then back left */
        int phase = elapsed % 24;
        if (phase < 12) {
            *ox = phase - 6;
            *flip = false;
        } else {
            *ox = 18 - phase;
            *flip = true;
        }
        *oy = ((elapsed / 2) & 1) ? 0 : -1;
        break;
    }
    default:
        break;
    }
    (void)hold;
}

static int anim_pfx_kind(int idx)
{
    switch (idx) {
    case 0:  return PFX_HEART;  /* feed */
    case 1:  return PFX_STAR;   /* play */
    case 2:  return PFX_BUBBLE; /* clean */
    case 3:  return PFX_PLUS;   /* medicine */
    case 4:  return PFX_ZZZ;    /* lights */
    case 5:  return PFX_ZZZ;    /* nap */
    case 6:  return PFX_BUBBLE; /* fish */
    case 7:  return PFX_STAR;   /* read */
    case 8:  return PFX_BUBBLE; /* bath */
    case 9:  return PFX_COIN;   /* job */
    case 10: return PFX_HEART;  /* picnic */
    case 11: return PFX_NOTE;   /* sing */
    case 12: return PFX_STAR;   /* stretch */
    case 13: return PFX_DROP;   /* fit */
    case 14: return PFX_DUST;   /* travel */
    default: return -1;
    }
}

static int anim_pfx_count(int idx)
{
    switch (idx) {
    case 2:
    case 8:  return 7;
    case 1:
    case 11: return 5;
    case 5:
    case 4:  return 3;
    default: return 4;
    }
}

typedef enum {
    PET_IDLE_STAND = 0,
    PET_IDLE_BLINK,
    PET_IDLE_LOOK,
    PET_IDLE_HOP,
    PET_IDLE_WANDER,
    PET_IDLE_CHEER,
} pet_idle_t;

static void idle_reset(void)
{
    s_idle_mode = PET_IDLE_STAND;
    s_idle_elapsed = 0;
    s_idle_dur = 0;
    s_idle_rest = 16;
    s_idle_ox = 0;
    s_idle_to = 0;
    s_idle_flip = false;
}

static void idle_tick(void)
{
    if (s_mode != PET_MODE_HOME || s_detail_mode || s_action_left >= 0
        || pet_is_sleeping() || s_is_away || pet_on_duty()) {
        return;
    }
    if (s_idle_ox != s_idle_to) {
        s_idle_ox += (s_idle_to > s_idle_ox) ? 1 : -1;
    }
    if (s_idle_mode != PET_IDLE_STAND) {
        s_idle_elapsed++;
        if (s_idle_mode == PET_IDLE_WANDER && s_idle_ox == s_idle_to && s_idle_elapsed > 2) {
            s_idle_elapsed = s_idle_dur; /* arrived early */
        }
        if (s_idle_elapsed >= s_idle_dur) {
            s_idle_mode = PET_IDLE_STAND;
            s_idle_elapsed = 0;
            s_idle_flip = false;
            s_idle_rest = 16 + (int)(esp_random() % 40u);
        }
        return;
    }
    if (s_idle_rest > 0) {
        s_idle_rest--;
        return;
    }
    int roll = (int)(esp_random() % 100u);
    if (s_vis == PET_VIS_SICK) {
        if (roll < 60) {
            s_idle_mode = PET_IDLE_BLINK;
            s_idle_dur = 3;
        } else {
            s_idle_mode = PET_IDLE_LOOK;
            s_idle_dur = 12 + (int)(esp_random() % 8u);
            s_idle_flip = (esp_random() & 1u) != 0;
        }
        s_idle_elapsed = 0;
        return;
    }
    int w_hop = (s_vis == PET_VIS_HAPPY) ? 20 : 10;
    int w_wander = (s_vis == PET_VIS_HAPPY) ? 30 : 22;
    int w_cheer = (s_vis == PET_VIS_HAPPY) ? 12 : 0;
    if (roll < 26) {
        s_idle_mode = PET_IDLE_BLINK;
        s_idle_dur = 3;
    } else if (roll < 26 + 14) {
        s_idle_mode = PET_IDLE_LOOK;
        s_idle_dur = 10 + (int)(esp_random() % 9u);
        s_idle_flip = (esp_random() & 1u) != 0;
    } else if (roll < 40 + w_hop) {
        s_idle_mode = PET_IDLE_HOP;
        s_idle_dur = 8;
    } else if (roll < 40 + w_hop + w_wander) {
        int to = (int)(esp_random() % 21u) - 10;
        if (to - s_idle_ox < 4 && s_idle_ox - to < 4) {
            to = (to <= 0) ? (s_idle_ox + 6) : (s_idle_ox - 6);
        }
        if (to > 10) to = 10;
        if (to < -10) to = -10;
        s_idle_mode = PET_IDLE_WANDER;
        s_idle_to = to;
        s_idle_flip = (to < s_idle_ox);
        int dist = (to > s_idle_ox) ? (to - s_idle_ox) : (s_idle_ox - to);
        s_idle_dur = dist + 12;
    } else if (roll < 40 + w_hop + w_wander + w_cheer) {
        s_idle_mode = PET_IDLE_CHEER;
        s_idle_dur = 12;
    } else {
        s_idle_dur = 0;
        s_idle_rest = 10 + (int)(esp_random() % 20u);
        return;
    }
    s_idle_elapsed = 0;
}

static void draw_cat(int frame)
{
    const ui_theme_t *th = ui_theme_get();
    lv_color_t dim = ui_color(th->text_dim);

    canvas_clear_transparent();

    bool acting = (s_action_left >= 0 && s_action_idx >= 0
                   && s_action_idx < PET_ACT_COUNT);

    /* Playing an action: flash-embedded keyframes over full-screen scene. */
    if (acting && s_action_idx < PET_ACT_ANIM_COUNT) {
        int hold = PET_ACT_HOLD_TICKS > 0 ? PET_ACT_HOLD_TICKS : 1;
        int fi = s_action_elapsed / hold;
        if (fi >= PET_ACT_ANIM_FRAMES) {
            fi = PET_ACT_ANIM_FRAMES - 1;
        }
        if (fi < 0) {
            fi = 0;
        }
        int ox, oy;
        bool flip;
        action_motion(s_action_idx, s_action_elapsed, hold, &ox, &oy, &flip);
        draw_shadow(40 + ox, 69 - (oy < -2 ? 1 : 0));
        const uint8_t *rgb = pet_act_anims[s_action_idx].frames[fi];
        blit_rgb565_frame(rgb, PET_ACT_FRAME_W, PET_ACT_FRAME_H, ox, oy);

        int pkind = anim_pfx_kind(s_action_idx);
        if (pkind >= 0) {
            draw_particles(pkind, s_action_elapsed, ox, oy,
                           anim_pfx_count(s_action_idx));
        }

        pet_emote_id_t em = pick_emote();
        if (em != (pet_emote_id_t)PET_EMOTE_NONE) {
            int ex = 50 + ox;
            int ey = 1 + (((frame / 4) & 1) ? 0 : -1);
            if (ey < 0) {
                ey = 0;
            }
            pet_fx_blit_emote(s_cbuf, PET_CANVAS_W, PET_CANVAS_H,
                              ex, ey, em, (frame / 3) % PET_EMOTE_FRAMES);
        }
        return;
    }

    /* Idle / state animation: breathing, hops, wandering, look-around. */
    bool sleeping = pet_is_sleeping();
    bool sad = (s_vis == PET_VIS_SAD || s_vis == PET_VIS_SICK);
    bool sick = (s_vis == PET_VIS_SICK);
    bool happy = (s_vis == PET_VIS_HAPPY);

    int ox = s_idle_ox;
    bool flip = s_idle_flip;
    int hop = 0;
    if (!sleeping && s_idle_mode == PET_IDLE_HOP) {
        static const int htab[8] = { 0, 1, 2, 3, 3, 2, 1, 0 };
        hop = htab[s_idle_elapsed % 8];
    } else if (!sleeping && s_idle_mode == PET_IDLE_CHEER) {
        static const int ctab[12] = { 0, 1, 3, 4, 5, 4, 3, 2, 2, 1, 1, 0 };
        hop = ctab[s_idle_elapsed % 12];
    }
    if (pet_wants_attention() && !sleeping) {
        ox += ((frame / 3) % 2) ? -1 : 1;
    }

    int breath = 0;
    if (sleeping) {
        breath = ((frame / 8) % 2) ? 1 : 0;
    } else if (!sad) {
        breath = ((frame / (happy ? 4 : 6)) % 2) ? 1 : 0;
    }

    int cx = 40 + ox;
    int bottom = 68 - hop + (s_stage == APP_PET_STAGE_BABY ? 2 : 0);
    draw_shadow(cx, 69 - (hop > 0 ? 1 : 0));

    pet_sprite_id_t sid;
    if (sleeping || sad) {
        sid = PET_SPR_SAD;
    } else if (s_idle_mode == PET_IDLE_BLINK) {
        sid = PET_SPR_BLINK;
    } else {
        sid = PET_SPR_IDLE;
    }
    blit_sprite_ex(sid, cx, bottom, flip, PET_SPRITE_H + breath);

    if (sick && (frame % 10) < 5) {
        cpx(cx + 16, bottom - 50, dim);
        cpx(cx + 16, bottom - 48, dim);
    }

    if (!sleeping && s_idle_mode == PET_IDLE_CHEER) {
        draw_particles(PFX_HEART, s_idle_elapsed, ox, 0, 3);
    } else if (sleeping) {
        draw_particles(PFX_ZZZ, frame, 0, 0, 3);
    }

    /* Emote bubble above head (Stardew-style sheet). */
    {
        pet_emote_id_t em = pick_emote();
        if (em != (pet_emote_id_t)PET_EMOTE_NONE) {
            int eframe = (frame / 3) % PET_EMOTE_FRAMES;
            int ex = 52 + ox;
            int ey = 1 + (((frame / 4) & 1) ? 0 : -1);
            if (ey < 0) {
                ey = 0;
            }
            pet_fx_blit_emote(s_cbuf, PET_CANVAS_W, PET_CANVAS_H, ex, ey, em, eframe);
        }
    }
}

static void redraw_pet(void)
{
    if (!s_canvas || s_mode == PET_MODE_FARM) {
        return; /* farm map owns the full screen */
    }
    pet_scene_id_t sc = pick_scene();
    if (s_mode == PET_MODE_FISH) {
        /* Pond + reel gauge come from the scene layer; pet canvas holds the
         * angler, rod and line on top of it. */
        pet_fish_view_t fv;
        fish_fill_view(&fv);
        pet_scenes_show_fish_view(&fv, s_anim_tick);
        apply_scene_chrome(sc);
        if (s_canvas) {
            lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
            draw_fishing_cat(s_anim_tick);
        }
        refresh_buff_strip();
        return;
    }
    pet_scenes_show(sc, s_anim_tick);
    apply_scene_chrome(sc);

    bool panel = (s_mode == PET_MODE_DETAIL || s_mode == PET_MODE_WAREHOUSE
                  || s_mode == PET_MODE_RIVER || s_mode == PET_MODE_SHOP
                  || s_mode == PET_MODE_COOK || s_mode == PET_MODE_SEED);
    /* Show pet at home/sleep, or while an action anim plays (e.g. feed at school). */
    if (!panel && (scene_shows_pet(sc) || s_action_left >= 0)) {
        lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
        draw_cat(s_anim_tick);
    } else {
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

static void start_bob_anim(void)
{
    /* Procedural breathing / hops are drawn inside the pet canvas now, so the
     * old whole-canvas LVGL bob is retired to keep the shadow grounded. */
    if (!s_canvas) {
        return;
    }
    stop_bob_anim();
    lv_obj_set_y(s_canvas, PET_CANVAS_Y);
}

/* ---------------- HUD status bar (custom RGB565 canvas) ---------------- */

static inline uint16_t hud565(uint32_t hex)
{
    return ui_color(hex).full;
}

static void hud_px(int x, int y, uint16_t c)
{
    if (x < 0 || y < 0 || x >= PET_HUD_BAR_W || y >= PET_HUD_BAR_H) {
        return;
    }
    s_hud_cbuf[y * PET_HUD_BAR_W + x].full = c;
}

static void hud_rect(int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > PET_HUD_BAR_W) {
        w = PET_HUD_BAR_W - x;
    }
    if (y + h > PET_HUD_BAR_H) {
        h = PET_HUD_BAR_H - y;
    }
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            s_hud_cbuf[(y + j) * PET_HUD_BAR_W + (x + i)].full = c;
        }
    }
}

static bool hud_rrect_in(int x, int y, int w, int h, int r)
{
    if (x < 0 || y < 0 || x >= w || y >= h) {
        return false;
    }
    int dx = 0;
    int dy = 0;
    if (x < r) {
        dx = r - x;
    } else if (x >= w - r) {
        dx = x - (w - r) + 1;
    }
    if (y < r) {
        dy = r - y;
    } else if (y >= h - r) {
        dy = y - (h - r) + 1;
    }
    return dx == 0 || dy == 0 || (dx * dx + dy * dy <= r * r);
}

static void hud_rrect(int x, int y, int w, int h, int r, uint16_t c)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            if (hud_rrect_in(i, j, w, h, r)) {
                hud_px(x + i, y + j, c);
            }
        }
    }
}

static uint32_t hud_mix(uint32_t a, uint32_t b, int b_pct)
{
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    int r = ar + ((br - ar) * b_pct) / 100;
    int g = ag + ((bg - ag) * b_pct) / 100;
    int bl = ab + ((bb - ab) * b_pct) / 100;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

static bool any_stat_low(void)
{
    return s_pct[PET_STAT_HUNGER] <= 25 || s_pct[PET_STAT_ENERGY] <= 25
        || s_pct[PET_STAT_STAMINA] <= 25 || s_clean_pct <= 25
        || s_pct[PET_STAT_HEALTH] <= 25;
}

static void refresh_hud_bar(void)
{
    if (!s_hud_canvas) {
        return;
    }
    static const pet_hud_icon_t icons[PET_HUD_STAT_N] = {
        PET_HUD_ICON_HUNGER, PET_HUD_ICON_MOOD, PET_HUD_ICON_STAMINA,
        PET_HUD_ICON_CLEAN, PET_HUD_ICON_HEALTH,
    };
    static const uint32_t colors[PET_HUD_STAT_N] = {
        PET_COL_HUNGER, 0xFF5C8A, PET_COL_STAMINA, PET_COL_CLEAN, PET_COL_HEALTH,
    };
    int pcts[PET_HUD_STAT_N] = {
        s_pct[PET_STAT_HUNGER], s_pct[PET_STAT_ENERGY], s_pct[PET_STAT_STAMINA],
        s_clean_pct, s_pct[PET_STAT_HEALTH],
    };

    for (int i = 0; i < PET_HUD_BAR_W * PET_HUD_BAR_H; i++) {
        s_hud_cbuf[i].full = LV_COLOR_CHROMA_KEY.full;
    }
    /* Warm wooden frame with rounded corners, matching the farm HUD. */
    hud_rrect(1, 0, PET_HUD_BAR_W - 2, PET_HUD_BAR_H, 7, hud565(0x5D4037));
    hud_rrect(2, 1, PET_HUD_BAR_W - 4, PET_HUD_BAR_H - 2, 6, hud565(0xFFF8E1));
    hud_rect(5, 2, PET_HUD_BAR_W - 10, 1, hud565(0xFFFDF2));
    hud_rect(5, PET_HUD_BAR_H - 2, PET_HUD_BAR_W - 10, 1, hud565(0xEFE0B8));

    bool blink = ((s_anim_tick / 4) & 1) != 0;
    for (int i = 0; i < PET_HUD_STAT_N; i++) {
        int cx = 3 + i * 31;
        int pct = pcts[i];
        if (pct < 0) {
            pct = 0;
        }
        if (pct > 100) {
            pct = 100;
        }
        pet_icon_blit(s_hud_cbuf, PET_HUD_BAR_W, PET_HUD_BAR_H,
                      cx + 2, 3, icons[i]);

        /* Vertical gauge next to the icon. */
        hud_rect(cx + 20, 3, 6, 16, hud565(0x5D4037));
        hud_rect(cx + 21, 4, 4, 14, hud565(0x3E2723));
        int fh = (pct * 14 + 50) / 100;
        if (pct > 0 && fh < 1) {
            fh = 1;
        }
        if (fh > 0) {
            uint32_t col = colors[i];
            if (pct <= 25) {
                col = blink ? 0xE53935 : 0xFF7043;
            }
            int top = 4 + (14 - fh);
            hud_rect(cx + 21, top, 4, fh, hud565(col));
            /* Glossy left highlight + bright top cap. */
            hud_rect(cx + 21, top, 1, fh, hud565(hud_mix(col, 0xFFFFFF, 45)));
            hud_rect(cx + 21, top, 4, 1, hud565(hud_mix(col, 0xFFFFFF, 35)));
        }
    }
    lv_obj_invalidate(s_hud_canvas);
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
             "%s · %s   $%ld\n"
             "%s %s   %s\n"
             "%s%d   %s%d\n"
             "%s%d   %s%d\n"
             "%s%d   %s%d\n"
             "%s: %s",
             i18n_pet_name(), stage_label(), (long)s_pet.money,
             i18n_pet_age(), age, meals,
             i18n_pet_hunger(), s_pct[PET_STAT_HUNGER],
             i18n_pet_energy(), s_pct[PET_STAT_ENERGY],
             i18n_pet_stamina(), s_pct[PET_STAT_STAMINA],
             i18n_pet_health(), s_pct[PET_STAT_HEALTH],
             i18n_pet_clean(), s_clean_pct,
             pet_pick("出行", "Trip"), s_travel_pct,
             pet_pick("状态", "State"), status);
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
    s_eco_save_epoch = (uint32_t)board_time_get_epoch();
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
        fish_begin();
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
            if (s_buff_canvas) {
                lv_obj_add_flag(s_buff_canvas, LV_OBJ_FLAG_HIDDEN);
            }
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
            if (s_hud_canvas) {
                lv_obj_clear_flag(s_hud_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            if (s_buff_canvas) {
                lv_obj_clear_flag(s_buff_canvas, LV_OBJ_FLAG_HIDDEN);
            }
            idle_reset();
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
        /* No text panel: status is shown on the bottom meta label instead. */
        lv_obj_add_flag(s_detail, LV_OBJ_FLAG_HIDDEN);
        return;
    }
}


static void farm_fill_view(pet_farm_view_t *v)
{
    memset(v, 0, sizeof(*v));
    uint32_t now = (uint32_t)board_time_get_epoch();
    for (int i = 0; i < PET_FARM_PLOTS; i++) {
        const pet_plot_t *p = &s_eco.plots[i];
        v->plot_stage[i] = p->stage;
        v->plot_seed[i] = p->crop_seed;
        v->plot_watered[i] = p->watered;
        if (p->crop_seed != 0 && p->stage > 0) {
            if (p->stage >= PET_CROP_STAGE_MAX) {
                v->plot_pct[i] = 100;
            } else {
                uint32_t need = pet_life_grow_sec(p->crop_seed);
                uint32_t acc = p->grow_accum;
                uint32_t pct = need ? (acc * 100u) / need : 0;
                if (pct > 100u) {
                    pct = 100u;
                }
                v->plot_pct[i] = (uint8_t)pct;
            }
        }
    }
    for (int i = 0; i < PET_FARM_PENS; i++) {
        const pet_pen_t *p = &s_eco.pens[i];
        v->pen_animal[i] = p->animal;
        v->pen_ready[i] = p->ready;
        if (p->ready) {
            v->pen_pct[i] = 100;
        } else if (p->animal != PET_ANIMAL_NONE && p->last_epoch != 0 && now > p->last_epoch) {
            uint32_t period = pet_life_animal_period_sec(p->animal);
            uint32_t pct = period ? ((now - p->last_epoch) * 100u) / period : 100u;
            if (pct > 100u) {
                pct = 100u;
            }
            v->pen_pct[i] = (uint8_t)pct;
        }
    }
    v->sel = (int8_t)s_mode_sel;
    v->money = s_pet.money;
    v->ranch = (s_mode_sel >= PET_FARM_PLOTS) ? 1 : 0;
    v->pending_pen = -1;
    if (s_pending_animal) {
        for (int i = 0; i < PET_FARM_PENS; i++) {
            if (s_eco.pens[i].animal == PET_ANIMAL_NONE) {
                v->pending_pen = (int8_t)i;
                break;
            }
        }
    }
    v->ready_count = (uint8_t)pet_life_farm_ready_count(&s_eco);
    struct tm tm_now;
    if (board_time_get_local(&tm_now)) {
        v->hour = (uint8_t)tm_now.tm_hour;
        v->minute = (uint8_t)tm_now.tm_min;
        v->day = (uint8_t)tm_now.tm_mday;
    } else {
        v->hour = 12;
        v->minute = 0;
        v->day = 1;
    }
    v->rain = (v->hour >= 14 && v->hour <= 16) ? 1 : 0;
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
    /* Full-bleed farm map: hide care HUD + buffs. */
    if (s_hud_canvas) {
        lv_obj_add_flag(s_hud_canvas, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_buff_canvas) {
        lv_obj_add_flag(s_buff_canvas, LV_OBJ_FLAG_HIDDEN);
    }
}

static const char *farm_sel_status(void)
{
    static char buf[96];
    bool zh = lang_zh();
    if (s_mode_sel < PET_FARM_PLOTS) {
        const pet_plot_t *p = &s_eco.plots[s_mode_sel];
        if (p->crop_seed == 0 || p->stage == 0) {
            snprintf(buf, sizeof(buf), zh ? "空地 · B 种植" : "Empty · B plant");
            return buf;
        }
        uint8_t crop_id = pet_life_seed_to_crop(p->crop_seed);
        const char *crop = pet_life_item_name(crop_id, zh);
        if (p->stage >= PET_CROP_STAGE_MAX) {
            snprintf(buf, sizeof(buf), zh ? "%s熟了 · B 收获" : "%s ripe · B pick", crop);
        } else if (!p->watered) {
            snprintf(buf, sizeof(buf), zh ? "%s %d/6 缺水 · B 浇水" : "%s %d/6 dry · B water",
                     crop, (int)p->stage);
        } else {
            uint32_t need = pet_life_grow_sec(p->crop_seed);
            uint32_t left = (p->grow_accum >= need) ? 0 : (need - p->grow_accum);
            uint32_t mins = left / 60u;
            uint32_t secs = left % 60u;
            if (mins > 99u) {
                mins = 99u;
            }
            snprintf(buf, sizeof(buf), zh ? "%s %d/6 剩%lu:%02lu" : "%s %d/6 %lu:%02lu left",
                     crop, (int)p->stage, (unsigned long)mins, (unsigned long)secs);
        }
        return buf;
    }
    int pen = s_mode_sel - PET_FARM_PLOTS;
    if (pen < 0 || pen >= PET_FARM_PENS) {
        pen = 0;
    }
    const pet_pen_t *p = &s_eco.pens[pen];
    const char *an = zh ? "空栏" : "Empty";
    if (p->animal == PET_ANIMAL_CHICKEN) {
        an = zh ? "鸡笼" : "Hen";
    } else if (p->animal == PET_ANIMAL_COW) {
        an = zh ? "牛栏" : "Cow";
    }
    if (p->animal == PET_ANIMAL_NONE && s_pending_animal) {
        const char *pend = (s_pending_animal == PET_ANIMAL_COW)
            ? (zh ? "小牛" : "cow") : (zh ? "小鸡" : "hen");
        snprintf(buf, sizeof(buf), zh ? "栏%d 空 · B 安置%s" : "Pen%d · B place %s",
                 pen + 1, pend);
    } else if (p->animal == PET_ANIMAL_NONE) {
        snprintf(buf, sizeof(buf), zh ? "栏%d 空 · 超市买动物" : "Pen%d empty · Market",
                 pen + 1);
    } else if (p->ready) {
        const char *prod = (p->animal == PET_ANIMAL_CHICKEN)
            ? (zh ? "鸡蛋" : "egg") : (zh ? "牛奶" : "milk");
        snprintf(buf, sizeof(buf), zh ? "%s 有%s · B 收取" : "%s %s · B collect", an, prod);
    } else {
        uint32_t now = (uint32_t)board_time_get_epoch();
        uint32_t period = pet_life_animal_period_sec(p->animal);
        uint32_t left = 0;
        if (p->last_epoch != 0 && now < p->last_epoch + period) {
            left = p->last_epoch + period - now;
        }
        if (left >= 3600u) {
            snprintf(buf, sizeof(buf), zh ? "%s 剩%lu时%02lu分" : "%s %luh%02lum", an,
                     (unsigned long)(left / 3600u),
                     (unsigned long)((left % 3600u) / 60u));
        } else {
            uint32_t mins = left / 60u + ((left % 60u) ? 1u : 0u);
            snprintf(buf, sizeof(buf), zh ? "%s 剩%lu分" : "%s %lum", an,
                     (unsigned long)mins);
        }
    }
    return buf;
}

/* ---------------- Fishing (Stardew-style: wait → hook → reel bar) -------- */

#define FISH_BITE_WIN       9   /* ticks (~1s) to react once the fish bites */
#define FISH_RESULT_TICKS  20   /* how long the catch / escape pose stays */
#define FISH_ICON_H        12   /* fish marker size inside the track */

static void finish_fish_attempt(bool success);

/* Better spots (river_sel) give a shorter green bar and a darting fish. */
static int fish_zone_h(void)
{
    int h = 34 - (int)s_eco.river_sel * 4;
    if (h < 16) {
        h = 16;
    }
    if (h > PET_FISH_TRACK_H) {
        h = PET_FISH_TRACK_H;
    }
    return h;
}

static void fish_fill_view(pet_fish_view_t *v)
{
    memset(v, 0, sizeof(*v));
    v->phase = s_fish_phase;
    v->zone_h = (uint8_t)fish_zone_h();
    int max_y = PET_FISH_TRACK_H - (int)v->zone_h;
    v->bar_y = (uint8_t)(s_fish_bar_y < 0 ? 0 : (s_fish_bar_y > max_y ? max_y : s_fish_bar_y));
    int max_f = PET_FISH_TRACK_H - FISH_ICON_H;
    v->fish_y = (uint8_t)(s_fish_fish_y < 0 ? 0 : (s_fish_fish_y > max_f ? max_f : s_fish_fish_y));
    v->progress = (uint8_t)(s_fish_progress < 0 ? 0 : (s_fish_progress > 100 ? 100 : s_fish_progress));
    v->fish_icon = s_fish_icon;
}

/* Cast the line and wait; the bite shows up after 1.1 – 3.9s. */
static void fish_schedule_bite(int extra)
{
    s_fish_phase = PET_FISH_WAIT;
    s_fish_ticks = 0;
    s_fish_bite_at = 10 + (int)(esp_random() % 26u) + extra;
}

static void fish_begin(void)
{
    s_fish_icon = 0;
    s_fish_progress = 30;
    s_fish_bar_y = PET_FISH_TRACK_H - fish_zone_h();
    s_fish_bar_v = 0;
    s_fish_fish_y = PET_FISH_TRACK_H / 2 - FISH_ICON_H / 2;
    s_fish_fish_target = s_fish_fish_y;
    fish_schedule_bite(0);
    if (s_canvas) {
        /* Stand on the plank jetty below the pond (see pet_scenes_farm.c). */
        lv_obj_set_pos(s_canvas, (LV_HOR_RES - PET_CANVAS_W) / 2, PET_FISH_CANVAS_Y);
    }
}

static void fish_start_reel(void)
{
    s_fish_phase = PET_FISH_REEL;
    s_fish_ticks = 0;
    s_fish_bar_v = -6; /* flicking the rod up kicks the bar */
    s_fish_fish_y = PET_FISH_TRACK_H / 2 - FISH_ICON_H / 2;
    s_fish_fish_target = s_fish_fish_y;
}

static const char *fish_status_msg(void)
{
    bool zh = lang_zh();
    switch (s_fish_phase) {
    case PET_FISH_BITE:
        return zh ? "咬钩了！快按 B 提竿" : "A bite! Press B to hook";
    case PET_FISH_REEL:
        return zh ? "连点 B 托住鱼，别让它离开绿条" : "Tap B to keep the fish in the bar";
    case PET_FISH_CAUGHT:
        return zh ? "钓到了！" : "Caught it!";
    case PET_FISH_ESCAPED:
        return zh ? "鱼挣脱了…" : "It slipped away...";
    default:
        return zh ? "浮标静静漂着，等鱼上钩…" : "Waiting for a bite...";
    }
}

static void fish_tick(void)
{
    if (s_mode != PET_MODE_FISH) {
        return;
    }
    s_fish_ticks++;
    switch (s_fish_phase) {
    case PET_FISH_WAIT:
        if (s_fish_ticks >= s_fish_bite_at) {
            s_fish_phase = PET_FISH_BITE;
            s_fish_ticks = 0;
            refresh_stats_labels();
        }
        break;
    case PET_FISH_BITE:
        if (s_fish_ticks >= FISH_BITE_WIN) {
            show_toast(i18n_pet_fish_fail(), 1400);
            fish_schedule_bite(0);
            refresh_stats_labels();
        }
        break;
    case PET_FISH_REEL: {
        int level = (int)s_eco.river_sel;
        int zh = fish_zone_h();
        /* The fish darts to a new depth now and then; higher spots dart more. */
        int hold = 9 - level;
        if (hold < 4) {
            hold = 4;
        }
        if ((s_fish_ticks % hold) == 0 || s_fish_fish_y == s_fish_fish_target) {
            s_fish_fish_target = (int)(esp_random() % (uint32_t)(PET_FISH_TRACK_H - FISH_ICON_H + 1));
        }
        int speed = 1 + level;
        if (s_fish_fish_y < s_fish_fish_target) {
            s_fish_fish_y += speed;
        } else if (s_fish_fish_y > s_fish_fish_target) {
            s_fish_fish_y -= speed;
        }

        /* Bar physics: gravity pulls down, the bottom bounces, the top stops. */
        s_fish_bar_v += 2;
        if (s_fish_bar_v > 8) {
            s_fish_bar_v = 8;
        }
        s_fish_bar_y += s_fish_bar_v;
        if (s_fish_bar_y > PET_FISH_TRACK_H - zh) {
            s_fish_bar_y = PET_FISH_TRACK_H - zh;
            s_fish_bar_v = -(s_fish_bar_v / 2);
        }
        if (s_fish_bar_y < 0) {
            s_fish_bar_y = 0;
            s_fish_bar_v = 0;
        }

        bool inside = (s_fish_fish_y + FISH_ICON_H > s_fish_bar_y)
                      && (s_fish_fish_y < s_fish_bar_y + zh);
        s_fish_progress += inside ? 3 : -2;
        if (s_fish_progress >= 100) {
            s_fish_progress = 100;
            s_fish_phase = PET_FISH_CAUGHT;
            s_fish_ticks = 0;
            int hm_now = 12;
            local_hm(&hm_now, NULL, NULL);
            s_fish_catch = pet_life_roll_fish_tod(s_eco.river_sel, hm_now);
            int icon = pet_sv_icon_for_item(s_fish_catch);
            s_fish_icon = (icon >= 0) ? (uint8_t)icon : 0;
            refresh_stats_labels();
        } else if (s_fish_progress <= 0) {
            s_fish_progress = 0;
            s_fish_phase = PET_FISH_ESCAPED;
            s_fish_ticks = 0;
            refresh_stats_labels();
        }
        break;
    }
    case PET_FISH_CAUGHT:
    case PET_FISH_ESCAPED:
        if (s_fish_ticks >= FISH_RESULT_TICKS) {
            finish_fish_attempt(s_fish_phase == PET_FISH_CAUGHT);
        }
        break;
    default:
        break;
    }
}

static void fish_press(void)
{
    switch (s_fish_phase) {
    case PET_FISH_WAIT:
        /* Reeling in early only scares the fish away for a while. */
        show_toast(pet_pick("太急了，把鱼吓跑了", "Too soon - it spooked"), 1400);
        fish_schedule_bite(12);
        break;
    case PET_FISH_BITE:
        fish_start_reel();
        break;
    case PET_FISH_REEL:
        s_fish_bar_v -= 7;
        if (s_fish_bar_v < -9) {
            s_fish_bar_v = -9;
        }
        break;
    default:
        break;
    }
    refresh_stats_labels();
}

static void finish_fish_attempt(bool success)
{
    bool zh = lang_zh();
    if (!success) {
        show_toast(i18n_pet_fish_fail(), 1600);
        set_ui_mode(PET_MODE_HOME);
        refresh_stats_labels();
        return;
    }
    uint8_t fish = s_fish_catch;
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
             zh ? "钓到" : "Caught", pet_life_item_name(fish, zh), stars);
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

/* Pet sitting on the jetty holding a rod: line runs from the rod tip to the
 * bobber that pet_scenes_fish draws at PET_FISH_BOB_*. */
static void cline(int x0, int y0, int x1, int y1, lv_color_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 256; guard++) {
        cpx(x0, y0, c);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int e2 = err * 2;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void draw_fishing_cat(int frame)
{
    if (!s_canvas) {
        return;
    }
    canvas_clear_transparent();
    bool reel = (s_fish_phase == PET_FISH_REEL);
    bool bite = (s_fish_phase == PET_FISH_BITE);
    bool tug = bite || (reel && ((frame / 2) & 1));
    int breath = ((frame / 6) % 2) ? 1 : 0;
    int cx = 36;
    int bottom = 68 + (s_stage == APP_PET_STAGE_BABY ? 2 : 0);
    draw_shadow(cx, 69);
    blit_sprite_ex(PET_SPR_IDLE, cx, bottom, false, PET_SPRITE_H + breath);

    /* rod bends down toward the water when the fish pulls */
    int tip_x = 74;
    int tip_y = 18 + (tug ? 3 : 0) + (reel ? 7 : 0);
    cline(cx + 8, bottom - 22, tip_x, tip_y, ui_color(0x8D5A2B));
    cpx(cx + 8, bottom - 23, ui_color(0xB57B45));
    cpx(cx + 12, bottom - 26, ui_color(0xB57B45));
    cpx(tip_x - 1, tip_y + 1, ui_color(0xB57B45));
    /* reel wheel under the rod */
    cpx(cx + 14, bottom - 20, ui_color(0x37474F));
    cpx(cx + 15, bottom - 19, ui_color(0x37474F));
    cpx(cx + 14, bottom - 18, ui_color(0x37474F));

    if (!reel) {
        int bob = bite ? 3 : ((frame / 6) & 1);
        int ex = PET_FISH_BOB_X + 2 - (LV_HOR_RES - PET_CANVAS_W) / 2;
        int ey = PET_FISH_BOB_Y - PET_FISH_CANVAS_Y + bob;
        cline(tip_x, tip_y, ex, ey, ui_color(0xF5F5F5));
    }
    lv_obj_invalidate(s_canvas);
}

static void mode_enter_action(void)
{
    uint32_t now = (uint32_t)board_time_get_epoch();
    bool zh = lang_zh();
    if (s_mode == PET_MODE_RIVER) {
        s_eco.river_sel = (uint8_t)s_mode_sel;
        eco_save();
        set_ui_mode(PET_MODE_FISH);
        refresh_stats_labels();
        redraw_pet();
        return;
    }
    if (s_mode == PET_MODE_FISH) {
        fish_press();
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
        if (decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC) < 4) {
            show_toast(i18n_pet_job_tired(), 1400);
            return;
        }
        if (pet_life_plant(&s_eco, s_seed_plot, seed, now, day_key)) {
            drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 4);
            eco_save();
            app_prefs_pet_set(&s_pet);
            show_toast(zh ? "种下了 记得浇水" : "Planted - water it", 1500);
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
            pet_plot_t *pl = &s_eco.plots[plot];
            if (pl->stage >= PET_CROP_STAGE_MAX) {
                uint8_t crop = PET_IT_NONE;
                uint8_t got = 0;
                uint8_t qual = 0;
                if (pet_life_harvest(&s_eco, plot, &crop, &got, &qual)) {
                    eco_save();
                    const char *stars = (qual >= 2) ? " ***" : (qual == 1 ? " **" : "");
                    char msg[56];
                    snprintf(msg, sizeof(msg), "%s %s x%d%s",
                             zh ? "收获" : "Harvest",
                             pet_life_item_name(crop, zh), (int)got, stars);
                    show_toast(msg, 1800);
                    s_farm_buff_ticks = 40;
                } else {
                    show_toast(i18n_pet_wh_full(), 1400);
                }
            } else if (pl->stage == 0 || pl->crop_seed == 0) {
                s_seed_n = pet_life_list_seeds(&s_eco, s_seed_list, 4);
                if (s_seed_n <= 0) {
                    show_toast(zh ? "没有种子 去超市买" : "No seeds - buy at Market", 1600);
                } else {
                    s_seed_plot = plot;
                    set_ui_mode(PET_MODE_SEED);
                    fill_mode_panel();
                    refresh_stats_labels();
                    return;
                }
            } else if (!pl->watered || pl->water_day != day_key) {
                if (decay_pct(now, s_pet.last_fit_epoch, PET_STAMINA_FULL_SEC) < 2) {
                    show_toast(i18n_pet_job_tired(), 1400);
                } else if (pet_life_water(&s_eco, plot, day_key)) {
                    drain_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 2);
                    eco_save();
                    app_prefs_pet_set(&s_pet);
                    show_toast(i18n_pet_water(), 1200);
                    s_farm_buff_ticks = 30;
                } else {
                    show_toast(zh ? "已经浇过" : "Already wet", 1000);
                }
            } else {
                show_toast(zh ? "今日已浇 生长中" : "Watered - growing", 1200);
            }
        } else {
            int pen = s_mode_sel - PET_FARM_PLOTS;
            if (pen < 0 || pen >= PET_FARM_PENS) {
                pen = 0;
            }
            if (s_pending_animal && s_eco.pens[pen].animal == PET_ANIMAL_NONE) {
                if (pet_life_place_animal(&s_eco, pen, s_pending_animal, now)) {
                    s_pending_animal = 0;
                    s_eco.reserved[4] = 0;
                    eco_save();
                    show_toast(zh ? "安置好了" : "Placed!", 1400);
                }
            } else if (s_eco.pens[pen].ready) {
                if (pet_life_collect_animal(&s_eco, pen, now)) {
                    eco_save();
                    show_toast(i18n_pet_collect(), 1400);
                    s_farm_buff_ticks = 30;
                } else {
                    show_toast(i18n_pet_wh_full(), 1400);
                }
            } else if (s_eco.pens[pen].animal == PET_ANIMAL_NONE) {
                show_toast(zh ? "空栏 去超市买小动物" : "Empty - buy at Market", 1400);
            } else {
                show_toast(zh ? "还没产出 再等等" : "Not ready yet", 1200);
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
            bool room = false;
            for (int i = 0; i < PET_FARM_PENS; i++) {
                if (s_eco.pens[i].animal == PET_ANIMAL_NONE) {
                    room = true;
                }
            }
            if (s_pending_animal) {
                show_toast(zh ? "先把动物安置到农场" : "Place the last one first", 1600);
                return;
            }
            if (!room) {
                show_toast(zh ? "畜栏已满" : "Pens are full", 1400);
                return;
            }
            s_pending_animal = sh->ref;
            s_eco.reserved[4] = sh->ref; /* survive page exits until placed */
            show_toast(zh ? "去农场空栏安置" : "Place it in an empty pen", 1800);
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
        } else if (s_mode == PET_MODE_FISH) {
            lv_label_set_text(s_meta, fish_status_msg());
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

    if (s_mode != PET_MODE_FARM) {
        refresh_hud_bar();
    }

    if (s_acts) {
        if (s_mode == PET_MODE_FISH) {
            bool zh = lang_zh();
            const char *act = (s_fish_phase == PET_FISH_REEL)
                                  ? (zh ? "B 上顶" : "B lift")
                                  : (s_fish_phase == PET_FISH_BITE
                                         ? (zh ? "B 提竿!" : "B hook!")
                                         : (zh ? "B 收竿" : "B reel"));
            snprintf(line, sizeof(line), "< %s · %s >", act, zh ? "A 返回" : "A back");
        } else if (s_mode == PET_MODE_FARM) {
            snprintf(line, sizeof(line), "< %s >",
                     lang_zh() ? "农场 方向键移动 B操作" : "Farm D-pad move B act");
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
        if (local_hm(&hm, NULL, &day_key)) {
            bool rain = farm_is_raining(hm);
            if (pet_life_farm_tick(&s_eco, now, day_key, rain)) {
                /* Stage-up / watering / animal-ready: persist right away. */
                eco_save();
            } else if (pet_life_farm_active(&s_eco)
                       && (s_eco_save_epoch == 0 || now >= s_eco_save_epoch + 60u)) {
                /* Save accumulated growth once a minute while crops/animals
                 * are still progressing, so a reset loses at most a minute. */
                eco_save();
            }
            pet_scenes_set_ambiance(hm / 60, rain);
        }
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

    /* Low food / stamina / cleanliness drag energy. */
    s_pct[PET_STAT_ENERGY] -= (100 - s_pct[PET_STAT_HUNGER]) / 5;
    s_pct[PET_STAT_ENERGY] -= (100 - s_pct[PET_STAT_STAMINA]) / 6;
    s_pct[PET_STAT_ENERGY] -= (100 - s_clean_pct) / 10;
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

    /* Top HUD: custom-drawn 5-stat bar with pixel icons + gauges. */
    s_hud_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_hud_canvas, s_hud_cbuf, PET_HUD_BAR_W, PET_HUD_BAR_H,
                         LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED);
    lv_obj_set_size(s_hud_canvas, PET_HUD_BAR_W, PET_HUD_BAR_H);
    lv_obj_set_pos(s_hud_canvas, 0, PET_HUD_BAR_Y);
    lv_obj_set_style_bg_opa(s_hud_canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_hud_canvas, 0, 0);
    lv_obj_set_style_pad_all(s_hud_canvas, 0, 0);

    /* Status buff column (farm/coffee/stink/...) on the left under HUD. */
    s_buff_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_buff_canvas, s_buff_cbuf, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H,
                         LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED);
    lv_obj_set_size(s_buff_canvas, PET_BUFF_STRIP_W, PET_BUFF_STRIP_H);
    lv_obj_set_pos(s_buff_canvas, PET_BUFF_STRIP_X, PET_BUFF_STRIP_Y);
    lv_obj_set_style_bg_opa(s_buff_canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_buff_canvas, 0, 0);
    lv_obj_set_style_pad_all(s_buff_canvas, 0, 0);

    s_detail = lv_label_create(scr);
    lv_obj_set_style_text_font(s_detail, s_font, 0);
    lv_obj_set_style_text_color(s_detail, ui_color(0x3E2723), 0);
    lv_obj_set_style_text_line_space(s_detail, -1, 0);
    lv_obj_set_style_bg_color(s_detail, ui_color(0xFFF8E1), 0);
    lv_obj_set_style_bg_opa(s_detail, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_detail, 6, 0);
    lv_obj_set_style_pad_all(s_detail, 3, 0);
    lv_obj_set_width(s_detail, LV_HOR_RES - 8);
    lv_label_set_long_mode(s_detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_detail, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(s_detail, 4, 25);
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
    s_hud_canvas = NULL;
    s_canvas = NULL;
    s_buff_canvas = NULL;
    s_meta = NULL;
    s_acts = NULL;
    s_toast = NULL;
    s_detail = NULL;
    s_detail_mode = false;
    s_mode = PET_MODE_HOME;
    s_qty_pick = false;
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
    if (def->id && strcmp(def->id, "stretch") == 0) {
        /* Gentle stretch loosens up the body: small stamina recovery. */
        add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 12, 100);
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
            int hunger = decay_pct(now, s_pet.last_feed_epoch, PET_HUNGER_FULL_SEC);
            if (meal && (s_pet.meal_mask & meal)) {
                if (hunger >= 96) {
                    show_toast(pet_pick("吃得太饱啦~", "Too full!"), 1500);
                    return;
                }
                show_toast(i18n_pet_meal_done(), 1400);
                /* still allow snack top-up but weaker */
                add_pct_epoch(&s_pet.last_feed_epoch, now, PET_HUNGER_FULL_SEC, 15, 100);
                add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 8, PET_STAMINA_FOOD_CAP);
                app_prefs_pet_set(&s_pet);
            } else if (!meal && hunger >= 85) {
                /* Between meals and already full: just a tiny nibble. */
                show_toast(pet_pick("不饿 就吃一小口", "Just a nibble"), 1600);
                add_pct_epoch(&s_pet.last_feed_epoch, now, PET_HUNGER_FULL_SEC, 8, 100);
                add_pct_epoch(&s_pet.last_fit_epoch, now, PET_STAMINA_FULL_SEC, 4, PET_STAMINA_FOOD_CAP);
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
    idle_reset();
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
    s_eco_loaded = true;
    s_eco_save_epoch = (uint32_t)board_time_get_epoch();
    s_mode = PET_MODE_HOME;
    s_qty_pick = false;
    s_pending_animal = (s_eco.reserved[4] == PET_ANIMAL_CHICKEN
                        || s_eco.reserved[4] == PET_ANIMAL_COW)
        ? s_eco.reserved[4] : 0;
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
    idle_reset();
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
                idle_reset();
                if (s_mode == PET_MODE_HOME) {
                    start_bob_anim();
                }
            }
        }
        if (s_farm_buff_ticks > 0) {
            s_farm_buff_ticks--;
        }
        idle_tick();
        if (any_stat_low() && s_hud_canvas && s_mode != PET_MODE_FARM
            && ((s_anim_tick % 4) == 0)) {
            refresh_hud_bar(); /* pulse low gauges */
        }
        if (s_mode == PET_MODE_FISH) {
            fish_tick();
            redraw_pet();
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
    if (s_eco_loaded) {
        /* Flush in-flight farm growth / tick stamp before leaving the page. */
        if (pet_life_farm_active(&s_eco)) {
            pet_life_eco_save(&s_eco);
        }
        s_eco_loaded = false;
    }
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
        if (s_mode == PET_MODE_FISH) {
            /* Only B is used while fishing (hook / lift the bar). */
            if (key == LV_KEY_ENTER) {
                fish_press();
            }
            return;
        }
        if (s_mode == PET_MODE_FARM
            && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT || key == LV_KEY_UP || key == LV_KEY_DOWN)) {
            int maxn = PET_FARM_PLOTS + PET_FARM_PENS;
            int sel = s_mode_sel;
            if (sel < 0 || sel >= maxn) {
                sel = 0;
            }
            if (sel < PET_FARM_PLOTS) {
                int row = sel / PET_FARM_VIEW_COLS;
                int col = sel % PET_FARM_VIEW_COLS;
                if (key == LV_KEY_LEFT) {
                    col = (col + PET_FARM_VIEW_COLS - 1) % PET_FARM_VIEW_COLS;
                } else if (key == LV_KEY_RIGHT) {
                    col = (col + 1) % PET_FARM_VIEW_COLS;
                } else if (key == LV_KEY_UP) {
                    row = (row + PET_FARM_VIEW_ROWS - 1) % PET_FARM_VIEW_ROWS;
                } else if (row < PET_FARM_VIEW_ROWS - 1) {
                    row++;
                } else {
                    /* Bottom row + Down steps into the ranch pens. */
                    sel = PET_FARM_PLOTS + (col < 2 ? 0 : 1);
                    row = -1;
                }
                if (row >= 0) {
                    sel = row * PET_FARM_VIEW_COLS + col;
                }
            } else {
                int pen = sel - PET_FARM_PLOTS;
                if (key == LV_KEY_UP) {
                    /* Step back up into the bottom row of the field. */
                    sel = (PET_FARM_VIEW_ROWS - 1) * PET_FARM_VIEW_COLS + (pen == 0 ? 1 : 3);
                } else if (key == LV_KEY_DOWN || key == LV_KEY_LEFT || key == LV_KEY_RIGHT) {
                    sel = PET_FARM_PLOTS + (pen ^ 1);
                }
            }
            s_mode_sel = sel;
            redraw_farm_map();
            refresh_stats_labels();
            return;
        }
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
