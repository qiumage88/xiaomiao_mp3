#include "menu_page.h"

#include <stdio.h>

#include "app_i18n.h"
#include "lvgl.h"
#include "page_manager.h"
#include "sd_required_page.h"
#include "ui_theme.h"
#include "xiaomiao_features.h"

#define MENU_ROW_H         18
#define MENU_LIST_Y        20
#define MENU_VISIBLE_ROWS  5

typedef struct {
    uint32_t page_id;
    const char *(*label_fn)(void);
} menu_entry_t;

#if XIAOMIAO_FEATURE_MUSIC
static const char *lbl_music(void) { return i18n_menu_music(); }
#endif
#if XIAOMIAO_FEATURE_SETTINGS
static const char *lbl_settings(void) { return i18n_menu_settings(); }
#endif
#if XIAOMIAO_FEATURE_SENSORS
static const char *lbl_sensors(void) { return i18n_menu_sensors(); }
#endif
#if XIAOMIAO_FEATURE_ABOUT
static const char *lbl_about(void) { return i18n_menu_about(); }
#endif
#if XIAOMIAO_FEATURE_EBOOK
static const char *lbl_ebook(void) { return i18n_menu_ebook(); }
#endif
#if XIAOMIAO_FEATURE_FILES
static const char *lbl_files(void) { return i18n_menu_files(); }
#endif
#if XIAOMIAO_FEATURE_DAILY_CUT
static const char *lbl_daily_cut(void) { return i18n_menu_daily_cut(); }
#endif
#if XIAOMIAO_FEATURE_MIDI
static const char *lbl_midi(void) { return i18n_menu_midi(); }
#endif

static const menu_entry_t s_items[] = {
#if XIAOMIAO_FEATURE_MUSIC
    { PAGE_PLAYER, lbl_music },
#endif
#if XIAOMIAO_FEATURE_MIDI
    { PAGE_MIDI, lbl_midi },
#endif
#if XIAOMIAO_FEATURE_SETTINGS
    { PAGE_SETTINGS, lbl_settings },
#endif
#if XIAOMIAO_FEATURE_SENSORS
    { PAGE_SENSORS, lbl_sensors },
#endif
#if XIAOMIAO_FEATURE_DAILY_CUT
    { PAGE_DAILY_CUT, lbl_daily_cut },
#endif
#if XIAOMIAO_FEATURE_EBOOK
    { PAGE_EBOOK, lbl_ebook },
#endif
#if XIAOMIAO_FEATURE_FILES
    { PAGE_FILES, lbl_files },
#endif
#if XIAOMIAO_FEATURE_ABOUT
    { PAGE_ABOUT, lbl_about },
#endif
};

#define MENU_ITEM_COUNT ((uint32_t)(sizeof(s_items) / sizeof(s_items[0])))

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_rows[MENU_VISIBLE_ROWS];
static lv_obj_t *s_labels[MENU_VISIBLE_ROWS];
static const lv_font_t *s_font;
static uint32_t s_sel;
static uint32_t s_list_top;

static void refresh_header_pos(void)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%lu/%lu",
             (unsigned long)(s_sel + 1),
             (unsigned long)MENU_ITEM_COUNT);
    lv_label_set_text(s_hdr_pos, buf);
}

static void list_refresh(void)
{
    const ui_theme_t *th = ui_theme_get();

    lv_label_set_text(s_hdr_title, i18n_menu_title());
    refresh_header_pos();

    if (MENU_ITEM_COUNT == 0) {
        return;
    }

    if (s_sel < s_list_top) {
        s_list_top = s_sel;
    }
    if (s_sel >= s_list_top + MENU_VISIBLE_ROWS) {
        s_list_top = s_sel - MENU_VISIBLE_ROWS + 1;
    }

    for (uint32_t r = 0; r < MENU_VISIBLE_ROWS; r++) {
        uint32_t idx = s_list_top + r;
        if (idx >= MENU_ITEM_COUNT) {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        lv_label_set_text(s_labels[r], s_items[idx].label_fn());
        lv_obj_set_width(s_labels[r], LV_HOR_RES - 24);
        lv_obj_clear_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);

        if (idx == s_sel) {
            lv_obj_add_state(s_rows[r], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[r], ui_color(th->panel_lite), 0);
            lv_label_set_long_mode(s_labels[r], LV_LABEL_LONG_SCROLL_CIRCULAR);
        } else {
            lv_obj_clear_state(s_rows[r], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[r], ui_color(th->panel), 0);
            lv_label_set_long_mode(s_labels[r], LV_LABEL_LONG_DOT);
        }
    }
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
    lv_label_set_text(s_hdr_title, i18n_menu_title());
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t i = 0; i < MENU_VISIBLE_ROWS; i++) {
        lv_coord_t y = MENU_LIST_Y + (lv_coord_t)(i * MENU_ROW_H);
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 10, MENU_ROW_H - 2);
        lv_obj_set_pos(row, 5, y);
        lv_obj_set_style_bg_color(row, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(row, ui_color(th->accent), LV_STATE_CHECKED);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_border_width(row, 2, LV_STATE_CHECKED);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_LEFT, LV_STATE_CHECKED);
        lv_obj_set_style_radius(row, 3, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *lbl = lv_label_create(row);
        lv_obj_set_style_text_font(lbl, s_font, 0);
        lv_obj_set_style_text_color(lbl, ui_color(th->text), 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 4, 0);
        s_rows[i] = row;
        s_labels[i] = lbl;
    }

    lv_obj_t *hint = lv_label_create(scr);
    lv_label_set_text(hint, i18n_nav_hint());
    lv_obj_set_style_text_font(hint, s_font, 0);
    lv_obj_set_style_text_color(hint, ui_color(th->text_dim), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    list_refresh();
    return scr;
}

void menu_page_build(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    s_sel = 0;
    s_list_top = 0;
    s_scr = create_screen();
}

static void menu_page_enter(void)
{
    lv_scr_load(s_scr);
    list_refresh();
    lv_refr_now(lv_disp_get_default());
}

static void menu_page_update(void)
{
    list_refresh();
}

void menu_page_on_key(uint32_t key)
{
    if (MENU_ITEM_COUNT == 0) {
        return;
    }

    switch (key) {
    case LV_KEY_UP:
        if (s_sel > 0) {
            s_sel--;
            list_refresh();
        }
        break;
    case LV_KEY_DOWN:
        if (s_sel + 1 < MENU_ITEM_COUNT) {
            s_sel++;
            list_refresh();
        }
        break;
    case LV_KEY_ENTER:
        page_request_switch_sd(s_items[s_sel].page_id);
        break;
    case LV_KEY_ESC:
        page_back();
        break;
    default:
        break;
    }
}

const page_interface_t page_menu_interface = {
    .id = PAGE_MENU,
    .init = menu_page_enter,
    .update = menu_page_update,
    .exit = NULL,
};
