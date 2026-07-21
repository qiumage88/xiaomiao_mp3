/**
 * @file lrc.h
 * @brief LRC lyric decoder — ported from MuseCube Apps_Text/lrc.h (stdio FILE*).
 */
#ifndef APPS_MUSIC_LRC_H
#define APPS_MUSIC_LRC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t time_ms;
    char *text;
} lrc_line_t;

typedef struct {
    char *text_buf;
    uint32_t buf_size;
    lrc_line_t *lines;
    uint16_t line_count;
    uint16_t max_lines;
} lrc_decoder_t;

bool lrc_decoder_open(lrc_decoder_t *decoder, const char *filepath,
                      uint32_t max_buf_size, uint16_t max_lines);
void lrc_decoder_close(lrc_decoder_t *decoder);
int16_t lrc_decoder_get_line_index(lrc_decoder_t *decoder, uint32_t current_time_ms);

#endif /* APPS_MUSIC_LRC_H */
