# TTS wrapper. With XIAOMIAO_FEATURE_TTS=0 this is stubs only (no Espressif lib).
# To enable TTS: set the macro to 1, fetch assets, and ensure esp_tts_chinese exists.

idf_component_register(
    SRCS "xiaomiao_tts.c"
    INCLUDE_DIRS "include"
    REQUIRES
        bsp
        xiaomiao_config
        apps_music
        esp_partition
)

# Detect feature macro from shared header (single source of truth).
set(_feat_h "${CMAKE_CURRENT_LIST_DIR}/../xiaomiao_config/include/xiaomiao_features.h")
file(STRINGS "${_feat_h}" _tts_line REGEX "^#define[ \t]+XIAOMIAO_FEATURE_TTS[ \t]+")
set(_tts_on 0)
if(_tts_line MATCHES "XIAOMIAO_FEATURE_TTS[ \t]+1")
    set(_tts_on 1)
endif()

if(_tts_on)
    set(_tts_lib "${CMAKE_CURRENT_LIST_DIR}/../esp_tts_chinese/lib/${IDF_TARGET}/libesp_tts_chinese.a")
    set(_tts_obj "${CMAKE_CURRENT_LIST_DIR}/../esp_tts_chinese/lib/${IDF_TARGET}/esp_tts_voice_template.c.obj")
    if(NOT EXISTS "${_tts_lib}" OR NOT EXISTS "${_tts_obj}")
        message(FATAL_ERROR
            "XIAOMIAO_FEATURE_TTS=1 but TTS assets missing. Run: python scripts/fetch_tts_assets.py")
    endif()
    target_include_directories(${COMPONENT_LIB} PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/../esp_tts_chinese/include")
    add_prebuilt_library(xiaomiao_esp_tts_lib "${_tts_lib}")
    target_link_libraries(${COMPONENT_LIB} PRIVATE xiaomiao_esp_tts_lib "${_tts_obj}")
    message(STATUS "XiaoMiao TTS: ENABLED (linking esp_tts_chinese)")
else()
    message(STATUS "XiaoMiao TTS: disabled (XIAOMIAO_FEATURE_TTS=0)")
endif()
