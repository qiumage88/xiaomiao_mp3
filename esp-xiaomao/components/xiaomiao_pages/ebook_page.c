#include "ebook_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_err.h"
#include "app_i18n.h"
#include "app_prefs.h"
#include "gbk_utf8.h"
#include "lvgl.h"
#include "misc/lv_txt.h"
#include "page_manager.h"
#include "player_page.h"
#include "sd_card.h"
#include "sd_file_util.h"
#include "sd_io.h"
#include "sd_required_page.h"
#include "txt_chapters.h"
#include "txt_decoder.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"
#include "xiaomiao_features.h"
#if XIAOMIAO_FEATURE_TTS
#include "xiaomiao_tts.h"
#endif

#include <sys/stat.h>

/* Book/settings list: 5 rows. Reader body: 6 text lines + even line gaps. */
#define EBOOK_LIST_ROWS    5
#define EBOOK_ROW_H        18
#define EBOOK_LIST_Y       20
#define EBOOK_LIST_H       90
#define EBOOK_READ_LINES   6
#define EBOOK_TEXT_BUF     1024
#define EBOOK_PAGE_STACK   48

typedef enum {
    EBOOK_MODE_LIST = 0,
    EBOOK_MODE_READ,
    EBOOK_MODE_SETTINGS,
    EBOOK_MODE_CHAPTERS,
} ebook_mode_t;

typedef enum {
    EBOOK_SET_ENCODING = 0,
#if XIAOMIAO_FEATURE_TTS
    EBOOK_SET_TTS,
#endif
    EBOOK_SET_SCAN_CH,
    EBOOK_SET_OPEN_CH,
    EBOOK_SET_ADD_BM,
    EBOOK_SET_GOTO_BM,
    EBOOK_SET_CLEAR_BM,
    EBOOK_SET_COUNT,
} ebook_set_item_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_pos;
static lv_obj_t *s_hint;
static lv_obj_t *s_rows[EBOOK_LIST_ROWS];
static lv_obj_t *s_labels[EBOOK_LIST_ROWS];
static lv_obj_t *s_text;
static const lv_font_t *s_font;

static sd_file_entry_t *s_files;
static int s_file_count;
static uint32_t s_sel;
static uint32_t s_list_top;
static ebook_mode_t s_mode;
static uint32_t s_set_sel;
static uint32_t s_set_top;

static txt_decoder_t s_decoder;
static uint32_t s_read_offset;
/** File bytes consumed by the currently displayed page (not the whole chunk). */
static uint32_t s_page_file_len;
static bool s_decoder_open;
static uint32_t s_page_stack[EBOOK_PAGE_STACK];
static uint8_t s_page_sp;

static uint32_t s_ch_count;
static uint32_t s_ch_sel;
static uint32_t s_ch_top;

#if XIAOMIAO_FEATURE_TTS
/** Continuous read-aloud: auto page-turn after each page finishes. */
static bool s_tts_auto;
#endif

static const char *current_book_name(void)
{
    if (s_sel >= (uint32_t)s_file_count || !s_files) {
        return NULL;
    }
    return s_files[s_sel].name;
}

static const char *current_book_path(void)
{
    static char path[SD_FILE_PATH_MAX];
    if (s_sel >= (uint32_t)s_file_count || !s_files) {
        return NULL;
    }
    /* Prefer book dir; scan may have fallen back to SD root. */
    sd_file_make_path(path, sizeof(path), XIAOMIAO_BOOK_DIR, s_files[s_sel].name);
    struct stat st;
    if (sd_io_stat(path, &st) != 0) {
        sd_file_make_path(path, sizeof(path), XIAOMIAO_SD_MOUNT_POINT, s_files[s_sel].name);
    }
    return path;
}

static void page_stack_clear(void)
{
    s_page_sp = 0;
}

static void page_stack_push(uint32_t offset)
{
    if (s_page_sp < EBOOK_PAGE_STACK) {
        s_page_stack[s_page_sp++] = offset;
        return;
    }
    memmove(&s_page_stack[0], &s_page_stack[1],
            (EBOOK_PAGE_STACK - 1) * sizeof(s_page_stack[0]));
    s_page_stack[EBOOK_PAGE_STACK - 1] = offset;
}

