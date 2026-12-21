# Hardware reference

[Build and bring-up](Build.md) · [Bill of materials](../hardware/BOM.csv) · [Driver definitions](../third_party/epdiy2/src/board/epd_board_v7.c)

This is a record of one physical assembly. The controller is a seller-modified board based on [EPDiy V7](https://github.com/vroland/epdiy). The vendor schematic, PCB layout, CAD and a validated connector pin-by-pin drawing are unavailable for public release. The upstream board drawing alone cannot establish the wiring of this revision.

**High voltage and retained image.** Disconnect the main supply, battery and USB before touching the ribbon connectors. Check the exact panel label, cable orientation, adapter, VCOM, power circuit and switch before considering a powered test. The connector count and screen resolution do not establish compatibility. Do not copy a battery connection from this description. A retained image can remain visible with power removed.

## Tested assembly

| Part | Observed configuration | Limits |
|---|---|---|
| ED078KC1 | 7.8 inch, 300 ppi, 1872 × 1404, 16-bit parallel, 40-pin FPC | This sample is labelled −1.50 V. The application calls `epd_set_vcom(1500)`. There is no independent measurement of the actual bias or drive rails here. |
| ESP32-S3 controller | 16 MB flash, 8 MB octal PSRAM, onboard high-voltage circuitry, USB-C/CH340 | Full module suffix and seller revision still need confirmation. |
| Interconnect | Controller → 34-pin FFC → matching seller 34-to-40-pin adapter → panel | FPC edge at the bottom in portrait. No generic wiring recipe. |
| microSD | SPI2, maximum requested clock 20 MHz, FatFs with UTF-8 and heap-backed LFN up to 255 | Mount failure does not trigger formatting. |
| Input | Three on-board ADC keys, optional PCF8574T with five normally open switches | The extra expander was exercised on this board. Check address collisions on any other assembly. |
| Supply | USB operation tested. A separate battery-only reading trial worked. | Pack protection, charger limits, polarity on other boards and standby current are unresolved. |

## Software pin map

| Signal | ESP32-S3 GPIO |
|---|---|
| D0 through D7, in order | 5, 6, 7, 15, 16, 17, 18, 8 |
| D8 through D15, in order | 9, 10, 11, 12, 13, 14, 21, 47 |
| CKV / STH / LEH / STV / CKH | 48 / 41 / 42 / 45 / 4 |
| Panel drive gate | 46, HIGH during output and LOW on completion |
| SD MISO / clock / MOSI / CS | 1 / 2 / 38 / 0 |
| I²C0 SDA / SCL | 39 / 40, 100 kHz on the tested key module |
| Key ladder / battery sample | 19 / 3 |

These are MCU signals. They do not specify FPC contact order. The firmware detaches the card for panel output and restores the shared GPIO38 state. It copies the V7 board descriptor and disables the legacy deinitialization callback that would address a PCA9555 at the keyboard's `0x20`. A 12 s application guard also lowers GPIO46 if a drive stalls. This is a software control, with no independent protection guarantee.

## Input and power observations

GPIO19 uses 12-bit ADC2 channel 8 with 40 ms debounce, release gating and rejection between accepted bands.

| State | Typical raw | Accepted raw |
|---|---:|---:|
| Top | 951 | 700–1202 |
| Middle | 1955 | 1703–2147 |
| Bottom | 2722 | 2529–3067 |
| Idle | 4095 | 3753–4095 |

The optional 3.3 V PCF8574T module used two 1 kΩ pull-ups and 7-bit address `0x20`. P0–P4 were up, down, menu/confirm, back and deep refresh. P5–P7 and INT were unused. An isolated test completed 34,434 of 34,434 reads, including long, repeated and simultaneous key inputs. An external switch lead later broke. The latest candidate still needs a repaired assembly for acceptance.

The [battery indicator](../firmware/Reader/main/battery.cpp) reuses a calibrated GPIO3 reading for up to five minutes during normal UI activity. It scales using 83/15 with thresholds at 3.50, 3.70, 3.85 and 4.05 V. Unknown is a dash. This is a rough voltage indication. No validated capacity curve, charging algorithm or battery protection function is provided.
