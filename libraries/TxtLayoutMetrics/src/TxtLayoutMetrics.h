#pragma once

struct LayoutMetrics {
    int screen_width;
    int screen_height;
    int margin_left;
    int margin_right;
    int margin_top;
    int margin_bottom;
    int font_size;
    int line_height;
    int baseline_offset;
    int missing_glyph_advance;
};

// ED078KC1 with EPD_ROT_INVERTED_PORTRAIT: logical size 1404 x 1872.
// NotoSansSC_32_Test: advance_y=97, ascender=78, descender=-20.
// line_height=max(97, 78-(-20)) + 6 px line gap = 104 px.
constexpr LayoutMetrics TXT_LAYOUT_32 = {
    .screen_width = 1404,
    .screen_height = 1872,
    .margin_left = 96,
    .margin_right = 96,
    .margin_top = 128,
    .margin_bottom = 128,
    .font_size = 32,
    .line_height = 104,
    .baseline_offset = 78,
    .missing_glyph_advance = 32,
};