static bool page_stack_pop(uint32_t *offset_out)
{
    if (s_page_sp == 0 || !offset_out) {
        return false;
    }
    *offset_out = s_page_stack[--s_page_sp];
    return true;
}

/** Bytes of UTF-8 text that fit in EBOOK_READ_LINES on the reader label. */
static uint32_t visible_utf8_len(const char *txt)
{
    if (!txt || !txt[0] || !s_text || !s_font) {
        return txt ? (uint32_t)strlen(txt) : 0;
    }

    lv_coord_t max_w = lv_obj_get_content_width(s_text);
    if (max_w <= 0) {
        max_w = (lv_coord_t)(LV_HOR_RES - 10);
    }
    lv_coord_t letter_space = lv_obj_get_style_text_letter_space(s_text, 0);

    uint32_t pos = 0;
    for (int line = 0; line < EBOOK_READ_LINES && txt[pos] != '\0'; line++) {
        uint32_t step = _lv_txt_get_next_line(txt + pos, s_font, letter_space,
                                              max_w, NULL, LV_TEXT_FLAG_NONE);
        if (step == 0) {
            break;
        }
        pos += step;
    }
    return pos;
}

/**
 * Clip decoder text_buf to one screen and return file-byte advance for that page.
 * chunk_file_len = bytes returned by txt_decoder_read_chunk (file-relative).
 */
static uint32_t clip_to_visible_page(uint32_t chunk_file_len)
{
    char *txt = s_decoder.text_buf;
    if (!txt || chunk_file_len == 0) {
        return 0;
    }

    uint32_t vis = visible_utf8_len(txt);
    uint32_t utf8_total = (uint32_t)strlen(txt);
    if (vis == 0) {
        /* Pathological: force at least one UTF-8 character forward. */
        vis = utf8_total > 0 ? 1u : 0u;
        while (vis < utf8_total && ((uint8_t)txt[vis] & 0xC0) == 0x80) {
            vis++;
        }
    }
    if (vis > utf8_total) {
        vis = utf8_total;
    }

    uint32_t file_adv;
    if (txt_decoder_get_encoding(&s_decoder) == TXT_ENC_GBK) {
        uint32_t out_cap = EBOOK_TEXT_BUF / 2;
        const uint8_t *raw = (const uint8_t *)(txt + out_cap);
        if (vis >= utf8_total) {
            file_adv = chunk_file_len;
        } else {
            file_adv = (uint32_t)gbk_src_len_for_utf8_prefix(raw, chunk_file_len, vis);
            if (file_adv == 0 && vis > 0) {
                file_adv = 1;
            }
        }
    } else {
        /* UTF-8 file bytes == UTF-8 display bytes (BOM already expanded in-place). */
        file_adv = (vis >= utf8_total) ? chunk_file_len : vis;
    }

    if (vis < utf8_total) {
        txt[vis] = '\0';
    }
    return file_adv;
}

static void save_progress(void)
{
    const char *name = current_book_name();
    if (name && s_decoder_open) {
        app_prefs_ebook_set_progress(name, s_read_offset);
    }
}

static void chapters_reset(void)
{
    s_ch_count = 0;
    s_ch_sel = 0;
    s_ch_top = 0;
}

static txt_encoding_t prefs_to_txt_enc(void)
{
    return app_prefs_get_txt_encoding() == APP_TXT_ENC_GBK ? TXT_ENC_GBK : TXT_ENC_UTF8;
}

static void apply_decoder_encoding(void)
{
    if (s_decoder_open) {
        txt_decoder_set_encoding(&s_decoder, prefs_to_txt_enc());
    }
}

static void refresh_header_pos(uint32_t cur, uint32_t total)
{
    char buf[16];
    if (total == 0) {
        lv_label_set_text(s_hdr_pos, "0/0");
        return;
    }
    snprintf(buf, sizeof(buf), "%lu/%lu",
             (unsigned long)cur, (unsigned long)total);
    lv_label_set_text(s_hdr_pos, buf);
}

