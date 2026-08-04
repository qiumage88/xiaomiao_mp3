/**
 * @file       audio_sink.c
 * @brief      Audio output sink (I2S PCM5102 / Bluetooth A2DP).
 */
#include "audio_sink.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2s_pcm5102.h"
#include "nvs.h"
#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
#endif
#if XIAOMIAO_FEATURE_TTS
/* Avoid CMake cycle (audio ↔ tts); symbol comes from xiaomiao_tts at link. */
extern void xiaomiao_tts_release_voice(void);
#endif

static const char *s_tag = "audio_sink";
static const char *s_nvs_ns = "audio";
static const char *s_nvs_key_bt = "bt_en";

#define BT_STARTUP_DELAY_MS      1500
#define BT_STARTUP_TASK_STACK    3072
#define BT_STARTUP_TASK_PRIORITY 3
#define AUDIO_VOL_LEVELS         8

static bool s_bt_enabled;
#if XIAOMIAO_FEATURE_BT_AUDIO
static bool s_bt_inited;
static TaskHandle_t s_bt_startup_task;
static esp_err_t ensure_bt_ready(void);

static void bt_startup_task(void *arg)
{
    (void)arg;
    /* UI + SD scan first; connect BT after heap settles. */
    vTaskDelay(pdMS_TO_TICKS(BT_STARTUP_DELAY_MS));
    if (s_bt_enabled) {
        ensure_bt_ready();
    }
    s_bt_startup_task = NULL;
    vTaskDelete(NULL);
}
#endif

static bool s_play_active;
static volatile bool s_play_paused;

static bool route_is_bt(void)
{
#if XIAOMIAO_FEATURE_BT_AUDIO
    return s_bt_enabled && bt_a2dp_is_connected();
#else
    return false;
#endif
}

static void sync_playback_route(void)
{
    if (route_is_bt()) {
        /* Free ~8-12KB I2S DMA while audio goes to BT. */
        pcm5102_deinit();
#if XIAOMIAO_FEATURE_TTS
        /* Full TTS voice (~3.8MB PSRAM) fights Bluedroid on ESP32 rev1. */
        xiaomiao_tts_release_voice();
#endif
        bt_a2dp_begin_play();
        ESP_LOGI(s_tag, "Audio route -> Bluetooth");
    } else {
#if XIAOMIAO_FEATURE_BT_AUDIO
        bt_a2dp_stop_play();
#endif
        pcm5102_begin_play();
        ESP_LOGI(s_tag, "Audio route -> I2S");
    }
}

#if XIAOMIAO_FEATURE_BT_AUDIO
static bt_avrcp_cmd_cb_t s_avrcp_handler;
static audio_sink_bt_conn_hook_t s_bt_conn_hook;

