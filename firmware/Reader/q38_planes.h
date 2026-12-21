#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { Q38_WIDTH = 1872, Q38_HEIGHT = 1404, Q38_SCAN_COUNT = 38,
       Q38_ROW_BYTES = Q38_WIDTH / 4, Q38_PLANE_BYTES = Q38_ROW_BYTES * Q38_HEIGHT,
       Q38_STORAGE_BYTES = 4 * Q38_PLANE_BYTES, Q38_ZERO = -1 };

// Map the black-to-white and white-to-black fields in each original waveform phase.
// The converter suppresses all unchanged pixels. Reject unsupported active rules.
static inline bool q38_map_phases(const uint8_t lut[38][64], int8_t map[38]) {
    for (unsigned k = 0; k < Q38_SCAN_COUNT; ++k) {
        unsigned rise = lut[k][60] >> 6;
        unsigned fall = lut[k][3] & 3;
        switch (4 * rise + fall) {
            case 0: map[k] = Q38_ZERO; break;
            case 4: map[k] = 0; break;
            case 8: map[k] = 1; break;
            case 9: map[k] = 2; break;
            case 1: map[k] = 3; break;
            default: return false;
        }
    }
    return true;
}

// One low bit from each of four little-endian nibbles -> four two-bit drive fields.
static inline uint8_t q38_pack_mask(uint16_t v) {
    return (v & 1u) | ((v >> 2) & 4u) | ((v >> 4) & 16u) | ((v >> 6) & 64u);
}

// Source is the already-displayed binary frame. Threshold target at 8 as in direct_b.
// Caller owns all buffers and can discard the scratch if source validation fails.
static inline bool q38_prepare_rows(const uint8_t *source, const uint8_t *target,
                                    uint8_t *out, bool *dirty, unsigned begin, unsigned end,
                                    uint32_t *changed) {
    uint32_t count = 0;
    for (unsigned y = begin; y < end; ++y) {
        uint16_t changes = 0;
        for (unsigned x = 0; x < Q38_ROW_BYTES; ++x) {
            const size_t i = y * Q38_ROW_BYTES + x;
            uint16_t from, to;
            memcpy(&from, source + 2 * i, sizeof from);
            memcpy(&to, target + 2 * i, sizeof to);
            if ((from & 0x1111u) * 15u != from) return false;
            to = ((to & 0x8888u) >> 3) * 15u;
            changes |= from ^ to;
            const uint8_t rise = q38_pack_mask(to & ~from);
            const uint8_t fall = q38_pack_mask(from & ~to);
            if (changed) count += __builtin_popcount((unsigned)(rise | fall));
            out[i] = rise;
            out[Q38_PLANE_BYTES + i] = rise << 1;
            out[2 * Q38_PLANE_BYTES + i] = (rise << 1) | fall;
            out[3 * Q38_PLANE_BYTES + i] = fall;
        }
        dirty[y] = changes != 0;
    }
    if (changed) *changed += count;
    return true;
}

static inline bool q38_prepare_planes(const uint8_t *source, const uint8_t *target,
                                      uint8_t *out, bool *dirty) {
    return q38_prepare_rows(source, target, out, dirty, 0, Q38_HEIGHT, NULL);
}

static inline const uint8_t *q38_scan_plane(const uint8_t *storage, int8_t id) {
    return id == Q38_ZERO ? NULL : storage + (size_t)id * Q38_PLANE_BYTES;
}

static inline void q38_copy_line(uint8_t *dest, const uint8_t *plane, unsigned row) {
    if (plane && row < Q38_HEIGHT) memcpy(dest, plane + row * Q38_ROW_BYTES, Q38_ROW_BYTES);
    else memset(dest, 0, Q38_ROW_BYTES);
}
