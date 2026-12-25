#include "app_prefs.h"

#include <string.h>

#include "nvs.h"
#include "esp_err.h"

static const char *NVS_NS = "app";
static app_lang_t s_lang = APP_LANG_ZH;
static app_display_mode_t s_display = APP_DISPLAY_NORMAL;
static uint8_t s_theme;
static int s_tz_offset_min;
static app_txt_encoding_t s_txt_enc = APP_TXT_ENC_UTF8;
static bool s_idle_blank = true;
static uint16_t s_idle_sec = 60;
static uint16_t s_key_lock_sec = 0;
static uint8_t s_brightness = 80;
static app_vocab_level_t s_vocab_level = APP_VOCAB_PRIMARY;
static app_vocab_order_t s_vocab_order = APP_VOCAB_ORDER_SHUFFLE;
static app_vocab_accent_t s_vocab_accent = APP_VOCAB_ACCENT_US;
static uint8_t s_vocab_daily_tier = 1; /* default 20 words */
static char s_midi_sf2[APP_MIDI_SF2_NAME_MAX];
static char s_wallpaper[APP_WALLPAPER_PATH_MAX];

static const uint16_t s_vocab_daily_tiers[APP_VOCAB_DAILY_TIER_COUNT] = {
    10, 20, 50, 75, 100,
};

#define EBOOK_SLOT_MAX   8
#define EBOOK_NAME_MAX   40

typedef struct {
    char name[EBOOK_NAME_MAX];
    uint32_t offset;
} ebook_slot_t;

typedef struct {
    ebook_slot_t slots[EBOOK_SLOT_MAX];
} ebook_table_t;

static void prefs_save_u8(const char *key, uint8_t val)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, key, val);
    nvs_commit(h);
    nvs_close(h);
}

static void prefs_save_u16(const char *key, uint16_t val)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u16(h, key, val);
    nvs_commit(h);
    nvs_close(h);
}

static void prefs_save_i32(const char *key, int32_t val)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_i32(h, key, val);
    nvs_commit(h);
    nvs_close(h);
}

static bool ebook_table_load(const char *key, ebook_table_t *out)
{
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*out);
    esp_err_t err = nvs_get_blob(h, key, out, &len);
    nvs_close(h);
    return err == ESP_OK && len == sizeof(*out);
}

static void ebook_table_save(const char *key, const ebook_table_t *tbl)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, key, tbl, sizeof(*tbl));
    nvs_commit(h);
    nvs_close(h);
}

static int ebook_find_slot(ebook_table_t *tbl, const char *name)
{
    if (!name || !name[0]) {
        return -1;
    }
    for (int i = 0; i < EBOOK_SLOT_MAX; i++) {
        if (strncmp(tbl->slots[i].name, name, EBOOK_NAME_MAX) == 0) {
            return i;
        }
    }
    return -1;
}

static int ebook_alloc_slot(ebook_table_t *tbl, const char *name)
{
    int idx = ebook_find_slot(tbl, name);
    if (idx >= 0) {
        return idx;
    }
    for (int i = 0; i < EBOOK_SLOT_MAX; i++) {
        if (tbl->slots[i].name[0] == '\0') {
            return i;
        }
    }
    /* Full: overwrite oldest (slot 0). */
    return 0;
}

static void ebook_set_slot(ebook_table_t *tbl, const char *name, uint32_t offset)
{
    int idx = ebook_alloc_slot(tbl, name);
    memset(tbl->slots[idx].name, 0, EBOOK_NAME_MAX);
    strncpy(tbl->slots[idx].name, name, EBOOK_NAME_MAX - 1);
    tbl->slots[idx].offset = offset;
}

void app_prefs_init(void)
{
    app_prefs_load();
}

