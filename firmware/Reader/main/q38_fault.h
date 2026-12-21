#pragma once
#include <cstdint>

namespace q38_fault {
// Fixed little-endian NVS format. A missing counter/position is distinct from zero.
constexpr uint32_t Unknown = UINT32_MAX;
constexpr uint32_t Magic = 0x31463351; // "Q3F1"
constexpr char Key[] = "q38_fault";
enum class Point : uint32_t { BeforeDraw=1, DriveCheck, FrameChecksum };

struct Details {
    Point point = Point::BeforeDraw;
    uint32_t drawError=Unknown, renderError=Unknown, watchdog=Unknown;
    uint32_t phase=Unknown, lcdStarts=Unknown, vsync=Unknown;
    uint32_t completed=Unknown, prefillTimeouts=Unknown, empty[2]={Unknown,Unknown};
    uint32_t firstEmptyPhase=Unknown, firstEmptyLine=Unknown, firstEmptyQueue=Unknown;
    uint32_t actualFrame=Unknown;
};
using Sink = void (*)(const Details&);

struct Record {
    uint32_t magic, sequence, nonce, targetFrame, activeChecksum;
    Details details;
    uint32_t checksum;
};
static_assert(sizeof(Record)==84, "Q3F1 NVS wire format");
}
