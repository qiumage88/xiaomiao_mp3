#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    APP_LANG_ZH = 0,
    APP_LANG_EN,
} app_lang_t;

typedef enum {
    APP_DISPLAY_NORMAL = 0,
    APP_DISPLAY_COMPACT,
} app_display_mode_t;

typedef enum {
    APP_TXT_ENC_UTF8 = 0,
    APP_TXT_ENC_GBK,
} app_txt_encoding_t;

void app_prefs_init(void);
void app_prefs_load(void);

app_lang_t app_prefs_get_lang(void);
void app_prefs_set_lang(app_lang_t lang);

app_display_mode_t app_prefs_get_display(void);
void app_prefs_set_display(app_display_mode_t mode);

uint8_t app_prefs_get_theme(void);
void app_prefs_set_theme(uint8_t theme);

int app_prefs_get_tz_offset_min(void);
void app_prefs_set_tz_offset_min(int minutes);

app_txt_encoding_t app_prefs_get_txt_encoding(void);
void app_prefs_set_txt_encoding(app_txt_encoding_t enc);

/** Auto blank (息屏) enable. */
bool app_prefs_get_idle_blank(void);
void app_prefs_set_idle_blank(bool enabled);

/** Idle blank timeout in seconds (5..600). */
uint16_t app_prefs_get_idle_sec(void);
void app_prefs_set_idle_sec(uint16_t sec);

/** Auto key-lock idle timeout in seconds; 0 = off. */
uint16_t app_prefs_get_key_lock_sec(void);
void app_prefs_set_key_lock_sec(uint16_t sec);

/** Backlight brightness percent (1..100). */
uint8_t app_prefs_get_brightness(void);
void app_prefs_set_brightness(uint8_t percent);

/** Ebook: resume offset for a book basename (e.g. "foo.txt"). */
uint32_t app_prefs_ebook_get_progress(const char *name);
void app_prefs_ebook_set_progress(const char *name, uint32_t offset);

/** Ebook bookmark for a book basename. Returns false if none. */
bool app_prefs_ebook_get_bookmark(const char *name, uint32_t *offset_out);
void app_prefs_ebook_set_bookmark(const char *name, uint32_t offset);
void app_prefs_ebook_clear_bookmark(const char *name);

/** Vocab (单词斩) levels. */
typedef enum {
    APP_VOCAB_PRIMARY = 0, /* 小学 */
    APP_VOCAB_JUNIOR,      /* 初中 */
    APP_VOCAB_SENIOR,      /* 高中 */
    APP_VOCAB_CET4,        /* 四级 */
    APP_VOCAB_CET6,        /* 六级 */
    APP_VOCAB_LEVEL_COUNT,
} app_vocab_level_t;

/** Max words assignable in one day (array capacity). */
#define APP_VOCAB_DAILY_N_MAX 100
/** Number of selectable daily quotas (10 / 20 / 50 / 75 / 100). */
#define APP_VOCAB_DAILY_TIER_COUNT 5

typedef enum {
    APP_VOCAB_ORDER_SHUFFLE = 0, /* shuffle deck + daily random */
    APP_VOCAB_ORDER_SEQ,         /* sequential ordered deck */
} app_vocab_order_t;

/** Default spoken accent for auto-play (manual L/R can still switch). */
typedef enum {
    APP_VOCAB_ACCENT_UK = 0, /* British */
    APP_VOCAB_ACCENT_US,     /* American — factory default */
} app_vocab_accent_t;

typedef struct {
    uint16_t yday;                         /* calendar key for "today" */
    uint16_t total_known;                  /* lifetime “认识” count for this level */
    uint16_t today_ok;                     /* known today */
    uint16_t today_count;                  /* assigned today (≤ APP_VOCAB_DAILY_N_MAX) */
    uint16_t indices[APP_VOCAB_DAILY_N_MAX]; /* word indices in deck */
    uint8_t done[APP_VOCAB_DAILY_N_MAX];   /* 0 pending, 1 known */
    uint32_t rng;                          /* shuffle state */
    uint16_t seq_pos;                      /* next word index for sequential mode */
    uint16_t days_studied;                 /* days with at least one “认识” */
} app_vocab_progress_t;

