cmake_minimum_required(VERSION 3.16)

set(SDKCONFIG_DEFAULTS "sdkconfig.defaults")

find_package(Python3 COMPONENTS Interpreter)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(xiaomiao)

if(Python3_Interpreter_FOUND AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig")
    execute_process(
        COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_LIST_DIR}/scripts/patch_sdkconfig.py"
                "${CMAKE_CURRENT_LIST_DIR}/sdkconfig"
                "${CMAKE_BINARY_DIR}/config"
        WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
    )
endif()

# PBUF_POOL_SIZE is not exposed in menuconfig; default 16 -> 8 saves ~8 KB static memp.
if(TARGET __idf_lwip)
    target_compile_definitions(__idf_lwip PRIVATE PBUF_POOL_SIZE=8)
endif()
