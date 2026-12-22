#ifndef GTASA_3DS_BOTTOM_UI_H
#define GTASA_3DS_BOTTOM_UI_H

#include "bottom_ui_state_3ds.h"

void PortBottomUiInit();
void PortBottomUiSyncState(bool uiReady, bool inMenu, bool inGameplayScene, int screenMode, int topHudMode);
void PortBottomUiOnMenuTransition(bool menuOpen);
void PortBottomUiClearForTransition();
void PortBottomUiSetScreenMode(int mode);
void PortBottomUiSetTopHudMode(int mode);
int PortBottomUiGetScreenMode();
int PortBottomUiGetTopHudMode();
bool PortBottomUiIsDiagActive();
bool PortBottomUiIsPoolViewActive();
void PortBottomUiResetForMenu();
void PortBottomUiMarkDirty(void);

bool PortHudShouldHideTopRadar();
bool PortHudShouldHideTopStats();
bool PortBottomUiGetMapStreamWindow(float *outOriginX, float *outOriginY, float *outRange, bool *outRotated,
                                    float *outAspectRatio);

void PortBottomUiTouchDown(int x, int y);
void PortBottomUiTouchMove(int x, int y);
void PortBottomUiTouchUp(int x, int y);
void PortBottomUiTouchCancel();
// Merge the held on-screen stick into raw Circle Pad and C-Stick axes.
void PortBottomUiMergeTouchSticks(int *ioLeftX, int *ioLeftY, int *ioRightX, int *ioRightY);

void PortBottomUiRender();

#endif