typedef struct {
    uint32_t total_known;                  /* sum across levels */
    uint16_t days_studied;                 /* max days_studied across levels */
    uint16_t known_by_level[APP_VOCAB_LEVEL_COUNT];
} app_vocab_career_t;

typedef enum {
    APP_VOCAB_RANK_NOOB = 0,   /* 斩词菜鸟 */
    APP_VOCAB_RANK_ENTRY,      /* 斩词入门 */
    APP_VOCAB_RANK_PRO,        /* 斩词精通 */
    APP_VOCAB_RANK_MASTER,     /* 斩词宗师 */
    APP_VOCAB_RANK_KING,       /* 斩词王者 */
    APP_VOCAB_RANK_COUNT,
} app_vocab_rank_t;

/** Rank from lifetime known count for one level. */
app_vocab_rank_t app_prefs_vocab_rank_of(uint16_t known);
/** Min known count to reach this rank (KING uses last threshold). */
uint16_t app_prefs_vocab_rank_threshold(app_vocab_rank_t rank);

app_vocab_level_t app_prefs_vocab_get_level(void);
void app_prefs_vocab_set_level(app_vocab_level_t level);

app_vocab_order_t app_prefs_vocab_get_order(void);
void app_prefs_vocab_set_order(app_vocab_order_t order);

app_vocab_accent_t app_prefs_vocab_get_accent(void);
void app_prefs_vocab_set_accent(app_vocab_accent_t accent);

/** Daily quota tier index 0..4 → 10 / 20 / 50 / 75 / 100. */
uint8_t app_prefs_vocab_get_daily_tier(void);
void app_prefs_vocab_set_daily_tier(uint8_t tier);
/** Resolved daily word count from current tier (clamped). */
uint16_t app_prefs_vocab_get_daily_n(void);
uint16_t app_prefs_vocab_daily_n_of_tier(uint8_t tier);

void app_prefs_vocab_get_progress(app_vocab_level_t level, app_vocab_progress_t *out);
void app_prefs_vocab_set_progress(app_vocab_level_t level, const app_vocab_progress_t *in);
void app_prefs_vocab_get_career(app_vocab_career_t *out);

#define APP_IDIOM_DAILY_N 5
#define APP_POEM_DAILY_N  1

typedef struct {
    uint16_t yday;
    uint16_t total_known;
    uint16_t today_ok;
    uint16_t today_count;
    uint16_t indices[APP_IDIOM_DAILY_N];
    uint8_t done[APP_IDIOM_DAILY_N];
    uint32_t rng;
    uint16_t days_studied;
} app_idiom_progress_t;

typedef struct {
    uint16_t yday;
    uint16_t total_known;
    uint16_t today_ok;
    uint16_t today_count;
    uint16_t indices[APP_POEM_DAILY_N];
    uint8_t done[APP_POEM_DAILY_N];
    uint32_t rng;
    uint16_t days_studied;
} app_poem_progress_t;

void app_prefs_idiom_get_progress(app_idiom_progress_t *out);
void app_prefs_idiom_set_progress(const app_idiom_progress_t *in);
void app_prefs_poem_get_progress(app_poem_progress_t *out);
void app_prefs_poem_set_progress(const app_poem_progress_t *in);

/** Virtual pet — timestamps drive hunger/mood/growth over real time. */
#define APP_PET_MAGIC 0x50455434u /* PET4 */

#define APP_PET_FLAG_SICK        (1u << 0)
#define APP_PET_FLAG_LIGHTS_OFF  (1u << 1)
#define APP_PET_FLAG_ATTENTION   (1u << 2)
#define APP_PET_FLAG_AT_SCHOOL   (1u << 3)
#define APP_PET_FLAG_AT_WORK     (1u << 4)
#define APP_PET_FLAG_AUTO_SLEEP  (1u << 5)

