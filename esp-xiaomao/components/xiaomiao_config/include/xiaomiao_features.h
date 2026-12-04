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
/** Daily flashcards (SD vocab TSV files). */
#define XIAOMIAO_FEATURE_VOCAB       1
/** Daily Chinese idioms (成语斩). */
#define XIAOMIAO_FEATURE_IDIOM       1
/** Daily Tang/Song poems (诗词斩). */
#define XIAOMIAO_FEATURE_POEM        1
/** MIDI player + SF2 soundfonts from SD. */
#define XIAOMIAO_FEATURE_MIDI        1
/** Virtual pet raising (time-based care). */
#define XIAOMIAO_FEATURE_PET         1

#if XIAOMIAO_FEATURE_VOCAB || XIAOMIAO_FEATURE_IDIOM || XIAOMIAO_FEATURE_POEM
#define XIAOMIAO_FEATURE_DAILY_CUT   1
#else
#define XIAOMIAO_FEATURE_DAILY_CUT   0
#endif

/* ---- Subsystems ---- */
#define XIAOMIAO_FEATURE_AUDIO       1
#define XIAOMIAO_FEATURE_BLUETOOTH   1
#define XIAOMIAO_FEATURE_I18N        1
#define XIAOMIAO_FEATURE_THEMES      1
/** Chinese TTS (ebook read-aloud). Disabled — use SD recite MP3s instead. */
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
