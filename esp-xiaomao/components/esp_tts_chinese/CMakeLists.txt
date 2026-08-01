# Espressif Chinese TTS (headers + ESP32 lib + voice template object + voice .dat)
#
# Voice binary (~2.78MB xiaoxin_small) flashes to the `voice_data` partition.
# Full xiaoxin (~3.82MB) exceeds ESP32 flash MMU when the app is also mapped.
# Fetch assets if missing:
#   python scripts/fetch_tts_assets.py
#
# Flash size: 16MB recommended.

set(_tts_lib "${CMAKE_CURRENT_LIST_DIR}/lib/${IDF_TARGET}/libesp_tts_chinese.a")
set(_tts_template_obj "${CMAKE_CURRENT_LIST_DIR}/lib/${IDF_TARGET}/esp_tts_voice_template.c.obj")

if(NOT EXISTS "${_tts_lib}")
    message(FATAL_ERROR "Missing ${_tts_lib}. Run: python scripts/fetch_tts_assets.py")
endif()
if(NOT EXISTS "${_tts_template_obj}")
    message(FATAL_ERROR "Missing ${_tts_template_obj}. Run: python scripts/fetch_tts_assets.py")
endif()

idf_component_register(
    INCLUDE_DIRS "include"
    REQUIRES esp_partition
)

add_prebuilt_library(esp_tts_chinese_lib "${_tts_lib}")
target_link_libraries(${COMPONENT_LIB} INTERFACE esp_tts_chinese_lib "${_tts_template_obj}")