#define APP_PET_MEAL_BREAKFAST   (1u << 0)
#define APP_PET_MEAL_LUNCH       (1u << 1)
#define APP_PET_MEAL_DINNER      (1u << 2)

typedef enum {
    APP_PET_STAGE_EGG = 0,
    APP_PET_STAGE_BABY,
    APP_PET_STAGE_CHILD,
    APP_PET_STAGE_TEEN,
    APP_PET_STAGE_ADULT,
} app_pet_stage_t;

typedef struct {
    uint32_t magic;
    uint32_t birth_epoch;
    uint32_t last_feed_epoch;   /* satiety / hunger */
    uint32_t last_play_epoch;   /* energy (recreation) */
    uint32_t last_clean_epoch;
    uint32_t last_fit_epoch;    /* stamina */
    uint32_t last_travel_epoch;
    uint32_t total_feed;
    uint32_t total_play;
    uint32_t total_clean;
    uint32_t total_fit;
    uint32_t total_travel;
    uint32_t flags;
    uint32_t last_medicine_epoch;
    uint32_t last_sleep_epoch;
    uint32_t attention_since_epoch;
    uint32_t sleep_start_epoch;
    /* PET4 life sim */
    int32_t money;
    uint8_t meal_day;           /* (mon<<5)|mday marker */
    uint8_t meal_mask;          /* APP_PET_MEAL_* eaten today */
    uint8_t reserved[2];
    uint32_t total_work;
    uint32_t last_duty_epoch;   /* school/work pay/drain tick */
} app_pet_state_t;

void app_prefs_pet_get(app_pet_state_t *out);
void app_prefs_pet_set(const app_pet_state_t *in);

/** Pet economy — warehouse, farm plots/pens, recipes (magic PETE). */
#define APP_PET_ECO_MAGIC   0x50455445u
#define APP_PET_WH_SLOTS    24
#define APP_PET_FARM_PLOTS  15  /* 3 rows x 5 cols */
#define APP_PET_FARM_PENS   2
#define APP_PET_RECIPE_BYTES 2

typedef struct {
    uint8_t id;
    uint8_t count;
    uint8_t quality; /* 0 normal, 1 silver, 2 gold (fish etc.) */
    uint8_t pad;
} app_pet_wh_slot_t;

typedef struct {
    uint8_t crop_seed;
    uint8_t stage;
    uint8_t watered;       /* 1 = watered today / ready to grow */
    uint8_t water_day;     /* day_key when last watered */
    uint32_t plant_epoch;
    uint32_t grow_accum;   /* seconds of watered growth applied */
} app_pet_plot_t;

typedef struct {
    uint8_t animal;
    uint8_t ready;
    uint32_t last_epoch;
} app_pet_pen_t;

typedef struct {
    uint32_t magic;
    app_pet_wh_slot_t slots[APP_PET_WH_SLOTS];
    uint8_t recipe_bits[APP_PET_RECIPE_BYTES];
    app_pet_plot_t plots[APP_PET_FARM_PLOTS];
    app_pet_pen_t pens[APP_PET_FARM_PENS];
    uint8_t river_sel;
    uint8_t unlocked_sauce;
    uint8_t reserved[6];
} app_pet_eco_t;

void app_prefs_pet_eco_get(app_pet_eco_t *out);
void app_prefs_pet_eco_set(const app_pet_eco_t *in);

/** Selected SoundFont basename under /sdcard/soundfonts (e.g. "GeneralUser.sf2"). Empty = first .sf2. */
#define APP_MIDI_SF2_NAME_MAX 64
void app_prefs_midi_get_sf2(char *out, size_t out_len);
void app_prefs_midi_set_sf2(const char *name);

/**
 * Home wallpaper path under SD (e.g. "/sdcard/wallpaper/cat.bin").
 * Empty string = use built-in default.
 */
#define APP_WALLPAPER_PATH_MAX 96
void app_prefs_wallpaper_get(char *out, size_t out_len);
void app_prefs_wallpaper_set(const char *path);
