# From an input edge to a settled page

[Overview](../README.md) · [Display measurements](Performance.md) · [Hardware](Hardware.md)

## Ownership

| Layer | Entry points | Responsibility |
|---|---|---|
| Computer | [font compiler](../scripts/make_reader_font.py), [book packer](../scripts/prepare_reader_book.py), [USB uploader](../scripts/reader_usb.py) | Build random-access assets, reuse the C++ indexer, transfer through the board's UART |
| Shared core | [storage](../firmware/Reader/storage.cpp), [volume](../firmware/Reader/volume.cpp), [navigation](../firmware/Reader/navigation.cpp) | On-card views, glyphs, layout, progress, menus, rendering. [Host harness](../firmware/Reader/host.cpp) runs these files directly. |
| Device | [main](../firmware/Reader/main/main.cpp), [input](../firmware/Reader/main/reader_buttons.cpp), [battery](../firmware/Reader/main/battery.cpp) | Mount/detach, events, journal, light-sleep candidate and charge indicator |
| Display | [policy](../firmware/Reader/refresh.h), [panel](../firmware/Reader/main/panel.cpp), [LCD coordinator](../firmware/Reader/driver/reader_lcd.c) | Decide the transition, check the source, prepare drive bytes and verify transport |
| EPDiy fork | [render](../third_party/epdiy2/src/render.c), [LUT](../third_party/epdiy2/src/output_common/lut.c), [LCD](../third_party/epdiy2/src/output_lcd/lcd_driver.c) | Underlying board definitions, waveform tables, queues, LCD/GDMA and local patches |

## Text and card formats

```mermaid
flowchart LR
    TXT["UTF-8 TXT"] --> C["Shared volume.cpp layout"]
    F["RF02 glyph advances"] --> C
    C --> I["Page and chapter byte offsets"]
    I --> P["RB01 + TOC1 + RB02"]
    I --> L["On-card index"]
    P --> V["Volume"]
    L --> V
    V --> N["Reader view and rows"]
    N --> B["Packed portrait frame"]
    B --> H["Host dump"]
    B --> E["Refresh policy"]
```

The cursor reads bounded blocks. UTF-8 tokens keep their original byte boundaries across block reads. The layout pass handles CRLF, groups short ASCII words and wraps by glyph advance. It can emit offsets alone or reconstruct a page from a half-open byte interval. The [metrics](../libraries/TxtLayoutMetrics/src/TxtLayoutMetrics.h) give a 1,212 px text width, 96 px side margins, 128 px top and bottom margins, 104 px line pitch and 78 px baseline offset. This leaves 15 body lines. The 32 pt font conversion uses 150 dpi as an input to FreeType. The physical panel density is 300 ppi.

The base RF02 index has a 16-byte header and 16-byte records with code point, bitmap offset, dimensions, bearings, advance and checksum. Each glyph is a thresholded bitmap. Kai uses the base face's advances to preserve page breaks. RFI1 stores runs of code points, repeated metrics and offset exceptions. An invalid companion falls back to the full table. Font changes can invalidate existing indexes. Generate the card and the prepared books with the same base font.

A prepared `.txt.rbook` contains the exact TXT bytes, RI01 page and chapter offsets, CRC32 per 4 KiB of input and an RB01 footer. The extended format appends TOC1 chapter numbers and a checked RB02 footer. The USB route can deliver TOC1 separately for an existing RB01 payload. The reader can rebuild a missing directory. Plain TXT wins over a same-name package when both exist. The importer bounds file sizes below 2 GiB. RAM and card capacity impose further limits.

Chapters are inferred from title lines, including Chinese and Arabic numbering. A hundred → ten → title hierarchy groups original numbers, retaining duplicate titles or numbers as distinct locations. A jump stores one per-book return point. Accepting another replaces it. The footer shows the chapter page and the whole-book page fraction truncated to two decimal places. Progress uses byte offsets and alternating checked slots.

## Memory and transport

| Object | Derivation | Bytes |
|---|---|---:|
| Each front/back frame in PSRAM | 1,404 physical rows × 936 bytes, 4 bpp | 1,314,144 |
| One Q38 drive plane | 1,404 × 468 bytes, 2 bits per pixel | 657,072 |
| Four planes sharing the difference workspace | 4 × 657,072 | 2,628,288 |
| Both frames plus workspace | Excludes fonts, queues, stacks and other allocations | 5,256,576 |
| Slow-turn cache on SD | Binary page with identity header | 329,048 |

Portrait coordinates map to `raw_x = y`, `raw_y = 1403 - x`. The lower nibble is the first physical pixel. The binary transition byte has the target in the high nibble and the source in the low nibble. Threshold 8 splits the 4-bit target. The source must be an actual known binary frame. An unchanged pixel gets no drive even within a dirty row.

[Q38](../firmware/Reader/q38_planes.h) maps 38 phases to four distinct drive patterns plus zero output. The idle task prepares the next frame and planes. A direction change, menu action or stale identity invalidates the candidate. A miss recomputes from the current frame. The two feeders use internal RAM queues of depth 64 with a prefill target of 48 and a 2 s prefill timeout. Each has a 4 KiB stack and observed priority 24, on cores 0 and 1. The LCD peripheral consumes queued rows through DMA bounce buffers. Each scan transports 1,408 rows including padding. Completion checks include balanced pushes/pops, no empty queues, LCD starts, two callbacks per scan, stack headroom and final LOW. A callback count of 76 for 38 scans is expected.

## Display transactions

```mermaid
stateDiagram-v2
    [*] --> Settled
    Settled --> Active: checked target recorded
    Active --> Complete: quick output verified
    Active --> Handoff: clean finished and power gate LOW
    Handoff --> TargetActive: planned restart and matching RTC ticket
    TargetActive --> Complete: DU20 verified
    Complete --> Settled: commit progress
    Active --> Stop: ambiguous reset or failure
    TargetActive --> Stop: ambiguous reset or failure
    Handoff --> Stop: invalid ticket or reset cause
```

The NVS display record is 60 bytes. A clean turn waits 250 ms at LOW before software restart. Only the exact handoff can consume its one-use RTC ticket. The SD cache is a rendering hint and confers no authority to drive the panel. It is checked against the transaction, book, page, font and reconstructed frame. On a miss the reader redraws in RAM. A verified Complete record can repair progress without driving the display. A Q38 failure can leave an 84-byte diagnostic record for [offline decoding](../scripts/read_reader_q38_fault.py). A missing serial line never justifies replaying an operation.
