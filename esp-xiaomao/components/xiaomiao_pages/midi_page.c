#include "midi_page.h"

#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_MIDI

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_i18n.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "key_lock.h"
#include "lv_port_disp.h"
#include "lvgl.h"
#include "midi.h"
#include "music_icons.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_file_util.h"
#include "sd_required_page.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"
#include "esp_random.h"

#define MIDI_LIST_ROWS 5
#define MIDI_ROW_H     18
#define MIDI_LIST_Y    20

#define UI_TOP_ACC_H   2
#define PL_TITLE_Y     2
#define PL_TITLE_H     16
#define PL_INFO_Y      20
#define PL_INFO_H      54
#define PL_PROG_Y      74
#define PL_PROG_H      12
#define PL_CTRL_Y      87
#define PL_CTRL_H      22
#define PL_BOTTOM_Y    110
#define PL_BOTTOM_H    14
#define UI_TICK_MS     500

#define B_LONG_MS          800
#define A_LONG_MS          800
#define B_MIN_PRESS_MS     50
#define TOGGLE_DEBOUNCE_MS 280
#define LR_MIN_PRESS_MS    80
#define LR_STABLE_MASK     0x1Fu
#define LR_STABLE_NEED     4

#define PRAC_KEYS 6
#define PRAC_VEL  0.8f

typedef enum {
    MIDI_MODE_SF2 = 0,
    MIDI_MODE_LOAD_SF2,
    MIDI_MODE_LOAD_MID,
    MIDI_MODE_HUB,
    MIDI_MODE_LIST,
    MIDI_MODE_PLAY,
    MIDI_MODE_PRACTICE,
    MIDI_MODE_BT_BLOCKED,
} midi_mode_t;

typedef enum {
    PRAC_MODE_FREE = 0,
    PRAC_MODE_FOLLOW,
} prac_mode_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_list_root;
static lv_obj_t *s_player_root;
static lv_obj_t *s_practice_root;

static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_hint;
static lv_obj_t *s_status;
static lv_obj_t *s_rows[MIDI_LIST_ROWS];
static lv_obj_t *s_labels[MIDI_LIST_ROWS];

static lv_obj_t *s_title_label;
static lv_obj_t *s_info_labels[3];
static lv_obj_t *s_time_label;
static lv_obj_t *s_time_len_label;
static lv_obj_t *s_progress_bar;
static lv_obj_t *s_play_btn_img;
static lv_obj_t *s_img_prev;
static lv_obj_t *s_img_next;
static lv_obj_t *s_vol_label;
static lv_obj_t *s_pl_hint;
static lv_timer_t *s_ui_timer;

static lv_obj_t *s_prac_title;
static lv_obj_t *s_prac_mode_lbl;
static lv_obj_t *s_prac_score_lbl;
static lv_obj_t *s_prac_pads[PRAC_KEYS];
static lv_obj_t *s_prac_pad_lbls[PRAC_KEYS];
static lv_obj_t *s_prac_hint;

static const lv_font_t *s_font;

static midi_mode_t s_mode;
static sd_file_entry_t *s_entries;
static int s_count;
static uint32_t s_sel;
static uint32_t s_list_top;

static char s_play_name[SD_FILE_NAME_MAX];
static char s_play_sf2[SD_FILE_NAME_MAX];
static char s_status_msg[160];

static bool s_lr_down;
static bool s_lr_long;
static int s_lr_dir;
static int64_t s_lr_down_us;
static uint8_t s_left_hist;
static uint8_t s_right_hist;
static int64_t s_last_toggle_us;
static bool s_b_down;
static bool s_b_long;
static int64_t s_b_down_us;

/* Practice */
static prac_mode_t s_prac_mode;
static int s_prac_score;
static int s_prac_target; /* 0..5 */
static bool s_prac_pressed[PRAC_KEYS];
static bool s_prac_a_down;
static bool s_prac_a_long;
static int64_t s_prac_a_down_us;
static bool s_prac_b_down;
static bool s_prac_b_long;
static int64_t s_prac_b_down_us;
static bool s_prac_flash_wrong;
static int64_t s_prac_flash_until_us;

/* L Dn Up R B A → C4 D4 E4 F4 G4 A4 */
static const int s_prac_notes[PRAC_KEYS] = { 60, 62, 64, 65, 67, 69 };
static const char *s_prac_solfege[PRAC_KEYS] = { "Do", "Re", "Mi", "Fa", "Sol", "La" };
static const char *s_prac_keytag[PRAC_KEYS] = { "L", "Dn", "Up", "R", "B", "A" };
static const int s_prac_gpios[PRAC_KEYS] = {
    XIAOMIAO_PIN_KEY_LEFT,
    XIAOMIAO_PIN_KEY_DOWN,
    XIAOMIAO_PIN_KEY_UP,
    XIAOMIAO_PIN_KEY_RIGHT,
    XIAOMIAO_PIN_KEY_B,
    XIAOMIAO_PIN_KEY_A,
};

static void strip_ext(char *name)
{
    char *dot = strrchr(name, '.');
    if (dot) {
        *dot = '\0';
    }
}

static void free_entries(void)
{
    free(s_entries);
    s_entries = NULL;
    s_count = 0;
    s_sel = 0;
    s_list_top = 0;
}

static void clamp_list_scroll(void)
{
    if (s_count <= 0) {
        s_sel = 0;
        s_list_top = 0;
        return;
    }
    if (s_sel >= (uint32_t)s_count) {
        s_sel = (uint32_t)s_count - 1;
    }
    uint32_t max_top = (uint32_t)s_count > MIDI_LIST_ROWS
        ? (uint32_t)s_count - MIDI_LIST_ROWS
        : 0;
    if (s_list_top > max_top) {
        s_list_top = max_top;
    }
    if (s_sel < s_list_top) {
        s_list_top = s_sel;
    } else if (s_sel >= s_list_top + MIDI_LIST_ROWS) {
        s_list_top = s_sel - MIDI_LIST_ROWS + 1;
    }
}

