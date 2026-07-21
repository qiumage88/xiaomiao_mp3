/**
 * @file aiff.h
 * @brief AIFF player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_AIFF_H
#define APPS_MUSIC_AIFF_H

#include <stdint.h>

#define AIFF_ID_FORM 0x464F524Du
#define AIFF_ID_AIFF 0x41494646u
#define AIFF_ID_AIFC 0x41494643u
#define AIFF_ID_COMM 0x434F4D4Du
#define AIFF_ID_SSND 0x53534E44u

typedef struct {
    uint16_t nchannels;
    uint16_t blockalign;
    uint32_t datasize;
    uint32_t totsec;
    uint32_t cursec;
    uint32_t bitrate;
    uint32_t samplerate;
    uint16_t bps;
    uint32_t datastart;
} __aiffctrl;

extern __aiffctrl aiffctrl;

uint32_t aiff_file_seek(uint32_t pos);
void aiff_seek_sec(uint32_t target_sec);
void aiff_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_AIFF_H */
