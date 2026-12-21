#pragma once
#include "driver/panel_timing.h"

namespace reader {
enum class DisplayRequest { Navigate, OpenShelf, CleanCurrent, MeasureQ38, MeasureDu22, Cursor, ListPage, EnterReading };
enum class Refresh { Refuse, Same, Q38, Slow, Clean66, Du22 };
constexpr unsigned MaxCursorPixels=1024;

inline Refresh chooseRefresh(DisplayRequest request,bool same,bool known,unsigned quick) {
    if (request==DisplayRequest::CleanCurrent) return same ? Refresh::Clean66 : Refresh::Refuse;
    if (same) return Refresh::Same;
    if (request==DisplayRequest::Cursor && known) return Refresh::Du22;
    if (request==DisplayRequest::ListPage && known) return Refresh::Q38;
    if (request==DisplayRequest::MeasureQ38 || request==DisplayRequest::MeasureDu22) {
        if (!known) return Refresh::Refuse;
        return request==DisplayRequest::MeasureDu22 ? Refresh::Du22 : Refresh::Q38;
    }
    if (request==DisplayRequest::OpenShelf || request==DisplayRequest::EnterReading || !known || quick>=3)
        return Refresh::Slow;
    return Refresh::Q38;
}

struct Conditioning {
    int rowUs, cycles, black, white;
    constexpr int cycleLength() const { return black+white+2; }
    constexpr int scans() const { return cycles*cycleLength(); }
    int drive(int scan) const {
        int position=scan%cycleLength();
        return position<black ? 0 : position<black+white ? 1 : 2;
    }
};
constexpr Conditioning SlowClean{ReaderCleanRowUs,1,7,7};
constexpr Conditioning DeepClean{ReaderDeepRowUs,3,10,10};
}
