#include "xiaomiao_tts.h"

#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_TTS

#include <string.h>

#include "audio_sink.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_tts.h"
#include "esp_tts_voice_template.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if XIAOMIAO_FEATURE_MUSIC
#include "apps_music.h"
#endif

static const char *TAG = "xiaomiao_tts";

#define TTS_SAMPLE_RATE_HZ   16000
#define TTS_SPEED            3
#define TTS_TEXT_MAX         1024
#define TTS_TASK_STACK       8192
#define TTS_TASK_PRIO        7
#define TTS_STEREO_FRAMES    256
/** Official full Chinese voice: esp_tts_voice_data_xiaoxin.dat */
#define TTS_VOICE_BYTES      3821311u

static esp_tts_handle_t s_tts;
static esp_tts_voice_t *s_voice;
static void *s_voice_ram;
static bool s_ready;
static volatile bool s_playing;
static volatile bool s_abort;
static volatile bool s_finished;
static bool s_out_bt;
static SemaphoreHandle_t s_lock;
static TaskHandle_t s_task;
static char s_text[TTS_TEXT_MAX];

static void pause_music_if_needed(void)
{
#if XIAOMIAO_FEATURE_MUSIC
    if (apps_music_is_playing()) {
        apps_music_pause();
    }
#endif
}

static esp_err_t play_mono_pcm(const int16_t *mono, int samples)
{
    /* BT needs ~2.75× upsample (16k→44.1k); keep room for 3× stereo frames. */
    int16_t stereo[TTS_STEREO_FRAMES * 3 * 2];
    int done = 0;
    while (done < samples) {
        if (s_abort) {
            return ESP_ERR_INVALID_STATE;
        }
        int n = samples - done;
        if (n > TTS_STEREO_FRAMES) {
            n = TTS_STEREO_FRAMES;
        }
        size_t out_bytes;
        if (s_out_bt) {
            int out_n = 0;
            const int out_max = TTS_STEREO_FRAMES * 3;
            for (int i = 0; i < n && out_n < out_max; i++) {
                int16_t s = mono[done + i];
                int reps = ((i % 4) == 3) ? 2 : 3; /* ~2.75× */
                for (int r = 0; r < reps && out_n < out_max; r++) {
                    stereo[out_n * 2] = s;
                    stereo[out_n * 2 + 1] = s;
                    out_n++;
                }
            }
            out_bytes = (size_t)out_n * 4u;
        } else {
            for (int i = 0; i < n; i++) {
                int16_t s = mono[done + i];
                stereo[i * 2] = s;
                stereo[i * 2 + 1] = s;
            }
            out_bytes = (size_t)n * 4u;
        }
        esp_err_t err = audio_sink_write_stereo_pcm(stereo, out_bytes, 1000);
        if (err != ESP_OK) {
            return err;
        }
        done += n;
    }
    return ESP_OK;
}

static void tts_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        char local[TTS_TEXT_MAX];
        if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
            continue;
        }
        memcpy(local, s_text, sizeof(local));
        s_abort = false;
        s_playing = true;
        xSemaphoreGive(s_lock);

        pause_music_if_needed();
        audio_sink_begin_play();
        if (audio_sink_play_aborted()) {
            ESP_LOGE(TAG, "audio_sink begin_play failed");
            s_playing = false;
            continue;
        }
        s_out_bt = (audio_sink_active_output() == AUDIO_SINK_BT);
        if (!s_out_bt) {
            if (audio_sink_set_output_rate(TTS_SAMPLE_RATE_HZ) != ESP_OK) {
                ESP_LOGW(TAG, "set rate 16k failed");
            }
        }
        ESP_LOGI(TAG, "xiaoxin route=%s", audio_sink_active_output_name());

        if (s_tts && local[0] && esp_tts_parse_chinese(s_tts, local)) {
            int len = 0;
            do {
                if (s_abort) {
                    break;
                }
                short *pcm = esp_tts_stream_play(s_tts, &len, TTS_SPEED);
                if (len > 0 && pcm) {
                    if (play_mono_pcm(pcm, len) != ESP_OK) {
                        break;
                    }
                }
            } while (len > 0);
            esp_tts_stream_reset(s_tts);
        } else {
            ESP_LOGW(TAG, "parse failed or empty");
        }

        const bool aborted = s_abort;
        audio_sink_finish_play();
        s_playing = false;
        if (!aborted) {
            s_finished = true;
        }
    }
}

