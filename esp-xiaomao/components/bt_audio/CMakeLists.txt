idf_component_register(
    SRCS
        "bt_app_core.c"
        "bt_a2dp.c"
    INCLUDE_DIRS
        "."
    REQUIRES
        bt nvs_flash esp_ringbuf freertos heap
)
