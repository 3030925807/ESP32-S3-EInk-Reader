#include "AdcButtons.h"

#if !defined(ARDUINO)
#include "driver/adc.h"
#include "esp_timer.h"
#endif

namespace adc_buttons {
namespace {
// 2026-08-29, GPIO19, 12-bit ADC. Ordered measured ranges:
// TOP [949,953], MIDDLE [1952,1957], BOTTOM [2719,2725], NONE [4095,4095].
// Thresholds are midpoints between adjacent measured ranges. Accept ranges
// expand one quarter into each measured gap, leaving the middle half UNKNOWN.
constexpr int THRESHOLD_1 = 1452;
constexpr int THRESHOLD_2 = 2338;
constexpr int THRESHOLD_3 = 3410;
constexpr int TOP_ACCEPT_MIN = 700;
constexpr int TOP_ACCEPT_MAX = 1202;
constexpr int MIDDLE_ACCEPT_MIN = 1703;
constexpr int MIDDLE_ACCEPT_MAX = 2147;
constexpr int BOTTOM_ACCEPT_MIN = 2529;
constexpr int BOTTOM_ACCEPT_MAX = 3067;
constexpr int NONE_ACCEPT_MIN = 3753;
constexpr int NONE_ACCEPT_MAX = 4095;

ReaderButton candidate = ReaderButton::UNKNOWN;
ReaderButton active = ReaderButton::NONE;
uint32_t candidate_since_ms = 0;

uint32_t buttonMillis() {
#if defined(ARDUINO)
    return millis();
#else
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
#endif
}
}  // namespace

void initAdcButtons() {
#if defined(ARDUINO)
    pinMode(BUTTON_ADC_GPIO, INPUT);
    analogReadResolution(ADC_RESOLUTION_BITS);
    analogSetPinAttenuation(BUTTON_ADC_GPIO, ADC_11db);
#else
    // ESP32-S3 GPIO19 is ADC2_CHANNEL_8. adc2_get_raw() performs a single
    // native conversion; the settings match the validated Arduino backend.
    // IDF 4.4 names the ESP32-S3's Arduino-compatible 11 dB setting
    // ADC_ATTEN_DB_12; ADC_ATTEN_DB_11 is only its deprecated alias.
    adc2_config_channel_atten(ADC2_CHANNEL_8, ADC_ATTEN_DB_12);
#endif
    candidate = ReaderButton::UNKNOWN;
    active = ReaderButton::NONE;
    candidate_since_ms = buttonMillis();
}

int readButtonRaw() {
#if defined(ARDUINO)
    return analogRead(BUTTON_ADC_GPIO);
#else
    int raw = -1;
    return adc2_get_raw(ADC2_CHANNEL_8, ADC_WIDTH_BIT_12, &raw) == ESP_OK
               ? raw : -1;
#endif
}

ReaderButton decodeButtonAdc(int raw) {
    if (raw <= THRESHOLD_1) {
        return raw >= TOP_ACCEPT_MIN && raw <= TOP_ACCEPT_MAX
                   ? ReaderButton::TOP : ReaderButton::UNKNOWN;
    }
    if (raw <= THRESHOLD_2) {
        return raw >= MIDDLE_ACCEPT_MIN && raw <= MIDDLE_ACCEPT_MAX
                   ? ReaderButton::MIDDLE : ReaderButton::UNKNOWN;
    }
    if (raw <= THRESHOLD_3) {
        return raw >= BOTTOM_ACCEPT_MIN && raw <= BOTTOM_ACCEPT_MAX
                   ? ReaderButton::BOTTOM : ReaderButton::UNKNOWN;
    }
    return raw >= NONE_ACCEPT_MIN && raw <= NONE_ACCEPT_MAX
               ? ReaderButton::NONE : ReaderButton::UNKNOWN;
}

ReaderButton readButton() {
    return decodeButtonAdc(readButtonRaw());
}

bool pollButtonEvent(ButtonEvent& event) {
    const int raw = readButtonRaw();
    const ReaderButton decoded = decodeButtonAdc(raw);
    const uint32_t now = buttonMillis();
    if (decoded != candidate) {
        candidate = decoded;
        candidate_since_ms = now;
        return false;
    }
    if (now - candidate_since_ms < DEBOUNCE_MS || decoded == ReaderButton::UNKNOWN) {
        return false;
    }
    if (decoded == ReaderButton::NONE) {
        if (active == ReaderButton::NONE) return false;
        event = {ButtonEventType::RELEASE, active, raw};
        active = ReaderButton::NONE;
        return true;
    }
    if (active != ReaderButton::NONE) return false;
    active = decoded;
    event = {ButtonEventType::PRESS, active, raw};
    return true;
}

const char* buttonName(ReaderButton button) {
    switch (button) {
        case ReaderButton::NONE: return "NONE";
        case ReaderButton::TOP: return "TOP";
        case ReaderButton::MIDDLE: return "MIDDLE";
        case ReaderButton::BOTTOM: return "BOTTOM";
        default: return "UNKNOWN";
    }
}

}  // namespace adc_buttons