static void refresh_reader_progress(void)
{
    char buf[12];
    uint32_t pct = 0;
    if (s_decoder_open && s_decoder.file_size > 0) {
        pct = (uint32_t)(((uint64_t)s_read_offset * 100u) / s_decoder.file_size);
        if (pct > 100) {
            pct = 100;
        }
    }
    snprintf(buf, sizeof(buf), "%lu%%", (unsigned long)pct);
    lv_obj_clear_flag(s_hdr_pos, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hdr_pos, buf);
}

static void clamp_scroll(uint32_t *sel, uint32_t *top, uint32_t count)
{
    if (count == 0) {
        *sel = 0;
        *top = 0;
        return;
    }
    if (*sel >= count) {
        *sel = count - 1;
    }
    uint32_t max_top = count > EBOOK_LIST_ROWS ? count - EBOOK_LIST_ROWS : 0;
    if (*top > max_top) {
        *top = max_top;
    }
    if (*sel < *top) {
        *top = *sel;
    } else if (*sel >= *top + EBOOK_LIST_ROWS) {
        *top = *sel - EBOOK_LIST_ROWS + 1;
    }
}

static void refresh_list(void)
{
    const ui_theme_t *th = ui_theme_get();

    lv_label_set_text(s_hdr_title, i18n_ebook_title());
    refresh_header_pos(s_file_count > 0 ? s_sel + 1 : 0,
                       s_file_count > 0 ? (uint32_t)s_file_count : 0);
    lv_obj_clear_flag(s_hdr_pos, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hint, i18n_nav_hint());

    if (s_file_count <= 0) {
        lv_obj_clear_flag(s_text, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_text, i18n_ebook_empty());
        for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    lv_obj_add_flag(s_text, LV_OBJ_FLAG_HIDDEN);

    for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
        uint32_t idx = s_list_top + i;
        if (idx < (uint32_t)s_file_count) {
            lv_label_set_text(s_labels[i], s_files[idx].name);
            lv_obj_set_style_text_align(s_labels[i], LV_TEXT_ALIGN_LEFT, 0);
            if (idx == s_sel) {
                lv_label_set_long_mode(s_labels[i], LV_LABEL_LONG_SCROLL_CIRCULAR);
                lv_obj_add_state(s_rows[i], LV_STATE_CHECKED);
                lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel_lite), 0);
            } else {
                lv_label_set_long_mode(s_labels[i], LV_LABEL_LONG_DOT);
                lv_obj_clear_state(s_rows[i], LV_STATE_CHECKED);
                lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel), 0);
            }
            lv_obj_align(s_labels[i], LV_ALIGN_LEFT_MID, 4, 0);
            lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void refresh_reader_chapter_hint(void)
{
    const char *path = current_book_path();
    char title[TXT_CH_TITLE_MAX];

    if (path && txt_chapters_find_at(path, s_read_offset, title, sizeof(title))
        && title[0]) {
        lv_label_set_text(s_hint, title);
    } else {
        lv_label_set_text(s_hint, i18n_ebook_ch_none());
    }
}

static void refresh_reader(void)
{
    lv_label_set_text(s_hdr_title, s_files[s_sel].name);
    refresh_reader_progress();
#if XIAOMIAO_FEATURE_TTS
    if (s_tts_auto) {
        lv_label_set_text(s_hint, i18n_ebook_tts_busy());
    } else {
        refresh_reader_chapter_hint();
    }
#else
    refresh_reader_chapter_hint();
#endif
    lv_obj_clear_flag(s_text, LV_OBJ_FLAG_HIDDEN);

    for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
        lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
    }

    if (!s_decoder_open) {
        lv_label_set_text(s_text, "Open failed");
        s_page_file_len = 0;
        return;
    }

    apply_decoder_encoding();
    uint32_t chunk = txt_decoder_read_chunk(&s_decoder, s_read_offset);
    if (chunk == 0 && s_read_offset > 0) {
        lv_label_set_text(s_text, "(end)");
        s_page_file_len = 0;
        return;
    }
    s_page_file_len = clip_to_visible_page(chunk);
    lv_label_set_text(s_text, s_decoder.text_buf);
}