void app_prefs_load(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t val;
    if (nvs_get_u8(h, "lang", &val) == ESP_OK && val <= APP_LANG_EN) {
        s_lang = (app_lang_t)val;
    }
    if (nvs_get_u8(h, "display", &val) == ESP_OK && val <= APP_DISPLAY_COMPACT) {
        s_display = (app_display_mode_t)val;
    }
    if (nvs_get_u8(h, "theme", &val) == ESP_OK) {
        s_theme = val;
    }
    int32_t tz;
    if (nvs_get_i32(h, "tz_min", &tz) == ESP_OK) {
        s_tz_offset_min = (int)tz;
    }
    if (nvs_get_u8(h, "txt_enc", &val) == ESP_OK && val <= APP_TXT_ENC_GBK) {
        s_txt_enc = (app_txt_encoding_t)val;
    }
    if (nvs_get_u8(h, "idle_on", &val) == ESP_OK) {
        s_idle_blank = (val != 0);
    }
    uint16_t idle_sec;
    if (nvs_get_u16(h, "idle_sec", &idle_sec) == ESP_OK) {
        if (idle_sec < 5) {
            idle_sec = 5;
        }
        if (idle_sec > 600) {
            idle_sec = 600;
        }
        s_idle_sec = idle_sec;
    }
    uint16_t klock_sec;
    if (nvs_get_u16(h, "klock_sec", &klock_sec) == ESP_OK) {
        /* Allow 0 (off) or common presets up to 10 min. */
        if (klock_sec > 600) {
            klock_sec = 600;
        }
        s_key_lock_sec = klock_sec;
    }
    if (nvs_get_u8(h, "bl_bri", &val) == ESP_OK) {
        if (val < 1) {
            val = 1;
        }
        if (val > 100) {
            val = 100;
        }
        s_brightness = val;
    }
    if (nvs_get_u8(h, "vb_lvl", &val) == ESP_OK && val < APP_VOCAB_LEVEL_COUNT) {
        s_vocab_level = (app_vocab_level_t)val;
    }
    if (nvs_get_u8(h, "vb_ord", &val) == ESP_OK && val <= APP_VOCAB_ORDER_SEQ) {
        s_vocab_order = (app_vocab_order_t)val;
    }
    if (nvs_get_u8(h, "vb_acc", &val) == ESP_OK && val <= APP_VOCAB_ACCENT_US) {
        s_vocab_accent = (app_vocab_accent_t)val;
    }
    if (nvs_get_u8(h, "vb_dn", &val) == ESP_OK && val < APP_VOCAB_DAILY_TIER_COUNT) {
        s_vocab_daily_tier = val;
    }
    {
        size_t len = sizeof(s_midi_sf2);
        if (nvs_get_str(h, "midi_sf2", s_midi_sf2, &len) != ESP_OK) {
            s_midi_sf2[0] = '\0';
        }
        s_midi_sf2[APP_MIDI_SF2_NAME_MAX - 1] = '\0';
    }
    {
        size_t len = sizeof(s_wallpaper);
        if (nvs_get_str(h, "wall_path", s_wallpaper, &len) != ESP_OK) {
            s_wallpaper[0] = '\0';
        }
        s_wallpaper[APP_WALLPAPER_PATH_MAX - 1] = '\0';
    }
    nvs_close(h);
}

app_lang_t app_prefs_get_lang(void)
{
    return s_lang;
}

void app_prefs_set_lang(app_lang_t lang)
{
    if (lang > APP_LANG_EN) {
        return;
    }
    s_lang = lang;
    prefs_save_u8("lang", (uint8_t)lang);
}

app_display_mode_t app_prefs_get_display(void)
{
    return s_display;
}

void app_prefs_set_display(app_display_mode_t mode)
{
    if (mode > APP_DISPLAY_COMPACT) {
        return;
    }
    s_display = mode;
    prefs_save_u8("display", (uint8_t)mode);
}

uint8_t app_prefs_get_theme(void)
{
    return s_theme;
}

void app_prefs_set_theme(uint8_t theme)
{
    s_theme = theme;
    prefs_save_u8("theme", theme);
}

int app_prefs_get_tz_offset_min(void)
{
    return s_tz_offset_min;
}

void app_prefs_set_tz_offset_min(int minutes)
{
    s_tz_offset_min = minutes;
    prefs_save_i32("tz_min", (int32_t)minutes);
}

app_txt_encoding_t app_prefs_get_txt_encoding(void)
{
    return s_txt_enc;
}

void app_prefs_set_txt_encoding(app_txt_encoding_t enc)
{
    if (enc > APP_TXT_ENC_GBK) {
        return;
    }
    s_txt_enc = enc;
    prefs_save_u8("txt_enc", (uint8_t)enc);
}

