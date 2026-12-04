#include "status_bar.h"

#include "status_bar_icons.h"
#include "ui_theme.h"

#include <stdio.h>

#define STATUS_BAR_COLOR_CONNECTED  0x4CAF50
#define STATUS_BAR_COLOR_BAT_LOW    0xE53935
#define STATUS_BAR_BAT_RIGHT_PAD    1
#define STATUS_BAR_VOL_RIGHT_PAD    (STATUS_BAR_ICON_SIZE + 3)
#define STATUS_BAR_VOL_AREA_W       28
#define STATUS_BAR_RIGHT_AREA_W     (STATUS_BAR_VOL_AREA_W + STATUS_BAR_ICON_SIZE + 2)

static lv_obj_t *s_bar;
static lv_obj_t *s_icon_row;
static lv_obj_t *s_img_music;
static lv_obj_t *s_img_bt;
static lv_obj_t *s_img_lock;
static lv_obj_t *s_img_vol;
static lv_obj_t *s_vol_label;
static lv_obj_t *s_img_bat;
static status_bar_music_state_t s_music_state = STATUS_BAR_MUSIC_OFF;
static status_bar_bt_state_t s_bt_state = STATUS_BAR_BT_OFF;
static status_bar_lock_state_t s_lock_state = STATUS_BAR_LOCK_OFF;
static status_bar_battery_state_t s_bat_state = STATUS_BAR_BATTERY_HIDDEN;
static int s_vol_level = -1;
static const lv_font_t *s_font;

static lv_color_t status_bar_text_color(void)
{
    return ui_color(ui_theme_get()->text);
}

static lv_color_t status_bar_connected_color(void)
{
    return ui_color(STATUS_BAR_COLOR_CONNECTED);
}

static lv_color_t status_bar_bat_low_color(void)
{
    return ui_color(STATUS_BAR_COLOR_BAT_LOW);
}

static void style_status_icon(lv_obj_t *img, lv_color_t color)
{
    lv_obj_set_style_img_recolor(img, color, 0);
    lv_obj_set_style_img_recolor_opa(img, LV_OPA_COVER, 0);
}

