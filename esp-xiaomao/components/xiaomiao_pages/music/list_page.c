#include "list_page.h"
#include "home_wallpaper.h"

#include "apps_music.h"
#include "lvgl.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_required_page.h"
#include "ui_theme.h"

#include <stdio.h>
#include <string.h>

#define UI_TOP_ACC_H       2
#define PL_BOTTOM_Y        110
#define PL_BOTTOM_H        14
#define UI_LIST_Y          16
#define LIST_VISIBLE_ROWS  APPS_MUSIC_LIST_ROWS
#define LIST_ROW_H         13
#define LIST_ROW_GAP       1
#define UI_HDR_H           12
#define UI_HDR_Y           3
#define LIST_FMT_W         28
#define LIST_NUM_W         16

static lv_obj_t *s_scr;
static lv_obj_t *s_ls_top_bar;
static lv_obj_t *s_ls_hdr;
static lv_obj_t *s_ls_hdr_lbl;
static lv_obj_t *s_ls_bottom;
static lv_obj_t *s_ls_bot_bar;
static lv_obj_t *s_ls_hint;
static lv_obj_t *s_list_rows[LIST_VISIBLE_ROWS];
static lv_obj_t *s_list_num_labels[LIST_VISIBLE_ROWS];
static lv_obj_t *s_list_title_labels[LIST_VISIBLE_ROWS];
static lv_obj_t *s_list_fmt_labels[LIST_VISIBLE_ROWS];
static const lv_font_t *s_font;

/** Two static page slots — fill one for display, refill the other on page flip. */
static apps_music_entry_t s_page_buf[2][APPS_MUSIC_LIST_ROWS];
static uint16_t s_page_len[2];
static uint8_t  s_page_active;
static uint16_t s_page_base;
static uint16_t s_sel_row;
static char     s_title_tmp[APPS_MUSIC_NAME_MAX];

static void entry_to_title(const char *fname, char *out, size_t out_sz)
{
    size_t len = strnlen(fname, out_sz - 1);
    memcpy(out, fname, len);
    out[len] = '\0';
    char *dot = strrchr(out, '.');
    if (dot) {
        *dot = '\0';
    }
}

static uint16_t fill_slot(uint8_t slot, uint16_t base)
{
    uint16_t n = apps_music_fill_page(base, s_page_buf[slot], APPS_MUSIC_LIST_ROWS);
    s_page_len[slot] = n;
    return n;
}

static uint16_t selected_abs(void)
{
    return (uint16_t)(s_page_base + s_sel_row);
}

static void apply_row_theme(lv_obj_t *row)
{
    ui_list_row_init(row);
}