static void scan_list(const char *dir, const char *ext)
{
    free_entries();
    s_count = sd_scan_files_alloc(dir, ext, &s_entries);
    if (s_count < 0) {
        s_count = 0;
    }
    clamp_list_scroll();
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

static lv_obj_t *create_ctrl_img(lv_obj_t *parent, const lv_img_dsc_t *src)
{
    lv_obj_t *img = lv_img_create(parent);
    lv_img_set_src(img, src);
    style_ctrl_icon(img, ui_color(ui_theme_get()->text));
    return img;
}

static void format_time(char *buf, size_t len, uint32_t ms)
{
    uint32_t sec = ms / 1000u;
    snprintf(buf, len, "%lu:%02lu",
             (unsigned long)(sec / 60u), (unsigned long)(sec % 60u));
}

static void player_set_time(uint32_t cur_ms, uint32_t total_ms)
{
    char cur[12];
    char total[12];

    if (total_ms > 0) {
        if (cur_ms > total_ms) {
            cur_ms = total_ms;
        }
        format_time(cur, sizeof(cur), cur_ms);
        format_time(total, sizeof(total), total_ms);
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
        if (total_ms > 0) {
            pct = (int)((cur_ms * 100u) / total_ms);
            if (pct > 100) {
                pct = 100;
            }
        }
        lv_bar_set_value(s_progress_bar, pct, LV_ANIM_OFF);
    }
}

static void player_set_playing_icon(bool playing)
{
    if (!s_play_btn_img) {
        return;
    }
    lv_img_set_src(s_play_btn_img, playing ? &music_pause : &music_play);
    style_ctrl_icon(s_play_btn_img, ui_color(ui_theme_get()->text));
}

static void player_set_volume(void)
{
    if (s_vol_label) {
        lv_label_set_text_fmt(s_vol_label, "Vol %d/8", audio_sink_get_volume_level());
    }
}

static void format_note_name(char *buf, size_t len, int key)
{
    static const char *names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    if (key < 0 || key > 127 || len < 4) {
        if (len) {
            buf[0] = '\0';
        }
        return;
    }
    snprintf(buf, len, "%s%d", names[key % 12], (key / 12) - 1);
}

static void player_update_notes(void)
{
    uint8_t keys[12];
    int n = midi_get_active_notes(keys, (int)(sizeof(keys) / sizeof(keys[0])));
    char line_mid[48];
    char line_hi[48];
    char line_lo[24];
    line_mid[0] = '\0';
    line_hi[0] = '\0';
    line_lo[0] = '\0';

    if (n <= 0) {
        if (s_info_labels[0]) {
            lv_label_set_text(s_info_labels[0], "");
        }
        if (s_info_labels[1]) {
            lv_label_set_text(s_info_labels[1], midi_is_paused() ? "Paused" : "—");
        }
        if (s_info_labels[2]) {
            char idx[24];
            if (s_count > 0) {
                snprintf(idx, sizeof(idx), "%lu / %lu",
                         (unsigned long)(s_sel + 1),
                         (unsigned long)s_count);
            } else {
                snprintf(idx, sizeof(idx), "- / -");
            }
            lv_label_set_text(s_info_labels[2], idx);
        }
        return;
    }

    /* Split notes across 2 lines if many; center gets the main set. */
    int mid_n = (n <= 6) ? n : (n + 1) / 2;
    size_t pos = 0;
    for (int i = 0; i < mid_n; i++) {
        char name[8];
        format_note_name(name, sizeof(name), keys[i]);
        int wrote = snprintf(line_mid + pos, sizeof(line_mid) - pos,
                             "%s%s", (pos ? " " : ""), name);
        if (wrote < 0) {
            break;
        }
        pos += (size_t)wrote;
        if (pos >= sizeof(line_mid) - 1) {
            break;
        }
    }
    pos = 0;
    for (int i = mid_n; i < n; i++) {
        char name[8];
        format_note_name(name, sizeof(name), keys[i]);
        int wrote = snprintf(line_hi + pos, sizeof(line_hi) - pos,
                             "%s%s", (pos ? " " : ""), name);
        if (wrote < 0) {
            break;
        }
        pos += (size_t)wrote;
        if (pos >= sizeof(line_hi) - 1) {
            break;
        }
    }
    snprintf(line_lo, sizeof(line_lo), "%d notes", n);

    if (s_info_labels[0]) {
        lv_label_set_text(s_info_labels[0], line_hi[0] ? line_hi : "");
    }
    if (s_info_labels[1]) {
        lv_label_set_text(s_info_labels[1], line_mid[0] ? line_mid : "—");
        lv_label_set_long_mode(s_info_labels[1], LV_LABEL_LONG_SCROLL_CIRCULAR);
    }
    if (s_info_labels[2]) {
        lv_label_set_text(s_info_labels[2], line_lo);
    }
}

static void player_sync_ui(void)
{
    char title[SD_FILE_NAME_MAX];

    strncpy(title, s_play_name, sizeof(title) - 1);
    title[sizeof(title) - 1] = '\0';
    strip_ext(title);

    if (s_title_label) {
        lv_label_set_text(s_title_label, title[0] ? title : "-");
    }

    player_update_notes();
    player_set_time(midi_get_position_ms(), midi_get_duration_ms());
    player_set_playing_icon(midi_is_playing() && !midi_is_paused());
    player_set_volume();
}

static void show_list_ui(void)
{
    if (s_list_root) {
        lv_obj_clear_flag(s_list_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_player_root) {
        lv_obj_add_flag(s_player_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_practice_root) {
        lv_obj_add_flag(s_practice_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_ui_timer) {
        lv_timer_pause(s_ui_timer);
    }
}

static void show_player_ui(void)
{
    if (s_list_root) {
        lv_obj_add_flag(s_list_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_practice_root) {
        lv_obj_add_flag(s_practice_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_player_root) {
        lv_obj_clear_flag(s_player_root, LV_OBJ_FLAG_HIDDEN);
    }
    player_sync_ui();
    if (s_ui_timer) {
        lv_timer_set_period(s_ui_timer, UI_TICK_MS);
        lv_timer_resume(s_ui_timer);
    }
}

static void show_practice_ui(void)
{
    if (s_list_root) {
        lv_obj_add_flag(s_list_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_player_root) {
        lv_obj_add_flag(s_player_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_practice_root) {
        lv_obj_clear_flag(s_practice_root, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_ui_timer) {
        lv_timer_pause(s_ui_timer);
    }
}

static void refresh_header(void)
{
    char buf[16];
    if (s_mode == MIDI_MODE_LOAD_SF2 || s_mode == MIDI_MODE_LOAD_MID) {
        lv_label_set_text(s_hdr_title,
                          s_mode == MIDI_MODE_LOAD_SF2 ? i18n_midi_sf2_title()
                                                       : i18n_midi_title());
        lv_label_set_text(s_hdr_pos, "");
        return;
    }
    if (s_mode == MIDI_MODE_HUB) {
        lv_label_set_text(s_hdr_title, i18n_midi_hub_title());
        lv_label_set_text(s_hdr_pos, "2");
        return;
    }
    lv_label_set_text(s_hdr_title,
                      s_mode == MIDI_MODE_SF2 ? i18n_midi_sf2_title()
                                              : i18n_midi_title());
    if (s_count <= 0) {
        lv_label_set_text(s_hdr_pos, "0/0");
    } else {
        snprintf(buf, sizeof(buf), "%lu/%lu",
                 (unsigned long)(s_sel + 1),
                 (unsigned long)s_count);
        lv_label_set_text(s_hdr_pos, buf);
    }
}

static void refresh_hub_list(void)
{
    const ui_theme_t *th = ui_theme_get();
    const char *items[2] = { i18n_midi_hub_songs(), i18n_midi_hub_practice() };

    show_list_ui();
    refresh_header();
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hint, i18n_midi_hub_hint());

    if (s_sel > 1) {
        s_sel = 1;
    }

    for (uint32_t r = 0; r < MIDI_LIST_ROWS; r++) {
        if (r >= 2) {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_label_set_text(s_labels[r], items[r]);
        lv_obj_set_width(s_labels[r], LV_HOR_RES - 24);
        lv_obj_clear_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
        if (r == s_sel) {
            lv_obj_add_state(s_rows[r], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[r], ui_color(th->panel_lite), 0);
        } else {
            lv_obj_clear_state(s_rows[r], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[r], ui_color(th->panel), 0);
        }
        lv_label_set_long_mode(s_labels[r], LV_LABEL_LONG_DOT);
    }
}

static void refresh_list(void)
{
    const ui_theme_t *th = ui_theme_get();

    if (s_mode == MIDI_MODE_HUB) {
        refresh_hub_list();
        return;
    }

    show_list_ui();
    refresh_header();

    if (s_mode == MIDI_MODE_LOAD_SF2 || s_mode == MIDI_MODE_LOAD_MID) {
        for (uint32_t i = 0; i < MIDI_LIST_ROWS; i++) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, s_status_msg);
        lv_label_set_text(s_hint,
                          s_mode == MIDI_MODE_LOAD_SF2 ? i18n_midi_hint_sf2()
                                                       : i18n_midi_hint_play());
        return;
    }

    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hint,
                      s_mode == MIDI_MODE_SF2 ? i18n_midi_hint_sf2()
                                              : i18n_midi_hint_list());

    if (s_count <= 0) {
        for (uint32_t i = 0; i < MIDI_LIST_ROWS; i++) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status,
                          s_mode == MIDI_MODE_SF2 ? i18n_midi_no_sf2()
                                                  : i18n_midi_empty());
        return;
    }

    char selected_sf2[APP_MIDI_SF2_NAME_MAX];
    selected_sf2[0] = '\0';
    if (s_mode == MIDI_MODE_SF2) {
        app_prefs_midi_get_sf2(selected_sf2, sizeof(selected_sf2));
    }

    for (uint32_t r = 0; r < MIDI_LIST_ROWS; r++) {
        uint32_t idx = s_list_top + r;
        if (idx >= (uint32_t)s_count) {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        char label[SD_FILE_NAME_MAX + 4];
        strncpy(label, s_entries[idx].name, sizeof(label) - 1);
        label[sizeof(label) - 1] = '\0';
        if (s_mode == MIDI_MODE_SF2 && selected_sf2[0] &&
            strcmp(s_entries[idx].name, selected_sf2) == 0) {
            size_t n = strlen(label);
            if (n + 2 < sizeof(label)) {
                label[n] = '*';
                label[n + 1] = '\0';
            }
        }

        lv_label_set_text(s_labels[r], label);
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

static void enter_list_mode(void)
{
    lv_port_disp_set_active(true);
    s_mode = MIDI_MODE_LIST;
    scan_list(XIAOMIAO_MIDI_DIR, ".mid");
    refresh_list();
}

static void enter_hub_mode(void)
{
    lv_port_disp_set_active(true);
    midi_practice_end();
    s_mode = MIDI_MODE_HUB;
    s_sel = 0;
    s_list_top = 0;
    refresh_hub_list();
}

static void enter_sf2_mode(void)
{
    lv_port_disp_set_active(true);
    s_mode = MIDI_MODE_SF2;
    scan_list(XIAOMIAO_SOUNDFONT_DIR, ".sf2");

    char cur[APP_MIDI_SF2_NAME_MAX];
    app_prefs_midi_get_sf2(cur, sizeof(cur));
    if (cur[0] && s_entries) {
        for (int i = 0; i < s_count; i++) {
            if (strcmp(s_entries[i].name, cur) == 0) {
                s_sel = (uint32_t)i;
                break;
            }
        }
    }
    clamp_list_scroll();
    refresh_list();
}

static void enter_bt_blocked_mode(void)
{
    lv_port_disp_set_active(true);
    midi_practice_end();
    midi_release();
    s_mode = MIDI_MODE_BT_BLOCKED;
    show_list_ui();
    if (s_hdr_title) {
        lv_label_set_text(s_hdr_title, i18n_midi_title());
    }
    if (s_hdr_pos) {
        lv_label_set_text(s_hdr_pos, "");
    }
    for (uint32_t r = 0; r < MIDI_LIST_ROWS; r++) {
        if (s_rows[r]) {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
        }
    }
    strncpy(s_status_msg, i18n_midi_bt_blocked(), sizeof(s_status_msg) - 1);
    s_status_msg[sizeof(s_status_msg) - 1] = '\0';
    if (s_status) {
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, s_status_msg);
    }
    if (s_hint) {
        lv_label_set_text(s_hint, i18n_nav_hint());
    }
}

static void show_status_lines(const char *line1, const char *line2, const char *line3);
static bool start_play_index(uint32_t idx);
static void enter_list_mode(void);
static void enter_hub_mode(void);
static void enter_sf2_mode(void);
static void enter_practice_mode(void);
static void enter_bt_blocked_mode(void);
static void stop_play_to_list(void);
static void show_player_ui(void);
static void refresh_list(void);
static void practice_refresh_pads(void);
static void practice_pick_target(void);

static void show_status_lines(const char *line1, const char *line2, const char *line3)
{
    char a[28];
    char b[28];
    strncpy(a, line1 ? line1 : "", sizeof(a) - 1);
    a[sizeof(a) - 1] = '\0';
    strip_ext(a);
    strncpy(b, line2 ? line2 : "", sizeof(b) - 1);
    b[sizeof(b) - 1] = '\0';
    strip_ext(b);
    snprintf(s_status_msg, sizeof(s_status_msg), "%s\n%s\n%s",
             a[0] ? a : "-",
             b[0] ? b : "-",
             line3 ? line3 : "");
}

static void start_load_selected_sf2(void)
{
    if (s_sel >= (uint32_t)s_count || !s_entries) {
        return;
    }

    char sf2_path[SD_FILE_PATH_MAX];
    sd_file_make_path(sf2_path, sizeof(sf2_path),
                      XIAOMIAO_SOUNDFONT_DIR, s_entries[s_sel].name);
    app_prefs_midi_set_sf2(s_entries[s_sel].name);

    strncpy(s_play_sf2, s_entries[s_sel].name, sizeof(s_play_sf2) - 1);
    s_play_sf2[sizeof(s_play_sf2) - 1] = '\0';

    show_status_lines(s_play_sf2, "", i18n_midi_loading());
    s_mode = MIDI_MODE_LOAD_SF2;
    refresh_list();

    midi_err_t err = midi_load_sf2(sf2_path);
    if (err == MIDI_OK && midi_sf2_ready()) {
        enter_hub_mode();
        return;
    }
    if (err != MIDI_OK) {
        show_status_lines(s_play_sf2, "", i18n_midi_load_fail());
        refresh_list();
    }
}

static void stop_play_to_list(void)
{
    /* Keep audio running like music→list; only switch UI. */
    lv_port_disp_set_active(true);
    s_mode = MIDI_MODE_LIST;
    scan_list(XIAOMIAO_MIDI_DIR, ".mid");
    /* Keep selection on current track if still present. */
    if (s_play_name[0] && s_entries) {
        for (int i = 0; i < s_count; i++) {
            if (strcmp(s_entries[i].name, s_play_name) == 0) {
                s_sel = (uint32_t)i;
                break;
            }
        }
    }
    clamp_list_scroll();
    refresh_list();
}

static void return_to_player_ui(void)
{
    if (!midi_is_playing() && !midi_is_paused()) {
        enter_list_mode();
        return;
    }
    s_mode = MIDI_MODE_PLAY;
    show_player_ui();
}

static void ensure_mid_playlist(void)
{
    /* PLAY/next must use .mid entries — never the SF2 list leftover. */
    if (s_mode == MIDI_MODE_SF2 || s_mode == MIDI_MODE_LOAD_SF2) {
        return;
    }
    /* Rescan if empty or we somehow still point at non-mid names. */
    bool need = (s_count <= 0 || !s_entries);
    if (!need && s_play_name[0]) {
        need = true;
        for (int i = 0; i < s_count; i++) {
            if (strcmp(s_entries[i].name, s_play_name) == 0) {
                need = false;
                break;
            }
        }
    }
    if (!need) {
        return;
    }

    uint32_t keep_sel = s_sel;
    char keep_name[SD_FILE_NAME_MAX];
    strncpy(keep_name, s_play_name, sizeof(keep_name) - 1);
    keep_name[sizeof(keep_name) - 1] = '\0';

    free_entries();
    s_count = sd_scan_files_alloc(XIAOMIAO_MIDI_DIR, ".mid", &s_entries);
    if (s_count < 0) {
        s_count = 0;
    }
    s_sel = 0;
    if (keep_name[0] && s_entries) {
        for (int i = 0; i < s_count; i++) {
            if (strcmp(s_entries[i].name, keep_name) == 0) {
                s_sel = (uint32_t)i;
                break;
            }
        }
    } else if (keep_sel < (uint32_t)s_count) {
        s_sel = keep_sel;
    }
    clamp_list_scroll();
}

static bool start_play_index(uint32_t idx)
{
    ensure_mid_playlist();
    if (!s_entries || s_count <= 0 || idx >= (uint32_t)s_count) {
        return false;
    }
    if (!midi_sf2_ready()) {
        enter_sf2_mode();
        return false;
    }

    s_sel = idx;
    clamp_list_scroll();

    char mid_path[SD_FILE_PATH_MAX];
    sd_file_make_path(mid_path, sizeof(mid_path), XIAOMIAO_MIDI_DIR, s_entries[s_sel].name);

    strncpy(s_play_name, s_entries[s_sel].name, sizeof(s_play_name) - 1);
    s_play_name[sizeof(s_play_name) - 1] = '\0';

    midi_stop();

    /* Stay on player UI — do not show SF2 loading screen when changing tracks. */
    s_mode = MIDI_MODE_PLAY;
    show_player_ui();
    if (s_info_labels[1]) {
        lv_label_set_text(s_info_labels[1], i18n_midi_loading_mid());
    }

    midi_err_t err = midi_play_file(mid_path);
    if (err != MIDI_OK) {
        show_status_lines(s_play_name, s_play_sf2, i18n_midi_load_fail());
        s_mode = MIDI_MODE_LIST;
        refresh_list();
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, s_status_msg);
        return false;
    }
    return true;
}

static void start_play_selected(void)
{
    (void)start_play_index(s_sel);
}

static void play_prev_track(void)
{
    if (s_count <= 0) {
        return;
    }
    uint32_t idx = (s_sel > 0) ? (s_sel - 1) : (uint32_t)(s_count - 1);
    (void)start_play_index(idx);
}

static void play_next_track(void)
{
    if (s_count <= 0) {
        return;
    }
    uint32_t idx = (s_sel + 1 < (uint32_t)s_count) ? (s_sel + 1) : 0;
    (void)start_play_index(idx);
}

static void practice_pick_target(void)
{
    int next = (int)(esp_random() % PRAC_KEYS);
    if (PRAC_KEYS > 1 && next == s_prac_target) {
        next = (next + 1) % PRAC_KEYS;
    }
    s_prac_target = next;
}

static void practice_refresh_pads(void)
{
    const ui_theme_t *th = ui_theme_get();
    const int64_t now = esp_timer_get_time();
    if (s_prac_flash_wrong && now >= s_prac_flash_until_us) {
        s_prac_flash_wrong = false;
    }

    if (s_prac_mode_lbl) {
        lv_label_set_text(s_prac_mode_lbl,
                          s_prac_mode == PRAC_MODE_FOLLOW ? i18n_midi_prac_follow()
                                                          : i18n_midi_prac_free());
    }
    if (s_prac_score_lbl) {
        if (s_prac_mode == PRAC_MODE_FOLLOW) {
            lv_label_set_text_fmt(s_prac_score_lbl, "Score %d", s_prac_score);
        } else {
            lv_label_set_text(s_prac_score_lbl, s_play_sf2[0] ? s_play_sf2 : "SF2");
        }
    }

    for (int i = 0; i < PRAC_KEYS; i++) {
        if (!s_prac_pads[i]) {
            continue;
        }
        bool lit = s_prac_pressed[i];
        bool target = (s_prac_mode == PRAC_MODE_FOLLOW && i == s_prac_target);
        /* Idle / pressed / target / wrong need strong contrast on 160x128. */
        lv_color_t bg = ui_color(th->panel);
        lv_color_t fg = ui_color(th->text);
        lv_color_t border = ui_color(th->accent);
        if (s_prac_flash_wrong && lit) {
            bg = lv_color_hex(0xE53935);
            fg = lv_color_hex(0xFFFFFF);
            border = lv_color_hex(0xFFCDD2);
        } else if (lit) {
            bg = ui_color(th->accent);
            fg = ui_color(th->bg);
            border = ui_color(th->accent);
        } else if (target) {
            bg = lv_color_hex(0xFFEA00);
            fg = lv_color_hex(0x1A1A1A);
            border = lv_color_hex(0xFFFFFF);
        }
        lv_obj_set_style_bg_color(s_prac_pads[i], bg, 0);
        lv_obj_set_style_border_color(s_prac_pads[i], border, 0);
        lv_obj_set_style_border_width(s_prac_pads[i], target ? 2 : 1, 0);
        if (s_prac_pad_lbls[i]) {
            char buf[24];
            snprintf(buf, sizeof(buf), "%s\n%s", s_prac_solfege[i], s_prac_keytag[i]);
            lv_label_set_text(s_prac_pad_lbls[i], buf);
            lv_obj_set_style_text_color(s_prac_pad_lbls[i], fg, 0);
        }
    }
}

static void enter_practice_mode(void)
{
    if (!midi_sf2_ready()) {
        enter_sf2_mode();
        return;
    }

    midi_err_t err = midi_practice_begin();
    if (err != MIDI_OK) {
        show_status_lines(s_play_sf2, "", i18n_midi_load_fail());
        enter_hub_mode();
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, s_status_msg);
        return;
    }

    s_mode = MIDI_MODE_PRACTICE;
    s_prac_mode = PRAC_MODE_FREE;
    s_prac_score = 0;
    s_prac_target = 0;
    s_prac_flash_wrong = false;
    memset(s_prac_pressed, 0, sizeof(s_prac_pressed));
    s_prac_a_down = s_prac_b_down = false;
    s_prac_a_long = s_prac_b_long = false;
    practice_pick_target();

    show_practice_ui();
    if (s_prac_title) {
        lv_label_set_text(s_prac_title, i18n_midi_hub_practice());
    }
    if (s_prac_hint) {
        lv_label_set_text(s_prac_hint, i18n_midi_prac_hint());
    }
    practice_refresh_pads();
}

static void leave_practice_to_hub(void)
{
    for (int i = 0; i < PRAC_KEYS; i++) {
        if (s_prac_pressed[i]) {
            midi_practice_note_off(s_prac_notes[i]);
            s_prac_pressed[i] = false;
        }
    }
    midi_practice_end();
    enter_hub_mode();
}

static void practice_on_key_down(int idx)
{
    if (idx < 0 || idx >= PRAC_KEYS || s_prac_pressed[idx]) {
        return;
    }
    s_prac_pressed[idx] = true;
    midi_practice_note_on(s_prac_notes[idx], PRAC_VEL);

    if (s_prac_mode == PRAC_MODE_FOLLOW) {
        if (idx == s_prac_target) {
            s_prac_score++;
            practice_pick_target();
            s_prac_flash_wrong = false;
        } else {
            s_prac_flash_wrong = true;
            s_prac_flash_until_us = esp_timer_get_time() + 200000;
        }
    }
    practice_refresh_pads();
}

static void practice_on_key_up(int idx)
{
    if (idx < 0 || idx >= PRAC_KEYS || !s_prac_pressed[idx]) {
        return;
    }
    s_prac_pressed[idx] = false;
    midi_practice_note_off(s_prac_notes[idx]);
    practice_refresh_pads();
}

static void midi_poll_practice_keys(void)
{
    if (key_lock_is_locked()) {
        return;
    }

    const int64_t now = esp_timer_get_time();
    bool raw[PRAC_KEYS];
    for (int i = 0; i < PRAC_KEYS; i++) {
        raw[i] = (gpio_get_level(s_prac_gpios[i]) == 0);
    }

    /* Long-press A / B handled before note on/off for those keys. */
    if (raw[5]) { /* A */
        if (!s_prac_a_down) {
            s_prac_a_down = true;
            s_prac_a_long = false;
            s_prac_a_down_us = now;
        } else if (!s_prac_a_long
                   && (now - s_prac_a_down_us) >= ((int64_t)A_LONG_MS * 1000)) {
            s_prac_a_long = true;
            if (s_prac_pressed[5]) {
                practice_on_key_up(5);
            }
            leave_practice_to_hub();
            return;
        }
    } else if (s_prac_a_down) {
        if (s_prac_pressed[5]) {
            practice_on_key_up(5);
        }
        s_prac_a_down = false;
        s_prac_a_long = false;
    }

    if (raw[4]) { /* B */
        if (!s_prac_b_down) {
            s_prac_b_down = true;
            s_prac_b_long = false;
            s_prac_b_down_us = now;
        } else if (!s_prac_b_long
                   && (now - s_prac_b_down_us) >= ((int64_t)B_LONG_MS * 1000)) {
            s_prac_b_long = true;
            if (s_prac_pressed[4]) {
                practice_on_key_up(4);
            }
            s_prac_mode = (s_prac_mode == PRAC_MODE_FREE) ? PRAC_MODE_FOLLOW
                                                          : PRAC_MODE_FREE;
            s_prac_score = 0;
            practice_pick_target();
            practice_refresh_pads();
        }
    } else if (s_prac_b_down) {
        if (s_prac_pressed[4]) {
            practice_on_key_up(4);
        }
        s_prac_b_down = false;
        s_prac_b_long = false;
    }

    /* Sustain A/B notes while held (before long-press fires). */
    if (s_prac_a_down && !s_prac_a_long) {
        if ((now - s_prac_a_down_us) >= ((int64_t)B_MIN_PRESS_MS * 1000)
            && !s_prac_pressed[5]) {
            practice_on_key_down(5);
        }
    }
    if (s_prac_b_down && !s_prac_b_long) {
        if ((now - s_prac_b_down_us) >= ((int64_t)B_MIN_PRESS_MS * 1000)
            && !s_prac_pressed[4]) {
            practice_on_key_down(4);
        }
    }

    for (int i = 0; i < 4; i++) {
        if (raw[i] && !s_prac_pressed[i]) {
            practice_on_key_down(i);
        } else if (!raw[i] && s_prac_pressed[i]) {
            practice_on_key_up(i);
        }
    }

    if (s_prac_flash_wrong && now >= s_prac_flash_until_us) {
        s_prac_flash_wrong = false;
        practice_refresh_pads();
    }
}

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

static void midi_poll_play_keys(void)
{
    if (key_lock_is_locked()) {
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
        }
    } else if (s_lr_down) {
        const int64_t held_us = now - s_lr_down_us;
        if (!s_lr_long && held_us >= ((int64_t)LR_MIN_PRESS_MS * 1000)) {
            if (s_lr_dir < 0) {
                play_prev_track();
            } else if (s_lr_dir > 0) {
                play_next_track();
            }
        }
        s_lr_down = false;
        s_lr_long = false;
        s_lr_dir = 0;
    }

    if (b_down) {
        if (!s_b_down) {
            s_b_down = true;
            s_b_long = false;
            s_b_down_us = now;
        } else if (!s_b_long
                   && (now - s_b_down_us) >= ((int64_t)B_LONG_MS * 1000)) {
            s_b_long = true;
            stop_play_to_list();
        }
    } else if (s_b_down) {
        if (!s_b_long) {
            const int64_t held_us = now - s_b_down_us;
            if (held_us >= ((int64_t)B_MIN_PRESS_MS * 1000)
                && (s_last_toggle_us == 0
                    || (now - s_last_toggle_us) >= ((int64_t)TOGGLE_DEBOUNCE_MS * 1000))) {
                s_last_toggle_us = now;
                midi_toggle_pause();
                player_set_playing_icon(midi_is_playing() && !midi_is_paused());
            }
        }
        s_b_down = false;
        s_b_long = false;
    }
}

static void ui_timer_cb(lv_timer_t *t)
{
    LV_UNUSED(t);
    if (s_mode != MIDI_MODE_PLAY) {
        return;
    }
    if (!midi_is_playing() && !midi_is_paused()) {
        return;
    }
    player_set_time(midi_get_position_ms(), midi_get_duration_ms());
    player_set_playing_icon(midi_is_playing() && !midi_is_paused());
    player_update_notes();
}

static void create_list_ui(lv_obj_t *parent)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    s_list_root = lv_obj_create(parent);
    lv_obj_set_size(s_list_root, sw, LV_VER_RES);
    lv_obj_set_pos(s_list_root, 0, 0);
    lv_obj_set_style_bg_opa(s_list_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list_root, 0, 0);
    lv_obj_set_style_pad_all(s_list_root, 0, 0);
    lv_obj_clear_flag(s_list_root, LV_OBJ_FLAG_SCROLLABLE);

    s_hdr_title = lv_label_create(s_list_root);
    lv_obj_set_width(s_hdr_title, sw - 48);
    lv_label_set_long_mode(s_hdr_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(s_list_root);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t i = 0; i < MIDI_LIST_ROWS; i++) {
        lv_coord_t y = MIDI_LIST_Y + (lv_coord_t)(i * MIDI_ROW_H);
        lv_obj_t *row = lv_obj_create(s_list_root);
        lv_obj_set_size(row, sw - 10, MIDI_ROW_H - 2);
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
        s_rows[i] = row;
        s_labels[i] = lbl;
    }

    s_status = lv_label_create(s_list_root);
    lv_obj_set_width(s_status, sw - 16);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_status, s_font, 0);
    lv_obj_set_style_text_color(s_status, ui_color(th->text), 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, MIDI_LIST_Y + 8);
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);

    s_hint = lv_label_create(s_list_root);
    lv_obj_set_width(s_hint, sw - 8);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -2);
}

static void create_player_ui(lv_obj_t *parent)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    s_player_root = lv_obj_create(parent);
    lv_obj_set_size(s_player_root, sw, LV_VER_RES);
    lv_obj_set_pos(s_player_root, 0, 0);
    lv_obj_set_style_bg_opa(s_player_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_player_root, 0, 0);
    lv_obj_set_style_pad_all(s_player_root, 0, 0);
    lv_obj_clear_flag(s_player_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_player_root, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *top_bar = lv_obj_create(s_player_root);
    lv_obj_set_size(top_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(top_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(top_bar, 0, 0);
    lv_obj_clear_flag(top_bar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title_bar = lv_obj_create(s_player_root);
    lv_obj_set_size(title_bar, sw - 4, PL_TITLE_H);
    lv_obj_set_pos(title_bar, 2, PL_TITLE_Y);
    lv_obj_set_style_bg_color(title_bar, ui_color(th->panel), 0);
    lv_obj_set_style_border_color(title_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(title_bar, 1, 0);
    lv_obj_set_style_radius(title_bar, 3, 0);
    lv_obj_set_style_pad_hor(title_bar, 3, 0);
    lv_obj_clear_flag(title_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_title_label = lv_label_create(title_bar);
    lv_obj_set_width(s_title_label, sw - 12);
    lv_label_set_long_mode(s_title_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(s_title_label, s_font, 0);
    lv_obj_set_style_text_color(s_title_label, ui_color(th->text), 0);
    lv_obj_align(s_title_label, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *info = lv_obj_create(s_player_root);
    lv_obj_set_size(info, sw - 4, PL_INFO_H);
    lv_obj_set_pos(info, 2, PL_INFO_Y);
    lv_obj_set_style_bg_color(info, ui_color(th->panel), 0);
    lv_obj_set_style_bg_opa(info, LV_OPA_60, 0);
    lv_obj_set_style_border_color(info, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(info, 1, 0);
    lv_obj_set_style_radius(info, 3, 0);
    lv_obj_set_style_pad_all(info, 2, 0);
    lv_obj_clear_flag(info, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 3; i++) {
        s_info_labels[i] = lv_label_create(info);
        lv_obj_set_width(s_info_labels[i], sw - 12);
        lv_label_set_long_mode(s_info_labels[i], LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(s_info_labels[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(s_info_labels[i], s_font, 0);
        lv_obj_set_style_text_color(s_info_labels[i],
                                    ui_color(i == 1 ? th->text : th->text_dim), 0);
        lv_label_set_text(s_info_labels[i], "");
    }
    lv_obj_align(s_info_labels[1], LV_ALIGN_CENTER, 0, 0);
    lv_obj_align_to(s_info_labels[0], s_info_labels[1], LV_ALIGN_OUT_TOP_MID, 0, -4);
    lv_obj_align_to(s_info_labels[2], s_info_labels[1], LV_ALIGN_OUT_BOTTOM_MID, 0, 4);

    lv_obj_t *prog_row = lv_obj_create(s_player_root);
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

    lv_obj_t *ctrl = lv_obj_create(s_player_root);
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

    lv_obj_t *bottom = lv_obj_create(s_player_root);
    lv_obj_set_size(bottom, sw - 4, PL_BOTTOM_H);
    lv_obj_set_pos(bottom, 2, PL_BOTTOM_Y);
    lv_obj_set_style_bg_color(bottom, ui_color(th->panel), 0);
    lv_obj_set_style_border_width(bottom, 0, 0);
    lv_obj_set_style_radius(bottom, 2, 0);
    lv_obj_set_style_pad_hor(bottom, 3, 0);
    lv_obj_clear_flag(bottom, LV_OBJ_FLAG_SCROLLABLE);

    s_vol_label = lv_label_create(bottom);
    lv_obj_set_style_text_font(s_vol_label, s_font, 0);
    lv_obj_set_style_text_color(s_vol_label, ui_color(th->accent), 0);
    lv_obj_align(s_vol_label, LV_ALIGN_LEFT_MID, 0, 0);

    s_pl_hint = lv_label_create(bottom);
    lv_label_set_text(s_pl_hint, "Hold B:list");
    lv_obj_set_style_text_font(s_pl_hint, s_font, 0);
    lv_obj_set_style_text_color(s_pl_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_pl_hint, LV_ALIGN_RIGHT_MID, 0, 0);

    lv_obj_t *bot_bar = lv_obj_create(s_player_root);
    lv_obj_set_size(bot_bar, sw, UI_TOP_ACC_H);
    lv_obj_align(bot_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(bot_bar, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(bot_bar, 0, 0);
    lv_obj_clear_flag(bot_bar, LV_OBJ_FLAG_SCROLLABLE);
}

static void create_practice_ui(lv_obj_t *parent)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    s_practice_root = lv_obj_create(parent);
    lv_obj_set_size(s_practice_root, sw, LV_VER_RES);
    lv_obj_set_pos(s_practice_root, 0, 0);
    lv_obj_set_style_bg_opa(s_practice_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_practice_root, 0, 0);
    lv_obj_set_style_pad_all(s_practice_root, 0, 0);
    lv_obj_clear_flag(s_practice_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_practice_root, LV_OBJ_FLAG_HIDDEN);

    s_prac_title = lv_label_create(s_practice_root);
    lv_obj_set_width(s_prac_title, sw - 8);
    lv_label_set_long_mode(s_prac_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_prac_title, s_font, 0);
    lv_obj_set_style_text_color(s_prac_title, ui_color(th->accent), 0);
    lv_obj_align(s_prac_title, LV_ALIGN_TOP_LEFT, 4, 2);

    s_prac_mode_lbl = lv_label_create(s_practice_root);
    lv_obj_set_style_text_font(s_prac_mode_lbl, s_font, 0);
    lv_obj_set_style_text_color(s_prac_mode_lbl, ui_color(th->text), 0);
    lv_obj_align(s_prac_mode_lbl, LV_ALIGN_TOP_LEFT, 4, 18);

    s_prac_score_lbl = lv_label_create(s_practice_root);
    lv_obj_set_style_text_font(s_prac_score_lbl, s_font, 0);
    lv_obj_set_style_text_color(s_prac_score_lbl, ui_color(th->text_dim), 0);
    lv_obj_align(s_prac_score_lbl, LV_ALIGN_TOP_RIGHT, -4, 18);

    /* 2x3 pad grid */
    const lv_coord_t pad_w = 48;
    const lv_coord_t pad_h = 28;
    const lv_coord_t gap = 4;
    const lv_coord_t grid_w = pad_w * 3 + gap * 2;
    const lv_coord_t ox = (sw - grid_w) / 2;
    const lv_coord_t oy = 40;

    for (int i = 0; i < PRAC_KEYS; i++) {
        int row = i / 3;
        int col = i % 3;
        lv_obj_t *pad = lv_obj_create(s_practice_root);
        lv_obj_set_size(pad, pad_w, pad_h);
        lv_obj_set_pos(pad, ox + col * (pad_w + gap), oy + row * (pad_h + gap));
        lv_obj_set_style_bg_color(pad, ui_color(th->panel), 0);
        lv_obj_set_style_border_color(pad, ui_color(th->accent), 0);
        lv_obj_set_style_border_width(pad, 1, 0);
        lv_obj_set_style_radius(pad, 3, 0);
        lv_obj_set_style_pad_all(pad, 0, 0);
        lv_obj_clear_flag(pad, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *lbl = lv_label_create(pad);
        lv_obj_set_style_text_font(lbl, s_font, 0);
        lv_obj_set_style_text_color(lbl, ui_color(th->text), 0);
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 0);
        lv_label_set_text(lbl, s_prac_solfege[i]);

        s_prac_pads[i] = pad;
        s_prac_pad_lbls[i] = lbl;
    }

    s_prac_hint = lv_label_create(s_practice_root);
    lv_obj_set_width(s_prac_hint, sw - 8);
    lv_label_set_long_mode(s_prac_hint, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_prac_hint, s_font, 0);
    lv_obj_set_style_text_color(s_prac_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_prac_hint, LV_ALIGN_BOTTOM_MID, 0, -2);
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

    create_list_ui(scr);
    create_player_ui(scr);
    create_practice_ui(scr);
    return scr;
}

static void destroy_ui(void)
{
    if (s_ui_timer) {
        lv_timer_del(s_ui_timer);
        s_ui_timer = NULL;
    }
    if (s_scr) {
        lv_obj_del(s_scr);
        s_scr = NULL;
    }
    s_list_root = NULL;
    s_player_root = NULL;
    s_practice_root = NULL;
    s_hdr_title = NULL;
    s_hdr_pos = NULL;
    s_hint = NULL;
    s_status = NULL;
    s_title_label = NULL;
    s_time_label = NULL;
    s_time_len_label = NULL;
    s_progress_bar = NULL;
    s_play_btn_img = NULL;
    s_img_prev = NULL;
    s_img_next = NULL;
    s_vol_label = NULL;
    s_pl_hint = NULL;
    s_prac_title = NULL;
    s_prac_mode_lbl = NULL;
    s_prac_score_lbl = NULL;
    s_prac_hint = NULL;
    for (uint32_t i = 0; i < MIDI_LIST_ROWS; i++) {
        s_rows[i] = NULL;
        s_labels[i] = NULL;
    }
    for (int i = 0; i < 3; i++) {
        s_info_labels[i] = NULL;
    }
    for (int i = 0; i < PRAC_KEYS; i++) {
        s_prac_pads[i] = NULL;
        s_prac_pad_lbls[i] = NULL;
    }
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
    s_scr = create_screen();
    s_ui_timer = lv_timer_create(ui_timer_cb, UI_TICK_MS, NULL);
    lv_timer_pause(s_ui_timer);
}

static void midi_page_enter(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    ensure_ui();
    s_lr_down = false;
    s_b_down = false;

    if (midi_blocked_by_bt()) {
        enter_bt_blocked_mode();
        lv_scr_load(s_scr);
        lv_refr_now(lv_disp_get_default());
        return;
    }

    if (midi_is_practicing()) {
        s_mode = MIDI_MODE_PRACTICE;
        show_practice_ui();
        practice_refresh_pads();
    } else if (midi_is_playing() || midi_is_paused()) {
        ensure_mid_playlist();
        s_mode = MIDI_MODE_PLAY;
        show_player_ui();
    } else if (midi_sf2_ready()) {
        enter_hub_mode();
    } else {
        enter_sf2_mode();
    }

    lv_scr_load(s_scr);
    lv_refr_now(lv_disp_get_default());
}

static void midi_page_exit(void)
{
    lv_port_disp_set_active(true);
    if (midi_is_practicing()) {
        midi_practice_end();
    }
    /*
     * Background play: keep SF2 + play task when actively playing.
     * Pause / idle / stop → release SoundFont (free PSRAM).
     */
    if (midi_is_playing() && !midi_is_paused()) {
        if (s_ui_timer) {
            lv_timer_pause(s_ui_timer);
        }
        destroy_ui();
        return;
    }

    midi_release();
    free_entries();
    s_play_name[0] = '\0';
    destroy_ui();
}

static void midi_page_update(void)
{
    if (!s_scr) {
        return;
    }

    if (midi_blocked_by_bt()) {
        if (s_mode != MIDI_MODE_BT_BLOCKED) {
            enter_bt_blocked_mode();
        }
        return;
    }
    if (s_mode == MIDI_MODE_BT_BLOCKED) {
        /* BT disconnected while on this page — resume normal flow. */
        if (midi_sf2_ready()) {
            enter_hub_mode();
        } else {
            enter_sf2_mode();
        }
        return;
    }

    if (s_mode == MIDI_MODE_PRACTICE) {
        midi_poll_practice_keys();
        return;
    }

    if (s_mode == MIDI_MODE_LOAD_SF2) {
        midi_status_t st = midi_get_status();
        if (st == MIDI_STATUS_ERROR) {
            show_status_lines(s_play_sf2, "", i18n_midi_load_fail());
            lv_label_set_text(s_status, s_status_msg);
        } else if (st == MIDI_STATUS_IDLE && midi_sf2_ready()) {
            enter_hub_mode();
        }
        return;
    }

    if (s_mode == MIDI_MODE_LOAD_MID) {
        midi_status_t st = midi_get_status();
        if (st == MIDI_STATUS_ERROR) {
            show_status_lines(s_play_name, s_play_sf2, i18n_midi_load_fail());
            s_mode = MIDI_MODE_LIST;
            refresh_list();
            lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(s_status, s_status_msg);
        } else if (st == MIDI_STATUS_PLAYING || st == MIDI_STATUS_LOADING) {
            s_mode = MIDI_MODE_PLAY;
            show_player_ui();
        }
        return;
    }

    if (s_mode == MIDI_MODE_PLAY) {
        midi_poll_play_keys();

        midi_status_t st = midi_get_status();
        if (st == MIDI_STATUS_LOADING) {
            return;
        }
        if (st == MIDI_STATUS_ERROR) {
            lv_port_disp_set_active(true);
            show_status_lines(s_play_name, s_play_sf2, i18n_midi_load_fail());
            s_mode = MIDI_MODE_LIST;
            refresh_list();
            lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(s_status, s_status_msg);
        } else if (st == MIDI_STATUS_IDLE && !midi_is_playing()) {
            ensure_mid_playlist();
            if (s_count > 0 && s_sel + 1 < (uint32_t)s_count) {
                (void)start_play_index(s_sel + 1);
            } else {
                lv_port_disp_set_active(true);
                enter_list_mode();
            }
        }
        return;
    }

    if (s_mode == MIDI_MODE_LIST && midi_sf2_ready()) {
        midi_status_t st = midi_get_status();
        if (st == MIDI_STATUS_IDLE && !midi_is_playing() && s_play_name[0]
            && s_count > 0 && s_sel + 1 < (uint32_t)s_count) {
            uint32_t next = s_sel + 1;
            char mid_path[SD_FILE_PATH_MAX];
            s_sel = next;
            sd_file_make_path(mid_path, sizeof(mid_path),
                              XIAOMIAO_MIDI_DIR, s_entries[s_sel].name);
            strncpy(s_play_name, s_entries[s_sel].name, sizeof(s_play_name) - 1);
            s_play_name[sizeof(s_play_name) - 1] = '\0';
            (void)midi_play_file(mid_path);
            refresh_list();
        }
    }
}

void midi_page_on_key(uint32_t key)
{
    if (!s_scr) {
        return;
    }

    if (s_mode == MIDI_MODE_BT_BLOCKED) {
        if (key == LV_KEY_ESC || key == LV_KEY_ENTER) {
            page_back();
        }
        return;
    }

    if (s_mode == MIDI_MODE_PRACTICE) {
        /* Keys polled in midi_poll_practice_keys(); LVGL keys ignored. */
        (void)key;
        return;
    }

    if (s_mode == MIDI_MODE_LOAD_SF2) {
        if (key == LV_KEY_ESC) {
            midi_release();
            enter_sf2_mode();
        }
        return;
    }

    if (s_mode == MIDI_MODE_LOAD_MID) {
        if (key == LV_KEY_ESC) {
            midi_stop();
            enter_list_mode();
        }
        return;
    }

    if (s_mode == MIDI_MODE_PLAY) {
        switch (key) {
        case LV_KEY_UP:
            audio_sink_volume_up();
            player_set_volume();
            break;
        case LV_KEY_DOWN:
            audio_sink_volume_down();
            player_set_volume();
            break;
        case LV_KEY_LEFT:
        case LV_KEY_RIGHT:
        case LV_KEY_ENTER:
            break;
        case LV_KEY_ESC:
            page_back();
            break;
        default:
            break;
        }
        return;
    }

    if (s_mode == MIDI_MODE_HUB) {
        switch (key) {
        case LV_KEY_UP:
            if (s_sel > 0) {
                s_sel--;
                refresh_hub_list();
            }
            break;
        case LV_KEY_DOWN:
            if (s_sel < 1) {
                s_sel++;
                refresh_hub_list();
            }
            break;
        case LV_KEY_ENTER:
            if (s_sel == 0) {
                enter_list_mode();
            } else {
                enter_practice_mode();
            }
            break;
        case LV_KEY_ESC:
            midi_release();
            s_play_name[0] = '\0';
            enter_sf2_mode();
            break;
        default:
            break;
        }
        return;
    }

    if (s_count <= 0) {
        if (key == LV_KEY_ESC) {
            if (s_mode == MIDI_MODE_LIST) {
                if (midi_is_playing() || midi_is_paused()) {
                    return_to_player_ui();
                } else {
                    enter_hub_mode();
                }
            } else {
                page_back();
            }
        }
        return;
    }

    switch (key) {
    case LV_KEY_UP:
        if (s_sel > 0) {
            s_sel--;
            clamp_list_scroll();
            refresh_list();
        }
        break;
    case LV_KEY_DOWN:
        if (s_sel + 1 < (uint32_t)s_count) {
            s_sel++;
            clamp_list_scroll();
            refresh_list();
        }
        break;
    case LV_KEY_LEFT:
        if (s_mode == MIDI_MODE_LIST) {
            midi_release();
            s_play_name[0] = '\0';
            enter_sf2_mode();
        }
        break;
    case LV_KEY_ENTER:
        if (s_mode == MIDI_MODE_LIST) {
            start_play_selected();
        } else if (s_mode == MIDI_MODE_SF2) {
            start_load_selected_sf2();
        }
        break;
    case LV_KEY_ESC:
        if (s_mode == MIDI_MODE_LIST) {
            if (midi_is_playing() || midi_is_paused()) {
                return_to_player_ui();
            } else {
                enter_hub_mode();
            }
        } else {
            page_back();
        }
        break;
    default:
        break;
    }
}

void midi_page_build(void)
{
    midi_register_bt_hook();
}

const page_interface_t page_midi_interface = {
    .id = PAGE_MIDI,
    .init = midi_page_enter,
    .update = midi_page_update,
    .exit = midi_page_exit,
};

#else /* !XIAOMIAO_FEATURE_MIDI */

void midi_page_build(void) {}
void midi_page_on_key(uint32_t key) { (void)key; }

const page_interface_t page_midi_interface = {
    .id = PAGE_MIDI,
    .init = NULL,
    .update = NULL,
    .exit = NULL,
};

#endif /* XIAOMIAO_FEATURE_MIDI */
