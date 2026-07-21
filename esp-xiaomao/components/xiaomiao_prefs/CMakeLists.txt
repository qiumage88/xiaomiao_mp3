idf_component_register(
    SRCS
        "app_prefs.c"
        "app_i18n.c"
    INCLUDE_DIRS "."
    REQUIRES
        nvs_flash
        xiaomiao_config
)