static void audio_sink_conn_cb(bool connected)
{
    ESP_LOGI(s_tag, "BT %s", connected ? "connected" : "disconnected");
    if (connected) {
        pcm5102_deinit();
#if XIAOMIAO_FEATURE_TTS
        xiaomiao_tts_release_voice();
#endif
        ESP_LOGI(s_tag, "After BT connect heap free=%lu largest=%lu spiram=%lu",
                 (unsigned long)esp_get_free_heap_size(),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                 (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    } else {
        if (s_play_active) {
            /* Local decode already owns the route — rebuild I2S if needed. */
            pcm5102_begin_play();
            ESP_LOGI(s_tag, "BT disconnect during playback - I2S ready, heap free=%lu",
                     (unsigned long)esp_get_free_heap_size());
        } else {
            /* Idle: keep I2S lazy. Auto-connect fail must not allocate DMA. */
            ESP_LOGI(s_tag, "BT disconnect while idle - skip I2S (heap free=%lu largest=%lu)",
                     (unsigned long)esp_get_free_heap_size(),
                     (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        }
    }
    if (s_bt_conn_hook) {
        s_bt_conn_hook(connected);
    }
}

void audio_sink_set_bt_conn_hook(audio_sink_bt_conn_hook_t hook)
{
    s_bt_conn_hook = hook;
}

static void audio_sink_avrcp_cb(bt_avrcp_cmd_t cmd, int32_t param)
{
    if (s_avrcp_handler) {
        s_avrcp_handler(cmd, param);
    }
}

void audio_sink_set_avrcp_handler(bt_avrcp_cmd_cb_t cb)
{
    s_avrcp_handler = cb;
    if (bt_a2dp_is_ready()) {
        bt_a2dp_set_avrcp_cb(cb ? audio_sink_avrcp_cb : NULL);
    }
}

static esp_err_t ensure_bt_ready(void)
{
    bt_a2dp_set_auto_reconnect(s_bt_enabled);

    if (!bt_a2dp_is_ready()) {
        esp_err_t ret = bt_a2dp_init();
        if (ret != ESP_OK) {
            return ret;
        }
        bt_a2dp_set_avrcp_cb(s_avrcp_handler ? audio_sink_avrcp_cb : NULL);
        bt_a2dp_set_conn_cb(audio_sink_conn_cb);
    }
    s_bt_inited = true;

    if (s_bt_enabled) {
        bt_a2dp_connect_saved();
    }
    return ESP_OK;
}
#endif

void audio_sink_init(void)
{
    /* Lazy I2S: keep DMA free until speaker play (or if BT is off). */
    audio_sink_load_prefs();
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (!s_bt_enabled) {
        pcm5102_init();
    }
    if (s_bt_enabled && !s_bt_startup_task) {
        xTaskCreate(bt_startup_task, "bt_start", BT_STARTUP_TASK_STACK, NULL,
                    BT_STARTUP_TASK_PRIORITY, &s_bt_startup_task);
    }
#else
    pcm5102_init();
#endif
}

void audio_sink_load_prefs(void)
{
    nvs_handle_t h;
    if (nvs_open(s_nvs_ns, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t val = 0;
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (nvs_get_u8(h, s_nvs_key_bt, &val) == ESP_OK) {
        s_bt_enabled = val != 0;
    } else if (nvs_get_u8(h, "output", &val) == ESP_OK) {
        s_bt_enabled = val != 0;
    }
#else
    (void)val;
    s_bt_enabled = false;
#endif
    nvs_close(h);
}

void audio_sink_save_prefs(void)
{
#if XIAOMIAO_FEATURE_BT_AUDIO
    nvs_handle_t h;
    if (nvs_open(s_nvs_ns, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, s_nvs_key_bt, s_bt_enabled ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
#endif
}

bool audio_sink_bt_enabled(void)
{
#if XIAOMIAO_FEATURE_BT_AUDIO
    return s_bt_enabled;
#else
    return false;
#endif
}

esp_err_t audio_sink_set_bt_enabled(bool enabled)
{
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (enabled) {
        esp_err_t ret = ensure_bt_ready();
        if (ret != ESP_OK) {
            ESP_LOGE(s_tag, "Bluetooth init failed: %s", esp_err_to_name(ret));
            return ret;
        }
        s_bt_enabled = true;
        bt_a2dp_set_auto_reconnect(true);
        bt_a2dp_connect_saved();
    } else {
        s_bt_enabled = false;
        bt_a2dp_set_auto_reconnect(false);
        if (s_bt_inited || bt_a2dp_is_ready()) {
            /* Full stack teardown - reclaim Bluedroid heap immediately. */
            (void)bt_a2dp_deinit();
            s_bt_inited = false;
        }
        if (s_play_active) {
            sync_playback_route();
        } else {
            pcm5102_init();
        }
        ESP_LOGI(s_tag, "After BT disable heap free=%lu largest=%lu",
                 (unsigned long)esp_get_free_heap_size(),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    }

    audio_sink_save_prefs();
    ESP_LOGI(s_tag, "Bluetooth %s, active route: %s",
             enabled ? "enabled" : "disabled", audio_sink_active_output_name());
    return ESP_OK;
#else
    (void)enabled;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

audio_sink_type_t audio_sink_active_output(void)
{
    return route_is_bt() ? AUDIO_SINK_BT : AUDIO_SINK_I2S;
}

const char *audio_sink_active_output_name(void)
{
    return route_is_bt() ? "Bluetooth" : "I2S";
}

void audio_sink_stop(void)
{
    s_play_active = false;
    s_play_paused = false;
#if XIAOMIAO_FEATURE_BT_AUDIO
    bt_a2dp_stop_play();
#endif
    pcm5102_stop();
}

void audio_sink_release_for_decode(void)
{
    /* Tear down I2S only when audio is (or will be) on BT — free DMA heap.
     * Local speaker path keeps DMA resident. */
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (route_is_bt()) {
        pcm5102_deinit();
    }
#else
    (void)0;
#endif
}

/**
 * @brief Ensure I2S DMA is allocated before large decoder mallocs (I2S path).
 */
void audio_sink_ensure_i2s_ready(void)
{
    if (route_is_bt()) {
        return;
    }
    (void)pcm5102_init();
}

void audio_sink_begin_play(void)
{
    s_play_active = true;
    sync_playback_route();
}

bool audio_sink_play_aborted(void)
{
    /* Only abort the decode loop when truly stopping, not when paused. */
    if (s_play_paused) {
        return false;
    }
    if (route_is_bt()) {
        return bt_a2dp_play_aborted();
    }
    return pcm5102_play_aborted();
}

esp_err_t audio_sink_set_output_rate(uint32_t sample_rate)
{
    /* A2DP negotiates its own rate; skip I2S clock when BT is active. */
    if (route_is_bt()) {
        return ESP_OK;
    }
    return pcm5102_set_output_rate(sample_rate);
}

esp_err_t audio_sink_write_stereo_pcm(const void *data, size_t len, uint32_t timeout_ms)
{
    if (route_is_bt()) {
        return bt_a2dp_write_pcm(data, len, timeout_ms);
    }
    return pcm5102_write_stereo_pcm(data, len, timeout_ms);
}

esp_err_t audio_sink_finish_play(void)
{
    s_play_active = false;
    if (route_is_bt()) {
        return bt_a2dp_finish_play();
    }
    return pcm5102_finish_play();
}

bool audio_sink_is_paused(void)
{
    return s_play_paused;
}

void audio_sink_pause(void)
{
    if (s_play_paused) {
        return;
    }
    s_play_paused = true;
    /* Soft pause only: decode loop blocks in mc_write_pcm() on is_paused.
     * Do not stop I2S/BT mid-write — pcm5102_stop() frees s_io_buf and races
     * the music task (StoreProhibited on rapid play/pause). */
}

void audio_sink_resume(void)
{
    if (!s_play_paused) {
        return;
    }
    s_play_paused = false;
    /* Keep existing route; writer resumes without reallocating DMA. */
}

void audio_sink_set_volume_pct(int pct)
{
    pcm5102_set_volume_pct(pct);
#if XIAOMIAO_FEATURE_BT_AUDIO
    bt_a2dp_set_volume_pct(pct);
#endif
}

int audio_sink_get_volume_pct(void)
{
    return pcm5102_get_volume_pct();
}

int audio_sink_get_volume_level(void)
{
    int pct = audio_sink_get_volume_pct();
    int level = (pct * AUDIO_VOL_LEVELS + 50) / 100;
    if (level < 1) {
        level = 1;
    }
    if (level > AUDIO_VOL_LEVELS) {
        level = AUDIO_VOL_LEVELS;
    }
    return level;
}

void audio_sink_set_volume_level(int level)
{
    if (level < 1) {
        level = 1;
    }
    if (level > AUDIO_VOL_LEVELS) {
        level = AUDIO_VOL_LEVELS;
    }
    audio_sink_set_volume_pct((level * 100) / AUDIO_VOL_LEVELS);
}

void audio_sink_volume_up(void)
{
    audio_sink_set_volume_level(audio_sink_get_volume_level() + 1);
}

void audio_sink_volume_down(void)
{
    audio_sink_set_volume_level(audio_sink_get_volume_level() - 1);
}

void audio_sink_log_heap(void)
{
    ESP_LOGI(s_tag, "Player heap free=%lu largest=%lu",
        (unsigned long)esp_get_free_heap_size(),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}
