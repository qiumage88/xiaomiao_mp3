#include "midi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sd_file_util.h"
#include "sd_io.h"
#include "tml.h"
#include "tsf.h"
#include "tsf_xiaomiao.h"
#include "xiaomiao_board.h"
#include "xiaomiao_features.h"

#define MIDI_SAMPLE_RATE   22050
#define MIDI_BLOCK_FRAMES  1024
#define MIDI_STACK_WORDS   (20 * 1024 / sizeof(StackType_t))
#define MIDI_TASK_PRIO     6
#define MIDI_TASK_CORE     0
#define MIDI_MAX_VOICES    16
#define MIDI_SF2_MAX_BYTES (3500 * 1024)
#define MIDI_PATH_MAX      160
#define MIDI_SD_CHUNK      (32 * 1024)
#define MIDI_PRAC_Q_LEN    32

typedef struct {
    uint8_t key;
    uint8_t vel; /* 0 = note off, else 1..127 */
} midi_prac_evt_t;

static const char *TAG = "midi";

static TaskHandle_t s_task;
static TaskHandle_t s_practice_task;
static QueueHandle_t s_prac_q;
static volatile bool s_abort;
static volatile bool s_practice_abort;
static volatile bool s_paused;
static volatile bool s_practicing;
static volatile midi_status_t s_status = MIDI_STATUS_IDLE;
static volatile midi_err_t s_error = MIDI_OK;
static volatile uint32_t s_pos_ms;
static volatile uint32_t s_dur_ms;
static char s_mid_path[MIDI_PATH_MAX];
static char s_sf2_path[MIDI_PATH_MAX];

static void *s_sf2_buf;
static size_t s_sf2_size;
static tsf *s_sf;
static char s_sf2_loaded[MIDI_PATH_MAX];

static void midi_practice_end_internal(void);

static bool midi_bt_active(void)
{
#if XIAOMIAO_FEATURE_BT_AUDIO
    return audio_sink_bt_enabled() && bt_a2dp_is_connected();
#else
    return false;
#endif
}

bool midi_blocked_by_bt(void)
{
    return midi_bt_active();
}

#if XIAOMIAO_FEATURE_BT_AUDIO
static void midi_bt_conn_hook(bool connected)
{
    if (connected) {
        ESP_LOGI(TAG, "BT connected — release MIDI resources");
        midi_release();
    }
}

void midi_register_bt_hook(void)
{
    audio_sink_set_bt_conn_hook(midi_bt_conn_hook);
}
#else
void midi_register_bt_hook(void) {}
#endif

static void *midi_psram_alloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        p = malloc(size);
    }
    return p;
}

static void midi_stop_background_music(void)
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

