// Reader-local derivative of the verified R3 render_lcd_tail.c. Shared historical builds keep their original transport.
#include <stdint.h>
#include <string.h>

extern void epdiy_diagnostic_stage(uint32_t stage);
extern void epdiy_diagnostic_progress(uint32_t kind, uint32_t value);
extern void epdiy_diagnostic_detail(uint32_t stage, uint32_t value);

#include "../output_common/render_method.h"

#ifdef RENDER_METHOD_LCD

#include <rom/cache.h>
#include <esp_attr.h>
#include <esp_log.h>

#include "render_lcd.h"
#include "epd_board.h"
#include "epdiy.h"
#include "../epd_internals.h"
#include "lcd_driver.h"
#include "../output_common/line_queue.h"
#include "../output_common/lut.h"
#include "../output_common/render_context.h"
#include "p13_scan_trace.h"
#include "q38_planes.h"

// The Reader task owns the map for the duration of one synchronous draw.
// Task notifications publish it to both feeders; the draw joins both before release.
static const int8_t *body_phase_map;
void reader_lcd_use_planes(const int8_t *map) { body_phase_map = map; }

#ifndef EPDY_STARVATION_DIAGNOSTICS
#define EPDY_STARVATION_DIAGNOSTICS 0
#endif

#ifndef EPDY_LINE_QUEUE_PREFILL_TIMEOUT_MS
#define EPDY_LINE_QUEUE_PREFILL_TIMEOUT_MS 2000
#endif

#ifndef EPDY_LIGHTWEIGHT_STARVATION_DIAGNOSTICS
#define EPDY_LIGHTWEIGHT_STARVATION_DIAGNOSTICS 0
#endif

#define LINE_QUEUE_DIAGNOSTICS_MAGIC 0x33445150u
#define LINE_QUEUE_DIAGNOSTICS_UNSET UINT32_MAX

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t working_valid;
    EpdLineQueueDiagnostics working;
    uint32_t sealed_valid;
    EpdLineQueueDiagnostics sealed;
    uint32_t sealed_checksum;
} EpdLineQueueDiagnosticsStorage;

static RTC_NOINIT_ATTR EpdLineQueueDiagnosticsStorage line_queue_diagnostics;
#if EPDY_LIGHTWEIGHT_STARVATION_DIAGNOSTICS
static DRAM_ATTR EpdLineQueueDiagnostics live_line_queue_diagnostics;
#define DIAG_WORKING live_line_queue_diagnostics
#else
#define DIAG_WORKING line_queue_diagnostics.working
#endif

static uint32_t IRAM_ATTR diagnostics_checksum(
    const EpdLineQueueDiagnostics* diagnostics) {
    const uint8_t* bytes = (const uint8_t*)diagnostics;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof(*diagnostics); ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

static void IRAM_ATTR seal_line_queue_diagnostics(void) {
    EpdLineQueueDiagnosticsStorage* storage = &line_queue_diagnostics;
    storage->sealed_valid = 0;
    memcpy(&storage->sealed, &DIAG_WORKING, sizeof(storage->sealed));
    storage->sealed_checksum = diagnostics_checksum(&storage->sealed);
    __sync_synchronize();
    storage->sealed_valid = 1;
}

void epd_reset_line_queue_diagnostics(void) {
    memset(&line_queue_diagnostics, 0, sizeof(line_queue_diagnostics));
#if EPDY_LIGHTWEIGHT_STARVATION_DIAGNOSTICS
    memset(&live_line_queue_diagnostics, 0, sizeof(live_line_queue_diagnostics));
#endif
    line_queue_diagnostics.version = EPD_LINE_QUEUE_DIAGNOSTICS_VERSION;
    line_queue_diagnostics.working_valid = 1;
    DIAG_WORKING.last_good_line = LINE_QUEUE_DIAGNOSTICS_UNSET;
    DIAG_WORKING.last_frame_index = LINE_QUEUE_DIAGNOSTICS_UNSET;
    DIAG_WORKING.first_empty_frame = LINE_QUEUE_DIAGNOSTICS_UNSET;
    DIAG_WORKING.first_empty_line = LINE_QUEUE_DIAGNOSTICS_UNSET;
    DIAG_WORKING.first_empty_queue = LINE_QUEUE_DIAGNOSTICS_UNSET;
    for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
        DIAG_WORKING.first_empty_queue_level[i] =
            LINE_QUEUE_DIAGNOSTICS_UNSET;
        DIAG_WORKING.prep_task_stack_free_min_before_refresh[i] =
            LINE_QUEUE_DIAGNOSTICS_UNSET;
        DIAG_WORKING.prep_task_stack_free_min_during_refresh[i] =
            LINE_QUEUE_DIAGNOSTICS_UNSET;
        DIAG_WORKING.prep_task_stack_free_min_after_refresh[i] =
            LINE_QUEUE_DIAGNOSTICS_UNSET;
    }
    __sync_synchronize();
    line_queue_diagnostics.magic = LINE_QUEUE_DIAGNOSTICS_MAGIC;
}

