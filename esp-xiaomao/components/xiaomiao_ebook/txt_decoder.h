#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TXT_ENC_UTF8 = 0,
    TXT_ENC_GBK,
} txt_encoding_t;

typedef struct {
    void *file;
    uint32_t file_size;
    uint32_t current_offset;
    char *text_buf;
    uint32_t buf_size;
    txt_encoding_t encoding;
} txt_decoder_t;

bool txt_decoder_open(txt_decoder_t *decoder, const char *filepath, uint32_t buf_size);
void txt_decoder_close(txt_decoder_t *decoder);
void txt_decoder_set_encoding(txt_decoder_t *decoder, txt_encoding_t enc);
txt_encoding_t txt_decoder_get_encoding(const txt_decoder_t *decoder);
uint32_t txt_decoder_read_chunk(txt_decoder_t *decoder, uint32_t offset);

const char *txt_encoding_name(txt_encoding_t enc);
txt_encoding_t txt_encoding_next(txt_encoding_t enc);
