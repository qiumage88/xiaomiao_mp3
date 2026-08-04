#include "settings_page.h"

#include "app_i18n.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "backlight.h"
#include "board_time.h"
#include "disp_idle.h"
#include "key_lock.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"
#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
#endif

#include <stdio.h>
#include <string.h>

/* Match menu_page list metrics. */
#define SET_ROW_H       18
#define SET_VISIBLE     5
#define SET_LIST_Y      20

typedef enum {
    SET_ITEM_LANGUAGE = 0,
    SET_ITEM_TIME,
    SET_ITEM_THEME,
    SET_ITEM_IDLE_BLANK,
    SET_ITEM_IDLE_TIME,
    SET_ITEM_BRIGHTNESS,
    SET_ITEM_KEY_LOCK,
    SET_ITEM_VOCAB,
    SET_ITEM_BLUETOOTH,
    SET_ITEM_COUNT,
} settings_item_t;

typedef enum {
    SET_MODE_LIST = 0,
    SET_MODE_DIALOG,
} settings_mode_t;

typedef enum {
    TIME_FIELD_YEAR = 0,
    TIME_FIELD_MONTH,
    TIME_FIELD_DAY,
    TIME_FIELD_HOUR,
    TIME_FIELD_MIN,
    TIME_FIELD_COUNT,
} time_field_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_list_rows[SET_VISIBLE];
static lv_obj_t *s_list_labels[SET_VISIBLE];
static lv_obj_t *s_hint;

static lv_obj_t *s_dlg;
static lv_obj_t *s_dlg_title;
static lv_obj_t *s_dlg_value;
static lv_obj_t *s_dlg_bar;
static lv_obj_t *s_dlg_hint;

static const lv_font_t *s_font;
static settings_item_t s_sel = SET_ITEM_LANGUAGE;
static uint32_t s_list_top;
static settings_mode_t s_mode = SET_MODE_LIST;
static time_field_t s_time_field = TIME_FIELD_YEAR;

static const uint16_t k_idle_presets_sec[] = {15, 30, 60, 120, 180, 300};
#define IDLE_PRESET_COUNT ((uint32_t)(sizeof(k_idle_presets_sec) / sizeof(k_idle_presets_sec[0])))

/** Auto key-lock: 0=off, then idle presets. */
static const uint16_t k_key_lock_presets_sec[] = {0, 15, 30, 60, 180, 300};
#define KEY_LOCK_PRESET_COUNT \
    ((uint32_t)(sizeof(k_key_lock_presets_sec) / sizeof(k_key_lock_presets_sec[0])))

static void format_key_lock_sec(uint16_t sec, char *buf, size_t len)
{
    if (sec == 0) {
        snprintf(buf, len, "%s", i18n_key_lock_off());
    } else if (sec >= 60 && (sec % 60) == 0) {
        snprintf(buf, len, "%umin", (unsigned)(sec / 60));
    } else {
        snprintf(buf, len, "%us", (unsigned)sec);
    }
}

static int days_in_month(int year, int mon0)
{
    static const int k_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int dim = k_days[mon0 < 0 ? 0 : (mon0 > 11 ? 11 : mon0)];
    if (mon0 == 1) {
        bool leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
        if (leap) {
            dim = 29;
        }
    }
    return dim;
}

static void clamp_tm_day(struct tm *t)
{
    int year = t->tm_year + 1900;
    int dim = days_in_month(year, t->tm_mon);
    if (t->tm_mday > dim) {
        t->tm_mday = dim;
    }
    if (t->tm_mday < 1) {
        t->tm_mday = 1;
    }
}

static const char *time_field_name(time_field_t field)
{
    switch (field) {
    case TIME_FIELD_YEAR:
        return i18n_time_year();
    case TIME_FIELD_MONTH:
        return i18n_time_month();
    case TIME_FIELD_DAY:
        return i18n_time_day();
    case TIME_FIELD_HOUR:
        return i18n_time_hour();
    case TIME_FIELD_MIN:
        return i18n_time_min();
    default:
        return "";
    }
}