static void setting_label(uint32_t id, char *line, size_t line_len,
                          bool has_bm, uint32_t bm_off)
{
    switch (id) {
    case EBOOK_SET_ENCODING:
        snprintf(line, line_len, "%s: %s",
                 i18n_ebook_encoding(),
                 txt_encoding_name(prefs_to_txt_enc()));
        break;
#if XIAOMIAO_FEATURE_TTS
    case EBOOK_SET_TTS:
        if (xiaomiao_tts_is_playing() || s_tts_auto) {
            snprintf(line, line_len, "%s", i18n_ebook_tts_stop());
        } else {
            snprintf(line, line_len, "%s", i18n_ebook_tts());
        }
        break;
#endif
    case EBOOK_SET_SCAN_CH:
        snprintf(line, line_len, "%s", i18n_ebook_scan_ch());
        break;
    case EBOOK_SET_OPEN_CH:
        snprintf(line, line_len, "%s", i18n_ebook_open_ch());
        break;
    case EBOOK_SET_ADD_BM:
        snprintf(line, line_len, "%s", i18n_ebook_add_bookmark());
        break;
    case EBOOK_SET_GOTO_BM:
        if (has_bm && s_decoder_open && s_decoder.file_size > 0) {
            uint32_t pct = (uint32_t)(((uint64_t)bm_off * 100u) / s_decoder.file_size);
            if (pct > 100) {
                pct = 100;
            }
            snprintf(line, line_len, "%s (%lu%%)",
                     i18n_ebook_goto_bookmark(), (unsigned long)pct);
        } else {
            snprintf(line, line_len, "%s", i18n_ebook_goto_bookmark());
        }
        break;
    case EBOOK_SET_CLEAR_BM:
        snprintf(line, line_len, "%s", i18n_ebook_clear_bookmark());
        break;
    default:
        line[0] = '\0';
        break;
    }
}

static void refresh_settings(void)
{
    const ui_theme_t *th = ui_theme_get();
    char line[48];
    uint32_t bm_off = 0;
    bool has_bm = false;
    const char *name = current_book_name();

    if (name) {
        has_bm = app_prefs_ebook_get_bookmark(name, &bm_off);
    }

    clamp_scroll(&s_set_sel, &s_set_top, EBOOK_SET_COUNT);

    lv_label_set_text(s_hdr_title, i18n_ebook_settings());
    refresh_header_pos(s_set_sel + 1, EBOOK_SET_COUNT);
    lv_obj_clear_flag(s_hdr_pos, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hint, i18n_ebook_set_hint());
    lv_obj_add_flag(s_text, LV_OBJ_FLAG_HIDDEN);

    for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
        uint32_t idx = s_set_top + i;
        if (idx >= EBOOK_SET_COUNT) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        setting_label(idx, line, sizeof(line), has_bm, bm_off);
        lv_label_set_text(s_labels[i], line);
        lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);

        if (idx == s_set_sel) {
            lv_obj_add_state(s_rows[i], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel_lite), 0);
        } else {
            lv_obj_clear_state(s_rows[i], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel), 0);
        }
    }
}

static void refresh_chapters(void)
{
    const ui_theme_t *th = ui_theme_get();
    const char *path = current_book_path();
    char title[TXT_CH_TITLE_MAX];

    clamp_scroll(&s_ch_sel, &s_ch_top, s_ch_count);

    lv_label_set_text(s_hdr_title, i18n_ebook_ch_title());
    refresh_header_pos(s_ch_count > 0 ? s_ch_sel + 1 : 0, s_ch_count);
    lv_obj_clear_flag(s_hdr_pos, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_hint, i18n_ebook_ch_hint());

    if (s_ch_count == 0 || !path) {
        lv_obj_clear_flag(s_text, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_text, i18n_ebook_ch_empty());
        for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    lv_obj_add_flag(s_text, LV_OBJ_FLAG_HIDDEN);

    for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
        uint32_t idx = s_ch_top + i;
        if (idx >= s_ch_count) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        title[0] = '\0';
        txt_chapters_get(path, idx, NULL, title, sizeof(title));
        lv_label_set_text(s_labels[i], title[0] ? title : "?");
        lv_obj_set_style_text_align(s_labels[i], LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_long_mode(s_labels[i],
                               idx == s_ch_sel ? LV_LABEL_LONG_SCROLL_CIRCULAR
                                               : LV_LABEL_LONG_DOT);
        lv_obj_align(s_labels[i], LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);

        if (idx == s_ch_sel) {
            lv_obj_add_state(s_rows[i], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel_lite), 0);
        } else {
            lv_obj_clear_state(s_rows[i], LV_STATE_CHECKED);
            lv_obj_set_style_bg_color(s_rows[i], ui_color(th->panel), 0);
        }
    }
}

