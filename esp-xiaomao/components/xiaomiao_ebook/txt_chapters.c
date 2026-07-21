/**
 * @file txt_chapters.c
 * @brief Full-book chapter scan → .toc; stream entries for UI (SPI-locked).
 */
#include "txt_chapters.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gbk_utf8.h"
#include "sd_io.h"

#define SCAN_BUF       512
#define CH_LINE_MAX    96
#define TOC_PATH_MAX   112
#define TOC_MAGIC      "#XMTOC1\n"

void txt_chapters_toc_path(const char *book_path, char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!book_path) {
        return;
    }
    snprintf(out, out_len, "%s.toc", book_path);
}

static void trim_inplace(char *s)
{
    char *start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r') {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

static bool starts_with_ci(const char *s, const char *pfx)
{
    while (*pfx) {
        char a = *s++;
        char b = *pfx++;
        if (tolower((unsigned char)a) != tolower((unsigned char)b)) {
            return false;
        }
    }
    return true;
}

static bool utf8_is_chapter(const char *line)
{
    const unsigned char *p = (const unsigned char *)line;
    size_t len = strlen(line);

    if (starts_with_ci(line, "chapter") || starts_with_ci(line, "ch.")) {
        const char *q = line;
        while (*q && !isdigit((unsigned char)*q)) {
            q++;
        }
        return isdigit((unsigned char)*q) && len <= 60;
    }

    if (len < 4 || len > 60) {
        return false;
    }
    if (p[0] != 0xE7 || p[1] != 0xAC || p[2] != 0xAC) {
        return false;
    }
    for (size_t i = 3; i + 2 < len && i < 48; i++) {
        if (p[i] == 0xE7 && p[i + 1] == 0xAB && p[i + 2] == 0xA0) {
            return true;
        }
        if (p[i] == 0xE8 && p[i + 1] == 0x8A && p[i + 2] == 0x82) {
            return true;
        }
        if (p[i] == 0xE5 && p[i + 1] == 0x9B && p[i + 2] == 0x9E) {
            return true;
        }
    }
    return false;
}

static bool gbk_is_chapter(const uint8_t *line, size_t len)
{
    if (len < 4 || len > 60) {
        return false;
    }
    if (!(line[0] == 0xB5 && line[1] == 0xDA)) {
        return utf8_is_chapter((const char *)line);
    }
    for (size_t i = 2; i + 1 < len && i < 48; i++) {
        if (line[i] == 0xD5 && line[i + 1] == 0xC2) {
            return true;
        }
        if (line[i] == 0xBD && line[i + 1] == 0xDA) {
            return true;
        }
        if (line[i] == 0xBB && line[i + 1] == 0xD8) {
            return true;
        }
        if (line[i] >= 0x81) {
            i++;
        }
    }
    return false;
}

static bool line_is_chapter(const char *line, txt_encoding_t enc)
{
    if (!line || !line[0]) {
        return false;
    }
    if (enc == TXT_ENC_GBK) {
        return gbk_is_chapter((const uint8_t *)line, strlen(line));
    }
    return utf8_is_chapter(line);
}

static void title_to_utf8(const char *line, txt_encoding_t enc,
                          char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!line) {
        return;
    }
    if (enc == TXT_ENC_GBK) {
        gbk_to_utf8((const uint8_t *)line, strlen(line), out, out_len, NULL);
    } else {
        strncpy(out, line, out_len - 1);
        out[out_len - 1] = '\0';
    }
}

static void write_toc_entry(FILE *toc, uint32_t offset, const char *utf8_title)
{
    char line[16 + TXT_CH_TITLE_MAX];
    char title[TXT_CH_TITLE_MAX];
    strncpy(title, utf8_title ? utf8_title : "", sizeof(title) - 1);
    title[sizeof(title) - 1] = '\0';
    for (char *p = title; *p; p++) {
        if (*p == '|' || *p == '\n' || *p == '\r') {
            *p = ' ';
        }
    }
    int n = snprintf(line, sizeof(line), "%lu|%s\n",
                     (unsigned long)offset, title);
    if (n > 0) {
        sd_io_fwrite(line, 1, (size_t)n, toc);
    }
}

static void process_line(FILE *toc, uint32_t line_off, char *line,
                         txt_encoding_t enc, uint32_t *count)
{
    trim_inplace(line);
    if (!line[0]) {
        return;
    }
    if (!line_is_chapter(line, enc)) {
        return;
    }
    char utf8[TXT_CH_TITLE_MAX];
    title_to_utf8(line, enc, utf8, sizeof(utf8));
    write_toc_entry(toc, line_off, utf8);
    (*count)++;
}