static esp_err_t load_voice_to_psram(const esp_partition_t *part, size_t voice_bytes)
{
    if (part->size < voice_bytes) {
        ESP_LOGE(TAG, "voice_data partition %u < voice %u",
                 (unsigned)part->size, (unsigned)voice_bytes);
        return ESP_ERR_INVALID_SIZE;
    }

    void *buf = heap_caps_malloc(voice_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        ESP_LOGE(TAG, "PSRAM alloc %u KB failed", (unsigned)(voice_bytes / 1024));
        return ESP_ERR_NO_MEM;
    }

    const size_t chunk = 64 * 1024;
    size_t off = 0;
    while (off < voice_bytes) {
        size_t n = voice_bytes - off;
        if (n > chunk) {
            n = chunk;
        }
        esp_err_t err = esp_partition_read(part, off, (uint8_t *)buf + off, n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "partition read @%u: %s", (unsigned)off, esp_err_to_name(err));
            heap_caps_free(buf);
            return err;
        }
        off += n;
    }

    s_voice_ram = buf;
    ESP_LOGI(TAG, "xiaoxin loaded to PSRAM (%u KB)", (unsigned)(voice_bytes / 1024));
    return ESP_OK;
}

static esp_err_t ensure_voice_loaded(void)
{
    if (s_ready && s_tts && s_voice_ram) {
        return ESP_OK;
    }

    const esp_partition_t *part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "voice_data");
    if (!part) {
        ESP_LOGE(TAG, "voice_data partition missing");
        return ESP_ERR_NOT_FOUND;
    }

    esp_err_t err = load_voice_to_psram(part, TTS_VOICE_BYTES);
    if (err != ESP_OK) {
        return err;
    }

    s_voice = esp_tts_voice_set_init(&esp_tts_voice_template, s_voice_ram);
    if (!s_voice) {
        ESP_LOGE(TAG, "voice_set_init failed");
        heap_caps_free(s_voice_ram);
        s_voice_ram = NULL;
        return ESP_FAIL;
    }
    s_tts = esp_tts_create(s_voice);
    if (!s_tts) {
        ESP_LOGE(TAG, "esp_tts_create failed");
        esp_tts_voice_set_free(s_voice);
        s_voice = NULL;
        heap_caps_free(s_voice_ram);
        s_voice_ram = NULL;
        return ESP_FAIL;
    }

    s_ready = true;
    ESP_LOGI(TAG, "ready (xiaoxin, part %u KB)", (unsigned)(part->size / 1024));
    return ESP_OK;
}

esp_err_t xiaomiao_tts_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
        if (!s_lock) {
            return ESP_ERR_NO_MEM;
        }
    }

    if (!s_task) {
        BaseType_t ok = xTaskCreatePinnedToCore(tts_task, "tts", TTS_TASK_STACK, NULL,
                                                 TTS_TASK_PRIO, &s_task, 0);
        if (ok != pdPASS) {
            ESP_LOGE(TAG, "tts task create failed");
            return ESP_ERR_NO_MEM;
        }
    }

    return ensure_voice_loaded();
}

void xiaomiao_tts_release_voice(void)
{
    if (!s_voice_ram && !s_tts) {
        return;
    }
    s_abort = true;
    s_playing = false;
    s_ready = false;

    if (s_tts) {
        esp_tts_destroy(s_tts);
        s_tts = NULL;
    }
    if (s_voice) {
        esp_tts_voice_set_free(s_voice);
        s_voice = NULL;
    }
    if (s_voice_ram) {
        heap_caps_free(s_voice_ram);
        s_voice_ram = NULL;
    }
    ESP_LOGI(TAG, "xiaoxin released (SPIRAM free=%u)",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

bool xiaomiao_tts_ready(void)
{
    return s_ready;
}

esp_err_t xiaomiao_tts_speak(const char *utf8)
{
    if (!utf8 || !utf8[0]) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xiaomiao_tts_init() != ESP_OK || !s_task) {
        return ESP_ERR_INVALID_STATE;
    }

    s_abort = true;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    strncpy(s_text, utf8, sizeof(s_text) - 1);
    s_text[sizeof(s_text) - 1] = '\0';
    s_abort = false;
    s_finished = false;
    s_playing = true;
    xSemaphoreGive(s_lock);
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

void xiaomiao_tts_stop(void)
{
    s_abort = true;
    s_finished = false;
    s_playing = false;
}

bool xiaomiao_tts_is_playing(void)
{
    return s_playing;
}

bool xiaomiao_tts_take_finished(void)
{
    if (!s_finished) {
        return false;
    }
    s_finished = false;
    return true;
}

#else /* !XIAOMIAO_FEATURE_TTS */

esp_err_t xiaomiao_tts_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

void xiaomiao_tts_release_voice(void)
{
}

bool xiaomiao_tts_ready(void)
{
    return false;
}

esp_err_t xiaomiao_tts_speak(const char *utf8)
{
    (void)utf8;
    return ESP_ERR_NOT_SUPPORTED;
}

void xiaomiao_tts_stop(void)
{
}

bool xiaomiao_tts_is_playing(void)
{
    return false;
}

bool xiaomiao_tts_take_finished(void)
{
    return false;
}

#endif /* XIAOMIAO_FEATURE_TTS */
