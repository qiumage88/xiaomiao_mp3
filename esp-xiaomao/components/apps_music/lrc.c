/**
 * @file lrc.c
 * @brief LRC lyric parser — MuseCube Apps_Text/lrc.c adapted for ESP (SPI-safe I/O).
 *        Lyric files are typically GBK; convert to UTF-8 for LVGL.
 */
#include "lrc.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "gbk_utf8.h"
#include "music_io.h"

static const char *s_tag = "lrc";

static int parse_number(const char **p, int len)
{
    int val = 0;
    for (int i = 0; i < len; i++) {
        if (**p >= '0' && **p <= '9') {
            val = val * 10 + (**p - '0');
            (*p)++;
        } else {
            break;
        }
    }
    return val;
}

/** Parse [mm:ss.xx] or [mm:ss.xxx] at start (points past '['). */
static bool parse_time_tag(const char *start, const char *tag_end, uint32_t *out_ms)
{
    if (!start || !tag_end || start >= tag_end) {
        return false;
    }
    /* Metadata [ti:]/[ar:]/... — must start with a digit. */
    if (*start < '0' || *start > '9') {
        return false;
    }

    const char *tp = start;
    int min = parse_number(&tp, 2);
    if (*tp == ':') {
        tp++;
    } else {
        return false;
    }
    int sec = parse_number(&tp, 2);
    int ms = 0;
    if (*tp == '.' || *tp == ':') {
        tp++;
        const char *frac = tp;
        ms = parse_number(&tp, 3);
        int digits = (int)(tp - frac);
        if (digits == 1) {
            ms *= 100;
        } else if (digits == 2) {
            ms *= 10;
        }
    }
    if (tp > tag_end) {
        return false;
    }
    *out_ms = (uint32_t)min * 60000u + (uint32_t)sec * 1000u + (uint32_t)ms;
    return true;
}

/**
 * Build UTF-8 text_buf from raw file bytes.
 * CN LRC files are GBK; UTF-8 BOM files are kept as UTF-8.
 */
static bool lrc_raw_to_utf8(lrc_decoder_t *decoder, uint8_t *raw, size_t br)
{
    if (br >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        memmove(raw, raw + 3, br - 3);
        br -= 3;
        raw[br] = '\0';
        decoder->text_buf = (char *)raw;
        decoder->buf_size = (uint32_t)br;
        ESP_LOGI(s_tag, "LRC encoding: UTF-8 (BOM)");
        return true;
    }

    /* GBK -> UTF-8: worst case ~1.5x (2-byte GBK -> 3-byte UTF-8). */
    size_t utf8_cap = br + (br / 2) + 8;
    char *utf8 = (char *)malloc(utf8_cap);
    if (!utf8) {
        free(raw);
        return false;
    }
    size_t written = gbk_to_utf8(raw, br, utf8, utf8_cap, NULL);
    free(raw);
    if (written == 0) {
        free(utf8);
        return false;
    }
    decoder->text_buf = utf8;
    decoder->buf_size = (uint32_t)written;
    ESP_LOGI(s_tag, "LRC encoding: GBK -> UTF-8 (%u -> %u bytes)",
             (unsigned)br, (unsigned)written);
    return true;
}

bool lrc_decoder_open(lrc_decoder_t *decoder, const char *filepath,
                      uint32_t max_buf_size, uint16_t max_lines)
{
    if (!decoder || !filepath || max_buf_size == 0 || max_lines == 0) {
        return false;
    }

    memset(decoder, 0, sizeof(*decoder));

    FILE *f = mc_fopen(filepath, "rb");
    if (!f) {
        return false;
    }

    if (mc_fseek(f, 0, SEEK_END) != 0) {
        mc_fclose(f);
        return false;
    }
    long fsize = mc_ftell(f);
    if (fsize < 0) {
        mc_fclose(f);
        return false;
    }
    mc_fseek(f, 0, SEEK_SET);

    uint32_t read_cap = ((uint32_t)fsize < max_buf_size) ? (uint32_t)fsize : max_buf_size;
    decoder->max_lines = max_lines;
    decoder->line_count = 0;

    uint8_t *raw = (uint8_t *)malloc(read_cap + 1);
    if (!raw) {
        mc_fclose(f);
        return false;
    }

    decoder->lines = (lrc_line_t *)malloc(sizeof(lrc_line_t) * max_lines);
    if (!decoder->lines) {
        free(raw);
        mc_fclose(f);
        return false;
    }

    size_t br = mc_fread(raw, 1, read_cap, f);
    mc_fclose(f);
    if (br == 0) {
        free(raw);
        lrc_decoder_close(decoder);
        return false;
    }

    if (!lrc_raw_to_utf8(decoder, raw, br)) {
        lrc_decoder_close(decoder);
        return false;
    }

    char *p = decoder->text_buf;
    while (*p != '\0' && decoder->line_count < max_lines) {
        while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        if (*p == '[') {
            uint32_t times[8];
            int ntimes = 0;
            char *scan = p;
            char *text_start = NULL;

            while (*scan == '[' && ntimes < 8) {
                char *tag_end = strchr(scan, ']');
                if (!tag_end) {
                    break;
                }
                uint32_t tms = 0;
                if (!parse_time_tag(scan + 1, tag_end, &tms)) {
                    break;
                }
                times[ntimes++] = tms;
                scan = tag_end + 1;
                text_start = scan;
            }

            if (ntimes > 0 && text_start != NULL) {
                char *line_end = text_start;
                while (*line_end != '\r' && *line_end != '\n' && *line_end != '\0') {
                    line_end++;
                }

                for (int i = 0; i < ntimes && decoder->line_count < max_lines; i++) {
                    decoder->lines[decoder->line_count].time_ms = times[i];
                    decoder->lines[decoder->line_count].text = text_start;
                    decoder->line_count++;
                }

                if (*line_end != '\0') {
                    *line_end = '\0';
                    p = line_end + 1;
                } else {
                    p = line_end;
                }
                continue;
            }
        }

        while (*p != '\r' && *p != '\n' && *p != '\0') {
            p++;
        }
    }

    if (decoder->line_count == 0) {
        ESP_LOGW(s_tag, "no timed lines in %s", filepath);
        lrc_decoder_close(decoder);
        return false;
    }

    ESP_LOGI(s_tag, "loaded %u lines from %s", (unsigned)decoder->line_count, filepath);
    return true;
}

void lrc_decoder_close(lrc_decoder_t *decoder)
{
    if (!decoder) {
        return;
    }
    free(decoder->lines);
    decoder->lines = NULL;
    free(decoder->text_buf);
    decoder->text_buf = NULL;
    decoder->line_count = 0;
    decoder->buf_size = 0;
    decoder->max_lines = 0;
}

int16_t lrc_decoder_get_line_index(lrc_decoder_t *decoder, uint32_t current_time_ms)
{
    if (!decoder || decoder->line_count == 0) {
        return -1;
    }
    if (current_time_ms < decoder->lines[0].time_ms) {
        return -1;
    }
    for (int16_t i = (int16_t)decoder->line_count - 1; i >= 0; i--) {
        if (current_time_ms >= decoder->lines[i].time_ms) {
            return i;
        }
    }
    return 0;
}
