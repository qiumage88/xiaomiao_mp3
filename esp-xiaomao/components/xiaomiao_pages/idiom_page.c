/**
 * @file idiom_page.c
 * @brief 成语斩 — daily 5 idioms with recite MP3.
 */
#include "idiom_page.h"
#include "home_wallpaper.h"

#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_IDIOM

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

#define IDIOM_ID_MAX     16
#define IDIOM_WORD_MAX   32
#define IDIOM_PY_MAX     64
#define IDIOM_MEAN_MAX   96
#define IDIOM_LINE_MAX   256
#define IDIOM_PAGE_CHARS 28
#define IDIOM_AUDIO_STACK (12 * 1024)
#define IDIOM_HIGHLIGHT  0xFFE066

typedef enum {
    IDIOM_UI_STUDY = 0,
    IDIOM_UI_DONE,
    IDIOM_UI_EMPTY,
} idiom_ui_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr;
static lv_obj_t *s_word_panel;
static lv_obj_t *s_word;
static lv_obj_t *s_py;
static lv_obj_t *s_mean;
static lv_obj_t *s_hint;
static const lv_font_t *s_font;
static const lv_font_t *s_font_big;

static idiom_ui_t s_ui;
static bool s_show_back;
static int s_mean_page;
static int s_cur;

static char s_deck_path[160];
static uint32_t *s_offsets;
static uint16_t s_total;
static app_idiom_progress_t s_prog;

static char s_cur_id[IDIOM_ID_MAX];
static char s_cur_word[IDIOM_WORD_MAX];
static char s_cur_py[IDIOM_PY_MAX];
static char s_cur_mean[IDIOM_MEAN_MAX];
static char s_mean_page_buf[IDIOM_MEAN_MAX];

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

static size_t idiom_utf8_clen(unsigned char c)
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

static int idiom_utf8_count(const char *s)
{
    int n = 0;
    for (const char *p = s; *p; ) {
        p += idiom_utf8_clen((unsigned char)*p);
        n++;
    }
    return n;
}

static int idiom_mean_pages(void)
{
    if (!s_cur_mean[0]) {
        return 1;
    }
    int chars = idiom_utf8_count(s_cur_mean);
    int pages = (chars + IDIOM_PAGE_CHARS - 1) / IDIOM_PAGE_CHARS;
    return pages > 0 ? pages : 1;
}

static void idiom_mean_page_copy(int page, char *out, size_t out_len)
{
    out[0] = '\0';
    if (!s_cur_mean[0]) {
        return;
    }
    int pages = idiom_mean_pages();
    if (page < 0) {
        page = 0;
    }
    if (page >= pages) {
        page = pages - 1;
    }
    int skip = page * IDIOM_PAGE_CHARS;
    const char *p = s_cur_mean;
    for (int i = 0; i < skip && *p; i++) {
        p += idiom_utf8_clen((unsigned char)*p);
    }
    size_t o = 0;
    for (int i = 0; i < IDIOM_PAGE_CHARS && *p && o + 4 < out_len; i++) {
        size_t k = idiom_utf8_clen((unsigned char)*p);
        if (o + k >= out_len) {
            break;
        }
        memcpy(out + o, p, k);
        o += k;
        p += k;
    }
    out[o] = '\0';
}

static void ensure_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
#if LV_FONT_MONTSERRAT_14
    s_font_big = &lv_font_montserrat_14;
#else
    s_font_big = s_font;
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
    app_prefs_idiom_set_progress(&s_prog);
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
    char line[IDIOM_LINE_MAX];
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

