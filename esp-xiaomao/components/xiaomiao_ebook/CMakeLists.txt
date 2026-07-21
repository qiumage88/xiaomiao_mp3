idf_component_register(
    SRCS
        "sd_file_util.c"
        "txt_decoder.c"
        "txt_chapters.c"
        "gbk_utf8.c"
    INCLUDE_DIRS "."
    REQUIRES
        bsp
        xiaomiao_config
        freertos
)
