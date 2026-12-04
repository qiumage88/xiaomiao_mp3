/**
 * @file player_page.c
 * @brief Player UI — title / 5-line lyrics / transport.
 */
#include "player_page.h"
#include "home_wallpaper.h"

#include <stdio.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lrc.h"
#include "lvgl.h"
#include "music_icons.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_required_page.h"
#include "ui_theme.h"
#include "key_lock.h"
#include "xiaomiao_board.h"

static const char *s_tag = "player_page";

#define MS_PER_SEC              1000
#define TIME_STR_BUF_SIZE       12
#define PERCENT_MAX             100UL
#define LRC_MAX_BUF             (4 * 1024)
#define LRC_MAX_LINES           120
#define LRC_PATH_MAX            288
#define LRC_STEM_MAX            256
/** Skip lyric load when heap is this tight (BT + decode need headroom). */
#define LRC_MIN_FREE_HEAP       12288
/** Hold LEFT/RIGHT this long before seek (short tap = prev/next). */
#define SEEK_LONG_MS            450
#define SEEK_STEP_SEC           5
#define SEEK_REPEAT_MS          350
/** Ignore L/R glitches shorter than this (GPIO35 has no internal pull-up). */
#define LR_MIN_PRESS_MS         80
#define LR_STABLE_MASK          0x1Fu
#define LR_STABLE_NEED          4
/** Ignore rapid B toggles that race the music task. */
#define TOGGLE_DEBOUNCE_MS      280
/** Hold B this long to open playlist (short tap = play/pause). */
#define B_LONG_MS               800
#define B_MIN_PRESS_MS          50

void list_page_sync(void);

#define UI_TOP_ACC_H   2
#define PL_TITLE_Y     2
#define PL_TITLE_H     16   /* one line for 12px CJK font + pad */
#define PL_LRC_Y       20
#define PL_LRC_H       54   /* reclaim leftover from taller title/format */
#define PL_PROG_Y      74
#define PL_PROG_H      12
#define PL_CTRL_Y      87
#define PL_CTRL_H      22
#define PL_BOTTOM_Y    110
#define PL_BOTTOM_H    14
#define UI_TICK_MS        250

static lv_obj_t *s_scr;
static lv_obj_t *s_title_label;
static lv_obj_t *s_badge_label;
static lv_obj_t *s_lrc_panel;
static lv_obj_t *s_lrc_labels[5];
static lv_obj_t *s_time_label;
static lv_obj_t *s_time_len_label;
static lv_obj_t *s_vol_label;
static lv_obj_t *s_play_btn_img;
static lv_obj_t *s_img_prev;
static lv_obj_t *s_img_next;
static lv_obj_t *s_pl_top_bar;
static lv_obj_t *s_pl_title_bar;
static lv_obj_t *s_pl_bottom;
static lv_obj_t *s_pl_bot_bar;
static lv_obj_t *s_pl_hint;
static lv_obj_t *s_progress_bar;
static const lv_font_t *s_font;
static bool s_playing;
static uint32_t s_display_track = UINT32_MAX;
static lv_timer_t *s_sec_timer;

static lrc_decoder_t s_lrc;
static bool s_lrc_open;
static int16_t s_last_lrc_index = -2;
static char s_last_music_name[LRC_STEM_MAX];

/* LEFT/RIGHT: short = prev/next, long = seek.
 * B: short = play/pause, long = open playlist. */
static bool s_lr_down;
static bool s_lr_long;
static int s_lr_dir; /* -1 left, +1 right */
static int64_t s_lr_down_us;
static int64_t s_lr_last_seek_us;
static uint8_t s_left_hist;
static uint8_t s_right_hist;
static int64_t s_last_toggle_us;
static bool s_b_down;
static bool s_b_long;
static int64_t s_b_down_us;