static void update_music_icon(void)
{
    if (!s_img_music) {
        return;
    }

    switch (s_music_state) {
    case STATUS_BAR_MUSIC_PLAYING:
    case STATUS_BAR_MUSIC_PAUSED:
        lv_obj_clear_flag(s_img_music, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_music, &music_note);
        style_status_icon(s_img_music, status_bar_text_color());
        break;
    default:
        lv_obj_add_flag(s_img_music, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}

static void update_bt_icon(void)
{
    if (!s_img_bt) {
        return;
    }

    switch (s_bt_state) {
    case STATUS_BAR_BT_ON:
        lv_obj_clear_flag(s_img_bt, LV_OBJ_FLAG_HIDDEN);
        style_status_icon(s_img_bt, status_bar_text_color());
        break;
    case STATUS_BAR_BT_CONNECTED:
        lv_obj_clear_flag(s_img_bt, LV_OBJ_FLAG_HIDDEN);
        style_status_icon(s_img_bt, status_bar_connected_color());
        break;
    default:
        lv_obj_add_flag(s_img_bt, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}

static void update_lock_icon(void)
{
    if (!s_img_lock) {
        return;
    }

    switch (s_lock_state) {
    case STATUS_BAR_LOCK_OPEN:
        lv_obj_clear_flag(s_img_lock, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_lock, &unlock);
        style_status_icon(s_img_lock, status_bar_text_color());
        break;
    case STATUS_BAR_LOCK_CLOSED:
        lv_obj_clear_flag(s_img_lock, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_lock, &lock);
        style_status_icon(s_img_lock, status_bar_text_color());
        break;
    default:
        lv_obj_add_flag(s_img_lock, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}

static void update_battery_icon(void)
{
    if (!s_img_bat) {
        return;
    }

    switch (s_bat_state) {
    case STATUS_BAR_BATTERY_FULL:
        lv_obj_clear_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_bat, &battery_fill);
        style_status_icon(s_img_bat, status_bar_text_color());
        break;
    case STATUS_BAR_BATTERY_MID:
        lv_obj_clear_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_bat, &battery_line);
        style_status_icon(s_img_bat, status_bar_text_color());
        break;
    case STATUS_BAR_BATTERY_LOW:
        lv_obj_clear_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_bat, &battery_low_fill);
        style_status_icon(s_img_bat, status_bar_bat_low_color());
        break;
    case STATUS_BAR_BATTERY_CHARGE:
        lv_obj_clear_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_img_bat, &battery_charge_fill);
        style_status_icon(s_img_bat, status_bar_connected_color());
        break;
    default:
        lv_obj_add_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);
        break;
    }

    lv_obj_align(s_img_bat, LV_ALIGN_RIGHT_MID, -STATUS_BAR_BAT_RIGHT_PAD, 0);
}

static void update_volume_icon(void)
{
    if (!s_img_vol || !s_vol_label) {
        return;
    }

    if (s_vol_level < 1) {
        lv_obj_add_flag(s_img_vol, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_vol_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    char buf[4];
    snprintf(buf, sizeof(buf), "%d", s_vol_level > 8 ? 8 : s_vol_level);
    lv_label_set_text(s_vol_label, buf);
    lv_obj_clear_flag(s_img_vol, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_vol_label, LV_OBJ_FLAG_HIDDEN);
    style_status_icon(s_img_vol, status_bar_text_color());
    lv_obj_set_style_text_color(s_vol_label, status_bar_text_color(), 0);
    lv_obj_align(s_vol_label, LV_ALIGN_RIGHT_MID, -STATUS_BAR_VOL_RIGHT_PAD, 0);
    lv_obj_align_to(s_img_vol, s_vol_label, LV_ALIGN_OUT_LEFT_MID, -1, 0);
}

void status_bar_apply_theme(void)
{
    update_music_icon();
    update_bt_icon();
    update_lock_icon();
    update_battery_icon();
    update_volume_icon();
}

void status_bar_create(lv_obj_t *parent, const lv_font_t *font)
{
    if (s_bar != NULL) {
        return;
    }

    const lv_coord_t sw = LV_HOR_RES;
    lv_color_t text = status_bar_text_color();
    s_font = font;

    s_bar = lv_obj_create(parent);
    lv_obj_set_size(s_bar, sw, STATUS_BAR_H);
    lv_obj_set_pos(s_bar, 0, 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_bar, 0, 0);
    lv_obj_set_style_pad_all(s_bar, 0, 0);
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_icon_row = lv_obj_create(s_bar);
    lv_obj_set_pos(s_icon_row, 2, 1);
    lv_obj_set_size(s_icon_row, sw - STATUS_BAR_RIGHT_AREA_W - 4, STATUS_BAR_H - 2);
    lv_obj_set_layout(s_icon_row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_icon_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_icon_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(s_icon_row, 0, 0);
    lv_obj_set_style_pad_column(s_icon_row, 2, 0);
    lv_obj_set_style_bg_opa(s_icon_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_icon_row, 0, 0);
    lv_obj_clear_flag(s_icon_row, LV_OBJ_FLAG_SCROLLABLE);

    s_img_bt = lv_img_create(s_icon_row);
    lv_img_set_src(s_img_bt, &bt);
    lv_obj_set_size(s_img_bt, STATUS_BAR_ICON_SIZE, STATUS_BAR_ICON_SIZE);
    lv_obj_add_flag(s_img_bt, LV_OBJ_FLAG_HIDDEN);

    s_img_music = lv_img_create(s_icon_row);
    lv_img_set_src(s_img_music, &music_note);
    lv_obj_set_size(s_img_music, STATUS_BAR_ICON_SIZE, STATUS_BAR_ICON_SIZE);
    lv_obj_add_flag(s_img_music, LV_OBJ_FLAG_HIDDEN);

    s_img_lock = lv_img_create(s_icon_row);
    lv_img_set_src(s_img_lock, &unlock);
    lv_obj_set_size(s_img_lock, STATUS_BAR_ICON_SIZE, STATUS_BAR_ICON_SIZE);
    lv_obj_add_flag(s_img_lock, LV_OBJ_FLAG_HIDDEN);

    /* Battery pinned to far right; volume sits just left of it. */
    s_img_bat = lv_img_create(s_bar);
    lv_img_set_src(s_img_bat, &battery_fill);
    lv_obj_set_size(s_img_bat, STATUS_BAR_ICON_SIZE, STATUS_BAR_ICON_SIZE);
    lv_obj_add_flag(s_img_bat, LV_OBJ_FLAG_HIDDEN);

    s_vol_label = lv_label_create(s_bar);
    if (font) {
        lv_obj_set_style_text_font(s_vol_label, font, 0);
    }
    lv_obj_set_style_text_color(s_vol_label, text, 0);
    lv_label_set_text(s_vol_label, "8");
    lv_obj_add_flag(s_vol_label, LV_OBJ_FLAG_HIDDEN);

    s_img_vol = lv_img_create(s_bar);
    lv_img_set_src(s_img_vol, &volume);
    lv_obj_set_size(s_img_vol, STATUS_BAR_ICON_SIZE, STATUS_BAR_ICON_SIZE);
    lv_obj_add_flag(s_img_vol, LV_OBJ_FLAG_HIDDEN);

    update_bt_icon();
    update_music_icon();
    update_lock_icon();
    update_battery_icon();
    update_volume_icon();
}

void status_bar_destroy(void)
{
    s_bar = NULL;
    s_icon_row = NULL;
    s_img_music = NULL;
    s_img_bt = NULL;
    s_img_lock = NULL;
    s_img_vol = NULL;
    s_vol_label = NULL;
    s_img_bat = NULL;
}

void status_bar_set_music_state(status_bar_music_state_t state)
{
    if (s_music_state == state) {
        return;
    }
    s_music_state = state;
    update_music_icon();
}

void status_bar_set_bluetooth_state(status_bar_bt_state_t state)
{
    if (s_bt_state == state) {
        return;
    }
    s_bt_state = state;
    update_bt_icon();
}

void status_bar_set_lock_state(status_bar_lock_state_t state)
{
    if (s_lock_state == state) {
        return;
    }
    s_lock_state = state;
    update_lock_icon();
}

void status_bar_set_volume_level(int level)
{
    if (level < 0) {
        level = 0;
    }
    if (level > 8) {
        level = 8;
    }
    if (s_vol_level == level) {
        return;
    }
    s_vol_level = level;
    update_volume_icon();
}

void status_bar_set_battery_state(status_bar_battery_state_t state)
{
    if (s_bat_state == state) {
        return;
    }
    s_bat_state = state;
    update_battery_icon();
    /* Volume pad depends on battery staying at far right. */
    update_volume_icon();
}

void status_bar_set_battery_percent(int pct)
{
    status_bar_battery_state_t state;

    if (pct < 0) {
        state = STATUS_BAR_BATTERY_HIDDEN;
    } else if (pct >= 70) {
        state = STATUS_BAR_BATTERY_FULL;
    } else if (pct >= 25) {
        state = STATUS_BAR_BATTERY_MID;
    } else {
        state = STATUS_BAR_BATTERY_LOW;
    }
    status_bar_set_battery_state(state);
}
