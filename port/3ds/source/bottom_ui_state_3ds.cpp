#include "bottom_ui_state_3ds.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

namespace {

const float ZOOM_PRESETS[] = {120.0f, 180.0f, 260.0f, 380.0f, 560.0f, 900.0f};
const int ZOOM_PRESET_COUNT = (int)(sizeof(ZOOM_PRESETS) / sizeof(ZOOM_PRESETS[0]));
PortBottomRect g_activeMapOverlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
int g_activeMapOverlayCount = 0;
float g_activeMapFrameInsetPx = 0.0f;
float g_activeMapFrameCornerRadiusPx = 0.0f;

PortBottomRect MakeRect(int x0, int y0, int x1, int y1)
{
    PortBottomRect r;
    r.x0 = x0;
    r.y0 = y0;
    r.x1 = x1;
    r.y1 = y1;
    return r;
}

void AddButton(PortBottomLayout *layout, PortBottomHitId id, int x0, int y0, int x1, int y1, bool overlayOnMap,
               bool enabled)
{
    if (!layout || layout->buttonCount >= PORT_BOTTOM_MAX_BUTTONS)
        return;
    PortBottomButton &btn = layout->buttons[layout->buttonCount++];
    btn.id = id;
    btn.rect = MakeRect(x0, y0, x1, y1);
    btn.overlayOnMap = overlayOnMap;
    btn.enabled = enabled;
}

PortBottomAction HitToAction(PortBottomHitId id)
{
    switch (id) {
    case PORT_BOTTOM_HIT_ZOOM_OUT:
        return PORT_BOTTOM_ACT_ZOOM_OUT;
    case PORT_BOTTOM_HIT_ZOOM_IN:
        return PORT_BOTTOM_ACT_ZOOM_IN;
    case PORT_BOTTOM_HIT_CENTER:
        return PORT_BOTTOM_ACT_CENTER;
    case PORT_BOTTOM_HIT_FULL_TOGGLE:
        return PORT_BOTTOM_ACT_TOGGLE_FULL;
    case PORT_BOTTOM_HIT_CLEAR_WP:
        return PORT_BOTTOM_ACT_CLEAR_WP;
    case PORT_BOTTOM_HIT_WEAPON_PREV:
        return PORT_BOTTOM_ACT_WEAPON_PREV;
    case PORT_BOTTOM_HIT_WEAPON_NEXT:
        return PORT_BOTTOM_ACT_WEAPON_NEXT;
    case PORT_BOTTOM_HIT_WEAPON_ICON:
    case PORT_BOTTOM_HIT_QUICK_WEAPONS:
        return PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER;
    case PORT_BOTTOM_HIT_RADIO_CARD:
    case PORT_BOTTOM_HIT_QUICK_RADIO:
        return PORT_BOTTOM_ACT_OPEN_RADIO_PICKER;
    case PORT_BOTTOM_HIT_PICKER_CLOSE:
        return PORT_BOTTOM_ACT_CLOSE_PICKER;
    case PORT_BOTTOM_HIT_DIAG:
        return PORT_BOTTOM_ACT_OPEN_DIAG;
    case PORT_BOTTOM_HIT_DIAG_EXIT:
        return PORT_BOTTOM_ACT_EXIT_DIAG;
    default:
        return PORT_BOTTOM_ACT_NONE;
    }
}

void ViewportScale(const PortBottomRect &viewport, float *outCx, float *outCy, float *outScale)
{
    float w = (float)(viewport.x1 - viewport.x0);
    float h = (float)(viewport.y1 - viewport.y0);
    float maxDim = w > h ? w : h;
    *outCx = 0.5f * (float)(viewport.x0 + viewport.x1);
    *outCy = 0.5f * (float)(viewport.y0 + viewport.y1);
    *outScale = maxDim > 0.0f ? 0.5f * maxDim : 1.0f;
}

void PopulateHeaderAndDiag(PortBottomLayout *layout, bool diagCompiled)
{
    layout->hasHeader = true;
    layout->headerRect = MakeRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, 28);
    layout->districtX = 8;
    layout->districtY = 4;
    layout->districtMaxWidth = diagCompiled ? 196 : 252;
    layout->rangeX = diagCompiled ? 256 : 312;
    layout->rangeY = 9;
    layout->rangeRightAlign = true;
    layout->rangeMaxWidth = 44;
    if (diagCompiled)
        AddButton(layout, PORT_BOTTOM_HIT_DIAG, 264, 0, PORT_BOTTOM_SCREEN_WIDTH, 28, false, true);
}

void PopulateSplitFooter(PortBottomLayout *layout, bool radioTunable, int radioX0, int radioSingleCx, int radioMaxW)
{
    layout->hasFooter = true;
    layout->footerRect = MakeRect(0, 208, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT);
    AddButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, 0, 208, 32, 240, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, 32, 208, 64, 240, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_CENTER, 64, 208, 136, 240, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, 136, 208, 192, 240, false, true);

    layout->radioRect = MakeRect(radioX0, 208, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT);
    layout->radioSingleCenterX = radioSingleCx;
    layout->radioSingleY = 218;
    layout->radioLine1X = radioSingleCx;
    layout->radioLine1Y = 210;
    layout->radioLine2X = radioSingleCx;
    layout->radioLine2Y = 224;
    layout->radioMaxWidth = radioMaxW;
    if (radioTunable)
        AddButton(layout, PORT_BOTTOM_HIT_RADIO_CARD, radioX0, 208, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT,
                  false, true);
}

void PopulateWeaponSlot(PortBottomLayout *layout, int prevX0)
{
    const int iconHitX0 = prevX0 + 28;
    const int iconHitX1 = iconHitX0 + 56;
    const int nextX1 = iconHitX1 + 28;
    AddButton(layout, PORT_BOTTOM_HIT_WEAPON_PREV, prevX0, 32, iconHitX0, 88, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_WEAPON_ICON, iconHitX0, 32, iconHitX1, 88, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_WEAPON_NEXT, iconHitX1, 32, nextX1, 88, false, true);
    layout->weaponIconRect = MakeRect(iconHitX0 + 6, 32, iconHitX1 - 6, 76);
}

void PopulateMapPickerPills(PortBottomLayout *layout, bool diagCompiled, bool radioTunable)
{
    // Place quick picker pills below the top-right diagnostic trigger when present.
    const int pillY0 = diagCompiled ? 42 : 10;
    const int pillY1 = pillY0 + 28;
    if (radioTunable)
        AddButton(layout, PORT_BOTTOM_HIT_QUICK_RADIO, 234, pillY0, 270, pillY1, true, true);
    AddButton(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, 274, pillY0, 310, pillY1, true, true);
}

// Fill the 80-pixel column right of a full-height square map with its controls.
void PopulateMapSidePanel(PortBottomLayout *layout, bool diagCompiled, bool radioTunable)
{
    layout->mapViewport = MakeRect(0, 0, PORT_BOTTOM_SCREEN_HEIGHT, PORT_BOTTOM_SCREEN_HEIGHT);
    if (diagCompiled)
        AddButton(layout, PORT_BOTTOM_HIT_DIAG, 244, 10, 316, 38, false, true);
    // Place quick picker pills below the diagnostic trigger when present.
    const int pillY0 = diagCompiled ? 42 : 10;
    const int pillY1 = pillY0 + 28;
    if (radioTunable)
        AddButton(layout, PORT_BOTTOM_HIT_QUICK_RADIO, 244, pillY0, 278, pillY1, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, 282, pillY0, 316, pillY1, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, 244, 106, 280, 134, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, 280, 106, 316, 134, false, true);
    AddButton(layout, PORT_BOTTOM_HIT_CENTER, 244, 134, 316, 162, false, true);
}

}  // namespace

void PortBottomStateInit(PortBottomUiState &state, bool diagCompiled)
{
    memset(&state, 0, sizeof(state));
    state.screenMode = PORT_BOTTOM_MODE_FULL_MAP;
    state.topHudMode = PORT_TOP_HUD_AUTO;
    state.gameplayStarted = false;
    state.inMenu = false;
    state.inGameplayScene = false;
    state.poolActive = false;
    state.diagCompiled = diagCompiled;
    state.diagActive = false;
    state.fullMapOverride = false;
    state.waypointActive = false;
    state.radioTunable = false;
    state.mapRange = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    state.mapOriginX = 0.0f;
    state.mapOriginY = 0.0f;
    state.followPlayer = true;
    state.rotateWithCamera = true;
    state.pointerDown = false;
    state.pressedHit = PORT_BOTTOM_HIT_NONE;
    state.touchActionCounter = 0;
    state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
    state.pendingSelectionValue = -1;
    state.carriedWeaponMask = 1u;
    state.activeWeaponSlot = 0;
    state.activeRadioStation = PORT_RADIO_STATION_OFF;
    state.pressedPickerValue = -1;
}

int PortBottomClampScreenMode(int mode)
{
    if (mode < PORT_BOTTOM_MODE_FULL_MAP || mode >= PORT_BOTTOM_MODE_COUNT)
        return PORT_BOTTOM_MODE_FULL_MAP;
    return mode;
}

int PortBottomClampTopHudMode(int mode)
{
    if (mode < PORT_TOP_HUD_AUTO || mode > PORT_TOP_HUD_MINIMAL)
        return PORT_TOP_HUD_AUTO;
    return mode;
}

float PortBottomClampRange(float range)
{
    if (range < PORT_BOTTOM_MAP_MIN_RANGE)
        return PORT_BOTTOM_MAP_MIN_RANGE;
    if (range > PORT_BOTTOM_MAP_MAX_RANGE)
        return PORT_BOTTOM_MAP_MAX_RANGE;
    return range;
}

float PortBottomClampWorldCoord(float coord)
{
    if (coord < -PORT_BOTTOM_WORLD_HALF_SIZE)
        return -PORT_BOTTOM_WORLD_HALF_SIZE;
    if (coord > PORT_BOTTOM_WORLD_HALF_SIZE)
        return PORT_BOTTOM_WORLD_HALF_SIZE;
    return coord;
}

