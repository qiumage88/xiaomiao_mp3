# Board Support Package — mirrors MuseCube 4-ware/BSP + Lib_LVGL/bsp layout.
idf_component_register(
    SRCS
        "board_spi.c"
        "sd_io.c"
        "st7735.c"
        "sd_card.c"
        "i2s_pcm5102.c"
        "board_time.c"
        "board_i2c.c"
        "pcf8563.c"
        "adc_sensors.c"
        "disp_idle.c"
        "board_sleep.c"
        "backlight.c"
        "key_lock.c"
        "cpu_power.c"
        "lvgl_port/lv_port_disp.c"
        "lvgl_port/lv_port_indev.c"
        "lvgl_port/lv_port_fs.c"
    INCLUDE_DIRS
        "."
        "lvgl_port"
    REQUIRES
        driver fatfs esp_timer lvgl esp_adc esp_hw_support xiaomiao_prefs
)

target_compile_definitions(${COMPONENT_LIB} PUBLIC
    LV_USE_FS_POSIX=0
)