bool app_prefs_get_idle_blank(void)
{
    return s_idle_blank;
}

void app_prefs_set_idle_blank(bool enabled)
{
    s_idle_blank = enabled;
    prefs_save_u8("idle_on", enabled ? 1 : 0);
}

uint16_t app_prefs_get_idle_sec(void)
{
    return s_idle_sec;
}

void app_prefs_set_idle_sec(uint16_t sec)
{
    if (sec < 5) {
        sec = 5;
    }
    if (sec > 600) {
        sec = 600;
    }
    s_idle_sec = sec;
    prefs_save_u16("idle_sec", sec);
}

uint16_t app_prefs_get_key_lock_sec(void)
{
    return s_key_lock_sec;
}

void app_prefs_set_key_lock_sec(uint16_t sec)
{
    if (sec > 600) {
        sec = 600;
    }
    s_key_lock_sec = sec;
    prefs_save_u16("klock_sec", sec);
}

uint8_t app_prefs_get_brightness(void)
{
    return s_brightness;
}

void app_prefs_set_brightness(uint8_t percent)
{
    if (percent < 1) {
        percent = 1;
    }
    if (percent > 100) {
        percent = 100;
    }
    s_brightness = percent;
    prefs_save_u8("bl_bri", percent);
}

uint32_t app_prefs_ebook_get_progress(const char *name)
{
    ebook_table_t tbl;
    if (!ebook_table_load("eb_prog", &tbl)) {
        return 0;
    }
    int idx = ebook_find_slot(&tbl, name);
    return idx >= 0 ? tbl.slots[idx].offset : 0;
}

void app_prefs_ebook_set_progress(const char *name, uint32_t offset)
{
    if (!name || !name[0]) {
        return;
    }
    ebook_table_t tbl;
    ebook_table_load("eb_prog", &tbl);
    ebook_set_slot(&tbl, name, offset);
    ebook_table_save("eb_prog", &tbl);
}

bool app_prefs_ebook_get_bookmark(const char *name, uint32_t *offset_out)
{
    ebook_table_t tbl;
    if (!ebook_table_load("eb_bm", &tbl)) {
        return false;
    }
    int idx = ebook_find_slot(&tbl, name);
    if (idx < 0) {
        return false;
    }
    if (offset_out) {
        *offset_out = tbl.slots[idx].offset;
    }
    return true;
}

void app_prefs_ebook_set_bookmark(const char *name, uint32_t offset)
{
    if (!name || !name[0]) {
        return;
    }
    ebook_table_t tbl;
    ebook_table_load("eb_bm", &tbl);
    ebook_set_slot(&tbl, name, offset);
    ebook_table_save("eb_bm", &tbl);
}

void app_prefs_ebook_clear_bookmark(const char *name)
{
    if (!name || !name[0]) {
        return;
    }
    ebook_table_t tbl;
    if (!ebook_table_load("eb_bm", &tbl)) {
        return;
    }
    int idx = ebook_find_slot(&tbl, name);
    if (idx < 0) {
        return;
    }
    memset(&tbl.slots[idx], 0, sizeof(tbl.slots[idx]));
    ebook_table_save("eb_bm", &tbl);
}

static const char *vocab_nvs_key(app_vocab_level_t level)
{
    switch (level) {
    case APP_VOCAB_PRIMARY: return "vb_pri";
    case APP_VOCAB_JUNIOR:  return "vb_jun";
    case APP_VOCAB_SENIOR:  return "vb_sen";
    case APP_VOCAB_CET4:    return "vb_c4";
    case APP_VOCAB_CET6:    return "vb_c6";
    default:                return "vb_pri";
    }
}

app_vocab_level_t app_prefs_vocab_get_level(void)
{
    return s_vocab_level;
}

void app_prefs_vocab_set_level(app_vocab_level_t level)
{
    if (level >= APP_VOCAB_LEVEL_COUNT) {
        return;
    }
    s_vocab_level = level;
    prefs_save_u8("vb_lvl", (uint8_t)level);
}

app_vocab_order_t app_prefs_vocab_get_order(void)
{
    return s_vocab_order;
}

void app_prefs_vocab_set_order(app_vocab_order_t order)
{
    if (order > APP_VOCAB_ORDER_SEQ) {
        return;
    }
    s_vocab_order = order;
    prefs_save_u8("vb_ord", (uint8_t)order);
}

