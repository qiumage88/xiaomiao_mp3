/**
 * @file vocab_settings_page.c
 * @brief Vocab settings — level, order, daily quota, career stats.
 */
#include "vocab_settings_page.h"

#include "app_i18n.h"
#include "app_prefs.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"
#include "xiaomiao_features.h"

#include <stdio.h>
#include <string.h>

#if XIAOMIAO_FEATURE_VOCAB

#define VS_ROW_H     18
#define VS_VISIBLE   5
#define VS_LIST_Y    20

typedef enum {
    VS_ITEM_LEVEL = 0,
    VS_ITEM_ORDER,
    VS_ITEM_DAILY,
    VS_ITEM_ACCENT,
    VS_ITEM_RANK,
    VS_ITEM_CAREER_TOTAL,
    VS_ITEM_CAREER_DAYS,
    VS_ITEM_COUNT,
} vs_item_t;

typedef enum {
    VS_MODE_LIST = 0,
    VS_MODE_DIALOG,
} vs_mode_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_list_rows[VS_VISIBLE];
static lv_obj_t *s_list_labels[VS_VISIBLE];
static lv_obj_t *s_hint;
static lv_obj_t *s_dlg;
static lv_obj_t *s_dlg_title;
static lv_obj_t *s_dlg_value;
static lv_obj_t *s_dlg_hint;
static const lv_font_t *s_font;
static vs_item_t s_sel = VS_ITEM_LEVEL;
static uint32_t s_list_top;
static vs_mode_t s_mode = VS_MODE_LIST;

static const char *level_name(app_vocab_level_t lv)
{
    switch (lv) {
    case APP_VOCAB_PRIMARY: return i18n_vocab_lv_primary();
    case APP_VOCAB_JUNIOR:  return i18n_vocab_lv_junior();
    case APP_VOCAB_SENIOR:  return i18n_vocab_lv_senior();
    case APP_VOCAB_CET4:    return i18n_vocab_lv_cet4();
    case APP_VOCAB_CET6:    return i18n_vocab_lv_cet6();
    default:                return i18n_vocab_lv_primary();
    }
}

static void ensure_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
}

static void item_text(vs_item_t item, char *buf, size_t len)
{
    app_vocab_career_t career;
    app_vocab_level_t lv = app_prefs_vocab_get_level();

    switch (item) {
    case VS_ITEM_LEVEL:
        snprintf(buf, len, "%s: %s", i18n_vocab_set_level(), level_name(lv));
        break;
    case VS_ITEM_ORDER:
        snprintf(buf, len, "%s: %s", i18n_vocab_set_order(),
                 app_prefs_vocab_get_order() == APP_VOCAB_ORDER_SEQ
                     ? i18n_vocab_order_seq()
                     : i18n_vocab_order_shuf());
        break;
    case VS_ITEM_DAILY:
        snprintf(buf, len, "%s: %u", i18n_vocab_set_daily(),
                 (unsigned)app_prefs_vocab_get_daily_n());
        break;
    case VS_ITEM_ACCENT:
        snprintf(buf, len, "%s: %s", i18n_vocab_set_accent(),
                 app_prefs_vocab_get_accent() == APP_VOCAB_ACCENT_US
                     ? i18n_vocab_accent_us()
                     : i18n_vocab_accent_uk());
        break;
    case VS_ITEM_RANK: {
        app_prefs_vocab_get_career(&career);
        uint16_t known = career.known_by_level[lv];
        snprintf(buf, len, "%s: %s(%u)", level_name(lv),
                 i18n_vocab_rank_name((uint8_t)app_prefs_vocab_rank_of(known)),
                 (unsigned)known);
        break;
    }
    case VS_ITEM_CAREER_TOTAL:
        app_prefs_vocab_get_career(&career);
        snprintf(buf, len, "%s: %lu", i18n_vocab_career_total(),
                 (unsigned long)career.total_known);
        break;
    case VS_ITEM_CAREER_DAYS:
        app_prefs_vocab_get_career(&career);
        snprintf(buf, len, "%s: %u", i18n_vocab_career_days(),
                 (unsigned)career.days_studied);
        break;
    default:
        buf[0] = '\0';
        break;
    }
}

