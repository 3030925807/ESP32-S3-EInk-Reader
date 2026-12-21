#pragma once

// Experiment-local diagnostic stages. The callback writes fixed DRAM only;
// no waveform, LCD, MODE, queue, or power state is changed by these hooks.
enum {
    P13_SCAN_AFTER_MODE_SETUP = 0x50530001u,
    P13_SCAN_FRAME_DONE_ISR   = 0x50530002u,
    P13_SCAN_AFTER_WAIT       = 0x50530003u,
    P13_SCAN_AFTER_MODE_STOP  = 0x50530004u,
};
