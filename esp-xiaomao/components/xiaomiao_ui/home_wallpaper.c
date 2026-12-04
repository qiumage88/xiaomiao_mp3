#include "home_wallpaper.h"

#include "app_prefs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sd_io.h"
#include "xiaomiao_board.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "wallpaper";

#define WALLPAPER_BYTES  ((size_t)HOME_WALLPAPER_W * (size_t)HOME_WALLPAPER_H * 2u)

static const lv_img_dsc_t *s_active = &home_wallpaper_default;
static uint8_t *s_sd_pixels;
static lv_img_dsc_t s_sd_dsc;
static char s_loaded_path[APP_WALLPAPER_PATH_MAX];

static void *wallpaper_alloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        p = heap_caps_malloc(n, MALLOC_CAP_DEFAULT);
    }
    return p;
}

static void wallpaper_free_sd(void)
{
    if (s_sd_pixels) {
        heap_caps_free(s_sd_pixels);
        s_sd_pixels = NULL;
    }
    memset(&s_sd_dsc, 0, sizeof(s_sd_dsc));
    s_loaded_path[0] = '\0';
}

static bool path_is_bin(const char *path)
{
    size_t n;
    if (!path || !path[0]) {
        return false;
    }
    n = strlen(path);
    return n >= 4 && (strcmp(path + n - 4, ".bin") == 0 || strcmp(path + n - 4, ".BIN") == 0);
}

static bool load_bin_file(const char *path)
{
    struct stat st;
    FILE *f;
    size_t got;

    if (!path_is_bin(path)) {
        return false;
    }
    if (sd_io_stat(path, &st) != 0 || st.st_size != (off_t)WALLPAPER_BYTES) {
        ESP_LOGW(TAG, "skip wallpaper (need %u-byte RGB565 bin): %s",
                 (unsigned)WALLPAPER_BYTES, path);
        return false;
    }

    /* Already loaded this file. */
    if (s_sd_pixels && s_loaded_path[0] && strcmp(s_loaded_path, path) == 0) {
        s_active = &s_sd_dsc;
        return true;
    }

    if (!s_sd_pixels) {
        s_sd_pixels = (uint8_t *)wallpaper_alloc(WALLPAPER_BYTES);
        if (!s_sd_pixels) {
            ESP_LOGE(TAG, "no mem for wallpaper (%u bytes)", (unsigned)WALLPAPER_BYTES);
            return false;
        }
    }

    f = sd_io_fopen(path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "open failed: %s", path);
        return false;
    }
    got = sd_io_fread(s_sd_pixels, 1, WALLPAPER_BYTES, f);
    sd_io_fclose(f);
    if (got != WALLPAPER_BYTES) {
        ESP_LOGW(TAG, "short read %u/%u: %s", (unsigned)got, (unsigned)WALLPAPER_BYTES, path);
        return false;
    }

    s_sd_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    s_sd_dsc.header.always_zero = 0;
    s_sd_dsc.header.reserved = 0;
    s_sd_dsc.header.w = HOME_WALLPAPER_W;
    s_sd_dsc.header.h = HOME_WALLPAPER_H;
    s_sd_dsc.data_size = WALLPAPER_BYTES;
    s_sd_dsc.data = s_sd_pixels;

    strncpy(s_loaded_path, path, sizeof(s_loaded_path) - 1);
    s_loaded_path[sizeof(s_loaded_path) - 1] = '\0';
    s_active = &s_sd_dsc;
    ESP_LOGI(TAG, "loaded SD wallpaper: %s", path);
    return true;
}

/** Prefer prefs path; else first *.bin under /sdcard/wallpaper. */
static bool pick_sd_wallpaper(char *out, size_t out_len)
{
    DIR *dir;
    struct dirent *ent;
    char candidate[APP_WALLPAPER_PATH_MAX];

    if (!out || out_len == 0) {
        return false;
    }
    out[0] = '\0';

    app_prefs_wallpaper_get(out, out_len);
    if (out[0] && path_is_bin(out)) {
        return true;
    }

    dir = sd_io_opendir(XIAOMIAO_WALLPAPER_DIR);
    if (!dir) {
        out[0] = '\0';
        return false;
    }

    candidate[0] = '\0';
    while ((ent = sd_io_readdir(dir)) != NULL) {
        size_t n;
        if (!ent->d_name[0] || ent->d_name[0] == '.') {
            continue;
        }
        n = strlen(ent->d_name);
        if (n < 4 || n > 64) {
            continue;
        }
        if (strcmp(ent->d_name + n - 4, ".bin") != 0 && strcmp(ent->d_name + n - 4, ".BIN") != 0) {
            continue;
        }
        if (snprintf(candidate, sizeof(candidate), "%s/%s",
                     XIAOMIAO_WALLPAPER_DIR, ent->d_name) >= (int)sizeof(candidate)) {
            continue;
        }
        /* Keep lexicographically first so choice is stable. */
        if (out[0] == '\0' || strcmp(candidate, out) < 0) {
            strncpy(out, candidate, out_len - 1);
            out[out_len - 1] = '\0';
        }
    }
    sd_io_closedir(dir);
    return out[0] != '\0';
}

const lv_img_dsc_t *home_wallpaper_get(void)
{
    return s_active ? s_active : &home_wallpaper_default;
}

void home_wallpaper_reload(void)
{
    char path[APP_WALLPAPER_PATH_MAX];

    if (!pick_sd_wallpaper(path, sizeof(path))) {
        wallpaper_free_sd();
        s_active = &home_wallpaper_default;
        return;
    }

    if (load_bin_file(path)) {
        return;
    }

    wallpaper_free_sd();
    s_active = &home_wallpaper_default;
}

bool home_wallpaper_set_path(const char *path)
{
    if (!path || !path[0] || !path_is_bin(path)) {
        return false;
    }
    if (!load_bin_file(path)) {
        return false;
    }
    app_prefs_wallpaper_set(path);
    return true;
}

void ui_wallpaper_refresh(lv_obj_t *scr)
{
    if (!scr) {
        return;
    }
    home_wallpaper_reload();
    lv_obj_t *wp = lv_obj_get_child(scr, 0);
    if (wp && lv_obj_check_type(wp, &lv_img_class)) {
        lv_img_set_src(wp, home_wallpaper_get());
        lv_obj_invalidate(wp);
    }
}

void ui_wallpaper_attach(lv_obj_t *scr)
{
    if (!scr) {
        return;
    }

    home_wallpaper_reload();

    /* Let wallpaper show; theme bg color is kept only as a fallback if img fails. */
    lv_obj_set_style_bg_opa(scr, LV_OPA_TRANSP, 0);

    const lv_coord_t w = LV_HOR_RES;
    const lv_coord_t h = LV_VER_RES;

    lv_obj_t *wp = lv_img_create(scr);
    lv_img_set_src(wp, home_wallpaper_get());
    lv_obj_set_size(wp, HOME_WALLPAPER_W, HOME_WALLPAPER_H);
    lv_obj_set_pos(wp, 0, 0);
    lv_obj_clear_flag(wp, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(wp, 0);

    lv_obj_t *scrim = lv_obj_create(scr);
    lv_obj_set_size(scrim, w, h);
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_30, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    lv_obj_set_style_radius(scrim, 0, 0);
    lv_obj_set_style_pad_all(scrim, 0, 0);
    lv_obj_clear_flag(scrim, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(scrim, 1);
}
