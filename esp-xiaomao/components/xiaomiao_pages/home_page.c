#include "home_page.h"

#include "adc_sensors.h"
#include "app_i18n.h"
#include "app_prefs.h"
#include "audio_sink.h"
#include "board_time.h"
#include "home_wallpaper.h"
#include "key_lock.h"
#include "lvgl.h"
#include "page_manager.h"
#include "status_bar.h"
#include "ui_theme.h"
#include "xiaomiao_features.h"

#if XIAOMIAO_FEATURE_BT_AUDIO
#include "bt_a2dp.h"
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI
#include "apps_music.h"
#endif
#if XIAOMIAO_FEATURE_MIDI
#include "midi.h"
#endif

#include <stdio.h>
#include <string.h>

#define HOME_CONTENT_TOP  22

/* 5x7 pixel font, each cell scaled to PX x PX for a crisp handheld look. */
#define CLOCK_PX          3
#define CLOCK_DIGIT_W     (5 * CLOCK_PX)
#define CLOCK_DIGIT_H     (7 * CLOCK_PX)
#define CLOCK_GAP         CLOCK_PX
#define CLOCK_COLON_W     (3 * CLOCK_PX)
#define CLOCK_W           (4 * CLOCK_DIGIT_W + CLOCK_COLON_W + 4 * CLOCK_GAP)
#define CLOCK_H           CLOCK_DIGIT_H

static lv_obj_t *s_scr;
static lv_obj_t *s_title;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_hint;
static const lv_font_t *s_font;
static lv_timer_t *s_timer;
static char s_clock_text[8];

/* Classic 5x7 bitmaps (MSB = left). 0..9 digits, 10 colon, 11 dash. */
static const uint8_t s_pix_glyphs[12][7] = {
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 0 */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 1 */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /* 2 */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /* 3 */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /* 4 */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /* 5 */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /* 6 */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /* 7 */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /* 8 */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 9 */
    { 0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00 }, /* : */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* - */
};

static int glyph_index(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c == ':') {
        return 10;
    }
    if (c == '-') {
        return 11;
    }
    return -1;
}

static void draw_glyph(lv_draw_ctx_t *draw_ctx, lv_coord_t x, lv_coord_t y,
                       int gi, lv_color_t color)
{
    if (gi < 0) {
        return;
    }

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_width = 0;
    dsc.radius = 0;

    const uint8_t *rows = s_pix_glyphs[gi];
    for (int row = 0; row < 7; row++) {
        uint8_t bits = rows[row];
        for (int col = 0; col < 5; col++) {
            if (bits & (0x10 >> col)) {
                lv_area_t a;
                a.x1 = x + col * CLOCK_PX;
                a.y1 = y + row * CLOCK_PX;
                a.x2 = a.x1 + CLOCK_PX - 1;
                a.y2 = a.y1 + CLOCK_PX - 1;
                lv_draw_rect(draw_ctx, &dsc, &a);
            }
        }
    }
}

static void clock_draw_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) {
        return;
    }

    lv_obj_t *obj = lv_event_get_target(e);
    lv_draw_ctx_t *draw_ctx = lv_event_get_draw_ctx(e);
    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);

    const ui_theme_t *th = ui_theme_get();
    lv_color_t color = ui_color(th->text);

    lv_coord_t x = coords.x1;
    lv_coord_t y = coords.y1;
    const char *p = s_clock_text;

    while (*p) {
        int gi = glyph_index(*p);
        if (gi == 10) {
            draw_glyph(draw_ctx, x, y, gi, color);
            x += CLOCK_COLON_W + CLOCK_GAP;
        } else if (gi >= 0) {
            draw_glyph(draw_ctx, x, y, gi, color);
            x += CLOCK_DIGIT_W + CLOCK_GAP;
        }
        p++;
    }
}

#if XIAOMIAO_FEATURE_BT_AUDIO
static void refresh_status_bar_bluetooth(void)
{
    status_bar_bt_state_t state;

    if (!audio_sink_bt_enabled()) {
        state = STATUS_BAR_BT_OFF;
    } else if (bt_a2dp_is_connected()) {
        state = STATUS_BAR_BT_CONNECTED;
    } else {
        state = STATUS_BAR_BT_ON;
    }
    status_bar_set_bluetooth_state(state);
}
#endif

static void refresh_status_bar_volume(void)
{
    status_bar_set_volume_level(audio_sink_get_volume_level());
}

static void refresh_status_bar_battery(void)
{
    adc_sensor_reading_t r = adc_sensors_read();
    if (!r.valid) {
        status_bar_set_battery_percent(-1);
        return;
    }
    status_bar_set_battery_percent(r.bat_pct);
}

static void refresh_status_bar_lock(void)
{
    if (key_lock_get_timeout_sec() == 0) {
        status_bar_set_lock_state(STATUS_BAR_LOCK_OFF);
    } else if (key_lock_is_locked()) {
        status_bar_set_lock_state(STATUS_BAR_LOCK_CLOSED);
    } else {
        status_bar_set_lock_state(STATUS_BAR_LOCK_OPEN);
    }
}

#if XIAOMIAO_FEATURE_MUSIC_UI || XIAOMIAO_FEATURE_MIDI
static void refresh_status_bar_music(void)
{
    bool playing = false;
    bool paused = false;

#if XIAOMIAO_FEATURE_MUSIC_UI
    if (apps_music_is_playing()) {
        playing = true;
    } else if (apps_music_is_paused()) {
        paused = true;
    }
#endif
#if XIAOMIAO_FEATURE_MIDI
    /* Background MIDI file play (not six-key practice). */
    if (midi_is_playing() && !midi_is_paused()) {
        playing = true;
    } else if (midi_is_paused()) {
        paused = true;
    }
#endif

    status_bar_music_state_t state;
    if (playing) {
        state = STATUS_BAR_MUSIC_PLAYING;
    } else if (paused) {
        state = STATUS_BAR_MUSIC_PAUSED;
    } else {
        state = STATUS_BAR_MUSIC_OFF;
    }
    status_bar_set_music_state(state);
}
#endif

