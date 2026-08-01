# TTS: Espressif concatenative Chinese (xiaoxin) when XIAOMIAO_FEATURE_TTS=1.

set(_feat_h "${CMAKE_CURRENT_LIST_DIR}/../xiaomiao_config/include/xiaomiao_features.h")
file(STRINGS "${_feat_h}" _tts_line REGEX "^#define[ \t]+XIAOMIAO_FEATURE_TTS[ \t]+")
set(_tts_on 0)
if(_tts_line MATCHES "XIAOMIAO_FEATURE_TTS[ \t]+1")
    set(_tts_on 1)
endif()

set(_tts_requires bsp xiaomiao_config apps_music fatfs xiaomiao_audio)
if(_tts_on)
    list(APPEND _tts_requires esp_tts_chinese esp_partition)
endif()

idf_component_register(
    SRCS "xiaomiao_tts.c"
    INCLUDE_DIRS "include"
    REQUIRES ${_tts_requires}
)

if(_tts_on)
    message(STATUS "XiaoMiao TTS: Espressif xiaoxin ENABLED")
else()
    message(STATUS "XiaoMiao TTS: disabled (XIAOMIAO_FEATURE_TTS=0)")
endif()