static void scan_books(void)
{
    free(s_files);
    s_files = NULL;
    s_file_count = sd_scan_files_alloc(XIAOMIAO_BOOK_DIR, ".txt", &s_files);
    clamp_scroll(&s_sel, &s_list_top, s_file_count > 0 ? (uint32_t)s_file_count : 0);
}

static void open_book(void)
{
    if (s_sel >= (uint32_t)s_file_count) {
        return;
    }

    if (s_decoder_open) {
        save_progress();
        txt_decoder_close(&s_decoder);
        s_decoder_open = false;
    }

    const char *path = current_book_path();
    if (!path) {
        return;
    }
    s_decoder_open = txt_decoder_open(&s_decoder, path, EBOOK_TEXT_BUF);
    apply_decoder_encoding();
    s_read_offset = app_prefs_ebook_get_progress(s_files[s_sel].name);
    if (s_decoder_open && s_read_offset >= s_decoder.file_size) {
        s_read_offset = 0;
    }
    s_page_file_len = 0;
    page_stack_clear();
    s_mode = EBOOK_MODE_READ;
    refresh_reader();
}

static void close_book(void)
{
#if XIAOMIAO_FEATURE_TTS
    s_tts_auto = false;
    xiaomiao_tts_stop();
#endif
    chapters_reset();
    if (s_decoder_open) {
        save_progress();
        txt_decoder_close(&s_decoder);
        s_decoder_open = false;
    }
    s_mode = EBOOK_MODE_LIST;
    refresh_list();
}

static void enter_settings(void)
{
    s_set_sel = EBOOK_SET_ENCODING;
    s_set_top = 0;
    s_mode = EBOOK_MODE_SETTINGS;
    refresh_settings();
}

static void leave_settings(void)
{
    s_mode = EBOOK_MODE_READ;
    refresh_reader();
}

#if XIAOMIAO_FEATURE_TTS
static void ebook_tts_stop_auto(void)
{
    s_tts_auto = false;
    xiaomiao_tts_stop();
    (void)xiaomiao_tts_take_finished();
}

/** Advance one page like DOWN. Returns false at end of book. */
static bool ebook_page_forward(void)
{
    if (!s_decoder_open) {
        return false;
    }
    if (s_page_file_len > 0
        && s_read_offset + s_page_file_len < s_decoder.file_size) {
        page_stack_push(s_read_offset);
        s_read_offset += s_page_file_len;
        refresh_reader();
        save_progress();
        return true;
    }
    if (s_page_file_len > 0
        && s_read_offset + s_page_file_len >= s_decoder.file_size
        && s_read_offset < s_decoder.file_size) {
        page_stack_push(s_read_offset);
        s_read_offset = s_decoder.file_size;
        refresh_reader();
        save_progress();
        return false;
    }
    return false;
}

static void ebook_tts_speak_current_page(void)
{
    if (!xiaomiao_tts_ready() || !s_decoder_open || !s_decoder.text_buf[0]) {
        ebook_tts_stop_auto();
        return;
    }
    if (xiaomiao_tts_speak(s_decoder.text_buf) != ESP_OK) {
        ebook_tts_stop_auto();
        if (s_mode == EBOOK_MODE_READ) {
            lv_label_set_text(s_hint, i18n_ebook_tts_fail());
        }
        return;
    }
    s_tts_auto = true;
    if (s_mode == EBOOK_MODE_READ) {
        lv_label_set_text(s_hint, i18n_ebook_tts_busy());
    }
}

