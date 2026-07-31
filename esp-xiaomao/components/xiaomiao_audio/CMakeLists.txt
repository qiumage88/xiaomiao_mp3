idf_component_register(
    SRCS
        "audio_sink.c"
    INCLUDE_DIRS "."
    REQUIRES
        bsp
        nvs_flash
        xiaomiao_config
        bt_audio
        xiaomiao_tts
)
