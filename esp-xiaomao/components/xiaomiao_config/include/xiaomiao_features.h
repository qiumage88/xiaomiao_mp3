#pragma once

/**
 * XiaoMiao feature switches — set to 0 to exclude a module from build/runtime.
 * Each component should guard its code with these macros.
 */

/* ---- UI pages ---- */
#define XIAOMIAO_FEATURE_HOME        1
#define XIAOMIAO_FEATURE_MENU        1
#define XIAOMIAO_FEATURE_MUSIC       1
#define XIAOMIAO_FEATURE_SETTINGS    1
#define XIAOMIAO_FEATURE_SENSORS     1
#define XIAOMIAO_FEATURE_ABOUT       1
#define XIAOMIAO_FEATURE_EBOOK       1
#define XIAOMIAO_FEATURE_FILES       1

/* ---- Subsystems ---- */
#define XIAOMIAO_FEATURE_AUDIO       1
#define XIAOMIAO_FEATURE_BLUETOOTH   1
#define XIAOMIAO_FEATURE_I18N        1
#define XIAOMIAO_FEATURE_THEMES      1
/** Chinese TTS: set to 1 for full xiaoxin voice in PSRAM (needs 16MB Flash + SPIRAM + assets). */
#define XIAOMIAO_FEATURE_TTS         0

/* Derived helpers */
#if XIAOMIAO_FEATURE_MUSIC
#define XIAOMIAO_FEATURE_MUSIC_UI    1
#else
#define XIAOMIAO_FEATURE_MUSIC_UI    0
#endif

#if XIAOMIAO_FEATURE_AUDIO && XIAOMIAO_FEATURE_BLUETOOTH
#define XIAOMIAO_FEATURE_BT_AUDIO    1
#else
#define XIAOMIAO_FEATURE_BT_AUDIO    0
#endif
