# License and provenance

The original Reader application, project tools, documentation, tests and original sample stories are licensed under **[GPL-3.0-only](LICENSE)**, except for the third-party materials and derivatives identified below. No rights to unrelated commercial books, board artwork or vendor designs are asserted.

## EPDiy

[EPDiy by Valentin Roland and contributors](https://github.com/vroland/epdiy) provides the underlying library, existing panel definitions, waveform tables, board support and display transport. [The local license](third_party/epdiy2/src/LICENSE) is GNU LGPL v3. Its incorporated GPL v3 terms are included at the repository root. Keep both notices and the original source credits.

The included [epdiy2 component](third_party/epdiy2/) is a modified source snapshot from the V7-derived board distribution. The exact upstream commit for the vendor snapshot is unknown. It is maintained as a fork here. No upstream endorsement or stock V7 electrical equivalence is implied.

Changes in the retained August–September 2026 history cover power and transport instrumentation, preparation scheduling, queue diagnostics, conversion performance and the unchanged-pixel fix. The December 2026 Reader import includes the scan trace header, the component build paths and the following Reader-side adaptations. Treat these EPDiy-derived portions under the same LGPL v3 terms.

* [Reader LCD coordinator](firmware/Reader/driver/reader_lcd.c) adapts the LCD renderer for the scan tail, error handling, plane selection and instrumentation. [Panel timing](firmware/Reader/driver/panel_timing.c) compiles the included LCD driver with row timing checks.
* [DU20 phase data](firmware/Reader/refresh/du20_reference_map.h) retains a phase subset of the bundled ED047TC2 reference. [Q38 tables](firmware/Reader/refresh/direct_b_lut.h) implement the project's binary transition schedule. The table handling shares the EPDiy representation. The checked ED047TC2 header matches [the upstream file](https://github.com/vroland/epdiy/blob/main/src/waveforms/epdiy_ED047TC2.h) as retrieved for this publication, SHA-256 `c932b3173116017408fc15c86bae963161c7ad20a4db7489dba206e66be6cc44`. This does not establish a manufacturer waveform for ED078KC1.
* Other source credits are retained in the component, including the LilyGo alternative waveform note and the Rosetta Code reference in the font utility. This project uses its own Reader text path.

## Fonts and tools

| Material | Terms and distribution |
|---|---|
| [Noto Sans SC](assets/fonts/README.md) | Adobe copyright notice and [SIL OFL 1.1](assets/fonts/OFL-NotoSansSC.txt). Downloaded locally. |
| [LXGW WenKai](https://github.com/lxgw/LxgwWenKai) | LXGW and Klee Project copyright notices and [SIL OFL 1.1](assets/fonts/OFL-LXGWWenKai.txt). Downloaded locally. |
| [ESP-IDF v4.4.7](https://github.com/espressif/esp-idf/tree/v4.4.7) | External SDK. See [its license](https://github.com/espressif/esp-idf/blob/v4.4.7/LICENSE) and individual component notices. |
| [freetype-py](https://pypi.org/project/freetype-py/), [NumPy](https://numpy.org/), [Pillow](https://python-pillow.org/), [pySerial](https://pyserial.readthedocs.io/) | Host dependencies installed by the developer. No wheels, installers or runtime libraries are vendored. |

The PNGs are rendered pages using the two fonts. No input fonts, generated font binaries, book collection, board photographs, seller schematics, SDK tree, instrument logs, partition backups or third-party device images are shipped. This is a source distribution. Review the terms of the linked components before distributing a compiled product.
