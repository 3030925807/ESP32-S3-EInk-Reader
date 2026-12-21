#pragma once
#include <cstddef>
#include <cstdint>

// Only for a full, even-width packed 4bpp target and a separately validated
// all-white source. No GPIO, EPD API, allocation, logging or timing here.
namespace du_white_fused {
constexpr uint8_t kThreshold = 7;
struct Result {
    uint32_t hash, black, white, gray, dirty_count;
};

inline Result prepare(uint8_t *frame, uint8_t *difference, bool *dirty_lines,
                      size_t width, size_t height) {
    uint8_t lookup[256];
    for (unsigned v = 0; v < 256; ++v)
        lookup[v] = (((v >> 4) <= kThreshold ? 0 : 15) << 4) |
                    ((v & 15) <= kThreshold ? 0 : 15);
    Result result = {2166136261u, 0, 0, 0, 0};
    const size_t stride = width / 2;
    for (size_t y = 0; y < height; ++y) {
        bool dirty = false;
        for (size_t x = 0; x < stride; ++x) {
            const size_t i = y * stride + x;
            const uint8_t value = lookup[frame[i]];
            frame[i] = value;
            result.hash = (result.hash ^ value) * 16777619u;
            result.black += (value & 15) == 0;
            result.black += (value >> 4) == 0;
            // Production DIFFERENCE byte: high nibble=target, low nibble=source.
            // Production packed frame: first physical pixel is LOW nibble.
            difference[2 * i] = ((value & 15) << 4) | 15;
            difference[2 * i + 1] = (value & 240) | 15;
            dirty |= value != 255;
        }
        dirty_lines[y] = dirty;
        result.dirty_count += dirty;
    }
    result.white = width * height - result.black;
    return result;
}
}  // namespace du_white_fused
