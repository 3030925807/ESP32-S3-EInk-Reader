// Extend the pinned EPDiy LCD backend in its own translation unit so the same
// line length drives both LCD blanking and CKV. The regular frame ISR is reused.
#include "lcd_driver.c"
#include "panel_timing.h"

bool reader_check_timing(unsigned us,bool after_frame) {
    const unsigned clocks=us*ReaderPixelMHz;
    const rmt_item32_t item=RMTMEM.chan[RMT_CKV_CHAN].data32[0];
    return !runtime_lcd_busy && descriptor_pixel_clock_hz==ReaderPixelMHz*1000000 &&
        configured_pixel_clock_hz==descriptor_pixel_clock_hz && effective_pixel_clock_hz==configured_pixel_clock_hz &&
        lcd.line_length_us==us && lcd.line_cycles==clocks && lcd.lcd_res_h==234 &&
        lcd.config.le_high_time==ReaderLatchClocks && lcd.config.line_front_porch==4 &&
        item.level0==1 && item.duration0==60 && item.level1==0 && item.duration1==10*us-60 &&
        (!after_frame || (lcd.hal.dev->lcd_ctrl1.lcd_ht_width==clocks-1 &&
            lcd.hal.dev->lcd_ctrl1.lcd_ha_width==233 &&
            lcd.hal.dev->lcd_ctrl.lcd_hb_front==ReaderLatchClocks+4-1 &&
            lcd.hal.dev->lcd_ctrl2.lcd_hsync_width==ReaderLatchClocks-1));
}
bool reader_set_row_period(unsigned us) {
    if (runtime_lcd_busy || (us!=ReaderFastRowUs && us!=ReaderCleanRowUs && us!=ReaderDeepRowUs))
        return false;
    lcd.config.le_high_time=ReaderLatchClocks;
    lcd.line_length_us=us;
    lcd.line_cycles=us*ReaderPixelMHz;
    ckv_rmt_build_signal();
    return reader_check_timing(us,false);
}