static void ebook_page_update(void)
{
    if (!s_tts_auto) {
        (void)xiaomiao_tts_take_finished();
        return;
    }
    if (!xiaomiao_tts_take_finished()) {
        return;
    }
    /* Page finished — flip and continue in the background. */
    if (!ebook_page_forward()) {
        s_tts_auto = false;
        if (s_mode == EBOOK_MODE_READ) {
            refresh_reader_chapter_hint();
        } else if (s_mode == EBOOK_MODE_SETTINGS) {
            refresh_settings();
        }
        return;
    }
    if (!s_decoder.text_buf[0] || s_page_file_len == 0) {
        s_tts_auto = false;
        return;
    }
    ebook_tts_speak_current_page();
    if (s_mode == EBOOK_MODE_SETTINGS) {
        refresh_settings();
    }
}
#endif

static void toggle_encoding(void)
{
#if XIAOMIAO_FEATURE_TTS
    ebook_tts_stop_auto();
#endif
    txt_encoding_t next = txt_encoding_next(prefs_to_txt_enc());
    app_prefs_set_txt_encoding(next == TXT_ENC_GBK ? APP_TXT_ENC_GBK : APP_TXT_ENC_UTF8);
    apply_decoder_encoding();
    page_stack_clear();
    refresh_settings();
}

static void do_scan_chapters(void)
{
    const char *path = current_book_path();
    if (!path) {
        return;
    }
    lv_label_set_text(s_hint, i18n_ebook_ch_scanning());
    lv_refr_now(lv_disp_get_default());

    uint32_t n = txt_chapters_scan(path, prefs_to_txt_enc());
    char msg[40];
    if (n > 0) {
        snprintf(msg, sizeof(msg), "%s: %lu", i18n_ebook_ch_done(),
                 (unsigned long)n);
        lv_label_set_text(s_hint, msg);
        s_ch_count = n;
    } else {
        lv_label_set_text(s_hint, i18n_ebook_ch_fail());
        s_ch_count = 0;
    }
    refresh_settings();
}

static void enter_chapters(void)
{
    const char *path = current_book_path();
    chapters_reset();
    if (!path) {
        lv_label_set_text(s_hint, i18n_ebook_ch_empty());
        return;
    }

    s_ch_count = txt_chapters_count(path);
    if (s_ch_count == 0) {
        lv_label_set_text(s_hint, i18n_ebook_ch_empty());
        refresh_settings();
        return;
    }

    s_ch_sel = 0;
    s_ch_top = 0;
    s_mode = EBOOK_MODE_CHAPTERS;
    refresh_chapters();
}

static void leave_chapters(void)
{
    chapters_reset();
    s_mode = EBOOK_MODE_SETTINGS;
    refresh_settings();
}

static void jump_chapter(void)
{
    const char *path = current_book_path();
    uint32_t off = 0;
    if (!path || s_ch_sel >= s_ch_count) {
        return;
    }
    if (!txt_chapters_get(path, s_ch_sel, &off, NULL, 0)) {
        return;
    }
    s_read_offset = off;
    if (s_decoder_open && s_read_offset >= s_decoder.file_size) {
        s_read_offset = 0;
    }
    page_stack_clear();
    chapters_reset();
    save_progress();
    s_mode = EBOOK_MODE_READ;
    refresh_reader();
}