bool epd_get_line_queue_diagnostics(EpdLineQueueDiagnostics* diagnostics) {
    const EpdLineQueueDiagnosticsStorage* storage = &line_queue_diagnostics;
    if (diagnostics == NULL || storage->magic != LINE_QUEUE_DIAGNOSTICS_MAGIC ||
        storage->version != EPD_LINE_QUEUE_DIAGNOSTICS_VERSION || !storage->sealed_valid ||
        storage->sealed_checksum != diagnostics_checksum(&storage->sealed)) {
        return false;
    }
    memcpy(diagnostics, &storage->sealed, sizeof(*diagnostics));
    return true;
}

void epd_finalize_line_queue_diagnostics(void) {
#if EPDY_STARVATION_DIAGNOSTICS
    if (line_queue_diagnostics.magic == LINE_QUEUE_DIAGNOSTICS_MAGIC &&
        line_queue_diagnostics.version == EPD_LINE_QUEUE_DIAGNOSTICS_VERSION &&
        line_queue_diagnostics.working_valid) {
        seal_line_queue_diagnostics();
    }
#endif
}

void epd_line_queue_diagnostics_configure(uint32_t queue_depth, uint32_t prefill_target) {
    if (line_queue_diagnostics.magic != LINE_QUEUE_DIAGNOSTICS_MAGIC) {
        epd_reset_line_queue_diagnostics();
    }
    DIAG_WORKING.queue_depth = queue_depth;
    DIAG_WORKING.prefill_target = prefill_target;
    seal_line_queue_diagnostics();
}

void epd_line_queue_diagnostics_configure_prep_task(
    int thread_id, uint32_t stack_size, uint32_t priority, int32_t core) {
#if EPDY_STARVATION_DIAGNOSTICS
    if (thread_id < 0 || thread_id >= NUM_RENDER_THREADS) return;
    EpdLineQueueDiagnostics* d = &DIAG_WORKING;
    d->prep_task_stack_size = stack_size;
    d->prep_task_stack_memory_cost = stack_size * NUM_RENDER_THREADS;
    d->prep_task_priority[thread_id] = priority;
    d->prep_task_core[thread_id] = core;
    seal_line_queue_diagnostics();
#else
    (void)thread_id;
    (void)stack_size;
    (void)priority;
    (void)core;
#endif
}

void epd_line_queue_diagnostics_prep_stack_before(
    int thread_id, uint32_t free_min) {
#if EPDY_STARVATION_DIAGNOSTICS
    if (thread_id < 0 || thread_id >= NUM_RENDER_THREADS) return;
    uint32_t* before =
        &DIAG_WORKING.prep_task_stack_free_min_before_refresh[thread_id];
    if (*before == LINE_QUEUE_DIAGNOSTICS_UNSET) *before = free_min;
#else
    (void)thread_id;
    (void)free_min;
#endif
}

