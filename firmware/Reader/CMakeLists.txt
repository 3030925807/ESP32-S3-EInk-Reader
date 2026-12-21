cmake_minimum_required(VERSION 3.16)
set(epd_source "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/epdiy2")
set(EXTRA_COMPONENT_DIRS "${epd_source}")
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_SOURCE_DIR}/sdkconfig.board;${CMAKE_CURRENT_SOURCE_DIR}/sdkconfig.defaults")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(reader)

# Same scan transport, queue and LCD tail as the five-page hardware baseline.
idf_component_get_property(epd epdiy2 COMPONENT_LIB)
target_compile_options(${epd} PRIVATE "-include" "string.h")
target_compile_definitions(${epd} PRIVATE EPDY_LINE_QUEUE_DEPTH=64 LINE_QUEUE_PREFILL_TARGET=48
    EPDY_LINE_QUEUE_PREFILL_TIMEOUT_MS=2000 EPDY_STARVATION_DIAGNOSTICS=1
    EPDY_LIGHTWEIGHT_STARVATION_DIAGNOSTICS=1 EPDY_PREP_TASK_STACK_SIZE=4096 EPDY_OPTIMIZED_1PPB_64K=1)
get_target_property(sources ${epd} SOURCES)
list(FILTER sources EXCLUDE REGEX "(render_lcd|lcd_driver)[.]c$")
set_property(TARGET ${epd} PROPERTY SOURCES "${sources}")
target_sources(${epd} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/driver/reader_lcd.c" "${CMAKE_CURRENT_SOURCE_DIR}/driver/panel_timing.c")
target_include_directories(${epd} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/refresh"
    "${epd_source}/src/output_lcd")
add_compile_definitions(DIRECT_B_ZERO_EPD=0 DIRECT_B5_EXPERIMENT=1)
