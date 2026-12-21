#pragma once
#include <cstdint>
#include "refresh.h"
#include "navigation.h"
#include "q38_fault.h"

namespace panel {
// Card is unmounted for every drive. Target/source are physical, nibble-packed 4 bpp.
void low();
bool isLow();
bool init();
bool condition(const reader::Conditioning& profile);
bool prepareNext(const uint8_t* source,const uint8_t* target,uint32_t& changed,
                 const reader::ContinueWork& keepGoing);
bool paint(uint8_t* source,uint8_t* target,reader::Refresh refresh,bool cursorTest=false,
           const uint32_t* preparedChanges=nullptr,q38_fault::Sink onFault=nullptr,bool bodyTurn=false,reader::CursorBand band={});
int64_t lastPaintLowUs();
int64_t lastDriveUs();
uint32_t lastChangedPixels();
}
