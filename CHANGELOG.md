# Changelog

## Unreleased — first public source import

The source is a working prototype with an unverified P3 light-sleep candidate. There is no tagged production release.

- Integrated the ESP-IDF Reader with its pinned EPDiy fork and board configuration in a self-contained source tree.
- Included the host indexer, font conversion, USB importer, offline fault decoder and reproducible sample books.
- Documented Chinese layout, input, display recovery, historical GC16 tests, 40 MHz timings and outstanding hardware checks.
- Added offline coverage for button gestures, the four-plane converter, temporary card behavior, wake handling and synthetic NVS data.

## Historical development stages

These labels describe earlier internal milestones. They do not represent GitHub releases.

| Milestone | Scope |
|---|---|
| V0.1 | ED078KC1 bring-up and portrait orientation |
| V0.2 | Fixed Chinese test page |
| V0.3 | SPI microSD, UTF-8 decoding and repeatable pagination |
| V0.4 | Physical page controls and saved progress |
| Reader integration | Multi-book UI, chapter navigation, Kai fonts, prefetch, refresh conditioning, five-key support and voltage indication |

See [the engineering record](docs/Development-Log.md) for evidence, unsuccessful approaches and current limits.
