#include "txt_decoder.h"

#include "gbk_utf8.h"
#include "sd_io.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *txt_encoding_name(txt_encoding_t enc)
{
    switch (enc) {
    case TXT_ENC_GBK:
        return "GBK";
    case TXT_ENC_UTF8:
    default:
        return "UTF-8";
    }
}

txt_encoding_t txt_encoding_next(txt_encoding_t enc)
{
    return (enc == TXT_ENC_UTF8) ? TXT_ENC_GBK : TXT_ENC_UTF8;
}

bool txt_decoder_open(txt_decoder_t *decoder, const char *filepath, uint32_t buf_size)
{
    if (decoder == NULL || filepath == NULL || buf_size <= 1) {
        return false;
    }

    FILE *f = sd_io_fopen(filepath, "rb");
    if (!f) {
        return false;
    }

    if (sd_io_fseek(f, 0, SEEK_END) != 0) {
        sd_io_fclose(f);
        return false;
    }
    long sz = sd_io_ftell(f);
    if (sz < 0) {
        sd_io_fclose(f);
        return false;
    }
    if (sd_io_fseek(f, 0, SEEK_SET) != 0) {
        sd_io_fclose(f);
        return false;
    }

    decoder->file = f;
    decoder->file_size = (uint32_t)sz;
    decoder->current_offset = 0;
    decoder->buf_size = buf_size;
    decoder->encoding = TXT_ENC_UTF8;
    decoder->text_buf = (char *)malloc(buf_size);
    if (!decoder->text_buf) {
        sd_io_fclose(f);
        decoder->file = NULL;
        return false;
    }

    memset(decoder->text_buf, 0, buf_size);
    return true;
}

void txt_decoder_close(txt_decoder_t *decoder)
{
    if (decoder == NULL) {
        return;
    }

    if (decoder->file) {
        sd_io_fclose((FILE *)decoder->file);
        decoder->file = NULL;
    }

    free(decoder->text_buf);
    decoder->text_buf = NULL;
}

void txt_decoder_set_encoding(txt_decoder_t *decoder, txt_encoding_t enc)
{
    if (decoder) {
        decoder->encoding = enc;
    }
}

txt_encoding_t txt_decoder_get_encoding(const txt_decoder_t *decoder)
{
    return decoder ? decoder->encoding : TXT_ENC_UTF8;
}

static uint32_t finish_utf8_chunk(txt_decoder_t *decoder, uint32_t offset, uint32_t br)
{
    if (offset == 0 && br >= 2) {
        if (((uint8_t)decoder->text_buf[0] == 0xFF && (uint8_t)decoder->text_buf[1] == 0xFE) ||
            ((uint8_t)decoder->text_buf[0] == 0xFE && (uint8_t)decoder->text_buf[1] == 0xFF)) {
            const char *err = "UTF-16 not supported. Save as UTF-8.";
            strncpy(decoder->text_buf, err, decoder->buf_size - 1);
            decoder->text_buf[decoder->buf_size - 1] = '\0';
            return br;
        }
    }

    if (offset == 0 && br >= 3) {
        if ((uint8_t)decoder->text_buf[0] == 0xEF &&
            (uint8_t)decoder->text_buf[1] == 0xBB &&
            (uint8_t)decoder->text_buf[2] == 0xBF) {
            decoder->text_buf[0] = ' ';
            decoder->text_buf[1] = ' ';
            decoder->text_buf[2] = ' ';
        }
    }

    uint32_t valid_len = br;
    if (offset + br < decoder->file_size) {
        int tail_bytes = 0;
        while (valid_len > 0) {
            uint8_t last_byte = (uint8_t)decoder->text_buf[valid_len - 1];
            if ((last_byte & 0x80) == 0x00) {
                break;
            } else if ((last_byte & 0xC0) == 0x80) {
                tail_bytes++;
                valid_len--;
            } else {
                valid_len--;
                int expected_tail = 0;
                if ((last_byte & 0xE0) == 0xC0) {
                    expected_tail = 1;
                } else if ((last_byte & 0xF0) == 0xE0) {
                    expected_tail = 2;
                } else if ((last_byte & 0xF8) == 0xF0) {
                    expected_tail = 3;
                }
                if (tail_bytes == expected_tail) {
                    valid_len += (1 + (uint32_t)tail_bytes);
                }
                break;
            }
        }
    }

    if (valid_len == 0) {
        valid_len = br;
    }

    for (uint32_t i = 0; i < valid_len; i++) {
        if (decoder->text_buf[i] == '\r' || decoder->text_buf[i] == '\0') {
            decoder->text_buf[i] = ' ';
        }
    }

    decoder->text_buf[valid_len] = '\0';
    return valid_len;
}

static uint32_t read_gbk_chunk(txt_decoder_t *decoder, uint32_t offset)
{
    /* Split text_buf: high half = GBK raw, low half = UTF-8 out (no extra malloc). */
    uint32_t src_cap = decoder->buf_size / 2;
    uint32_t out_cap = decoder->buf_size - src_cap;
    if (src_cap < 64 || out_cap < 64) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    uint32_t src_want = src_cap;
    if (offset + src_want > decoder->file_size) {
        src_want = decoder->file_size - offset;
    }
    if (src_want == 0) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    uint8_t *raw = (uint8_t *)(decoder->text_buf + out_cap);
    FILE *f = (FILE *)decoder->file;
    if (sd_io_fseek(f, (long)offset, SEEK_SET) != 0) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    size_t br = sd_io_fread(raw, 1, src_want, f);
    if (br == 0) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    /* Avoid cutting in the middle of a GBK pair when more file remains. */
    size_t use = br;
    if (offset + br < decoder->file_size && use > 0) {
        uint8_t last = raw[use - 1];
        if (last >= 0x81 && last <= 0xFE) {
            size_t i = 0;
            while (i < use) {
                if (raw[i] < 0x80) {
                    i++;
                } else if (i + 1 < use) {
                    i += 2;
                } else {
                    use = i;
                    break;
                }
            }
        }
    }

    size_t src_consumed = 0;
    size_t written = gbk_to_utf8(raw, use, decoder->text_buf, out_cap, &src_consumed);
    for (size_t i = 0; i < written; i++) {
        if (decoder->text_buf[i] == '\r' || decoder->text_buf[i] == '\0') {
            decoder->text_buf[i] = ' ';
        }
    }

    /* Return source bytes actually converted (may be < use if UTF-8 out filled). */
    return (uint32_t)src_consumed;
}

uint32_t txt_decoder_read_chunk(txt_decoder_t *decoder, uint32_t offset)
{
    if (decoder == NULL || decoder->text_buf == NULL || decoder->file == NULL) {
        return 0;
    }

    if (offset >= decoder->file_size) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    if (decoder->encoding == TXT_ENC_GBK) {
        uint32_t consumed = read_gbk_chunk(decoder, offset);
        decoder->current_offset = offset;
        return consumed;
    }

    FILE *f = (FILE *)decoder->file;
    if (sd_io_fseek(f, (long)offset, SEEK_SET) != 0) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    size_t br = sd_io_fread(decoder->text_buf, 1, decoder->buf_size - 1, f);
    if (br == 0) {
        decoder->text_buf[0] = '\0';
        return 0;
    }

    uint32_t valid_len = finish_utf8_chunk(decoder, offset, (uint32_t)br);
    decoder->current_offset = offset;
    return valid_len;
}
