/**
 * @file       apps_music.h
 * @brief      MuseCube Apps_Music orchestrator API (ESP32 port).
 */
#ifndef APPS_MUSIC_H
#define APPS_MUSIC_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "music_defs.h"

/* File format codes — matches MuseCube Apps_Music */
#define FORMAT_WAV  1
#define FORMAT_MP3  2
#define FORMAT_FLAC 3
#define FORMAT_AAC  4
#define FORMAT_APE  5
#define FORMAT_AIFF 6

#define NAME_LEN_MAX 128

/** One playlist row for UI page fill (static buffers in list page). */
#define APPS_MUSIC_LIST_ROWS   6
#define APPS_MUSIC_NAME_MAX    128

typedef struct {
    char    name[APPS_MUSIC_NAME_MAX];
    uint8_t format;
} apps_music_entry_t;

typedef struct {
    uint8_t *i2sbuf1;
    uint8_t *i2sbuf2;
    uint8_t *tbuf;
    FILE    *file;
} musicctrl_t;

typedef struct {
    char     *music_name;
    char     *artist_name;
    uint8_t   file_format;
    uint16_t  total_sec;
    uint16_t  current_sec;
    uint32_t  bitrate;
    uint32_t  samplerate;
    uint8_t   bit_depth;
} musicinfo_t;

extern musicctrl_t music_ctrl;
extern musicinfo_t music_info;

/* ---- Core API (MuseCube music.c) ---- */
/** Ensure music catalog count is known (call on music UI enter). */
uint8_t  apps_music_catalog_acquire(void);
/** Release list-side cache if any (call when leaving music UI). Total count kept. */
void     apps_music_catalog_release(void);
/**
 * @brief Fill up to max_n entries starting at absolute start_idx from SD.
 * @return Number of entries written to out[].
 */
uint16_t apps_music_fill_page(uint16_t start_idx, apps_music_entry_t *out, uint16_t max_n);

uint8_t audio_play_prepare(void);
void    audio_play_task(void);
void    audio_play_clear(void);
void    audio_seek(uint32_t target_sec);

void    play_next_song(void);
void    play_previous_song(void);
void    play_same_song(void);
void    play_random_song(void);
uint8_t play_specific_song(const char *filepath);

/** Ensure the Music_Task FreeRTOS loop is running. */
void apps_music_ensure_task(void);

/* ---- Convenience API for UI ---- */
bool     apps_music_is_playing(void);
bool     apps_music_is_paused(void);
void     apps_music_toggle_play(void);
void     apps_music_next(void);
void     apps_music_prev(void);
void     apps_music_play_track(uint32_t track_idx);
void     apps_music_pause(void);
void     apps_music_resume(void);
/**
 * @brief If paused, stop decode and free I2S/codec heap (e.g. leave to menu).
 *        Next play reallocates via prepare.
 */
void     apps_music_release_paused_resources(void);
void     apps_music_select_delta(int delta);

uint32_t apps_music_track_count(void);
uint32_t apps_music_current_track(void);
const char *apps_music_get_title(uint32_t track_idx);
/** Full basename including extension (e.g. "song.flac"). */
const char *apps_music_get_filename(uint32_t track_idx);
uint16_t apps_music_get_duration(void);
uint16_t apps_music_get_current_time(void);
uint8_t  apps_music_get_format(void);
uint8_t  apps_music_get_format_at(uint32_t track_idx);
const char *apps_music_format_name(uint8_t fmt);
bool     apps_music_take_track_finished(void);

#endif /* APPS_MUSIC_H */
