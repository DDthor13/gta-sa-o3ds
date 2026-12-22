#ifndef GTASA_3DS_FRONTEND_H
#define GTASA_3DS_FRONTEND_H

#include "Game/Core/dma.h"
#include "ui_typography_3ds.h"

class CMenuManager;
struct sMenuEntry;
struct PortCheatKbLayout;
struct PortCheatKbState;

// Layout constants for the scrollable 400x240 controls list on 3DS.
#define PORT_REDEFINE_ROWS 14
#define PORT_REDEFINE_LIST_Y 52
#define PORT_REDEFINE_LINE 24
#define PORT_REDEFINE_BAR_TOP 1
#define PORT_REDEFINE_SCALE_Y 1.35f
#define PORT_REDEFINE_BINDINGS_X 360.0f
#define PORT_REDEFINE_BINDING_SCALE_X 0.74f
#define PORT_REDEFINE_BINDING_WIDTH 240.0f
#define PORT_REDEFINE_SCROLL_X 610.0f

// Frontend TXD slots that need texture-pool and linear headroom before loading.
enum PortFrontendTxdKind {
    PORT_FRONTEND_TXD_1,
    PORT_FRONTEND_TXD_PC,
    PORT_FRONTEND_TXD_2,
    PORT_FRONTEND_TXD_3
};

// Persisted 3DS display, graphics, HUD, and visual-effect settings.
int32 GetFrameLimit();
void SetFrameLimit(int32 limit);
void PortFrontendChangeFrameLimit(int32 step);

bool8 GetFpsCounter();
void SetFpsCounter(bool8 on);
bool8 GetStereo3D();
void SetStereo3D(bool8 on);

bool8 GetVfxBloom();
void SetVfxBloom(bool8 on);
bool8 GetVfxShadows();
void SetVfxShadows(bool8 on);
bool8 GetVfxRealTimeShadow();
void SetVfxRealTimeShadow(bool8 on);
bool8 GetVfxFragLighting();
void SetVfxFragLighting(bool8 on);
bool8 GetVfxStencilShadows();
void SetVfxStencilShadows(bool8 on);
bool8 GetVfxMatFxEnv();
void SetVfxMatFxEnv(bool8 on);
bool8 GetVfxHqTextures();
void SetVfxHqTextures(bool8 on);
bool8 GetVfxGpuSkinning();
void SetVfxGpuSkinning(bool8 on);

int32 GetBottomScreenMode();
void SetBottomScreenMode(int32 mode);
int32 GetTopHudMode();
void SetTopHudMode(int32 mode);
int32 GetTop2DMode();
void SetTop2DMode(int32 mode);
int32 GetBottomBrightness();
void SetBottomBrightness(int32 level);

// Persisted 3DS Circle Pad, C-Stick response curve, and gyroscope aiming settings.
int32 GetCirclePadSensitivity();
void SetCirclePadSensitivity(int32 pct);
int32 GetCStickSensitivity();
void SetCStickSensitivity(int32 pct);
int32 GetCStickDeadzone();
void SetCStickDeadzone(int32 pct);
int32 GetStickCurve();
void SetStickCurve(int32 mode);
int32 GetGyroAimMode();
void SetGyroAimMode(int32 mode);
int32 GetGyroSensitivity();
void SetGyroSensitivity(int32 level);

// Bottom-screen card for the control map pages.
struct PortControlMapCard
{
    const char *title;
    char body[192];
    char warning[128];
};

// Describe one button row, or the active stick axes when selection is negative.
void PortFrontendDescribeControlMap(int selection, PortControlMapCard *card);

// Shared frontend typography helpers for 3DS menu screens.
void PortSetMenuTierScale(PortUiFrontendTier tier, bool useLangScale);
void PortPrintFitInBox(float x, float y, char *text, PortUiFrontendTier tier, float maxWidth);

// Dispatch hooks called from Frontend_PC.cpp.
void PortFrontendInitScreens();
void PortFrontendOnLoadSettings(CMenuManager *menu);
bool PortFrontendHandleOption(CMenuManager *menu, uint8 action, int8 leftRight);
void PortFrontendResetDisplayHudDefaults();
void PortFrontendResetGraphicsDefaults();
void PortFrontendResetControlsDefaults();
// Write the learned gyroscope bias to sa.ini when it is due; a write blocks for the SD card.
void PortFrontendStoreGyroBias();
bool PortFrontendDrawHelperText(CMenuManager *menu, char *passedHelper);
// Print the build version in the bottom-left corner of the main menu.
void PortFrontendDrawVersionLabel(CMenuManager *menu);
bool8 PortFrontendScanMissionPacks(CMenuManager *menu);
int PortFrontendRedefineFirst(int selection, int rows);
void PortFrontendRedefineFit(char *text, float scaleX, float scaleY, float width);
bool PortFrontendDrawControllerSetupBody(CMenuManager *menu, char *const *controllerList, const int *actions,
                                         int maxAction);
void PortFrontendHandleCancelButton(CMenuManager *menu, bool8 *goBackOneMenu);

// Dispatch hooks called from Frontend.cpp.
void PortFrontendReserveTxdSpace(PortFrontendTxdKind kind);
char *PortFrontendGetScreenTitle(const char *titleKey);
char *PortFrontendGetTextOverride(const char *textKey);
void PortFrontendSetEntryFont(Int8 screen, int8 textType, uint8 action);
bool PortFrontendGetEntryLabel(const CMenuManager *menu, Int32 optionIndex, char **outLabel);
char *PortFrontendGetOptionValue(uint8 action, char *printBuf);
void PortFrontendDrawEntryStrings(CMenuManager *menu, const sMenuEntry &entry, char *mainStr, char *extraStr);
void PortFrontendDrawSlider(CMenuManager *menu, const sMenuEntry &entry);
void PortFrontendPrintRadioStationList(CMenuManager *menu);
void PortFrontendSetDefaultPreferences(CMenuManager *menu, int8 screenToDefault);

// Shared Cheats keyboard state and touch hooks bridging frontend and bottom UI.
const PortCheatKbLayout &PortCheatsKeyboardLayout();
PortCheatKbState &PortCheatsKeyboardState();
bool PortCheatsIsScreenActive();
void PortCheatsHandleTouchDown(int x, int y);
void PortCheatsHandleTouchMove(int x, int y);
void PortCheatsHandleTouchUp(int x, int y);
void PortCheatsHandleTouchCancel();

#endif
