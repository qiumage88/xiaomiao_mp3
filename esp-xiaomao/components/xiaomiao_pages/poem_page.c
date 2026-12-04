/**
 * @file poem_page.c
 * @brief 诗词斩 — daily 1 poem with recite MP3.
 */
#include "poem_page.h"
#include "home_wallpaper.h"

#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_POEM

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_i18n.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "board_time.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "mp3.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_io.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"

#if XIAOMIAO_FEATURE_MUSIC
#include "apps_music.h"
#endif
#if XIAOMIAO_FEATURE_TTS
#include "xiaomiao_tts.h"
#endif

static const char *TAG = "poem";

#define POEM_ID_MAX     16
#define POEM_TITLE_MAX  40
#define POEM_AUTHOR_MAX 24
#define POEM_BODY_MAX   320
#define POEM_TRANS_MAX  160
#define POEM_NOTE_MAX   96
#define POEM_LINE_MAX   520
#define POEM_PAGE_CHARS 36
#define POEM_AUDIO_STACK (12 * 1024)

typedef enum {
    POEM_UI_STUDY = 0,
    POEM_UI_DONE,
    POEM_UI_EMPTY,
} poem_ui_t;

typedef enum {
    POEM_VIEW_BODY = 0,  /* 原文 */
    POEM_VIEW_TRANS,     /* 白话译文 */
    POEM_VIEW_NOTE,      /* 赏析简注 */
} poem_view_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr;
static lv_obj_t *s_meta;
static lv_obj_t *s_body;
static lv_obj_t *s_hint;
static const lv_font_t *s_font;

static poem_ui_t s_ui;
static poem_view_t s_view;
static int s_text_page;
static int s_cur;

static char s_deck_path[160];
static uint32_t *s_offsets;
static uint16_t s_total;
static app_poem_progress_t s_prog;

static char s_cur_id[POEM_ID_MAX];
static char s_cur_title[POEM_TITLE_MAX];
static char s_cur_author[POEM_AUTHOR_MAX];
static char s_cur_dynasty[16];
static char s_cur_body[POEM_BODY_MAX];
static char s_cur_trans[POEM_TRANS_MAX];
static char s_cur_note[POEM_NOTE_MAX];
static char s_body_disp[POEM_BODY_MAX];
static char s_page_buf[POEM_TRANS_MAX];

static TaskHandle_t s_audio_task;
static volatile bool s_audio_abort;
static char s_audio_path[160];

