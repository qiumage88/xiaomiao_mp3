#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MIDI_OK = 0,
    MIDI_ERR_BUSY,
    MIDI_ERR_NO_SF2,
    MIDI_ERR_SF2_LOAD,
    MIDI_ERR_MID_LOAD,
    MIDI_ERR_OOM,
    MIDI_ERR_TASK,
    MIDI_ERR_BT, /* Bluetooth A2DP connected — MIDI uses local I2S only */
} midi_err_t;

typedef enum {
    MIDI_STATUS_IDLE = 0,
    MIDI_STATUS_LOADING_SF2,
    MIDI_STATUS_LOADING,
    MIDI_STATUS_PLAYING,
    MIDI_STATUS_ERROR,
} midi_status_t;

/**
 * Resolve SF2 path: preferred basename under soundfonts dir if present,
 * else first .sf2. Returns false when none available.
 */
bool midi_resolve_sf2_path(const char *preferred_name, char *out, size_t out_len);

/** Async load SoundFont into PSRAM and keep it cached. */
midi_err_t midi_load_sf2(const char *sf2_path);
bool midi_sf2_ready(void);
void midi_unload_sf2(void);

/** Play a .mid using the preloaded SoundFont (async). */
midi_err_t midi_play_file(const char *mid_path);

/** Request stop of current play/load task; does not unload SF2. */
void midi_stop(void);

/** Stop playback and unload SoundFont (music takeover / end session / change SF2). */
void midi_release(void);

void midi_pause(void);
void midi_resume(void);
void midi_toggle_pause(void);
bool midi_is_paused(void);

bool midi_is_playing(void);
midi_status_t midi_get_status(void);
midi_err_t midi_get_error(void);

/** Playback clock (ms). Valid while loading/playing/paused. */
uint32_t midi_get_position_ms(void);
uint32_t midi_get_duration_ms(void);

/**
 * Unique active note keys (MIDI 0–127), sorted low→high.
 * Returns number of keys written (≤ max_keys).
 */
int midi_get_active_notes(uint8_t *keys_out, int max_keys);

/**
 * Six-key practice: realtime note on/off using the loaded SF2.
 * Stops any file playback; does not unload the SoundFont.
 */
midi_err_t midi_practice_begin(void);
void midi_practice_end(void);
bool midi_is_practicing(void);
void midi_practice_note_on(int midi_key, float velocity);
void midi_practice_note_off(int midi_key);

/** True when Bluetooth A2DP is the active route — MIDI must not run. */
bool midi_blocked_by_bt(void);

/** Register audio-sink hook so BT connect releases MIDI (call once at boot). */
void midi_register_bt_hook(void);

#ifdef __cplusplus
}
#endif
