#include "sd_required_page.h"
#include "home_wallpaper.h"

#include "app_i18n.h"
#include "lvgl.h"
#include "page_manager.h"
#include "sd_card.h"
#include "ui_theme.h"

#define SD_REQUIRED_DISMISS_MS 2000

static lv_obj_t *s_scr;
static lv_obj_t *s_msg;
static const lv_font_t *s_font;
static lv_timer_t *s_dismiss_timer;

static void dismiss_to_menu(void)
{
    if (s_dismiss_timer) {
        lv_timer_del(s_dismiss_timer);
        s_dismiss_timer = NULL;
    }
    page_back();
}

static void dismiss_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    s_dismiss_timer = NULL;
    dismiss_to_menu();
}

bool page_needs_sd_card(uint32_t page_id)
{
    switch (page_id) {
    case PAGE_PLAYER:
    case PAGE_LIST:
    case PAGE_EBOOK:
    case PAGE_FILES:
    case PAGE_VOCAB:
    case PAGE_IDIOM:
    case PAGE_POEM:
    case PAGE_MIDI:
        return true;
    default:
        return false;
    }
}

void page_request_switch_sd(uint32_t page_id)
{
    if (page_needs_sd_card(page_id) && !sd_card_is_mounted()) {
        page_request_switch(PAGE_SD_REQUIRED);
        return;
    }
    page_request_switch(page_id);
}

static lv_obj_t *create_screen(void)
{
    const ui_theme_t *th = ui_theme_get();
    const lv_coord_t sw = LV_HOR_RES;
    const lv_coord_t sh = LV_VER_RES;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, sw, sh);
    lv_obj_set_style_bg_color(scr, ui_color(th->bg), 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    ui_wallpaper_attach(scr);

    lv_obj_t *dim = lv_obj_create(scr);
    lv_obj_set_size(dim, sw, sh);
    lv_obj_set_pos(dim, 0, 0);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_50, 0);
    lv_obj_set_style_border_width(dim, 0, 0);
    lv_obj_clear_flag(dim, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_set_size(box, sw - 16, 56);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, ui_color(th->panel), 0);
    lv_obj_set_style_border_color(box, ui_color(th->accent), 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 4, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    s_msg = lv_label_create(box);
    lv_label_set_text(s_msg, i18n_no_sd_card());
    lv_obj_set_width(s_msg, sw - 28);
    lv_label_set_long_mode(s_msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_msg, s_font, 0);
    lv_obj_set_style_text_color(s_msg, ui_color(th->text), 0);
    lv_obj_set_style_text_align(s_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_msg);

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
    s_msg = NULL;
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

void sd_required_page_build(void)
{
    ensure_font();
}

static void sd_required_page_enter(void)
{
    const ui_theme_t *th = ui_theme_get();

    ensure_ui();
    lv_label_set_text(s_msg, i18n_no_sd_card());
    lv_obj_set_style_text_color(s_msg, ui_color(th->text), 0);
    lv_scr_load(s_scr);

    if (s_dismiss_timer) {
        lv_timer_del(s_dismiss_timer);
    }
    s_dismiss_timer = lv_timer_create(dismiss_timer_cb, SD_REQUIRED_DISMISS_MS, NULL);
    lv_timer_set_repeat_count(s_dismiss_timer, 1);

    lv_refr_now(lv_disp_get_default());
}

static void sd_required_page_exit(void)
{
    if (s_dismiss_timer) {
        lv_timer_del(s_dismiss_timer);
        s_dismiss_timer = NULL;
    }
    destroy_ui();
}

void sd_required_page_on_key(uint32_t key)
{
    if (key == LV_KEY_ESC) {
        dismiss_to_menu();
    }
}

const page_interface_t page_sd_required_interface = {
    .id = PAGE_SD_REQUIRED,
    .init = sd_required_page_enter,
    .update = NULL,
    .exit = sd_required_page_exit,
};