static bool parse_line(char *buf, char *id, size_t idlen, char *word, size_t wlen,
                       char *py, size_t plen, char *mean, size_t mlen)
{
    char *c1 = strchr(buf, '\t');
    if (!c1) {
        return false;
    }
    *c1 = '\0';
    char *c2 = strchr(c1 + 1, '\t');
    if (!c2) {
        return false;
    }
    *c2 = '\0';
    char *c3 = strchr(c2 + 1, '\t');
    if (!c3) {
        return false;
    }
    *c3 = '\0';
    trim_inplace(buf);
    trim_inplace(c1 + 1);
    trim_inplace(c2 + 1);
    trim_inplace(c3 + 1);
    if (!buf[0] || !(c1 + 1)[0]) {
        return false;
    }
    strncpy(id, buf, idlen - 1);
    id[idlen - 1] = '\0';
    strncpy(word, c1 + 1, wlen - 1);
    word[wlen - 1] = '\0';
    strncpy(py, c2 + 1, plen - 1);
    py[plen - 1] = '\0';
    strncpy(mean, c3 + 1, mlen - 1);
    mean[mlen - 1] = '\0';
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
    char line[IDIOM_LINE_MAX];
    bool ok = false;
    if (sd_io_fgets(line, sizeof(line), f)) {
        ok = parse_line(line, s_cur_id, sizeof(s_cur_id), s_cur_word, sizeof(s_cur_word),
                        s_cur_py, sizeof(s_cur_py), s_cur_mean, sizeof(s_cur_mean));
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
    uint16_t n = APP_IDIOM_DAILY_N;
    if (n > s_total) {
        n = s_total;
    }
    memset(s_prog.done, 0, sizeof(s_prog.done));
    s_prog.today_ok = 0;
    s_prog.today_count = n;
    s_prog.yday = key;
    uint32_t rng = s_prog.rng;
    if (rng == 0) {
        rng = ((uint32_t)key << 16) ^ 0x1D10Fu;
    }
    for (uint16_t i = 0; i < n; i++) {
        uint16_t pick = 0;
        for (int tries = 0; tries < 64; tries++) {
            pick = (uint16_t)(xorshift32(&rng) % s_total);
            bool dup = false;
            for (uint16_t j = 0; j < i; j++) {
                if (s_prog.indices[j] == pick) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                break;
            }
        }
        s_prog.indices[i] = pick;
    }
    s_prog.rng = rng;
    progress_save();
}

static int find_next_pending(int from)
{
    if (s_prog.today_count == 0) {
        return -1;
    }
    for (int step = 0; step < (int)s_prog.today_count; step++) {
        int i = (from + step) % (int)s_prog.today_count;
        if (s_prog.done[i] == 0) {
            return i;
        }
    }
    return -1;
}

static bool all_done(void)
{
    return find_next_pending(0) < 0 && s_prog.today_count > 0;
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
    snprintf(s_audio_path, sizeof(s_audio_path), "%s/%s.mp3", XIAOMIAO_IDIOM_AUDIO_DIR, s_cur_id);
    if (!file_ok(s_audio_path)) {
        if (s_hint) {
            lv_label_set_text(s_hint, i18n_idiom_no_audio());
        }
        return;
    }
    audio_stop();
    s_audio_abort = false;
    if (xTaskCreate(audio_task, "idiom_aud", IDIOM_AUDIO_STACK, NULL, 5, &s_audio_task) != pdPASS) {
        s_audio_task = NULL;
    }
}

static void load_current(void)
{
    s_cur_id[0] = s_cur_word[0] = s_cur_py[0] = s_cur_mean[0] = '\0';
    if (s_cur < 0 || s_cur >= (int)s_prog.today_count) {
        return;
    }
    (void)load_row(s_prog.indices[s_cur]);
}

static void refresh_ui(void);
static void show_card(void);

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
    s_show_back = false;
    s_mean_page = 0;
    if (all_done()) {
        s_ui = IDIOM_UI_DONE;
        refresh_ui();
        return;
    }
    s_cur = find_next_pending(s_cur + 1);
    show_card();
}

static void mark_again(void)
{
    audio_stop();
    s_show_back = false;
    s_mean_page = 0;
    s_cur = find_next_pending(s_cur + 1);
    if (s_cur < 0) {
        s_cur = find_next_pending(0);
    }
    show_card();
}

