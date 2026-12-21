#pragma once
#include "reader_buttons.h"
// Called only with SD mounted, at cold idle before panel initialization.
reader::ButtonAction waitForBooks(reader::ReaderInput& buttons);