static void trim_inplace(char *s)
{
    if (!s) {
        return;
    }
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (p != s) {
        memmove(s, p, strlen(p) + 1);
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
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

static uint16_t today_key(void)
{
    struct tm tm_now;
    if (!board_time_get_local(&tm_now)) {
        return 1;
    }
    return (uint16_t)(((tm_now.tm_year % 100) * 400) + (tm_now.tm_mon * 32) + tm_now.tm_mday);
}

static uint32_t xorshift32(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x ? x : 0xA5A5u;
    return *state;
}

static bool file_ok(const char *path)
{
    struct stat st;
    return path && path[0] && sd_io_stat(path, &st) == 0 && st.st_size > 64;
}

static void stop_music(void)
{
#if XIAOMIAO_FEATURE_MUSIC
    if (apps_music_is_playing()) {
        apps_music_pause();
    }
    if (apps_music_is_paused()) {
        apps_music_release_paused_resources();
    }
#endif
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_ready()) {
        xiaomiao_tts_stop();
    }
#endif
}

static void audio_stop(void)
{
    s_audio_abort = true;
    audio_sink_stop();
    for (int i = 0; i < 100 && s_audio_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void progress_save(void)
{
    app_prefs_poem_set_progress(&s_prog);
}

static void slash_to_newline(const char *in, char *out, size_t out_len)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 1 < out_len; p++) {
        if (*p == '/') {
            out[o++] = '\n';
        } else {
            out[o++] = *p;
        }
    }
    out[o] = '\0';
}

static size_t utf8_clen(unsigned char c)
{
    if (c < 0x80) {
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        return 2;
    }
    if ((c & 0xF0) == 0xE0) {
        return 3;
    }
    if ((c & 0xF8) == 0xF0) {
        return 4;
    }
    return 1;
}

static int utf8_count(const char *s)
{
    int n = 0;
    for (const char *p = s; *p; ) {
        size_t k = utf8_clen((unsigned char)*p);
        p += k;
        n++;
    }
    return n;
}

/** Copy page `page` (0-based) of `src` into out; returns total pages (>=1). */
static int utf8_page_copy(const char *src, int page, char *out, size_t out_len, int chars_per_page)
{
    if (!src || !src[0]) {
        if (out && out_len) {
            out[0] = '\0';
        }
        return 1;
    }
    int total_chars = utf8_count(src);
    int pages = (total_chars + chars_per_page - 1) / chars_per_page;
    if (pages < 1) {
        pages = 1;
    }
    if (page < 0) {
        page = 0;
    }
    if (page >= pages) {
        page = pages - 1;
    }
    int skip = page * chars_per_page;
    const char *p = src;
    for (int i = 0; i < skip && *p; i++) {
        p += utf8_clen((unsigned char)*p);
    }
    size_t o = 0;
    for (int i = 0; i < chars_per_page && *p && o + 4 < out_len; i++) {
        size_t k = utf8_clen((unsigned char)*p);
        if (o + k >= out_len) {
            break;
        }
        memcpy(out + o, p, k);
        o += k;
        p += k;
    }
    out[o] = '\0';
    return pages;
}

static const char *view_source(void)
{
    if (s_view == POEM_VIEW_TRANS) {
        return s_cur_trans[0] ? s_cur_trans : i18n_poem_note_hidden();
    }
    if (s_view == POEM_VIEW_NOTE) {
        return s_cur_note[0] ? s_cur_note : i18n_poem_note_hidden();
    }
    return s_body_disp[0] ? s_body_disp : "-";
}

static int view_page_count(void)
{
    return utf8_page_copy(view_source(), 0, s_page_buf, sizeof(s_page_buf), POEM_PAGE_CHARS);
}

static bool index_deck(void)
{
    free(s_offsets);
    s_offsets = NULL;
    s_total = 0;
    FILE *f = sd_io_fopen(s_deck_path, "rb");
    if (!f) {
        return false;
    }
    size_t cap = 64;
    s_offsets = (uint32_t *)malloc(cap * sizeof(uint32_t));
    if (!s_offsets) {
        sd_io_fclose(f);
        return false;
    }
    char line[POEM_LINE_MAX];
    long pos = 0;
    while (sd_io_fgets(line, sizeof(line), f)) {
        long next = sd_io_ftell(f);
        if (line[0] == '#' || line[0] == '\0' || line[0] == '\n' || line[0] == '\r') {
            pos = next;
            continue;
        }
        if (s_total >= cap) {
            cap *= 2;
            uint32_t *n = (uint32_t *)realloc(s_offsets, cap * sizeof(uint32_t));
            if (!n) {
                break;
            }
            s_offsets = n;
        }
        s_offsets[s_total++] = (uint32_t)pos;
        pos = next;
    }
    sd_io_fclose(f);
    return s_total > 0;
}

static bool parse_line(char *buf)
{
    /* id \t title \t author \t dynasty \t body \t translation \t note
     * legacy 6-col: id..body \t note (no translation) */
    char *f[7];
    int ncols = 1;
    f[0] = buf;
    for (int i = 1; i < 7; i++) {
        char *t = strchr(f[i - 1], '\t');
        if (!t) {
            break;
        }
        *t = '\0';
        f[i] = t + 1;
        ncols = i + 1;
    }
    if (ncols < 6) {
        return false;
    }
    for (int i = 0; i < ncols; i++) {
        trim_inplace(f[i]);
    }
    if (!f[0][0] || !f[1][0]) {
        return false;
    }
    strncpy(s_cur_id, f[0], sizeof(s_cur_id) - 1);
    s_cur_id[sizeof(s_cur_id) - 1] = '\0';
    strncpy(s_cur_title, f[1], sizeof(s_cur_title) - 1);
    s_cur_title[sizeof(s_cur_title) - 1] = '\0';
    strncpy(s_cur_author, f[2], sizeof(s_cur_author) - 1);
    s_cur_author[sizeof(s_cur_author) - 1] = '\0';
    strncpy(s_cur_dynasty, f[3], sizeof(s_cur_dynasty) - 1);
    s_cur_dynasty[sizeof(s_cur_dynasty) - 1] = '\0';
    strncpy(s_cur_body, f[4], sizeof(s_cur_body) - 1);
    s_cur_body[sizeof(s_cur_body) - 1] = '\0';
    if (ncols >= 7) {
        strncpy(s_cur_trans, f[5], sizeof(s_cur_trans) - 1);
        s_cur_trans[sizeof(s_cur_trans) - 1] = '\0';
        strncpy(s_cur_note, f[6], sizeof(s_cur_note) - 1);
        s_cur_note[sizeof(s_cur_note) - 1] = '\0';
    } else {
        s_cur_trans[0] = '\0';
        strncpy(s_cur_note, f[5], sizeof(s_cur_note) - 1);
        s_cur_note[sizeof(s_cur_note) - 1] = '\0';
    }
    slash_to_newline(s_cur_body, s_body_disp, sizeof(s_body_disp));
    return true;
}

static bool load_row(uint16_t idx)
{
    if (!s_offsets || idx >= s_total) {
        return false;
    }
    FILE *f = sd_io_fopen(s_deck_path, "rb");
    if (!f) {
        return false;
    }
    sd_io_fseek(f, (long)s_offsets[idx], SEEK_SET);
    char line[POEM_LINE_MAX];
    bool ok = false;
    if (sd_io_fgets(line, sizeof(line), f)) {
        ok = parse_line(line);
    }
    sd_io_fclose(f);
    return ok;
}

static void assign_today(void)
{
    uint16_t key = today_key();
    if (s_prog.yday == key && s_prog.today_count > 0) {
        return;
    }
    uint16_t n = APP_POEM_DAILY_N;
    if (n > s_total) {
        n = s_total;
    }
    memset(s_prog.done, 0, sizeof(s_prog.done));
    s_prog.today_ok = 0;
    s_prog.today_count = n;
    s_prog.yday = key;
    uint32_t rng = s_prog.rng;
    if (rng == 0) {
        rng = ((uint32_t)key << 8) ^ 0x70EFu;
    }
    for (uint16_t i = 0; i < n; i++) {
        s_prog.indices[i] = (uint16_t)(xorshift32(&rng) % s_total);
    }
    s_prog.rng = rng;
    progress_save();
    ESP_LOGI(TAG, "today poem idx=%u", (unsigned)s_prog.indices[0]);
}

static bool all_done(void)
{
    return s_prog.today_count > 0 && s_prog.today_ok >= s_prog.today_count;
}

static void audio_task(void *arg)
{
    (void)arg;
    char path[160];
    strncpy(path, s_audio_path, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    stop_music();
    mp3_play_song_task((uint8_t *)path);
    s_audio_task = NULL;
    vTaskDelete(NULL);
}

static void play_audio(void)
{
    if (!s_cur_id[0]) {
        return;
    }
    snprintf(s_audio_path, sizeof(s_audio_path), "%s/%s.mp3", XIAOMIAO_POEM_AUDIO_DIR, s_cur_id);
    if (!file_ok(s_audio_path)) {
        if (s_hint) {
            lv_label_set_text(s_hint, i18n_poem_no_audio());
        }
        return;
    }
    audio_stop();
    s_audio_abort = false;
    if (xTaskCreate(audio_task, "poem_aud", POEM_AUDIO_STACK, NULL, 5, &s_audio_task) != pdPASS) {
        s_audio_task = NULL;
    }
}

static void refresh_ui(void);

static void mark_known(void)
{
    audio_stop();
    if (s_cur >= 0 && s_cur < (int)s_prog.today_count && s_prog.done[s_cur] == 0) {
        s_prog.done[s_cur] = 1;
        s_prog.today_ok++;
        if (s_prog.today_ok == 1 && s_prog.days_studied < 65535) {
            s_prog.days_studied++;
        }
        if (s_prog.total_known < 65535) {
            s_prog.total_known++;
        }
        progress_save();
    }
    s_ui = POEM_UI_DONE;
    refresh_ui();
}

static void refresh_ui(void)
{
    if (!s_scr) {
        return;
    }
    const ui_theme_t *th = ui_theme_get();

    if (s_ui == POEM_UI_EMPTY) {
        lv_label_set_text(s_hdr, i18n_poem_title());
        lv_label_set_text(s_meta, "");
        lv_label_set_text(s_body, i18n_poem_empty());
        lv_label_set_text(s_hint, i18n_poem_hint_done());
        return;
    }
    if (s_ui == POEM_UI_DONE) {
        lv_label_set_text(s_hdr, i18n_poem_title());
        lv_label_set_text(s_meta, "");
        lv_label_set_text(s_body, i18n_poem_done());
        lv_label_set_text(s_hint, i18n_poem_hint_done());
        return;
    }

    char meta[72];
    const char *vlabel = (s_view == POEM_VIEW_TRANS) ? i18n_poem_view_trans()
                        : (s_view == POEM_VIEW_NOTE)  ? i18n_poem_view_note()
                                                      : i18n_poem_view_body();
    int pages = utf8_page_copy(view_source(), s_text_page, s_page_buf, sizeof(s_page_buf),
                               POEM_PAGE_CHARS);
    if (s_text_page >= pages) {
        s_text_page = pages - 1;
        (void)utf8_page_copy(view_source(), s_text_page, s_page_buf, sizeof(s_page_buf),
                             POEM_PAGE_CHARS);
    }
    snprintf(meta, sizeof(meta), "%s·%s | %s %d/%d", s_cur_author, s_cur_dynasty, vlabel,
             s_text_page + 1, pages);
    lv_label_set_text(s_hdr, s_cur_title);
    lv_label_set_text(s_meta, meta);
    lv_label_set_text(s_body, s_page_buf);
    if (s_view == POEM_VIEW_BODY) {
        lv_label_set_text(s_hint, i18n_poem_hint());
    } else if (s_view == POEM_VIEW_TRANS) {
        lv_label_set_text(s_hint, i18n_poem_hint_trans());
    } else {
        lv_label_set_text(s_hint, i18n_poem_hint_note());
    }
    lv_obj_set_style_text_color(s_hdr, ui_color(th->accent), 0);
    lv_obj_set_style_text_color(s_meta, ui_color(th->text_dim), 0);
    lv_obj_set_style_text_color(s_body, ui_color(th->text), 0);
}

static void show_card(void)
{
    if (s_total == 0) {
        s_ui = POEM_UI_EMPTY;
        refresh_ui();
        return;
    }
    if (all_done()) {
        s_ui = POEM_UI_DONE;
        refresh_ui();
        return;
    }
    s_ui = POEM_UI_STUDY;
    s_cur = 0;
    s_view = POEM_VIEW_BODY;
    s_text_page = 0;
    (void)load_row(s_prog.indices[0]);
    refresh_ui();
    play_audio();
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_hdr = s_meta = s_body = s_hint = NULL;
    lv_obj_del_async(old);
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    ensure_font();
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    s_scr = lv_obj_create(NULL);
    lv_obj_set_size(s_scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(s_scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(s_scr, 0, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    ui_wallpaper_attach(s_scr);

    s_hdr = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_hdr, s_font, 0);
    lv_obj_set_width(s_hdr, sw - 8);
    lv_label_set_long_mode(s_hdr, LV_LABEL_LONG_DOT);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_LEFT, 4, 2);

    s_meta = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_meta, s_font, 0);
    lv_obj_set_width(s_meta, sw - 8);
    lv_label_set_long_mode(s_meta, LV_LABEL_LONG_DOT);
    lv_obj_align(s_meta, LV_ALIGN_TOP_LEFT, 4, 16);

    s_body = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_body, s_font, 0);
    lv_obj_set_width(s_body, sw - 8);
    lv_obj_set_height(s_body, 78);
    lv_label_set_long_mode(s_body, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_body, LV_ALIGN_TOP_LEFT, 4, 30);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);

    s_hint = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_hint, sw - 8);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -2);
}

