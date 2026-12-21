# Engineering record

[Current timings](Performance.md) · [Architecture](Architecture.md) · [Next work](Roadmap.md)

The public history retains the source portions of 15 development commits that affected the EPDiy component, text metrics or ADC buttons. The original subjects, authors and timestamps remain. Files were filtered and relocated, so identifiers changed. Early subjects describe broader experiments than the surviving files. These commits are useful diffs, not independently buildable releases. The current Reader, initially developed outside those tracked paths, enters the public tree in a fresh import.

## Bring-up and reading

1. **V0.1–V0.2** established panel orientation and a small fixed Chinese glyph subset. The prototype used the seller's direct GPIO46 gate. Attempts to apply the upstream power sequence exposed board-specific I²C assumptions.
2. **V0.3** progressed from a microSD probe and UTF-8 decoding to a 14-page serial check, byte-based reconstruction and physical text. The page builder and renderer were given a single [metrics definition](../libraries/TxtLayoutMetrics/src/TxtLayoutMetrics.h).
3. **V0.4 and later** added ADC buttons, bidirectional navigation, a bookshelf and isolated progress per book. Two-book resume, end-of-book behavior, chapter jumps, return and wraparound were exercised. A separate 12-update reversal and cross-chapter run matched independent frame checks. These are historical stage names, not published GitHub releases.
4. **Current source** includes prepared books, USB transfer, optional Kai typography across screens, per-chapter footer, cache, expander input and a voltage indicator. A five-key build passed return and same-view deep-clean checks. A later icon build reached the shelf. A broken switch lead interrupted further inspection. The P3 light-sleep candidate has host and compile evidence only.

## Why the display path changed

**Old GC16 benchmarks.** An early page test timed 6,453 ms for GC16 after 6,062 ms of clearing, with 13,199 ms for the transaction. Removing clear in a separate trial yielded 6,365 ms for GC16 and 7,095 ms overall. Another early failure left inverted content after interruption. The evidence does not establish a universal progressive-blackening mechanism. Completion in software and readable pixels were assessed separately.

**Cache and feeder work.** Increasing the pixel clock exposed starvation. A 64-byte data cache line, dual-core feeder scheduling, 4 KiB preparation stacks, deeper internal queues, prefill, optimized conversion and lighter diagnostics increased sustainable line delivery to LCD/GDMA. The project retained the EPDiy DMA design. A historical 11 MHz P11Q4 diagnostic took **2,182 ms GC16 / 2,187 ms transaction** with 38 scans, 76 callbacks, 13,376 GDMA EOF events and zero empty queues. Serial output vanished during the run. A persisted receipt and the visible test pattern established completion. The accounting predicate was corrected to expect two callbacks per scan.

A separate five-transition diagnostic sequence measured 1,908, 1,988, 1,988, 1,893 and 2,002 ms for GC16 with 750 ms viewing intervals, mean 1,955.8 ms. All five completed without queue starvation and the last pattern was confirmed. Later P13 text samples were around 1.925–2.130 s for the GC16/transaction interval. The original 6.4 s result, the single 2.182 s pattern, five patterns and text samples have different workloads. No controlled speedup ratio follows from these numbers.

**A gray stripe and a faint old letter had different causes.** A changing marker exposed a band on otherwise unchanged pixels in the same physical rows. The [difference converter](../third_party/epdiy2/src/output_common/lut.c) now emits NOP per unchanged pixel. Pale remnants after a black-to-white transition still occurred. Repeated isolated trials did not consistently amplify the original stripes. Visual darkness was not measured photometrically.

| Path tested on this assembly | Finding | Decision |
|---|---|---|
| GC16 alone | Readable single pages, faint retention possible | Historical reference |
| Direct GL16 or DU text-to-text | Severe old text superposition, graded G3 for each | Rejected for general body turns |
| DU after a known white base | Clear text in the white-to-page test | Use after cleaning, with a verified phase map |
| Binary Q38 | Fast differential turns, accumulated image retention on the fourth fast turn | Limit ordinary body turns to three, then clean |
| DU22 cursor | Small isolated arrow differences passed visual checks | Require a known source, constrained change region and at most 1,024 changed pixels |

**Cleaning and restart.** The experiments reduced conditioning to seven black, seven white and two empty scans for ordinary turns. DU20 uses 20 active scans plus a terminal scan, omitting one repeated reference phase. Earlier work used a fused white-source conversion, RTC restart handoff, controlled startup logging, memory-test settings and buffer swaps to reduce overhead. A stronger CLEAN66 is reserved for a requested same-frame refresh. Source identity, power boundaries and receipts are part of the protocol. The handoff cannot be replaced with an unconditional retry.

**Timing and starvation.** At 40 MHz, four latch clocks produced a software completion without a visible page change. Fifteen latch clocks and independent row periods were validated instead. A menu transition later emptied the line queue on scan zero, row 243. The current path prepares four binary drive planes before starting Q38, including cross-screen actions. A prior board comparison checked 25,039,872 output bytes per case over 38 scans including padding. The queue fault prompted first-error capture and an offline NVS reader.

**Storage on the critical path.** Full font index loads dominated part of the planned restart. RFI1 keeps the same glyph records with fewer SD reads. The raw page cache originally remained empty because FatFs returned ENOSYS for `fdopen`. File-descriptor writes fixed it. The reader validates a cached page and can redraw from the book. Compression was measured separately and is still experimental.

## Evidence boundary

Timings are selected transcriptions from the prototype's engineering measurements. Personal reading content, full serial logs, raw flash images and vendor files are withheld. The reproducible part of this release is the [build and offline validation](Build.md). Replication on another hardware revision is an open task.
