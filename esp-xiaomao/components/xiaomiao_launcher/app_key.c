#include "app_key.h"

#include "lvgl.h"
#include "page_manager.h"
#include "xiaomiao_features.h"

#include "sd_required_page.h"

#if XIAOMIAO_FEATURE_HOME
#include "home_page.h"
#endif
#if XIAOMIAO_FEATURE_MENU
#include "menu_page.h"
#endif
#if XIAOMIAO_FEATURE_SETTINGS
#include "settings_page.h"
#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bluetooth_page.h"
#endif
#endif
#if XIAOMIAO_FEATURE_SENSORS
#include "sensors_page.h"
#endif
#if XIAOMIAO_FEATURE_ABOUT
#include "about_page.h"
#endif
#if XIAOMIAO_FEATURE_EBOOK
#include "ebook_page.h"
#endif
#if XIAOMIAO_FEATURE_FILES
#include "files_page.h"
#endif
#if XIAOMIAO_FEATURE_VOCAB
#include "vocab_page.h"
#include "vocab_settings_page.h"
#endif
#if XIAOMIAO_FEATURE_DAILY_CUT
#include "daily_cut_page.h"
#endif
#if XIAOMIAO_FEATURE_IDIOM
#include "idiom_page.h"
#endif
#if XIAOMIAO_FEATURE_POEM
#include "poem_page.h"
#endif
#if XIAOMIAO_FEATURE_MIDI
#include "midi_page.h"
#endif
#if XIAOMIAO_FEATURE_PET
#include "pet_page.h"
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI
#include "list_page.h"
#include "player_page.h"
#endif

void app_key_dispatch(uint32_t key)
{
    switch (page_get_current()) {
#if XIAOMIAO_FEATURE_HOME
    case PAGE_HOME:
        home_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_MENU
    case PAGE_MENU:
        menu_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_SETTINGS
    case PAGE_SETTINGS:
        settings_page_on_key(key);
        return;
#if XIAOMIAO_FEATURE_BT_AUDIO
    case PAGE_BLUETOOTH:
        bluetooth_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_VOCAB
    case PAGE_VOCAB_SETTINGS:
        vocab_settings_page_on_key(key);
        return;
#endif
#endif
#if XIAOMIAO_FEATURE_SENSORS
    case PAGE_SENSORS:
        sensors_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_ABOUT
    case PAGE_ABOUT:
        about_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_EBOOK
    case PAGE_EBOOK:
        ebook_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_FILES
    case PAGE_FILES:
        files_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_VOCAB
    case PAGE_VOCAB:
        vocab_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_DAILY_CUT
    case PAGE_DAILY_CUT:
        daily_cut_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_IDIOM
    case PAGE_IDIOM:
        idiom_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_POEM
    case PAGE_POEM:
        poem_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_MIDI
    case PAGE_MIDI:
        midi_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_PET
    case PAGE_PET:
        pet_page_on_key(key);
        return;
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI
    case PAGE_LIST:
        list_page_on_key(key);
        return;
    case PAGE_PLAYER:
        player_page_on_key(key);
        return;
#endif
    case PAGE_SD_REQUIRED:
        sd_required_page_on_key(key);
        return;
    default:
        break;
    }
}