void epd_line_queue_diagnostics_prep_stack_after(
    int thread_id, uint32_t free_min) {
#if EPDY_STARVATION_DIAGNOSTICS
    if (thread_id < 0 || thread_id >= NUM_RENDER_THREADS) return;
    EpdLineQueueDiagnostics* d = &DIAG_WORKING;
    uint32_t* during = &d->prep_task_stack_free_min_during_refresh[thread_id];
    if (*during == LINE_QUEUE_DIAGNOSTICS_UNSET || free_min < *during) {
        *during = free_min;
    }
    d->prep_task_stack_free_min_after_refresh[thread_id] = free_min;
#else
    (void)thread_id;
    (void)free_min;
#endif
}

void IRAM_ATTR epd_line_queue_diagnostics_gdma_eof(void) {
#if EPDY_STARVATION_DIAGNOSTICS
    DIAG_WORKING.gdma_eof_count++;
#endif
}

static inline void IRAM_ATTR record_feeder_iteration(int thread_id) {
#if EPDY_STARVATION_DIAGNOSTICS
    DIAG_WORKING.feeder_iterations[thread_id]++;
#endif
}

static inline void IRAM_ATTR record_feeder_wait(int thread_id) {
#if EPDY_STARVATION_DIAGNOSTICS
    DIAG_WORKING.feeder_wait_count[thread_id]++;
#endif
}

static inline void IRAM_ATTR record_queue_push(int thread_id) {
#if EPDY_STARVATION_DIAGNOSTICS
    DIAG_WORKING.queue_push_count[thread_id]++;
#endif
}

static inline void IRAM_ATTR record_frame_start(RenderContext_t* ctx) {
#if EPDY_STARVATION_DIAGNOSTICS
    EpdLineQueueDiagnostics* d = &DIAG_WORKING;
    d->last_frame_index = ctx->current_frame;
    for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
        const uint32_t level = lq_level(&ctx->line_queues[i]);
        d->queue_depth_at_start[i] = level;
        if (ctx->current_frame == 0 || level < d->queue_min_watermark[i]) {
            d->queue_min_watermark[i] = level;
        }
    }
#endif
}

static inline void IRAM_ATTR record_queue_pop(RenderContext_t* ctx, int thread_id,
                                               uint32_t line, uint32_t before,
                                               bool success) {
#if EPDY_STARVATION_DIAGNOSTICS
    EpdLineQueueDiagnostics* d = &DIAG_WORKING;
    if (success) {
        d->queue_pop_count[thread_id]++;
        d->last_good_line = line;
        if (before < d->queue_min_watermark[thread_id]) {
            d->queue_min_watermark[thread_id] = before;
        }
    } else {
        d->queue_empty_count[thread_id]++;
        d->last_queue_level_before_empty = before;
        if (before < d->queue_min_watermark[thread_id]) {
            d->queue_min_watermark[thread_id] = before;
        }
        if (d->first_empty_line == LINE_QUEUE_DIAGNOSTICS_UNSET) {
            d->first_empty_frame = ctx->current_frame;
            d->first_empty_line = line;
            d->first_empty_queue = thread_id;
            for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
                d->first_empty_queue_level[i] =
                    i == thread_id ? before : lq_level(&ctx->line_queues[i]);
                d->first_empty_queue_push_count[i] = d->queue_push_count[i];
                d->first_empty_queue_pop_count[i] = d->queue_pop_count[i];
                d->first_empty_feeder_iterations[i] = d->feeder_iterations[i];
            }
            d->first_empty_gdma_eof_count = d->gdma_eof_count;
            seal_line_queue_diagnostics();
        }
    }
#endif
}

static bool IRAM_ATTR fill_line_noop(RenderContext_t* ctx, uint8_t *line) {
    memset(line, 0x00, ctx->display_width / 4);
    return false;
}

static bool IRAM_ATTR fill_line_white(RenderContext_t* ctx, uint8_t *line) {
    memset(line, CLEAR_BYTE, ctx->display_width / 4);
    return false;
}

static bool IRAM_ATTR fill_line_black(RenderContext_t* ctx, uint8_t *line) {
    memset(line, DARK_BYTE, ctx->display_width / 4);
    return false;
}

