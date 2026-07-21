#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_LANG_ZH = 0,
    APP_LANG_EN,
} app_lang_t;

typedef enum {
    APP_DISPLAY_NORMAL = 0,
    APP_DISPLAY_COMPACT,
} app_display_mode_t;

typedef enum {
    APP_TXT_ENC_UTF8 = 0,
    APP_TXT_ENC_GBK,
} app_txt_encoding_t;

void app_prefs_init(void);
void app_prefs_load(void);

app_lang_t app_prefs_get_lang(void);
void app_prefs_set_lang(app_lang_t lang);

app_display_mode_t app_prefs_get_display(void);
void app_prefs_set_display(app_display_mode_t mode);

uint8_t app_prefs_get_theme(void);
void app_prefs_set_theme(uint8_t theme);

int app_prefs_get_tz_offset_min(void);
void app_prefs_set_tz_offset_min(int minutes);

app_txt_encoding_t app_prefs_get_txt_encoding(void);
void app_prefs_set_txt_encoding(app_txt_encoding_t enc);

/** Auto blank (息屏) enable. */
bool app_prefs_get_idle_blank(void);
void app_prefs_set_idle_blank(bool enabled);

/** Idle blank timeout in seconds (5..600). */
uint16_t app_prefs_get_idle_sec(void);
void app_prefs_set_idle_sec(uint16_t sec);

/** Auto key-lock idle timeout in seconds; 0 = off. */
uint16_t app_prefs_get_key_lock_sec(void);
void app_prefs_set_key_lock_sec(uint16_t sec);

/** Backlight brightness percent (1..100). */
uint8_t app_prefs_get_brightness(void);
void app_prefs_set_brightness(uint8_t percent);

/** Ebook: resume offset for a book basename (e.g. "foo.txt"). */
uint32_t app_prefs_ebook_get_progress(const char *name);
void app_prefs_ebook_set_progress(const char *name, uint32_t offset);

/** Ebook bookmark for a book basename. Returns false if none. */
bool app_prefs_ebook_get_bookmark(const char *name, uint32_t *offset_out);
void app_prefs_ebook_set_bookmark(const char *name, uint32_t offset);
void app_prefs_ebook_clear_bookmark(const char *name);
