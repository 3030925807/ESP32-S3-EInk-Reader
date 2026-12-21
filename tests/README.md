# Offline validation

Run from the repository root. The tests never open a serial port. Do not pass a physical card to the standalone cache test, which intentionally writes invalid files.

| Command | Checks |
|---|---|
| `python tests/check_repository.py` | Local links with exact case, PNG dimensions and timing column order in a Git checkout. |
| `python tests/run.py` | Button edges, sleep threshold and wake handling, simulated I²C and timer failures, policy decisions, all 256 four-pixel transition combinations across 38 scans, zero padding |
| `python tests/run.py --fonts build/fonts` | Also creates two temporary prepared books, checks an invalid footer, opens the embedded index, checks chapter jump/return across reopen, separate progress, unconfirmed turns and book boundaries, captures four frames, tests five next-page predictions, menu cancellation, stale cache, short files and fallback |
| `python tests/test_reader_q38_fault.py` | Run with the IDF Python environment and `IDF_PATH` set. Generates synthetic NVS images for missing, matching, stale and corrupt fault records. |

See [setup and expected outputs](../docs/Build.md). The short suite only needs Python 3.12 and a C++14 compiler. The Q38 check extracts three functions from the actual LUT implementation so a signature change will require review. The simulated sleep test similarly embeds the current sleep loop. Do not disable Python or C++ assertions.

Previews represent the C++ host path. They cannot verify DMA timing, power levels, pigment behavior or button wiring. Hardware-dependent tests from historical experiments are excluded.
