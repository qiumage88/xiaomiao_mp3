#include "pages_register.h"

#include "page_manager.h"
#include "xiaomiao_features.h"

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
#include "sd_required_page.h"
#if XIAOMIAO_FEATURE_MUSIC_UI
#include "list_page.h"
#include "lvgl.h"
#include "player_page.h"
#endif

static uint32_t pages_default_start(void)
{
#if XIAOMIAO_FEATURE_HOME
    return PAGE_HOME;
#elif XIAOMIAO_FEATURE_MENU
    return PAGE_MENU;
#elif XIAOMIAO_FEATURE_MUSIC
    return PAGE_PLAYER;
#elif XIAOMIAO_FEATURE_SETTINGS
    return PAGE_SETTINGS;
#elif XIAOMIAO_FEATURE_SENSORS
    return PAGE_SENSORS;
#elif XIAOMIAO_FEATURE_ABOUT
    return PAGE_ABOUT;
#elif XIAOMIAO_FEATURE_EBOOK
    return PAGE_EBOOK;
#elif XIAOMIAO_FEATURE_FILES
    return PAGE_FILES;
#elif XIAOMIAO_FEATURE_VOCAB
    return PAGE_VOCAB;
#else
    return PAGE_NONE;
#endif
}

#if XIAOMIAO_FEATURE_MUSIC_UI
static const lv_font_t *music_page_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    return &lv_font_simsun_12_cjk;
#elif LV_FONT_SIMSUN_16_CJK
    return &lv_font_simsun_16_cjk;
#else
    return &lv_font_montserrat_12;
#endif
}
#endif

/** Build hot pages eagerly; cold pages only stash font (create on enter). */
void pages_register_all(void)
{
#if XIAOMIAO_FEATURE_HOME
    home_page_build();
    page_manager_register(PAGE_HOME, &page_home_interface);
#endif
#if XIAOMIAO_FEATURE_MENU
    menu_page_build();
    page_manager_register(PAGE_MENU, &page_menu_interface);
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI
    /* Hot: stay resident for fast Player ↔ List. */
    player_page_build(music_page_font());
    list_page_build(music_page_font());
    page_manager_register(PAGE_PLAYER, &page_player_interface);
    page_manager_register(PAGE_LIST, &page_list_interface);
#endif
#if XIAOMIAO_FEATURE_SETTINGS
    /* Cold: UI created on enter, destroyed on exit. */
    settings_page_build();
    page_manager_register(PAGE_SETTINGS, &page_settings_interface);
#if XIAOMIAO_FEATURE_BT_AUDIO
    bluetooth_page_build();
    page_manager_register(PAGE_BLUETOOTH, &page_bluetooth_interface);
#endif
#if XIAOMIAO_FEATURE_VOCAB
    vocab_settings_page_build();
    page_manager_register(PAGE_VOCAB_SETTINGS, &page_vocab_settings_interface);
#endif
#endif
#if XIAOMIAO_FEATURE_SENSORS
    sensors_page_build();
    page_manager_register(PAGE_SENSORS, &page_sensors_interface);
#endif
#if XIAOMIAO_FEATURE_ABOUT
    about_page_build();
    page_manager_register(PAGE_ABOUT, &page_about_interface);
#endif
#if XIAOMIAO_FEATURE_EBOOK
    ebook_page_build();
    page_manager_register(PAGE_EBOOK, &page_ebook_interface);
#endif
#if XIAOMIAO_FEATURE_FILES
    files_page_build();
    page_manager_register(PAGE_FILES, &page_files_interface);
#endif
#if XIAOMIAO_FEATURE_DAILY_CUT
    daily_cut_page_build();
    page_manager_register(PAGE_DAILY_CUT, &page_daily_cut_interface);
#endif
#if XIAOMIAO_FEATURE_VOCAB
    vocab_page_build();
    page_manager_register(PAGE_VOCAB, &page_vocab_interface);
#endif
#if XIAOMIAO_FEATURE_IDIOM
    idiom_page_build();
    page_manager_register(PAGE_IDIOM, &page_idiom_interface);
#endif
#if XIAOMIAO_FEATURE_POEM
    poem_page_build();
    page_manager_register(PAGE_POEM, &page_poem_interface);
#endif
#if XIAOMIAO_FEATURE_MIDI
    midi_page_build();
    page_manager_register(PAGE_MIDI, &page_midi_interface);
#endif
#if XIAOMIAO_FEATURE_PET
    pet_page_build();
    page_manager_register(PAGE_PET, &page_pet_interface);
#endif

    sd_required_page_build();
    page_manager_register(PAGE_SD_REQUIRED, &page_sd_required_interface);

    page_manager_set_start_page(pages_default_start());
    page_manager_init();
    page_manager_loop();
}
