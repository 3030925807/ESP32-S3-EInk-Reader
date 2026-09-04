#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <cstdint>
#endif

namespace adc_buttons {

enum class ReaderButton : uint8_t {
    NONE,
    TOP,
    MIDDLE,
    BOTTOM,
    UNKNOWN,
};

enum class ButtonEventType : uint8_t {
    PRESS,
    RELEASE,
};

struct ButtonEvent {
    ButtonEventType type;
    ReaderButton button;
    int raw;
};

constexpr int BUTTON_ADC_GPIO = 19;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr uint32_t DEBOUNCE_MS = 40;

void initAdcButtons();
int readButtonRaw();
ReaderButton decodeButtonAdc(int raw);
ReaderButton readButton();
bool pollButtonEvent(ButtonEvent& event);
const char* buttonName(ReaderButton button);

}  // namespace adc_buttons