static void open_deck(void)
{
    snprintf(s_deck_path, sizeof(s_deck_path), "%s/poems_shuf.tsv", XIAOMIAO_POEM_DIR);
    if (!file_ok(s_deck_path)) {
        snprintf(s_deck_path, sizeof(s_deck_path), "%s/poems.tsv", XIAOMIAO_POEM_DIR);
    }
    if (!file_ok(s_deck_path) || !index_deck()) {
        s_deck_path[0] = '\0';
        s_ui = POEM_UI_EMPTY;
        refresh_ui();
        return;
    }
    app_prefs_poem_get_progress(&s_prog);
    assign_today();
    show_card();
}

static void session_reset(void)
{
    audio_stop();
    free(s_offsets);
    s_offsets = NULL;
    s_total = 0;
    s_cur = -1;
    s_view = POEM_VIEW_BODY;
    s_text_page = 0;
    s_cur_id[0] = s_cur_title[0] = s_cur_author[0] = '\0';
    s_cur_body[0] = s_cur_trans[0] = s_cur_note[0] = s_body_disp[0] = '\0';
}

void poem_page_build(void)
{
    ensure_font();
}

static void poem_page_enter(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    stop_music();
    ensure_ui();
    session_reset();
    open_deck();
    lv_scr_load(s_scr);
    lv_refr_now(lv_disp_get_default());
}

