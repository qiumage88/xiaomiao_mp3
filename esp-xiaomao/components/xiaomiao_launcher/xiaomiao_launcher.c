#include "xiaomiao_launcher.h"

#include "nvs_flash.h"
#include <sys/lock.h>

#include "adc_sensors.h"
#include "app_key.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "backlight.h"
#include "board_sleep.h"
#include "board_spi.h"
#include "board_time.h"
#include "cpu_power.h"
#include "disp_idle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "key_lock.h"
#include "lvgl.h"
#include "lv_port_disp.h"
#include "lv_port_fs.h"
#include "lv_port_indev.h"
#include "apps_music.h"
#if XIAOMIAO_FEATURE_MIDI
#include "midi.h"
#endif
#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI
#include "list_page.h"
#include "player_page.h"
#endif
#include "page_manager.h"
#include "pages_register.h"
#include "sd_card.h"
#include "st7735.h"
#include "ui_theme.h"
#include "xiaomiao_board.h"
#include "xiaomiao_features.h"
#if XIAOMIAO_FEATURE_TTS
#include "xiaomiao_tts.h"
#endif

static const char *TAG = "launcher";

static st7735_t s_lcd;
static _lock_t s_lvgl_lock;

static void log_heap(const char *where);

#define LVGL_TICK_MS          2
#define LVGL_TASK_STACK       (8 * 1024)
#define LVGL_TASK_PRIO        5
#define LVGL_TASK_CORE        1

static void lvgl_tick_cb(void *arg)
{
    LV_UNUSED(arg);
    lv_tick_inc(LVGL_TICK_MS);
}

static void heap_timer_cb(void *arg)
{
    LV_UNUSED(arg);
    log_heap("tick");
}

void app_ui_init(void)
{
    pages_register_all();
}

/** True while audio/BT should keep the CPU awake (no light sleep). */
static bool system_busy_for_sleep(void)
{
#if XIAOMIAO_FEATURE_MUSIC
    if (apps_music_is_playing()) {
        return true;
    }
#endif
#if XIAOMIAO_FEATURE_MIDI
    if (midi_is_practicing()) {
        return true;
    }
    if (midi_is_playing() && !midi_is_paused()) {
        return true;
    }
#endif
#if XIAOMIAO_FEATURE_TTS
    if (xiaomiao_tts_is_playing()) {
        return true;
    }
#endif
#if XIAOMIAO_FEATURE_BT_AUDIO
    /* Classic BT stays radio-active; skip sleep while linked. */
    if (bt_a2dp_is_connected()) {
        return true;
    }
#endif
    return false;
}

