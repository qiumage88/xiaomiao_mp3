/**
 * @file flac.h
 * @brief FLAC player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_FLAC_H
#define APPS_MUSIC_FLAC_H

#include <stdint.h>

typedef struct {
    uint8_t id[3];
} FLAC_Tag;

typedef struct {
    uint8_t head;
    uint8_t size[3];
} MD_Block_Head;

typedef struct {
    uint32_t samplerate;
    uint16_t nchannels;
    uint32_t totsec;
    uint32_t cursec;
    uint32_t datastart;
    uint32_t bitrate;
    uint8_t  bps;
} __flacctrl;

extern __flacctrl *flacctrl;

uint32_t flac_file_seek(uint32_t pos);
void flac_seek_sec(uint32_t target_sec);
void flac_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_FLAC_H */
