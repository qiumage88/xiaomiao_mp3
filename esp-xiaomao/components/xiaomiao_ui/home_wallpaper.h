#pragma once

#include "lvgl.h"

#include <stdbool.h>

#define HOME_WALLPAPER_W  160
#define HOME_WALLPAPER_H  128

/** Built-in default wallpaper (cute anime mascot). */
extern const lv_img_dsc_t home_wallpaper_default;

/**
 * Active wallpaper source.
 * Prefs path or first RGB565 .bin under /sdcard/wallpaper (160x128), else embedded default.
 */
const lv_img_dsc_t *home_wallpaper_get(void);

/** Re-read prefs / SD and refresh cached wallpaper pixels. */
void home_wallpaper_reload(void);

/**
 * Attach wallpaper + soft scrim as the bottom layer of a screen.
 * Call once right after creating the screen object (before content).
 * Makes the screen background transparent so the art shows through.
 */
void ui_wallpaper_attach(lv_obj_t *scr);

/** Update wallpaper image already attached to scr (after prefs change). */
void ui_wallpaper_refresh(lv_obj_t *scr);

/**
 * Set SD RGB565 .bin as active wallpaper and persist path.
 * Returns true on success.
 */
bool home_wallpaper_set_path(const char *path);