static void format_datetime_edit(const struct tm *t, time_field_t field, char *buf, size_t len)
{
    char y[12], m[8], d[8], h[8], mi[8];
    snprintf(y, sizeof(y), field == TIME_FIELD_YEAR ? "[%04d]" : "%04d", t->tm_year + 1900);
    snprintf(m, sizeof(m), field == TIME_FIELD_MONTH ? "[%02d]" : "%02d", t->tm_mon + 1);
    snprintf(d, sizeof(d), field == TIME_FIELD_DAY ? "[%02d]" : "%02d", t->tm_mday);
    snprintf(h, sizeof(h), field == TIME_FIELD_HOUR ? "[%02d]" : "%02d", t->tm_hour);
    snprintf(mi, sizeof(mi), field == TIME_FIELD_MIN ? "[%02d]" : "%02d", t->tm_min);
    snprintf(buf, len, "%s-%s-%s\n%s:%s  %s", y, m, d, h, mi, time_field_name(field));
}

static void time_field_adjust(int dir)
{
    struct tm tm_now;
    if (!board_time_get_local(&tm_now)) {
        return;
    }

    switch (s_time_field) {
    case TIME_FIELD_YEAR: {
        int year = tm_now.tm_year + 1900 + (dir > 0 ? 1 : -1);
        if (year < 2000) {
            year = 2000;
        }
        if (year > 2099) {
            year = 2099;
        }
        tm_now.tm_year = year - 1900;
        clamp_tm_day(&tm_now);
        break;
    }
    case TIME_FIELD_MONTH: {
        int mon = tm_now.tm_mon + (dir > 0 ? 1 : -1);
        if (mon < 0) {
            mon = 11;
        }
        if (mon > 11) {
            mon = 0;
        }
        tm_now.tm_mon = mon;
        clamp_tm_day(&tm_now);
        break;
    }
    case TIME_FIELD_DAY: {
        int year = tm_now.tm_year + 1900;
        int dim = days_in_month(year, tm_now.tm_mon);
        int day = tm_now.tm_mday + (dir > 0 ? 1 : -1);
        if (day < 1) {
            day = dim;
        }
        if (day > dim) {
            day = 1;
        }
        tm_now.tm_mday = day;
        break;
    }
    case TIME_FIELD_HOUR: {
        int hour = tm_now.tm_hour + (dir > 0 ? 1 : -1);
        if (hour < 0) {
            hour = 23;
        }
        if (hour > 23) {
            hour = 0;
        }
        tm_now.tm_hour = hour;
        break;
    }
    case TIME_FIELD_MIN: {
        int min = tm_now.tm_min + (dir > 0 ? 1 : -1);
        if (min < 0) {
            min = 59;
        }
        if (min > 59) {
            min = 0;
        }
        tm_now.tm_min = min;
        tm_now.tm_sec = 0;
        break;
    }
    default:
        break;
    }

    board_time_set_local(&tm_now);
}

static uint32_t base_item_count(void)
{
    uint32_t n = 7; /* lang, time, theme, idle blank, idle time, brightness, key lock */
#if XIAOMIAO_FEATURE_VOCAB
    n += 1; /* vocab settings page */
#endif
    return n;
}

static uint32_t visible_item_count(void)
{
    uint32_t count = base_item_count();
#if XIAOMIAO_FEATURE_BT_AUDIO
    count += 1; /* bluetooth → dedicated page */
#endif
    if (count > SET_ITEM_COUNT) {
        count = SET_ITEM_COUNT;
    }
    return count;
}

/** Map list index → item enum (skips disabled feature slots). */
static settings_item_t index_to_item(uint32_t idx)
{
    uint32_t i = 0;
    for (settings_item_t it = SET_ITEM_LANGUAGE; it < SET_ITEM_COUNT; it++) {
#if !XIAOMIAO_FEATURE_VOCAB
        if (it == SET_ITEM_VOCAB) {
            continue;
        }
#endif
#if !XIAOMIAO_FEATURE_BT_AUDIO
        if (it == SET_ITEM_BLUETOOTH) {
            continue;
        }
#endif
        if (i == idx) {
            return it;
        }
        i++;
    }
    return SET_ITEM_LANGUAGE;
}