app_vocab_accent_t app_prefs_vocab_get_accent(void)
{
    return s_vocab_accent;
}

void app_prefs_vocab_set_accent(app_vocab_accent_t accent)
{
    if (accent > APP_VOCAB_ACCENT_US) {
        return;
    }
    s_vocab_accent = accent;
    prefs_save_u8("vb_acc", (uint8_t)accent);
}

uint16_t app_prefs_vocab_daily_n_of_tier(uint8_t tier)
{
    if (tier >= APP_VOCAB_DAILY_TIER_COUNT) {
        tier = 1;
    }
    return s_vocab_daily_tiers[tier];
}

uint8_t app_prefs_vocab_get_daily_tier(void)
{
    return s_vocab_daily_tier;
}

void app_prefs_vocab_set_daily_tier(uint8_t tier)
{
    if (tier >= APP_VOCAB_DAILY_TIER_COUNT) {
        return;
    }
    s_vocab_daily_tier = tier;
    prefs_save_u8("vb_dn", tier);
}

uint16_t app_prefs_vocab_get_daily_n(void)
{
    return app_prefs_vocab_daily_n_of_tier(s_vocab_daily_tier);
}

void app_prefs_vocab_get_progress(app_vocab_level_t level, app_vocab_progress_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (level >= APP_VOCAB_LEVEL_COUNT) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(*out);
    esp_err_t err = nvs_get_blob(h, vocab_nvs_key(level), out, &len);
    nvs_close(h);
    if (err != ESP_OK) {
        memset(out, 0, sizeof(*out));
        return;
    }
    if (out->today_count > APP_VOCAB_DAILY_N_MAX) {
        out->today_count = APP_VOCAB_DAILY_N_MAX;
    }
}

void app_prefs_vocab_set_progress(app_vocab_level_t level, const app_vocab_progress_t *in)
{
    if (!in || level >= APP_VOCAB_LEVEL_COUNT) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, vocab_nvs_key(level), in, sizeof(*in));
    nvs_commit(h);
    nvs_close(h);
}

void app_prefs_vocab_get_career(app_vocab_career_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < APP_VOCAB_LEVEL_COUNT; i++) {
        app_vocab_progress_t p;
        app_prefs_vocab_get_progress((app_vocab_level_t)i, &p);
        out->known_by_level[i] = p.total_known;
        out->total_known += p.total_known;
        if (p.days_studied > out->days_studied) {
            out->days_studied = p.days_studied;
        }
    }
}

/* known: 菜鸟 <50, 入门 <150, 精通 <400, 宗师 <800, else 王者 */
static const uint16_t s_rank_need[APP_VOCAB_RANK_COUNT] = {
    0, 50, 150, 400, 800,
};

app_vocab_rank_t app_prefs_vocab_rank_of(uint16_t known)
{
    app_vocab_rank_t rank = APP_VOCAB_RANK_NOOB;
    for (int i = APP_VOCAB_RANK_COUNT - 1; i >= 0; i--) {
        if (known >= s_rank_need[i]) {
            rank = (app_vocab_rank_t)i;
            break;
        }
    }
    return rank;
}

uint16_t app_prefs_vocab_rank_threshold(app_vocab_rank_t rank)
{
    if (rank >= APP_VOCAB_RANK_COUNT) {
        return s_rank_need[APP_VOCAB_RANK_KING];
    }
    return s_rank_need[rank];
}

void app_prefs_idiom_get_progress(app_idiom_progress_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(*out);
    if (nvs_get_blob(h, "id_prog", out, &len) != ESP_OK) {
        memset(out, 0, sizeof(*out));
    }
    nvs_close(h);
    if (out->today_count > APP_IDIOM_DAILY_N) {
        out->today_count = APP_IDIOM_DAILY_N;
    }
}

void app_prefs_idiom_set_progress(const app_idiom_progress_t *in)
{
    if (!in) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, "id_prog", in, sizeof(*in));
    nvs_commit(h);
    nvs_close(h);
}