float PortBottomStepZoom(float current, int delta)
{
    float clamped = PortBottomClampRange(current);
    if (delta < 0) {
        // Zoom in shrinks visible world range down to the nearest lower preset.
        for (int i = ZOOM_PRESET_COUNT - 1; i >= 0; i--) {
            if (ZOOM_PRESETS[i] < clamped - 1.0f)
                return ZOOM_PRESETS[i];
        }
        return PORT_BOTTOM_MAP_MIN_RANGE;
    }
    if (delta > 0) {
        // Zoom out expands visible world range up to the nearest higher preset.
        for (int i = 0; i < ZOOM_PRESET_COUNT; i++) {
            if (ZOOM_PRESETS[i] > clamped + 1.0f)
                return ZOOM_PRESETS[i];
        }
        return PORT_BOTTOM_MAP_MAX_RANGE;
    }
    return clamped;
}

void PortBottomStateSetScreenMode(PortBottomUiState &state, int mode)
{
    int cleanMode = PortBottomClampScreenMode(mode);
    if (state.screenMode != cleanMode) {
        state.screenMode = cleanMode;
        state.fullMapOverride = false;
        if (state.overlayMode != PORT_BOTTOM_OVERLAY_NONE) {
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
        }
    }
    PortBottomSanitizeOverlay(state);
}

void PortBottomStateSetTopHudMode(PortBottomUiState &state, int mode)
{
    state.topHudMode = PortBottomClampTopHudMode(mode);
}

PortBottomUiView PortBottomResolveView(const PortBottomUiState &state)
{
    if (state.diagActive)
        return PORT_BOTTOM_VIEW_NONE;
    if (!state.gameplayStarted)
        return PORT_BOTTOM_VIEW_NONE;
    if (state.inMenu)
        return PORT_BOTTOM_VIEW_MENU;
    if (state.screenMode == PORT_BOTTOM_MODE_OFF)
        return PORT_BOTTOM_VIEW_NONE;
    if (!state.inGameplayScene)
        return PORT_BOTTOM_VIEW_IDLE;
    if (state.poolActive)
        return PORT_BOTTOM_VIEW_POOL;
    if (state.screenMode == PORT_BOTTOM_MODE_FULL_MAP)
        return PORT_BOTTOM_VIEW_FULL_MAP;
    if (state.fullMapOverride)
        return PORT_BOTTOM_VIEW_EXPANDED_MAP;
    if (state.screenMode == PORT_BOTTOM_MODE_PANORAMA)
        return PORT_BOTTOM_VIEW_PANORAMA;
    if (state.screenMode == PORT_BOTTOM_MODE_TOUCH_STICKS)
        return PORT_BOTTOM_VIEW_TOUCH_STICKS;
    return PORT_BOTTOM_VIEW_GROVE_SPLIT;
}

PortBottomOverlayMode PortBottomResolveOverlay(const PortBottomUiState &state)
{
    const PortBottomUiView view = PortBottomResolveView(state);
    if (!PortBottomViewHasMap(view))
        return PORT_BOTTOM_OVERLAY_NONE;
    if (state.overlayMode == PORT_BOTTOM_OVERLAY_RADIO)
        return state.radioTunable ? PORT_BOTTOM_OVERLAY_RADIO : PORT_BOTTOM_OVERLAY_NONE;
    if (state.overlayMode == PORT_BOTTOM_OVERLAY_WEAPONS)
        return PORT_BOTTOM_OVERLAY_WEAPONS;
    return PORT_BOTTOM_OVERLAY_NONE;
}

void PortBottomSanitizeOverlay(PortBottomUiState &state)
{
    const PortBottomOverlayMode resolved = PortBottomResolveOverlay(state);
    if (state.overlayMode != resolved) {
        state.overlayMode = resolved;
        state.pendingSelectionValue = -1;
        state.pressedPickerValue = -1;
        state.touchActionCounter++;
        if (state.pointerDown &&
            (state.pressedHit == PORT_BOTTOM_HIT_PICKER_TILE || state.pressedHit == PORT_BOTTOM_HIT_PICKER_CLOSE)) {
            PortBottomTouchCancel(state);
        }
    }
}

bool PortBottomBuildActivePickerLayout(const PortBottomUiState &state, PortBottomPickerLayout *outLayout)
{
    if (!outLayout)
        return false;
    const PortBottomOverlayMode overlay = PortBottomResolveOverlay(state);
    if (overlay == PORT_BOTTOM_OVERLAY_WEAPONS) {
        PortBottomBuildWeaponPickerLayout(state.carriedWeaponMask, state.activeWeaponSlot, outLayout);
        return true;
    }
    if (overlay == PORT_BOTTOM_OVERLAY_RADIO) {
        PortBottomBuildRadioPickerLayout(state.activeRadioStation, state.hasUserTracks, outLayout);
        return true;
    }
    return false;
}

bool PortBottomViewHasMap(PortBottomUiView view)
{
    return view == PORT_BOTTOM_VIEW_FULL_MAP || view == PORT_BOTTOM_VIEW_GROVE_SPLIT ||
           view == PORT_BOTTOM_VIEW_PANORAMA || view == PORT_BOTTOM_VIEW_EXPANDED_MAP ||
           view == PORT_BOTTOM_VIEW_TOUCH_STICKS;
}

bool PortBottomViewHasHud(PortBottomUiView view)
{
    return view == PORT_BOTTOM_VIEW_GROVE_SPLIT || view == PORT_BOTTOM_VIEW_PANORAMA ||
           view == PORT_BOTTOM_VIEW_TOUCH_STICKS;
}

bool PortBottomWantsGpuOutput(const PortBottomUiState &state)
{
    return PortBottomResolveView(state) != PORT_BOTTOM_VIEW_NONE;
}

bool PortBottomWantsDiagConsole(const PortBottomUiState &state)
{
    if (!state.diagCompiled)
        return false;
    return !state.gameplayStarted || state.diagActive;
}

bool PortBottomIsMapHudSplitActive(const PortBottomUiState &state)
{
    return PortBottomViewHasHud(PortBottomResolveView(state));
}

bool PortBottomShouldHideTopRadar(const PortBottomUiState &state)
{
    if (state.screenMode == PORT_BOTTOM_MODE_OFF)
        return false;
    PortBottomUiView view = PortBottomResolveView(state);
    if (!PortBottomViewHasMap(view))
        return false;
    return state.topHudMode != PORT_TOP_HUD_FULL;
}

bool PortBottomShouldHideTopStats(const PortBottomUiState &state)
{
    if (state.screenMode == PORT_BOTTOM_MODE_OFF)
        return false;
    PortBottomUiView view = PortBottomResolveView(state);
    if (!PortBottomViewHasMap(view))
        return false;
    if (state.topHudMode == PORT_TOP_HUD_FULL)
        return false;
    if (state.topHudMode == PORT_TOP_HUD_MINIMAL)
        return true;
    return PortBottomViewHasHud(view);
}

PortBottomRect PortBottomDiagExitRect()
{
    return MakeRect(256, 0, PORT_BOTTOM_SCREEN_WIDTH, 32);
}

bool PortBottomRectContains(const PortBottomRect &rect, int x, int y)
{
    return x >= rect.x0 && x < rect.x1 && y >= rect.y0 && y < rect.y1;
}

