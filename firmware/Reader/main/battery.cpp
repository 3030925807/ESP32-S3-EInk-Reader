#include "battery.h"
#include "driver/adc.h"
#include "driver/rtc_io.h"
#include "esp_adc_cal.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "soc/rtc.h"
#include "esp_private/esp_clk.h"
#include <cstdio>

namespace {
struct Sample { uint64_t tick; unsigned level, check; };
RTC_NOINIT_ATTR Sample saved;
unsigned seal(const Sample& s) {
    return 0xBA770004u ^ unsigned(s.tick) ^ unsigned(s.tick>>32) ^ s.level;
}
}

unsigned batteryAppearance() {
    static bool first=true;
    const uint64_t now=rtc_time_get();
    const bool reuse=!first || esp_reset_reason()==ESP_RST_SW;
    first=false;
    if (reuse && saved.level>=1 && saved.level<=6 && saved.check==seal(saved) && now>=saved.tick &&
        rtc_time_slowclk_to_us(now-saved.tick,esp_clk_slowclk_cal_get())<300000000ULL) return saved.level;

    unsigned level=1, mv=0;
    esp_adc_cal_characteristics_t cal={};
    if (adc1_config_width(ADC_WIDTH_BIT_12)==ESP_OK &&
        adc1_config_channel_atten(ADC1_CHANNEL_2,ADC_ATTEN_DB_0)==ESP_OK &&
        rtc_gpio_pullup_dis(GPIO_NUM_3)==ESP_OK && rtc_gpio_pulldown_dis(GPIO_NUM_3)==ESP_OK &&
        esp_adc_cal_check_efuse(ESP_ADC_CAL_VAL_EFUSE_TP_FIT)==ESP_OK &&
        esp_adc_cal_characterize(ADC_UNIT_1,ADC_ATTEN_DB_0,ADC_WIDTH_BIT_12,0,&cal)==ESP_ADC_CAL_VAL_EFUSE_TP_FIT) {
        unsigned sum=0, count=0;
        for (int i=-8;i<32;++i) {
            const int raw=adc1_get_raw(ADC1_CHANNEL_2);
            if (raw<0 || raw>4095) break;
            if (i>=0) { sum+=esp_adc_cal_raw_to_voltage(raw,&cal); ++count; }
        }
        if (count==32) {
            mv=(sum*83+240)/480;
            if (mv>=2800 && mv<=4300)
                level=2+(mv>=3500)+(mv>=3700)+(mv>=3850)+(mv>=4050);
        }
    }
    saved={now,level,0};
    saved.check=seal(saved);
    printf("[READER BATTERY] estimate_mV=%u icon=%u\n",mv,level);
    return level;
}