static void settings_activate(void)
{
    const char *name = current_book_name();

    switch (s_set_sel) {
    case EBOOK_SET_ENCODING:
        toggle_encoding();
        break;
#if XIAOMIAO_FEATURE_TTS
    case EBOOK_SET_TTS:
        if (xiaomiao_tts_is_playing() || s_tts_auto) {
            ebook_tts_stop_auto();
            refresh_settings();
            lv_label_set_text(s_hint, i18n_ebook_tts_stop());
        } else if (!xiaomiao_tts_ready()) {
            refresh_settings();
            lv_label_set_text(s_hint, i18n_ebook_tts_fail());
        } else if (!s_decoder.text_buf[0]) {
            refresh_settings();
            lv_label_set_text(s_hint, i18n_ebook_tts_fail());
        } else {
            /* Start continuous read; return to reader so pages can flip. */
            ebook_tts_speak_current_page();
            if (s_tts_auto) {
                leave_settings();
            } else {
                refresh_settings();
                lv_label_set_text(s_hint, i18n_ebook_tts_fail());
            }
        }
        break;
#endif
    case EBOOK_SET_SCAN_CH:
        do_scan_chapters();
        break;
    case EBOOK_SET_OPEN_CH:
        enter_chapters();
        break;
    case EBOOK_SET_ADD_BM:
        if (name) {
            app_prefs_ebook_set_bookmark(name, s_read_offset);
            lv_label_set_text(s_hint, i18n_ebook_bm_ok());
        }
        refresh_settings();
        break;
    case EBOOK_SET_GOTO_BM: {
        uint32_t off = 0;
        if (name && app_prefs_ebook_get_bookmark(name, &off)) {
            if (s_decoder_open && off >= s_decoder.file_size) {
                off = 0;
            }
            s_read_offset = off;
            page_stack_clear();
            leave_settings();
        } else {
            lv_label_set_text(s_hint, i18n_ebook_bm_none());
        }
        break;
    }
    case EBOOK_SET_CLEAR_BM:
        if (name) {
            app_prefs_ebook_clear_bookmark(name);
            lv_label_set_text(s_hint, i18n_ebook_bm_cleared());
        }
        refresh_settings();
        break;
    default:
        break;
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
    lv_obj_set_width(s_hdr_title, sw - 48);
    lv_label_set_long_mode(s_hdr_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_hdr_title, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_title, ui_color(th->accent), 0);
    lv_obj_align(s_hdr_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_hdr_pos = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr_pos, s_font, 0);
    lv_obj_set_style_text_color(s_hdr_pos, ui_color(th->text_dim), 0);
    lv_obj_align(s_hdr_pos, LV_ALIGN_TOP_RIGHT, -6, 4);

    for (uint32_t i = 0; i < EBOOK_LIST_ROWS; i++) {
        lv_coord_t y = EBOOK_LIST_Y + (lv_coord_t)(i * EBOOK_ROW_H);
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_set_size(row, sw - 10, EBOOK_ROW_H - 2);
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
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 4, 0);
        s_rows[i] = row;
        s_labels[i] = lbl;
    }

    /* Reader: 6 lines; leftover (was ~7th line) spread as line_space. */
    {
        lv_coord_t line_h = s_font ? lv_font_get_line_height(s_font) : 13;
        lv_coord_t gap = 0;
        if (EBOOK_READ_LINES > 1) {
            lv_coord_t used = (lv_coord_t)(EBOOK_READ_LINES * line_h);
            lv_coord_t leftover = EBOOK_LIST_H - used;
            if (leftover < 0) {
                leftover = 0;
            }
            gap = leftover / (EBOOK_READ_LINES - 1);
        }
        lv_coord_t text_h = (lv_coord_t)(EBOOK_READ_LINES * line_h
                                         + (EBOOK_READ_LINES - 1) * gap);

        s_text = lv_label_create(scr);
        lv_obj_set_size(s_text, sw - 10, text_h);
        lv_obj_set_pos(s_text, 5, EBOOK_LIST_Y);
        lv_label_set_long_mode(s_text, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(s_text, s_font, 0);
        lv_obj_set_style_text_color(s_text, ui_color(th->text), 0);
        lv_obj_set_style_text_align(s_text, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_line_space(s_text, gap, 0);
        lv_obj_add_flag(s_text, LV_OBJ_FLAG_HIDDEN);
    }

    s_hint = lv_label_create(scr);
    lv_obj_set_width(s_hint, sw - 10);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_label_set_text(s_hint, i18n_nav_hint());
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_LEFT, 5, -4);

    return scr;
}

void ebook_page_build(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    s_mode = EBOOK_MODE_LIST;
    s_sel = 0;
    s_list_top = 0;
    s_set_sel = 0;
    s_set_top = 0;
    s_decoder_open = false;
    s_page_file_len = 0;
    page_stack_clear();
    s_files = NULL;
    s_ch_count = 0;
#if XIAOMIAO_FEATURE_TTS
    s_tts_auto = false;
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
    s_text = NULL;
    for (int i = 0; i < EBOOK_LIST_ROWS; i++) {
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

static void ebook_page_enter(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    player_page_release_lrc();

    ensure_ui();
    scan_books();
    s_mode = EBOOK_MODE_LIST;
    lv_scr_load(s_scr);
    refresh_list();
    lv_refr_now(lv_disp_get_default());
}

static void ebook_page_exit(void)
{
    close_book();
    free(s_files);
    s_files = NULL;
    s_file_count = 0;
    destroy_ui();
}

void ebook_page_on_key(uint32_t key)
{
    if (s_mode == EBOOK_MODE_CHAPTERS) {
        switch (key) {
        case LV_KEY_UP:
            if (s_ch_sel > 0) {
                s_ch_sel--;
                refresh_chapters();
            }
            break;
        case LV_KEY_DOWN:
            if (s_ch_count > 0 && s_ch_sel + 1 < s_ch_count) {
                s_ch_sel++;
                refresh_chapters();
            }
            break;
        case LV_KEY_ENTER:
            jump_chapter();
            break;
        case LV_KEY_ESC:
            leave_chapters();
            break;
        default:
            break;
        }
        return;
    }

    if (s_mode == EBOOK_MODE_SETTINGS) {
        switch (key) {
        case LV_KEY_UP:
            if (s_set_sel > 0) {
                s_set_sel--;
                refresh_settings();
            }
            break;
        case LV_KEY_DOWN:
            if (s_set_sel + 1 < EBOOK_SET_COUNT) {
                s_set_sel++;
                refresh_settings();
            }
            break;
        case LV_KEY_ENTER:
            settings_activate();
            break;
        case LV_KEY_ESC:
            leave_settings();
            break;
        default:
            break;
        }
        return;
    }

    if (s_mode == EBOOK_MODE_READ) {
        switch (key) {
        case LV_KEY_UP: {
#if XIAOMIAO_FEATURE_TTS
            ebook_tts_stop_auto();
#endif
            uint32_t prev = 0;
            if (page_stack_pop(&prev)) {
                s_read_offset = prev;
                refresh_reader();
                save_progress();
            }
            break;
        }
        case LV_KEY_DOWN:
#if XIAOMIAO_FEATURE_TTS
            ebook_tts_stop_auto();
            (void)ebook_page_forward();
#else
            if (s_page_file_len > 0
                && s_read_offset + s_page_file_len < s_decoder.file_size) {
                page_stack_push(s_read_offset);
                s_read_offset += s_page_file_len;
                refresh_reader();
                save_progress();
            } else if (s_page_file_len > 0
                       && s_read_offset + s_page_file_len >= s_decoder.file_size
                       && s_read_offset < s_decoder.file_size) {
                /* Last partial page — stay, show (end) on next down */
                page_stack_push(s_read_offset);
                s_read_offset = s_decoder.file_size;
                refresh_reader();
                save_progress();
            }
#endif
            break;
        case LV_KEY_ENTER:
            enter_settings();
            break;
        case LV_KEY_ESC:
            close_book();
            break;
        default:
            break;
        }
        return;
    }

    if (s_file_count <= 0) {
        if (key == LV_KEY_ESC) {
            page_back();
        }
        return;
    }

    switch (key) {
    case LV_KEY_UP:
        if (s_sel > 0) {
            s_sel--;
            clamp_scroll(&s_sel, &s_list_top, (uint32_t)s_file_count);
            refresh_list();
        }
        break;
    case LV_KEY_DOWN:
        if (s_sel + 1 < (uint32_t)s_file_count) {
            s_sel++;
            clamp_scroll(&s_sel, &s_list_top, (uint32_t)s_file_count);
            refresh_list();
        }
        break;
    case LV_KEY_ENTER:
        open_book();
        break;
    case LV_KEY_ESC:
        page_back();
        break;
    default:
        break;
    }
}

const page_interface_t page_ebook_interface = {
    .id = PAGE_EBOOK,
    .init = ebook_page_enter,
#if XIAOMIAO_FEATURE_TTS
    .update = ebook_page_update,
#else
    .update = NULL,
#endif
    .exit = ebook_page_exit,
};
