#include "sensors_page.h"
#include "home_wallpaper.h"

#include "adc_sensors.h"
#include "app_i18n.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t *s_scr;
static lv_obj_t *s_bat;
static lv_obj_t *s_humi;
static lv_obj_t *s_light;
static const lv_font_t *s_font;

static void refresh_values(void)
{
    adc_sensor_reading_t r = adc_sensors_read();
    char buf[48];

    if (r.valid) {
        snprintf(buf, sizeof(buf), "%s: %d%%  %.2fV",
                 i18n_battery(), r.bat_pct, r.bat_mv / 1000.0f);
        lv_label_set_text(s_bat, buf);
        snprintf(buf, sizeof(buf), "%s: %s", i18n_humidity(), i18n_humidity_na());
        lv_label_set_text(s_humi, buf);
        snprintf(buf, sizeof(buf), "%s: %d%%", i18n_light(), r.light_pct);
        lv_label_set_text(s_light, buf);
    } else {
        lv_label_set_text(s_bat, "--");
        lv_label_set_text(s_humi, "--");
        lv_label_set_text(s_light, "--");
    }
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

    lv_obj_t *hdr = lv_label_create(scr);
    lv_label_set_text(hdr, i18n_sensors_title());
    lv_obj_set_style_text_font(hdr, s_font, 0);
    lv_obj_set_style_text_color(hdr, ui_color(th->accent), 0);
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 6);

    s_bat = lv_label_create(scr);
    lv_obj_set_style_text_font(s_bat, s_font, 0);
    lv_obj_set_style_text_color(s_bat, ui_color(th->text), 0);
    lv_obj_align(s_bat, LV_ALIGN_TOP_LEFT, 8, 30);

    s_humi = lv_label_create(scr);
    lv_obj_set_style_text_font(s_humi, s_font, 0);
    lv_obj_set_style_text_color(s_humi, ui_color(th->text), 0);
    lv_obj_align(s_humi, LV_ALIGN_TOP_LEFT, 8, 52);

    s_light = lv_label_create(scr);
    lv_obj_set_style_text_font(s_light, s_font, 0);
    lv_obj_set_style_text_color(s_light, ui_color(th->text), 0);
    lv_obj_align(s_light, LV_ALIGN_TOP_LEFT, 8, 74);

    lv_obj_t *hint = lv_label_create(scr);
    lv_label_set_text(hint, i18n_nav_hint());
    lv_obj_set_style_text_font(hint, s_font, 0);
    lv_obj_set_style_text_color(hint, ui_color(th->text_dim), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    refresh_values();
    return scr;
}

static void ensure_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    s_font = &lv_font_simsun_12_cjk;
#else
    s_font = &lv_font_montserrat_12;
#endif
}

static void destroy_ui(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_t *old = s_scr;
    s_scr = NULL;
    s_bat = NULL;
    s_humi = NULL;
    s_light = NULL;
    lv_obj_del_async(old);
}

static void ensure_ui(void)
{
    if (s_scr) {
        return;
    }
    ensure_font();
    s_scr = create_screen();
}

void sensors_page_build(void)
{
    ensure_font();
}

static void sensors_page_enter(void)
{
    ensure_ui();
    lv_scr_load(s_scr);
    refresh_values();
    lv_refr_now(lv_disp_get_default());
}

static void sensors_page_update(void)
{
    if (!s_scr) {
        return;
    }
    refresh_values();
}

static void sensors_page_exit(void)
{
    destroy_ui();
}

void sensors_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        page_back();
    }
}

const page_interface_t page_sensors_interface = {
    .id = PAGE_SENSORS,
    .init = sensors_page_enter,
    .update = sensors_page_update,
    .exit = sensors_page_exit,
};
