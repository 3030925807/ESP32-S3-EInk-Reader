#pragma once

#include "../output_common/render_context.h"

/**
 * Lighten / darken picels using the LCD driving method.
 */
void epd_push_pixels_lcd(RenderContext_t *ctx, short time, int color);

/**
 * Do a full update cycle with a configured context.
 */
void lcd_do_update(RenderContext_t *ctx);

/**
 * Worker thread for output calculation.
 * In LCD mode, both threads do the same thing.
 */
void lcd_calculate_frame(RenderContext_t *ctx, int thread_id);

void epd_line_queue_diagnostics_configure(uint32_t queue_depth, uint32_t prefill_target);
void epd_line_queue_diagnostics_gdma_eof(void);
void epd_line_queue_diagnostics_configure_prep_task(
    int thread_id, uint32_t stack_size, uint32_t priority, uint32_t core);
void epd_line_queue_diagnostics_prep_stack_before(
    int thread_id, uint32_t free_min);
void epd_line_queue_diagnostics_prep_stack_after(
    int thread_id, uint32_t free_min);