void app_prefs_poem_get_progress(app_poem_progress_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(*out);
    if (nvs_get_blob(h, "pm_prog", out, &len) != ESP_OK) {
        memset(out, 0, sizeof(*out));
    }
    nvs_close(h);
    if (out->today_count > APP_POEM_DAILY_N) {
        out->today_count = APP_POEM_DAILY_N;
    }
}

void app_prefs_poem_set_progress(const app_poem_progress_t *in)
{
    if (!in) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, "pm_prog", in, sizeof(*in));
    nvs_commit(h);
    nvs_close(h);
}

void app_prefs_pet_get(app_pet_state_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(*out);
    if (nvs_get_blob(h, "pet_st", out, &len) != ESP_OK || out->magic != APP_PET_MAGIC) {
        memset(out, 0, sizeof(*out));
    }
    nvs_close(h);
}

void app_prefs_pet_set(const app_pet_state_t *in)
{
    if (!in) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, "pet_st", in, sizeof(*in));
    nvs_commit(h);
    nvs_close(h);
}

/* Legacy 6-plot eco blob (before 3x5 farm). */
#define APP_PET_FARM_PLOTS_V1  6

typedef struct {
    uint32_t magic;
    app_pet_wh_slot_t slots[APP_PET_WH_SLOTS];
    uint8_t recipe_bits[APP_PET_RECIPE_BYTES];
    app_pet_plot_t plots[APP_PET_FARM_PLOTS_V1];
    app_pet_pen_t pens[APP_PET_FARM_PENS];
    uint8_t river_sel;
    uint8_t unlocked_sauce;
    uint8_t reserved[6];
} app_pet_eco_v1_t;

void app_prefs_pet_eco_get(app_pet_eco_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = 0;
    if (nvs_get_blob(h, "pet_eco", NULL, &len) != ESP_OK || len == 0) {
        nvs_close(h);
        return;
    }
    if (len == sizeof(*out)) {
        size_t n = sizeof(*out);
        if (nvs_get_blob(h, "pet_eco", out, &n) != ESP_OK || out->magic != APP_PET_ECO_MAGIC) {
            memset(out, 0, sizeof(*out));
        }
    } else if (len == sizeof(app_pet_eco_v1_t)) {
        app_pet_eco_v1_t old;
        memset(&old, 0, sizeof(old));
        size_t n = sizeof(old);
        if (nvs_get_blob(h, "pet_eco", &old, &n) == ESP_OK && old.magic == APP_PET_ECO_MAGIC) {
            out->magic = old.magic;
            memcpy(out->slots, old.slots, sizeof(out->slots));
            memcpy(out->recipe_bits, old.recipe_bits, sizeof(out->recipe_bits));
            memcpy(out->plots, old.plots, sizeof(old.plots));
            memcpy(out->pens, old.pens, sizeof(out->pens));
            out->river_sel = old.river_sel;
            out->unlocked_sauce = old.unlocked_sauce;
            memcpy(out->reserved, old.reserved, sizeof(out->reserved));
        }
    }
    nvs_close(h);
}

void app_prefs_pet_eco_set(const app_pet_eco_t *in)
{
    if (!in) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, "pet_eco", in, sizeof(*in));
    nvs_commit(h);
    nvs_close(h);
}

void app_prefs_midi_get_sf2(char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    strncpy(out, s_midi_sf2, out_len - 1);
    out[out_len - 1] = '\0';
}

void app_prefs_midi_set_sf2(const char *name)
{
    if (!name) {
        name = "";
    }
    strncpy(s_midi_sf2, name, APP_MIDI_SF2_NAME_MAX - 1);
    s_midi_sf2[APP_MIDI_SF2_NAME_MAX - 1] = '\0';

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_str(h, "midi_sf2", s_midi_sf2);
    nvs_commit(h);
    nvs_close(h);
}

void app_prefs_wallpaper_get(char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    strncpy(out, s_wallpaper, out_len - 1);
    out[out_len - 1] = '\0';
}

void app_prefs_wallpaper_set(const char *path)
{
    if (!path) {
        path = "";
    }
    strncpy(s_wallpaper, path, APP_WALLPAPER_PATH_MAX - 1);
    s_wallpaper[APP_WALLPAPER_PATH_MAX - 1] = '\0';

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_str(h, "wall_path", s_wallpaper);
    nvs_commit(h);
    nvs_close(h);
}
