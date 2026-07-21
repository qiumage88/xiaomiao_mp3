#include "sd_file_util.h"

#include "sd_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "xiaomiao_board.h"

static const char *TAG = "sd_file";

void sd_file_make_path(char *out, size_t out_len, const char *dir, const char *name)
{
    if (!out || out_len == 0) {
        return;
    }
    if (!dir || !name) {
        out[0] = '\0';
        return;
    }
    int n = snprintf(out, out_len, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= out_len) {
        out[out_len - 1] = '\0';
    }
}

static bool ext_matches(const char *name, const char *ext)
{
    size_t name_len = strlen(name);
    size_t ext_len = strlen(ext);
    if (name_len < ext_len) {
        return false;
    }
    return strcasecmp(name + name_len - ext_len, ext) == 0;
}

static void fill_entry(sd_file_entry_t *e, const char *dir, const char *name)
{
    char path[SD_FILE_PATH_MAX];

    memset(e, 0, sizeof(*e));
    strncpy(e->name, name, sizeof(e->name) - 1);
    e->name[sizeof(e->name) - 1] = '\0';

    sd_file_make_path(path, sizeof(path), dir, name);

    struct stat st;
    if (sd_io_stat(path, &st) == 0) {
        e->is_dir = S_ISDIR(st.st_mode);
        e->size = e->is_dir ? 0 : (uint32_t)st.st_size;
    } else if (name[0] != '\0') {
        /* Fallback when d_type was used without a successful stat. */
    }
}

static void fill_entry_from_dirent(sd_file_entry_t *e, const char *dir,
                                  const struct dirent *ent)
{
    memset(e, 0, sizeof(*e));
    strncpy(e->name, ent->d_name, sizeof(e->name) - 1);
    e->name[sizeof(e->name) - 1] = '\0';

#if defined(DT_DIR) && defined(DT_REG) && defined(DT_UNKNOWN)
    if (ent->d_type == DT_DIR) {
        e->is_dir = true;
        e->size = 0;
        return;
    }
    if (ent->d_type == DT_REG) {
        e->is_dir = false;
        /* Size filled lazily / via stat when needed; keep 0 for list. */
        char path[SD_FILE_PATH_MAX];
        sd_file_make_path(path, sizeof(path), dir, ent->d_name);
        struct stat st;
        if (sd_io_stat(path, &st) == 0) {
            e->size = (uint32_t)st.st_size;
        }
        return;
    }
#endif
    fill_entry(e, dir, ent->d_name);
}

static void partition_dirs_first(sd_file_entry_t *entries, int total)
{
    int left = 0;
    int right = total - 1;
    while (left < right) {
        while (left < right && entries[left].is_dir) {
            left++;
        }
        while (left < right && !entries[right].is_dir) {
            right--;
        }
        if (left < right) {
            sd_file_entry_t swap = entries[left];
            entries[left] = entries[right];
            entries[right] = swap;
            left++;
            right--;
        }
    }
}