static uint32_t item_to_index(settings_item_t item)
{
    uint32_t i = 0;
    for (settings_item_t it = SET_ITEM_LANGUAGE; it < SET_ITEM_COUNT; it++) {
#if !XIAOMIAO_FEATURE_VOCAB
        if (it == SET_ITEM_VOCAB) {
            continue;
        }
#endif
#if !XIAOMIAO_FEATURE_BT_AUDIO
        if (it == SET_ITEM_BLUETOOTH) {
            continue;
        }
#endif
        if (it == item) {
            return i;
        }
        i++;
    }
    return 0;
}

static uint32_t idle_preset_index(uint16_t sec)
{
    uint32_t best = 0;
    uint16_t best_diff = 0xFFFF;
    for (uint32_t i = 0; i < IDLE_PRESET_COUNT; i++) {
        uint16_t d = (sec > k_idle_presets_sec[i])
            ? (uint16_t)(sec - k_idle_presets_sec[i])
            : (uint16_t)(k_idle_presets_sec[i] - sec);
        if (d < best_diff) {
            best_diff = d;
            best = i;
        }
    }
    return best;
}

static uint32_t key_lock_preset_index(uint16_t sec)
{
    uint32_t best = 0;
    uint16_t best_diff = 0xFFFF;
    for (uint32_t i = 0; i < KEY_LOCK_PRESET_COUNT; i++) {
        uint16_t d = (sec > k_key_lock_presets_sec[i])
            ? (uint16_t)(sec - k_key_lock_presets_sec[i])
            : (uint16_t)(k_key_lock_presets_sec[i] - sec);
        if (d < best_diff) {
            best_diff = d;
            best = i;
        }
    }
    return best;
}

static void item_text(settings_item_t item, char *buf, size_t len)
{
    struct tm tm_now;

    switch (item) {
    case SET_ITEM_LANGUAGE:
        snprintf(buf, len, "%s: %s", i18n_set_language(),
                 app_prefs_get_lang() == APP_LANG_EN ? "English" : "中文");
        break;
    case SET_ITEM_TIME:
        if (board_time_get_local(&tm_now)) {
            snprintf(buf, len, "%s: %02d-%02d %02d:%02d", i18n_set_time(),
                     tm_now.tm_mon + 1, tm_now.tm_mday, tm_now.tm_hour, tm_now.tm_min);
        } else {
            snprintf(buf, len, "%s: --", i18n_set_time());
        }
        break;
    case SET_ITEM_THEME:
        snprintf(buf, len, "%s: %s", i18n_set_theme(),
                 ui_theme_name(ui_theme_current_id()));
        break;
    case SET_ITEM_IDLE_BLANK:
        snprintf(buf, len, "%s: %s", i18n_set_idle_blank(),
                 app_prefs_get_idle_blank() ? i18n_on() : i18n_off());
        break;
    case SET_ITEM_IDLE_TIME:
        snprintf(buf, len, "%s: %us", i18n_set_idle_time(),
                 (unsigned)app_prefs_get_idle_sec());
        break;
    case SET_ITEM_BRIGHTNESS:
        snprintf(buf, len, "%s: %u%%", i18n_set_brightness(),
                 (unsigned)app_prefs_get_brightness());
        break;
    case SET_ITEM_KEY_LOCK: {
        char val[16];
        format_key_lock_sec(app_prefs_get_key_lock_sec(), val, sizeof(val));
        snprintf(buf, len, "%s: %s", i18n_set_key_lock(), val);
        break;
    }
#if XIAOMIAO_FEATURE_VOCAB
    case SET_ITEM_VOCAB:
        snprintf(buf, len, "%s", i18n_set_vocab());
        break;
#endif
#if XIAOMIAO_FEATURE_BT_AUDIO
    case SET_ITEM_BLUETOOTH:
        if (audio_sink_bt_enabled() && bt_a2dp_is_connected()) {
            const char *name = bt_a2dp_connected_name();
            snprintf(buf, len, "%s: %s", i18n_set_bluetooth(),
                     name && name[0] ? name : i18n_on());
        } else if (audio_sink_bt_enabled()) {
            snprintf(buf, len, "%s: %s", i18n_set_bluetooth(), i18n_on());
        } else {
            snprintf(buf, len, "%s: %s", i18n_set_bluetooth(), i18n_off());
        }
        break;
#endif
    default:
        buf[0] = '\0';
        break;
    }
}

