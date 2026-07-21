/**
 * @file wav.h
 * @brief WAV player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_WAV_H
#define APPS_MUSIC_WAV_H

#include <stdint.h>

typedef struct {
    uint16_t audioformat;
    uint16_t nchannels;
    uint16_t blockalign;
    uint32_t datasize;
    uint32_t totsec;
    uint32_t cursec;
    uint32_t bitrate;
    uint32_t samplerate;
    uint16_t bps;
    uint32_t datastart;
} __wavctrl;

extern __wavctrl wavctrl;

uint32_t wav_file_seek(uint32_t pos);
void wav_seek_sec(uint32_t target_sec);
void wav_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_WAV_H */