static void refresh_clock(void)
{
    struct tm tm_now;
    char buf[32];

    if (!board_time_get_local(&tm_now)) {
        strncpy(s_clock_text, "--:--", sizeof(s_clock_text) - 1);
        s_clock_text[sizeof(s_clock_text) - 1] = '\0';
        lv_obj_invalidate(s_clock);
        lv_label_set_text(s_date, "----/--/--");
        return;
    }

    snprintf(s_clock_text, sizeof(s_clock_text), "%02d:%02d",
             tm_now.tm_hour, tm_now.tm_min);
    lv_obj_invalidate(s_clock);

    if (app_prefs_get_lang() == APP_LANG_EN) {
        static const char *week_en[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        snprintf(buf, sizeof(buf), "%04d-%02d-%02d %s",
                 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                 week_en[tm_now.tm_wday]);
    } else {
        static const char *week_zh[] = {"日", "一", "二", "三", "四", "五", "六"};
        snprintf(buf, sizeof(buf), "%04d-%02d-%02d 周%s",
                 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                 week_zh[tm_now.tm_wday]);
    }
    lv_label_set_text(s_date, buf);
}

static void refresh_status_all(void)
{
    refresh_status_bar_volume();
    refresh_status_bar_battery();
    refresh_status_bar_lock();
#if XIAOMIAO_FEATURE_BT_AUDIO
    refresh_status_bar_bluetooth();
#endif
#if XIAOMIAO_FEATURE_MUSIC_UI || XIAOMIAO_FEATURE_MIDI
    refresh_status_bar_music();
#endif
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    refresh_clock();
    refresh_status_bar_lock();
    refresh_status_bar_battery();
}

static lv_obj_t *create_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, LV_VER_RES);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    ui_wallpaper_attach(scr);

    status_bar_create(scr, s_font);
    status_bar_apply_theme();

    s_title = lv_label_create(scr);
    lv_label_set_text(s_title, i18n_home_title());
    lv_obj_set_style_text_font(s_title, s_font, 0);
    lv_obj_set_style_text_color(s_title, ui_color(th->accent), 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, HOME_CONTENT_TOP);

    s_clock = lv_obj_create(scr);
    lv_obj_set_size(s_clock, CLOCK_W, CLOCK_H);
    lv_obj_set_style_bg_opa(s_clock, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_clock, 0, 0);
    lv_obj_set_style_pad_all(s_clock, 0, 0);
    lv_obj_clear_flag(s_clock, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_clock, clock_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_align(s_clock, LV_ALIGN_CENTER, 0, -6);
    strncpy(s_clock_text, "00:00", sizeof(s_clock_text) - 1);

    s_date = lv_label_create(scr);
    lv_label_set_text(s_date, "----/--/--");
    lv_obj_set_style_text_font(s_date, s_font, 0);
    lv_obj_set_style_text_color(s_date, ui_color(th->text), 0);
    lv_obj_align(s_date, LV_ALIGN_CENTER, 0, 22);

    s_hint = lv_label_create(scr);
    lv_label_set_text(s_hint, i18n_menu_hint());
    lv_obj_set_style_text_font(s_hint, s_font, 0);
    lv_obj_set_style_text_color(s_hint, ui_color(th->text), 0);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -6);

    lv_obj_t *bot = lv_obj_create(scr);
    lv_obj_set_size(bot, sw, 2);
    lv_obj_align(bot, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(bot, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(bot, 0, 0);

    refresh_clock();
    refresh_status_all();
    return scr;
}

void home_page_build(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
    s_scr = create_screen();
    s_timer = lv_timer_create(timer_cb, 1000, NULL);
    lv_timer_pause(s_timer);
}

static void home_page_enter(void)
{
    const ui_theme_t *th = ui_theme_get();
    lv_scr_load(s_scr);
    lv_obj_set_style_bg_color(s_scr, ui_color(th->bg), 0);
    if (s_title) {
        lv_obj_set_style_text_color(s_title, ui_color(th->accent), 0);
    }
    if (s_date) {
        lv_obj_set_style_text_color(s_date, ui_color(th->text), 0);
    }
    if (s_hint) {
        lv_obj_set_style_text_color(s_hint, ui_color(th->text), 0);
    }
    lv_label_set_text(s_title, i18n_home_title());
    lv_label_set_text(s_hint, i18n_menu_hint());
    home_wallpaper_reload();
    status_bar_apply_theme();
    refresh_clock();
    refresh_status_all();
    if (s_timer) {
        lv_timer_resume(s_timer);
    }
    lv_refr_now(lv_disp_get_default());
}

static void home_page_update(void)
{
    refresh_clock();
    refresh_status_all();
}

static void home_page_exit(void)
{
    if (s_timer) {
        lv_timer_pause(s_timer);
    }
}

void home_page_on_key(uint32_t key)
{
    switch (key) {
    case LV_KEY_UP:
        audio_sink_volume_up();
        refresh_status_bar_volume();
        break;
    case LV_KEY_DOWN:
        audio_sink_volume_down();
        refresh_status_bar_volume();
        break;
    case LV_KEY_ENTER:
        page_request_switch(PAGE_MENU);
        break;
    default:
        break;
    }
}

const page_interface_t page_home_interface = {
    .id = PAGE_HOME,
    .init = home_page_enter,
    .update = home_page_update,
    .exit = home_page_exit,
};
