#pragma once

#include "AdcButtons.h"

namespace reader {
enum class ButtonAction { None, Up, Down, Select, CleanCurrent, Back, Sleep };

// Input edges have already passed the ADC driver's 40 ms debounce.
// Resolve the middle key only on release so one gesture cannot navigate and clean.
class ReaderButtons {
public:
    static constexpr int64_t LongPressUs = 1500000;
    ButtonAction poll();
    int64_t lastHoldUs=0;
    ButtonAction update(int64_t now, bool idle, const adc_buttons::ButtonEvent* edge) {
        using namespace adc_buttons;
        if (!ready) {
            if (!idle) idleSince=-1;
            else if (idleSince<0) idleSince=now;
            else if (now-idleSince>=60000) ready=true;
            return ButtonAction::None;
        }
        if (!edge) return ButtonAction::None;
        ButtonAction action=ButtonAction::None;
        if (edge->button==ReaderButton::MIDDLE) {
            if (edge->type==ButtonEventType::PRESS) {
                if (middleSince<0) middleSince=now;
            } else if (middleSince>=0) {
                action=now-middleSince>=LongPressUs ? ButtonAction::CleanCurrent : ButtonAction::Select;
            }
        } else if (edge->type==ButtonEventType::PRESS && middleSince<0) {
            if (edge->button==ReaderButton::TOP) action=ButtonAction::Up;
            if (edge->button==ReaderButton::BOTTOM) action=ButtonAction::Down;
        }
        if (action!=ButtonAction::None) {
            const int64_t duration=middleSince<0 ? 0 : now-middleSince;
            *this=ReaderButtons{};
            lastHoldUs=duration;
        }
        return action;
    }
private:
    bool ready=false;
    int64_t idleSince=-1, middleSince=-1;
};

// Input samples are taken at least 20 ms apart. Require a confirmed release
// at startup and between gestures, including after a chord or a failed read.
class PcfKeys {
public:
    static constexpr int64_t SleepHoldUs=3000000;
    ButtonAction sample(uint8_t port,int64_t now) {
        const uint8_t pressed=static_cast<uint8_t>(~port);
        if (pressed && pressed!=0x08) backSince=-1;
        if (pressed && ((pressed & 0xe0) || (pressed & (pressed-1)))) armed=false;
        if (port!=previous) {
            edgeTime=now;
            previous=port;
            return ButtonAction::None;
        }
        if (!pressed) {
            armed=true;
            if (backSince>=0) {
                const bool sleep=edgeTime-backSince>=SleepHoldUs;
                backSince=-1;
                return sleep ? ButtonAction::Sleep : ButtonAction::Back;
            }
        }
        if (!pressed || !armed) return ButtonAction::None;
        armed=false;
        switch (pressed) {
            case 0x01: return ButtonAction::Up;
            case 0x02: return ButtonAction::Down;
            case 0x04: return ButtonAction::Select;
            case 0x08: backSince=edgeTime; return ButtonAction::None;
            case 0x10: return ButtonAction::CleanCurrent;
            default: return ButtonAction::None;
        }
    }
private:
    int previous=-1;
    int64_t edgeTime=0, backSince=-1;
    bool armed=false;
};

// One foreground owner across USB book transfer, navigation and page prefetch.
class ReaderInput {
public:
    void begin();
    bool sleepUntilBack();
    ButtonAction poll();
    void requireRelease() { adc=ReaderButtons{}; keys=PcfKeys{}; }
    int64_t lastHoldUs=0;
private:
    ReaderButtons adc;
    PcfKeys keys;
    bool connected=false, readFailed=false;
    int64_t nextSampleUs=0;
};
}