static bool lr_stable_pressed(uint8_t *hist, bool raw)
{
    *hist = (uint8_t)((*hist << 1) | (raw ? 1u : 0u));
    unsigned ones = 0;
    uint8_t v = (uint8_t)(*hist & LR_STABLE_MASK);
    while (v) {
        ones += (v & 1u);
        v >>= 1;
    }
    return ones >= LR_STABLE_NEED;
}

static void player_seek_by(int delta_sec)
{
    uint16_t cur = apps_music_get_current_time();
    uint16_t dur = apps_music_get_duration();
    if (dur == 0) {
        return;
    }
    int next = (int)cur + delta_sec;
    if (next < 0) {
        next = 0;
    }
    if (next >= (int)dur) {
        next = (int)dur > 0 ? (int)dur - 1 : 0;
    }
    audio_seek((uint32_t)next);
    player_page_set_time((uint32_t)next, dur);
}

static void player_poll_lr_keys(void)
{
    if (key_lock_is_locked()) {
        /* Ignore transport while locked; clear so unlock release won't fire. */
        s_lr_down = false;
        s_lr_long = false;
        s_lr_dir = 0;
        s_left_hist = 0;
        s_right_hist = 0;
        s_b_down = false;
        s_b_long = false;
        return;
    }

    const bool left_raw = (gpio_get_level(XIAOMIAO_PIN_KEY_LEFT) == 0);
    const bool right_raw = (gpio_get_level(XIAOMIAO_PIN_KEY_RIGHT) == 0);
    const bool left = lr_stable_pressed(&s_left_hist, left_raw);
    const bool right = lr_stable_pressed(&s_right_hist, right_raw);
    const bool b_down = (gpio_get_level(XIAOMIAO_PIN_KEY_B) == 0);
    const int64_t now = esp_timer_get_time();

    int dir = 0;
    if (left && !right) {
        dir = -1;
    } else if (right && !left) {
        dir = 1;
    }

    if (dir != 0) {
        if (!s_lr_down || s_lr_dir != dir) {
            s_lr_down = true;
            s_lr_long = false;
            s_lr_dir = dir;
            s_lr_down_us = now;
            s_lr_last_seek_us = 0;
        } else if (!s_lr_long) {
            if ((now - s_lr_down_us) >= ((int64_t)SEEK_LONG_MS * 1000)) {
                s_lr_long = true;
                s_lr_last_seek_us = now;
                player_seek_by(dir * SEEK_STEP_SEC);
            }
        } else if ((now - s_lr_last_seek_us) >= ((int64_t)SEEK_REPEAT_MS * 1000)) {
            s_lr_last_seek_us = now;
            player_seek_by(dir * SEEK_STEP_SEC);
        }
    } else if (s_lr_down) {
        const int64_t held_us = now - s_lr_down_us;
        /* Only treat as short prev/next if held long enough (filters float noise). */
        if (!s_lr_long && held_us >= ((int64_t)LR_MIN_PRESS_MS * 1000)
            && held_us < ((int64_t)SEEK_LONG_MS * 1000)) {
            if (s_lr_dir < 0) {
                apps_music_prev();
            } else if (s_lr_dir > 0) {
                apps_music_next();
            }
            player_page_sync();
            list_page_sync();
        }
        s_lr_down = false;
        s_lr_long = false;
        s_lr_dir = 0;
    }

    /* B: short tap = play/pause; long hold = playlist. */
    if (b_down) {
        if (!s_b_down) {
            s_b_down = true;
            s_b_long = false;
            s_b_down_us = now;
        } else if (!s_b_long
                   && (now - s_b_down_us) >= ((int64_t)B_LONG_MS * 1000)) {
            s_b_long = true;
            page_request_switch_sd(PAGE_LIST);
        }
    } else if (s_b_down) {
        if (!s_b_long) {
            const int64_t held_us = now - s_b_down_us;
            if (held_us >= ((int64_t)B_MIN_PRESS_MS * 1000)
                && (s_last_toggle_us == 0
                    || (now - s_last_toggle_us) >= ((int64_t)TOGGLE_DEBOUNCE_MS * 1000))) {
                s_last_toggle_us = now;
                apps_music_toggle_play();
                player_page_sync();
                list_page_sync();
            }
        }
        s_b_down = false;
        s_b_long = false;
    }
}