void PortBottomGetLayout(PortBottomUiView view, bool diagCompiled, bool waypointActive, bool radioTunable,
                         PortBottomLayout *outLayout)
{
    if (!outLayout)
        return;
    memset(outLayout, 0, sizeof(*outLayout));
    outLayout->view = view;
    outLayout->starsPerRow = PORT_BOTTOM_WANTED_STARS;

    if (view == PORT_BOTTOM_VIEW_FULL_MAP) {
        outLayout->hasMap = true;
        outLayout->hasFloatingPill = true;
        outLayout->mapViewport = MakeRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT);
        outLayout->districtX = 15;
        outLayout->districtY = 11;
        const int rightLimit = radioTunable ? 230 : (diagCompiled ? 253 : 270);
        outLayout->districtMaxWidth = rightLimit - outLayout->districtX - 8;
        outLayout->rangeX = 15;
        outLayout->rangeY = 32;
        outLayout->rangeRightAlign = false;
        outLayout->rangeMaxWidth = 80;

        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_OUT, 11, 201, 43, 229, true, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_IN, 43, 201, 75, 229, true, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_CENTER, 75, 201, 151, 229, true, true);
        if (waypointActive) {
            AddButton(outLayout, PORT_BOTTOM_HIT_CLEAR_WP, 151, 201, 215, 229, true, true);
            outLayout->footerRect = MakeRect(11, 201, 215, 229);
        } else {
            outLayout->footerRect = MakeRect(11, 201, 151, 229);
        }
        if (diagCompiled)
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 257, 10, 309, 38, true, true);
        PopulateMapPickerPills(outLayout, diagCompiled, radioTunable);
        return;
    }

    if (view == PORT_BOTTOM_VIEW_GROVE_SPLIT) {
        outLayout->hasMap = true;
        outLayout->hasHud = true;
        PopulateHeaderAndDiag(outLayout, diagCompiled);
        outLayout->mapViewport = MakeRect(6, 28, 186, 208);

        PopulateWeaponSlot(outLayout, 200);
        outLayout->healthBar = MakeRect(204, 96, 312, 108);
        outLayout->armourBar = MakeRect(204, 112, 312, 124);
        outLayout->oxygenBar = MakeRect(204, 128, 312, 140);
        outLayout->clockRect = MakeRect(204, 145, 312, 160);
        outLayout->cashRect = MakeRect(204, 165, 312, 180);

        const int stars[PORT_BOTTOM_WANTED_STARS] = {210, 229, 248, 267, 286, 305};
        for (int i = 0; i < PORT_BOTTOM_WANTED_STARS; i++)
            outLayout->starCenterX[i] = stars[i];
        outLayout->starY = 188;

        PopulateSplitFooter(outLayout, radioTunable, 200, 260, 104);
        return;
    }

    if (view == PORT_BOTTOM_VIEW_PANORAMA) {
        outLayout->hasMap = true;
        outLayout->hasHud = true;
        PopulateHeaderAndDiag(outLayout, diagCompiled);

        outLayout->mapViewport = MakeRect(70, 28, 250, 208);

        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_ICON, 7, 34, 63, 92, false, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_PREV, 4, 96, 34, 126, false, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_NEXT, 36, 96, 66, 126, false, true);
        outLayout->weaponIconRect = MakeRect(13, 34, 57, 78);
        outLayout->clockRect = MakeRect(4, 140, 66, 156);
        outLayout->cashRect = MakeRect(4, 166, 66, 181);

        outLayout->healthBar = MakeRect(256, 40, 314, 52);
        outLayout->armourBar = MakeRect(256, 58, 314, 70);
        outLayout->oxygenBar = MakeRect(256, 76, 314, 88);
        const int stars[PORT_BOTTOM_WANTED_STARS] = {266, 285, 304, 266, 285, 304};
        for (int i = 0; i < PORT_BOTTOM_WANTED_STARS; i++)
            outLayout->starCenterX[i] = stars[i];
        outLayout->starY = 100;
        outLayout->starsPerRow = 3;
        outLayout->starRowStep = 18;

        PopulateSplitFooter(outLayout, radioTunable, 192, 256, 112);
        return;
    }

    if (view == PORT_BOTTOM_VIEW_EXPANDED_MAP) {
        outLayout->hasMap = true;
        PopulateMapSidePanel(outLayout, diagCompiled, radioTunable);
        outLayout->rangeX = 15;
        outLayout->rangeY = 12;
        outLayout->rangeRightAlign = false;
        outLayout->rangeMaxWidth = 80;
        outLayout->footerRect = MakeRect(244, 106, 316, 218);
        AddButton(outLayout, PORT_BOTTOM_HIT_CLEAR_WP, 244, 162, 316, 190, false, waypointActive);
        AddButton(outLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, 244, 190, 316, 218, false, true);
        return;
    }

    if (view == PORT_BOTTOM_VIEW_TOUCH_STICKS) {
        outLayout->hasMap = true;
        outLayout->hasHud = true;
        outLayout->mapViewport = MakeRect(0, 0, PORT_TOUCH_STICK_TOP, PORT_TOUCH_STICK_TOP);
        outLayout->districtX = 128;
        outLayout->districtY = 2;
        outLayout->districtMaxWidth = diagCompiled ? 132 : 184;
        outLayout->rangeX = 128;
        outLayout->rangeY = 19;
        outLayout->rangeMaxWidth = 44;
        if (diagCompiled)
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 264, 0, PORT_BOTTOM_SCREEN_WIDTH, 28, false, true);

        PopulateWeaponSlot(outLayout, 122);
        outLayout->healthBar = MakeRect(240, 34, 312, 44);
        outLayout->armourBar = MakeRect(240, 48, 312, 58);
        outLayout->oxygenBar = MakeRect(240, 62, 312, 72);
        outLayout->clockRect = MakeRect(240, 77, 312, 92);
        outLayout->cashRect = MakeRect(128, 100, 214, 115);
        const int stars[PORT_BOTTOM_WANTED_STARS] = {228, 244, 260, 276, 292, 308};
        for (int i = 0; i < PORT_BOTTOM_WANTED_STARS; i++)
            outLayout->starCenterX[i] = stars[i];
        outLayout->starY = 100;

        // Map and radio controls fill the gap between the two stick zones.
        const int gapX0 = PORT_TOUCH_STICK_ZONE_WIDTH;
        const int gapX1 = PORT_BOTTOM_SCREEN_WIDTH - PORT_TOUCH_STICK_ZONE_WIDTH;
        outLayout->footerRect = MakeRect(gapX0, PORT_TOUCH_STICK_TOP, gapX1, PORT_BOTTOM_SCREEN_HEIGHT);
        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_OUT, gapX0, 122, 160, 150, false, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_IN, 160, 122, gapX1, 150, false, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_CENTER, gapX0, 150, gapX1, 178, false, true);
        AddButton(outLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, gapX0, 178, gapX1, 206, false, true);
        outLayout->radioRect = MakeRect(gapX0, 208, gapX1, PORT_BOTTOM_SCREEN_HEIGHT);
        outLayout->radioSingleCenterX = 160;
        outLayout->radioSingleY = 218;
        outLayout->radioLine1X = 160;
        outLayout->radioLine1Y = 210;
        outLayout->radioLine2X = 160;
        outLayout->radioLine2Y = 224;
        outLayout->radioMaxWidth = 80;
        if (radioTunable)
            AddButton(outLayout, PORT_BOTTOM_HIT_RADIO_CARD, gapX0, 208, gapX1, PORT_BOTTOM_SCREEN_HEIGHT, false, true);
        return;
    }

    if (view == PORT_BOTTOM_VIEW_IDLE || view == PORT_BOTTOM_VIEW_MENU) {
        outLayout->statusPanel = MakeRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT);
        if (diagCompiled)
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 264, 0, PORT_BOTTOM_SCREEN_WIDTH, 28, false, true);
    }
}

PortBottomHitId PortBottomHitTest(PortBottomUiView view, bool diagCompiled, bool waypointActive, bool radioTunable, int x,
                                  int y)
{
    if (view == PORT_BOTTOM_VIEW_NONE)
        return PORT_BOTTOM_HIT_NONE;

    PortBottomLayout layout;
    PortBottomGetLayout(view, diagCompiled, waypointActive, radioTunable, &layout);
    for (int i = 0; i < layout.buttonCount; i++) {
        if (layout.buttons[i].enabled && PortBottomRectContains(layout.buttons[i].rect, x, y))
            return layout.buttons[i].id;
    }
    if (layout.hasMap && PortBottomRectContains(layout.mapViewport, x, y))
        return PORT_BOTTOM_HIT_MAP_VIEWPORT;
    if (view == PORT_BOTTOM_VIEW_TOUCH_STICKS && PortTouchStickAt(x, y) != PORT_TOUCH_STICK_NONE)
        return PORT_BOTTOM_HIT_TOUCH_STICK;
    return PORT_BOTTOM_HIT_NONE;
}

bool PortBottomFindButtonRect(const PortBottomLayout &layout, PortBottomHitId id, PortBottomRect *outRect)
{
    for (int i = 0; i < layout.buttonCount; i++) {
        if (layout.buttons[i].id == id) {
            if (outRect)
                *outRect = layout.buttons[i].rect;
            return true;
        }
    }
    return false;
}

bool PortBottomComputeMapPickerClearance(const PortBottomLayout &layout, PortBottomRect *outRect)
{
    PortBottomRect wpnRect;
    PortBottomRect radRect;
    const bool hasWpn = PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, &wpnRect);
    const bool hasRad = PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_RADIO, &radRect);
    if (!hasWpn && !hasRad)
        return false;

    PortBottomRect combined = hasWpn ? wpnRect : radRect;
    if (hasWpn && hasRad) {
        if (radRect.x0 < combined.x0)
            combined.x0 = radRect.x0;
        if (radRect.y0 < combined.y0)
            combined.y0 = radRect.y0;
        if (radRect.x1 > combined.x1)
            combined.x1 = radRect.x1;
        if (radRect.y1 > combined.y1)
            combined.y1 = radRect.y1;
    }
    if (outRect)
        *outRect = combined;
    return true;
}

bool PortBottomGetAircraftCardRects(PortBottomUiView view, bool diagCompiled, PortBottomRect *outAlt,
                                    PortBottomRect *outHorizon)
{
    // Cards sit inside the map frame, clear of the controls drawn over the map.
    if (view == PORT_BOTTOM_VIEW_FULL_MAP) {
        *outAlt = MakeRect(287, diagCompiled ? 74 : 40, 309, 218);
        *outHorizon = MakeRect(218, 165, 283, 229);
    } else if (view == PORT_BOTTOM_VIEW_EXPANDED_MAP) {
        *outAlt = MakeRect(206, 40, 228, 200);
        *outHorizon = MakeRect(12, 165, 77, 228);
    } else if (view == PORT_BOTTOM_VIEW_GROVE_SPLIT) {
        *outAlt = MakeRect(152, 44, 176, 192);
        *outHorizon = MakeRect(16, 142, 78, 198);
    } else if (view == PORT_BOTTOM_VIEW_PANORAMA) {
        *outAlt = MakeRect(216, 44, 240, 192);
        *outHorizon = MakeRect(80, 142, 142, 198);
    } else if (view == PORT_BOTTOM_VIEW_TOUCH_STICKS) {
        *outAlt = MakeRect(90, 12, 112, 108);
        *outHorizon = MakeRect(8, 72, 66, 112);
    } else {
        return false;
    }
    return true;
}

void PortBottomSetLiveOrigin(PortBottomUiState &state, float worldX, float worldY)
{
    if (!state.followPlayer)
        return;
    state.mapOriginX = worldX;
    state.mapOriginY = worldY;
}

void PortBottomWorldToScreen(const PortBottomRect &viewport, float originX, float originY, float range, float sinHeading,
                             float cosHeading, float worldX, float worldY, float *outScreenX, float *outScreenY)
{
    float safeRange = PortBottomClampRange(range);
    float cx = 0.0f;
    float cy = 0.0f;
    float scale = 1.0f;
    ViewportScale(viewport, &cx, &cy, &scale);

    float dx = (worldX - originX) / safeRange;
    float dy = (worldY - originY) / safeRange;
    float rx = cosHeading * dx + sinHeading * dy;
    float ry = -sinHeading * dx + cosHeading * dy;

    if (outScreenX)
        *outScreenX = cx + scale * rx;
    if (outScreenY)
        *outScreenY = cy - scale * ry;
}

void PortBottomScreenToWorld(const PortBottomRect &viewport, float originX, float originY, float range, float sinHeading,
                             float cosHeading, float screenX, float screenY, float *outWorldX, float *outWorldY)
{
    float safeRange = PortBottomClampRange(range);
    float cx = 0.0f;
    float cy = 0.0f;
    float scale = 1.0f;
    ViewportScale(viewport, &cx, &cy, &scale);

    float rx = (screenX - cx) / scale;
    float ry = (cy - screenY) / scale;
    float dx = cosHeading * rx - sinHeading * ry;
    float dy = sinHeading * rx + cosHeading * ry;

    if (outWorldX)
        *outWorldX = PortBottomClampWorldCoord(originX + dx * safeRange);
    if (outWorldY)
        *outWorldY = PortBottomClampWorldCoord(originY + dy * safeRange);
}

void PortBottomApplyMapPan(PortBottomUiState &state, const PortBottomRect &viewport, float sinHeading, float cosHeading,
                           int deltaScreenX, int deltaScreenY)
{
    float cx = 0.0f;
    float cy = 0.0f;
    float scale = 1.0f;
    ViewportScale(viewport, &cx, &cy, &scale);
    (void)cx;
    (void)cy;

    float safeRange = PortBottomClampRange(state.mapRange);
    float drx = -(float)deltaScreenX / scale;
    float dry = (float)deltaScreenY / scale;
    float dwx = (cosHeading * drx - sinHeading * dry) * safeRange;
    float dwy = (sinHeading * drx + cosHeading * dry) * safeRange;

    // Clamp off-map live origins onto the playable map before applying manual pan deltas.
    float baseX = PortBottomClampWorldCoord(state.mapOriginX);
    float baseY = PortBottomClampWorldCoord(state.mapOriginY);
    state.mapOriginX = PortBottomClampWorldCoord(baseX + dwx);
    state.mapOriginY = PortBottomClampWorldCoord(baseY + dwy);
}

