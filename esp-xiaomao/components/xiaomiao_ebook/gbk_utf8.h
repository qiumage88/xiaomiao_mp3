#pragma once

#include <stddef.h>
#include <stdint.h>

/** Convert one GBK/CP936 character to UTF-8 into *out. Returns bytes written (0 on fail). */
size_t gbk_char_to_utf8(uint8_t lead, uint8_t trail, char *out, size_t out_cap);

/**
 * Convert a GBK byte sequence to UTF-8.
 * Returns bytes written to dst (excluding NUL). Always NUL-terminates if dst_cap > 0.
 * If src_consumed != NULL, stores how many source bytes were converted
 * (may be < src_len when the UTF-8 buffer fills).
 */
size_t gbk_to_utf8(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap,
                   size_t *src_consumed);

/**
 * How many GBK source bytes produce the first utf8_prefix bytes of UTF-8 output.
 * utf8_prefix must land on a UTF-8 character boundary of the conversion of src.
 */
size_t gbk_src_len_for_utf8_prefix(const uint8_t *src, size_t src_len, size_t utf8_prefix);
