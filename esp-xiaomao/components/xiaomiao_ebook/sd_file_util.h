#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SD_FILE_NAME_MAX 64
#define SD_FILE_PATH_MAX 128

typedef struct {
    char name[SD_FILE_NAME_MAX];
    bool is_dir;
    uint32_t size;
} sd_file_entry_t;

/** Build dir/name into out (NUL-terminated). */
void sd_file_make_path(char *out, size_t out_len, const char *dir, const char *name);

/** Scan a directory for files with the given extension (e.g. ".txt"). */
int sd_scan_files(const char *dir, const char *ext,
                  sd_file_entry_t *out, int max_count);

/** List all files and directories under dir (non-recursive). Directories first. */
int sd_scan_dir_entries(const char *dir, sd_file_entry_t *out, int max_count);

/**
 * List all entries; grows via a count+malloc pass (no incremental realloc).
 * Caller must free(*out). On empty/failure *out is NULL.
 */
int sd_scan_dir_entries_alloc(const char *dir, sd_file_entry_t **out);

/**
 * Like sd_scan_files, heap-allocated. Caller must free(*out).
 */
int sd_scan_files_alloc(const char *dir, const char *ext, sd_file_entry_t **out);
