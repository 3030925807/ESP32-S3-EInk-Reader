#pragma once

#include "epdiy.h"
/**
 * Initialize the EPD renderer and its render context.
 */
void epd_renderer_init(enum EpdInitOptions options);

/**
 * Deinitialize the EPD renderer and free up its resources.
 */
void epd_renderer_deinit();

void epd_renderer_reset_runtime_diagnostics(void);
void epd_renderer_get_runtime_diagnostics(EpdRuntimeDiagnostics* diagnostics);