__attribute__((optimize("O3")))
static bool IRAM_ATTR retrieve_line_isr(RenderContext_t* ctx, uint8_t *buf) {
    if (ctx->lines_consumed >= ctx->lines_total) {
        return false;
    }
    int thread = ctx->line_threads[ctx->lines_consumed];
    if (thread >= NUM_RENDER_THREADS) {
        ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
        memset(buf, 0x00, ctx->display_width / 4);
        ctx->lines_consumed += 1;
        return false;
    }

    LineQueue_t *lq = &ctx->line_queues[thread];
    const uint32_t level_before = lq_level(lq);

    BaseType_t awoken = pdFALSE;

    const bool read_ok = lq_read(lq, buf) == 0;
    record_queue_pop(ctx, thread, ctx->lines_consumed, level_before, read_ok);
    if (!read_ok) {
        ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
        memset(buf, 0x00, ctx->display_width / 4);
    }

    if (ctx->lines_consumed >= ctx->display_height) {
        memset(buf, 0x00, ctx->display_width / 4);
    }
    ctx->lines_consumed += 1;
    return awoken;
}

/// start the next frame in the current update cycle
static void IRAM_ATTR handle_lcd_frame_done(RenderContext_t *ctx) {
    epd_lcd_frame_done_cb(NULL, NULL);
    epd_lcd_line_source_cb(NULL, NULL);

    epdiy_diagnostic_detail(P13_SCAN_FRAME_DONE_ISR, 0);
    BaseType_t task_awoken = pdFALSE;
    xSemaphoreGiveFromISR(ctx->frame_done, &task_awoken);

    portYIELD_FROM_ISR();
}

void lcd_do_update(RenderContext_t *ctx) {

    epd_set_mode(1);

    for (uint8_t k = 0; k < ctx->cycle_frames; k++) {
        epdiy_diagnostic_detail(EPD_DIAG_PHASE_BEGIN, k);
        epdiy_diagnostic_progress(1, k);  // RAM-only waveform frame index.
        epd_lcd_frame_done_cb((frame_done_func_t)handle_lcd_frame_done, ctx);
        epdiy_diagnostic_detail(EPD_DIAG_FRAME_PREPARE, k);
        prepare_context_for_next_frame(ctx);
        if (ctx->error != EPD_DRAW_SUCCESS) break;

        // start both feeder tasks
        xTaskNotifyGive(ctx->feed_tasks[!xPortGetCoreID()]);
        xTaskNotifyGive(ctx->feed_tasks[xPortGetCoreID()]);
        epdiy_diagnostic_detail(EPD_DIAG_FEEDER_START, k);
        if (k == 0) epdiy_diagnostic_stage(11);  // feeder tasks notified

#if LINE_QUEUE_PREFILL_TARGET > 0
        bool prefill_ok = true;
        for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
            if (xSemaphoreTake(ctx->prefill_ready_smphr[i],
                               pdMS_TO_TICKS(EPDY_LINE_QUEUE_PREFILL_TIMEOUT_MS)) != pdTRUE) {
                prefill_ok = false;
                break;
            }
        }
        if (!prefill_ok) {
            ctx->error |= EPD_DRAW_LINE_QUEUE_PREFILL_TIMEOUT;
#if EPDY_STARVATION_DIAGNOSTICS
            DIAG_WORKING.prefill_timeout_count++;
#endif
            for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
                xSemaphoreGive(ctx->prefill_release_smphr[i]);
            }
            for (int i = 0; i < NUM_RENDER_THREADS; ++i) {
                xSemaphoreTake(ctx->feed_done_smphr[i], portMAX_DELAY);
            }
            epd_lcd_line_source_cb(NULL, NULL);
            epd_lcd_frame_done_cb(NULL, NULL);
            epd_set_mode(0);
            return;
        }

        record_frame_start(ctx);
        epdiy_diagnostic_detail(EPD_DIAG_FRAME_READY, ctx->current_frame);
        epd_lcd_line_source_cb((line_cb_func_t)&retrieve_line_isr, ctx);
        epd_lcd_start_frame();
        // Release the worker on the other core first. Releasing the local
        // maximum-priority worker first would preempt this coordinator before
        // the second worker is released.
        xSemaphoreGive(ctx->prefill_release_smphr[!xPortGetCoreID()]);
        xSemaphoreGive(ctx->prefill_release_smphr[xPortGetCoreID()]);