void PortBottomTouchDown(PortBottomUiState &state, int x, int y, float sinHeading, float cosHeading)
{
    (void)sinHeading;
    (void)cosHeading;
    PortBottomTouchCancel(state);
    PortBottomSanitizeOverlay(state);

    if (state.diagCompiled && PortBottomWantsDiagConsole(state)) {
        if (state.gameplayStarted && PortBottomRectContains(PortBottomDiagExitRect(), x, y)) {
            state.pointerDown = true;
            state.pressedHit = PORT_BOTTOM_HIT_DIAG_EXIT;
            state.startX = x;
            state.startY = y;
            state.lastX = x;
            state.lastY = y;
            state.touchActionCounter++;
        }
        return;
    }

    PortBottomPickerLayout picker;
    if (PortBottomBuildActivePickerLayout(state, &picker)) {
        int hitValue = -1;
        const PortBottomPickerHitKind pHit = PortBottomHitTestPicker(picker, x, y, &hitValue);
        if (pHit == PORT_BOTTOM_PICKER_HIT_TILE) {
            state.pointerDown = true;
            state.pressedHit = PORT_BOTTOM_HIT_PICKER_TILE;
            state.pressedPickerValue = hitValue;
            state.startX = x;
            state.startY = y;
            state.lastX = x;
            state.lastY = y;
            state.draggingMap = false;
            state.touchActionCounter++;
        } else if (pHit == PORT_BOTTOM_PICKER_HIT_CLOSE) {
            state.pointerDown = true;
            state.pressedHit = PORT_BOTTOM_HIT_PICKER_CLOSE;
            state.pressedPickerValue = -1;
            state.startX = x;
            state.startY = y;
            state.lastX = x;
            state.lastY = y;
            state.draggingMap = false;
            state.touchActionCounter++;
        }
        // Isolate all touch input to the active overlay so map taps never bleed through.
        return;
    }

    PortBottomUiView view = PortBottomResolveView(state);
    PortBottomHitId hit = PortBottomHitTest(view, state.diagCompiled, state.waypointActive, state.radioTunable, x, y);
    if (hit == PORT_BOTTOM_HIT_NONE)
        return;

    state.pointerDown = true;
    state.pressedHit = hit;
    if (hit == PORT_BOTTOM_HIT_TOUCH_STICK)
        state.touchStick = PortTouchStickAt(x, y);
    state.startX = x;
    state.startY = y;
    state.lastX = x;
    state.lastY = y;
    state.draggingMap = false;
    state.touchActionCounter++;
}

void PortBottomTouchMove(PortBottomUiState &state, int x, int y, float sinHeading, float cosHeading)
{
    (void)sinHeading;
    (void)cosHeading;
    PortBottomSanitizeOverlay(state);
    if (!state.pointerDown)
        return;

    if (PortBottomResolveOverlay(state) != PORT_BOTTOM_OVERLAY_NONE) {
        state.lastX = x;
        state.lastY = y;
        state.touchActionCounter++;
        return;
    }

    // A stick held still leaves the picture unchanged, so it needs no redraw.
    if (state.pressedHit == PORT_BOTTOM_HIT_TOUCH_STICK && x == state.lastX && y == state.lastY)
        return;

    if (state.pressedHit == PORT_BOTTOM_HIT_MAP_VIEWPORT) {
        bool wasDragging = state.draggingMap;
        if (!wasDragging) {
            int dx = x - state.startX;
            int dy = y - state.startY;
            if (dx * dx + dy * dy >= PORT_BOTTOM_DRAG_THRESHOLD_SQ) {
                state.draggingMap = true;
                state.followPlayer = false;
                state.rotateWithCamera = false;
            }
        }
        if (state.draggingMap) {
            PortBottomLayout layout;
            PortBottomGetLayout(PortBottomResolveView(state), state.diagCompiled, state.waypointActive,
                                state.radioTunable, &layout);
            if (layout.hasMap) {
                int refX = wasDragging ? state.lastX : state.startX;
                int refY = wasDragging ? state.lastY : state.startY;
                // Keep panning north-up once drag passes threshold.
                PortBottomApplyMapPan(state, layout.mapViewport, 0.0f, 1.0f, x - refX, y - refY);
            }
        }
    }

    state.lastX = x;
    state.lastY = y;
    state.touchActionCounter++;
}

PortBottomAction PortBottomTouchUp(PortBottomUiState &state, int x, int y)
{
    PortBottomSanitizeOverlay(state);
    if (!state.pointerDown)
        return PORT_BOTTOM_ACT_NONE;

    const PortBottomHitId hit = state.pressedHit;
    const int pressedVal = state.pressedPickerValue;
    const bool wasDrag = state.draggingMap;
    const int dx = x - state.startX;
    const int dy = y - state.startY;
    PortBottomTouchCancel(state);

    if (hit == PORT_BOTTOM_HIT_DIAG_EXIT) {
        if (state.diagCompiled && state.gameplayStarted && PortBottomWantsDiagConsole(state) &&
            PortBottomRectContains(PortBottomDiagExitRect(), x, y)) {
            state.diagActive = false;
            return PORT_BOTTOM_ACT_EXIT_DIAG;
        }
        return PORT_BOTTOM_ACT_NONE;
    }

    if (hit == PORT_BOTTOM_HIT_PICKER_TILE || hit == PORT_BOTTOM_HIT_PICKER_CLOSE) {
        PortBottomPickerLayout picker;
        if (!PortBottomBuildActivePickerLayout(state, &picker))
            return PORT_BOTTOM_ACT_NONE;
        int releasedVal = -1;
        const PortBottomPickerHitKind pHit = PortBottomHitTestPicker(picker, x, y, &releasedVal);
        if (hit == PORT_BOTTOM_HIT_PICKER_CLOSE)
            return (pHit == PORT_BOTTOM_PICKER_HIT_CLOSE) ? PORT_BOTTOM_ACT_CLOSE_PICKER : PORT_BOTTOM_ACT_NONE;
        if (pHit == PORT_BOTTOM_PICKER_HIT_TILE && releasedVal == pressedVal && releasedVal >= 0) {
            state.pendingSelectionValue = releasedVal;
            if (picker.mode == PORT_BOTTOM_OVERLAY_WEAPONS)
                return PORT_BOTTOM_ACT_SELECT_WEAPON_SLOT;
            if (picker.mode == PORT_BOTTOM_OVERLAY_RADIO)
                return PORT_BOTTOM_ACT_SELECT_RADIO_STATION;
        }
        return PORT_BOTTOM_ACT_NONE;
    }

    if (PortBottomResolveOverlay(state) != PORT_BOTTOM_OVERLAY_NONE)
        return PORT_BOTTOM_ACT_NONE;

    PortBottomUiView view = PortBottomResolveView(state);
    PortBottomHitId releasedHit =
        PortBottomHitTest(view, state.diagCompiled, state.waypointActive, state.radioTunable, x, y);

    if (hit == PORT_BOTTOM_HIT_MAP_VIEWPORT) {
        if (!wasDrag && dx * dx + dy * dy < PORT_BOTTOM_DRAG_THRESHOLD_SQ &&
            releasedHit == PORT_BOTTOM_HIT_MAP_VIEWPORT) {
            state.releaseX = x;
            state.releaseY = y;
            return PORT_BOTTOM_ACT_MAP_TAP;
        }
        return PORT_BOTTOM_ACT_NONE;
    }

    if (releasedHit == hit)
        return HitToAction(hit);

    return PORT_BOTTOM_ACT_NONE;
}

void PortBottomTouchCancel(PortBottomUiState &state)
{
    if (state.pointerDown)
        state.touchActionCounter++;
    state.pointerDown = false;
    state.pressedHit = PORT_BOTTOM_HIT_NONE;
    state.pressedPickerValue = -1;
    state.draggingMap = false;
    state.touchStick = PORT_TOUCH_STICK_NONE;
}

PortTouchStick PortBottomActiveTouchStick(const PortBottomUiState &state)
{
    if (!state.pointerDown || state.pressedHit != PORT_BOTTOM_HIT_TOUCH_STICK ||
        PortBottomResolveView(state) != PORT_BOTTOM_VIEW_TOUCH_STICKS ||
        PortBottomResolveOverlay(state) != PORT_BOTTOM_OVERLAY_NONE)
        return PORT_TOUCH_STICK_NONE;
    return state.touchStick;
}

