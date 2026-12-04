#include "vocab_page.h"
#include "home_wallpaper.h"

#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_VOCAB

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "app_i18n.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "board_time.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "mp3.h"
#include "page_manager.h"
#include "sd_card.h"
#include "sd_io.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"

LV_FONT_DECLARE(lv_font_ipa_12);

#if XIAOMIAO_FEATURE_MUSIC
#include "apps_music.h"
#endif
#if XIAOMIAO_FEATURE_TTS
#include "xiaomiao_tts.h"
#endif

static const char *TAG = "vocab";

#define VOCAB_WORD_MAX      48
#define VOCAB_PHONE_MAX     96
#define VOCAB_MEAN_MAX      96
#define VOCAB_LINE_MAX      320
#define VOCAB_WAV_CHUNK     2048
#define VOCAB_AUDIO_STACK   (12 * 1024)
#define VOCAB_AUDIO_PRIO    5
#define VOCAB_LEVEL_ROWS    5
/* Bright yellow for English spelling (independent of theme accent). */
#define VOCAB_EN_HIGHLIGHT  0xFFE066

typedef enum {
    VOCAB_UI_STUDY = 0,
    VOCAB_UI_DONE,
    VOCAB_UI_EMPTY,
    VOCAB_UI_SUMMARY,
} vocab_ui_t;

typedef enum {
    VOCAB_ACCENT_US = 0,
    VOCAB_ACCENT_UK,
} vocab_accent_t;

typedef struct {
    app_vocab_level_t level;
    const char *file; /* under XIAOMIAO_VOCAB_DIR */
    const char *(*label_fn)(void);
} vocab_level_entry_t;

static const char *lbl_primary(void) { return i18n_vocab_lv_primary(); }
static const char *lbl_junior(void) { return i18n_vocab_lv_junior(); }
static const char *lbl_senior(void) { return i18n_vocab_lv_senior(); }
static const char *lbl_cet4(void) { return i18n_vocab_lv_cet4(); }
static const char *lbl_cet6(void) { return i18n_vocab_lv_cet6(); }

static const vocab_level_entry_t s_levels[] = {
    { APP_VOCAB_PRIMARY, "primary.tsv", lbl_primary },
    { APP_VOCAB_JUNIOR,  "junior.tsv",  lbl_junior },
    { APP_VOCAB_SENIOR,  "senior.tsv",  lbl_senior },
    { APP_VOCAB_CET4,    "cet4.tsv",    lbl_cet4 },
    { APP_VOCAB_CET6,    "cet6.tsv",    lbl_cet6 },
};

static lv_obj_t *s_scr;
static lv_obj_t *s_hdr;
static lv_obj_t *s_spell_panel; /* highlight bar behind English spelling */
static lv_obj_t *s_spell;       /* English spelling ? always visible while studying */
static lv_obj_t *s_phone;       /* IPA phonetic (US/UK) */
static lv_obj_t *s_tag_us;      /* compact "?" ? left key */
static lv_obj_t *s_tag_uk;      /* compact "?" ? right key */
static lv_obj_t *s_mean;        /* Chinese meaning (hidden until flip) */
static lv_obj_t *s_hint;
static lv_obj_t *s_summary;
static lv_obj_t *s_summary_title;
static lv_obj_t *s_summary_body;
static lv_obj_t *s_summary_hint;
static lv_obj_t *s_rows[VOCAB_LEVEL_ROWS];
static lv_obj_t *s_row_labels[VOCAB_LEVEL_ROWS];
static const lv_font_t *s_font;
static const lv_font_t *s_font_en;
static const lv_font_t *s_font_ipa;

static vocab_ui_t s_ui;
static bool s_show_back;
static int s_cur;
static int64_t s_summary_until_us;

static char s_deck_path[160];
static uint32_t *s_offsets;
static uint16_t s_word_total;
static app_vocab_progress_t s_prog;
static app_vocab_level_t s_level;

static char s_cur_word[VOCAB_WORD_MAX];
static char s_cur_phone[VOCAB_PHONE_MAX];
static char s_cur_mean[VOCAB_MEAN_MAX];
static bool s_has_us;
static bool s_has_uk;

static TaskHandle_t s_audio_task;
static volatile bool s_audio_abort;
static char s_audio_path[160];

static void ensure_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    /* Larger Latin font for English spelling. */
#if LV_FONT_MONTSERRAT_16
    s_font_en = &lv_font_montserrat_16;
#elif LV_FONT_MONTSERRAT_14
    s_font_en = &lv_font_montserrat_14;
#elif LV_FONT_MONTSERRAT_12
    s_font_en = &lv_font_montserrat_12;
#else
    s_font_en = s_font;
#endif
    /* DejaVu IPA subset for primary stress and vowels Montserrat/SimSun lack. */
    s_font_ipa = &lv_font_ipa_12;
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
    if (x == 0) {
        x = 0xA5A5C3C3u;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void trim_inplace(char *s)
{
    if (!s) {
        return;
    }
    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) {
        s[--n] = '\0';
    }
}