static void lrc_clear_labels(const char *center_msg)
{
    for (int i = 0; i < 5; i++) {
        if (s_lrc_labels[i]) {
            lv_label_set_text(s_lrc_labels[i], (i == 2 && center_msg) ? center_msg : "");
        }
    }
    s_last_lrc_index = -2;
}

static void lrc_close(void)
{
    if (s_lrc_open) {
        lrc_decoder_close(&s_lrc);
        s_lrc_open = false;
    }
}

static bool try_open_lrc(const char *dir, const char *stem)
{
    char lrc_path[LRC_PATH_MAX];
    snprintf(lrc_path, sizeof(lrc_path), "%s/%s.lrc", dir, stem);
    if (!lrc_decoder_open(&s_lrc, lrc_path, LRC_MAX_BUF, LRC_MAX_LINES)) {
        return false;
    }
    s_lrc_open = true;
    return true;
}

static void load_music_resources(uint32_t track_id)
{
    lrc_close();
    s_last_lrc_index = -2;

    /* Skip lyrics when heap is too tight for the LRC buffer. */
    if (heap_caps_get_free_size(MALLOC_CAP_DEFAULT) < LRC_MIN_FREE_HEAP) {
        lrc_clear_labels("No Lyrics");
        return;
    }

    /* Use full basename (not truncated title) so long CJK names still match. */
    const char *fname = apps_music_get_filename(track_id);
    if (!fname || !fname[0]) {
        lrc_clear_labels("No Lyrics");
        return;
    }

    char stem[LRC_STEM_MAX];
    strncpy(stem, fname, sizeof(stem) - 1);
    stem[sizeof(stem) - 1] = '\0';
    char *dot = strrchr(stem, '.');
    if (dot) {
        *dot = '\0';
    }
    if (!stem[0]) {
        lrc_clear_labels("No Lyrics");
        return;
    }

    /* MuseCube: 0:/LYRICS/  — also try beside the audio file (common on SD). */
    if (try_open_lrc(XIAOMIAO_LYRICS_DIR, stem)
        || try_open_lrc(XIAOMIAO_MUSIC_DIR, stem)) {
        lrc_clear_labels(NULL);
        return;
    }

    ESP_LOGW(s_tag, "no LRC for stem \"%s\"", stem);
    lrc_clear_labels("No Lyrics");
}

