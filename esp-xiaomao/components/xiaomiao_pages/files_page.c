#include "files_page.h"
#include "home_wallpaper.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_i18n.h"
#include "lvgl.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_file_util.h"
#include "sd_required_page.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"

#define FILES_WALLPAPER_BYTES \
    ((uint32_t)HOME_WALLPAPER_W * (uint32_t)HOME_WALLPAPER_H * 2u)

/* Match menu_page list metrics. */
#define FILES_LIST_ROWS 5
#define FILES_ROW_H     18
#define FILES_LIST_Y    20
#define FILES_DEPTH_MAX 8

/** One level of browsing history: path + cursor so ESC restores position. */
typedef struct {
    char path[SD_FILE_PATH_MAX];
    uint32_t sel;
    uint32_t list_top;
} files_nav_frame_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_hint;
static lv_obj_t *s_status;
static lv_obj_t *s_rows[FILES_LIST_ROWS];
static lv_obj_t *s_labels[FILES_LIST_ROWS];
static const lv_font_t *s_font;

static sd_file_entry_t *s_entries;
static int s_count;
static uint32_t s_sel;
static uint32_t s_list_top;

static char *s_cwd;
static files_nav_frame_t *s_nav; /* parent frames; length = s_depth */
static int s_depth;

static void nav_destroy(void)
{
    free(s_entries);
    s_entries = NULL;
    free(s_cwd);
    s_cwd = NULL;
    free(s_nav);
    s_nav = NULL;
    s_count = 0;
    s_depth = 0;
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

    uint32_t max_top = (uint32_t)s_count > FILES_LIST_ROWS
        ? (uint32_t)s_count - FILES_LIST_ROWS
        : 0;
    if (s_list_top > max_top) {
        s_list_top = max_top;
    }
    if (s_sel < s_list_top) {
        s_list_top = s_sel;
    } else if (s_sel >= s_list_top + FILES_LIST_ROWS) {
        s_list_top = s_sel - FILES_LIST_ROWS + 1;
    }
}

static const char *short_path(const char *path)
{
    static char buf[28];
    const char *p = path;
    if (strncmp(p, XIAOMIAO_SD_MOUNT_POINT, strlen(XIAOMIAO_SD_MOUNT_POINT)) == 0) {
        p += strlen(XIAOMIAO_SD_MOUNT_POINT);
        if (*p == '\0') {
            return "/";
        }
    }
    size_t len = strlen(p);
    if (len < sizeof(buf)) {
        return p;
    }
    snprintf(buf, sizeof(buf), "...%s", p + len - (sizeof(buf) - 4));
    return buf;
}

static void format_size(uint32_t size, char *out, size_t out_len)
{
    if (size < 1024) {
        snprintf(out, out_len, "%lu B", (unsigned long)size);
    } else if (size < 1024 * 1024) {
        snprintf(out, out_len, "%lu KB", (unsigned long)((size + 512) / 1024));
    } else {
        snprintf(out, out_len, "%lu.%lu MB",
                 (unsigned long)(size / (1024 * 1024)),
                 (unsigned long)((size % (1024 * 1024)) / (1024 * 102)));
    }
}

static void refresh_header_pos(void)
{
    char buf[16];
    if (s_count <= 0) {
        lv_label_set_text(s_hdr_pos, "0/0");
        return;
    }
    snprintf(buf, sizeof(buf), "%lu/%lu",
             (unsigned long)(s_sel + 1),
             (unsigned long)s_count);
    lv_label_set_text(s_hdr_pos, buf);
}