static void show_card(void)
{
    if (s_ui == IDIOM_UI_EMPTY) {
        refresh_ui();
        return;
    }
    if (all_done()) {
        s_ui = IDIOM_UI_DONE;
        refresh_ui();
        return;
    }
    if (s_cur < 0) {
        s_cur = find_next_pending(0);
    }
    s_ui = IDIOM_UI_STUDY;
    load_current();
    refresh_ui();
    play_audio();
}

static void refresh_ui(void)
{
    if (!s_scr) {
        return;
    }
    const ui_theme_t *th = ui_theme_get();

    if (s_ui == IDIOM_UI_EMPTY) {
        lv_label_set_text(s_hdr, i18n_idiom_title());
        if (s_word_panel) {
            lv_obj_add_flag(s_word_panel, LV_OBJ_FLAG_HIDDEN);
        }
        lv_label_set_text(s_word, i18n_idiom_empty());
        lv_label_set_text(s_py, "");
        lv_label_set_text(s_mean, "");
        lv_label_set_text(s_hint, i18n_idiom_hint_done());
        return;
    }
    if (s_ui == IDIOM_UI_DONE) {
        char hdr[40];
        snprintf(hdr, sizeof(hdr), "%u/%u", (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count);
        lv_label_set_text(s_hdr, hdr);
        if (s_word_panel) {
            lv_obj_clear_flag(s_word_panel, LV_OBJ_FLAG_HIDDEN);
        }
        lv_label_set_text(s_word, i18n_idiom_done());
        lv_label_set_text(s_py, "");
        lv_label_set_text(s_mean, "");
        lv_label_set_text(s_hint, i18n_idiom_hint_done());
        return;
    }

    char hdr[32];
    snprintf(hdr, sizeof(hdr), "%u/%u", (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count);
    lv_label_set_text(s_hdr, hdr);
    if (s_word_panel) {
        lv_obj_clear_flag(s_word_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(s_word_panel, ui_color(IDIOM_HIGHLIGHT), 0);
    }
    lv_label_set_text(s_word, s_cur_word[0] ? s_cur_word : "?");
    lv_obj_set_style_text_color(s_word, ui_color(0x1A1200), 0);
    lv_label_set_text(s_py, s_cur_py);
    if (s_show_back) {
        int pages = idiom_mean_pages();
        if (s_mean_page >= pages) {
            s_mean_page = pages - 1;
        }
        idiom_mean_page_copy(s_mean_page, s_mean_page_buf, sizeof(s_mean_page_buf));
        lv_label_set_text(s_mean, s_mean_page_buf[0] ? s_mean_page_buf : "-");
        if (pages > 1) {
            char hdr2[40];
            snprintf(hdr2, sizeof(hdr2), "%u/%u ·%d/%d",
                     (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count,
                     s_mean_page + 1, pages);
            lv_label_set_text(s_hdr, hdr2);
        }
    } else {
        lv_label_set_text(s_mean, i18n_idiom_meaning_hidden());
    }
    lv_label_set_text(s_hint, s_show_back ? i18n_idiom_hint_back() : i18n_idiom_hint_front());
    lv_obj_set_style_text_color(s_py, ui_color(th->text), 0);
    lv_obj_set_style_text_color(s_mean, ui_color(th->text), 0);
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_hdr = s_word_panel = s_word = s_py = s_mean = s_hint = NULL;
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
    lv_obj_set_style_text_color(s_hdr, ui_color(th->accent), 0);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_LEFT, 4, 2);

    s_word_panel = lv_obj_create(s_scr);
    lv_obj_set_size(s_word_panel, sw - 8, 22);
    lv_obj_set_style_bg_color(s_word_panel, ui_color(IDIOM_HIGHLIGHT), 0);
    lv_obj_set_style_border_width(s_word_panel, 0, 0);
    lv_obj_set_style_radius(s_word_panel, 2, 0);
    lv_obj_set_style_pad_all(s_word_panel, 0, 0);
    lv_obj_align(s_word_panel, LV_ALIGN_TOP_MID, 0, 16);
    lv_obj_clear_flag(s_word_panel, LV_OBJ_FLAG_SCROLLABLE);

    s_word = lv_label_create(s_word_panel);
    lv_obj_set_style_text_font(s_word, s_font, 0);
    lv_obj_set_style_text_color(s_word, ui_color(0x1A1200), 0);
    lv_obj_center(s_word);

    s_py = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_py, s_font, 0);
    lv_obj_set_width(s_py, sw - 8);
    lv_label_set_long_mode(s_py, LV_LABEL_LONG_DOT);
    lv_obj_align(s_py, LV_ALIGN_TOP_MID, 0, 42);

    s_mean = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_mean, s_font, 0);
    lv_obj_set_width(s_mean, sw - 8);
    lv_label_set_long_mode(s_mean, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_mean, LV_ALIGN_TOP_MID, 0, 58);

    s_hint = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_hint, sw - 8);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -2);
}