uint32_t txt_chapters_scan(const char *book_path, txt_encoding_t enc)
{
    if (!book_path) {
        return 0;
    }

    char toc_path[TOC_PATH_MAX];
    txt_chapters_toc_path(book_path, toc_path, sizeof(toc_path));

    FILE *in = sd_io_fopen(book_path, "rb");
    if (!in) {
        return 0;
    }
    FILE *toc = sd_io_fopen(toc_path, "wb");
    if (!toc) {
        sd_io_fclose(in);
        return 0;
    }

    sd_io_fwrite(TOC_MAGIC, 1, strlen(TOC_MAGIC), toc);

    uint8_t buf[SCAN_BUF];
    char line[CH_LINE_MAX];
    size_t line_len = 0;
    bool discard = false;
    uint32_t file_pos = 0;
    uint32_t line_off = 0;
    uint32_t count = 0;
    uint32_t chunks = 0;

    for (;;) {
        size_t n = sd_io_fread(buf, 1, sizeof(buf), in);
        if (n == 0) {
            break;
        }
        for (size_t i = 0; i < n; i++) {
            uint8_t c = buf[i];
            if (c == '\n') {
                if (!discard) {
                    line[line_len] = '\0';
                    process_line(toc, line_off, line, enc, &count);
                }
                discard = false;
                line_len = 0;
                line_off = file_pos + (uint32_t)i + 1;
            } else if (c == '\r') {
                continue;
            } else if (!discard) {
                if (line_len + 1 < sizeof(line)) {
                    line[line_len++] = (char)c;
                } else {
                    discard = true;
                    line_len = 0;
                }
            }
        }
        file_pos += (uint32_t)n;
        if ((++chunks & 0x0F) == 0) {
            vTaskDelay(0);
        }
    }
    if (!discard && line_len > 0) {
        line[line_len] = '\0';
        process_line(toc, line_off, line, enc, &count);
    }

    sd_io_fclose(toc);
    sd_io_fclose(in);
    return count;
}

static bool parse_toc_line(char *line, uint32_t *offset_out,
                           char *title, size_t title_len)
{
    char *bar = strchr(line, '|');
    if (!bar) {
        return false;
    }
    *bar = '\0';
    unsigned long off = 0;
    if (sscanf(line, "%lu", &off) != 1) {
        return false;
    }
    if (offset_out) {
        *offset_out = (uint32_t)off;
    }
    if (title && title_len > 0) {
        strncpy(title, bar + 1, title_len - 1);
        title[title_len - 1] = '\0';
    }
    return true;
}

/** Iterate TOC data lines; invoke cb for each. Stop if cb returns false. */
static bool toc_foreach(const char *book_path,
                        bool (*cb)(uint32_t idx, char *line, void *ctx),
                        void *ctx)
{
    char toc_path[TOC_PATH_MAX];
    txt_chapters_toc_path(book_path, toc_path, sizeof(toc_path));

    FILE *f = sd_io_fopen(toc_path, "rb");
    if (!f) {
        return false;
    }

    char line[16 + TXT_CH_TITLE_MAX];
    size_t line_len = 0;
    bool header_ok = false;
    uint32_t idx = 0;
    uint8_t b;
    bool ok = true;

    while (sd_io_fread(&b, 1, 1, f) == 1) {
        if (b == '\n') {
            line[line_len] = '\0';
            if (!header_ok) {
                if (strncmp(line, "#XMTOC1", 7) != 0) {
                    ok = false;
                    break;
                }
                header_ok = true;
            } else if (line[0]) {
                if (!cb(idx, line, ctx)) {
                    break;
                }
                idx++;
            }
            line_len = 0;
        } else if (b != '\r' && line_len + 1 < sizeof(line)) {
            line[line_len++] = (char)b;
        }
    }

    sd_io_fclose(f);
    return ok && header_ok;
}

static bool count_cb(uint32_t idx, char *line, void *ctx)
{
    (void)idx;
    (void)line;
    (*(uint32_t *)ctx)++;
    return true;
}

uint32_t txt_chapters_count(const char *book_path)
{
    uint32_t n = 0;
    if (!book_path || !toc_foreach(book_path, count_cb, &n)) {
        return 0;
    }
    return n;
}

typedef struct {
    uint32_t want;
    uint32_t *offset_out;
    char *title;
    size_t title_len;
    bool found;
} get_ctx_t;

static bool get_cb(uint32_t idx, char *line, void *ctx)
{
    get_ctx_t *g = (get_ctx_t *)ctx;
    if (idx < g->want) {
        return true;
    }
    g->found = parse_toc_line(line, g->offset_out, g->title, g->title_len);
    return false; /* stop */
}

bool txt_chapters_get(const char *book_path, uint32_t index,
                      uint32_t *offset_out, char *title, size_t title_len)
{
    if (!book_path) {
        return false;
    }
    get_ctx_t g = {
        .want = index,
        .offset_out = offset_out,
        .title = title,
        .title_len = title_len,
        .found = false,
    };
    if (!toc_foreach(book_path, get_cb, &g)) {
        return false;
    }
    return g.found;
}

typedef struct {
    uint32_t offset;
    char *title;
    size_t title_len;
    bool found;
} find_ctx_t;

static bool find_cb(uint32_t idx, char *line, void *ctx)
{
    (void)idx;
    find_ctx_t *f = (find_ctx_t *)ctx;
    uint32_t off = 0;
    char tmp[TXT_CH_TITLE_MAX];
    if (!parse_toc_line(line, &off, tmp, sizeof(tmp))) {
        return true;
    }
    if (off > f->offset) {
        return false; /* past current position */
    }
    if (f->title && f->title_len > 0) {
        strncpy(f->title, tmp, f->title_len - 1);
        f->title[f->title_len - 1] = '\0';
    }
    f->found = true;
    return true;
}

bool txt_chapters_find_at(const char *book_path, uint32_t offset,
                          char *title, size_t title_len)
{
    if (!book_path) {
        return false;
    }
    if (title && title_len > 0) {
        title[0] = '\0';
    }
    find_ctx_t f = {
        .offset = offset,
        .title = title,
        .title_len = title_len,
        .found = false,
    };
    if (!toc_foreach(book_path, find_cb, &f)) {
        return false;
    }
    return f.found;
}