static void refresh_list(void)
{
    lv_label_set_text(s_hdr_title, short_path(s_cwd));
    refresh_header_pos();

    if (s_count <= 0) {
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, i18n_files_empty());
        for (uint32_t i = 0; i < FILES_LIST_ROWS; i++) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);

    for (uint32_t i = 0; i < FILES_LIST_ROWS; i++) {
        uint32_t idx = s_list_top + i;
        if (idx < (uint32_t)s_count) {
            char line[SD_FILE_NAME_MAX + 8];
            if (s_entries[idx].is_dir) {
                snprintf(line, sizeof(line), "/%s", s_entries[idx].name);
            } else {
                snprintf(line, sizeof(line), "%s", s_entries[idx].name);
            }
            lv_label_set_text(s_labels[i], line);
            lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
            if (idx == s_sel) {

                ui_list_row_set_selected(s_rows[i], s_labels[i], true);
                lv_label_set_long_mode(s_labels[i], LV_LABEL_LONG_SCROLL_CIRCULAR);

            } else {

                ui_list_row_set_selected(s_rows[i], s_labels[i], false);
                lv_label_set_long_mode(s_labels[i], LV_LABEL_LONG_DOT);

            }
        } else {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void scan_cwd(uint32_t restore_sel, uint32_t restore_top, bool restore)
{
    free(s_entries);
    s_entries = NULL;
    s_count = sd_scan_dir_entries_alloc(s_cwd, &s_entries);
    if (restore) {
        s_sel = restore_sel;
        s_list_top = restore_top;
    } else {
        s_sel = 0;
        s_list_top = 0;
    }
    clamp_list_scroll();
}

static void enter_dir(const char *path)
{
    if (s_depth >= FILES_DEPTH_MAX || !s_nav || !s_cwd) {
        return;
    }

    /* Push current location (index) so ESC can return to the same item. */
    files_nav_frame_t *frame = &s_nav[s_depth];
    strncpy(frame->path, s_cwd, SD_FILE_PATH_MAX - 1);
    frame->path[SD_FILE_PATH_MAX - 1] = '\0';
    frame->sel = s_sel;
    frame->list_top = s_list_top;
    s_depth++;

    strncpy(s_cwd, path, SD_FILE_PATH_MAX - 1);
    s_cwd[SD_FILE_PATH_MAX - 1] = '\0';
    scan_cwd(0, 0, false);
    refresh_list();
}

static bool go_up(void)
{
    if (s_depth <= 0 || !s_nav || !s_cwd) {
        return false;
    }

    s_depth--;
    const files_nav_frame_t *frame = &s_nav[s_depth];
    strncpy(s_cwd, frame->path, SD_FILE_PATH_MAX - 1);
    s_cwd[SD_FILE_PATH_MAX - 1] = '\0';
    scan_cwd(frame->sel, frame->list_top, true);
    refresh_list();
    return true;
}

static void show_status_msg(const char *msg)
{
    if (!s_status || !msg) {
        return;
    }
    lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_status, msg);
    for (uint32_t i = 0; i < FILES_LIST_ROWS; i++) {
        lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static void show_file_info(void)
{
    if (s_sel >= (uint32_t)s_count) {
        return;
    }

    const sd_file_entry_t *e = &s_entries[s_sel];
    char size_buf[24];
    char msg[96];
    format_size(e->size, size_buf, sizeof(size_buf));
    snprintf(msg, sizeof(msg), "%s\n%s", e->name, size_buf);
    show_status_msg(msg);
}

static bool name_is_bin(const char *name)
{
    size_t n;
    if (!name || !name[0]) {
        return false;
    }
    n = strlen(name);
    return n >= 4 && (strcmp(name + n - 4, ".bin") == 0 || strcmp(name + n - 4, ".BIN") == 0);
}

/** B on a wallpaper .bin: set as home wallpaper and preview immediately. */
static bool try_set_wallpaper(void)
{
    char path[SD_FILE_PATH_MAX];
    const sd_file_entry_t *e;

    if (s_sel >= (uint32_t)s_count) {
        return false;
    }
    e = &s_entries[s_sel];
    if (e->is_dir || !name_is_bin(e->name)) {
        return false;
    }

    sd_file_make_path(path, sizeof(path), s_cwd, e->name);
    if (e->size != FILES_WALLPAPER_BYTES || !home_wallpaper_set_path(path)) {
        show_status_msg(i18n_files_wall_bad());
        return true; /* handled as wallpaper attempt */
    }

    ui_wallpaper_refresh(s_scr);
    show_status_msg(i18n_files_wall_ok());
    return true;
}

static void open_selected(void)
{
    if (s_sel >= (uint32_t)s_count) {
        return;
    }
    if (s_entries[s_sel].is_dir) {
        char path[SD_FILE_PATH_MAX];
        sd_file_make_path(path, sizeof(path), s_cwd, s_entries[s_sel].name);
        enter_dir(path);
        return;
    }
    if (try_set_wallpaper()) {
        return;
    }
    show_file_info();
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

    s_hdr_title = lv_label_create(scr);
    lv_obj_set_width(s_hdr_title, sw - 48);
    lv_label_set_long_mode(s_hdr_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t i = 0; i < FILES_LIST_ROWS; i++) {
        lv_coord_t y = FILES_LIST_Y + (lv_coord_t)(i * FILES_ROW_H);
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 10, FILES_ROW_H - 2);
        lv_obj_set_pos(row, 5, y);
        ui_list_row_init(row);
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

    s_status = lv_label_create(scr);
    lv_obj_set_width(s_status, sw - 10);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_status, s_font, 0);
    lv_obj_set_style_text_color(s_status, ui_color(th->text), 0);
    lv_obj_align(s_status, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);

    s_hint = lv_label_create(scr);
    lv_label_set_text(s_hint, i18n_files_hint());
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    return scr;
}

void files_page_build(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    s_sel = 0;
    s_list_top = 0;
    s_depth = 0;
    s_count = 0;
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
    s_status = NULL;
    for (int i = 0; i < FILES_LIST_ROWS; i++) {
        s_rows[i] = NULL;
        s_labels[i] = NULL;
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
    s_scr = create_screen();
}

static void files_page_enter(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }

    ensure_ui();

    if (!s_cwd) {
        s_cwd = (char *)calloc(1, SD_FILE_PATH_MAX);
        s_nav = (files_nav_frame_t *)calloc(FILES_DEPTH_MAX, sizeof(files_nav_frame_t));
    }
    if (!s_cwd || !s_nav) {
        nav_destroy();
        return;
    }

    s_depth = 0;
    strncpy(s_cwd, XIAOMIAO_SD_MOUNT_POINT, SD_FILE_PATH_MAX - 1);
    s_cwd[SD_FILE_PATH_MAX - 1] = '\0';
    scan_cwd(0, 0, false);
    lv_scr_load(s_scr);
    refresh_list();
    lv_label_set_text(s_hint, i18n_files_hint());
    lv_refr_now(lv_disp_get_default());
}

static void files_page_exit(void)
{
    nav_destroy();
    destroy_ui();
}

void files_page_on_key(uint32_t key)
{
    if (!s_scr) {
        return;
    }
    /* Dismiss file info overlay with any nav key. */
    if (!lv_obj_has_flag(s_status, LV_OBJ_FLAG_HIDDEN) && s_count > 0) {
        if (key == LV_KEY_ESC || key == LV_KEY_ENTER ||
            key == LV_KEY_UP || key == LV_KEY_DOWN) {
            refresh_list();
            if (key == LV_KEY_ESC) {
                return;
            }
            if (key == LV_KEY_ENTER) {
                return;
            }
        }
    }

    if (s_count <= 0) {
        if (key == LV_KEY_ESC) {
            if (!go_up()) {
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
    case LV_KEY_ENTER:
        open_selected();
        break;
    case LV_KEY_ESC:
        if (!go_up()) {
            page_back();
        }
        break;
    default:
        break;
    }
}

const page_interface_t page_files_interface = {
    .id = PAGE_FILES,
    .init = files_page_enter,
    .update = NULL,
    .exit = files_page_exit,
};