#endif

        // Transmission is either started by a renderer thread (legacy path),
        // or after the explicit queue-watermark barrier above.
        epdiy_diagnostic_detail(EPD_DIAG_FRAME_WAIT_ENTER, k);
        if (k == 0) epdiy_diagnostic_stage(12);  // waiting for DMA frame_done
        xSemaphoreTake(ctx->frame_done, portMAX_DELAY);
        epdiy_diagnostic_detail(EPD_DIAG_FRAME_DONE, k);
        epdiy_diagnostic_progress(2, k + 1);  // RAM-only DMA frame count.
        if (k == 0) epdiy_diagnostic_stage(13);  // DMA frame_done received

        for (int i = 0; i < NUM_RENDER_THREADS; i++) {
            if (k == 0 && i == 0) epdiy_diagnostic_stage(14);  // waiting feeder 0
            if (k == 0 && i == 1) epdiy_diagnostic_stage(15);  // waiting feeder 1
            xSemaphoreTake(ctx->feed_done_smphr[i], portMAX_DELAY);
            epdiy_diagnostic_progress(3, ((uint32_t)k << 8) | (uint32_t)(i + 1));
        }
        if (k == 0) epdiy_diagnostic_stage(16);  // first-frame waits complete

        ctx->current_frame++;
#if EPDY_STARVATION_DIAGNOSTICS
        DIAG_WORKING.completed_phase_count = ctx->current_frame;
#endif
        epdiy_diagnostic_detail(EPD_DIAG_PHASE_DONE, k);

        // The frame ISR and both feeders have finished. Preserve the first failed
        // scan's diagnostics and do not arm or wait for another scan.
        if (ctx->error != EPD_DRAW_SUCCESS) break;

        // make the watchdog happy.
        vTaskDelay(0);
    }
    if (ctx->error == EPD_DRAW_SUCCESS) {
        epdiy_diagnostic_detail(EPD_DIAG_WAVEFORM_DONE, ctx->cycle_frames);
        epdiy_diagnostic_stage(17);  // all waveform frames complete
    }

    epd_lcd_line_source_cb(NULL, NULL);
    epd_lcd_frame_done_cb(NULL, NULL);

    epd_set_mode(0);
    epdiy_diagnostic_detail(0x9001u, 0); // Reader-local MODE-stop RAM marker.
}

void epd_push_pixels_lcd(RenderContext_t *ctx, short time, int color) {
    epd_set_mode(1);
    epdiy_diagnostic_detail(P13_SCAN_AFTER_MODE_SETUP, 0);
    ctx->current_frame = 0;
    epd_lcd_frame_done_cb((frame_done_func_t)handle_lcd_frame_done, ctx);
    if (color == 0) {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_black, ctx);
    } else if (color == 1) {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_white, ctx);
    } else {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_noop, ctx);
    }
    epd_lcd_start_frame();
    xSemaphoreTake(ctx->frame_done, portMAX_DELAY);
    epdiy_diagnostic_detail(P13_SCAN_AFTER_WAIT, 0);
    epd_set_mode(0);
    epdiy_diagnostic_detail(P13_SCAN_AFTER_MODE_STOP, 0);
}