static void update_lyrics_view(void)
{
    if (!s_lrc_open || s_lrc.line_count == 0) {
        return;
    }

    uint32_t curr_ms = (uint32_t)apps_music_get_current_time() * 1000u;
    int16_t current_idx = lrc_decoder_get_line_index(&s_lrc, curr_ms);
    if (current_idx == s_last_lrc_index) {
        return;
    }
    s_last_lrc_index = current_idx;

    for (int i = 0; i < 5; i++) {
        int16_t target_idx = (int16_t)(current_idx + (i - 2));
        if (target_idx >= 0 && target_idx < (int16_t)s_lrc.line_count) {
            char *text_ptr = s_lrc.lines[target_idx].text;
            while (*text_ptr == ' ' || *text_ptr == '\t') {
                text_ptr++;
            }
            /* Current line scrolls if too long; neighbors stay clipped. */
            lv_label_set_long_mode(s_lrc_labels[i],
                                   (i == 2) ? LV_LABEL_LONG_SCROLL_CIRCULAR
                                            : LV_LABEL_LONG_DOT);
            lv_label_set_text(s_lrc_labels[i], text_ptr);
        } else {
            lv_label_set_text(s_lrc_labels[i], "");
        }
    }

    lv_obj_align(s_lrc_labels[2], LV_ALIGN_CENTER, 0, 0);
    lv_obj_align_to(s_lrc_labels[1], s_lrc_labels[2], LV_ALIGN_OUT_TOP_MID, 0, -2);
    lv_obj_align_to(s_lrc_labels[0], s_lrc_labels[1], LV_ALIGN_OUT_TOP_MID, 0, -2);
    lv_obj_align_to(s_lrc_labels[3], s_lrc_labels[2], LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
    lv_obj_align_to(s_lrc_labels[4], s_lrc_labels[3], LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
}

static void update_player_time(void)
{
    player_page_set_time(apps_music_get_current_time(), apps_music_get_duration());
    update_lyrics_view();
}

static void ui_timer_cb(lv_timer_t *t)
{
    LV_UNUSED(t);
    if (!apps_music_is_playing()) {
        return;
    }
    update_player_time();
}

static void style_progress_bar(lv_obj_t *bar)
{
    const ui_theme_t *th = ui_theme_get();

    lv_obj_set_style_bg_color(bar, ui_color(th->panel), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, ui_color(th->accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, 2, LV_PART_INDICATOR);
}

static void style_ctrl_icon(lv_obj_t *img, lv_color_t color)
{
    lv_obj_set_style_img_recolor(img, color, 0);
    lv_obj_set_style_img_recolor_opa(img, LV_OPA_COVER, 0);
}

static void apply_theme(void)
{
    const ui_theme_t *th = ui_theme_get();

    if (s_scr) {
        lv_obj_set_style_bg_color(s_scr, ui_color(th->bg), 0);
    }
    if (s_pl_top_bar) {
        lv_obj_set_style_bg_color(s_pl_top_bar, ui_color(th->accent), 0);
    }
    if (s_pl_title_bar) {
        lv_obj_set_style_bg_color(s_pl_title_bar, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(s_pl_title_bar, ui_color(th->accent), 0);
    }
    if (s_lrc_panel) {
        lv_obj_set_style_bg_color(s_lrc_panel, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(s_lrc_panel, ui_color(th->accent), 0);
    }
    if (s_pl_bottom) {
        lv_obj_set_style_bg_color(s_pl_bottom, ui_color(th->panel), 0);
    }
    if (s_pl_bot_bar) {
        lv_obj_set_style_bg_color(s_pl_bot_bar, ui_color(th->accent), 0);
    }
    if (s_title_label) {
        lv_obj_set_style_text_color(s_title_label, ui_color(th->text), 0);
    }
    if (s_badge_label) {
        lv_obj_set_style_text_color(s_badge_label, ui_color(th->accent), 0);
    }
    if (s_time_label) {
        lv_obj_set_style_text_color(s_time_label, ui_color(th->accent), 0);
    }
    if (s_time_len_label) {
        lv_obj_set_style_text_color(s_time_len_label, ui_color(th->text_dim), 0);
    }
    if (s_vol_label) {
        lv_obj_set_style_text_color(s_vol_label, ui_color(th->accent), 0);
    }
    if (s_pl_hint) {
        lv_obj_set_style_text_color(s_pl_hint, ui_color(th->text_dim), 0);
    }
    if (s_progress_bar) {
        style_progress_bar(s_progress_bar);
    }
    for (int i = 0; i < 5; i++) {
        if (!s_lrc_labels[i]) {
            continue;
        }
        lv_obj_set_style_text_color(s_lrc_labels[i],
                                    ui_color(i == 2 ? th->text : th->text_dim), 0);
    }
    if (s_img_prev) {
        style_ctrl_icon(s_img_prev, ui_color(th->text));
    }
    if (s_img_next) {
        style_ctrl_icon(s_img_next, ui_color(th->text));
    }
    player_page_set_playing(s_playing);
}

static lv_obj_t *create_ctrl_img(lv_obj_t *parent, const lv_img_dsc_t *src)
{
    lv_obj_t *img = lv_img_create(parent);
    lv_img_set_src(img, src);
    style_ctrl_icon(img, ui_color(ui_theme_get()->text));
    return img;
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
    ui_wallpaper_attach(scr);

    s_pl_top_bar = lv_obj_create(scr);
    lv_obj_set_size(s_pl_top_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(s_pl_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(s_pl_top_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_pl_top_bar, 0, 0);
    lv_obj_clear_flag(s_pl_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_pl_title_bar = lv_obj_create(scr);
    lv_obj_set_size(s_pl_title_bar, sw - 4, PL_TITLE_H);
    lv_obj_set_pos(s_pl_title_bar, 2, PL_TITLE_Y);
    lv_obj_set_style_bg_color(s_pl_title_bar, ui_color(th->panel), 0);
    lv_obj_set_style_border_color(s_pl_title_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_pl_title_bar, 1, 0);
    lv_obj_set_style_radius(s_pl_title_bar, 3, 0);
    lv_obj_set_style_pad_hor(s_pl_title_bar, 3, 0);
    lv_obj_set_style_pad_ver(s_pl_title_bar, 0, 0);
    lv_obj_clear_flag(s_pl_title_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* Single-line full-width marquee title only. */
    s_title_label = lv_label_create(s_pl_title_bar);
    lv_obj_set_width(s_title_label, sw - 12);
    lv_label_set_long_mode(s_title_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(s_title_label, s_font, 0);
    lv_obj_set_style_text_color(s_title_label, ui_color(th->text), 0);
    lv_obj_align(s_title_label, LV_ALIGN_LEFT_MID, 0, 0);

    /* Track index not shown on title bar (kept for API, hidden). */
    s_badge_label = lv_label_create(s_pl_title_bar);
    lv_obj_add_flag(s_badge_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(s_badge_label, s_font, 0);
    lv_obj_set_style_text_color(s_badge_label, ui_color(th->accent), 0);

    /* MuseCube-style 5-line karaoke panel */
    s_lrc_panel = lv_obj_create(scr);
    lv_obj_set_size(s_lrc_panel, sw - 4, PL_LRC_H);
    lv_obj_set_pos(s_lrc_panel, 2, PL_LRC_Y);
    lv_obj_set_style_bg_color(s_lrc_panel, ui_color(th->panel), 0);
    lv_obj_set_style_bg_opa(s_lrc_panel, LV_OPA_60, 0);
    lv_obj_set_style_border_color(s_lrc_panel, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_lrc_panel, 1, 0);
    lv_obj_set_style_radius(s_lrc_panel, 3, 0);
    lv_obj_set_style_pad_all(s_lrc_panel, 1, 0);
    lv_obj_clear_flag(s_lrc_panel, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 5; i++) {
        s_lrc_labels[i] = lv_label_create(s_lrc_panel);
        lv_obj_set_width(s_lrc_labels[i], sw - 12);
        lv_label_set_long_mode(s_lrc_labels[i], LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(s_lrc_labels[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(s_lrc_labels[i], s_font, 0);
        lv_obj_set_style_pad_all(s_lrc_labels[i], 0, 0);
        lv_obj_set_style_text_color(s_lrc_labels[i],
                                    ui_color(i == 2 ? th->text : th->text_dim), 0);
        lv_label_set_text(s_lrc_labels[i], "");
    }
    lv_obj_align(s_lrc_labels[2], LV_ALIGN_CENTER, 0, 0);
    lv_obj_align_to(s_lrc_labels[1], s_lrc_labels[2], LV_ALIGN_OUT_TOP_MID, 0, -2);
    lv_obj_align_to(s_lrc_labels[0], s_lrc_labels[1], LV_ALIGN_OUT_TOP_MID, 0, -2);
    lv_obj_align_to(s_lrc_labels[3], s_lrc_labels[2], LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
    lv_obj_align_to(s_lrc_labels[4], s_lrc_labels[3], LV_ALIGN_OUT_BOTTOM_MID, 0, 2);

    lv_obj_t *prog_row = lv_obj_create(scr);
    lv_obj_set_size(prog_row, sw - 4, PL_PROG_H);
    lv_obj_set_pos(prog_row, 2, PL_PROG_Y);
    lv_obj_set_style_bg_opa(prog_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(prog_row, 0, 0);
    lv_obj_set_style_pad_all(prog_row, 0, 0);
    lv_obj_clear_flag(prog_row, LV_OBJ_FLAG_SCROLLABLE);

    s_time_label = lv_label_create(prog_row);
    lv_obj_set_width(s_time_label, 36);
    lv_label_set_long_mode(s_time_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_time_label, s_font, 0);
    lv_obj_set_style_text_color(s_time_label, ui_color(th->accent), 0);
    lv_obj_align(s_time_label, LV_ALIGN_LEFT_MID, 0, 0);
    lv_label_set_text(s_time_label, "0:00");

    s_time_len_label = lv_label_create(prog_row);
    lv_obj_set_width(s_time_len_label, 36);
    lv_label_set_long_mode(s_time_len_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_time_len_label, s_font, 0);
    lv_obj_set_style_text_color(s_time_len_label, ui_color(th->text_dim), 0);
    lv_obj_set_style_text_align(s_time_len_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(s_time_len_label, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_label_set_text(s_time_len_label, "0:00");

    s_progress_bar = lv_bar_create(prog_row);
    lv_obj_set_size(s_progress_bar, sw - 84, 4);
    lv_obj_align(s_progress_bar, LV_ALIGN_CENTER, 0, 0);
    lv_bar_set_range(s_progress_bar, 0, 100);
    lv_bar_set_value(s_progress_bar, 0, LV_ANIM_OFF);
    style_progress_bar(s_progress_bar);

    lv_obj_t *ctrl = lv_obj_create(scr);
    lv_obj_set_size(ctrl, sw - 4, PL_CTRL_H);
    lv_obj_set_pos(ctrl, 2, PL_CTRL_Y);
    lv_obj_set_style_bg_opa(ctrl, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ctrl, 0, 0);
    lv_obj_set_style_pad_all(ctrl, 0, 0);
    lv_obj_clear_flag(ctrl, LV_OBJ_FLAG_SCROLLABLE);

    s_img_prev = create_ctrl_img(ctrl, &music_prev);
    lv_obj_align(s_img_prev, LV_ALIGN_LEFT_MID, 8, 0);

    s_play_btn_img = create_ctrl_img(ctrl, &music_play);
    lv_obj_align(s_play_btn_img, LV_ALIGN_CENTER, 0, 0);

    s_img_next = create_ctrl_img(ctrl, &music_next);
    lv_obj_align(s_img_next, LV_ALIGN_RIGHT_MID, -8, 0);

    s_pl_bottom = lv_obj_create(scr);
    lv_obj_set_size(s_pl_bottom, sw - 4, PL_BOTTOM_H);
    lv_obj_set_pos(s_pl_bottom, 2, PL_BOTTOM_Y);
    lv_obj_set_style_bg_color(s_pl_bottom, ui_color(th->panel), 0);
    lv_obj_set_style_border_width(s_pl_bottom, 0, 0);
    lv_obj_set_style_radius(s_pl_bottom, 2, 0);
    lv_obj_set_style_pad_hor(s_pl_bottom, 3, 0);
    lv_obj_clear_flag(s_pl_bottom, LV_OBJ_FLAG_SCROLLABLE);

    s_vol_label = lv_label_create(s_pl_bottom);
    lv_obj_set_style_text_font(s_vol_label, s_font, 0);
    lv_obj_set_style_text_color(s_vol_label, ui_color(th->accent), 0);
    lv_obj_align(s_vol_label, LV_ALIGN_LEFT_MID, 0, 0);

    s_pl_hint = lv_label_create(s_pl_bottom);
    lv_label_set_text(s_pl_hint, "Hold B:list");
    lv_obj_set_style_text_font(s_pl_hint, s_font, 0);
    lv_obj_set_style_text_color(s_pl_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_pl_hint, LV_ALIGN_RIGHT_MID, 0, 0);

    s_pl_bot_bar = lv_obj_create(scr);
    lv_obj_set_size(s_pl_bot_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(s_pl_bot_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(s_pl_bot_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(s_pl_bot_bar, 0, 0);
    lv_obj_clear_flag(s_pl_bot_bar, LV_OBJ_FLAG_SCROLLABLE);

    return scr;
}

void player_page_build(const lv_font_t *font)
{
    s_font = font;
    s_playing = false;
    s_display_track = UINT32_MAX;
    s_lrc_open = false;
    s_last_lrc_index = -2;
    s_last_music_name[0] = '\0';
    memset(&s_lrc, 0, sizeof(s_lrc));
    s_scr = create_screen();
    s_sec_timer = lv_timer_create(ui_timer_cb, UI_TICK_MS, NULL);
    lv_timer_pause(s_sec_timer);
    player_page_sync();
}

void player_page_enter(void)
{
    (void)apps_music_catalog_acquire();
    apply_theme();
    lv_scr_load(s_scr);
    /* B still held from list select / long-press open must not toggle on release. */
    if (gpio_get_level(XIAOMIAO_PIN_KEY_B) == 0) {
        s_b_down = true;
        s_b_long = true;
        s_b_down_us = esp_timer_get_time();
    } else {
        s_b_down = false;
        s_b_long = false;
        s_b_down_us = 0;
    }
    player_page_sync();
}

void player_page_update(void)
{
    player_poll_lr_keys();

    /* Next/Prev while playing updates the index asynchronously in Music_Task —
     * catch the change here so title/lyrics refresh even if the flag is missed. */
    uint32_t id = apps_music_current_track();
    if (id != s_display_track) {
        player_page_sync();
        return;
    }

    /* Catch Prepare→Playing / late start without requiring re-enter.
     * Progress/lyrics stay on the LVGL timer once playing is true. */
    bool playing = apps_music_is_playing();
    if (playing == s_playing) {
        return;
    }
    player_page_set_playing(playing);
    if (s_sec_timer) {
        if (playing) {
            lv_timer_set_period(s_sec_timer, UI_TICK_MS);
            lv_timer_resume(s_sec_timer);
        } else if (!apps_music_is_paused()) {
            lv_timer_pause(s_sec_timer);
        }
    }
    update_player_time();
}

void player_page_exit(void)
{
    s_lr_down = false;
    s_lr_long = false;
    s_lr_dir = 0;
    s_left_hist = 0;
    s_right_hist = 0;
    s_b_down = false;
    s_b_long = false;
    s_b_down_us = 0;
    if (s_sec_timer) {
        lv_timer_pause(s_sec_timer);
    }
    /* Free lyric buffers while list/menu is shown — avoids SD contention
     * during list browse and reclaims heap for BT / decode. */
    player_page_release_lrc();
    uint32_t next = page_get_next();
    if (next != PAGE_PLAYER && next != PAGE_LIST) {
        apps_music_catalog_release();
    }
}

void player_page_release_lrc(void)
{
    lrc_close();
    lrc_clear_labels(NULL);
    s_display_track = UINT32_MAX;
    s_last_music_name[0] = '\0';
}

void player_page_sync(void)
{
    uint32_t id = apps_music_current_track();
    const char *title = apps_music_get_title(id);
    const char *fname = apps_music_get_filename(id);

    /* Reload LRC when track changes (compare full filename, not truncated title). */
    bool track_changed = (id != s_display_track);
    if (fname) {
        track_changed = track_changed
            || (strncmp(s_last_music_name, fname, sizeof(s_last_music_name)) != 0);
    } else if (s_last_music_name[0] != '\0') {
        track_changed = true;
    }

    if (track_changed) {
        s_display_track = id;
        if (fname) {
            strncpy(s_last_music_name, fname, sizeof(s_last_music_name) - 1);
            s_last_music_name[sizeof(s_last_music_name) - 1] = '\0';
        } else {
            s_last_music_name[0] = '\0';
        }
        load_music_resources(id);
    }

    player_page_set_title(title);
    player_page_set_track_index(id + 1, apps_music_track_count());
    update_player_time();
    player_page_set_playing(apps_music_is_playing());
    player_page_set_volume(audio_sink_get_volume_pct());

    if (s_title_label) {
        lv_label_set_long_mode(s_title_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_width(s_title_label, LV_HOR_RES - 12);
    }

    if (apps_music_is_playing()) {
        if (s_sec_timer) {
            lv_timer_set_period(s_sec_timer, UI_TICK_MS);
            lv_timer_resume(s_sec_timer);
        }
    } else if (s_sec_timer) {
        lv_timer_pause(s_sec_timer);
    }
}

void player_page_on_key(uint32_t key)
{
    switch (key) {
    case LV_KEY_UP:
        audio_sink_volume_up();
        player_page_set_volume(audio_sink_get_volume_pct());
        break;
    case LV_KEY_DOWN:
        audio_sink_volume_down();
        player_page_set_volume(audio_sink_get_volume_pct());
        break;
    case LV_KEY_LEFT:
    case LV_KEY_RIGHT:
        /* Handled in player_poll_lr_keys(): short=prev/next, long=seek. */
        break;
    case LV_KEY_ENTER:
        /* Handled in player_poll_lr_keys(): short=play/pause, long=list. */
        break;
    case LV_KEY_ESC:
        /* A → menu: if paused, free decoder + I2S until next play. */
        if (apps_music_is_paused()) {
            apps_music_release_paused_resources();
        }
        page_back();
        break;
    default:
        break;
    }
}

void player_page_set_title(const char *title)
{
    if (s_title_label) {
        lv_label_set_text(s_title_label, title ? title : "No Music");
    }
}

void player_page_set_track_index(uint32_t one_based, uint32_t total)
{
    if (s_badge_label) {
        lv_label_set_text_fmt(s_badge_label, "%lu / %lu",
                              (unsigned long)one_based,
                              (unsigned long)total);
    }
}

void player_page_set_time(uint32_t cur_sec, uint32_t total_sec)
{
    char cur[TIME_STR_BUF_SIZE];
    char total[TIME_STR_BUF_SIZE];

    if (total_sec > 0) {
        if (cur_sec > total_sec) {
            cur_sec = total_sec;
        }
        snprintf(cur, sizeof(cur), "%lu:%02lu",
                 (unsigned long)(cur_sec / 60), (unsigned long)(cur_sec % 60));
        snprintf(total, sizeof(total), "%lu:%02lu",
                 (unsigned long)(total_sec / 60), (unsigned long)(total_sec % 60));
    } else {
        snprintf(cur, sizeof(cur), "0:00");
        snprintf(total, sizeof(total), "--:--");
    }

    if (s_time_label) {
        lv_label_set_text(s_time_label, cur);
    }
    if (s_time_len_label) {
        lv_label_set_text(s_time_len_label, total);
    }
    if (s_progress_bar) {
        int pct = 0;
        if (total_sec > 0) {
            pct = (int)((cur_sec * PERCENT_MAX) / total_sec);
            if (pct > 100) {
                pct = 100;
            }
        }
        lv_bar_set_value(s_progress_bar, pct, LV_ANIM_OFF);
    }
}

void player_page_set_playing(bool playing)
{
    s_playing = playing;
    if (!s_play_btn_img) {
        return;
    }
    lv_img_set_src(s_play_btn_img, playing ? &music_pause : &music_play);
    style_ctrl_icon(s_play_btn_img, ui_color(ui_theme_get()->text));
}

void player_page_set_volume(int pct)
{
    (void)pct;
    if (s_vol_label) {
        lv_label_set_text_fmt(s_vol_label, "Vol %d/8", audio_sink_get_volume_level());
    }
}

static void player_page_init(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    player_page_enter();
}

const page_interface_t page_player_interface = {
    .id = PAGE_PLAYER,
    .init = player_page_init,
    .update = player_page_update,
    .exit = player_page_exit,
};
