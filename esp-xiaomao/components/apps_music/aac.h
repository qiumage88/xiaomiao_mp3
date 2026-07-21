/**
 * @file aac.h
 * @brief AAC player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_AAC_H
#define APPS_MUSIC_AAC_H

#include <stdint.h>

#define AAC_TITSIZE_MAX  40
#define AAC_ARTSIZE_MAX  40

typedef struct {
    uint32_t totsec;
    uint32_t cursec;
    uint8_t  nChans;
    uint8_t  bit_depth;
    uint32_t bitrate;
    uint32_t Samplerate_Core;
    uint32_t Samplerate_Out;
    uint16_t outputSamps;
    uint32_t datastart;
} __aacctrl;

extern __aacctrl *aacctrl;

uint32_t aac_file_seek(uint32_t pos);
void aac_seek_sec(uint32_t target_sec);
void aac_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_AAC_H */
