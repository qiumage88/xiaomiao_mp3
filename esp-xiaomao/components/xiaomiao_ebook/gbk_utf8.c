#include "gbk_utf8.h"

static const uint16_t s_gbk_uni[] = {
#include "gbk_uni_tab.inc"
};

static size_t gbk_index(uint8_t lead, uint8_t trail)
{
    if (lead < 0x81 || lead > 0xFE) {
        return (size_t)-1;
    }
    unsigned trail_i;
    if (trail >= 0x40 && trail <= 0x7E) {
        trail_i = trail - 0x40;
    } else if (trail >= 0x80 && trail <= 0xFE) {
        trail_i = trail - 0x41;
    } else {
        return (size_t)-1;
    }
    return (size_t)(lead - 0x81) * 190u + trail_i;
}

static size_t ucs2_to_utf8(uint16_t u, char *out, size_t out_cap)
{
    if (u < 0x80) {
        if (out_cap < 1) {
            return 0;
        }
        out[0] = (char)u;
        return 1;
    }
    if (u < 0x800) {
        if (out_cap < 2) {
            return 0;
        }
        out[0] = (char)(0xC0 | (u >> 6));
        out[1] = (char)(0x80 | (u & 0x3F));
        return 2;
    }
    if (out_cap < 3) {
        return 0;
    }
    out[0] = (char)(0xE0 | (u >> 12));
    out[1] = (char)(0x80 | ((u >> 6) & 0x3F));
    out[2] = (char)(0x80 | (u & 0x3F));
    return 3;
}

size_t gbk_char_to_utf8(uint8_t lead, uint8_t trail, char *out, size_t out_cap)
{
    size_t idx = gbk_index(lead, trail);
    if (idx == (size_t)-1 || idx >= sizeof(s_gbk_uni) / sizeof(s_gbk_uni[0])) {
        return 0;
    }
    uint16_t u = s_gbk_uni[idx];
    if (u == 0) {
        return 0;
    }
    return ucs2_to_utf8(u, out, out_cap);
}

size_t gbk_to_utf8(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap,
                   size_t *src_consumed)
{
    if (!dst || dst_cap == 0) {
        if (src_consumed) {
            *src_consumed = 0;
        }
        return 0;
    }

    size_t out = 0;
    size_t i = 0;
    while (i < src_len && out + 1 < dst_cap) {
        uint8_t c = src[i];
        if (c < 0x80) {
            dst[out++] = (char)c;
            i++;
            continue;
        }
        if (i + 1 >= src_len) {
            break;
        }
        size_t n = gbk_char_to_utf8(c, src[i + 1], dst + out, dst_cap - out - 1);
        if (n == 0) {
            /* Invalid pair: emit '?' and skip lead */
            if (out + 1 >= dst_cap) {
                break;
            }
            dst[out++] = '?';
            i++;
        } else {
            out += n;
            i += 2;
        }
    }
    dst[out] = '\0';
    if (src_consumed) {
        *src_consumed = i;
    }
    return out;
}

size_t gbk_src_len_for_utf8_prefix(const uint8_t *src, size_t src_len, size_t utf8_prefix)
{
    if (!src || utf8_prefix == 0) {
        return 0;
    }

    size_t out = 0;
    size_t i = 0;
    while (i < src_len && out < utf8_prefix) {
        uint8_t c = src[i];
        if (c < 0x80) {
            out++;
            i++;
            continue;
        }
        if (i + 1 >= src_len) {
            break;
        }
        char tmp[4];
        size_t n = gbk_char_to_utf8(c, src[i + 1], tmp, sizeof(tmp));
        if (n == 0) {
            if (out + 1 > utf8_prefix) {
                break;
            }
            out++;
            i++;
        } else {
            if (out + n > utf8_prefix) {
                break;
            }
            out += n;
            i += 2;
        }
    }
    return i;
}
