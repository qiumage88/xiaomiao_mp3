/**
 * @file ape.h
 * @brief APE player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_APE_H
#define APPS_MUSIC_APE_H

#include <stdint.h>

typedef struct {
    uint32_t totsec;
    uint32_t cursec;
    uint32_t bitrate;
    uint32_t samplerate;
    uint16_t outsamples;
    uint16_t bps;
    uint32_t datastart;
} __apectrl;

extern __apectrl *apectrl;

void ape_file_seek(uint32_t target_sec);
void ape_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_APE_H */
