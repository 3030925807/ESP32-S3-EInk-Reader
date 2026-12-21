# ESP32-S3 E-Ink Reader

**English** · [简体中文](README_CN.md) · [Build guide](docs/Build.md) · [Measurements](docs/Performance.md) · [Engineering record](docs/Development-Log.md)

[![ESP-IDF v4.4.7](https://img.shields.io/badge/ESP--IDF-v4.4.7-b43b35)](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/get-started/index.html)
[![Panel ED078KC1](https://img.shields.io/badge/ED078KC1-300%20ppi-374151)](docs/Hardware.md)
[![License GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-176451)](LICENSE)

A 7.8-inch, 300 ppi reader for Chinese UTF-8 text, built around an ESP32-S3 and a vendor derivative of EPDiy V7. The aim is to make small Chinese characters legible, keep a consistent place in long books and turn pages with physical keys. The same C++ layout engine runs on the board and on a computer.

| Bookshelf | Reading | Chapter directory |
|:---:|:---:|:---:|
| [![Two titles on the bookshelf](assets/preview/shelf.png)](assets/preview/shelf.png) | [![First page of the original story Tide Diary](assets/preview/page.png)](assets/preview/page.png) | [![Three selectable chapter titles](assets/preview/toc.png)](assets/preview/toc.png) |

These are host-rendered framebuffer dumps from the [original examples](examples/), including the unknown battery indicator. They show layout only. Click a frame for its native 1404 × 1872 view.

## Project Background & Contributions

This project aims to make high-resolution e-paper displays more accessible on resource-constrained embedded platforms, addressing challenges in Chinese text rendering, display latency, memory management and ghosting.

Building upon ESP32-S3 and EPDiy, the project provides several reusable engineering contributions:

- **High-resolution display optimization** — Optimized data delivery and refresh scheduling, achieving approximately 0.8 seconds of panel drive time and 1.2–1.3 seconds per prefetched fast page turn at 1872 × 1404 resolution in prototype tests.

- **Chinese text rendering** — A custom C++ pagination engine, compact font indexing and UTF-8 processing pipeline shared between desktop and embedded environments.

- **Refresh quality and performance** — Experimental evaluation of multiple refresh strategies, with adaptive refresh policies to balance latency, image quality and accumulated ghosting.

- **Reproducible development resources** — Open-source firmware, hardware integration notes, offline regression tests, performance measurements and documented engineering challenges.

We aim to lower the development barriers for e-paper applications and provide reusable technical foundations for digital readers, low-power information terminals, electronic signage and embedded human-machine interfaces.

## What works

| Feature | Evidence and limits |
|---|---|
| ED078KC1, direct GPIO46 gate, 16-bit parallel LCD output | Tested on one assembly. The vendor PCB and adapter are revision-specific. |
| microSD, UTF-8, Chinese bitmap fonts, custom pagination | Board-tested, with the same indexing and rendering core in offline tests. |
| Bookshelf, separate progress, previous/next, chapter jumps and one return point | Two-book and cross-chapter acceptance on earlier Reader builds. Three on-board keys and a PCF8574T five-key option. |
| Q38 text, DU22 cursor, automatic clean and manual deep refresh | Tested on the prototype. Fast turns trade accumulated ghosting for lower latency. |
| Prepared books and USB import | Desktop packing, chapter sidecars, resumable UART transfer and integrity checks. The public test suite uses a temporary card directory. |
| Battery indicator, uniform Kai interface | A board build reached the shelf. Final visual checks were interrupted by a broken switch lead. Voltage estimates need calibration. |
| Hold P3 to enter light sleep | Present in this source, compiled and simulated. Real wake-up and standby current remain untested. |
| Compressed page cache | Separate board experiment. The main Reader uses the raw cache. |

This is an engineering prototype. The source includes changes newer than the installed device build. EPUB, bookmarks, Wi-Fi and deep sleep are [future work](docs/Roadmap.md).

## Try without hardware

With Python 3.12 and a C++14 `g++` on PATH, run the short tests from the repository root.

```sh
python tests/run.py
```

[Build the two fonts and reproduce the previews](docs/Build.md) for real pagination, cache and image checks. The device build uses **ESP-IDF v4.4.7** and the included modified EPDiy component. In an activated IDF shell run

```sh
idf.py -C firmware/Reader -B build/reader -D IDF_TARGET=esp32s3 build
```

[Installation, card layout, conditional flashing and controls](docs/Build.md) · [Offline test matrix](tests/README.md)

## Hardware

| Component | Prototype |
|---|---|
| Panel | ED078KC1, 1872 × 1404, 40-pin FPC |
| Controller | ESP32-S3, 16 MB flash, 8 MB octal PSRAM, modified V7 with CH340 |
| Adapter | Matching 34-pin cable and 34-to-40-pin seller adapter |
| Storage and input | SPI microSD, ADC ladder, optional I²C PCF8574T |
| Supply | USB-C on the tested board. Battery operation observed, charging and protection details unresolved. |

**Check the [pin map and safety notes](docs/Hardware.md) before hardware work.** Disconnect all power and USB before handling any ribbon. Do not infer compatibility from resolution, connector count or the V7 name. The [BOM](hardware/BOM.csv) documents the prototype. This repository provides reader firmware and hardware integration notes. It does not contain the vendor's PCB manufacturing files.

## From text to ink

```mermaid
flowchart LR
    A["TXT or prepared book"] --> B["microSD and font indexes"]
    B --> C["Page offsets and chapter ranges"]
    C --> D["Reader view and 4 bpp frames"]
    D --> E["Q38 / DU22 / clean + DU20"]
    E --> F["Queues and LCD/GDMA"]
    F --> G["ED078KC1"]
    F --> H["Checked completion and progress"]
```

EPDiy supplies the underlying display library, board definitions, parallel transport and waveform data. This project adds a shared book engine, Chinese font pipeline, physical navigation, per-book progress and display recovery. The local driver work suppresses drive on unchanged pixels, prepares four reusable binary drive planes, checks queue starvation and keeps panel timing separate from the pixel clock. [Architecture and data formats](docs/Architecture.md) · [Upstream attribution](THIRD_PARTY.md)

## Measured on the prototype

At **40 MHz**, three prefetched body turns took **1.192–1.331 s** from action acceptance to GPIO46 LOW, including approximately **0.798 s** of panel drive each. One was a USB command and two were physical keys. A separate natural slow turn took **4.703 s** to LOW and **5.271 s** through progress persistence. Two cursor moves took **0.860 s** each.

The reader allows up to three quick body turns before a clean turn. These small samples exclude finger hold time and do not measure optical settling. [Timing boundaries and CSV](docs/Performance.md) · [Earlier GC16, GL16 and DU comparisons](docs/Development-Log.md)

## Contribute

Start with the [contributing guide](CONTRIBUTING.md), [roadmap](docs/Roadmap.md) and [changelog](CHANGELOG.md). Reproduction reports with the exact board revision and an independently checked display result are particularly valuable.

Original code, documentation and sample stories are licensed under [GPL-3.0-only](LICENSE). EPDiy and derivative files retain their existing terms. Thanks to [EPDiy](https://github.com/vroland/epdiy), [ESP-IDF](https://github.com/espressif/esp-idf), [Noto Sans SC](https://github.com/google/fonts/tree/main/ofl/notosanssc) and [LXGW WenKai](https://github.com/lxgw/LxgwWenKai). See [third-party notices](THIRD_PARTY.md) before redistribution.