static void lvgl_task(void *arg)
{
    LV_UNUSED(arg);

    _lock_acquire(&s_lvgl_lock);
    app_ui_init();
    _lock_release(&s_lvgl_lock);
    ESP_LOGI(TAG, "UI ready");

    uint32_t delay_ms;
    while (1) {
        uint32_t key;
        bool was_blanked;

        /* Poll GPIO before LVGL flush — playback SD reads can block SPI/refr. */
        lv_port_indev_poll();

        _lock_acquire(&s_lvgl_lock);
        page_manager_loop();
#if XIAOMIAO_FEATURE_MUSIC_UI
        if (apps_music_take_track_finished()) {
            /* Only refresh the visible page — avoid list SD fill_page under BT. */
            uint32_t cur = page_get_current();
            if (cur == PAGE_PLAYER) {
                player_page_sync();
            } else if (cur == PAGE_LIST) {
                list_page_sync();
            }
        }
#endif
        delay_ms = lv_timer_handler();
        key = lv_port_indev_take_pending_key();
        was_blanked = disp_idle_is_blanked();
        if (key_lock_is_locked()) {
            if (key) {
                /* Wake + tip; only long-press A unlocks (polled in key_lock_tick). */
                disp_idle_on_activity();
                key_lock_on_locked_key();
            }
            if (key_lock_tick()) {
                disp_idle_on_activity();
            }
        } else if (key) {
            disp_idle_on_activity();
            key_lock_on_activity();
            /* First key after blank only wakes the screen. */
            if (!was_blanked) {
                app_key_dispatch(key);
            }
        } else {
            key_lock_tick();
        }
        disp_idle_tick();
        _lock_release(&s_lvgl_lock);

        const bool blanked = disp_idle_is_blanked();
        board_sleep_tick(blanked, system_busy_for_sleep());

        if (blanked) {
            delay_ms = 200;
        } else {
            if (delay_ms > 500) {
                delay_ms = 500;
            }
            if (delay_ms < 5) {
                delay_ms = 5;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

static void log_heap(const char *where)
{
    ESP_LOGI(TAG, "%s: free=%lu largest=%lu min=%lu dma_free=%lu dma_big=%lu spiram=%lu",
             where,
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void xiaomiao_launcher_start(void)
{
    ESP_LOGI(TAG, "XiaoMiao launcher");
    if (esp_psram_is_initialized()) {
        ESP_LOGI(TAG, "PSRAM ready: %u KB", (unsigned)(esp_psram_get_size() / 1024));
    } else {
        ESP_LOGW(TAG, "PSRAM not initialized (module has none, or init failed)");
    }
    audio_sink_log_heap();
    esp_err_t nvs_ret = nvs_flash_init();
    if (nvs_ret == ESP_ERR_NVS_NO_FREE_PAGES || nvs_ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_ret);
    log_heap("after nvs");

    app_prefs_init();
    ui_theme_load();
    /* TZ before clock init so RTC local time maps correctly into soft clock. */
    board_time_set_tz_offset_min(app_prefs_get_tz_offset_min());
    board_time_init();
#if XIAOMIAO_FEATURE_SENSORS
    adc_sensors_init();
#endif

    ESP_ERROR_CHECK(board_spi_bus_init());
    esp_err_t sd_ret = sd_card_init();
    if (sd_ret != ESP_OK) {
        ESP_LOGW(TAG, "No SD card (%s), music/ebook unavailable until inserted",
                 esp_err_to_name(sd_ret));
    }
    ESP_ERROR_CHECK(board_spi_init_tft());
    ESP_ERROR_CHECK(st7735_init(&s_lcd));
    backlight_init();
    backlight_set_brightness(app_prefs_get_brightness());
    backlight_set_enabled(true);

#if XIAOMIAO_FEATURE_AUDIO
    audio_sink_init();
    log_heap("after audio init");
#endif

#if XIAOMIAO_FEATURE_TTS
    {
        esp_err_t tts_ret = xiaomiao_tts_init();
        if (tts_ret != ESP_OK) {
            ESP_LOGW(TAG, "TTS init failed: %s (flash voice_data?)", esp_err_to_name(tts_ret));
        }
        log_heap("after tts init");
    }
#endif

    lv_init();
    lv_port_fs_init();
    lv_port_disp_init(&s_lcd);
    lv_port_indev_init();
    disp_idle_init(&s_lcd);
    disp_idle_set_auto_blank(app_prefs_get_idle_blank());
    disp_idle_set_timeout_ms((uint32_t)app_prefs_get_idle_sec() * 1000u);
    key_lock_set_timeout_sec(app_prefs_get_key_lock_sec());
    cpu_power_init();
    board_sleep_init();

    const esp_timer_create_args_t tick_args = {
        .callback = lvgl_tick_cb,
        .name = "lvgl_tick",
    };
    esp_timer_handle_t tick_timer;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer, LVGL_TICK_MS * 1000));

    const esp_timer_create_args_t heap_args = {
        .callback = heap_timer_cb,
        .name = "heap_mon",
    };
    esp_timer_handle_t heap_timer;
    ESP_ERROR_CHECK(esp_timer_create(&heap_args, &heap_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(heap_timer, 1000000));

    audio_sink_log_heap();
    xTaskCreatePinnedToCore(lvgl_task, "lvgl", LVGL_TASK_STACK, NULL, LVGL_TASK_PRIO, NULL, LVGL_TASK_CORE);

    ESP_LOGI(TAG, "Home: B=Menu | Music: L=List R=Next B=Play A=Back");
}