static int count_dir_entries(const char *dir)
{
    DIR *d = sd_io_opendir(dir);
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *ent;
    while ((ent = sd_io_readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        n++;
    }
    sd_io_closedir(d);
    return n;
}

static int count_dir_ext(const char *dir, const char *ext)
{
    DIR *d = sd_io_opendir(dir);
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *ent;
    while ((ent = sd_io_readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        if (!ext_matches(ent->d_name, ext)) {
            continue;
        }
#if defined(DT_DIR)
        if (ent->d_type == DT_DIR) {
            continue;
        }
#endif
        n++;
    }
    sd_io_closedir(d);
    return n;
}

static int scan_dir_ext(const char *dir, const char *ext,
                        sd_file_entry_t *out, int max_count)
{
    DIR *d = sd_io_opendir(dir);
    if (!d) {
        return 0;
    }

    int count = 0;
    struct dirent *ent;
    while ((ent = sd_io_readdir(d)) != NULL && count < max_count) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        if (!ext_matches(ent->d_name, ext)) {
            continue;
        }

        fill_entry_from_dirent(&out[count], dir, ent);
        if (out[count].is_dir) {
            continue;
        }
        count++;
    }
    sd_io_closedir(d);
    return count;
}

int sd_scan_files(const char *dir, const char *ext,
                  sd_file_entry_t *out, int max_count)
{
    if (!dir || !ext || !out || max_count <= 0) {
        return 0;
    }

    int count = scan_dir_ext(dir, ext, out, max_count);
    if (count > 0) {
        ESP_LOGI(TAG, "Found %d %s files in %s", count, ext, dir);
        return count;
    }

    if (strcmp(dir, XIAOMIAO_SD_MOUNT_POINT) != 0) {
        count = scan_dir_ext(XIAOMIAO_SD_MOUNT_POINT, ext, out, max_count);
        if (count > 0) {
            ESP_LOGI(TAG, "Found %d %s files in SD root", count, ext);
        }
    }
    return count;
}

int sd_scan_dir_entries(const char *dir, sd_file_entry_t *out, int max_count)
{
    if (!dir || !out || max_count <= 0) {
        return 0;
    }

    DIR *d = sd_io_opendir(dir);
    if (!d) {
        ESP_LOGW(TAG, "Cannot open %s", dir);
        return 0;
    }

    int total = 0;
    struct dirent *ent;
    while ((ent = sd_io_readdir(d)) != NULL && total < max_count) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        fill_entry_from_dirent(&out[total], dir, ent);
        total++;
    }
    sd_io_closedir(d);

    if (total > 0) {
        partition_dirs_first(out, total);
    }

    ESP_LOGI(TAG, "Listed %d entries in %s", total, dir);
    return total;
}

int sd_scan_dir_entries_alloc(const char *dir, sd_file_entry_t **out)
{
    if (!dir || !out) {
        return 0;
    }
    *out = NULL;

    int needed = count_dir_entries(dir);
    if (needed <= 0) {
        return 0;
    }

    sd_file_entry_t *entries =
        (sd_file_entry_t *)calloc((size_t)needed, sizeof(*entries));
    if (!entries) {
        ESP_LOGW(TAG, "OOM listing %s (%d entries)", dir, needed);
        return 0;
    }

    DIR *d = sd_io_opendir(dir);
    if (!d) {
        free(entries);
        ESP_LOGW(TAG, "Cannot open %s", dir);
        return 0;
    }

    int total = 0;
    struct dirent *ent;
    while ((ent = sd_io_readdir(d)) != NULL && total < needed) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        fill_entry_from_dirent(&entries[total], dir, ent);
        total++;
    }
    sd_io_closedir(d);

    if (total <= 0) {
        free(entries);
        return 0;
    }

    partition_dirs_first(entries, total);
    *out = entries;
    ESP_LOGI(TAG, "Listed %d entries in %s (alloc)", total, dir);
    return total;
}

static int scan_dir_ext_alloc(const char *dir, const char *ext, sd_file_entry_t **out)
{
    *out = NULL;
    int needed = count_dir_ext(dir, ext);
    if (needed <= 0) {
        return 0;
    }

    sd_file_entry_t *entries =
        (sd_file_entry_t *)calloc((size_t)needed, sizeof(*entries));
    if (!entries) {
        ESP_LOGW(TAG, "OOM scanning %s (%d)", dir, needed);
        return 0;
    }

    int count = scan_dir_ext(dir, ext, entries, needed);
    if (count <= 0) {
        free(entries);
        return 0;
    }

    *out = entries;
    return count;
}

int sd_scan_files_alloc(const char *dir, const char *ext, sd_file_entry_t **out)
{
    if (!dir || !ext || !out) {
        return 0;
    }
    *out = NULL;

    int count = scan_dir_ext_alloc(dir, ext, out);
    if (count > 0) {
        ESP_LOGI(TAG, "Found %d %s files in %s (alloc)", count, ext, dir);
        return count;
    }

    if (strcmp(dir, XIAOMIAO_SD_MOUNT_POINT) != 0) {
        count = scan_dir_ext_alloc(XIAOMIAO_SD_MOUNT_POINT, ext, out);
        if (count > 0) {
            ESP_LOGI(TAG, "Found %d %s files in SD root (alloc)", count, ext);
        }
    }
    return count;
}
