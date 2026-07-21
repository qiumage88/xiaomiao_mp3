/**
 * @file txt_chapters.h
 * @brief Full-book chapter scan → sidecar .toc; on-demand entry read (low RAM).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "txt_decoder.h"

#define TXT_CH_TITLE_MAX  40

/** Build "/path/book.txt.toc" into out. */
void txt_chapters_toc_path(const char *book_path, char *out, size_t out_len);

/**
 * Scan entire book; write all matching chapter lines to UTF-8 TOC.
 * Returns chapter count (0 on failure). Yields for shared SPI.
 */
uint32_t txt_chapters_scan(const char *book_path, txt_encoding_t enc);

/** Count entries in existing TOC (0 if missing). */
uint32_t txt_chapters_count(const char *book_path);

/**
 * Read chapter at 0-based index from TOC (no full-table load).
 * title may be NULL if only offset is needed.
 */
bool txt_chapters_get(const char *book_path, uint32_t index,
                      uint32_t *offset_out, char *title, size_t title_len);

/**
 * Find chapter covering file offset (last entry with entry_off <= offset).
 * Returns false if no TOC / none yet (before first chapter).
 */
bool txt_chapters_find_at(const char *book_path, uint32_t offset,
                          char *title, size_t title_len);
