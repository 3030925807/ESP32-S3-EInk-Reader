#include "reader_buttons.h"
#include "refresh.h"
#include "navigation.h"
#include <cassert>
#include <cstring>

using namespace reader;
using namespace adc_buttons;

static void testButtons() {
    PcfKeys external;
    const ButtonAction mapped[]={ButtonAction::Up,ButtonAction::Down,ButtonAction::Select,
                                 ButtonAction::Back,ButtonAction::CleanCurrent};
    int64_t sampleUs=0;
    auto sample=[&](uint8_t port) { sampleUs+=20000; return external.sample(port,sampleUs); };
    auto quiet=[&](uint8_t port) { assert(sample(port)==ButtonAction::None); };
    quiet(0xef); quiet(0xef); // held across reset
    for (unsigned bit=0;bit<5;++bit) {
        const uint8_t low=uint8_t(0xff^(1u<<bit));
        quiet(0xff); quiet(0xff);
        quiet(low); quiet(0xff); quiet(low); // bounce
        assert(sample(low)==(bit==3 ? ButtonAction::None : mapped[bit]));
        for (int i=0;i<40;++i) quiet(low);
        quiet(0xff); quiet(low); quiet(low); // release bounce
        if (bit==3) { quiet(0xff); assert(sample(0xff)==ButtonAction::Back); }
    }
    quiet(0xff); quiet(0xff); quiet(0xfc); quiet(0xfc); quiet(0xfd); quiet(0xfd);
    quiet(0xff); quiet(0xff); quiet(0x7f); quiet(0xef); quiet(0xef); // unused bit low
    external=PcfKeys{}; quiet(0xef); quiet(0xef); // still held after a read error
    quiet(0xff); quiet(0xff); quiet(0xef);
    assert(sample(0xef)==ButtonAction::CleanCurrent);
    for (int64_t duration:{PcfKeys::SleepHoldUs-1,PcfKeys::SleepHoldUs,PcfKeys::SleepHoldUs+2000000}) {
        quiet(0xff); quiet(0xff); quiet(0xf7);
        const int64_t start=sampleUs;
        quiet(0xf7);
        sampleUs=start+duration-20000;
        quiet(0xff); // threshold is measured to the first release sample
        assert(sample(0xff)==(duration<PcfKeys::SleepHoldUs ? ButtonAction::Back : ButtonAction::Sleep));
        quiet(0xff);
    }
    quiet(0xf7); quiet(0xf7); quiet(0xf5); quiet(0xf7); quiet(0xff); quiet(0xff);
    external=PcfKeys{}; // wake press must not turn into Back/Sleep
    quiet(0xf7); quiet(0xf7); sampleUs+=4000000; quiet(0xff); quiet(0xff);
    ReaderButtons input;
    const ButtonEvent down{ButtonEventType::PRESS,ReaderButton::MIDDLE,1955};
    const ButtonEvent up{ButtonEventType::RELEASE,ReaderButton::MIDDLE,4095};
    // Ignore a button already held at boot or during the last display operation.
    assert(input.update(0,false,&down)==ButtonAction::None);
    assert(input.update(2000000,true,&up)==ButtonAction::None);
    int64_t now=2060000;
    for (int64_t duration:{int64_t(90000),ReaderButtons::LongPressUs-1,
                          int64_t(ReaderButtons::LongPressUs),int64_t(5000000)}) {
        assert(input.update(now,true,nullptr)==ButtonAction::None);
        assert(input.update(now+1,false,&down)==ButtonAction::None);
        assert(input.update(now+duration,false,nullptr)==ButtonAction::None);
        const ButtonAction expected=duration>=ReaderButtons::LongPressUs ? ButtonAction::CleanCurrent : ButtonAction::Select;
        assert(input.update(now+1+duration,true,&up)==expected);
        now+=duration+2;
        assert(input.update(now,true,&up)==ButtonAction::None);
        now+=60000;
    }
    for (ReaderButton key:{ReaderButton::TOP,ReaderButton::BOTTOM}) {
        ButtonEvent press{ButtonEventType::PRESS,key,0},release{ButtonEventType::RELEASE,key,4095};
        input.update(now,true,nullptr);
        assert(input.update(now+1,false,&press)==(key==ReaderButton::TOP?ButtonAction::Up:ButtonAction::Down));
        assert(input.update(now+2000000,false,&press)==ButtonAction::None);
        assert(input.update(now+2000001,true,&release)==ButtonAction::None);
        now+=2060001;
    }
}

static void testPolicies() {
    for (unsigned count=0;count<=3;++count) {
        for (bool known:{false,true}) {
            assert(chooseRefresh(DisplayRequest::CleanCurrent,true,known,count)==Refresh::Clean66);
            assert(chooseRefresh(DisplayRequest::CleanCurrent,false,known,count)==Refresh::Refuse);
            assert(chooseRefresh(DisplayRequest::OpenShelf,true,known,count)==Refresh::Same);
            assert(chooseRefresh(DisplayRequest::OpenShelf,false,known,count)==Refresh::Slow);
            assert(chooseRefresh(DisplayRequest::Navigate,true,known,count)==Refresh::Same);
            assert(chooseRefresh(DisplayRequest::Navigate,false,known,count)==
                   (known && count<3 ? Refresh::Q38 : Refresh::Slow));
            assert(chooseRefresh(DisplayRequest::Cursor,false,known,count)==(known ? Refresh::Du22 : Refresh::Slow));
            assert(chooseRefresh(DisplayRequest::ListPage,false,known,count)==(known ? Refresh::Q38 : Refresh::Slow));
            assert(chooseRefresh(DisplayRequest::EnterReading,false,known,count)==Refresh::Slow);
            assert(chooseRefresh(DisplayRequest::EnterReading,true,known,count)==Refresh::Same);
            assert(chooseRefresh(DisplayRequest::MeasureQ38,false,known,count)==
                   (known ? Refresh::Q38 : Refresh::Refuse));
            assert(chooseRefresh(DisplayRequest::MeasureDu22,false,known,count)==
                   (known ? Refresh::Du22 : Refresh::Refuse));
            assert(chooseRefresh(DisplayRequest::MeasureDu22,true,known,count)==Refresh::Same);
        }
    }
    assert(ReaderPixelMHz==40 && SlowClean.rowUs==22 && SlowClean.scans()==16);
    assert(DeepClean.rowUs==49 && DeepClean.scans()==66);
    for (int i=0;i<16;++i) assert(SlowClean.drive(i)==(i<7?0:i<14?1:2));
    for (int i=0;i<66;++i) assert(DeepClean.drive(i)==(i%22<10?0:i%22<20?1:2));
}

int main() {
    testButtons();
    testPolicies();
    puts("PASS input gestures and refresh policies");
}
