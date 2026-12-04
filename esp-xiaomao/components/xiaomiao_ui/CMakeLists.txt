idf_component_register(
    SRCS
        "ui_theme.c"
        "status_bar.c"
        "status_bar_icons.c"
        "home_wallpaper.c"
        "home_wallpaper_default.c"
        "lv_font_ipa_12.c"
    INCLUDE_DIRS "."
    REQUIRES
        lvgl
        xiaomiao_config
        xiaomiao_prefs
        bsp
        log
)