#define int_min(a, b) (((a) < (b)) ? (a) : (b))
__attribute__((optimize("O3")))
void IRAM_ATTR lcd_calculate_frame(RenderContext_t *ctx, int thread_id) {
    uint8_t* input_line = ctx->feed_line_buffers[thread_id];

    LineQueue_t *lq = &ctx->line_queues[thread_id];
    int l = 0;

    lut_func_t input_calc_func = get_lut_function(ctx);

    // if there is an error, start the frame but don't feed data.
    if (ctx->error) {
        memset(ctx->line_threads, 0, ctx->lines_total);
        epd_lcd_line_source_cb((line_cb_func_t)&retrieve_line_isr, ctx);
        epd_lcd_start_frame();
        ESP_LOGW("epd_lcd", "draw frame draw initiated, but an error flag is set: %X", ctx->error);
        return;
    }

    assert(input_calc_func != NULL);

    // line must be able to hold 2-pixel-per-byte or 1-pixel-per-byte data
    memset(input_line, 0x00, ctx->display_width);


    EpdRect area = ctx->area;
    int min_y, max_y, bytes_per_line, _ppB;
    const uint8_t *ptr_start;
    get_buffer_params(ctx, &bytes_per_line, &ptr_start, &min_y, &max_y, &_ppB);

    assert(area.width == ctx->display_width && area.x == 0 && !ctx->error);

    // Index of the line that triggers the legacy, non-prefill output path.
#if LINE_QUEUE_PREFILL_TARGET == 0
    int trigger_line = int_min(63, max_y - min_y);
#else
    bool prefill_reported = false;
#endif

    const bool body_planes = body_phase_map != NULL;
    const uint8_t *plane = body_planes ?
        q38_scan_plane(ctx->data_ptr, body_phase_map[ctx->current_frame]) : NULL;
    while (l = atomic_fetch_add(&ctx->lines_prepared, 1), l < ctx->lines_total) {

        record_feeder_iteration(thread_id);

        ctx->line_threads[l] = thread_id;

        // queue is sufficiently filled to fill both bounce buffers, frame
        // can begin
#if LINE_QUEUE_PREFILL_TARGET == 0
        if (l - min_y == trigger_line) {
            epdiy_diagnostic_detail(EPD_DIAG_FRAME_READY, ctx->current_frame);
            epd_lcd_line_source_cb((line_cb_func_t)&retrieve_line_isr, ctx);
            epd_lcd_start_frame();
        }
#endif

        if ((body_planes && !plane) || l < min_y || l >= max_y ||
            (ctx->drawn_lines != NULL &&
             !ctx->drawn_lines[l - area.y])) {
            uint8_t *buf = NULL;
            bool waited = false;
            while (buf == NULL) {
                // break in case of errors
                if (ctx->error) {
                    lq_reset(lq);
                    return;
                };

                buf = lq_current(lq);
                if (buf == NULL && !waited) {
                    record_feeder_wait(thread_id);
                    waited = true;
                }
            }
            memset(buf, 0x00, lq->element_size);
            lq_commit(lq);
            record_queue_push(thread_id);
#if LINE_QUEUE_PREFILL_TARGET > 0
            if (!prefill_reported && lq_level(lq) >= LINE_QUEUE_PREFILL_TARGET) {
                prefill_reported = true;
                xSemaphoreGive(ctx->prefill_ready_smphr[thread_id]);
                xSemaphoreTake(ctx->prefill_release_smphr[thread_id], portMAX_DELAY);
                if (ctx->error) return;
            }
#endif
            continue;
        }

        const uint32_t *lp = NULL;
        if (!body_planes) {
            const uint8_t *ptr = ptr_start + bytes_per_line * (l - min_y);
            Cache_Start_DCache_Preload((uint32_t)ptr, ctx->display_width, 0);
            lp = (const uint32_t *)ptr;
        }

        uint8_t *buf = NULL;
        bool waited = false;
        while (buf == NULL) {
            // break in case of errors
            if (ctx->error) {
                lq_reset(lq);
                return;
            };

            buf = lq_current(lq);
            if (buf == NULL && !waited) {
                record_feeder_wait(thread_id);
                waited = true;
            }
        }

        if (body_planes) q38_copy_line(buf, plane, l);
        else (*input_calc_func)(lp, buf, ctx->conversion_lut, ctx->display_width);

        lq_commit(lq);
        record_queue_push(thread_id);
#if LINE_QUEUE_PREFILL_TARGET > 0
        if (!prefill_reported && lq_level(lq) >= LINE_QUEUE_PREFILL_TARGET) {
            prefill_reported = true;
            xSemaphoreGive(ctx->prefill_ready_smphr[thread_id]);
            xSemaphoreTake(ctx->prefill_release_smphr[thread_id], portMAX_DELAY);
            if (ctx->error) return;
        }
#endif
    }
}

#endif
