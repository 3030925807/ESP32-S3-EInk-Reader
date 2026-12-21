# Measuring a page turn

[Overview](../README.md) · [Configuration](Hardware.md) · [Historical experiments](Development-Log.md) · [Data table](measurements.csv)

All timings in this report use the ED078KC1 prototype at **40 MHz** with 15 latch clocks. These are prior board measurements. The public source also contains subsequent input and sleep work. The release packaging run was offline.

**Drive** covers the panel operation being timed. **Accepted → LOW** starts after the firmware accepts the action and ends when GPIO46 returns low after the final drive. **Settled** also includes completion and progress persistence. A physical press includes debounce and may include a hold before acceptance. No optical settling sensor or human reaction timer was used.

## Three successive fast text pages

Kai text, 14 µs rows, precomputed Q38 hit each time. The starting page was deep-cleaned. No intervening clean. The test harness changed between pages 9 and 10 with the source restored in RAM, so the sequence includes a pause.

| Target within chapter | Trigger | Changed pixels | Drive | Accepted → LOW | Observation |
|---|---|---:|---:|---:|---|
| 9/16 | USB command | 294,237 | 0.798202 s | 1.192436 s | Page number checked |
| 10/16 | ADC down | 295,884 | 0.798215 s | 1.331097 s | Clean background |
| 11/16 | ADC down | 300,126 | 0.798220 s | 1.202630 s | Clear text and background |

The drive spread was 18 µs. The two physical actions varied by 128.467 ms end to end. A separate board run measured 1.192148 s to LOW on a prefetched forward turn. The visual limit on this prototype was three fast body turns. A fourth could leave distracting traces. This policy trades an occasional longer wait for a cleaner page.

## Other actions

| Case | Observations | Interpretation |
|---|---|---|
| Menu cursor down/up, DU22 | 0.860250 / 0.860258 s to LOW, 0.462164 s drive each | 13 physical rows prepared per move. All 22 scans still run. |
| Standard clean with raw cache, compact font indexes | 4.702888 s to LOW, 5.270597 s to Settled | One natural 6→7 chapter turn through restart. Different test from the three fast pages. |
| Return to text / manual deep clean | 680.225 / 680.226 ms **drawing only** | Both completed with visual checks. No cross-restart total in this pair. |
| Compressed cache experiment | Three programmatic fast turns of 1.192001 / 1.192011 / 1.192015 s followed by a slow 4.178785 s to LOW, 4.766401 s to Settled | One 43→47 book-page sequence. CRC hit, no visual grading. Different pages from the raw-cache case. Compression remains outside the main Reader. |

The compressed experiment saved 524 ms to LOW in that comparison. Matched-page board tests gave stronger evidence for the **cache read** component alone. Three runs per format averaged 0.892 s raw and 0.365 s compressed. Background pack/write averaged 0.632 and 0.557 s. Twelve simulated interruptions stopped the writer in 2.9–31.4 ms. Compact font indexes reduced loading two faces from 2.152 to 0.820 s with byte equality for 61,774 glyphs. First entry into a large directory went from 33.546 to 2.832 s using the same serial observation window in a separate one-off comparison. The new on-board action timer measured 2.683 s, of which directory preparation was 34 ms.

## How to interpret the evidence

* The CSV transcribes the numeric fields of retained board receipts. Blank means unmeasured. It contains no book text, serial identifiers, credentials or raw NVS images.
* The earlier cross-chapter acceptance sequence had 12 matching frame checksums including a reversal. It predates the final timing settings. Neither that run nor three consecutive hits establishes long-term reliability or a percentile.
* A standalone ADC/expander check and a host simulation cannot grade contrast. Temperature sweeps, reflectance, long-run failure rate, battery life and repeatability on other boards remain open.
* For a future hardware report, record board revision, source/target identities, trigger, cache hit, row period, mode, phase counts, FIFO empty events, accepted/LOW/Settled timestamps and visual judgment separately. Stop on a mismatch or lost completion. Never repeat a physical action just to fill in a timing cell.
