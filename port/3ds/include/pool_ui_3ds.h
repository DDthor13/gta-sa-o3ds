#ifndef GTASA_3DS_POOL_UI_H
#define GTASA_3DS_POOL_UI_H

#include "pool_touch_3ds.h"

// Follow the running pool script; returns true while a game is being played.
bool PortPoolUiSync();
PortPoolTouchState &PortPoolUiState();
// Add touch input to the pad state that the script reads this frame.
void PortPoolUiApplyPad(bool viewActive);

#endif
