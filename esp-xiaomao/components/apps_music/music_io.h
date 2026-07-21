/**
 * @file music_io.h
 * @brief Shared SD I/O + PCM helpers for format players.
 */
#ifndef APPS_MUSIC_IO_H
#define APPS_MUSIC_IO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"

#define PCM_WRITE_TIMEOUT_MS  8000

FILE  *mc_fopen(const char *path, const char *mode);
size_t mc_fread(void *ptr, size_t size, size_t nmemb, FILE *f);
int    mc_fseek(FILE *f, long offset, int whence);
long   mc_ftell(FILE *f);
void   mc_yield(void);

int      mc_skip_id3v2(FILE *f);
esp_err_t mc_write_stereo(const int16_t *pcm, size_t sample_pairs, uint32_t timeout_ms);
/** Write raw interleaved stereo PCM; waits while paused (Music_Suspend / audio_sink). */
esp_err_t mc_write_pcm(const void *data, size_t len, uint32_t timeout_ms);
void     mc_mono_to_stereo(const int16_t *mono, int16_t *stereo, size_t frames);
int16_t  mc_flac_to_s16(int32_t sample, int bps);
void     mc_fclose(FILE *f);

#endif /* APPS_MUSIC_IO_H */
