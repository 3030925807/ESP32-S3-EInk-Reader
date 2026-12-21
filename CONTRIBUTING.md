# Contributing

Issues and pull requests are welcome in English or Chinese. A reproducible host failure or a small text sample you have the rights to publish is especially useful. 欢迎提交中文问题和可公开的最小复现样例。

1. Start from `main`. Keep a change focused on one behavior. Explain what a reader can observe.
2. Run `python tests/run.py` from the project root. For layout, storage or navigation changes also run the [font-backed tests](tests/README.md). Build firmware changes using the [pinned toolchain](docs/Build.md).
3. Include the commands and results. State clearly when a check is compile-only, simulated or on hardware. For timing, distinguish accepted input, panel drive, gate LOW and settled progress. Include sample count and prefetch state.
4. If you change a panel parameter, isolate the variable and explain the hardware evidence and rollback path. Do not assume a different board shares the pinout, VCOM or waveform. You can contribute entirely offline.
5. Keep copyright and license notices. Submit original work under the applicable [project license](LICENSE) and retain [third-party terms](THIRD_PARTY.md).

## Reporting an issue

Include the commit, OS, compiler, IDF version, steps, expected result and observation. For hardware, add the exact controller revision, panel model, adapter, display mode and whether the physical image agreed with the completion record. A missing receipt after a started update calls for read-only investigation. Do not repeat a physical update for a report.

Remove personal paths, credentials, serial numbers, location metadata and private text. Never attach raw NVS images, full SD contents or books without publication rights. For a security issue, use GitHub private vulnerability reporting if available. Avoid posting credentials or sensitive device data in a public issue.