static bool item_opens_dialog(settings_item_t item)
{
    switch (item) {
    case SET_ITEM_LANGUAGE:
    case SET_ITEM_TIME:
    case SET_ITEM_THEME:
    case SET_ITEM_IDLE_BLANK:
    case SET_ITEM_IDLE_TIME:
    case SET_ITEM_BRIGHTNESS:
    case SET_ITEM_KEY_LOCK:
        return true;
    default:
        return false;
    }
}

static void refresh_header_pos(void)
{
    char buf[16];
    uint32_t total = visible_item_count();
    if (total == 0) {
        lv_label_set_text(s_hdr_pos, "0/0");
        return;
    }
    snprintf(buf, sizeof(buf), "%lu/%lu",
             (unsigned long)(item_to_index(s_sel) + 1),
             (unsigned long)total);
    lv_label_set_text(s_hdr_pos, buf);
}

static void list_refresh(void)
{
    const ui_theme_t *th = ui_theme_get();
    uint32_t total = visible_item_count();

    lv_label_set_text(s_hdr_title, i18n_settings_title());
    refresh_header_pos();

    for (uint32_t r = 0; r < SET_VISIBLE; r++) {
        lv_obj_t *row = s_list_rows[r];
        if (!row) {
            continue;
        }
        uint32_t idx = s_list_top + r;
        if (idx >= total) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        settings_item_t item = index_to_item(idx);
        char text[64];
        item_text(item, text, sizeof(text));
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_list_labels[r], text);
        if (item == s_sel && s_mode == SET_MODE_LIST) {
            lv_obj_add_state(row, LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(row, ui_color(th->panel_lite), 0);
            lv_label_set_long_mode(s_list_labels[r], LV_LABEL_LONG_SCROLL_CIRCULAR);
        } else {
            lv_obj_clear_state(row, LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(row, ui_color(th->panel), 0);
            lv_label_set_long_mode(s_list_labels[r], LV_LABEL_LONG_DOT);
        }
    }
}

static void ensure_visible(settings_item_t item)
{
    uint32_t total = visible_item_count();
    uint32_t idx = item_to_index(item);
    if (idx >= total) {
        return;
    }
    if (idx < s_list_top) {
        s_list_top = idx;
    } else if (idx >= s_list_top + SET_VISIBLE) {
        s_list_top = idx - SET_VISIBLE + 1;
    }
    list_refresh();
}

static void dialog_refresh(void)
{
    char title[40];
    char value[48];
    struct tm tm_now;
    bool show_bar = false;
    int bar_val = 0;

    switch (s_sel) {
    case SET_ITEM_LANGUAGE:
        snprintf(title, sizeof(title), "%s", i18n_set_language());
        snprintf(value, sizeof(value), "%s",
                 app_prefs_get_lang() == APP_LANG_EN ? "English" : "中文");
        break;
    case SET_ITEM_TIME:
        snprintf(title, sizeof(title), "%s", i18n_set_time());
        if (board_time_get_local(&tm_now)) {
            format_datetime_edit(&tm_now, s_time_field, value, sizeof(value));
        } else {
            snprintf(value, sizeof(value), "--");
        }
        break;
    case SET_ITEM_THEME:
        snprintf(title, sizeof(title), "%s", i18n_set_theme());
        snprintf(value, sizeof(value), "%s", ui_theme_name(ui_theme_current_id()));
        break;
    case SET_ITEM_IDLE_BLANK:
        snprintf(title, sizeof(title), "%s", i18n_set_idle_blank());
        snprintf(value, sizeof(value), "%s",
                 app_prefs_get_idle_blank() ? i18n_on() : i18n_off());
        break;
    case SET_ITEM_IDLE_TIME:
        snprintf(title, sizeof(title), "%s", i18n_set_idle_time());
        snprintf(value, sizeof(value), "%u s", (unsigned)app_prefs_get_idle_sec());
        show_bar = true;
        bar_val = (int)((idle_preset_index(app_prefs_get_idle_sec()) * 100) / (IDLE_PRESET_COUNT - 1));
        break;
    case SET_ITEM_BRIGHTNESS:
        snprintf(title, sizeof(title), "%s", i18n_set_brightness());
        snprintf(value, sizeof(value), "%u%%", (unsigned)app_prefs_get_brightness());
        show_bar = true;
        bar_val = (int)app_prefs_get_brightness();
        break;
    case SET_ITEM_KEY_LOCK:
        snprintf(title, sizeof(title), "%s", i18n_set_key_lock());
        format_key_lock_sec(app_prefs_get_key_lock_sec(), value, sizeof(value));
        show_bar = true;
        bar_val = (int)((key_lock_preset_index(app_prefs_get_key_lock_sec()) * 100)
                        / (KEY_LOCK_PRESET_COUNT - 1));
        break;
    default:
        title[0] = '\0';
        value[0] = '\0';
        break;
    }

    lv_label_set_text(s_dlg_title, title);
    lv_label_set_text(s_dlg_value, value);
    if (s_sel == SET_ITEM_TIME) {
        lv_label_set_text(s_dlg_hint, i18n_dlg_time_hint());
        lv_obj_align(s_dlg_value, LV_ALIGN_TOP_MID, 0, 14);
    } else {
        lv_label_set_text(s_dlg_hint, i18n_dlg_hint());
        lv_obj_align(s_dlg_value, LV_ALIGN_TOP_MID, 0, 18);
    }
    if (show_bar) {
        lv_obj_clear_flag(s_dlg_bar, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_dlg_bar, bar_val, LV_ANIM_OFF);
    } else {
        lv_obj_add_flag(s_dlg_bar, LV_OBJ_FLAG_HIDDEN);
    }
}

static void dialog_open(void)
{
    s_mode = SET_MODE_DIALOG;
    if (s_sel == SET_ITEM_TIME) {
        s_time_field = TIME_FIELD_YEAR;
    }
    lv_obj_clear_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    if (s_hint) {
        lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    dialog_refresh();
    list_refresh();
}

static void dialog_close(void)
{
    s_mode = SET_MODE_LIST;
    lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    if (s_hint) {
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    list_refresh();
}

static void apply_idle_blank(bool on)
{
    app_prefs_set_idle_blank(on);
    disp_idle_set_auto_blank(on);
}

static void apply_idle_sec(uint16_t sec)
{
    app_prefs_set_idle_sec(sec);
    disp_idle_set_timeout_ms((uint32_t)sec * 1000u);
}

static void apply_brightness(uint8_t percent)
{
    app_prefs_set_brightness(percent);
    backlight_set_brightness(percent);
}

static void dialog_adjust(int dir)
{
    switch (s_sel) {
    case SET_ITEM_LANGUAGE:
        app_prefs_set_lang(app_prefs_get_lang() == APP_LANG_ZH ? APP_LANG_EN : APP_LANG_ZH);
        break;
    case SET_ITEM_TIME:
        time_field_adjust(dir);
        break;
    case SET_ITEM_THEME: {
        int next = (int)ui_theme_current_id() + (dir > 0 ? 1 : -1);
        if (next < 0) {
            next = UI_THEME_COUNT - 1;
        }
        next %= UI_THEME_COUNT;
        ui_theme_set_id((ui_theme_id_t)next);
        break;
    }
    case SET_ITEM_IDLE_BLANK:
        apply_idle_blank(!app_prefs_get_idle_blank());
        break;
    case SET_ITEM_IDLE_TIME: {
        uint32_t idx = idle_preset_index(app_prefs_get_idle_sec());
        if (dir > 0 && idx + 1 < IDLE_PRESET_COUNT) {
            idx++;
        } else if (dir < 0 && idx > 0) {
            idx--;
        }
        apply_idle_sec(k_idle_presets_sec[idx]);
        break;
    }
    case SET_ITEM_BRIGHTNESS: {
        int bri = (int)app_prefs_get_brightness() + (dir > 0 ? 5 : -5);
        if (bri < 5) {
            bri = 5;
        }
        if (bri > 100) {
            bri = 100;
        }
        apply_brightness((uint8_t)bri);
        break;
    }
    case SET_ITEM_KEY_LOCK: {
        uint32_t idx = key_lock_preset_index(app_prefs_get_key_lock_sec());
        if (dir > 0 && idx + 1 < KEY_LOCK_PRESET_COUNT) {
            idx++;
        } else if (dir < 0 && idx > 0) {
            idx--;
        }
        app_prefs_set_key_lock_sec(k_key_lock_presets_sec[idx]);
        key_lock_set_timeout_sec(k_key_lock_presets_sec[idx]);
        break;
    }
    default:
        break;
    }
    dialog_refresh();
}

static void activate_selection(void)
{
#if XIAOMIAO_FEATURE_VOCAB
    if (s_sel == SET_ITEM_VOCAB) {
        page_request_switch(PAGE_VOCAB_SETTINGS);
        return;
    }
#endif
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (s_sel == SET_ITEM_BLUETOOTH) {
        page_request_switch(PAGE_BLUETOOTH);
        return;
    }
#endif

    if (item_opens_dialog(s_sel)) {
        dialog_open();
        return;
    }
    list_refresh();
}

static lv_obj_t *create_settings_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_hdr_title = lv_label_create(scr);
    lv_label_set_text(s_hdr_title, i18n_settings_title());
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t r = 0; r < SET_VISIBLE; r++) {
        lv_coord_t y = SET_LIST_Y + (lv_coord_t)(r * SET_ROW_H);
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 10, SET_ROW_H - 2);
        lv_obj_set_pos(row, 5, y);
        lv_obj_set_style_bg_color(row, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(row, ui_color(th->accent), LV_STATE_CHECKED);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_border_width(row, 2, LV_STATE_CHECKED);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_LEFT, LV_STATE_CHECKED);
        lv_obj_set_style_radius(row, 3, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *lbl = lv_label_create(row);
        lv_obj_set_width(lbl, sw - 24);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(lbl, s_font, 0);
        lv_obj_set_style_text_color(lbl, ui_color(th->text), 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 4, 0);
        s_list_rows[r] = row;
        s_list_labels[r] = lbl;
    }

    s_hint = lv_label_create(scr);
    lv_label_set_text(s_hint, i18n_nav_hint());
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    /* Modal dialog overlay — tall enough for date+time two-line value. */
    s_dlg = lv_obj_create(scr);
    lv_obj_set_size(s_dlg, sw - 16, 86);
    lv_obj_align(s_dlg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(s_dlg, ui_color(th->panel), 0);
    lv_obj_set_style_border_color(s_dlg, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_dlg, 2, 0);
    lv_obj_set_style_radius(s_dlg, 4, 0);
    lv_obj_set_style_pad_all(s_dlg, 6, 0);
    lv_obj_clear_flag(s_dlg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);

    s_dlg_title = lv_label_create(s_dlg);
    lv_obj_set_style_text_font(s_dlg_title, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_title, ui_color(th->accent), 0);
    lv_obj_align(s_dlg_title, LV_ALIGN_TOP_MID, 0, 0);

    s_dlg_value = lv_label_create(s_dlg);
    lv_obj_set_style_text_font(s_dlg_value, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_value, ui_color(th->text), 0);
    lv_obj_set_style_text_align(s_dlg_value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_dlg_value, LV_ALIGN_TOP_MID, 0, 18);

    s_dlg_bar = lv_bar_create(s_dlg);
    lv_obj_set_size(s_dlg_bar, sw - 40, 8);
    lv_obj_align(s_dlg_bar, LV_ALIGN_TOP_MID, 0, 42);
    lv_bar_set_range(s_dlg_bar, 0, 100);
    lv_obj_set_style_bg_color(s_dlg_bar, ui_color(th->panel_lite), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_dlg_bar, ui_color(th->accent), LV_PART_INDICATOR);

    s_dlg_hint = lv_label_create(s_dlg);
    lv_label_set_text(s_dlg_hint, i18n_dlg_hint());
    lv_obj_set_style_text_font(s_dlg_hint, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_dlg_hint, LV_ALIGN_BOTTOM_MID, 0, 0);

    list_refresh();
    return scr;
}

void settings_page_build(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    s_mode = SET_MODE_LIST;
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_hdr_title = NULL;
    s_hdr_pos = NULL;
    s_hint = NULL;
    s_dlg = NULL;
    s_dlg_title = NULL;
    s_dlg_value = NULL;
    s_dlg_bar = NULL;
    s_dlg_hint = NULL;
    for (int i = 0; i < SET_VISIBLE; i++) {
        s_list_rows[i] = NULL;
        s_list_labels[i] = NULL;
    }
    lv_obj_del_async(old);
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    if (!s_font) {
#if LV_FONT_SIMSUN_12_CJK
        s_font = &lv_font_simsun_12_cjk;
#else
        s_font = &lv_font_montserrat_12;
#endif
    }
    s_scr = create_settings_screen();
}

static void settings_page_enter(void)
{
    ensure_ui();
    s_mode = SET_MODE_LIST;
    if (s_dlg) {
        lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_hint) {
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    lv_scr_load(s_scr);
    s_list_top = 0;
    ensure_visible(s_sel);
    lv_refr_now(lv_disp_get_default());
}

static void settings_page_update(void)
{
    if (!s_scr) {
        return;
    }
    if (s_mode == SET_MODE_DIALOG) {
        if (s_sel == SET_ITEM_TIME) {
            dialog_refresh();
        }
        return;
    }
    list_refresh();
}

void settings_page_on_key(uint32_t key)
{
    if (s_mode == SET_MODE_DIALOG) {
        switch (key) {
        case LV_KEY_LEFT:
            if (s_sel == SET_ITEM_TIME) {
                s_time_field = (time_field_t)((s_time_field + TIME_FIELD_COUNT - 1) % TIME_FIELD_COUNT);
                dialog_refresh();
            } else {
                dialog_adjust(-1);
            }
            break;
        case LV_KEY_RIGHT:
            if (s_sel == SET_ITEM_TIME) {
                s_time_field = (time_field_t)((s_time_field + 1) % TIME_FIELD_COUNT);
                dialog_refresh();
            } else {
                dialog_adjust(1);
            }
            break;
        case LV_KEY_UP:
            dialog_adjust(1);
            break;
        case LV_KEY_DOWN:
            dialog_adjust(-1);
            break;
        case LV_KEY_ENTER:
        case LV_KEY_ESC:
            dialog_close();
            break;
        default:
            break;
        }
        return;
    }

    uint32_t total = visible_item_count();
    if (total == 0) {
        return;
    }

    switch (key) {
    case LV_KEY_UP: {
        uint32_t idx = item_to_index(s_sel);
        if (idx > 0) {
            s_sel = index_to_item(idx - 1);
            ensure_visible(s_sel);
        }
        break;
    }
    case LV_KEY_DOWN: {
        uint32_t idx = item_to_index(s_sel);
        if (idx + 1 < total) {
            s_sel = index_to_item(idx + 1);
            ensure_visible(s_sel);
        }
        break;
    }
    case LV_KEY_ENTER:
        activate_selection();
        break;
    case LV_KEY_ESC:
        page_back();
        break;
    default:
        break;
    }
}

static void settings_page_exit(void)
{
    destroy_ui();
}

const page_interface_t page_settings_interface = {
    .id = PAGE_SETTINGS,
    .init = settings_page_enter,
    .update = settings_page_update,
    .exit = settings_page_exit,
};
