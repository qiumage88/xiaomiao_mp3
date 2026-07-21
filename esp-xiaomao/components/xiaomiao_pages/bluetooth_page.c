/**
 * @file bluetooth_page.c
 * @brief Bluetooth settings — power, connected name, scan, device list.
 */
#include "bluetooth_page.h"

#include "app_i18n.h"
#include "audio_sink.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"
#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
#endif

#include <stdio.h>

#define BT_ROW_H        18
#define BT_VISIBLE      5
#define BT_LIST_Y       20
#define BT_TEXT_MAX     64

/* Fixed rows when BT is on; devices follow. */
#define BT_IDX_POWER    0
#define BT_IDX_CONN     1
#define BT_IDX_SCAN     2
#define BT_IDX_DEV0     3

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_list_rows[BT_VISIBLE];
static lv_obj_t *s_list_labels[BT_VISIBLE];
static lv_obj_t *s_hint;
static const lv_font_t *s_font;
static uint32_t s_sel;
static uint32_t s_list_top;

static void ensure_ui(void);
static void destroy_ui(void);

#if XIAOMIAO_FEATURE_BT_AUDIO

static uint32_t bt_item_count(void)
{
    if (!audio_sink_bt_enabled()) {
        return 1; /* power only */
    }
    return BT_IDX_DEV0 + bt_a2dp_device_count();
}

static void bt_item_text(uint32_t idx, char *buf, size_t len)
{
    if (idx == BT_IDX_POWER) {
        snprintf(buf, len, "%s: %s", i18n_set_bluetooth(),
                 audio_sink_bt_enabled() ? i18n_on() : i18n_off());
        return;
    }
    if (!audio_sink_bt_enabled()) {
        buf[0] = '\0';
        return;
    }
    if (idx == BT_IDX_CONN) {
        if (bt_a2dp_is_connected()) {
            const char *name = bt_a2dp_connected_name();
            snprintf(buf, len, "%s: %s", i18n_bt_connected(),
                     name && name[0] ? name : "--");
        } else {
            snprintf(buf, len, "%s", i18n_bt_not_connected());
        }
        return;
    }
    if (idx == BT_IDX_SCAN) {
        snprintf(buf, len, "%s [%s]", i18n_bt_scan(), bt_a2dp_state_text());
        return;
    }
    {
        uint32_t dev = idx - BT_IDX_DEV0;
        const char *name = bt_a2dp_device_name(dev);
        int32_t rssi = bt_a2dp_device_rssi(dev);
        if (name && name[0]) {
            snprintf(buf, len, "%s (%ld)", name, (long)rssi);
        } else {
            snprintf(buf, len, "--");
        }
    }
}

static void list_refresh(void)
{
    if (!s_scr) {
        return;
    }
    const ui_theme_t *th = ui_theme_get();
    uint32_t total = bt_item_count();

    lv_label_set_text(s_hdr_title, i18n_bt_title());
    if (total == 0) {
        lv_label_set_text(s_hdr_pos, "0/0");
    } else {
        char pos[16];
        snprintf(pos, sizeof(pos), "%lu/%lu",
                 (unsigned long)(s_sel + 1), (unsigned long)total);
        lv_label_set_text(s_hdr_pos, pos);
    }

    for (uint32_t r = 0; r < BT_VISIBLE; r++) {
        lv_obj_t *row = s_list_rows[r];
        if (!row) {
            continue;
        }
        uint32_t idx = s_list_top + r;
        if (idx >= total) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        char text[BT_TEXT_MAX];
        bt_item_text(idx, text, sizeof(text));
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_list_labels[r], text);
        if (idx == s_sel) {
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

static void ensure_visible(uint32_t idx)
{
    uint32_t total = bt_item_count();
    if (total == 0) {
        return;
    }
    if (idx >= total) {
        idx = total - 1;
        s_sel = idx;
    }
    if (idx < s_list_top) {
        s_list_top = idx;
    } else if (idx >= s_list_top + BT_VISIBLE) {
        s_list_top = idx - BT_VISIBLE + 1;
    }
    list_refresh();
}

static void activate_selection(void)
{
    if (s_sel == BT_IDX_POWER) {
        bool on = !audio_sink_bt_enabled();
        audio_sink_set_bt_enabled(on);
        if (!on) {
            s_sel = BT_IDX_POWER;
            s_list_top = 0;
        }
        ensure_visible(s_sel);
        return;
    }
    if (!audio_sink_bt_enabled()) {
        return;
    }
    if (s_sel == BT_IDX_CONN) {
        if (bt_a2dp_is_connected()) {
            bt_a2dp_disconnect();
        }
        list_refresh();
        return;
    }
    if (s_sel == BT_IDX_SCAN) {
        bt_a2dp_start_scan();
        list_refresh();
        return;
    }
    if (s_sel >= BT_IDX_DEV0) {
        bt_a2dp_connect_device(s_sel - BT_IDX_DEV0);
        list_refresh();
    }
}

static lv_obj_t *create_bt_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_hdr_title = lv_label_create(scr);
    lv_label_set_text(s_hdr_title, i18n_bt_title());
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t r = 0; r < BT_VISIBLE; r++) {
        lv_coord_t y = BT_LIST_Y + (lv_coord_t)(r * BT_ROW_H);
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 10, BT_ROW_H - 2);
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

    list_refresh();
    return scr;
}

static void bluetooth_page_enter(void)
{
    ensure_ui();
    lv_scr_load(s_scr);
    s_list_top = 0;
    ensure_visible(s_sel);
    lv_refr_now(lv_disp_get_default());
}

static void bluetooth_page_update(void)
{
    if (!s_scr) {
        return;
    }
    list_refresh();
}

static void bluetooth_page_exit(void)
{
    bt_a2dp_release_scan_results();
    destroy_ui();
}

void bluetooth_page_on_key(uint32_t key)
{
    uint32_t total = bt_item_count();
    if (total == 0) {
        if (key == LV_KEY_ESC) {
            page_back();
        }
        return;
    }
    if (s_sel >= total) {
        s_sel = total - 1;
    }

    switch (key) {
    case LV_KEY_UP:
        if (s_sel > 0) {
            s_sel--;
            ensure_visible(s_sel);
        }
        break;
    case LV_KEY_DOWN:
        if (s_sel + 1 < total) {
            s_sel++;
            ensure_visible(s_sel);
        }
        break;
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
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_hdr_title = NULL;
    s_hdr_pos = NULL;
    s_hint = NULL;
    for (int i = 0; i < BT_VISIBLE; i++) {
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
    ensure_font();
    s_scr = create_bt_screen();
}

void bluetooth_page_build(void)
{
    ensure_font();
    s_sel = 0;
    s_list_top = 0;
}

const page_interface_t page_bluetooth_interface = {
    .id = PAGE_BLUETOOTH,
    .init = bluetooth_page_enter,
    .update = bluetooth_page_update,
    .exit = bluetooth_page_exit,
};

#else /* !XIAOMIAO_FEATURE_BT_AUDIO */

void bluetooth_page_build(void)
{
}

void bluetooth_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        page_back();
    }
}

static void bluetooth_page_enter(void)
{
    page_back();
}

const page_interface_t page_bluetooth_interface = {
    .id = PAGE_BLUETOOTH,
    .init = bluetooth_page_enter,
    .update = NULL,
    .exit = NULL,
};

#endif /* XIAOMIAO_FEATURE_BT_AUDIO */
