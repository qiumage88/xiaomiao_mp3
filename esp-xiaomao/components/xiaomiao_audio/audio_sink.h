/**
 * @file       audio_sink.h
 * @brief      Audio output sink (I2S PCM5102 / Bluetooth A2DP).
 */
#ifndef XIAOMIAO_AUDIO_SINK_H
#define XIAOMIAO_AUDIO_SINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "xiaomiao_features.h"

typedef enum {
    AUDIO_SINK_I2S = 0,
    AUDIO_SINK_BT,
} audio_sink_type_t;

void audio_sink_init(void);
void audio_sink_load_prefs(void);
void audio_sink_save_prefs(void);

bool audio_sink_bt_enabled(void);
esp_err_t audio_sink_set_bt_enabled(bool enabled);

/** @brief Active route: BT when connected, otherwise I2S. */
audio_sink_type_t audio_sink_active_output(void);
const char *audio_sink_active_output_name(void);

void audio_sink_stop(void);
void audio_sink_begin_play(void);
/** Free I2S DMA only when BT needs heap; local I2S keeps DMA resident. */
void audio_sink_release_for_decode(void);
/** Allocate I2S DMA early (before large decoder malloc) on local path. */
void audio_sink_ensure_i2s_ready(void);
bool audio_sink_play_aborted(void);
/** @brief True when decode task is paused (output muted, task alive). */
bool audio_sink_is_paused(void);
/** @brief Pause audio output (mute DMA, keep decode task). */
void audio_sink_pause(void);
/** @brief Resume audio output. */
void audio_sink_resume(void);

esp_err_t audio_sink_set_output_rate(uint32_t sample_rate);
esp_err_t audio_sink_write_stereo_pcm(const void *data, size_t len, uint32_t timeout_ms);
esp_err_t audio_sink_finish_play(void);

void audio_sink_set_volume_pct(int pct);
int audio_sink_get_volume_pct(void);
/** Volume levels 1..8 (maps to percent). */
int audio_sink_get_volume_level(void);
void audio_sink_set_volume_level(int level);
void audio_sink_volume_up(void);
void audio_sink_volume_down(void);
void audio_sink_log_heap(void);

#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
void audio_sink_set_avrcp_handler(bt_avrcp_cmd_cb_t cb);
/** Optional hook when A2DP connect state changes (e.g. stop MIDI). */
typedef void (*audio_sink_bt_conn_hook_t)(bool connected);
void audio_sink_set_bt_conn_hook(audio_sink_bt_conn_hook_t hook);
#endif

#endif /* XIAOMIAO_AUDIO_SINK_H */
