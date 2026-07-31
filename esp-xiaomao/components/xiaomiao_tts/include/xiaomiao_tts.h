#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Init TTS engine (loads voice into PSRAM). Idempotent. */
esp_err_t xiaomiao_tts_init(void);

/** True after successful init with voice loaded. */
bool xiaomiao_tts_ready(void);

/**
 * Free ~3.8MB PSRAM voice so Bluetooth A2DP has headroom on ESP32 rev1.
 * Next speak()/init() reloads from flash. Safe while idle.
 */
void xiaomiao_tts_release_voice(void);

/** Speak UTF-8 Chinese text (non-blocking; runs on TTS task). */
esp_err_t xiaomiao_tts_speak(const char *utf8);

/** Stop current speech ASAP. */
void xiaomiao_tts_stop(void);

bool xiaomiao_tts_is_playing(void);

/**
 * True once after a speak() finishes naturally (not aborted).
 * Clears the latch. For continuous ebook page-turn.
 */
bool xiaomiao_tts_take_finished(void);

#ifdef __cplusplus
}
#endif
