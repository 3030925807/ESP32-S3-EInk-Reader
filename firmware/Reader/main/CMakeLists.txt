set(root "${CMAKE_CURRENT_LIST_DIR}/../../..")
idf_component_register(SRCS "main.cpp" "battery.cpp" "panel.cpp" "usb_books.cpp" "reader_buttons.cpp" "../storage.cpp" "../volume.cpp" "../navigation.cpp"
    "${root}/libraries/AdcButtons/src/AdcButtons.cpp"
    INCLUDE_DIRS ".." "${root}/libraries/TxtLayoutMetrics/src" "${root}/libraries/AdcButtons/src"
    "../refresh"
    REQUIRES epdiy2 fatfs sdmmc nvs_flash driver esp_timer esp_hw_support esp_adc_cal mbedtls)
