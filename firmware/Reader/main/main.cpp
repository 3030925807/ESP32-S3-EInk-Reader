#include "navigation.h"
#include "read_ahead.h"
#include "slow_page_cache.h"
#include "panel.h"
#include "battery.h"
#include "usb_books.h"
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/rtc.h"
#include "esp_private/esp_clk.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdmmc_cmd.h"
#include <algorithm>
#include <cstring>
#include <fcntl.h>

namespace {
using namespace reader;
constexpr char Root[]="/sdcard";
enum Stage : uint32_t { Active=1, Handoff, TargetActive, Complete, Settled };
struct Record { uint32_t magic, sequence, nonce, stage; uint8_t quick, appearance; uint16_t reserved; uint32_t frame; View view; uint32_t checksum; };
static_assert(sizeof(Record)==60 && offsetof(Record,frame)==20, "display journal layout");
struct Ticket { uint32_t seq, nonce, record, checksum; };
RTC_NOINIT_ATTR Ticket ticket;
// Optional cache hint. Only the independently checked one-use ticket authorizes DU20.
struct SlowPageHint { uint32_t targetNonce, record, sourceNonce, checksum; };
RTC_NOINIT_ATTR SlowPageHint slowPageHint;
constexpr char SlowPageFile[]="/sdcard/reader/NEXTPG.C01";
// Read-only evidence across the planned restart, including when UART drops.
// Only the existing one-use ticket can authorize drawing.
struct CleanReceipt { uint32_t seq,nonce,frame,checksum; };
RTC_NOINIT_ATTR CleanReceipt cleanReceipt;
// Measurement only. The display journal and one-use ticket retain sole redraw authority.
struct OpenTrace {
    uint64_t releaseTick;
    int64_t releaseUs;
    uint32_t sourceSeq, path, calibration, holdMs, isolated, crossedReset;
    uint32_t feedbackMs, totalMs, cached, feedbackFrame, targetFrame, embedded;
    Volume::OpenTimes work;
    uint32_t checksum;
};
RTC_NOINIT_ATTR OpenTrace opening;
uint32_t directorySeq=0,directoryPrepareMs=0,directoryTotalMs=0;
// Read-only diagnostic. The existing ticket alone authorizes drawing after a restart.
struct BodyEntry { uint32_t seq,nonce,sourceScreen; };
RTC_NOINIT_ATTR BodyEntry bodyEntry;
uint32_t bodyFromWhiteSeq=0;
bool coldArmed=false;
void sealTrace() { opening.checksum=crc32(&opening,offsetof(OpenTrace,checksum)); }
bool traceValid() {
    return opening.sourceSeq && opening.calibration &&
           opening.checksum==crc32(&opening,offsetof(OpenTrace,checksum));
}
Record state={};
nvs_handle_t journal;
Reader ui;
uint8_t *front=nullptr, *back=nullptr;
sdmmc_card_t* card=nullptr;
bool known=false;
NextPage nextPage;
struct TurnTiming {
    uint32_t sequence, page;
    bool differenceHit;
    int64_t keyToLow;
};
TurnTiming lastPrefetched={};
struct CursorSample {
    uint32_t seq, source, target, changed, totalUs, driveUs;
};
CursorSample cursorSamples[4]={};
unsigned cursorCount=0;
bool cursorArmed=false;
void reportCursor(unsigned i) {
    const auto& s=cursorSamples[i];
    printf("[CURSOR TIME] step=%u seq=%u mode=%s key=%s from=%08X to=%08X changed=%u total_us=%u drive_us=%u GPIO46=0\n",
        i+1,s.seq,i<2?"Q38":"DU22",(i%2)?"UP":"DOWN",s.source,s.target,s.changed,s.totalUs,s.driveUs);
}
[[noreturn]] void stop(int line) {
    panel::low();
    printf("[READER STOP] line=%d stage=%lu GPIO46=0\n",line,(unsigned long)state.stage);
    for (;;) vTaskDelay(portMAX_DELAY);
}
#define REQUIRE(x) do { if (!(x)) stop(__LINE__); } while (0)
bool mount() {
    if (card || !panel::isLow()) return false;
    sdmmc_host_t host=SDSPI_HOST_DEFAULT(); host.slot=SPI2_HOST; host.max_freq_khz=20000;
    spi_bus_config_t bus={};
    bus.mosi_io_num=38; bus.miso_io_num=1; bus.sclk_io_num=2;
    bus.quadwp_io_num=-1; bus.quadhd_io_num=-1; bus.max_transfer_sz=4096;
    if (spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_CH_AUTO)!=ESP_OK) return false;
    sdspi_device_config_t slot=SDSPI_DEVICE_CONFIG_DEFAULT(); slot.gpio_cs=GPIO_NUM_0; slot.host_id=SPI2_HOST;
    esp_vfs_fat_sdmmc_mount_config_t cfg={}; cfg.format_if_mount_failed=false;
    cfg.max_files=6; cfg.allocation_unit_size=16384;
    if (esp_vfs_fat_sdspi_mount(Root,&host,&slot,&cfg,&card)!=ESP_OK) {
        card=nullptr; spi_bus_free(SPI2_HOST); return false;
    }
    return true;
}
void detach() {
    REQUIRE(panel::isLow() && card && ui.suspendCard());
    REQUIRE(esp_vfs_fat_sdcard_unmount(Root,card)==ESP_OK); card=nullptr;
    REQUIRE(spi_bus_free(SPI2_HOST)==ESP_OK);
    REQUIRE(gpio_set_direction(GPIO_NUM_38,GPIO_MODE_INPUT)==ESP_OK);
    REQUIRE(gpio_set_intr_type(GPIO_NUM_38,GPIO_INTR_NEGEDGE)==ESP_OK);
}
void attach() { REQUIRE(mount() && ui.resumeCard()); }
bool valid(const Record& r) {
    return r.magic==0x31524955 && r.sequence && r.nonce && r.stage>=Active && r.stage<=Settled &&
        r.quick<=3 && r.appearance<=6 && !r.reserved && r.checksum==crc32(&r,sizeof(r)-4);
}
void save(Stage stage) {
    REQUIRE(panel::isLow());
    state.stage=stage; state.checksum=crc32(&state,sizeof(state)-4);
    REQUIRE(valid(state) && nvs_set_blob(journal,"display",&state,sizeof(state))==ESP_OK &&
            nvs_commit(journal)==ESP_OK);
    Record actual; size_t len=sizeof(actual);
    REQUIRE(nvs_get_blob(journal,"display",&actual,&len)==ESP_OK && len==sizeof(actual) &&
            !memcmp(&actual,&state,len));
}
bool priorNovel() {
    // The installed five-page test's verified final NVS wire, opened read-only.
    const uint32_t final[]={0x354c564e,0x0000a267,0x0e8b6c5e,0x78642e95,
                            0xdc88c760,0x113b97d6,0x4db4c0b0,0xbe34f09d};
    nvs_handle_t old;
    if (nvs_open("b5_ext_v1",NVS_READONLY,&old)!=ESP_OK) return false;
    uint32_t actual[8]; size_t len=sizeof(actual);
    bool ok=nvs_get_blob(old,"state",actual,&len)==ESP_OK && len==sizeof(actual) && !memcmp(final,actual,len);
    nvs_close(old); return ok;
}
void render() {
    REQUIRE(card && panel::isLow() && ui.drawCurrent(front));
}
void prepareNext(const std::function<ButtonAction()>& pollAction) {
    if (!known || !card || state.stage!=Settled || ui.screen!=Screen::Reading ||
        ui.page+1>=ui.volume.starts.size() || nextPage.sequence==state.sequence) return;
    const View source=ui.view();
    if (memcmp(&source,&state.view,sizeof(source)) || !panel::isLow()) return;
    nextPage={};
    nextPage.sequence=state.sequence;
    nextPage.sourceCrc=state.frame;
    auto keepGoing=[&]() {
        const auto action=pollAction();
        return action==ButtonAction::None || action==ButtonAction::Down;
    };
    if (!nextPage.renderNext(ui,front,keepGoing)) return;
    const Refresh nextRefresh=chooseRefresh(DisplayRequest::Navigate,false,true,state.quick);
    if (nextRefresh==Refresh::Q38)
        nextPage.hasDifference=panel::prepareNext(back,front,nextPage.changed,keepGoing);
    nextPage.ready=keepGoing();
    if (nextPage.ready && nextRefresh==Refresh::Slow && state.sequence<UINT32_MAX) {
        const slow_page_cache::Key key={state.sequence+1,state.nonce,source.book,source.selectedPath,
                                        nextPage.targetOffset,ui.inkSignature(),nextPage.targetCrc};
        nextPage.storedForSlowTurn=slow_page_cache::store(SlowPageFile,key,front,[&]() {
            return pollAction()==ButtonAction::None;
        });
    }
}
void report() {
    printf("[READER STATE] seq=%lu stage=%lu screen=%lu frame=%08lX ready=%d books=%u GPIO46=%d\n",
        (unsigned long)state.sequence,(unsigned long)state.stage,(unsigned long)state.view.screen,
        (unsigned long)state.frame,known,(unsigned)ui.shelf.size(),!panel::isLow());
    if (nextPage.ready)
        printf("[PREFETCH READY] seq=%u source=%08X next=%08X difference=%d\n",
               nextPage.sequence,nextPage.sourceCrc,nextPage.targetCrc,nextPage.hasDifference);
    if (lastPrefetched.sequence)
        printf("[PREFETCH TURN] seq=%u page=%u difference=%d key_to_low_us=%lld\n",
               lastPrefetched.sequence,lastPrefetched.page,lastPrefetched.differenceHit,lastPrefetched.keyToLow);
    if (directorySeq && directorySeq==state.sequence && state.stage==Settled)
        printf("[READER DIRECTORY MS] seq=%u source=%s prepare=%u total=%u\n",
            directorySeq,ui.volume.directorySource,directoryPrepareMs,directoryTotalMs);
    if (bodyFromWhiteSeq && bodyFromWhiteSeq==state.sequence && state.stage==Settled &&
        bodyEntry.seq==state.sequence && bodyEntry.nonce==state.nonce)
        printf("[READER BODY ENTRY] seq=%u from=%u conditioning=%d mode=DU20 frame=%08X GPIO46=%d\n",
               bodyFromWhiteSeq,bodyEntry.sourceScreen,SlowClean.scans(),state.frame,!panel::isLow());
    if (traceValid() && state.stage==Settled && opening.sourceSeq+2==state.sequence &&
        state.view.screen==uint32_t(Screen::Reading) && state.view.selectedPath==opening.path &&
        state.frame==opening.targetFrame && opening.totalMs) {
        const auto& w=opening.work;
        printf("[READER OPEN MS] seq=%u hold=%u feedback=%u total=%u cached=%u isolated=%u "
               "identity=%u index=%u chapters=%u pages=%u write=%u hint_frame=%08X target=%08X embedded=%u\n",
               opening.sourceSeq+2,opening.holdMs,opening.feedbackMs,opening.totalMs,opening.cached,
               opening.isolated,w.identityMs,w.indexMs,w.chaptersMs,w.pagesMs,w.writeMs,
               opening.feedbackFrame,opening.targetFrame,opening.embedded);
    }
    if (state.stage==Settled && state.sequence && cleanReceipt.seq==state.sequence &&
        cleanReceipt.nonce==state.nonce && cleanReceipt.frame==state.frame &&
        cleanReceipt.checksum==crc32(&cleanReceipt,sizeof(cleanReceipt)-4)) {
        printf("[READER CLEAN66 SETTLED] seq=%lu frame=%08lX GPIO46=%d\n",
               (unsigned long)state.sequence,(unsigned long)state.frame,!panel::isLow());
    }
}
void pollReport() {
    static string line;
    int c;
    while ((c=getchar())!=EOF) {
        if (c=='\r') continue;
        if (c=='\n') {
            if (line=="RD_STATUS") report();
            if (line=="RD_CURSOR_RESULTS") {
                for (unsigned i=0;i<cursorCount;++i) reportCursor(i);
                printf("[CURSOR RESULTS] count=%u armed=%d\n",cursorCount,cursorArmed);
            }
            if (line=="RD_CURSOR_RESUME" && !known && state.stage==Settled &&
                state.view.screen==uint32_t(Screen::Reading) && panel::isLow()) {
                // Reconstruct the journaled page into RAM without powering the panel.
                known=ui.restoreFrame(state.view,state.frame,back);
                if (!known) ui.home();
                report();
            }
            if (line=="RD_CURSOR_AB" && known && state.stage==Settled && !cursorCount &&
                (ui.screen==Screen::Menu || ui.screen==Screen::JumpMenu) && ui.view().cursor==0) {
                cursorArmed=true;
                puts("[CURSOR ARMED] Q38 DOWN UP, DU22 DOWN UP; EPD=0");
            }
            if (line=="RD_COLD" && known && state.stage==Settled && ui.screen==Screen::Shelf) {
                coldArmed=true;
                puts("[READER COLD] armed for next physical selection EPD=0");
            }
            line.clear();
        }
        else if (line.size()<32) line.push_back(char(c));
    }
    clearerr(stdin);
}
void recordQ38Fault(const q38_fault::Details& details) {
    if (!panel::isLow() || state.stage!=Active || !valid(state)) return;
    q38_fault::Record rec={q38_fault::Magic,state.sequence,state.nonce,state.frame,state.checksum,details,0};
    rec.checksum=crc32(&rec,offsetof(q38_fault::Record,checksum));
    q38_fault::Record actual;
    size_t size=sizeof(actual);
    const bool stored=nvs_set_blob(journal,q38_fault::Key,&rec,sizeof(rec))==ESP_OK &&
        nvs_commit(journal)==ESP_OK && nvs_get_blob(journal,q38_fault::Key,&actual,&size)==ESP_OK &&
        size==sizeof(rec) && !memcmp(&actual,&rec,size);
    printf("[Q38 FAULT] seq=%lu stored=%d\n",(unsigned long)state.sequence,stored);
}
void finish(Refresh refresh,bool cursorTest=false,const uint32_t* preparedChanges=nullptr,bool bodyTurn=false,CursorBand band={}) {
    const auto onFault=refresh==Refresh::Q38 ? recordQ38Fault : nullptr;
    REQUIRE(!card && panel::isLow() && panel::paint(back,front,refresh,cursorTest,preparedChanges,onFault,bodyTurn,band));
    if (traceValid() && state.view.selectedPath==opening.path) {
        int64_t elapsed=panel::lastPaintLowUs()-opening.releaseUs;
        if (opening.crossedReset) {
            const uint64_t ticks=rtc_time_get()-opening.releaseTick;
            elapsed=int64_t(rtc_time_slowclk_to_us(ticks,opening.calibration))-
                    (esp_timer_get_time()-panel::lastPaintLowUs());
        }
        uint32_t ms=opening.holdMs+uint32_t(std::max<int64_t>(0,elapsed)/1000);
        if (ui.screen==Screen::Opening && state.sequence==opening.sourceSeq+1) {
            opening.feedbackMs=ms; opening.feedbackFrame=state.frame; sealTrace();
        } else if (ui.screen==Screen::Reading && state.sequence==opening.sourceSeq+2) {
            opening.totalMs=ms; opening.targetFrame=state.frame; sealTrace();
        }
    }
    const uint32_t actualFrame=crc32(front,FrameBytes);
    if (actualFrame!=state.frame && onFault) {
        q38_fault::Details details;
        details.point=q38_fault::Point::FrameChecksum;
        details.actualFrame=actualFrame;
        onFault(details);
    }
    REQUIRE(actualFrame==state.frame);
    std::swap(front,back); known=true;
    save(Complete);
    attach();
    REQUIRE(ui.presented()); save(Settled);
    if (refresh==Refresh::Slow && ui.screen==Screen::Reading) bodyFromWhiteSeq=state.sequence;
    printf("[READER SHOWN] seq=%lu mode=%s page=%lu total=%lu GPIO46=0\n",
        (unsigned long)state.sequence,refresh==Refresh::Slow?"slow":refresh==Refresh::Du22?"DU22":"Q38",(unsigned long)ui.page+1,
        (unsigned long)ui.volume.starts.size());
}
void show(DisplayRequest request,int64_t nextKeyUs=0) {
    const bool manual=request==DisplayRequest::CleanCurrent;
    CursorBand band;
    const View previous=ui.view();
    ui.appearance=manual ? state.appearance : batteryAppearance();
    const NextPage cached=nextPage;
    nextPage={}; // All display requests take exclusive ownership of the scratch buffers.
    const bool hit=nextKeyUs && known && request==DisplayRequest::Navigate &&
        cached.appearance==ui.appearance && cached.matches(state.sequence,state.frame,state.view,previous) &&
        crc32(front,FrameBytes)==cached.targetCrc;
    if (manual && !known) {
        // At cold idle the panel can still show a book or a menu from the last session.
        if (state.stage!=Settled || !ui.restoreFrame(state.view,state.frame,front)) {
            REQUIRE(ui.restore(previous));
            printf("[READER CLEAN] prior screen unavailable EPD=0\n");
            return;
        }
    } else if (!hit && !(known && request==DisplayRequest::Navigate &&
              ui.drawCursor(state.view,back,front,band))) render();
    const uint32_t target=hit ? cached.targetCrc : navigationFrameCrc(front,request,state.view,previous);
    const View current=ui.view();
    if (known) REQUIRE(state.stage==Settled && navigationFrameCrc(back,request,state.view,previous)==state.frame);
    bool same=known ? memcmp(back,front,FrameBytes)==0 :
        state.stage==Settled && (manual || state.view.screen==uint32_t(Screen::Shelf)) && state.frame==target;
    if (manual) same=same && memcmp(&current,&state.view,sizeof(current))==0;
    const uint32_t sourceScreen=state.view.screen;
    if (request==DisplayRequest::Navigate && known && !same)
        request=ui.navigationRequest(state.view,current,back,front);
    const Refresh refresh=chooseRefresh(request,same,known,state.quick);
    const bool cursorTest=request==DisplayRequest::MeasureQ38 || request==DisplayRequest::MeasureDu22;
    if (cursorTest) {
        REQUIRE(cursorArmed && cursorCount<4 && !same && known &&
            current.screen==state.view.screen && (ui.screen==Screen::Menu || ui.screen==Screen::JumpMenu) &&
            state.view.cursor==cursorCount%2 && current.cursor==1-cursorCount%2);
        if (cursorCount) REQUIRE(target==(cursorCount%2 ? cursorSamples[0].source : cursorSamples[0].target));
    }
    if (refresh==Refresh::Refuse) {
        printf("[READER CLEAN] current view differs EPD=0\n"); return;
    }
    REQUIRE(state.sequence<UINT32_MAX);
    cleanReceipt={};
    const uint32_t sourceNonce=state.nonce;
    state.magic=0x31524955; ++state.sequence;
    do {state.nonce=esp_random();} while (!state.nonce);
    state.view=current; state.frame=target; state.appearance=ui.appearance;
    if (refresh==Refresh::Same) {
        std::swap(front,back); known=true; save(Complete); REQUIRE(ui.presented()); save(Settled); return;
    }
    const bool slow=refresh==Refresh::Slow || refresh==Refresh::Clean66;
    state.quick=slow?0:std::min<uint32_t>(3,state.quick+1);
    detach(); REQUIRE(panel::init()); save(Active);
    if (slow) {
        REQUIRE(panel::condition(refresh==Refresh::Clean66 ? DeepClean : SlowClean)); save(Handoff);
        slowPageHint={};
        if (refresh==Refresh::Slow && hit && cached.storedForSlowTurn) {
            slowPageHint={state.nonce,state.checksum,sourceNonce,0};
            slowPageHint.checksum=crc32(&slowPageHint,offsetof(SlowPageHint,checksum));
        }
        if (request==DisplayRequest::EnterReading) bodyEntry={state.sequence,state.nonce,sourceScreen};
        if (refresh==Refresh::Clean66) {
            cleanReceipt={state.sequence,state.nonce,state.frame,0};
            cleanReceipt.checksum=crc32(&cleanReceipt,sizeof(cleanReceipt)-4);
        }
        ticket={state.sequence,state.nonce,state.checksum,0};
        ticket.checksum=crc32(&ticket,sizeof(ticket)-4);
        vTaskDelay(pdMS_TO_TICKS(250)); REQUIRE(panel::isLow()); esp_restart(); stop(__LINE__);
    }
    const bool bodyTurn=refresh==Refresh::Q38 && sourceScreen==uint32_t(Screen::Reading) &&
        current.screen==uint32_t(Screen::Reading);
    const bool useDifference=bodyTurn && hit && cached.hasDifference;
    finish(refresh,cursorTest,useDifference ? &cached.changed : nullptr,bodyTurn,band);
    if (hit && refresh==Refresh::Q38)
        lastPrefetched={state.sequence,uint32_t(ui.page+1),useDifference,panel::lastPaintLowUs()-nextKeyUs};
}
void finishOpening() {
    REQUIRE(known && state.stage==Settled && ui.screen==Screen::Opening);
    const bool measured=traceValid() && opening.sourceSeq+1==state.sequence &&
                        opening.path==state.view.selectedPath && opening.feedbackFrame==state.frame;
    REQUIRE(ui.finishOpening(measured && opening.isolated));
    if (measured) {
        opening.work=ui.volume.times; opening.cached=ui.volume.cached;
        opening.embedded=ui.volume.embedded; sealTrace();
    }
    show(DisplayRequest::Navigate);
}
void run() {
    REQUIRE(nvs_flash_init()==ESP_OK);
    REQUIRE(nvs_open("reader_ui_v1",NVS_READWRITE,&journal)==ESP_OK);
    size_t n=sizeof(state);
    esp_err_t status=nvs_get_blob(journal,"display",&state,&n);
    if (status==ESP_ERR_NVS_NOT_FOUND) REQUIRE(priorNovel());
    else REQUIRE(status==ESP_OK && n==sizeof(state) && valid(state));
    Ticket boot=ticket; ticket={};
    const SlowPageHint hint=slowPageHint; slowPageHint={};
    bool resume=state.stage==Handoff;
    if (!resume) opening={};
    else if (traceValid()) { opening.crossedReset=1; sealTrace(); }
    if (state.sequence && state.stage!=Settled && state.stage!=Complete) {
        REQUIRE(resume && esp_reset_reason()==ESP_RST_SW && boot.seq==state.sequence &&
                boot.nonce==state.nonce && boot.record==state.checksum &&
                boot.checksum==crc32(&boot,sizeof(boot)-4));
    }
    REQUIRE(mount());
    ReaderInput buttons;
    buttons.begin();
    ButtonAction bootAction=ButtonAction::None;
    if (!resume && state.stage!=Complete) {
        printf("[READER IDLE] seq=%u stage=%u frame=%08X offset=%u GPIO46=%d\n",
               unsigned(state.sequence),unsigned(state.stage),unsigned(state.frame),
               unsigned(state.view.offset),!panel::isLow());
        fflush(stdout);
        bootAction=waitForBooks(buttons);
        buttons.requireRelease(); // A key held during a USB transfer must not act on exit.
    }
    REQUIRE(ui.start(Root));
    front=static_cast<uint8_t*>(heap_caps_malloc(FrameBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    back=static_cast<uint8_t*>(heap_caps_malloc(FrameBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    REQUIRE(front && back);
    ui.appearance=state.appearance;
    if (resume) {
        const bool cachedTurn=state.view.screen==uint32_t(Screen::Reading) && hint.sourceNonce &&
            hint.targetNonce==boot.nonce && hint.record==boot.record &&
            hint.checksum==crc32(&hint,offsetof(SlowPageHint,checksum));
        if (cachedTurn) {
            REQUIRE(ui.restoreFrame(state.view,state.frame,front,[&]() {
                const slow_page_cache::Key key={state.sequence,hint.sourceNonce,state.view.book,
                    state.view.selectedPath,state.view.offset,ui.inkSignature(),state.frame};
                return slow_page_cache::readPixels(SlowPageFile,key,front);
            }));
        } else REQUIRE(ui.restoreFrame(state.view,state.frame,front));
        const bool openingHint=ui.screen==Screen::Opening && traceValid() &&
            state.sequence==opening.sourceSeq+1 && state.view.selectedPath==opening.path &&
            !(cleanReceipt.seq==state.sequence && cleanReceipt.nonce==state.nonce);
        detach(); REQUIRE(panel::init()); save(TargetActive); finish(Refresh::Slow);
        if (openingHint) finishOpening();
    } else if (state.stage==Complete) {
        // Power loss after output: repair the saved reading position without driving the panel.
        if (state.view.screen==uint32_t(Screen::Reading)) {
            REQUIRE(ui.restore(state.view) && ui.presented());
            ui.home();
        }
        save(Settled);
    }
    if (bootAction==ButtonAction::Select) show(DisplayRequest::OpenShelf);
    if (bootAction==ButtonAction::CleanCurrent) show(DisplayRequest::CleanCurrent);
    setvbuf(stdin,nullptr,_IONBF,0);
    setvbuf(stdout,nullptr,_IONBF,0);
    REQUIRE(fcntl(fileno(stdin),F_SETFL,O_NONBLOCK)>=0);
    if (!known) {
        render();
        printf("[READER SHELF] count=%u frame=%08lX EPD=0 GPIO46=0\n",
               unsigned(ui.shelf.size()),(unsigned long)crc32(front,FrameBytes));
    }
    printf("[READER READY] books=%u first=%d GPIO46=0\n",(unsigned)ui.shelf.size(),!known);
    for (;;) {
        pollReport();
        ButtonAction action=buttons.poll();
        int64_t acceptedUs=action==ButtonAction::Down ? esp_timer_get_time() : 0;
        if (action==ButtonAction::None && !cursorArmed) {
            int64_t nextPoll=0;
            prepareNext([&]() {
                const int64_t now=esp_timer_get_time();
                if (action==ButtonAction::None && now>=nextPoll) {
                    action=buttons.poll();
                    nextPoll=now+5000;
                    if (action==ButtonAction::Down) acceptedUs=esp_timer_get_time();
                }
                return action;
            });
        }
        if (action==ButtonAction::Sleep) {
            if (!nextPage.ready) nextPage={};
            if (known && card && state.stage==Settled && !cursorArmed) {
                REQUIRE(panel::isLow() && buttons.sleepUntilBack());
                REQUIRE(crc32(back,FrameBytes)==state.frame);
            }
            continue;
        }
        if (action!=ButtonAction::None && action!=ButtonAction::Down) nextPage={};
        if (cursorArmed && action!=ButtonAction::None) {
            const int64_t startUs=esp_timer_get_time();
            const bool down=cursorCount%2==0;
            if (action!=(down?ButtonAction::Down:ButtonAction::Up)) {
                puts("[CURSOR KEY] unexpected button; EPD=0");
            } else {
                const uint32_t source=state.frame;
                REQUIRE(ui.press(down?Key::Down:Key::Up));
                show(cursorCount<2?DisplayRequest::MeasureQ38:DisplayRequest::MeasureDu22);
                cursorSamples[cursorCount]={state.sequence,source,state.frame,panel::lastChangedPixels(),
                    uint32_t(panel::lastPaintLowUs()-startUs),uint32_t(panel::lastDriveUs())};
                reportCursor(cursorCount++);
                if (cursorCount==4) cursorArmed=false;
            }
        }
        else if (action==ButtonAction::CleanCurrent) show(DisplayRequest::CleanCurrent);
        else if (!known && action==ButtonAction::Select) show(DisplayRequest::OpenShelf);
        else if (known && action!=ButtonAction::None) {
            Key key=Key::Select;
            if (action==ButtonAction::Up) key=Key::Up;
            if (action==ButtonAction::Down) key=Key::Down;
            if (action==ButtonAction::Back) key=Key::Back;
            const bool enterDirectory=key==Key::Select && ui.view().cursor==1 &&
                (ui.screen==Screen::Menu || ui.screen==Screen::JumpMenu);
            const int64_t pressed=enterDirectory?esp_timer_get_time():0;
            if (enterDirectory) puts("[READER DIRECTORY BEGIN]");
            if (ui.screen==Screen::Opening && key==Key::Select) finishOpening();
            else if (ui.press(key)) {
                if (enterDirectory && ui.screen==Screen::ChapterDirectory) {
                    directoryPrepareMs=(esp_timer_get_time()-pressed)/1000;
                    printf("[READER DIRECTORY] source=%s entries=%u prepare_ms=%lld\n",ui.volume.directorySource,
                        unsigned(ui.volume.directory.size()),(long long)directoryPrepareMs);
                }
                const bool start=ui.screen==Screen::Opening;
                if (start) {
                    opening={};
                    opening.releaseUs=esp_timer_get_time(); opening.releaseTick=rtc_time_get();
                    opening.calibration=esp_clk_slowclk_cal_get();
                    opening.sourceSeq=state.sequence; opening.path=state.view.selectedPath;
                    opening.holdMs=buttons.lastHoldUs/1000; opening.isolated=coldArmed;
                    coldArmed=false; sealTrace();
                }
                show(DisplayRequest::Navigate,acceptedUs);
                if (enterDirectory && ui.screen==Screen::ChapterDirectory) {
                    directorySeq=state.sequence;
                    directoryTotalMs=(esp_timer_get_time()-pressed)/1000;
                    report();
                }
                if (start) finishOpening();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
}
extern "C" void app_main() {
    gpio_set_level(GPIO_NUM_46,0); gpio_set_direction(GPIO_NUM_46,GPIO_MODE_INPUT_OUTPUT);
    panel::low(); run();
}
