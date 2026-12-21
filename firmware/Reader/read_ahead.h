#pragma once
#include "navigation.h"
#include "direct_b_prepare.h"
#include "q38_planes.h"
#include <algorithm>
#include <cstring>

namespace reader {
// Owned by the reader task. Its only scratch is the ordinary front frame and
// the panel's ordinary difference buffer. Neither is the displayed frame.
struct NextPage {
    unsigned appearance=0;
    uint32_t sequence=0, sourceCrc=0, targetOffset=0, targetCrc=0, changed=0;
    bool ready=false, hasDifference=false, storedForSlowTurn=false;

    bool renderNext(const Reader& ui,uint8_t* frame,const ContinueWork& keepGoing) {
        if (ui.screen!=Screen::Reading || ui.page+1>=ui.volume.starts.size()) return false;
        targetOffset=ui.volume.starts[ui.page+1];
        vector<Row> rows;
        if (!ui.readingRows(ui.page+1,rows) || !keepGoing() || !draw(ui.font,rows,frame,keepGoing,ui.bodyInk())) return false;
        appearance=ui.appearance;
        ui.drawBattery(frame);
        targetCrc=0;
        for (size_t i=0;i<FrameBytes;i+=16384) {
            if (!keepGoing()) return false;
            targetCrc=crc32(frame+i,std::min<size_t>(16384,FrameBytes-i),targetCrc);
        }
        return true;
    }

    bool matches(uint32_t seq,uint32_t frame,const View& from,const View& to) const {
        return ready && sequence==seq && sourceCrc==frame &&
            from.screen==uint32_t(Screen::Reading) && to.screen==from.screen &&
            to.book==from.book && to.selectedPath==from.selectedPath &&
            to.first==from.first && to.last==from.last && to.offset==targetOffset && to.offset>from.offset;
    }
};

inline bool prepareBodyPlanes(const uint8_t* source,const uint8_t* target,uint8_t* scratch,
                              bool* dirty,uint32_t& changed,const ContinueWork& keepGoing={}) {
    static_assert(Q38_STORAGE_BYTES==2*FrameBytes,"one existing PSRAM scratch buffer");
    changed=0;
    for (unsigned y=0;y<Q38_HEIGHT;y+=16) {
        if (keepGoing && !keepGoing()) return false;
        if (!q38_prepare_rows(source,target,scratch,dirty,y,std::min(y+16,unsigned(Q38_HEIGHT)),&changed))
            return false;
    }
    return true;
}

// Text frames use two levels. Pack the same source/target nibbles as direct_b
// without modifying either frame. Other pixel formats take the normal paint path.
inline bool prepareTextDifference(const uint8_t* source,const uint8_t* target,
                                  uint8_t* difference,bool* dirty,uint32_t& changed,
                                  const ContinueWork& keepGoing) {
    using namespace direct_b;
    changed=0;
    for (size_t y=0;y<kHeight;++y) {
        if (!(y%16) && !keepGoing()) return false;
        bool rowChanged=false;
        const size_t end=(y+1)*(kWidth/2);
        for (size_t i=y*(kWidth/2);i<end;i+=4) {
            uint32_t oldPixels,newPixels;
            memcpy(&oldPixels,source+i,4);
            memcpy(&newPixels,target+i,4);
            if (oldPixels!=(oldPixels&0x11111111u)*15u ||
                newPixels!=(newPixels&0x11111111u)*15u) return false;
            const uint32_t lo=spread16(oldPixels)|(spread16(newPixels)<<4);
            const uint32_t hi=spread16(oldPixels>>16)|(spread16(newPixels>>16)<<4);
            memcpy(difference+2*i,&lo,4);
            memcpy(difference+2*i+4,&hi,4);
            rowChanged|=oldPixels!=newPixels;
            changed+=__builtin_popcount((oldPixels^newPixels)&0x11111111u);
        }
        dirty[y]=rowChanged;
    }
    return true;
}
}