static void apply_theme(void)
{
    const ui_theme_t *th = ui_theme_get();

    if (s_scr) {
        lv_obj_set_style_bg_color(s_scr, ui_color(th->bg), 0);
    }
    if (s_ls_top_bar) {
        lv_obj_set_style_bg_color(s_ls_top_bar, ui_color(th->accent), 0);
    }
    if (s_ls_hdr) {
        lv_obj_set_style_bg_color(s_ls_hdr, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(s_ls_hdr, ui_color(th->accent), 0);
    }
    if (s_ls_hdr_lbl) {
        lv_obj_set_style_text_color(s_ls_hdr_lbl, ui_color(th->accent), 0);
    }
    if (s_ls_bottom) {
        lv_obj_set_style_bg_color(s_ls_bottom, ui_color(th->panel), 0);
    }
    if (s_ls_bot_bar) {
        lv_obj_set_style_bg_color(s_ls_bot_bar, ui_color(th->accent), 0);
    }
    if (s_ls_hint) {
        lv_obj_set_style_text_color(s_ls_hint, ui_color(th->text_dim), 0);
    }

    for (uint32_t r = 0; r < LIST_VISIBLE_ROWS; r++) {
        if (s_list_rows[r]) {
            apply_row_theme(s_list_rows[r]);
            bool sel = (r == s_sel_row);
            ui_list_row_set_selected(s_list_rows[r], s_list_title_labels[r], sel);
            if (s_list_num_labels[r]) {
                lv_obj_set_style_text_color(s_list_num_labels[r],
                                            ui_color(sel ? th->bg : th->accent), 0);
            }
            if (s_list_fmt_labels[r]) {
                lv_obj_set_style_text_color(s_list_fmt_labels[r],
                                            ui_color(sel ? th->bg : th->text_dim), 0);
            }
        }
    }
}

static lv_obj_t *create_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;
    const lv_coord_t title_w = sw - 8 - LIST_NUM_W - LIST_FMT_W - 6;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    ui_wallpaper_attach(scr);

    s_ls_top_bar = lv_obj_create(scr);
    lv_obj_set_size(s_ls_top_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(s_ls_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(s_ls_top_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_ls_top_bar, 0, 0);
    lv_obj_clear_flag(s_ls_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_ls_hdr = lv_obj_create(scr);
    lv_obj_set_size(s_ls_hdr, sw - 6, UI_HDR_H);
    lv_obj_set_pos(s_ls_hdr, 3, UI_HDR_Y);
    lv_obj_set_style_bg_color(s_ls_hdr, ui_color(th->panel), 0);
    lv_obj_set_style_border_color(s_ls_hdr, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_ls_hdr, 1, 0);
    lv_obj_set_style_radius(s_ls_hdr, 3, 0);
    lv_obj_clear_flag(s_ls_hdr, LV_OBJ_FLAG_SCROLLABLE);

    s_ls_hdr_lbl = lv_label_create(s_ls_hdr);
    lv_label_set_text(s_ls_hdr_lbl, "Playlist");
    lv_obj_set_style_text_font(s_ls_hdr_lbl, s_font, 0);
    lv_obj_set_style_text_color(s_ls_hdr_lbl, ui_color(th->accent), 0);
    lv_obj_center(s_ls_hdr_lbl);

    for (uint32_t r = 0; r < LIST_VISIBLE_ROWS; r++) {
        lv_coord_t y = UI_LIST_Y + (lv_coord_t)(r * (LIST_ROW_H + LIST_ROW_GAP));

        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 8, LIST_ROW_H);
        lv_obj_set_pos(row, 4, y);
        apply_row_theme(row);
        lv_obj_set_style_pad_all(row, 1, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *num = lv_label_create(row);
        lv_obj_set_width(num, LIST_NUM_W);
        lv_label_set_long_mode(num, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(num, s_font, 0);
        lv_obj_set_style_text_color(num, ui_color(th->accent), 0);
        lv_obj_align(num, LV_ALIGN_LEFT_MID, 1, 0);

        lv_obj_t *title = lv_label_create(row);
        lv_obj_set_width(title, title_w);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(title, s_font, 0);
        lv_obj_set_style_text_color(title, ui_color(th->text), 0);
        lv_obj_align(title, LV_ALIGN_LEFT_MID, LIST_NUM_W, 0);

        lv_obj_t *fmt = lv_label_create(row);
        lv_obj_set_width(fmt, LIST_FMT_W);
        lv_label_set_long_mode(fmt, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(fmt, s_font, 0);
        lv_obj_set_style_text_color(fmt, ui_color(th->text_dim), 0);
        lv_obj_set_style_text_align(fmt, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(fmt, LV_ALIGN_RIGHT_MID, -1, 0);

        s_list_rows[r] = row;
        s_list_num_labels[r] = num;
        s_list_title_labels[r] = title;
        s_list_fmt_labels[r] = fmt;
    }

    s_ls_bottom = lv_obj_create(scr);
    lv_obj_set_size(s_ls_bottom, sw, PL_BOTTOM_H);
    lv_obj_set_pos(s_ls_bottom, 0, PL_BOTTOM_Y);
    lv_obj_set_style_bg_color(s_ls_bottom, ui_color(th->panel), 0);
    lv_obj_set_style_border_width(s_ls_bottom, 0, 0);
    lv_obj_set_style_radius(s_ls_bottom, 0, 0);
    lv_obj_clear_flag(s_ls_bottom, LV_OBJ_FLAG_SCROLLABLE);

    s_ls_hint = lv_label_create(s_ls_bottom);
    lv_label_set_text(s_ls_hint, "UP/DN page B Play A Back");
    lv_obj_set_style_text_font(s_ls_hint, s_font, 0);
    lv_obj_set_style_text_color(s_ls_hint, ui_color(th->text_dim), 0);
    lv_obj_center(s_ls_hint);

    s_ls_bot_bar = lv_obj_create(scr);
    lv_obj_set_size(s_ls_bot_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(s_ls_bot_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(s_ls_bot_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_ls_bot_bar, 0, 0);
    lv_obj_clear_flag(s_ls_bot_bar, LV_OBJ_FLAG_SCROLLABLE);

    return scr;
}

void list_page_build(const lv_font_t *font)
{
    s_font = font;
    s_page_active = 0;
    s_page_base = 0;
    s_sel_row = 0;
    s_page_len[0] = 0;
    s_page_len[1] = 0;
    s_scr = create_screen();
}

/** Show contents of the active page buffer (no SD I/O). */
static void list_page_paint(void)
{
    const ui_theme_t *th = ui_theme_get();
    uint32_t total = apps_music_track_count();
    uint8_t slot = s_page_active;
    uint16_t n = s_page_len[slot];
    uint16_t sel = selected_abs();
    const lv_coord_t title_w = LV_HOR_RES - 8 - LIST_NUM_W - LIST_FMT_W - 6;

    if (s_ls_hdr_lbl) {
        if (total == 0) {
            lv_label_set_text(s_ls_hdr_lbl, "Playlist (0)");
        } else {
            lv_label_set_text_fmt(s_ls_hdr_lbl, "%lu/%lu",
                                  (unsigned long)(sel + 1),
                                  (unsigned long)total);
        }
        lv_obj_center(s_ls_hdr_lbl);
    }

    for (uint32_t r = 0; r < LIST_VISIBLE_ROWS; r++) {
        lv_obj_t *row = s_list_rows[r];
        if (!row) {
            continue;
        }

        if (r >= n) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        uint32_t idx = s_page_base + r;
        const apps_music_entry_t *e = &s_page_buf[slot][r];

        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(s_list_num_labels[r], "%02lu", (unsigned long)(idx + 1));

        entry_to_title(e->name, s_title_tmp, sizeof(s_title_tmp));
        lv_label_set_text(s_list_title_labels[r], s_title_tmp[0] ? s_title_tmp : "?");
        lv_label_set_text(s_list_fmt_labels[r], apps_music_format_name(e->format));

        /* Width before long_mode — SCROLL_CIRCULAR needs a stable clip box. */
        lv_obj_set_width(s_list_title_labels[r], title_w);
        if (r == s_sel_row) {
            ui_list_row_set_selected(row, s_list_title_labels[r], true);
            lv_obj_set_style_text_color(s_list_num_labels[r], ui_color(th->bg), 0);
            lv_obj_set_style_text_color(s_list_fmt_labels[r], ui_color(th->bg), 0);
            lv_label_set_long_mode(s_list_title_labels[r], LV_LABEL_LONG_SCROLL_CIRCULAR);
        } else {
            ui_list_row_set_selected(row, s_list_title_labels[r], false);
            lv_obj_set_style_text_color(s_list_num_labels[r], ui_color(th->accent), 0);
            lv_obj_set_style_text_color(s_list_fmt_labels[r], ui_color(th->text_dim), 0);
            lv_label_set_long_mode(s_list_title_labels[r], LV_LABEL_LONG_DOT);
        }

        lv_obj_align(s_list_num_labels[r], LV_ALIGN_LEFT_MID, 1, 0);
        lv_obj_align(s_list_title_labels[r], LV_ALIGN_LEFT_MID, LIST_NUM_W, 0);
        lv_obj_align(s_list_fmt_labels[r], LV_ALIGN_RIGHT_MID, -1, 0);
    }
}

static void load_page_at(uint16_t base, uint16_t prefer_row)
{
    uint32_t total = apps_music_track_count();
    if (total == 0) {
        s_page_base = 0;
        s_sel_row = 0;
        s_page_len[s_page_active] = 0;
        list_page_paint();
        return;
    }

    if (base >= total) {
        base = 0;
    }
    base = (uint16_t)((base / APPS_MUSIC_LIST_ROWS) * APPS_MUSIC_LIST_ROWS);

    uint8_t other = (uint8_t)(1u - s_page_active);
    if (fill_slot(other, base) == 0) {
        s_page_base = 0;
        s_sel_row = 0;
        list_page_paint();
        return;
    }

    s_page_active = other;
    s_page_base = base;
    if (prefer_row >= s_page_len[s_page_active]) {
        prefer_row = (uint16_t)(s_page_len[s_page_active] - 1);
    }
    s_sel_row = prefer_row;
    list_page_paint();
}

void list_page_enter(void)
{
    (void)apps_music_catalog_acquire();
    apply_theme();

    uint32_t cur = apps_music_current_track();
    uint32_t total = apps_music_track_count();
    uint16_t base = 0;
    uint16_t row = 0;
    if (total > 0 && cur < total) {
        base = (uint16_t)((cur / APPS_MUSIC_LIST_ROWS) * APPS_MUSIC_LIST_ROWS);
        row = (uint16_t)(cur - base);
    }
    s_page_active = 0;
    s_page_len[0] = 0;
    s_page_len[1] = 0;

    /* Load screen first so row geometry is valid before first paint. */
    lv_scr_load(s_scr);
    lv_obj_scroll_to(s_scr, 0, 0, LV_ANIM_OFF);
    lv_obj_update_layout(s_scr);

    load_page_at(base, row);

    lv_obj_update_layout(s_scr);
    list_page_paint();
    lv_refr_now(lv_disp_get_default());
}

void list_page_update(void)
{
}

void list_page_exit(void)
{
    uint32_t next = page_get_next();
    if (next != PAGE_PLAYER && next != PAGE_LIST) {
        apps_music_catalog_release();
    }
}

uint32_t list_page_scroll_to(uint32_t track_id, uint32_t list_top)
{
    (void)list_top;
    uint32_t total = apps_music_track_count();
    if (total == 0 || track_id >= total) {
        return 0;
    }
    return (track_id / APPS_MUSIC_LIST_ROWS) * APPS_MUSIC_LIST_ROWS;
}

void list_page_refresh(uint32_t selected_id, uint32_t list_top)
{
    (void)selected_id;
    (void)list_top;
    list_page_paint();
}

void list_page_sync(void)
{
    uint32_t id = apps_music_current_track();
    uint32_t total = apps_music_track_count();
    if (total == 0) {
        load_page_at(0, 0);
        return;
    }
    if (id >= total) {
        id = 0;
    }
    uint16_t base = (uint16_t)((id / APPS_MUSIC_LIST_ROWS) * APPS_MUSIC_LIST_ROWS);
    uint16_t row = (uint16_t)(id - base);
    if (base == s_page_base && s_page_len[s_page_active] > 0) {
        s_sel_row = row;
        if (s_sel_row >= s_page_len[s_page_active]) {
            s_sel_row = (uint16_t)(s_page_len[s_page_active] - 1);
        }
        list_page_paint();
        return;
    }
    load_page_at(base, row);
}

static void list_move_selection(int delta)
{
    uint32_t total = apps_music_track_count();
    if (total == 0 || delta == 0) {
        return;
    }

    uint16_t n = s_page_len[s_page_active];
    if (n == 0) {
        return;
    }

    if (delta > 0) {
        if (s_sel_row + 1 < n) {
            s_sel_row++;
            list_page_paint();
            return;
        }
        /* Past last row of this page → refill next page into the other buffer. */
        uint16_t next_base = (uint16_t)(s_page_base + APPS_MUSIC_LIST_ROWS);
        if (next_base >= total) {
            next_base = 0;
        }
        load_page_at(next_base, 0);
        return;
    }

    /* delta < 0 */
    if (s_sel_row > 0) {
        s_sel_row--;
        list_page_paint();
        return;
    }
    /* Past first row → refill previous page. */
    uint16_t prev_base;
    if (s_page_base == 0) {
        prev_base = (uint16_t)(((total - 1) / APPS_MUSIC_LIST_ROWS) * APPS_MUSIC_LIST_ROWS);
    } else {
        prev_base = (uint16_t)(s_page_base - APPS_MUSIC_LIST_ROWS);
    }
    load_page_at(prev_base, APPS_MUSIC_LIST_ROWS - 1);
}

void list_page_on_key(uint32_t key)
{
    switch (key) {
    case LV_KEY_UP:
        list_move_selection(-1);
        break;
    case LV_KEY_DOWN:
        list_move_selection(1);
        break;
    case LV_KEY_ENTER:
        /* B: play highlighted track and return to player. */
        if (s_page_len[s_page_active] > 0 && s_sel_row < s_page_len[s_page_active]) {
            apps_music_play_track(selected_abs());
        }
        page_back();
        break;
    case LV_KEY_ESC:
        page_back();
        break;
    default:
        break;
    }
}

static void list_page_init(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    list_page_enter();
}

const page_interface_t page_list_interface = {
    .id = PAGE_LIST,
    .init = list_page_init,
    .update = list_page_update,
    .exit = list_page_exit,
};
