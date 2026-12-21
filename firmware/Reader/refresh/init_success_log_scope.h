#pragma once
#include "esp_log.h"
// Only INFO/DEBUG/VERBOSE success messages inside the post-restart epd_init.
// Never change warning/error handling, transport settings, or the conditioner.
class EpdInitSuccessLogScope {
    const char* tags_[3] = {"epdiy", "epd", "gpio"};
    esp_log_level_t levels_[3];
public:
    EpdInitSuccessLogScope() {
        for(unsigned i=0;i<3;++i) {
            levels_[i]=esp_log_level_get(tags_[i]);
            // Preserve a pre-existing stricter logging policy.
            if(levels_[i]>ESP_LOG_WARN) esp_log_level_set(tags_[i],ESP_LOG_WARN);
        }
    }
    ~EpdInitSuccessLogScope() {
        for(unsigned i=0;i<3;++i) esp_log_level_set(tags_[i],levels_[i]);
    }
    EpdInitSuccessLogScope(const EpdInitSuccessLogScope&) = delete;
    EpdInitSuccessLogScope& operator=(const EpdInitSuccessLogScope&) = delete;
};
