"""Run the Reader's light sleep loop against a scripted GPIO, timer and PCF8574."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
reader = root / "firmware/Reader"
source = (reader / "main/reader_buttons.cpp").read_text(encoding="utf-8")
loop = source[source.index("bool ReaderInput::sleepUntilBack()"):].strip()
with tempfile.TemporaryDirectory(dir=root / "build") as tmp:
    work = Path(tmp)
    (work / "loop.inc").write_text(loop, encoding="utf-8")
    (work / "check.cpp").write_text(r'''
#include "reader_buttons.h"
#include <cassert>
#include <cstdio>
#include <vector>
namespace reader {
enum { GPIO_NUM_46=46, ESP_OK=0, ESP_FAIL=-1, ESP_SLEEP_WAKEUP_TIMER=1,
       KeyBus=0, KeyAddress=0x20, Timeout=30 };
using esp_err_t=int;
bool high=false, held=false, timer=false;
int cycles=0, sleepError=0;
std::vector<int> samples;
int gpio_get_level(int pin) {assert(pin==46); return high;}
int gpio_hold_en(int) {assert(!high && !held); held=true; return 0;}
int gpio_hold_dis(int) {assert(held && !timer && !high); held=false; return 0;}
int gpio_set_level(int pin,int value) {assert(pin==46 && value==0); return 0;}
int esp_sleep_enable_timer_wakeup(int us) {assert(held && us==400000); timer=true; return 0;}
int esp_sleep_disable_wakeup_source(int src) {assert(timer && src==1); timer=false; return 0;}
int esp_light_sleep_start() {assert(held && timer); ++cycles; return sleepError;}
int i2c_master_read_from_device(int bus,int addr,uint8_t* dst,int len,int) {
    assert(held && timer && bus==0 && addr==0x20 && len==1 && !samples.empty());
    int v=samples.front(); samples.erase(samples.begin());
    if (v<0) return -1;
    *dst=v; return 0;
}
void vTaskDelay(int) {}
int pdMS_TO_TICKS(int n) {return n;}
const char* esp_err_to_name(int e) {return e?"error":"ok";}
void ReaderInput::begin() {connected=true;}
#include "loop.inc"
int main() {
    using namespace reader;
    ReaderInput buttons;
    assert(buttons.sleepUntilBack() && cycles==0);
    buttons.begin(); high=true;
    assert(!buttons.sleepUntilBack() && cycles==0 && !held);
    high=false;
    samples={0xff,0xfe,0xef,0xf5,0xf7,0xff,0xf7,0xf7};
    assert(buttons.sleepUntilBack() && cycles==6 && samples.empty() && !held && !timer);
    samples={-1};
    assert(buttons.sleepUntilBack() && cycles==7 && !held && !timer);
    sleepError=-1;
    assert(buttons.sleepUntilBack() && cycles==8 && !held && !timer);
    puts("PASS sleep/wake, other keys, debounce, read and sleep failures, GPIO46 guard");
}
''', encoding="utf-8")
    cxx = os.environ.get("CXX") or shutil.which("g++") or "g++"
    exe = work / "sleep-test.exe"
    subprocess.run([cxx, "-std=c++14", "-static", "-I", reader, "-I", root/"libraries/AdcButtons/src",
                    work/"check.cpp", "-o", exe], check=True)
    subprocess.run([exe], check=True)