static bool parse_tsv_line(const char *line, char *word, size_t wlen,
                           char *phone, size_t plen, char *mean, size_t mlen)
{
    char buf[VOCAB_LINE_MAX];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *nl = strchr(buf, '\n');
    if (nl) {
        *nl = '\0';
    }
    nl = strchr(buf, '\r');
    if (nl) {
        *nl = '\0';
    }
    if (buf[0] == '#' || buf[0] == '\0') {
        return false;
    }
    char *tab1 = strchr(buf, '\t');
    if (!tab1) {
        return false;
    }
    *tab1 = '\0';
    char *col2 = tab1 + 1;
    char *tab2 = strchr(col2, '\t');
    char *meaning;
    char *phonetic = NULL;
    if (tab2) {
        /* word \t phonetic \t meaning */
        *tab2 = '\0';
        phonetic = col2;
        meaning = tab2 + 1;
    } else {
        /* legacy: word \t meaning */
        meaning = col2;
    }
    trim_inplace(buf);
    if (phonetic) {
        trim_inplace(phonetic);
    }
    trim_inplace(meaning);
    if (!buf[0] || !meaning[0]) {
        return false;
    }
    strncpy(word, buf, wlen - 1);
    word[wlen - 1] = '\0';
    if (phone && plen) {
        if (phonetic && phonetic[0]) {
            /* Drop zero-width / BOM that break IPA layout on tiny screens. */
            size_t o = 0;
            for (const unsigned char *p = (const unsigned char *)phonetic; *p && o + 1 < plen; ) {
                if (p[0] == 0xE2 && p[1] == 0x80 && p[2] == 0x8B) { /* U+200B */
                    p += 3;
                    continue;
                }
                if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) { /* BOM */
                    p += 3;
                    continue;
                }
                phone[o++] = (char)*p++;
            }
            phone[o] = '\0';
        } else {
            phone[0] = '\0';
        }
    }
    strncpy(mean, meaning, mlen - 1);
    mean[mlen - 1] = '\0';
    return true;
}

static void word_to_stem(const char *word, char *stem, size_t stem_len)
{
    size_t o = 0;
    for (const char *p = word; *p && o + 1 < stem_len; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            stem[o++] = (char)c;
        }
    }
    stem[o] = '\0';
}

static bool file_ok(const char *path)
{
    struct stat st;
    return sd_io_stat(path, &st) == 0 && st.st_size > 64;
}

static bool vocab_audio_path(const char *word, vocab_accent_t accent, char *path, size_t path_len)
{
    char stem[VOCAB_WORD_MAX];
    word_to_stem(word, stem, sizeof(stem));
    if (!stem[0]) {
        return false;
    }
    const char *dir = (accent == VOCAB_ACCENT_UK) ? XIAOMIAO_VOCAB_AUDIO_UK_DIR
                                                  : XIAOMIAO_VOCAB_AUDIO_US_DIR;
    int n = snprintf(path, path_len, "%s/%s.mp3", dir, stem);
    if (n > 0 && (size_t)n < path_len && file_ok(path)) {
        return true;
    }
    n = snprintf(path, path_len, "%s/%s.wav", dir, stem);
    if (n > 0 && (size_t)n < path_len && file_ok(path)) {
        return true;
    }
    /* Legacy flat names: word.us.mp3 / word.uk.mp3 / word.mp3 */
    const char *tag = (accent == VOCAB_ACCENT_UK) ? "uk" : "us";
    n = snprintf(path, path_len, "%s/%s.%s.mp3", XIAOMIAO_VOCAB_AUDIO_DIR, stem, tag);
    if (n > 0 && (size_t)n < path_len && file_ok(path)) {
        return true;
    }
    if (accent == VOCAB_ACCENT_US) {
        n = snprintf(path, path_len, "%s/%s.mp3", XIAOMIAO_VOCAB_AUDIO_DIR, stem);
        if (n > 0 && (size_t)n < path_len && file_ok(path)) {
            return true;
        }
    }
    return false;
}

static void free_offsets(void)
{
    if (s_offsets) {
        free(s_offsets);
        s_offsets = NULL;
    }
    s_word_total = 0;
}

static bool index_deck(void)
{
    free_offsets();
    FILE *f = sd_io_fopen(s_deck_path, "rb");
    if (!f) {
        return false;
    }
    char line[VOCAB_LINE_MAX];
    char w[VOCAB_WORD_MAX];
    char p[VOCAB_PHONE_MAX];
    char m[VOCAB_MEAN_MAX];
    uint16_t count = 0;
    while (sd_io_fgets(line, sizeof(line), f)) {
        if (parse_tsv_line(line, w, sizeof(w), p, sizeof(p), m, sizeof(m)) && count < 65535) {
            count++;
        }
    }
    if (count == 0) {
        sd_io_fclose(f);
        return false;
    }
    s_offsets = (uint32_t *)heap_caps_malloc((size_t)count * sizeof(uint32_t),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_offsets) {
        s_offsets = (uint32_t *)malloc((size_t)count * sizeof(uint32_t));
    }
    if (!s_offsets) {
        sd_io_fclose(f);
        return false;
    }
    sd_io_fseek(f, 0, SEEK_SET);
    uint16_t i = 0;
    while (i < count) {
        long pos = sd_io_ftell(f);
        if (!sd_io_fgets(line, sizeof(line), f)) {
            break;
        }
        if (parse_tsv_line(line, w, sizeof(w), p, sizeof(p), m, sizeof(m))) {
            s_offsets[i++] = (uint32_t)pos;
        }
    }
    sd_io_fclose(f);
    s_word_total = i;
    ESP_LOGI(TAG, "deck %s: %u words", s_deck_path, (unsigned)s_word_total);
    return s_word_total > 0;
}

