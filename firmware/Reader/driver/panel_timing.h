#pragma once
#include <stdbool.h>

// ED078KC1: the menu and body trials verified 15 latch clocks and a 14 us fast row.
// Preserve the native row durations of the validated cleaning and white-to-text passes.
enum { ReaderPixelMHz=40, ReaderLatchClocks=15, ReaderFastRowUs=14,
       ReaderCleanRowUs=22, ReaderDeepRowUs=49 };
#ifdef __cplusplus
extern "C" {
#endif
bool reader_set_row_period(unsigned us);
bool reader_check_timing(unsigned us,bool after_frame);
#ifdef __cplusplus
}
#endif