static void *load_file_psram(const char *path, size_t *size_out, size_t max_size)
{
    FILE *f = sd_io_fopen(path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "open fail: %s", path);
        return NULL;
    }
    if (sd_io_fseek(f, 0, SEEK_END) != 0) {
        sd_io_fclose(f);
        return NULL;
    }
    long sz = sd_io_ftell(f);
    if (sz <= 0 || (size_t)sz > max_size) {
        ESP_LOGW(TAG, "bad size %ld (max %u): %s", sz, (unsigned)max_size, path);
        sd_io_fclose(f);
        return NULL;
    }
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t free_spiram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if ((size_t)sz + 256 * 1024 > largest) {
        ESP_LOGW(TAG, "SF2 %ldB needs ~contiguous PSRAM; free=%u largest=%u — use SF2 ≤ ~3MB",
                 sz, (unsigned)free_spiram, (unsigned)largest);
        sd_io_fclose(f);
        return NULL;
    }
    if (sd_io_fseek(f, 0, SEEK_SET) != 0) {
        sd_io_fclose(f);
        return NULL;
    }
    void *buf = midi_psram_alloc((size_t)sz);
    if (!buf) {
        ESP_LOGW(TAG, "oom %ld bytes", sz);
        sd_io_fclose(f);
        return NULL;
    }

    uint8_t *dst = (uint8_t *)buf;
    size_t left = (size_t)sz;
    while (left > 0) {
        size_t want = left > MIDI_SD_CHUNK ? MIDI_SD_CHUNK : left;
        size_t n = sd_io_fread(dst, 1, want, f);
        if (n == 0) {
            ESP_LOGW(TAG, "read fail at %u/%ld: %s",
                     (unsigned)((size_t)sz - left), sz, path);
            heap_caps_free(buf);
            sd_io_fclose(f);
            return NULL;
        }
        dst += n;
        left -= n;
        if (s_abort) {
            heap_caps_free(buf);
            sd_io_fclose(f);
            return NULL;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    sd_io_fclose(f);
    *size_out = (size_t)sz;
    return buf;
}

static void apply_midi_message(tsf *sf, const tml_message *msg)
{
    switch (msg->type) {
    case TML_PROGRAM_CHANGE:
        tsf_channel_set_presetnumber(sf, msg->channel, msg->program, (msg->channel == 9));
        break;
    case TML_NOTE_ON:
        tsf_channel_note_on(sf, msg->channel, msg->key, msg->velocity / 127.0f);
        break;
    case TML_NOTE_OFF:
        tsf_channel_note_off(sf, msg->channel, msg->key);
        break;
    case TML_PITCH_BEND:
        tsf_channel_set_pitchwheel(sf, msg->channel, msg->pitch_bend);
        break;
    case TML_CONTROL_CHANGE:
        tsf_channel_midi_control(sf, msg->channel, msg->control, msg->control_value);
        break;
    default:
        break;
    }
}

void midi_unload_sf2(void)
{
    midi_practice_end_internal();
    midi_stop();
    if (s_sf) {
        tsf_close(s_sf);
        s_sf = NULL;
    }
    if (s_sf2_buf) {
        heap_caps_free(s_sf2_buf);
        s_sf2_buf = NULL;
    }
    s_sf2_size = 0;
    s_sf2_loaded[0] = '\0';
}

void midi_release(void)
{
    midi_unload_sf2();
}

bool midi_sf2_ready(void)
{
    return s_sf != NULL && s_sf2_buf != NULL;
}

static void midi_load_sf2_task(void *arg)
{
    (void)arg;
    s_status = MIDI_STATUS_LOADING_SF2;
    s_error = MIDI_OK;

    /* Drop previous bank before allocating a new one. */
    if (s_sf) {
        tsf_close(s_sf);
        s_sf = NULL;
    }
    if (s_sf2_buf) {
        heap_caps_free(s_sf2_buf);
        s_sf2_buf = NULL;
        s_sf2_size = 0;
    }
    s_sf2_loaded[0] = '\0';

    size_t sf2_size = 0;
    void *sf2_buf = load_file_psram(s_sf2_path, &sf2_size, MIDI_SF2_MAX_BYTES);
    if (!sf2_buf) {
        s_error = MIDI_ERR_SF2_LOAD;
        s_status = MIDI_STATUS_ERROR;
        ESP_LOGW(TAG, "SF2 load failed: %s", s_sf2_path);
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    tsf *sf = tsf_load_memory(sf2_buf, (int)sf2_size);
    if (!sf) {
        size_t free_spiram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        ESP_LOGW(TAG, "tsf_load_memory failed (sf2=%uKB spiram_free=%u largest=%u)",
                 (unsigned)(sf2_size / 1024u), (unsigned)free_spiram, (unsigned)largest);
        heap_caps_free(sf2_buf);
        s_error = MIDI_ERR_SF2_LOAD;
        s_status = MIDI_STATUS_ERROR;
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    tsf_set_output(sf, TSF_STEREO_INTERLEAVED, MIDI_SAMPLE_RATE, 0);
    (void)tsf_set_max_voices(sf, MIDI_MAX_VOICES);
    tsf_channel_set_bank_preset(sf, 9, 128, 0);

    s_sf2_buf = sf2_buf;
    s_sf2_size = sf2_size;
    s_sf = sf;
    strncpy(s_sf2_loaded, s_sf2_path, sizeof(s_sf2_loaded) - 1);
    s_sf2_loaded[sizeof(s_sf2_loaded) - 1] = '\0';

    ESP_LOGI(TAG, "SF2 ready %u KB: %s", (unsigned)(sf2_size / 1024u), s_sf2_loaded);
    s_error = MIDI_OK;
    s_status = MIDI_STATUS_IDLE;
    s_task = NULL;
    vTaskDelete(NULL);
}

midi_err_t midi_load_sf2(const char *sf2_path)
{
    if (!sf2_path || !sf2_path[0]) {
        return MIDI_ERR_NO_SF2;
    }
    if (midi_bt_active()) {
        return MIDI_ERR_BT;
    }

    midi_practice_end_internal();

    if (s_task != NULL) {
        return MIDI_ERR_BUSY;
    }

    if (midi_sf2_ready() && strcmp(s_sf2_loaded, sf2_path) == 0) {
        s_error = MIDI_OK;
        s_status = MIDI_STATUS_IDLE;
        return MIDI_OK;
    }

    midi_stop();

    strncpy(s_sf2_path, sf2_path, sizeof(s_sf2_path) - 1);
    s_sf2_path[sizeof(s_sf2_path) - 1] = '\0';
    s_abort = false;
    s_error = MIDI_OK;
    s_status = MIDI_STATUS_LOADING_SF2;

    if (xTaskCreatePinnedToCore(midi_load_sf2_task, "midi_sf2", MIDI_STACK_WORDS, NULL,
                                MIDI_TASK_PRIO, &s_task, MIDI_TASK_CORE) != pdPASS) {
        s_task = NULL;
        s_status = MIDI_STATUS_IDLE;
        return MIDI_ERR_TASK;
    }
    return MIDI_OK;
}

static void midi_play_task(void *arg)
{
    (void)arg;
    s_status = MIDI_STATUS_LOADING;
    s_error = MIDI_OK;

    midi_stop_background_music();
    audio_sink_begin_play();

    void *mid_buf = NULL;
    size_t mid_size = 0;
    tml_message *midi = NULL;
    short *pcm = NULL;
    midi_err_t err = MIDI_OK;

    if (!midi_sf2_ready()) {
        err = MIDI_ERR_NO_SF2;
        goto done;
    }

    mid_buf = load_file_psram(s_mid_path, &mid_size, MIDI_SF2_MAX_BYTES);
    if (!mid_buf) {
        err = MIDI_ERR_MID_LOAD;
        goto done;
    }
    midi = tml_load_memory(mid_buf, (int)mid_size);
    heap_caps_free(mid_buf);
    mid_buf = NULL;
    if (!midi) {
        err = MIDI_ERR_MID_LOAD;
        goto done;
    }

    pcm = (short *)midi_psram_alloc((size_t)MIDI_BLOCK_FRAMES * 2u * sizeof(short));
    if (!pcm) {
        err = MIDI_ERR_OOM;
        goto done;
    }

    if (audio_sink_set_output_rate(MIDI_SAMPLE_RATE) != ESP_OK) {
        err = MIDI_ERR_OOM;
        goto done;
    }

    tsf_reset(s_sf);
    tsf_channel_set_bank_preset(s_sf, 9, 128, 0);

    unsigned int song_len_ms = 0;
    tml_get_info(midi, NULL, NULL, NULL, NULL, &song_len_ms);
    s_dur_ms = song_len_ms;
    s_pos_ms = 0;
    s_paused = false;

    s_status = MIDI_STATUS_PLAYING;
    ESP_LOGI(TAG, "play %s (sf2=%uKB) len=%ums rate=%d voices=%d", s_mid_path,
             (unsigned)(s_sf2_size / 1024u), song_len_ms, MIDI_SAMPLE_RATE, MIDI_MAX_VOICES);

    const tml_message *msg = midi;
    /* Integer ms clock — avoid soft-float double on ESP32. */
    uint32_t msec = 0;
    const uint32_t block_ms =
        (uint32_t)((1000u * (uint32_t)MIDI_BLOCK_FRAMES + (MIDI_SAMPLE_RATE / 2u)) / MIDI_SAMPLE_RATE);
    const uint32_t end_ms = song_len_ms + 3000u;

    while (!s_abort && !audio_sink_play_aborted()) {
        if (midi_bt_active()) {
            ESP_LOGW(TAG, "BT connected — stop MIDI playback");
            break;
        }
        while (s_paused && !s_abort && !audio_sink_play_aborted() && !midi_bt_active()) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (s_abort || audio_sink_play_aborted() || midi_bt_active()) {
            break;
        }

        while (msg && msec >= msg->time) {
            apply_midi_message(s_sf, msg);
            msg = msg->next;
        }

        tsf_render_short(s_sf, pcm, MIDI_BLOCK_FRAMES, 0);

        esp_err_t wr = audio_sink_write_stereo_pcm(
            pcm, (size_t)MIDI_BLOCK_FRAMES * 4u, 800);
        if (wr != ESP_OK) {
            break;
        }

        msec += block_ms;
        s_pos_ms = msec;
        if (!msg) {
            if (tsf_active_voice_count(s_sf) <= 0 || msec >= end_ms) {
                break;
            }
        }
    }

done:
    {
        if (err == MIDI_OK && !s_abort && !audio_sink_play_aborted() && !midi_bt_active()) {
            (void)audio_sink_finish_play();
        } else if (err != MIDI_OK) {
            audio_sink_stop();
            s_error = err;
            s_status = MIDI_STATUS_ERROR;
            ESP_LOGW(TAG, "play failed err=%d", (int)err);
        } else {
            audio_sink_stop();
            s_status = MIDI_STATUS_IDLE;
        }

        if (pcm) {
            heap_caps_free(pcm);
        }
        if (midi) {
            tml_free(midi);
        }
        if (mid_buf) {
            heap_caps_free(mid_buf);
        }
        if (s_sf) {
            tsf_note_off_all(s_sf);
        }

        s_paused = false;
        s_pos_ms = 0;
        if (err == MIDI_OK) {
            s_status = MIDI_STATUS_IDLE;
            s_error = MIDI_OK;
        }

        s_task = NULL;
        vTaskDelete(NULL);
    }
}

midi_err_t midi_play_file(const char *mid_path)
{
    if (!mid_path || !mid_path[0]) {
        return MIDI_ERR_MID_LOAD;
    }
    if (midi_bt_active()) {
        return MIDI_ERR_BT;
    }
    if (!midi_sf2_ready()) {
        return MIDI_ERR_NO_SF2;
    }

    midi_practice_end_internal();

    if (s_task != NULL) {
        return MIDI_ERR_BUSY;
    }

    strncpy(s_mid_path, mid_path, sizeof(s_mid_path) - 1);
    s_mid_path[sizeof(s_mid_path) - 1] = '\0';

    s_abort = false;
    s_paused = false;
    s_pos_ms = 0;
    s_dur_ms = 0;
    s_error = MIDI_OK;
    s_status = MIDI_STATUS_LOADING;

    if (xTaskCreatePinnedToCore(midi_play_task, "midi_play", MIDI_STACK_WORDS, NULL,
                                MIDI_TASK_PRIO, &s_task, MIDI_TASK_CORE) != pdPASS) {
        s_task = NULL;
        s_status = MIDI_STATUS_IDLE;
        return MIDI_ERR_TASK;
    }
    return MIDI_OK;
}

void midi_stop(void)
{
    s_abort = true;
    s_paused = false;
    audio_sink_stop();
    for (int i = 0; i < 200 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (s_status != MIDI_STATUS_ERROR) {
        s_status = MIDI_STATUS_IDLE;
    }
    s_pos_ms = 0;
}

void midi_pause(void)
{
    if (s_status != MIDI_STATUS_PLAYING || s_paused) {
        return;
    }
    s_paused = true;
    audio_sink_pause();
}

void midi_resume(void)
{
    if (!s_paused) {
        return;
    }
    s_paused = false;
    audio_sink_resume();
}

void midi_toggle_pause(void)
{
    if (s_paused) {
        midi_resume();
    } else if (s_status == MIDI_STATUS_PLAYING) {
        midi_pause();
    }
}

bool midi_is_paused(void)
{
    return s_paused;
}

bool midi_is_playing(void)
{
    return s_status == MIDI_STATUS_LOADING || s_status == MIDI_STATUS_PLAYING;
}

midi_status_t midi_get_status(void)
{
    return s_status;
}

midi_err_t midi_get_error(void)
{
    return s_error;
}

uint32_t midi_get_position_ms(void)
{
    return s_pos_ms;
}

uint32_t midi_get_duration_ms(void)
{
    return s_dur_ms;
}

int midi_get_active_notes(uint8_t *keys_out, int max_keys)
{
    if (!keys_out || max_keys <= 0 || !s_sf) {
        return 0;
    }
    if (s_status != MIDI_STATUS_PLAYING && !s_practicing) {
        return 0;
    }
    return tsf_get_active_keys(s_sf, keys_out, max_keys);
}

static void midi_practice_drain_events(void)
{
    if (!s_prac_q || !s_sf) {
        return;
    }
    midi_prac_evt_t evt;
    while (xQueueReceive(s_prac_q, &evt, 0) == pdTRUE) {
        if (evt.vel == 0) {
            tsf_channel_note_off(s_sf, 0, (int)evt.key);
        } else {
            tsf_channel_note_on(s_sf, 0, (int)evt.key, (float)evt.vel / 127.0f);
        }
    }
}

static void midi_practice_push_evt(uint8_t key, uint8_t vel)
{
    if (!s_practicing || !s_prac_q) {
        return;
    }
    midi_prac_evt_t evt = { .key = key, .vel = vel };
    /* Drop oldest if full so latest presses still sound. */
    if (xQueueSend(s_prac_q, &evt, 0) != pdTRUE) {
        midi_prac_evt_t discard;
        (void)xQueueReceive(s_prac_q, &discard, 0);
        (void)xQueueSend(s_prac_q, &evt, 0);
    }
}

static void midi_practice_task(void *arg)
{
    (void)arg;
    /* Prefer PSRAM — internal heap is tight after LVGL + SF2 metadata. */
    short *pcm = (short *)midi_psram_alloc((size_t)MIDI_BLOCK_FRAMES * 2u * sizeof(short));
    if (!pcm) {
        ESP_LOGW(TAG, "practice oom");
        s_practicing = false;
        s_practice_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    while (!s_practice_abort && !audio_sink_play_aborted()) {
        if (midi_bt_active()) {
            ESP_LOGW(TAG, "BT connected — stop practice");
            break;
        }
        /* Apply note on/off in the same task that renders (TSF is not thread-safe). */
        midi_practice_drain_events();
        if (s_sf) {
            tsf_render_short(s_sf, pcm, MIDI_BLOCK_FRAMES, 0);
        } else {
            memset(pcm, 0, (size_t)MIDI_BLOCK_FRAMES * 4u);
        }
        esp_err_t wr = audio_sink_write_stereo_pcm(
            pcm, (size_t)MIDI_BLOCK_FRAMES * 4u, 800);
        if (wr != ESP_OK) {
            ESP_LOGW(TAG, "practice write fail: %s", esp_err_to_name(wr));
            break;
        }
    }

    heap_caps_free(pcm);
    if (s_sf) {
        tsf_note_off_all(s_sf);
    }
    if (!s_practice_abort) {
        ESP_LOGW(TAG, "practice task exit (abort=%d sink_abort=%d bt=%d)",
                 (int)s_practice_abort, (int)audio_sink_play_aborted(),
                 (int)midi_bt_active());
    }
    s_practicing = false;
    s_practice_task = NULL;
    vTaskDelete(NULL);
}

static void midi_practice_end_internal(void)
{
    if (!s_practicing && s_practice_task == NULL) {
        return;
    }
    s_practice_abort = true;
    for (int i = 0; i < 200 && s_practice_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    s_practicing = false;
    if (s_prac_q) {
        xQueueReset(s_prac_q);
    }
    if (s_sf) {
        tsf_note_off_all(s_sf);
    }
}

midi_err_t midi_practice_begin(void)
{
    if (!midi_sf2_ready()) {
        return MIDI_ERR_NO_SF2;
    }
    if (midi_bt_active()) {
        return MIDI_ERR_BT;
    }

    midi_stop();
    midi_practice_end_internal();

    if (!s_prac_q) {
        s_prac_q = xQueueCreate(MIDI_PRAC_Q_LEN, sizeof(midi_prac_evt_t));
        if (!s_prac_q) {
            return MIDI_ERR_OOM;
        }
    } else {
        xQueueReset(s_prac_q);
    }

    midi_stop_background_music();
    /* midi_stop() left the DAC aborted; reopen before the render loop. */
    audio_sink_begin_play();
    if (audio_sink_set_output_rate(MIDI_SAMPLE_RATE) != ESP_OK) {
        audio_sink_stop();
        return MIDI_ERR_OOM;
    }

    tsf_reset(s_sf);
    /* Melodic instrument on ch0 (file playback gets this via Program Change). */
    if (!tsf_channel_set_bank_preset(s_sf, 0, 0, 0)) {
        (void)tsf_channel_set_presetnumber(s_sf, 0, 0, 0);
    }
    (void)tsf_channel_set_bank_preset(s_sf, 9, 128, 0);
    (void)tsf_set_max_voices(s_sf, MIDI_MAX_VOICES);
    tsf_set_volume(s_sf, 1.0f);

    s_abort = false;
    s_practice_abort = false;
    s_practicing = true;
    s_error = MIDI_OK;

    if (xTaskCreatePinnedToCore(midi_practice_task, "midi_prac", MIDI_STACK_WORDS, NULL,
                                MIDI_TASK_PRIO, &s_practice_task, MIDI_TASK_CORE) != pdPASS) {
        s_practice_task = NULL;
        s_practicing = false;
        audio_sink_stop();
        return MIDI_ERR_TASK;
    }
    ESP_LOGI(TAG, "practice begin");
    return MIDI_OK;
}

void midi_practice_end(void)
{
    midi_practice_end_internal();
    audio_sink_stop();
}

bool midi_is_practicing(void)
{
    return s_practicing;
}

void midi_practice_note_on(int midi_key, float velocity)
{
    if (!s_practicing) {
        return;
    }
    if (midi_key < 0 || midi_key > 127) {
        return;
    }
    if (velocity < 0.0f) {
        velocity = 0.0f;
    }
    if (velocity > 1.0f) {
        velocity = 1.0f;
    }
    uint8_t vel = (uint8_t)(velocity * 127.0f + 0.5f);
    if (vel == 0) {
        vel = 1;
    }
    midi_practice_push_evt((uint8_t)midi_key, vel);
}

void midi_practice_note_off(int midi_key)
{
    if (!s_practicing) {
        return;
    }
    if (midi_key < 0 || midi_key > 127) {
        return;
    }
    midi_practice_push_evt((uint8_t)midi_key, 0);
}

bool midi_resolve_sf2_path(const char *preferred_name, char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return false;
    }
    out[0] = '\0';

    sd_file_entry_t *entries = NULL;
    int n = sd_scan_files_alloc(XIAOMIAO_SOUNDFONT_DIR, ".sf2", &entries);
    if (n <= 0 || !entries) {
        free(entries);
        return false;
    }

    const char *pick = NULL;
    if (preferred_name && preferred_name[0]) {
        for (int i = 0; i < n; i++) {
            if (strcmp(entries[i].name, preferred_name) == 0) {
                pick = entries[i].name;
                break;
            }
        }
    }
    if (!pick) {
        pick = entries[0].name;
    }

    sd_file_make_path(out, out_len, XIAOMIAO_SOUNDFONT_DIR, pick);
    free(entries);
    return true;
}
