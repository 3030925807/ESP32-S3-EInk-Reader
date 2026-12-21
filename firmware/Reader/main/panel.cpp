#include "panel.h"
#include "driver/gpio.h"
#include "epdiy.h"
#include "epd_board.h"
#include "epd_highlevel.h"
#include "esp_heap_caps.h"
#include "esp_private/esp_clk.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "direct_b_prepare.h"
#include "read_ahead.h"
#include "direct_b_lut.h"
#include "du_white_fused.h"
#include "du20_reference_map.h"
#include "hybrid_startup_admission.h"
#include "init_success_log_scope.h"

extern "C" void epd_line_queue_diagnostics_configure(uint32_t,uint32_t);
extern "C" void epd_line_queue_diagnostics_configure_prep_task(int,uint32_t,uint32_t,int32_t);
extern "C" void reader_lcd_use_planes(const int8_t* map);
namespace panel {
namespace db=direct_b;
static uint8_t* difference=nullptr;
static bool dirty[db::kHeight];
static int8_t bodyPhaseMap[Q38_SCAN_COUNT];
static bool initialized=false;
static volatile bool driving=false, fault=false;
static volatile int64_t deadline=0;
static int64_t paintLowUs=0;
static int64_t driveUs=0;
static uint32_t changedPixels=0;
static const EpdWaveformPhases* cursorDu=nullptr;
int64_t lastPaintLowUs() { return paintLowUs; }
int64_t lastDriveUs() { return driveUs; }
uint32_t lastChangedPixels() { return changedPixels; }
void low() { gpio_set_level(GPIO_NUM_46,0); }
bool isLow() { return !gpio_get_level(GPIO_NUM_46); }
static void watchdog(void*) {
    for (;;) {
        if (driving && esp_timer_get_time()>deadline) { fault=true; low(); driving=false; }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
static bool allocateDifference() {
    if (!difference)
        difference=static_cast<uint8_t*>(heap_caps_malloc(2*db::kBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    return difference!=nullptr;
}
bool prepareNext(const uint8_t* source,const uint8_t* target,uint32_t& changed,
                 const reader::ContinueWork& keepGoing) {
    return isLow() && !fault && allocateDifference() &&
        reader::prepareBodyPlanes(source,target,difference,dirty,changed,keepGoing);
}
bool init() {
    if (initialized) return isLow() && !fault;
    hybrid_startup::DuAudit audit;
    if (!isLow() || !hybrid_startup::validateQ38(&db::kLuts[0][0],sizeof(db::kLuts)) ||
        !q38_map_phases(db::kLuts,bodyPhaseMap) ||
        !hybrid_startup::validateDu(epdiy_ED047TC2,hybrid_startup::kSourceRange8Index,
            du20_reference::kReferencePhase,21,&du20_reference::kLuts[0][0],sizeof(du20_reference::kLuts),audit))
        return false;
    // validateDu verified all 22 source phases, including the repeated phase 20 and terminal 21.
    for (unsigned i=0;i<epdiy_ED047TC2.num_modes;++i) {
        const auto* mode=epdiy_ED047TC2.mode_data[i];
        if (mode->type==MODE_DU) cursorDu=mode->range_data[hybrid_startup::kSourceRange8Index];
    }
    if (!cursorDu || cursorDu->phases!=22) return false;
    if (!allocateDifference()) return false;
    static EpdDisplay_t display=ED078KC1;
    display.bus_speed=ReaderPixelMHz;
    // This direct-GPIO46 board leaves I2C0 to the keyboard. The seller's
    // optional teardown sends PCA9555 register indices to its address (0x20).
    static EpdBoardDefinition board=epd_board_v7;
    board.deinit=nullptr;
    { EpdInitSuccessLogScope quiet; epd_init(&board,&display,EPD_LUT_64K); }
    low(); epd_set_vcom(1500); epd_set_rotation(EPD_ROT_INVERTED_PORTRAIT);
    EpdLcdClockDiagnostics clock={}; EpdRuntimeDiagnostics idle={};
    initialized=epd_get_lcd_clock_diagnostics(&clock) && reader_set_row_period(ReaderFastRowUs) &&
        clock.cache_line_size_bytes==64 && epd_get_runtime_diagnostics(&idle) && !idle.lcd_frame_start_count &&
        !idle.vsync_count && !idle.lcd_busy && xTaskCreatePinnedToCore(watchdog,"panel_guard",2048,nullptr,5,nullptr,0)==pdPASS;
    return initialized;
}
static void high() {
    deadline=esp_timer_get_time()+12000000; driving=true; gpio_set_level(GPIO_NUM_46,1);
}
static void endDrive() { low(); driving=false; }
bool condition(const reader::Conditioning& profile) {
    if (!initialized || !isLow() || fault) return false;
    if (!reader_set_row_period(profile.rowUs)) return false;
    const unsigned scans=profile.scans();
    epd_reset_runtime_diagnostics(); high();
    for (unsigned i=0; i<scans && !fault; ++i) epd_push_pixels(epd_full_screen(),12,profile.drive(i));
    endDrive();
    EpdRuntimeDiagnostics r={};
    bool valid=!fault && isLow() && reader_check_timing(profile.rowUs,true) && epd_get_runtime_diagnostics(&r) &&
        r.lcd_frame_start_count==scans && r.vsync_count==2*scans && !r.lcd_busy;
    printf("[READER CONDITION] valid=%d lcd=%u vsync=%u GPIO46=%d MHz=%d row_us=%d\n",valid,
        unsigned(r.lcd_frame_start_count),unsigned(r.vsync_count),!isLow(),ReaderPixelMHz,profile.rowUs);
    return valid;
}
bool paint(uint8_t* source,uint8_t* target,reader::Refresh refresh,bool cursorTest,
           const uint32_t* preparedChanges,q38_fault::Sink onFault,bool bodyTurn,reader::CursorBand band) {
    auto rejectBeforeDraw=[&]() {
        if (onFault) {
            q38_fault::Details details;
            details.watchdog=fault;
            onFault(details);
        }
        return false;
    };
    if (!initialized || !isLow() || !target || fault) return rejectBeforeDraw();
    const bool fromWhite=refresh==reader::Refresh::Slow;
    const bool du22=refresh==reader::Refresh::Du22;
    const bool usePlanes=refresh==reader::Refresh::Q38;
    changedPixels=0;
    if (fromWhite) du_white_fused::prepare(target,difference,dirty,db::kWidth,db::kHeight);
    else if (usePlanes) {
        if (bodyTurn && preparedChanges) changedPixels=*preparedChanges;
        else if (!source || !reader::prepareBodyPlanes(source,target,difference,dirty,changedPixels))
            return rejectBeforeDraw();
        if (cursorTest && (!changedPixels || changedPixels>reader::MaxCursorPixels)) return rejectBeforeDraw();
    }
    else if (du22 && band.end>band.first) {
        if (!source || band.first<0 || band.end>int(db::kHeight)) return rejectBeforeDraw();
        // The LCD producer emits NOP data for unmarked rows without reading difference.
        memset(dirty,0,sizeof(dirty));
        for (int y=band.first;y<band.end;++y) {
            const size_t begin=y*(db::kWidth/2);
            for (size_t i=begin;i<begin+db::kWidth/2;++i) {
                const uint8_t a=source[i], b=target[i], delta=a^b;
                if (db::threshold(a)!=a || db::threshold(b)!=b) return rejectBeforeDraw();
                difference[2*i]=(a&15)|(b<<4);
                difference[2*i+1]=(a>>4)|(b&0xf0);
                changedPixels+=bool(delta&8)+bool(delta&128);
                dirty[y]|=delta!=0;
            }
        }
        if (!changedPixels || changedPixels>reader::MaxCursorPixels) return rejectBeforeDraw();
    } else {
        const auto diff=db::prepare(source,target,difference,dirty);
        if (!diff.valid) return rejectBeforeDraw();
        changedPixels=diff.changed_pixels;
        if ((cursorTest || du22) && (!changedPixels || changedPixels>reader::MaxCursorPixels)) return rejectBeforeDraw();
    }
    const unsigned scans=du22?22:(fromWhite?21:38);
    const uint8_t* lut=du22?cursorDu->luts:(fromWhite?&du20_reference::kLuts[0][0]:&db::kLuts[0][0]);
    EpdWaveformPhases phases={int(scans),lut,nullptr};
    const EpdWaveformPhases* ranges[]={&phases};
    EpdWaveformMode mode={static_cast<uint8_t>(fromWhite || du22 ? MODE_DU : MODE_GC16),1,ranges};
    const EpdWaveformMode* modes[]={&mode};
    EpdWaveformTempInterval temperature={24,27};
    EpdWaveform waveform={1,1,modes,&temperature};
    epd_reset_runtime_diagnostics(); epd_reset_line_queue_diagnostics();
    epd_line_queue_diagnostics_configure(64,48);
    for (int i=0;i<2;++i) epd_line_queue_diagnostics_configure_prep_task(i,4096,24,i);
    if (!heap_caps_check_integrity_all(false)) return rejectBeforeDraw();
    const unsigned rowUs=fromWhite ? ReaderCleanRowUs : ReaderFastRowUs;
    if (!reader_set_row_period(rowUs)) return rejectBeforeDraw();
    reader_lcd_use_planes(usePlanes ? bodyPhaseMap : nullptr);
    high();
    const int64_t driveStart=esp_timer_get_time();
    auto result=epd_draw_base(epd_full_screen(),difference,epd_full_screen(),
        static_cast<EpdDrawMode>(mode.type|MODE_PACKING_1PPB_DIFFERENCE),24,dirty,&waveform);
    endDrive();
    paintLowUs=esp_timer_get_time();
    reader_lcd_use_planes(nullptr);
    driveUs=paintLowUs-driveStart;
    EpdRuntimeDiagnostics r={}; EpdLineQueueDiagnostics q={};
    epd_finalize_line_queue_diagnostics();
    // Snapshot both sources after LOW, even when the driver has already reported an error.
    const bool haveRuntime=epd_get_runtime_diagnostics(&r);
    const bool haveQueue=epd_get_line_queue_diagnostics(&q);
    bool valid=result==EPD_DRAW_SUCCESS && !fault && isLow() && reader_check_timing(rowUs,true) && haveRuntime && haveQueue &&
        !r.lcd_busy && r.current_frame==int(scans) &&
        r.cycle_frames==int(scans) && r.lcd_frame_start_count==scans && r.vsync_count==2*scans &&
        q.completed_phase_count==scans && !q.prefill_timeout_count &&
        !q.queue_empty_count[0] && !q.queue_empty_count[1] &&
        q.queue_push_count[0]+q.queue_push_count[1]==(db::kHeight+4)*scans &&
        q.queue_pop_count[0]+q.queue_pop_count[1]==(db::kHeight+4)*scans &&
        q.prep_task_stack_size==4096 && q.prep_task_priority[0]==24 && q.prep_task_priority[1]==24 &&
        q.prep_task_core[0]==0 && q.prep_task_core[1]==1 &&
        q.prep_task_stack_free_min_during_refresh[0] && q.prep_task_stack_free_min_during_refresh[1] &&
        esp_clk_cpu_freq()==240000000 && heap_caps_check_integrity_all(false);
    // The UART may disappear on the very turn being diagnosed. Persist before printing.
    if (!valid && onFault) {
        q38_fault::Details details;
        details.point=q38_fault::Point::DriveCheck;
        details.drawError=result;
        details.watchdog=fault;
        if (haveRuntime) {
            details.renderError=r.render_error;
            details.phase=r.current_frame;
            details.lcdStarts=r.lcd_frame_start_count;
            details.vsync=r.vsync_count;
        }
        if (haveQueue) {
            details.completed=q.completed_phase_count;
            details.prefillTimeouts=q.prefill_timeout_count;
            details.empty[0]=q.queue_empty_count[0];
            details.empty[1]=q.queue_empty_count[1];
            details.firstEmptyPhase=q.first_empty_frame;
            details.firstEmptyLine=q.first_empty_line;
            details.firstEmptyQueue=q.first_empty_queue;
        }
        onFault(details);
    }
    printf("[READER DRIVE] valid=%d scans=%u lcd=%u vsync=%u GPIO46=%d MHz=%d row_us=%u local_rows=%d drive_us=%lld\n",valid,scans,
        unsigned(r.lcd_frame_start_count),unsigned(r.vsync_count),!isLow(),ReaderPixelMHz,rowUs,
        du22 ? band.end-band.first : 0,driveUs);
    if (bodyTurn && usePlanes)
        printf("[BODY Q38] prepared=%d changed=%u valid=%d drive_us=%lld\n",
               preparedChanges!=nullptr,changedPixels,valid,driveUs);
    if (!valid) {
        printf("[READER DRIVE ERROR] code=%X watchdog=%d drive_us=%lld runtime_valid=%d queue_valid=%d\n",
            unsigned(result),int(fault),driveUs,haveRuntime,haveQueue);
        if (haveRuntime)
            printf("[READER LCD ERROR] code=%X phase=%u/%u busy=%d prepared=%u consumed=%u\n",
                r.render_error,r.current_frame,r.cycle_frames,r.lcd_busy,r.lines_prepared,r.lines_consumed);
        if (haveQueue)
            printf("[READER QUEUE ERROR] done=%u prefill_timeout=%u empty=%u,%u push=%u,%u pop=%u,%u "
                   "first_empty_phase=%u line=%u owner=%u levels=%u,%u\n",
                q.completed_phase_count,q.prefill_timeout_count,q.queue_empty_count[0],q.queue_empty_count[1],
                q.queue_push_count[0],q.queue_push_count[1],q.queue_pop_count[0],q.queue_pop_count[1],
                q.first_empty_frame,q.first_empty_line,q.first_empty_queue,q.first_empty_queue_level[0],q.first_empty_queue_level[1]);
    }
    return valid;
}
}
