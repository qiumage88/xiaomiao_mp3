/**
 * @file lv_port_fs.c
 * @brief LVGL FS letter 'S' → /sdcard via SPI-locked sd_io (shared with music).
 */
#include "lv_port_fs.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "lvgl.h"
#include "sd_io.h"
#include "xiaomiao_board.h"

static const char *TAG = "lv_port_fs";

#if LV_USE_FS_POSIX
#error "Disable LV_USE_FS_POSIX — use SPI-locked sd_io driver in lv_port_fs.c"
#endif

#define LV_SD_LETTER 'S'

static void make_abs_path(char *out, size_t out_len, const char *path)
{
    if (!path || !path[0] || strcmp(path, "/") == 0) {
        snprintf(out, out_len, "%s", XIAOMIAO_SD_MOUNT_POINT);
        return;
    }
    if (path[0] == '/') {
        snprintf(out, out_len, "%s%s", XIAOMIAO_SD_MOUNT_POINT, path);
    } else {
        snprintf(out, out_len, "%s/%s", XIAOMIAO_SD_MOUNT_POINT, path);
    }
}

static void *fs_open(lv_fs_drv_t *drv, const char *path, lv_fs_mode_t mode)
{
    LV_UNUSED(drv);
    const char *flags = "rb";
    if (mode == LV_FS_MODE_WR) {
        flags = "wb";
    } else if (mode == (LV_FS_MODE_RD | LV_FS_MODE_WR)) {
        flags = "rb+";
    }

    char abs[LV_FS_MAX_PATH_LENGTH];
    make_abs_path(abs, sizeof(abs), path);
    return sd_io_fopen(abs, flags);
}

static lv_fs_res_t fs_close(lv_fs_drv_t *drv, void *file_p)
{
    LV_UNUSED(drv);
    sd_io_fclose((FILE *)file_p);
    return LV_FS_RES_OK;
}

static lv_fs_res_t fs_read(lv_fs_drv_t *drv, void *file_p, void *buf, uint32_t btr, uint32_t *br)
{
    LV_UNUSED(drv);
    *br = (uint32_t)sd_io_fread(buf, 1, btr, (FILE *)file_p);
    return LV_FS_RES_OK;
}

static lv_fs_res_t fs_write(lv_fs_drv_t *drv, void *file_p, const void *buf, uint32_t btw, uint32_t *bw)
{
    LV_UNUSED(drv);
    *bw = (uint32_t)sd_io_fwrite(buf, 1, btw, (FILE *)file_p);
    return LV_FS_RES_OK;
}

static lv_fs_res_t fs_seek(lv_fs_drv_t *drv, void *file_p, uint32_t pos, lv_fs_whence_t whence)
{
    LV_UNUSED(drv);
    int w = SEEK_SET;
    if (whence == LV_FS_SEEK_CUR) {
        w = SEEK_CUR;
    } else if (whence == LV_FS_SEEK_END) {
        w = SEEK_END;
    }
    return sd_io_fseek((FILE *)file_p, (long)pos, w) == 0 ? LV_FS_RES_OK : LV_FS_RES_FS_ERR;
}

static lv_fs_res_t fs_tell(lv_fs_drv_t *drv, void *file_p, uint32_t *pos_p)
{
    LV_UNUSED(drv);
    long p = sd_io_ftell((FILE *)file_p);
    if (p < 0) {
        return LV_FS_RES_FS_ERR;
    }
    *pos_p = (uint32_t)p;
    return LV_FS_RES_OK;
}

static void *fs_dir_open(lv_fs_drv_t *drv, const char *path)
{
    LV_UNUSED(drv);
    char abs[LV_FS_MAX_PATH_LENGTH];
    make_abs_path(abs, sizeof(abs), path);
    return sd_io_opendir(abs);
}

static lv_fs_res_t fs_dir_read(lv_fs_drv_t *drv, void *rddir_p, char *fn)
{
    LV_UNUSED(drv);
    struct dirent *ent;
    do {
        ent = sd_io_readdir((DIR *)rddir_p);
        if (!ent) {
            fn[0] = '\0';
            return LV_FS_RES_OK;
        }
    } while (ent->d_name[0] == '.');

    if (ent->d_type == DT_DIR) {
        fn[0] = '/';
        strncpy(fn + 1, ent->d_name, LV_FS_MAX_FN_LENGTH - 2);
        fn[LV_FS_MAX_FN_LENGTH - 1] = '\0';
    } else {
        strncpy(fn, ent->d_name, LV_FS_MAX_FN_LENGTH - 1);
        fn[LV_FS_MAX_FN_LENGTH - 1] = '\0';
    }
    return LV_FS_RES_OK;
}

static lv_fs_res_t fs_dir_close(lv_fs_drv_t *drv, void *rddir_p)
{
    LV_UNUSED(drv);
    sd_io_closedir((DIR *)rddir_p);
    return LV_FS_RES_OK;
}

void lv_port_fs_init(void)
{
    static lv_fs_drv_t drv;
    lv_fs_drv_init(&drv);
    drv.letter = LV_SD_LETTER;
    drv.open_cb = fs_open;
    drv.close_cb = fs_close;
    drv.read_cb = fs_read;
    drv.write_cb = fs_write;
    drv.seek_cb = fs_seek;
    drv.tell_cb = fs_tell;
    drv.dir_open_cb = fs_dir_open;
    drv.dir_read_cb = fs_dir_read;
    drv.dir_close_cb = fs_dir_close;
    lv_fs_drv_register(&drv);
    ESP_LOGI(TAG, "LVGL FS %c: -> %s (SPI-locked)", LV_SD_LETTER, XIAOMIAO_SD_MOUNT_POINT);
}