static bool load_word_at(uint16_t idx, char *word, size_t wlen, char *phone, size_t plen,
                         char *mean, size_t mlen)
{
    if (!s_offsets || idx >= s_word_total) {
        return false;
    }
    FILE *f = sd_io_fopen(s_deck_path, "rb");
    if (!f) {
        return false;
    }
    if (sd_io_fseek(f, (long)s_offsets[idx], SEEK_SET) != 0) {
        sd_io_fclose(f);
        return false;
    }
    char line[VOCAB_LINE_MAX];
    bool ok = false;
    if (sd_io_fgets(line, sizeof(line), f)) {
        ok = parse_tsv_line(line, word, wlen, phone, plen, mean, mlen);
    }
    sd_io_fclose(f);
    return ok;
}

static void progress_save(void)
{
    app_prefs_vocab_set_progress(s_level, &s_prog);
}

static void assign_today_shuffled(void)
{
    uint16_t key = today_key();
    if (s_prog.yday == key && s_prog.today_count > 0) {
        return;
    }

    uint16_t n = app_prefs_vocab_get_daily_n();
    if (n > s_word_total) {
        n = s_word_total;
    }
    if (n > APP_VOCAB_DAILY_N_MAX) {
        n = APP_VOCAB_DAILY_N_MAX;
    }
    memset(s_prog.done, 0, sizeof(s_prog.done));
    s_prog.today_ok = 0;
    s_prog.today_count = n;
    s_prog.yday = key;

    uint32_t rng = s_prog.rng;
    if (rng == 0) {
        rng = ((uint32_t)key << 16) ^ ((uint32_t)s_level * 0x9E37u) ^ 0xC0FFEEu;
    }
    rng ^= ((uint32_t)s_word_total << 3) ^ 0xA11u;

    for (uint16_t i = 0; i < n; i++) {
        uint16_t pick = 0;
        for (int tries = 0; tries < 64; tries++) {
            pick = (uint16_t)(xorshift32(&rng) % s_word_total);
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
    ESP_LOGI(TAG, "shuffled day level=%d n=%u", (int)s_level, (unsigned)n);
}

static void assign_today_sequential(void)
{
    uint16_t key = today_key();
    if (s_prog.yday == key && s_prog.today_count > 0) {
        return;
    }

    uint16_t n = app_prefs_vocab_get_daily_n();
    if (n > s_word_total) {
        n = s_word_total;
    }
    if (n > APP_VOCAB_DAILY_N_MAX) {
        n = APP_VOCAB_DAILY_N_MAX;
    }
    if (s_prog.seq_pos >= s_word_total) {
        s_prog.seq_pos = 0;
    }
    memset(s_prog.done, 0, sizeof(s_prog.done));
    s_prog.today_ok = 0;
    s_prog.today_count = n;
    s_prog.yday = key;
    for (uint16_t i = 0; i < n; i++) {
        s_prog.indices[i] = (uint16_t)((s_prog.seq_pos + i) % s_word_total);
    }
    s_prog.seq_pos = (uint16_t)((s_prog.seq_pos + n) % s_word_total);
    progress_save();
    ESP_LOGI(TAG, "sequential day level=%d n=%u next=%u", (int)s_level, (unsigned)n,
             (unsigned)s_prog.seq_pos);
}

static void assign_today(void)
{
    if (app_prefs_vocab_get_order() == APP_VOCAB_ORDER_SEQ) {
        assign_today_sequential();
    } else {
        assign_today_shuffled();
    }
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

static void vocab_audio_stop(void)
{
    s_audio_abort = true;
    audio_sink_stop();
    for (int i = 0; i < 100 && s_audio_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* Stop background music fully so vocab MP3/WAV can take the audio sink. */
static void vocab_stop_background_music(void)
{
#if XIAOMIAO_FEATURE_MUSIC
    if (apps_music_is_playing()) {
        apps_music_pause();
    }
    if (apps_music_is_paused()) {
        apps_music_release_paused_resources();
    }
#endif
}

static bool path_is_mp3(const char *path)
{
    size_t n = strlen(path);
    return n >= 4 && strcasecmp(path + n - 4, ".mp3") == 0;
}

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void vocab_play_wav_file(const char *path)
{
    FILE *f = sd_io_fopen(path, "rb");
    if (!f) {
        return;
    }
    uint8_t riff[12];
    if (sd_io_fread(riff, 1, sizeof(riff), f) != sizeof(riff) ||
        memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        sd_io_fclose(f);
        return;
    }
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits = 0;
    uint16_t audioformat = 0;
    long data_pos = 0;
    uint32_t data_size = 0;
    while (!s_audio_abort) {
        uint8_t hdr[8];
        if (sd_io_fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
            break;
        }
        uint32_t chunk_size = rd_u32_le(hdr + 4);
        if (memcmp(hdr, "fmt ", 4) == 0 && chunk_size >= 16) {
            uint8_t fmt[16];
            if (sd_io_fread(fmt, 1, sizeof(fmt), f) != sizeof(fmt)) {
                break;
            }
            audioformat = rd_u16_le(fmt);
            channels = rd_u16_le(fmt + 2);
            sample_rate = rd_u32_le(fmt + 4);
            bits = rd_u16_le(fmt + 14);
            if (chunk_size > 16) {
                sd_io_fseek(f, (long)(chunk_size - 16), SEEK_CUR);
            }
        } else if (memcmp(hdr, "data", 4) == 0) {
            data_pos = sd_io_ftell(f);
            data_size = chunk_size;
            break;
        } else {
            sd_io_fseek(f, (long)chunk_size, SEEK_CUR);
        }
        if (chunk_size & 1u) {
            sd_io_fseek(f, 1, SEEK_CUR);
        }
    }
    if (s_audio_abort || data_pos <= 0 || data_size == 0 || sample_rate == 0 ||
        audioformat != 1 || bits != 16 || (channels != 1 && channels != 2)) {
        sd_io_fclose(f);
        return;
    }
    if (audio_sink_set_output_rate(sample_rate) != ESP_OK) {
        sd_io_fclose(f);
        return;
    }
    sd_io_fseek(f, data_pos, SEEK_SET);
    uint8_t *raw = (uint8_t *)malloc(VOCAB_WAV_CHUNK);
    int16_t *stereo = (int16_t *)malloc(VOCAB_WAV_CHUNK * 2u);
    if (!raw || !stereo) {
        free(raw);
        free(stereo);
        sd_io_fclose(f);
        return;
    }
    size_t remaining = data_size;
    const size_t frame_bytes = (size_t)channels * 2u;
    esp_err_t ret = ESP_OK;
    while (remaining > 0 && !s_audio_abort && !audio_sink_play_aborted()) {
        size_t to_read = remaining > VOCAB_WAV_CHUNK ? VOCAB_WAV_CHUNK : remaining;
        to_read = (to_read / frame_bytes) * frame_bytes;
        if (to_read == 0) {
            break;
        }
        size_t n = sd_io_fread(raw, 1, to_read, f);
        if (n < frame_bytes) {
            break;
        }
        n = (n / frame_bytes) * frame_bytes;
        size_t frames = n / frame_bytes;
        if (channels == 2) {
            ret = audio_sink_write_stereo_pcm(raw, frames * 4u, 500);
        } else {
            const int16_t *mono = (const int16_t *)raw;
            for (size_t i = 0; i < frames; i++) {
                stereo[i * 2] = mono[i];
                stereo[i * 2 + 1] = mono[i];
            }
            ret = audio_sink_write_stereo_pcm(stereo, frames * 4u, 500);
        }
        if (ret != ESP_OK) {
            break;
        }
        remaining -= n;
    }
    free(raw);
    free(stereo);
    sd_io_fclose(f);
    if (ret == ESP_OK && !s_audio_abort && !audio_sink_play_aborted()) {
        (void)audio_sink_finish_play();
    }
}

static void vocab_audio_task(void *arg)
{
    (void)arg;
    char path[160];
    strncpy(path, s_audio_path, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';

    vocab_stop_background_music();
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_ready()) {
        xiaomiao_tts_stop();
    }
#endif

    if (path_is_mp3(path)) {
        mp3_play_song_task((uint8_t *)path);
    } else {
        audio_sink_begin_play();
        vocab_play_wav_file(path);
    }
    s_audio_task = NULL;
    vTaskDelete(NULL);
}

static void vocab_play_accent(vocab_accent_t accent)
{
    if (!s_cur_word[0]) {
        return;
    }
    if (!vocab_audio_path(s_cur_word, accent, s_audio_path, sizeof(s_audio_path))) {
        if (s_hint) {
            lv_label_set_text(s_hint,
                              accent == VOCAB_ACCENT_UK ? i18n_vocab_no_uk()
                                                        : i18n_vocab_no_us());
        }
        return;
    }
    vocab_audio_stop();
    s_audio_abort = false;
    if (xTaskCreate(vocab_audio_task, "vocab_aud", VOCAB_AUDIO_STACK, NULL,
                    VOCAB_AUDIO_PRIO, &s_audio_task) != pdPASS) {
        s_audio_task = NULL;
    }
}

/** Auto-play preferred accent; fall back to the other if missing. */
static void vocab_play_preferred(void)
{
    vocab_accent_t pref = (app_prefs_vocab_get_accent() == APP_VOCAB_ACCENT_US)
                              ? VOCAB_ACCENT_US
                              : VOCAB_ACCENT_UK;
    vocab_accent_t other = (pref == VOCAB_ACCENT_UK) ? VOCAB_ACCENT_US : VOCAB_ACCENT_UK;
    bool has_pref = (pref == VOCAB_ACCENT_UK) ? s_has_uk : s_has_us;
    bool has_other = (other == VOCAB_ACCENT_UK) ? s_has_uk : s_has_us;
    if (has_pref) {
        vocab_play_accent(pref);
    } else if (has_other) {
        vocab_play_accent(other);
    }
}

static void load_current_card(void)
{
    s_cur_word[0] = '\0';
    s_cur_phone[0] = '\0';
    s_cur_mean[0] = '\0';
    s_has_us = false;
    s_has_uk = false;
    if (s_cur < 0 || s_cur >= (int)s_prog.today_count) {
        return;
    }
    if (load_word_at(s_prog.indices[s_cur], s_cur_word, sizeof(s_cur_word),
                     s_cur_phone, sizeof(s_cur_phone), s_cur_mean, sizeof(s_cur_mean))) {
        char tmp[160];
        s_has_us = vocab_audio_path(s_cur_word, VOCAB_ACCENT_US, tmp, sizeof(tmp));
        s_has_uk = vocab_audio_path(s_cur_word, VOCAB_ACCENT_UK, tmp, sizeof(tmp));
    }
}

static void hide_study_widgets(void)
{
    if (s_spell_panel) {
        lv_obj_add_flag(s_spell_panel, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_spell) {
        lv_obj_add_flag(s_spell, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_phone) {
        lv_obj_add_flag(s_phone, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_tag_us) {
        lv_obj_add_flag(s_tag_us, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_tag_uk) {
        lv_obj_add_flag(s_tag_uk, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_mean) {
        lv_obj_add_flag(s_mean, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < VOCAB_LEVEL_ROWS; i++) {
        if (s_rows[i]) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void refresh_accent_tags(const ui_theme_t *th)
{
    if (!s_tag_us || !s_tag_uk) {
        return;
    }
    if (s_ui != VOCAB_UI_STUDY) {
        lv_obj_add_flag(s_tag_us, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_tag_uk, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(s_tag_us, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_tag_uk, LV_OBJ_FLAG_HIDDEN);

    const bool pref_us = (app_prefs_vocab_get_accent() == APP_VOCAB_ACCENT_US);
    /* Preferred: accent; available: text; missing: dim */
    uint32_t us_col = !s_has_us ? th->text_dim
                     : (pref_us ? th->accent : th->text);
    uint32_t uk_col = !s_has_uk ? th->text_dim
                     : (!pref_us ? th->accent : th->text);
    lv_obj_set_style_text_color(s_tag_us, ui_color(us_col), 0);
    lv_obj_set_style_text_color(s_tag_uk, ui_color(uk_col), 0);
}

static void refresh_ui(void)
{
    if (!s_scr) {
        return;
    }
    const ui_theme_t *th = ui_theme_get();

    for (int i = 0; i < VOCAB_LEVEL_ROWS; i++) {
        if (s_rows[i]) {
            lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (s_ui == VOCAB_UI_SUMMARY) {
        hide_study_widgets();
        if (s_hint) {
            lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
        }
        if (s_summary) {
            char body[112];
            const char *lv_name = s_levels[s_level].label_fn();
            const char *rank = i18n_vocab_rank_name(
                (uint8_t)app_prefs_vocab_rank_of(s_prog.total_known));
            snprintf(body, sizeof(body), "%s\n%s\n%u/%u\n%s %u",
                     lv_name, rank,
                     (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count,
                     i18n_vocab_total(), (unsigned)s_prog.total_known);
            lv_label_set_text(s_summary_title, i18n_vocab_summary_title());
            lv_label_set_text(s_summary_body, body);
            lv_label_set_text(s_summary_hint, i18n_vocab_summary_hint());
            lv_obj_clear_flag(s_summary, LV_OBJ_FLAG_HIDDEN);
        }
        lv_label_set_text(s_hdr, i18n_vocab_title());
        return;
    }

    if (s_summary) {
        lv_obj_add_flag(s_summary, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_hint) {
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_spell_panel) {
        lv_obj_clear_flag(s_spell_panel, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(s_spell, LV_OBJ_FLAG_HIDDEN);
    if (s_phone) {
        lv_obj_clear_flag(s_phone, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(s_mean, LV_OBJ_FLAG_HIDDEN);
    refresh_accent_tags(th);

    char hdr[56];
    if (s_ui == VOCAB_UI_EMPTY) {
        lv_label_set_text(s_hdr, i18n_vocab_title());
        if (s_spell_panel) {
            lv_obj_set_style_bg_opa(s_spell_panel, LV_OPA_TRANSP, 0);
        }
        lv_label_set_text(s_spell, i18n_vocab_empty());
        lv_obj_set_style_text_font(s_spell, s_font, 0);
        lv_obj_set_style_text_color(s_spell, ui_color(th->text_dim), 0);
        if (s_phone) {
            lv_label_set_text(s_phone, "");
        }
        lv_label_set_text(s_mean, "");
        lv_label_set_text(s_hint, i18n_vocab_summary_hint());
        return;
    }
    if (s_ui == VOCAB_UI_DONE) {
        snprintf(hdr, sizeof(hdr), "%s %u/%u", s_levels[s_level].label_fn(),
                 (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count);
        lv_label_set_text(s_hdr, hdr);
        if (s_spell_panel) {
            lv_obj_set_style_bg_color(s_spell_panel, ui_color(th->accent), 0);
            lv_obj_set_style_bg_opa(s_spell_panel, LV_OPA_COVER, 0);
        }
        lv_label_set_text(s_spell, i18n_vocab_done());
        lv_obj_set_style_text_font(s_spell, s_font, 0);
        lv_obj_set_style_text_color(s_spell, ui_color(th->bg), 0);
        if (s_phone) {
            lv_label_set_text(s_phone,
                              i18n_vocab_rank_name(
                                  (uint8_t)app_prefs_vocab_rank_of(s_prog.total_known)));
            lv_obj_set_style_text_color(s_phone, ui_color(VOCAB_EN_HIGHLIGHT), 0);
        }
        snprintf(hdr, sizeof(hdr), "%s %u", i18n_vocab_total(), (unsigned)s_prog.total_known);
        lv_label_set_text(s_mean, hdr);
        lv_label_set_text(s_hint, i18n_vocab_hint_done());
        return;
    }

    /* Study card: English + phonetic always visible; Chinese on flip. */
    snprintf(hdr, sizeof(hdr), "%s %u/%u", s_levels[s_level].label_fn(),
             (unsigned)s_prog.today_ok, (unsigned)s_prog.today_count);
    lv_label_set_text(s_hdr, hdr);

    {
        char spell_line[VOCAB_WORD_MAX + 16];
        if (s_cur_word[0]) {
            snprintf(spell_line, sizeof(spell_line), "%s", s_cur_word);
        } else {
            snprintf(spell_line, sizeof(spell_line), "---");
        }
        if (s_spell_panel) {
            lv_obj_set_style_bg_color(s_spell_panel, ui_color(VOCAB_EN_HIGHLIGHT), 0);
            lv_obj_set_style_bg_opa(s_spell_panel, LV_OPA_COVER, 0);
        }
        lv_obj_set_style_text_font(s_spell, s_font_en ? s_font_en : s_font, 0);
        lv_obj_set_style_text_color(s_spell, ui_color(0x1A1200), 0);
        lv_label_set_text(s_spell, spell_line);
    }

    if (s_phone) {
        if (s_cur_phone[0]) {
            lv_label_set_text(s_phone, s_cur_phone);
            lv_obj_set_style_text_color(s_phone, ui_color(VOCAB_EN_HIGHLIGHT), 0);
        } else {
            lv_label_set_text(s_phone, "");
        }
    }
    refresh_accent_tags(th);

    if (s_show_back) {
        char mean_line[VOCAB_MEAN_MAX + 24];
        if (s_cur_mean[0]) {
            snprintf(mean_line, sizeof(mean_line), "%s\n%s", i18n_vocab_meaning(), s_cur_mean);
        } else {
            snprintf(mean_line, sizeof(mean_line), "%s\n---", i18n_vocab_meaning());
        }
        lv_label_set_text(s_mean, mean_line);
        lv_obj_set_style_text_color(s_mean, ui_color(th->text), 0);
    } else {
        lv_label_set_text(s_mean, i18n_vocab_meaning_hidden());
        lv_obj_set_style_text_color(s_mean, ui_color(th->text_dim), 0);
    }
    lv_label_set_text(s_hint, s_show_back ? i18n_vocab_hint_back() : i18n_vocab_hint_front());
}

static void show_exit_summary(void)
{
    if (s_ui == VOCAB_UI_SUMMARY) {
        page_back();
        return;
    }
    vocab_audio_stop();
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_ready()) {
        xiaomiao_tts_stop();
    }
#endif
    s_ui = VOCAB_UI_SUMMARY;
    s_summary_until_us = esp_timer_get_time() + 5000000LL;
    refresh_ui();
}

static void mark_known(void)
{
    if (s_cur < 0 || s_prog.done[s_cur]) {
        return;
    }
    vocab_audio_stop();
    s_prog.done[s_cur] = 1;
    s_prog.today_ok++;
    if (s_prog.today_ok == 1 && s_prog.days_studied < 65535) {
        s_prog.days_studied++;
    }
    if (s_prog.total_known < 65535) {
        s_prog.total_known++;
    }
    progress_save(); /* NVS every cut */
    s_show_back = false;
    s_cur = find_next_pending(s_cur + 1);
    if (s_cur < 0) {
        s_ui = VOCAB_UI_DONE;
        s_cur_word[0] = '\0';
        s_cur_phone[0] = '\0';
        s_cur_mean[0] = '\0';
    } else {
        load_current_card();
        vocab_play_preferred();
    }
    refresh_ui();
}

static void mark_again(void)
{
    if (s_cur < 0) {
        return;
    }
    vocab_audio_stop();
    s_show_back = false;
    int next = find_next_pending(s_cur + 1);
    if (next < 0 || next == s_cur) {
        load_current_card();
        vocab_play_preferred();
        refresh_ui();
        return;
    }
    s_cur = next;
    load_current_card();
    vocab_play_preferred();
    refresh_ui();
}

static bool open_level(app_vocab_level_t level)
{
    s_level = level;
    app_prefs_vocab_set_level(level);

    const char *file = s_levels[level].file;
    if (app_prefs_vocab_get_order() == APP_VOCAB_ORDER_SHUFFLE) {
        /* e.g. primary_shuf.tsv next to primary.tsv */
        char base[48];
        strncpy(base, file, sizeof(base) - 1);
        base[sizeof(base) - 1] = '\0';
        char *dot = strrchr(base, '.');
        if (dot) {
            *dot = '\0';
            snprintf(s_deck_path, sizeof(s_deck_path), "%s/%s_shuf.tsv", XIAOMIAO_VOCAB_DIR, base);
        } else {
            snprintf(s_deck_path, sizeof(s_deck_path), "%s/%s_shuf.tsv", XIAOMIAO_VOCAB_DIR, file);
        }
        if (!file_ok(s_deck_path)) {
            snprintf(s_deck_path, sizeof(s_deck_path), "%s/%s", XIAOMIAO_VOCAB_DIR, file);
        }
    } else {
        snprintf(s_deck_path, sizeof(s_deck_path), "%s/%s", XIAOMIAO_VOCAB_DIR, file);
    }

    if (!file_ok(s_deck_path) || !index_deck()) {
        s_ui = VOCAB_UI_EMPTY;
        return false;
    }
    app_prefs_vocab_get_progress(level, &s_prog);
    assign_today();
    if (all_done()) {
        s_ui = VOCAB_UI_DONE;
        return true;
    }
    s_ui = VOCAB_UI_STUDY;
    s_show_back = false;
    s_cur = find_next_pending(0);
    load_current_card();
    vocab_play_preferred();
    return true;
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

    s_hdr = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hdr, s_font, 0);
    lv_obj_set_style_text_color(s_hdr, ui_color(th->accent), 0);
    lv_obj_set_width(s_hdr, sw - 8);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_LEFT, 4, 2);

    for (int i = 0; i < VOCAB_LEVEL_ROWS; i++) {
        s_rows[i] = lv_obj_create(scr);
        lv_obj_set_size(s_rows[i], sw - 8, 16);
        lv_obj_set_style_radius(s_rows[i], 2, 0);
        lv_obj_set_style_border_width(s_rows[i], 0, 0);
        lv_obj_set_style_pad_all(s_rows[i], 0, 0);
        lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_align(s_rows[i], LV_ALIGN_TOP_LEFT, 4, (lv_coord_t)(18 + i * 18));
        s_row_labels[i] = lv_label_create(s_rows[i]);
        lv_obj_set_style_text_font(s_row_labels[i], s_font, 0);
        lv_obj_align(s_row_labels[i], LV_ALIGN_LEFT_MID, 4, 0);
    }

    s_spell_panel = lv_obj_create(scr);
    lv_obj_set_size(s_spell_panel, sw - 8, 20);
    lv_obj_set_style_radius(s_spell_panel, 3, 0);
    lv_obj_set_style_border_width(s_spell_panel, 0, 0);
    lv_obj_set_style_pad_all(s_spell_panel, 0, 0);
    lv_obj_set_style_bg_color(s_spell_panel, ui_color(VOCAB_EN_HIGHLIGHT), 0);
    lv_obj_set_style_bg_opa(s_spell_panel, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_spell_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(s_spell_panel, LV_ALIGN_TOP_MID, 0, 18);

    s_spell = lv_label_create(s_spell_panel);
    lv_obj_set_style_text_font(s_spell, s_font_en ? s_font_en : s_font, 0);
    lv_obj_set_style_text_color(s_spell, ui_color(0x1A1200), 0);
    lv_obj_set_width(s_spell, sw - 16);
    lv_label_set_long_mode(s_spell, LV_LABEL_LONG_CLIP);
    lv_obj_align(s_spell, LV_ALIGN_CENTER, 0, 0);

    s_phone = lv_label_create(scr);
    lv_obj_set_style_text_font(s_phone, s_font_ipa, 0);
    lv_obj_set_style_text_color(s_phone, ui_color(VOCAB_EN_HIGHLIGHT), 0);
    lv_obj_set_width(s_phone, sw - 28);
    lv_label_set_long_mode(s_phone, LV_LABEL_LONG_DOT);
    lv_obj_align(s_phone, LV_ALIGN_TOP_MID, 0, 40);

    /* Tiny side tags: left=US(?) right=UK(?), matches L/R keys */
    s_tag_us = lv_label_create(scr);
    lv_label_set_text(s_tag_us, "?");
    lv_obj_set_style_text_font(s_tag_us, s_font, 0);
    lv_obj_set_style_text_color(s_tag_us, ui_color(th->text_dim), 0);
    lv_obj_align(s_tag_us, LV_ALIGN_TOP_LEFT, 2, 40);
    lv_obj_add_flag(s_tag_us, LV_OBJ_FLAG_HIDDEN);

    s_tag_uk = lv_label_create(scr);
    lv_label_set_text(s_tag_uk, "?");
    lv_obj_set_style_text_font(s_tag_uk, s_font, 0);
    lv_obj_set_style_text_color(s_tag_uk, ui_color(th->text_dim), 0);
    lv_obj_align(s_tag_uk, LV_ALIGN_TOP_RIGHT, -2, 40);
    lv_obj_add_flag(s_tag_uk, LV_OBJ_FLAG_HIDDEN);

    s_mean = lv_label_create(scr);
    lv_obj_set_style_text_font(s_mean, s_font, 0);
    lv_obj_set_style_text_color(s_mean, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_mean, sw - 12);
    lv_label_set_long_mode(s_mean, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_mean, LV_ALIGN_TOP_MID, 0, 56);

    s_hint = lv_label_create(scr);
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_hint, sw - 4);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -2);

    s_summary = lv_obj_create(scr);
    lv_obj_set_size(s_summary, sw - 16, 100);
    lv_obj_set_style_radius(s_summary, 4, 0);
    lv_obj_set_style_border_width(s_summary, 1, 0);
    lv_obj_set_style_border_color(s_summary, ui_color(th->accent), 0);
    lv_obj_set_style_bg_color(s_summary, ui_color(th->panel), 0);
    lv_obj_set_style_bg_opa(s_summary, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_summary, 6, 0);
    lv_obj_clear_flag(s_summary, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(s_summary, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(s_summary, LV_OBJ_FLAG_HIDDEN);

    s_summary_title = lv_label_create(s_summary);
    lv_obj_set_style_text_font(s_summary_title, s_font, 0);
    lv_obj_set_style_text_color(s_summary_title, ui_color(th->accent), 0);
    lv_obj_align(s_summary_title, LV_ALIGN_TOP_MID, 0, 0);

    s_summary_body = lv_label_create(s_summary);
    lv_obj_set_style_text_font(s_summary_body, s_font, 0);
    lv_obj_set_style_text_color(s_summary_body, ui_color(th->text), 0);
    lv_obj_set_width(s_summary_body, sw - 36);
    lv_label_set_long_mode(s_summary_body, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_summary_body, LV_ALIGN_CENTER, 0, 4);

    s_summary_hint = lv_label_create(s_summary);
    lv_obj_set_style_text_font(s_summary_hint, s_font, 0);
    lv_obj_set_style_text_color(s_summary_hint, ui_color(th->text_dim), 0);
    lv_obj_set_width(s_summary_hint, sw - 36);
    lv_label_set_long_mode(s_summary_hint, LV_LABEL_LONG_DOT);
    lv_obj_align(s_summary_hint, LV_ALIGN_BOTTOM_MID, 0, 0);

    return scr;
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_hdr = NULL;
    s_spell_panel = NULL;
    s_spell = NULL;
    s_phone = NULL;
    s_tag_us = NULL;
    s_tag_uk = NULL;
    s_mean = NULL;
    s_hint = NULL;
    s_summary = NULL;
    s_summary_title = NULL;
    s_summary_body = NULL;
    s_summary_hint = NULL;
    memset(s_rows, 0, sizeof(s_rows));
    memset(s_row_labels, 0, sizeof(s_row_labels));
    lv_obj_del_async(old);
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    ensure_font();
    s_scr = create_screen();
}

static void session_reset(void)
{
    vocab_audio_stop();
    free_offsets();
    s_deck_path[0] = '\0';
    s_cur = -1;
    s_cur_word[0] = '\0';
    s_cur_phone[0] = '\0';
    s_cur_mean[0] = '\0';
    s_show_back = false;
}

void vocab_page_build(void)
{
    ensure_font();
}

static void vocab_page_enter(void)
{
    if (!sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    /* Playing music while entering vocab races the audio sink / decoder. */
    vocab_stop_background_music();
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_ready()) {
        xiaomiao_tts_stop();
    }
#endif
    ensure_ui();
    session_reset();
    app_vocab_level_t lv = app_prefs_vocab_get_level();
    if (lv >= APP_VOCAB_LEVEL_COUNT) {
        lv = APP_VOCAB_PRIMARY;
    }
    open_level(lv);
    lv_scr_load(s_scr);
    refresh_ui();
    lv_refr_now(lv_disp_get_default());
}

static void vocab_page_update(void)
{
    if (s_ui == VOCAB_UI_SUMMARY && s_summary_until_us > 0 &&
        esp_timer_get_time() >= s_summary_until_us) {
        s_summary_until_us = 0;
        page_back();
    }
}

static void vocab_page_exit(void)
{
    s_summary_until_us = 0;
    session_reset();
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_ready()) {
        xiaomiao_tts_stop();
    }
#endif
    destroy_ui();
}

void vocab_page_on_key(uint32_t key)
{
    if (s_ui == VOCAB_UI_SUMMARY) {
        if (key == LV_KEY_ESC || key == LV_KEY_ENTER) {
            s_summary_until_us = 0;
            page_back();
        }
        return;
    }

    if (key == LV_KEY_ESC) {
        show_exit_summary();
        return;
    }

    if (s_ui == VOCAB_UI_EMPTY || s_ui == VOCAB_UI_DONE) {
        if (key == LV_KEY_ENTER) {
            show_exit_summary();
        }
        return;
    }

    switch (key) {
    case LV_KEY_ENTER:
        s_show_back = !s_show_back;
        refresh_ui();
        break;
    case LV_KEY_UP:
        if (s_show_back) {
            mark_known();
        } else {
            s_show_back = true;
            refresh_ui();
        }
        break;
    case LV_KEY_DOWN:
        if (s_show_back) {
            mark_again();
        } else {
            s_show_back = true;
            refresh_ui();
        }
        break;
    case LV_KEY_LEFT:
        vocab_play_accent(VOCAB_ACCENT_US);
        break;
    case LV_KEY_RIGHT:
        vocab_play_accent(VOCAB_ACCENT_UK);
        break;
    default:
        break;
    }
}

const page_interface_t page_vocab_interface = {
    .id = PAGE_VOCAB,
    .init = vocab_page_enter,
    .update = vocab_page_update,
    .exit = vocab_page_exit,
};

#else /* !XIAOMIAO_FEATURE_VOCAB */

void vocab_page_build(void) {}
void vocab_page_on_key(uint32_t key) { (void)key; }

const page_interface_t page_vocab_interface = {
    .id = PAGE_VOCAB,
    .init = NULL,
    .update = NULL,
    .exit = NULL,
};

#endif /* XIAOMIAO_FEATURE_VOCAB */
