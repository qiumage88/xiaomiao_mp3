idf_component_register(
    SRCS "main.c"
    REQUIRES
        xiaomiao_launcher
)

# Flash Espressif Chinese TTS voice into voice_data when that partition exists
# (only with partitions_tts_16mb.csv + XIAOMIAO_FEATURE_TTS=1).
set(voice_data_image
    "${CMAKE_SOURCE_DIR}/components/esp_tts_chinese/voice/esp_tts_voice_data_xiaoxin.dat")

if(EXISTS "${voice_data_image}")
    partition_table_get_partition_info(voice_size "--partition-name voice_data" "size")
    partition_table_get_partition_info(voice_offset "--partition-name voice_data" "offset")
    if("${voice_size}" AND "${voice_offset}")
        esptool_py_flash_to_partition(flash "voice_data" "${voice_data_image}")
        message(STATUS "TTS voice_data will flash from ${voice_data_image}")
    endif()
endif()
