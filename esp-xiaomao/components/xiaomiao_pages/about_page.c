#include "about_page.h"
#include "home_wallpaper.h"

#include "app_i18n.h"
#include "app_version.h"
#include "lvgl.h"
#include "page_manager.h"
#include "ui_theme.h"

#include <stdio.h>

static lv_obj_t *s_scr;
static lv_obj_t *s_lines[5];
static const lv_font_t *s_font;

static void refresh_text(void)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%s: %s", i18n_version(), APP_SOFTWARE_VERSION);
    lv_label_set_text(s_lines[0], buf);
    snprintf(buf, sizeof(buf), "%s:", i18n_build_time());
    lv_label_set_text(s_lines[1], buf);
#if defined(__DATE__) && defined(__TIME__)
    snprintf(buf, sizeof(buf), "%s %s", __DATE__, __TIME__);
#else
    snprintf(buf, sizeof(buf), "unknown");
#endif
    lv_label_set_text(s_lines[2], buf);
    snprintf(buf, sizeof(buf), "%s: %s", i18n_author(), APP_AUTHOR);
    lv_label_set_text(s_lines[3], buf);
    snprintf(buf, sizeof(buf), "%s", APP_PROJECT_NAME);
    lv_label_set_text(s_lines[4], buf);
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
    lv_label_set_text(hdr, i18n_about_title());
    lv_obj_set_style_text_font(hdr, s_font, 0);
    lv_obj_set_style_text_color(hdr, ui_color(th->accent), 0);
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 6);

    for (int i = 0; i < 5; i++) {
        s_lines[i] = lv_label_create(scr);
        lv_obj_set_width(s_lines[i], sw - 12);
        lv_label_set_long_mode(s_lines[i], LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(s_lines[i], s_font, 0);
        lv_obj_set_style_text_color(s_lines[i], ui_color(th->text), 0);
        lv_obj_align(s_lines[i], LV_ALIGN_TOP_LEFT, 6, (lv_coord_t)(24 + i * 18));
    }

    lv_obj_t *hint = lv_label_create(scr);
    lv_label_set_text(hint, i18n_nav_hint());
    lv_obj_set_style_text_font(hint, s_font, 0);
    lv_obj_set_style_text_color(hint, ui_color(th->text_dim), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    refresh_text();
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
    for (int i = 0; i < 5; i++) {
        s_lines[i] = NULL;
    }
    /* Defer delete until after next page loads (exit runs before init). */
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

void about_page_build(void)
{
    ensure_font();
}

static void about_page_enter(void)
{
    ensure_ui();
    lv_scr_load(s_scr);
    refresh_text();
    lv_refr_now(lv_disp_get_default());
}

static void about_page_exit(void)
{
    destroy_ui();
}

void about_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        page_back();
    }
}

const page_interface_t page_about_interface = {
    .id = PAGE_ABOUT,
    .init = about_page_enter,
    .update = NULL,
    .exit = about_page_exit,
};
