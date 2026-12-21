// The runner includes the Reader's actual waveform expansion and LCD pixel converter.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "direct_b_lut.h"
#include "q38_planes.h"

#define IRAM_ATTR
#define RENDER_METHOD_LCD 1
struct EpdWaveformPhases { const uint8_t *luts; };
#pragma GCC diagnostic push
// The unmodified C helper compares two nonnegative promoted uint8_t values.
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "conversion.inc"
#pragma GCC diagnostic pop

int main() {
    EpdWaveformPhases phases = {&direct_b::kLuts[0][0]};
    alignas(4) static uint8_t lut[65536];
    const uint8_t transitions[] = {0x00, 0x0f, 0xf0, 0xff};
    uint32_t inputs[256] = {};
    uint8_t outputs[256];
    uint8_t distinct_active[4][256] = {};
    unsigned distinct_count = 0;
    for (unsigned word = 0; word < 256; ++word) {
        for (unsigned pixel = 0; pixel < 4; ++pixel) {
            unsigned index = (word >> (2 * pixel)) & 3;
            inputs[word] |= uint32_t(transitions[index]) << (8 * pixel);
        }
    }
    int8_t map[Q38_SCAN_COUNT];
    assert(q38_map_phases(direct_b::kLuts, map));
    static uint8_t source[936] = {}, target[936] = {}, planes[Q38_STORAGE_BYTES];
    for (unsigned i=0; i<256; ++i) {
        for (unsigned j=0; j<4; ++j) {
            uint8_t t=inputs[i] >> (j*8);
            source[2*i+j/2] |= (t & 15) << (4*(j%2));
            target[2*i+j/2] |= (t >> 4) << (4*(j%2));
        }
    }
    bool dirty=false;
    assert(q38_prepare_rows(source,target,planes,&dirty,0,1,nullptr) && dirty);
    for (int phase = 0; phase < 38; ++phase) {
        std::memset(lut, 0xaa, sizeof lut);
        std::memset(outputs, 0xaa, sizeof outputs);
        waveform_lut_64k(lut, &phases, phase);
        calc_epd_input_1ppB_64k_optimized(inputs, outputs, lut, 256 * 4);
        uint8_t row[Q38_ROW_BYTES];
        const uint8_t *plane=q38_scan_plane(planes, map[phase]);
        q38_copy_line(row,plane,0);
        assert(!memcmp(outputs,row,sizeof outputs));
        q38_copy_line(row,plane,Q38_HEIGHT);
        for (uint8_t byte : row) assert(byte==0);
        bool found_drive = false;
        for (uint8_t byte : outputs) found_drive |= byte != 0;
        assert(found_drive == (phase >= 7 && phase < 36));
        if (phase < 7) {
            for (uint8_t byte : lut) assert(byte == 0);
        }
        if (found_drive) {
            unsigned i = 0;
            while (i < distinct_count && std::memcmp(outputs, distinct_active[i], sizeof outputs)) ++i;
            if (i == distinct_count) {
                assert(distinct_count < 4);
                std::memcpy(distinct_active[distinct_count++], outputs, sizeof outputs);
            }
        }
    }
    assert(distinct_count == 4);
    std::puts("PASS all 38 scans: first 7 and last 2 output zero; exactly four active binary output patterns");
}