static bool item_opens_dialog(vs_item_t item)
{
    return item == VS_ITEM_LEVEL || item == VS_ITEM_ORDER || item == VS_ITEM_DAILY ||
           item == VS_ITEM_ACCENT;
}

static void list_refresh(void)
{
    if (!s_scr) {
        return;
    }
    const ui_theme_t *th = ui_theme_get();
    char pos[16];
    snprintf(pos, sizeof(pos), "%u/%u", (unsigned)(s_sel + 1), (unsigned)VS_ITEM_COUNT);
    lv_label_set_text(s_hdr_title, i18n_vocab_set_title());
    lv_label_set_text(s_hdr_pos, pos);

    for (uint32_t r = 0; r < VS_VISIBLE; r++) {
        lv_obj_t *row = s_list_rows[r];
        uint32_t idx = s_list_top + r;
        if (idx >= VS_ITEM_COUNT) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        vs_item_t item = (vs_item_t)idx;
        char text[72];
        item_text(item, text, sizeof(text));
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_list_labels[r], text);
        if (item == s_sel && s_mode == VS_MODE_LIST) {
            lv_obj_add_state(row, LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(row, ui_color(th->panel_lite), 0);
            lv_label_set_long_mode(s_list_labels[r], LV_LABEL_LONG_SCROLL_CIRCULAR);
        } else {
            lv_obj_clear_state(row, LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(row, ui_color(th->panel), 0);
            lv_label_set_long_mode(s_list_labels[r], LV_LABEL_LONG_DOT);
        }
    }
    if (s_hint) {
        lv_label_set_text(s_hint, i18n_nav_hint());
    }
}

static void ensure_visible(void)
{
    uint32_t idx = (uint32_t)s_sel;
    if (idx < s_list_top) {
        s_list_top = idx;
    } else if (idx >= s_list_top + VS_VISIBLE) {
        s_list_top = idx - VS_VISIBLE + 1;
    }
    list_refresh();
}

static void dialog_refresh(void)
{
    char title[40];
    char value[48];
    if (s_sel == VS_ITEM_LEVEL) {
        snprintf(title, sizeof(title), "%s", i18n_vocab_set_level());
        snprintf(value, sizeof(value), "%s", level_name(app_prefs_vocab_get_level()));
    } else if (s_sel == VS_ITEM_ORDER) {
        snprintf(title, sizeof(title), "%s", i18n_vocab_set_order());
        snprintf(value, sizeof(value), "%s",
                 app_prefs_vocab_get_order() == APP_VOCAB_ORDER_SEQ
                     ? i18n_vocab_order_seq()
                     : i18n_vocab_order_shuf());
    } else if (s_sel == VS_ITEM_DAILY) {
        snprintf(title, sizeof(title), "%s", i18n_vocab_set_daily());
        snprintf(value, sizeof(value), "%u", (unsigned)app_prefs_vocab_get_daily_n());
    } else if (s_sel == VS_ITEM_ACCENT) {
        snprintf(title, sizeof(title), "%s", i18n_vocab_set_accent());
        snprintf(value, sizeof(value), "%s",
                 app_prefs_vocab_get_accent() == APP_VOCAB_ACCENT_US
                     ? i18n_vocab_accent_us()
                     : i18n_vocab_accent_uk());
    } else {
        title[0] = '\0';
        value[0] = '\0';
    }
    lv_label_set_text(s_dlg_title, title);
    lv_label_set_text(s_dlg_value, value);
}

static void dialog_open(void)
{
    s_mode = VS_MODE_DIALOG;
    lv_obj_clear_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    if (s_hint) {
        lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    dialog_refresh();
    list_refresh();
}

static void dialog_close(void)
{
    s_mode = VS_MODE_LIST;
    lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    if (s_hint) {
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    list_refresh();
}

static void dialog_adjust(int dir)
{
    if (s_sel == VS_ITEM_LEVEL) {
        int next = (int)app_prefs_vocab_get_level() + (dir > 0 ? 1 : -1);
        if (next < 0) {
            next = APP_VOCAB_LEVEL_COUNT - 1;
        }
        next %= APP_VOCAB_LEVEL_COUNT;
        app_prefs_vocab_set_level((app_vocab_level_t)next);
    } else if (s_sel == VS_ITEM_ORDER) {
        app_vocab_order_t cur = app_prefs_vocab_get_order();
        app_prefs_vocab_set_order(cur == APP_VOCAB_ORDER_SHUFFLE ? APP_VOCAB_ORDER_SEQ
                                                                : APP_VOCAB_ORDER_SHUFFLE);
    } else if (s_sel == VS_ITEM_DAILY) {
        int next = (int)app_prefs_vocab_get_daily_tier() + (dir > 0 ? 1 : -1);
        if (next < 0) {
            next = APP_VOCAB_DAILY_TIER_COUNT - 1;
        }
        next %= APP_VOCAB_DAILY_TIER_COUNT;
        app_prefs_vocab_set_daily_tier((uint8_t)next);
    } else if (s_sel == VS_ITEM_ACCENT) {
        app_vocab_accent_t cur = app_prefs_vocab_get_accent();
        app_prefs_vocab_set_accent(cur == APP_VOCAB_ACCENT_UK ? APP_VOCAB_ACCENT_US
                                                             : APP_VOCAB_ACCENT_UK);
    }
    dialog_refresh();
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
    s_dlg_hint = NULL;
    memset(s_list_rows, 0, sizeof(s_list_rows));
    memset(s_list_labels, 0, sizeof(s_list_labels));
    lv_obj_del_async(old);
}

static lv_obj_t *create_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_hdr_title = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 4, 2);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -4, 2);

    for (uint32_t i = 0; i < VS_VISIBLE; i++) {
        s_list_rows[i] = lv_obj_create(scr);
        lv_obj_set_size(s_list_rows[i], sw - 8, VS_ROW_H - 2);
        lv_obj_set_style_radius(s_list_rows[i], 2, 0);
        lv_obj_set_style_border_width(s_list_rows[i], 0, 0);
        lv_obj_set_style_border_side(s_list_rows[i], LV_BORDER_SIDE_LEFT, LV_STATE_CHECKED);
        lv_obj_set_style_border_width(s_list_rows[i], 2, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(s_list_rows[i], ui_color(th->accent), LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(s_list_rows[i], ui_color(th->panel), 0);
        lv_obj_set_style_bg_opa(s_list_rows[i], LV_OPA_COVER, 0);
        lv_obj_set_style_pad_left(s_list_rows[i], 4, 0);
        lv_obj_set_style_pad_right(s_list_rows[i], 2, 0);
        lv_obj_clear_flag(s_list_rows[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_list_rows[i], LV_ALIGN_TOP_LEFT, 4,
                     (lv_coord_t)(VS_LIST_Y + (lv_coord_t)i * VS_ROW_H));
        s_list_labels[i] = lv_label_create(s_list_rows[i]);
        lv_obj_set_style_text_font(s_list_labels[i], s_font, 0);
        lv_obj_set_style_text_color(s_list_labels[i], ui_color(th->text), 0);
        lv_obj_set_width(s_list_labels[i], sw - 20);
        lv_label_set_long_mode(s_list_labels[i], LV_LABEL_LONG_DOT);
        lv_obj_align(s_list_labels[i], LV_ALIGN_LEFT_MID, 0, 0);
    }

    s_hint = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_hint, sw - 4);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -2);

    s_dlg = lv_obj_create(scr);
    lv_obj_set_size(s_dlg, sw - 16, 78);
    lv_obj_set_style_radius(s_dlg, 4, 0);
    lv_obj_set_style_border_width(s_dlg, 1, 0);
    lv_obj_set_style_border_color(s_dlg, ui_color(th->accent), 0);
    lv_obj_set_style_bg_color(s_dlg, ui_color(th->panel), 0);
    lv_obj_set_style_bg_opa(s_dlg, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_dlg, 6, 0);
    lv_obj_clear_flag(s_dlg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(s_dlg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);

    s_dlg_title = lv_label_create(s_dlg);
    lv_obj_set_style_text_font(s_dlg_title, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_title, ui_color(th->accent), 0);
    lv_obj_align(s_dlg_title, LV_ALIGN_TOP_MID, 0, 2);

    s_dlg_value = lv_label_create(s_dlg);
    lv_obj_set_style_text_font(s_dlg_value, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_value, ui_color(th->text), 0);
    lv_obj_set_width(s_dlg_value, sw - 36);
    lv_label_set_long_mode(s_dlg_value, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_align(s_dlg_value, LV_ALIGN_CENTER, 0, 4);

    s_dlg_hint = lv_label_create(s_dlg);
    lv_obj_set_style_text_font(s_dlg_hint, s_font, 0);
    lv_obj_set_style_text_color(s_dlg_hint, ui_color(th->text_dim), 0);
    lv_label_set_text(s_dlg_hint, i18n_dlg_hint());
    lv_obj_align(s_dlg_hint, LV_ALIGN_BOTTOM_MID, 0, -2);

    return scr;
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    ensure_font();
    s_scr = create_screen();
}

static void vocab_settings_enter(void)
{
    ensure_ui();
    s_mode = VS_MODE_LIST;
    s_sel = VS_ITEM_LEVEL;
    s_list_top = 0;
    if (s_dlg) {
        lv_obj_add_flag(s_dlg, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_hint) {
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    list_refresh();
    lv_scr_load(s_scr);
}

static void vocab_settings_update(void) {}

static void vocab_settings_exit(void)
{
    destroy_ui();
}

void vocab_settings_page_on_key(uint32_t key)
{
    if (!s_scr) {
        return;
    }
    if (s_mode == VS_MODE_DIALOG) {
        if (key == LV_KEY_LEFT) {
            dialog_adjust(-1);
        } else if (key == LV_KEY_RIGHT) {
            dialog_adjust(1);
        } else if (key == LV_KEY_ENTER || key == LV_KEY_ESC) {
            dialog_close();
        }
        return;
    }

    if (key == LV_KEY_UP) {
        if (s_sel > 0) {
            s_sel = (vs_item_t)(s_sel - 1);
            ensure_visible();
        }
    } else if (key == LV_KEY_DOWN) {
        if ((int)s_sel + 1 < VS_ITEM_COUNT) {
            s_sel = (vs_item_t)(s_sel + 1);
            ensure_visible();
        }
    } else if (key == LV_KEY_ENTER) {
        if (item_opens_dialog(s_sel)) {
            dialog_open();
        }
        /* Career rows are display-only. */
    } else if (key == LV_KEY_ESC) {
        page_back();
    }
}

void vocab_settings_page_build(void)
{
    ensure_font();
}

const page_interface_t page_vocab_settings_interface = {
    .id = PAGE_VOCAB_SETTINGS,
    .init = vocab_settings_enter,
    .update = vocab_settings_update,
    .exit = vocab_settings_exit,
};

#else /* !XIAOMIAO_FEATURE_VOCAB */

void vocab_settings_page_build(void) {}
void vocab_settings_page_on_key(uint32_t key) { (void)key; }

static void vocab_settings_enter(void) {}
static void vocab_settings_update(void) {}
static void vocab_settings_exit(void) {}

const page_interface_t page_vocab_settings_interface = {
    .id = PAGE_VOCAB_SETTINGS,
    .init = vocab_settings_enter,
    .update = vocab_settings_update,
    .exit = vocab_settings_exit,
};

#endif