static void open_deck(void)
{
    snprintf(s_deck_path, sizeof(s_deck_path), "%s/idioms_shuf.tsv", XIAOMIAO_IDIOM_DIR);
    if (!file_ok(s_deck_path)) {
        snprintf(s_deck_path, sizeof(s_deck_path), "%s/idioms.tsv", XIAOMIAO_IDIOM_DIR);
    }
    if (!file_ok(s_deck_path) || !index_deck()) {
        s_deck_path[0] = '\0';
        s_ui = IDIOM_UI_EMPTY;
        refresh_ui();
        return;
    }
    app_prefs_idiom_get_progress(&s_prog);
    assign_today();
    s_show_back = false;
    s_mean_page = 0;
    s_cur = find_next_pending(0);
    if (s_cur < 0) {
        s_ui = IDIOM_UI_DONE;
        refresh_ui();
    } else {
        show_card();
    }
}

static void session_reset(void)
{
    audio_stop();
    free(s_offsets);
    s_offsets = NULL;
    s_total = 0;
    s_cur = -1;
    s_show_back = false;
    s_mean_page = 0;
    s_cur_id[0] = s_cur_word[0] = s_cur_py[0] = s_cur_mean[0] = '\0';
}

void idiom_page_build(void)
{
    ensure_font();
}

static void idiom_page_enter(void)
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

static void idiom_page_update(void) {}

static void idiom_page_exit(void)
{
    session_reset();
    destroy_ui();
}

void idiom_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        audio_stop();
        page_back();
        return;
    }
    if (s_ui == IDIOM_UI_EMPTY || s_ui == IDIOM_UI_DONE) {
        if (key == LV_KEY_ENTER) {
            page_back();
        }
        return;
    }
    switch (key) {
    case LV_KEY_ENTER:
        s_show_back = !s_show_back;
        s_mean_page = 0;
        refresh_ui();
        break;
    case LV_KEY_RIGHT:
        if (s_show_back && s_mean_page + 1 < idiom_mean_pages()) {
            s_mean_page++;
            refresh_ui();
        }
        break;
    case LV_KEY_UP:
        if (s_show_back) {
            if (s_mean_page > 0) {
                s_mean_page--;
                refresh_ui();
            } else {
                mark_known();
            }
        } else {
            s_show_back = true;
            s_mean_page = 0;
            refresh_ui();
        }
        break;
    case LV_KEY_DOWN:
        if (s_show_back) {
            if (s_mean_page + 1 < idiom_mean_pages()) {
                s_mean_page++;
                refresh_ui();
            } else {
                mark_again();
            }
        } else {
            s_show_back = true;
            s_mean_page = 0;
            refresh_ui();
        }
        break;
    case LV_KEY_LEFT:
        play_audio();
        break;
    default:
        break;
    }
}

const page_interface_t page_idiom_interface = {
    .id = PAGE_IDIOM,
    .init = idiom_page_enter,
    .update = idiom_page_update,
    .exit = idiom_page_exit,
};

#else

void idiom_page_build(void) {}
void idiom_page_on_key(uint32_t key) { (void)key; }

const page_interface_t page_idiom_interface = {
    .id = PAGE_IDIOM,
    .init = NULL,
    .update = NULL,
    .exit = NULL,
};

#endif
