#include "ui_theme.h"

#include "app_prefs.h"

static const ui_theme_t s_themes[UI_THEME_COUNT] = {
    [UI_THEME_PURPLE_GOLD] = {
        .bg = 0x2D1B4E, .panel = 0x4527A0, .panel_lite = 0x5E35B1,
        .accent = 0xFFD54F, .text = 0xFFF8E1, .text_dim = 0xB39DDB,
    },
    [UI_THEME_MIDNIGHT] = {
        .bg = 0x0D1117, .panel = 0x161B22, .panel_lite = 0x21262D,
        .accent = 0x58A6FF, .text = 0xF0F6FC, .text_dim = 0x8B949E,
    },
    [UI_THEME_CLASSIC] = {
        .bg = 0x1B1B1B, .panel = 0x2E2E2E, .panel_lite = 0x404040,
        .accent = 0x4CAF50, .text = 0xFFFFFF, .text_dim = 0xB0B0B0,
    },
    [UI_THEME_BLACK_PINK] = {
        .bg = 0x0E0A0C, .panel = 0x1C1218, .panel_lite = 0x2E1A24,
        .accent = 0xFF6B9D, .text = 0xFFF5F8, .text_dim = 0xC9A0B0,
    },
    [UI_THEME_LIME_NEBULA] = {
        .bg = 0x140E28, .panel = 0x241848, .panel_lite = 0x352460,
        .accent = 0xC8F560, .text = 0xF5F0FF, .text_dim = 0xA89CC8,
    },
    [UI_THEME_AMBER_DARK] = {
        .bg = 0x0A0908, .panel = 0x181410, .panel_lite = 0x2A2218,
        .accent = 0xF0B429, .text = 0xFFF6E8, .text_dim = 0xB8A078,
    },
};

static ui_theme_id_t s_theme_id = UI_THEME_PURPLE_GOLD;

const ui_theme_t *ui_theme_get(void)
{
    if (s_theme_id >= UI_THEME_COUNT) {
        s_theme_id = UI_THEME_PURPLE_GOLD;
    }
    return &s_themes[s_theme_id];
}

ui_theme_id_t ui_theme_current_id(void)
{
    return s_theme_id;
}

void ui_theme_set_id(ui_theme_id_t id)
{
    if (id >= UI_THEME_COUNT) {
        return;
    }
    s_theme_id = id;
    app_prefs_set_theme((uint8_t)id);
}

const char *ui_theme_name(ui_theme_id_t id)
{
    switch (id) {
    case UI_THEME_PURPLE_GOLD: return "Purple Gold";
    case UI_THEME_MIDNIGHT: return "Midnight";
    case UI_THEME_CLASSIC: return "Classic";
    case UI_THEME_BLACK_PINK: return "黑粉";
    case UI_THEME_LIME_NEBULA: return "青芽柠+星云紫";
    case UI_THEME_AMBER_DARK: return "琥珀金+暗域黑";
    default: return "Unknown";
    }
}

lv_color_t ui_color(uint32_t hex)
{
    return lv_color_hex(hex);
}

void ui_theme_load(void)
{
    s_theme_id = (ui_theme_id_t)app_prefs_get_theme();
    if (s_theme_id >= UI_THEME_COUNT) {
        s_theme_id = UI_THEME_PURPLE_GOLD;
    }
}

void ui_list_row_init(lv_obj_t *row)
{
    if (!row) {
        return;
    }
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_border_width(row, 0, LV_STATE_CHECKED);
    lv_obj_set_style_radius(row, 3, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
}

void ui_list_row_set_selected(lv_obj_t *row, lv_obj_t *label, bool selected)
{
    if (!row) {
        return;
    }

    const ui_theme_t *th = ui_theme_get();
    if (selected) {
        lv_obj_add_state(row, LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(row, ui_color(th->accent), 0);
        if (label) {
            lv_obj_set_style_text_color(label, ui_color(th->bg), 0);
        }
    } else {
        lv_obj_clear_state(row, LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        if (label) {
            lv_obj_set_style_text_color(label, ui_color(th->text), 0);
        }
    }
}
