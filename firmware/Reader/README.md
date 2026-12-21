# Reader

Build this ESP-IDF project from the [repository root](../../docs/Build.md). The two configuration files are applied in order, board defaults then Reader overrides. All generated files belong under the selected build directory.

* [main](main/) contains the device application. [host.cpp](host.cpp) is the offline command harness and is excluded from the board target.
* [refresh.h](refresh.h) selects display policy. [refresh](refresh/) holds the referenced transitions and validation helpers. [driver](driver/) integrates the LCD backend.
* [CMakeLists.txt](CMakeLists.txt) replaces two default LCD translation units with local sources. The older static descriptor has an 11 MHz default. [panel.cpp](main/panel.cpp) copies it and installs the [40 MHz settings](driver/panel_timing.h) before initialization.
* [Architecture](../../docs/Architecture.md) covers memory, byte offsets and restart recovery. [License details](../../THIRD_PARTY.md) distinguish original and derived files.
