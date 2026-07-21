/**
 * @file mp3.h
 * @brief MP3 player — MuseCube Apps_Music API (ESP port).
 */
#ifndef APPS_MUSIC_MP3_H
#define APPS_MUSIC_MP3_H

#include <stdint.h>

#define MP3_TITSIZE_MAX  40
#define MP3_ARTSIZE_MAX  40

typedef struct {
    uint8_t id[3];
    uint8_t title[30];
    uint8_t artist[30];
    uint8_t year[4];
    uint8_t comment[30];
    uint8_t genre;
} ID3V1_Tag;

typedef struct {
    uint8_t id[3];
    uint8_t mversion;
    uint8_t sversion;
    uint8_t flags;
    uint8_t size[4];
} ID3V2_TagHead;

typedef struct {
    uint8_t id[4];
    uint8_t size[4];
    uint16_t flags;
} ID3V23_FrameHead;

typedef struct {
    uint8_t id[4];
    uint8_t flags[4];
    uint8_t frames[4];
    uint8_t fsize[4];
} MP3_FrameXing;

typedef struct {
    uint8_t id[4];
    uint8_t version[2];
    uint8_t delay[2];
    uint8_t quality[2];
    uint8_t fsize[4];
    uint8_t frames[4];
} MP3_FrameVBRI;

typedef struct {
    uint8_t title[MP3_TITSIZE_MAX];
    uint8_t artist[MP3_ARTSIZE_MAX];
    uint32_t totsec;
    uint32_t cursec;
    uint32_t bitrate;
    uint32_t samplerate;
    uint16_t outsamples;
    uint32_t datastart;
} __mp3ctrl;

extern __mp3ctrl *mp3ctrl;

uint32_t mp3_file_seek(uint32_t pos);
void mp3_seek_sec(uint32_t target_sec);
void mp3_play_song_task(uint8_t *fname);

#endif /* APPS_MUSIC_MP3_H */