static void poem_page_update(void) {}

static void poem_page_exit(void)
{
    session_reset();
    destroy_ui();
}

void poem_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        audio_stop();
        page_back();
        return;
    }
    if (s_ui == POEM_UI_EMPTY || s_ui == POEM_UI_DONE) {
        if (key == LV_KEY_ENTER) {
            page_back();
        }
        return;
    }
    switch (key) {
    case LV_KEY_ENTER:
        /* B: 原文 → 白话 → 赏析 → 原文 */
        s_view = (poem_view_t)((s_view + 1) % 3);
        s_text_page = 0;
        refresh_ui();
        break;
    case LV_KEY_DOWN:
        /* Next page of current view */
        if (s_text_page + 1 < view_page_count()) {
            s_text_page++;
            refresh_ui();
        }
        break;
    case LV_KEY_RIGHT:
        if (s_text_page + 1 < view_page_count()) {
            s_text_page++;
            refresh_ui();
        } else {
            /* End of pages → next view */
            s_view = (poem_view_t)((s_view + 1) % 3);
            s_text_page = 0;
            refresh_ui();
        }
        break;
    case LV_KEY_UP:
        if (s_text_page > 0) {
            s_text_page--;
            refresh_ui();
        } else if (s_view != POEM_VIEW_BODY) {
            s_view = (poem_view_t)(s_view - 1);
            s_text_page = view_page_count() - 1;
            if (s_text_page < 0) {
                s_text_page = 0;
            }
            refresh_ui();
        } else {
            mark_known();
        }
        break;
    case LV_KEY_LEFT:
        play_audio();
        break;
    default:
        break;
    }
}

const page_interface_t page_poem_interface = {
    .id = PAGE_POEM,
    .init = poem_page_enter,
    .update = poem_page_update,
    .exit = poem_page_exit,
};

#else

void poem_page_build(void) {}
void poem_page_on_key(uint32_t key) { (void)key; }

const page_interface_t page_poem_interface = {
    .id = PAGE_POEM,
    .init = NULL,
    .update = NULL,
    .exit = NULL,
};

#endif