bool PortBottomApplyStateAction(PortBottomUiState &state, PortBottomAction action)
{
    switch (action) {
    case PORT_BOTTOM_ACT_ZOOM_OUT:
        state.mapRange = PortBottomStepZoom(state.mapRange, 1);
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_ZOOM_IN:
        state.mapRange = PortBottomStepZoom(state.mapRange, -1);
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_CENTER:
        state.followPlayer = true;
        state.rotateWithCamera = true;
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_TOGGLE_FULL:
        if (state.screenMode == PORT_BOTTOM_MODE_GROVE_SPLIT || state.screenMode == PORT_BOTTOM_MODE_PANORAMA ||
            state.screenMode == PORT_BOTTOM_MODE_TOUCH_STICKS) {
            state.fullMapOverride = !state.fullMapOverride;
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_OPEN_DIAG:
        if (state.diagCompiled) {
            state.diagActive = true;
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_EXIT_DIAG:
        state.diagActive = false;
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER:
        if (PortBottomViewHasMap(PortBottomResolveView(state))) {
            state.overlayMode = PORT_BOTTOM_OVERLAY_WEAPONS;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_OPEN_RADIO_PICKER:
        if (PortBottomViewHasMap(PortBottomResolveView(state)) && state.radioTunable) {
            state.overlayMode = PORT_BOTTOM_OVERLAY_RADIO;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_CLOSE_PICKER:
        if (state.overlayMode != PORT_BOTTOM_OVERLAY_NONE) {
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pendingSelectionValue = -1;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_SELECT_WEAPON_SLOT: {
        const int slot = state.pendingSelectionValue;
        const uint16_t mask = (uint16_t)((state.carriedWeaponMask | 1u) & 0x1FFFu);
        if (PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_WEAPONS && slot >= 0 &&
            slot < PORT_BOTTOM_WEAPON_SLOT_COUNT && (mask & (uint16_t)(1u << slot)) != 0) {
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    }
    case PORT_BOTTOM_ACT_SELECT_RADIO_STATION: {
        const int station = state.pendingSelectionValue;
        if (PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_RADIO && state.radioTunable &&
            PortBottomIsValidRadioPickerStation(station, state.hasUserTracks)) {
            state.activeRadioStation = station;
            state.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
            state.pressedPickerValue = -1;
            state.touchActionCounter++;
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

int PortBottomQuantizeMapCoord(float coord, bool stereoActive)
{
    const float stepMeters = stereoActive ? 4.0f : 1.5f;
    return (int)floorf(coord / stepMeters);
}

int PortBottomQuantizeHeading(float headingRad, bool rotateWithCamera, bool stereoActive)
{
    if (!rotateWithCamera)
        return 0;
    // Quantize camera rotation to 3 degrees in stereo and 1.5 degrees in 2D.
    const float radPerStep = stereoActive ? (3.14159265f / 60.0f) : (3.14159265f / 120.0f);
    return (int)floorf(headingRad / radPerStep);
}

int PortBottomQuantizeAltitude(float meters, bool stereoActive)
{
    // Round to nearest bucket so level flight jitter stays inside one bin.
    const float stepMeters = stereoActive ? 5.0f : 2.0f;
    return (int)floorf(meters / stepMeters + 0.5f);
}

int PortBottomQuantizeAttitudeDeg(float degrees, bool stereoActive)
{
    // Round around zero so steady level wings do not flip buckets.
    const float stepDeg = stereoActive ? 6.0f : 3.0f;
    return (int)floorf(degrees / stepDeg + 0.5f);
}

int PortBottomQuantizeAirspeed(float kmh, bool stereoActive)
{
    const float clampedKmh = kmh > 0.0f ? kmh : 0.0f;
    const float stepKmh = stereoActive ? 10.0f : 5.0f;
    return (int)floorf(clampedKmh / stepKmh + 0.5f);
}

void PortBottomThrottleReset(PortBottomThrottleState &throttle)
{
    memset(&throttle, 0, sizeof(throttle));
}

void PortBottomThrottleForceDirty(PortBottomThrottleState &throttle)
{
    throttle.idleCounter = 0;
    throttle.redrawFrames = PORT_BOTTOM_DOUBLE_BUFFER_FRAMES;
}

bool PortBottomFingerprintEqual(const PortBottomRenderFingerprint &a, const PortBottomRenderFingerprint &b)
{
    return a.stereoActive == b.stereoActive && a.screenMode == b.screenMode && a.view == b.view &&
           a.bottomOutputActive == b.bottomOutputActive && a.diagCompiled == b.diagCompiled &&
           a.diagButtonActive == b.diagButtonActive && a.hasPlayerPed == b.hasPlayerPed &&
           a.inInterior == b.inInterior && a.pointerDown == b.pointerDown &&
           a.touchActionCounter == b.touchActionCounter && a.mapOriginXQ == b.mapOriginXQ &&
           a.mapOriginYQ == b.mapOriginYQ && a.headingQ == b.headingQ && a.playerHeadingQ == b.playerHeadingQ &&
           a.mapRangeMeters == b.mapRangeMeters && a.followPlayer == b.followPlayer &&
           a.rotateWithCamera == b.rotateWithCamera && a.waypointActive == b.waypointActive &&
           a.topHudMode == b.topHudMode && a.zoneNameHash == b.zoneNameHash && a.weaponType == b.weaponType &&
           a.ammoTotal == b.ammoTotal && a.ammoInClip == b.ammoInClip && a.health == b.health && a.armour == b.armour &&
           a.breathScaled == b.breathScaled && a.cash == b.cash && a.clockMinutePacked == b.clockMinutePacked &&
           a.wantedLevelPacked == b.wantedLevelPacked && a.radioStatePacked == b.radioStatePacked &&
           a.lowHealthFlash == b.lowHealthFlash && a.wantedFlash == b.wantedFlash && a.menuScreen == b.menuScreen &&
           a.menuOption == b.menuOption && a.menuItemId == b.menuItemId && a.menuMain == b.menuMain &&
           a.updateState == b.updateState && a.updateCustom == b.updateCustom && a.updateIsCia == b.updateIsCia &&
           a.updateProgress == b.updateProgress && a.updateTextHash == b.updateTextHash &&
           a.aircraftTelemetryMode == b.aircraftTelemetryMode && a.altitudeQ == b.altitudeQ &&
           a.pitchQ == b.pitchQ && a.rollQ == b.rollQ && a.airspeedQ == b.airspeedQ &&
           a.landingGearState == b.landingGearState && a.overlayMode == b.overlayMode &&
           a.carriedWeaponMask == b.carriedWeaponMask && a.activeWeaponSlot == b.activeWeaponSlot &&
           a.activeRadioStation == b.activeRadioStation && a.hasUserTracks == b.hasUserTracks &&
           a.pressedPickerValue == b.pressedPickerValue &&
           a.weaponInventoryHash == b.weaponInventoryHash && a.radioTunable == b.radioTunable &&
           a.poolHash == b.poolHash;
}

bool PortBottomShouldRender(PortBottomThrottleState &throttle, bool stereoActive,
                            const PortBottomRenderFingerprint &fp)
{
    const PortBottomUiView view = (PortBottomUiView)fp.view;
    if (!fp.bottomOutputActive || view == PORT_BOTTOM_VIEW_NONE) {
        PortBottomThrottleReset(throttle);
        return true;
    }

    // Static menu, idle, and full-screen picker overlays refresh only on state changes.
    const bool hasMap = PortBottomViewHasMap(view) && fp.overlayMode == PORT_BOTTOM_OVERLAY_NONE;
    const int idleLimit = hasMap ? (stereoActive ? PORT_BOTTOM_STEREO_IDLE_FRAMES : PORT_BOTTOM_2D_MAP_IDLE_FRAMES) : 0;
    const bool idleExpired = (idleLimit > 0) && (throttle.idleCounter >= idleLimit);

    if (!throttle.initialized || !PortBottomFingerprintEqual(throttle.lastFingerprint, fp) || idleExpired) {
        throttle.initialized = true;
        throttle.lastFingerprint = fp;
        throttle.idleCounter = 0;
        throttle.redrawFrames = PORT_BOTTOM_DOUBLE_BUFFER_FRAMES;
    }

    if (throttle.redrawFrames > 0) {
        throttle.redrawFrames--;
        throttle.idleCounter = 0;
        return true;
    }

    if (idleLimit > 0)
        throttle.idleCounter++;
    return false;
}

void PortBottomGetMapBezelMetrics(PortBottomUiView view, float *outInsetPx, float *outCornerRadiusPx)
{
    float inset = 0.0f;
    float radius = 0.0f;
    switch (view) {
    case PORT_BOTTOM_VIEW_FULL_MAP:
        inset = 6.0f;
        radius = 12.0f;
        break;
    case PORT_BOTTOM_VIEW_EXPANDED_MAP:
        inset = 6.0f;
        radius = 11.0f;
        break;
    case PORT_BOTTOM_VIEW_GROVE_SPLIT:
    case PORT_BOTTOM_VIEW_PANORAMA:
    case PORT_BOTTOM_VIEW_TOUCH_STICKS:
        inset = 5.0f;
        radius = 10.0f;
        break;
    default:
        break;
    }
    if (outInsetPx)
        *outInsetPx = inset;
    if (outCornerRadiusPx)
        *outCornerRadiusPx = radius;
}

void PortBottomSetMapFrameStyle(float insetPx, float cornerRadiusPx)
{
    g_activeMapFrameInsetPx = insetPx > 0.0f ? insetPx : 0.0f;
    g_activeMapFrameCornerRadiusPx = cornerRadiusPx > 0.0f ? cornerRadiusPx : 0.0f;
}

void PortBottomGetMapFrameStyle(float *outInsetPx, float *outCornerRadiusPx)
{
    if (outInsetPx)
        *outInsetPx = g_activeMapFrameInsetPx;
    if (outCornerRadiusPx)
        *outCornerRadiusPx = g_activeMapFrameCornerRadiusPx;
}

bool PortBottomClampToRoundedRect(float dx, float dy, float halfW, float halfH, float radius, float *outX, float *outY)
{
    if (halfW <= 0.0f || halfH <= 0.0f) {
        if (outX)
            *outX = 0.0f;
        if (outY)
            *outY = 0.0f;
        return false;
    }
    if (dx == 0.0f && dy == 0.0f) {
        if (outX)
            *outX = 0.0f;
        if (outY)
            *outY = 0.0f;
        return false;
    }

    const float maxR = halfW < halfH ? halfW : halfH;
    float r = radius;
    if (r < 0.0f)
        r = 0.0f;
    if (r > maxR)
        r = maxR;

    const float ax = fabsf(dx);
    const float ay = fabsf(dy);
    const float cx = halfW - r;
    const float cy = halfH - r;
    const float ox = ax > cx ? (ax - cx) : 0.0f;
    const float oy = ay > cy ? (ay - cy) : 0.0f;
    if (ax <= halfW && ay <= halfH && (ox * ox + oy * oy) <= r * r) {
        if (outX)
            *outX = dx;
        if (outY)
            *outY = dy;
        return false;
    }

    float tBox = 0.0f;
    if (ax > 0.0f && ay > 0.0f) {
        const float tx = halfW / ax;
        const float ty = halfH / ay;
        tBox = tx < ty ? tx : ty;
    } else if (ax > 0.0f) {
        tBox = halfW / ax;
    } else {
        tBox = halfH / ay;
    }

    float t = tBox;
    if (r > 0.0f && (tBox * ax) > cx && (tBox * ay) > cy) {
        // Solve ray-circle intersection on the active corner arc, preserving exact bearing.
        const float a = ax * ax + ay * ay;
        const float b = ax * cx + ay * cy;
        const float c = cx * cx + cy * cy - r * r;
        float disc = b * b - a * c;
        if (disc < 0.0f)
            disc = 0.0f;
        t = (b + sqrtf(disc)) / a;
    }

    if (outX)
        *outX = dx * t;
    if (outY)
        *outY = dy * t;
    return true;
}

void PortBottomSetMapOverlayClearance(int count, const PortBottomRect *rects)
{
    if (count <= 0 || !rects) {
        g_activeMapOverlayCount = 0;
        return;
    }
    if (count > PORT_BOTTOM_MAX_MAP_OVERLAYS)
        count = PORT_BOTTOM_MAX_MAP_OVERLAYS;
    for (int i = 0; i < count; i++)
        g_activeMapOverlays[i] = rects[i];
    g_activeMapOverlayCount = count;
}

void PortBottomAdjustCompassNorth(const PortBottomRect &viewport, float blipHalfSize, int overlayCount,
                                  const PortBottomRect *overlays, float *ioX, float *ioY, uint8_t *outAlpha)
{
    if (outAlpha)
        *outAlpha = 255;
    if (!ioX || !ioY)
        return;

    float pad = blipHalfSize + 4.0f;
    if (g_activeMapFrameInsetPx > 0.0f) {
        // Keep bezel-clamped north icons on the active frame instead of pulling inward.
        float insetPad = g_activeMapFrameInsetPx > blipHalfSize ? g_activeMapFrameInsetPx : blipHalfSize;
        if (insetPad < pad)
            pad = insetPad;
    }
    const float minX = (float)viewport.x0 + pad;
    const float maxX = (float)viewport.x1 - pad;
    const float minY = (float)viewport.y0 + pad;
    const float maxY = (float)viewport.y1 - pad;
    if (minX > maxX || minY > maxY)
        return;

    float x = *ioX;
    float y = *ioY;
    if (x < minX)
        x = minX;
    if (x > maxX)
        x = maxX;
    if (y < minY)
        y = minY;
    if (y > maxY)
        y = maxY;

    if (overlays && overlayCount > 0) {
        const float margin = blipHalfSize + 2.0f;
        for (int pass = 0; pass < 2; pass++) {
            bool moved = false;
            for (int i = 0; i < overlayCount; i++) {
                const PortBottomRect &r = overlays[i];
                const float ex0 = (float)r.x0 - margin;
                const float ey0 = (float)r.y0 - margin;
                const float ex1 = (float)r.x1 + margin;
                const float ey1 = (float)r.y1 + margin;
                if (x > ex0 && x < ex1 && y > ey0 && y < ey1) {
                    const int w = r.x1 - r.x0;
                    const int h = r.y1 - r.y0;
                    if (h > w) {
                        // Shift north horizontally clear of tall side strips like the altimeter.
                        const int leftDist = r.x0 - viewport.x0;
                        const int rightDist = viewport.x1 - r.x1;
                        x = (leftDist <= rightDist) ? ex1 : ex0;
                        if (x < minX)
                            x = minX;
                        if (x > maxX)
                            x = maxX;
                    } else {
                        // Shift north marker vertically away from top or bottom map overlays.
                        const int topDist = r.y0 - viewport.y0;
                        const int botDist = viewport.y1 - r.y1;
                        y = (topDist <= botDist) ? ey1 : ey0;
                        if (y < minY)
                            y = minY;
                        if (y > maxY)
                            y = maxY;
                    }
                    moved = true;
                }
            }
            if (!moved)
                break;
        }
        if (outAlpha) {
            for (int i = 0; i < overlayCount; i++) {
                const PortBottomRect &r = overlays[i];
                const float ex0 = (float)r.x0 - margin;
                const float ey0 = (float)r.y0 - margin;
                const float ex1 = (float)r.x1 + margin;
                const float ey1 = (float)r.y1 + margin;
                if (x > ex0 && x < ex1 && y > ey0 && y < ey1) {
                    *outAlpha = 180;
                    break;
                }
            }
        }
    }

    *ioX = x;
    *ioY = y;
}

void PortBottomApplyActiveNorthClearance(const PortBottomRect &viewport, float blipHalfSize, float *ioX, float *ioY,
                                         uint8_t *outAlpha)
{
    PortBottomAdjustCompassNorth(viewport, blipHalfSize, g_activeMapOverlayCount, g_activeMapOverlays, ioX, ioY,
                                 outAlpha);
}

const char *PortBottomMenuBadgeLabel(PortBottomMenuBadge badge)
{
    switch (badge) {
    case PORT_MENU_BADGE_RESTART:
        return "RESTART REQUIRED";
    case PORT_MENU_BADGE_20FPS:
        return "20 FPS ONLY";
    case PORT_MENU_BADGE_2D_ONLY:
        return "2D ONLY";
    case PORT_MENU_BADGE_CUSTOM_BUILD:
        return "CUSTOM BUILD WARNING";
    default:
        return "";
    }
}

void PortBottomDescribeMenuOption(PortBottomMenuItemId itemId, bool inMainMenu, bool customBranding,
                                  PortBottomMenuDescription *outDesc)
{
    if (!outDesc)
        return;

    static const char CUSTOM_BUILD_WARNING[] =
        "Custom-branded local build: installing a GitHub release replaces your custom banner, icon, and HOME tune with "
        "stock art. Rebuild from source to keep them.";

    memset(outDesc, 0, sizeof(*outDesc));
    outDesc->hasContent = true;
    outDesc->screenTitle = "";
    outDesc->optionTitle = "";
    outDesc->body = "";
    outDesc->warning = "";
    outDesc->badges = PORT_MENU_BADGE_NONE;

    switch (itemId) {
    case PORT_MENU_ITEM_MAIN_START_GAME:
        outDesc->screenTitle = "MAIN MENU";
        outDesc->optionTitle = "START GAME";
        outDesc->body = "Begin a new story or load a PC-compatible saved game from the SD card.";
        break;
    case PORT_MENU_ITEM_MAIN_OPTIONS:
        outDesc->screenTitle = "MAIN MENU";
        outDesc->optionTitle = "OPTIONS";
        outDesc->body = "Configure controls, audio, independent screen brightness, 3DS visual effects, language, and updates.";
        break;
    case PORT_MENU_ITEM_MAIN_QUIT:
        outDesc->screenTitle = "MAIN MENU";
        outDesc->optionTitle = "QUIT GAME";
        outDesc->body = "Save current settings and return cleanly to the Nintendo 3DS HOME Menu.";
        break;
    case PORT_MENU_ITEM_MAIN_UPDATE_AVAILABLE:
        outDesc->screenTitle = "MAIN MENU";
        outDesc->optionTitle = "UPDATE AVAILABLE";
        outDesc->body = "A newer release is on GitHub. Downloads over Wi-Fi, verifies SHA256SUMS, and updates in place.";
        if (customBranding) {
            outDesc->badges |= PORT_MENU_BADGE_CUSTOM_BUILD;
            outDesc->warning = CUSTOM_BUILD_WARNING;
        }
        break;
    case PORT_MENU_ITEM_PAUSE_RESUME:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "RESUME";
        outDesc->body = "Close the pause menu and return immediately to San Andreas.";
        break;
    case PORT_MENU_ITEM_PAUSE_GAME:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "START NEW GAME";
        outDesc->body = "Start a new game, load a saved slot, or delete existing saves on the SD card.";
        break;
    case PORT_MENU_ITEM_PAUSE_MAP:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "MAP";
        outDesc->body = "Open the full San Andreas map to pan, zoom, inspect icons, and set or clear a waypoint.";
        break;
    case PORT_MENU_ITEM_PAUSE_STATS:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "STATS";
        outDesc->body = "Browse player, money, weapon, crime, gang, achievement, and mission progress.";
        break;
    case PORT_MENU_ITEM_PAUSE_BRIEF:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "BRIEF";
        outDesc->body = "Review recent mission instructions and spoken dialogue history.";
        break;
    case PORT_MENU_ITEM_PAUSE_OPTIONS:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "OPTIONS";
        outDesc->body = "Adjust controls, audio, top and bottom screen brightness, graphics, and language settings.";
        break;
    case PORT_MENU_ITEM_PAUSE_CHEATS:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "CHEATS";
        outDesc->body = "Open the bottom-screen keyboard to enter PC cheat codes directly while paused in gameplay.";
        outDesc->warning = "Saving after activating cheats flags the save file, just like the original PC game.";
        break;
    case PORT_MENU_ITEM_PAUSE_QUIT:
        outDesc->screenTitle = "PAUSE MENU";
        outDesc->optionTitle = "QUIT GAME";
        outDesc->body = "Save settings and exit back to the Nintendo 3DS HOME Menu.";
        break;
    case PORT_MENU_ITEM_OPT_CONTROLS:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "CONTROLLER SETUP";
        outDesc->body = "View and reassign New 3DS controls, choose stick axes, and tune stick response and Gyro Aim.";
        break;
    case PORT_MENU_ITEM_OPT_AUDIO:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "AUDIO SETUP";
        outDesc->body = "Adjust radio and sound effects volume, bass boost, auto-tune, and preferred radio station.";
        break;
    case PORT_MENU_ITEM_OPT_DISPLAY:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "DISPLAY & HUD";
        outDesc->body = "Adjust top and bottom brightness, bottom screen layout, top HUD, radar, HUD mode, subtitles, map legend, and gallery photos.";
        break;
    case PORT_MENU_ITEM_OPT_GRAPHICS:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "GRAPHICS";
        outDesc->body = "Configure draw distance, 30/20 FPS limiter, Stereoscopic 3D, Top 2D Mode, FX quality, FPS counter, and Advanced Effects.";
        break;
    case PORT_MENU_ITEM_OPT_LANGUAGE:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "LANGUAGE";
        outDesc->body = "Switch menu and subtitle language using the GXT files installed on your SD card.";
        break;
    case PORT_MENU_ITEM_OPT_CHECK_UPDATES:
        outDesc->screenTitle = "OPTIONS";
        outDesc->optionTitle = "CHECK FOR UPDATES";
        outDesc->body = inMainMenu
                            ? "Fetches the latest GitHub release over Wi-Fi, verifies SHA256SUMS, and installs CIA updates."
                            : "Available from the Main Menu. Fetches GitHub releases over Wi-Fi and verifies SHA256SUMS.";
        if (customBranding) {
            outDesc->badges |= PORT_MENU_BADGE_CUSTOM_BUILD;
            outDesc->warning = CUSTOM_BUILD_WARNING;
        }
        break;
    case PORT_MENU_ITEM_DISPLAY_TOP_BRIGHTNESS:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "TOP BRIGHTNESS";
        outDesc->body = "Adjusts top-screen brightness via the hardware display gamma ramp at zero frame cost. Bottom screen is unaffected.";
        break;
    case PORT_MENU_ITEM_DISPLAY_BOTTOM_BRIGHTNESS:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "BOTTOM BRIGHTNESS";
        outDesc->body = "Independently dims the bottom screen for low-light play without changing the top screen. Saved across restarts; default is max.";
        break;
    case PORT_MENU_ITEM_DISPLAY_LEGEND:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "MAP LEGEND";
        outDesc->body = "Shows or hides the icon legend panel on the full pause-menu map.";
        break;
    case PORT_MENU_ITEM_DISPLAY_RADAR_MODE:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "RADAR MODE";
        outDesc->body = "Cycles radar display between Map and Blips, Blips Only, or Off.";
        break;
    case PORT_MENU_ITEM_DISPLAY_HUD_MODE:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "HUD MODE";
        outDesc->body = "Toggles in-game HUD overlays including health, cash, clock, wanted stars, and weapon info.";
        break;
    case PORT_MENU_ITEM_DISPLAY_SUBTITLES:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "SUBTITLES";
        outDesc->body = "Displays spoken dialogue and cutscene subtitles along the bottom of the top screen.";
        break;
    case PORT_MENU_ITEM_DISPLAY_GALLERY:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "STORE GALLERY PHOTOS";
        outDesc->body = "Saves photos snapped with the in-game Camera to /3ds/gtasa/user/Gallery as 400x240 JPEG files. Default: On.";
        break;
    case PORT_MENU_ITEM_DISPLAY_DEFAULTS:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "RESTORE DEFAULTS";
        outDesc->body = "Resets brightness, bottom screen, top HUD, radar, HUD mode, subtitles, map legend, and gallery photos to defaults.";
        break;
    case PORT_MENU_ITEM_ADV_DRAW_DISTANCE:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "DRAW DISTANCE";
        outDesc->body = "Adjusts world LOD switch distance and building detail range. Higher values extend view distance at extra CPU/GPU cost.";
        break;
    case PORT_MENU_ITEM_ADV_FRAME_LIMITER:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "FRAME LIMITER";
        outDesc->body = "Caps gameplay at 30 FPS (default) or 20 FPS. Use 20 FPS for consistent pacing with heavy effects like Stencil Shadows.";
        break;
    case PORT_MENU_ITEM_ADV_FX_QUALITY:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "VISUAL FX QUALITY";
        outDesc->body = "Controls particle density, grass foliage, and effects detail (Low to Very High). Lowering improves heavy scenes.";
        break;
    case PORT_MENU_ITEM_ADV_STEREO_3D:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "STEREOSCOPIC 3D";
        outDesc->body = "Enables dual-eye 3D output via the 3D slider. Automatically disables 2D-only effects and may pace to 20 FPS under load.";
        break;
    case PORT_MENU_ITEM_ADV_FPS_COUNTER:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "FPS COUNTER";
        outDesc->body = "Shows a live frames-per-second counter in the top-screen corner during gameplay. Default: Off.";
        break;
    case PORT_MENU_ITEM_ADV_VISUAL_EFFECTS:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "ADVANCED EFFECTS";
        outDesc->body = "Toggle individual PICA200 effects: shadows, bloom, ped lighting, world reflections, HQ textures, and GPU skinning.";
        break;
    case PORT_MENU_ITEM_GRAPHICS_DEFAULTS:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "RESTORE DEFAULTS";
        outDesc->body = "Resets draw distance, frame limiter, Stereoscopic 3D, Top 2D Mode, FX quality, FPS counter, and Advanced Effects without changing Display & HUD.";
        break;
    case PORT_MENU_ITEM_VFX_BLOOM:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "BLOOM / RADIOSITY";
        outDesc->body = "Adds soft glow and warm sunny radiosity highlights over bright scenes. Disabled in Stereoscopic 3D to avoid stereo ghosting and save frame time. Default: On.";
        outDesc->badges = PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_VFX_SHADOWS:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "SHADOWS";
        outDesc->body = "Master switch for all ground, vehicle, ped, pole, player, and stencil shadows. Turn Off to boost performance while keeping headlights and markers. Default: On.";
        break;
    case PORT_MENU_ITEM_VFX_PLAYER_SHADOW:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "PLAYER SHADOW";
        outDesc->body = "Projects a real-time soft silhouette shadow beneath CJ when Shadows is On. Disabled in Stereoscopic 3D to preserve dual-eye frame time. Default: On.";
        outDesc->badges = PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_VFX_PED_FRAG_LIGHT:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "PED FRAG LIGHTING";
        outDesc->body = "Uses per-pixel directional shading on characters for smoother lighting. Falls back to vertex lighting in Stereoscopic 3D. Default: On.";
        outDesc->badges = PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_VFX_STENCIL_SHADOWS:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "STENCIL SHADOWS";
        outDesc->body = "Casts dynamic volume shadows from nearby vehicles and buildings when Shadows is On. Heavy GPU cost; best with 20 FPS mode. Skipped automatically in Stereoscopic 3D. Default: Off.";
        outDesc->badges = PORT_MENU_BADGE_20FPS | PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_VFX_WORLD_REFLECTIONS:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "WORLD REFLECTIONS";
        outDesc->body = "Draws environment-mapped chrome and glass reflections on vehicles, buildings, and props. Disabled in Stereoscopic 3D. Default: On.";
        outDesc->badges = PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_VFX_HQ_TEXTURES:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "HQ VEHICLE / FX TEX";
        outDesc->body = "Upgrades transparent vehicle and particle textures to 32-bit RGBA8 for smoother lights and effects while keeping opaque textures compressed (~2.5 MiB extra RAM). Default: Off.";
        outDesc->badges = PORT_MENU_BADGE_RESTART;
        break;
    case PORT_MENU_ITEM_VFX_GPU_SKINNING:
        outDesc->screenTitle = "ADVANCED EFFECTS";
        outDesc->optionTitle = "GPU SKINNING";
        outDesc->body = "Runs 4-bone character mesh animation on the PICA200 vertex shader instead of Core 2 CPU in both 2D and Stereoscopic 3D. Default: On.";
        break;
    case PORT_MENU_ITEM_VFX_BOTTOM_SCREEN:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "BOTTOM SCREEN";
        outDesc->body = "Gameplay lower layout: Full Map, Grove Split (map + side HUD), Panorama (map between HUD columns), Off, or Touch Sticks: two on-screen sticks. The screen senses one touch, so hold one stick there and use the real pad or C-Stick for the other.";
        break;
    case PORT_MENU_ITEM_VFX_TOP_HUD:
        outDesc->screenTitle = "DISPLAY & HUD";
        outDesc->optionTitle = "TOP HUD";
        outDesc->body = "Controls top-screen radar and stats during play. Auto hides elements moved to the bottom screen; Full shows all; Minimal hides both.";
        break;
    case PORT_MENU_ITEM_VFX_TOP_2D_MODE:
        outDesc->screenTitle = "GRAPHICS";
        outDesc->optionTitle = "TOP 2D MODE";
        outDesc->body = "Top-screen 2D mode: 400x240, 2x AA (480x400), or 800x240 wide. Both draw 2x pixels (+887 KiB VRAM) at equal GPU cost; 800x240 is sharpest with crisp 800px text. Reverts to 400x240 in 3D.";
        outDesc->badges = PORT_MENU_BADGE_2D_ONLY;
        break;
    case PORT_MENU_ITEM_AUDIO_MUSIC_VOL:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "RADIO VOLUME";
        outDesc->body = "Adjusts in-vehicle radio station and background music volume.";
        break;
    case PORT_MENU_ITEM_AUDIO_SFX_VOL:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "SFX VOLUME";
        outDesc->body = "Adjusts sound effects, vehicle engines, weapons, ambient audio, and spoken dialogue volume.";
        break;
    case PORT_MENU_ITEM_AUDIO_RADIO_EQ:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "RADIO EQ";
        outDesc->body = "Enables bass boost equalization on in-vehicle radio stations.";
        break;
    case PORT_MENU_ITEM_AUDIO_AUTO_TUNE:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "RADIO AUTO-TUNE";
        outDesc->body = "Automatically retunes vehicle radios to your preferred station when entering a car.";
        break;
    case PORT_MENU_ITEM_AUDIO_USER_TRACKS:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "USER TRACK OPTIONS";
        outDesc->body = "Configure and scan custom OGG, MP3, or WAV music files in /3ds/gtasa/user/User Tracks/.";
        break;
    case PORT_MENU_ITEM_AUDIO_RADIO_STATION:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "RADIO STATION";
        outDesc->body = "Preview stations and pick your default radio channel using Left and Right.";
        break;
    case PORT_MENU_ITEM_AUDIO_DEFAULTS:
        outDesc->screenTitle = "AUDIO";
        outDesc->optionTitle = "RESTORE DEFAULTS";
        outDesc->body = "Resets audio volumes, bass boost, and radio auto-tune settings to defaults.";
        break;
    case PORT_MENU_ITEM_USER_PLAY_MODE:
        outDesc->screenTitle = "USER TRACK OPTIONS";
        outDesc->optionTitle = "PLAY MODE";
        outDesc->body = "Choose Radio (with DJ adverts), Random, or Sequential playback order for custom music tracks.";
        break;
    case PORT_MENU_ITEM_USER_AUTO_SCAN:
        outDesc->screenTitle = "USER TRACK OPTIONS";
        outDesc->optionTitle = "AUTOMATIC MEDIA SCAN";
        outDesc->body = "Checks /3ds/gtasa/user/User Tracks/ on startup and rescans only when tracks change. Default: On.";
        break;
    case PORT_MENU_ITEM_USER_SCAN:
        outDesc->screenTitle = "USER TRACK OPTIONS";
        outDesc->optionTitle = "SCAN USER TRACKS";
        outDesc->body = "Scans /3ds/gtasa/user/User Tracks/ now for OGG, MP3, and WAV tracks (at least 7 seconds long).";
        break;
    case PORT_MENU_ITEM_CTRL_VIEW:
        outDesc->screenTitle = "CONTROLLER SETUP";
        outDesc->optionTitle = "VIEW CONTROLS";
        outDesc->body = "Browse the active on-foot and in-vehicle bindings, including changes made in Button and Stick Mapping.";
        break;
    case PORT_MENU_ITEM_CTRL_JOYPAD:
        outDesc->screenTitle = "CONTROLLER SETUP";
        outDesc->optionTitle = "JOYPAD SETTINGS";
        outDesc->body = "Tune Circle Pad and C-Stick sensitivity, deadzone, response curve, and Gyro Aim.";
        break;
    case PORT_MENU_ITEM_CTRL_DEFAULTS:
        outDesc->screenTitle = "CONTROLLER SETUP";
        outDesc->optionTitle = "RESTORE DEFAULTS";
        outDesc->body = "Resets button and stick mapping, sensitivity, stick curve, and Gyro Aim back to defaults.";
        break;
    case PORT_MENU_ITEM_CTRL_REDEFINE_FOOT:
        outDesc->screenTitle = "VIEW CONTROLS";
        outDesc->optionTitle = "FOOT CONTROLS";
        outDesc->body = "View the active button layout for movement, combat, aiming, and camera on foot.";
        break;
    case PORT_MENU_ITEM_CTRL_REDEFINE_CAR:
        outDesc->screenTitle = "VIEW CONTROLS";
        outDesc->optionTitle = "VEHICLE CONTROLS";
        outDesc->body = "View the active button layout for driving, flying, radio, and vehicle weapons.";
        break;
    case PORT_MENU_ITEM_CTRL_REDEFINE_LIST:
        outDesc->screenTitle = "VIEW CONTROLS";
        outDesc->optionTitle = "ACTIVE LAYOUT";
        outDesc->body = "Shows the buttons and sticks that drive each action now. Change them in Button Mapping and Stick Mapping. Scroll with D-Pad or Circle Pad.";
        break;
    case PORT_MENU_ITEM_CTRL_CPAD_SENS:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "CIRCLE PAD SENSITIVITY";
        outDesc->body = "Scales Circle Pad movement and steering, or camera speed when it drives the camera, from 25% to 200% in 5% steps. Default: 100%.";
        break;
    case PORT_MENU_ITEM_CTRL_CSTICK_SENS:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "C-STICK SENSITIVITY";
        outDesc->body = "Scales C-Stick camera and aiming speed, or movement when it drives movement, from 25% to 200% in 5% steps. Default: 100%.";
        break;
    case PORT_MENU_ITEM_CTRL_CSTICK_DEADZONE:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "C-STICK DEADZONE";
        outDesc->body = "Sets the circular C-Stick center deadzone (5% to 40%) with smooth rescaling from zero to remove edge jumpiness. Default: 15%.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_CURVE:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "STICK CURVE";
        outDesc->body = "Shapes low-deflection precision for Circle Pad and C-Stick: Linear (1:1), Smooth (finer near center), or Fine (extra granular). Default: Smooth.";
        break;
    case PORT_MENU_ITEM_CTRL_GYRO_AIM:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "GYRO AIM";
        outDesc->body = "Uses the New 3DS gyroscope for fine aiming during free-aim, sniper, rocket, or camera view, and for turret vehicles in the chase camera and turret view. Sensor powers off outside gameplay. Default: Off.";
        break;
    case PORT_MENU_ITEM_CTRL_GYRO_SENS:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "GYRO SENSITIVITY";
        outDesc->body = "Adjusts gyroscope aiming responsiveness from 1 to 10, automatically scaled with sniper and camera zoom. Default: 5.";
        break;
    case PORT_MENU_ITEM_CTRL_GYRO_LOCK_BREAK:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "GYRO BREAKS LOCK";
        outDesc->body = "With Gyro Aim on, turning the console releases a locked target into free aim, like the camera stick. Sets how large the turn must be. Off keeps the lock. Default: Medium.";
        break;
    case PORT_MENU_ITEM_CTRL_GYRO_CALIBRATE:
        outDesc->screenTitle = "JOYPAD SETTINGS";
        outDesc->optionTitle = "CALIBRATE GYRO";
        outDesc->body = "Stops aim drift. Lay the console on a table, press A, and do not touch it for three seconds. Repeat if it reports movement.";
        break;
    case PORT_MENU_ITEM_CTRL_BUTTON_MAP:
        outDesc->screenTitle = "CONTROLLER SETUP";
        outDesc->optionTitle = "BUTTON MAPPING";
        outDesc->body = "Reassign buttons and Select chords one at a time. A button already in use exchanges places, so no function is left without a button.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_MAP:
        outDesc->screenTitle = "CONTROLLER SETUP";
        outDesc->optionTitle = "STICK MAPPING";
        outDesc->body = "Choose which stick or whole stick axis moves the player and which one turns the camera, with inversion per axis.";
        break;
    case PORT_MENU_ITEM_CTRL_BUTTON_ROW:
        outDesc->screenTitle = "BUTTON MAPPING";
        outDesc->optionTitle = "BUTTON MAPPING";
        outDesc->body = "Select a function and press its new button.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_PRESET:
        outDesc->screenTitle = "STICK MAPPING";
        outDesc->optionTitle = "STICK LAYOUT";
        outDesc->body = "Default moves with the Circle Pad and looks with the C-Stick. Swapped exchanges the two sticks.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_AXIS:
        outDesc->screenTitle = "STICK MAPPING";
        outDesc->optionTitle = "AXIS SOURCE";
        outDesc->body = "Picks one whole stick axis. The axis that used it takes the released one.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_INVERT:
        outDesc->screenTitle = "STICK MAPPING";
        outDesc->optionTitle = "AXIS INVERSION";
        outDesc->body = "Reverses both directions of this game axis. Gyro Aim is not affected.";
        break;
    case PORT_MENU_ITEM_CTRL_STICK_DEFAULTS:
        outDesc->screenTitle = "STICK MAPPING";
        outDesc->optionTitle = "RESTORE DEFAULTS";
        outDesc->body = "Returns stick sources and inversions to the default layout. Button mapping is kept.";
        break;
    case PORT_MENU_ITEM_GAME_NEW:
        outDesc->screenTitle = "GAME";
        outDesc->optionTitle = "NEW GAME";
        outDesc->body = "Start a brand new game from the intro. Any unsaved progress will be lost.";
        break;
    case PORT_MENU_ITEM_GAME_LOAD:
        outDesc->screenTitle = "GAME";
        outDesc->optionTitle = "LOAD GAME";
        outDesc->body = "Load a PC-compatible saved game from slots 1 to 8 in the SD card user folder.";
        break;
    case PORT_MENU_ITEM_GAME_DELETE:
        outDesc->screenTitle = "GAME";
        outDesc->optionTitle = "DELETE GAME";
        outDesc->body = "Permanently remove a saved game slot from the SD card.";
        break;
    case PORT_MENU_ITEM_GAME_SLOTS:
        outDesc->screenTitle = "";
        outDesc->optionTitle = "PC-COMPATIBLE SAVES";
        outDesc->body = "Saves use unmodified PC 1.0 format (GTASAsf1.b to GTASAsf8.b) in the SD card user folder.";
        break;
    case PORT_MENU_ITEM_SCREEN_MAP:
        outDesc->screenTitle = "SAN ANDREAS MAP";
        outDesc->optionTitle = "MAP CONTROLS";
        outDesc->body = "Use Circle Pad to pan, ZL and ZR to zoom, B to place or clear a waypoint, and A or Y to return.";
        break;
    case PORT_MENU_ITEM_SCREEN_STATS:
        outDesc->screenTitle = "STATS";
        outDesc->optionTitle = "PLAYER STATISTICS";
        outDesc->body = "Press Up or Down to choose a category and Left or Right to change scroll speed or direction.";
        break;
    case PORT_MENU_ITEM_SCREEN_BRIEF:
        outDesc->screenTitle = "BRIEF";
        outDesc->optionTitle = "MISSION LOG";
        outDesc->body = "Use Up and Down to scroll through recent mission instructions and dialogue messages.";
        break;
    case PORT_MENU_ITEM_SCREEN_LANGUAGE:
        outDesc->screenTitle = "LANGUAGE";
        outDesc->optionTitle = "TEXT LANGUAGE";
        outDesc->body = "Selects menu and subtitle language from installed GXT tables in /3ds/gtasa/text/.";
        break;
    case PORT_MENU_ITEM_SCREEN_UPDATE:
        outDesc->screenTitle = "UPDATES";
        outDesc->optionTitle = "GITHUB RELEASES UPDATER";
        outDesc->body = "Fetches official releases from GitHub over Wi-Fi, verifies SHA256SUMS, and installs CIA updates.";
        if (customBranding) {
            outDesc->badges |= PORT_MENU_BADGE_CUSTOM_BUILD;
            outDesc->warning = CUSTOM_BUILD_WARNING;
        }
        break;
    case PORT_MENU_ITEM_CONFIRM_DIALOG:
        outDesc->screenTitle = "CONFIRM";
        outDesc->optionTitle = "";
        outDesc->body = "Press A to confirm the highlighted choice or B to go back.";
        break;
    case PORT_MENU_ITEM_BACK_GENERIC:
        outDesc->screenTitle = "";
        outDesc->optionTitle = "BACK";
        outDesc->body = "Return to the previous menu.";
        break;
    default:
        outDesc->hasContent = false;
        break;
    }
}

int PortBottomWrapText(const char *text, int maxCharsPerLine, int maxLines, char *outLines, int lineStride)
{
    if (!text || !text[0] || !outLines || maxCharsPerLine <= 0 || maxLines <= 0 || lineStride <= 1)
        return 0;

    int cap = maxCharsPerLine;
    if (cap >= lineStride)
        cap = lineStride - 1;

    int lineCount = 0;
    const char *p = text;
    while (*p && lineCount < maxLines) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        if (*p == '\n') {
            p++;
            continue;
        }

        int len = 0;
        int lastSpace = -1;
        while (p[len] && p[len] != '\n' && len < cap) {
            if (p[len] == ' ')
                lastSpace = len;
            len++;
        }

        int take = len;
        const char *next = p + len;
        if (p[len] && p[len] != '\n' && p[len] != ' ') {
            if (lastSpace > 0) {
                take = lastSpace;
                next = p + lastSpace + 1;
            }
        } else if (p[len] == ' ' || p[len] == '\n') {
            next = p + len + 1;
        }

        while (take > 0 && p[take - 1] == ' ')
            take--;

        char *dst = outLines + lineCount * lineStride;
        if (take > 0)
            memcpy(dst, p, (size_t)take);
        dst[take] = '\0';
        lineCount++;
        p = next;
    }
    return lineCount;
}
