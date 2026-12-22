#ifndef GTASA_3DS_POOL_UI_H
#define GTASA_3DS_POOL_UI_H

#include "pool_touch_3ds.h"

// Follow the pool script; returns true from the first stage after betting.
bool PortPoolUiSync();
PortPoolTouchState &PortPoolUiState();
// Add touch input to the pad state that the script reads this frame.
void PortPoolUiApplyPad(bool viewActive);

#endif
