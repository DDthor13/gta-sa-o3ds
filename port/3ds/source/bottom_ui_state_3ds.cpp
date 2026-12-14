#include "bottom_ui_state_3ds.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

namespace {

const float ZOOM_PRESETS[] = {120.0f, 180.0f, 260.0f, 380.0f, 560.0f, 900.0f};
const int ZOOM_PRESET_COUNT = (int)(sizeof(ZOOM_PRESETS) / sizeof(ZOOM_PRESETS[0]));

PortBottomRect MakeRect(int x0, int y0, int x1, int y1)
{
    PortBottomRect r;
    r.x0 = x0;
    r.y0 = y0;
    r.x1 = x1;
    r.y1 = y1;
    return r;
}

void AddButton(PortBottomLayout *layout, PortBottomHitId id, int x0, int y0, int x1, int y1)
{
    if (!layout || layout->buttonCount >= PORT_BOTTOM_MAX_BUTTONS)
        return;
    PortBottomButton &btn = layout->buttons[layout->buttonCount++];
    btn.id = id;
    btn.rect = MakeRect(x0, y0, x1, y1);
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
    case PORT_BOTTOM_HIT_WEAPON_ICON:
        return PORT_BOTTOM_ACT_WEAPON_NEXT;
    case PORT_BOTTOM_HIT_RADIO_CARD:
        return PORT_BOTTOM_ACT_RADIO_NEXT;
    case PORT_BOTTOM_HIT_TOP_HUD_TOGGLE:
        return PORT_BOTTOM_ACT_TOGGLE_TOP_HUD;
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

}  // namespace

void PortBottomStateInit(PortBottomUiState &state, bool diagCompiled)
{
    memset(&state, 0, sizeof(state));
    state.screenMode = PORT_BOTTOM_MODE_MAP_HUD;
    state.topHudMode = PORT_TOP_HUD_AUTO;
    state.gameplayStarted = false;
    state.inGameplayScene = false;
    state.diagCompiled = diagCompiled;
    state.diagActive = false;
    state.fullMapOverride = false;
    state.mapRange = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    state.mapOriginX = 0.0f;
    state.mapOriginY = 0.0f;
    state.followPlayer = true;
    state.rotateWithCamera = true;
    state.pointerDown = false;
    state.pressedHit = PORT_BOTTOM_HIT_NONE;
    state.touchActionCounter = 0;
}

int PortBottomClampScreenMode(int mode)
{
    if (mode < PORT_BOTTOM_MODE_MAP_HUD || mode > PORT_BOTTOM_MODE_OFF)
        return PORT_BOTTOM_MODE_MAP_HUD;
    return mode;
}

int PortBottomClampTopHudMode(int mode)
{
    return mode == PORT_TOP_HUD_ALWAYS ? PORT_TOP_HUD_ALWAYS : PORT_TOP_HUD_AUTO;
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
        state.fullMapOverride = (cleanMode == PORT_BOTTOM_MODE_MAP_ONLY);
    }
}

void PortBottomStateSetTopHudMode(PortBottomUiState &state, int mode)
{
    state.topHudMode = PortBottomClampTopHudMode(mode);
}

PortBottomUiView PortBottomResolveView(const PortBottomUiState &state)
{
    if (state.screenMode == PORT_BOTTOM_MODE_OFF || state.diagActive)
        return PORT_BOTTOM_VIEW_NONE;
    if (state.diagCompiled && !state.gameplayStarted)
        return PORT_BOTTOM_VIEW_NONE;
    if (!state.gameplayStarted)
        return PORT_BOTTOM_VIEW_NONE;
    if (!state.inGameplayScene)
        return PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE;
    if (state.fullMapOverride)
        return PORT_BOTTOM_VIEW_FULL_MAP;
    return PORT_BOTTOM_VIEW_SPLIT;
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
    return PortBottomResolveView(state) == PORT_BOTTOM_VIEW_SPLIT;
}

PortBottomRect PortBottomDiagExitRect()
{
    return MakeRect(256, 0, PORT_BOTTOM_SCREEN_WIDTH, 24);
}

bool PortBottomRectContains(const PortBottomRect &rect, int x, int y)
{
    return x >= rect.x0 && x < rect.x1 && y >= rect.y0 && y < rect.y1;
}

void PortBottomGetLayout(PortBottomUiView view, bool diagCompiled, PortBottomLayout *outLayout)
{
    if (!outLayout)
        return;
    memset(outLayout, 0, sizeof(*outLayout));
    outLayout->view = view;

    if (view == PORT_BOTTOM_VIEW_SPLIT) {
        outLayout->hasMap = true;
        outLayout->leftCard = MakeRect(4, 4, 180, 236);
        outLayout->rightCard = MakeRect(186, 4, 316, 236);
        outLayout->mapHeader = MakeRect(6, 6, 178, 24);
        outLayout->mapViewport = MakeRect(6, 26, 178, 210);
        outLayout->weaponCard = MakeRect(190, 6, 312, 58);
        outLayout->barsBlock = MakeRect(190, 62, 312, 114);
        outLayout->clockCashBlock = MakeRect(190, 118, 312, 144);
        outLayout->wantedBlock = MakeRect(190, 148, 312, 168);
        outLayout->radioCard = MakeRect(190, 172, 312, 206);

        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_OUT, 6, 212, 42, 234);
        AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_IN, 46, 212, 82, 234);
        AddButton(outLayout, PORT_BOTTOM_HIT_CENTER, 86, 212, 130, 234);
        AddButton(outLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, 134, 212, 178, 234);

        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_PREV, 190, 8, 216, 56);
        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_ICON, 218, 8, 284, 56);
        AddButton(outLayout, PORT_BOTTOM_HIT_WEAPON_NEXT, 286, 8, 312, 56);
        AddButton(outLayout, PORT_BOTTOM_HIT_RADIO_CARD, 190, 172, 312, 206);

        if (diagCompiled) {
            AddButton(outLayout, PORT_BOTTOM_HIT_TOP_HUD_TOGGLE, 190, 212, 266, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 270, 212, 312, 234);
        } else {
            AddButton(outLayout, PORT_BOTTOM_HIT_TOP_HUD_TOGGLE, 190, 212, 312, 234);
        }
        return;
    }

    if (view == PORT_BOTTOM_VIEW_FULL_MAP) {
        outLayout->hasMap = true;
        outLayout->leftCard = MakeRect(4, 4, 316, 210);
        outLayout->mapViewport = MakeRect(4, 4, 316, 210);
        if (diagCompiled) {
            AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_OUT, 4, 212, 42, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_IN, 46, 212, 84, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_CLEAR_WP, 88, 212, 150, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_CENTER, 154, 212, 204, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, 208, 212, 264, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 268, 212, 316, 234);
        } else {
            AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_OUT, 4, 212, 50, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_ZOOM_IN, 54, 212, 100, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_CLEAR_WP, 104, 212, 174, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_CENTER, 178, 212, 240, 234);
            AddButton(outLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, 244, 212, 316, 234);
        }
        return;
    }

    if (view == PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE) {
        outLayout->statusPanel = MakeRect(16, 28, 304, 204);
        if (diagCompiled)
            AddButton(outLayout, PORT_BOTTOM_HIT_DIAG, 256, 212, 316, 234);
    }
}

PortBottomHitId PortBottomHitTest(PortBottomUiView view, bool diagCompiled, int x, int y)
{
    if (view == PORT_BOTTOM_VIEW_NONE)
        return PORT_BOTTOM_HIT_NONE;

    PortBottomLayout layout;
    PortBottomGetLayout(view, diagCompiled, &layout);
    for (int i = 0; i < layout.buttonCount; i++) {
        if (PortBottomRectContains(layout.buttons[i].rect, x, y))
            return layout.buttons[i].id;
    }
    if (layout.hasMap && PortBottomRectContains(layout.mapViewport, x, y))
        return PORT_BOTTOM_HIT_MAP_VIEWPORT;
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

    state.mapOriginX = PortBottomClampWorldCoord(state.mapOriginX + dwx);
    state.mapOriginY = PortBottomClampWorldCoord(state.mapOriginY + dwy);
}

void PortBottomTouchDown(PortBottomUiState &state, int x, int y, float sinHeading, float cosHeading)
{
    (void)sinHeading;
    (void)cosHeading;
    PortBottomTouchCancel(state);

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

    PortBottomUiView view = PortBottomResolveView(state);
    PortBottomHitId hit = PortBottomHitTest(view, state.diagCompiled, x, y);
    if (hit == PORT_BOTTOM_HIT_NONE)
        return;

    state.pointerDown = true;
    state.pressedHit = hit;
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
    if (!state.pointerDown)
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
            PortBottomGetLayout(PortBottomResolveView(state), state.diagCompiled, &layout);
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
    if (!state.pointerDown)
        return PORT_BOTTOM_ACT_NONE;

    PortBottomHitId hit = state.pressedHit;
    bool wasDrag = state.draggingMap;
    int dx = x - state.startX;
    int dy = y - state.startY;
    PortBottomTouchCancel(state);

    if (hit == PORT_BOTTOM_HIT_DIAG_EXIT) {
        if (state.diagCompiled && state.gameplayStarted && PortBottomWantsDiagConsole(state) &&
            PortBottomRectContains(PortBottomDiagExitRect(), x, y)) {
            state.diagActive = false;
            return PORT_BOTTOM_ACT_EXIT_DIAG;
        }
        return PORT_BOTTOM_ACT_NONE;
    }

    PortBottomUiView view = PortBottomResolveView(state);
    PortBottomHitId releasedHit = PortBottomHitTest(view, state.diagCompiled, x, y);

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

    // Treat dragging between icon and its surrounding card identically as weapon tap if both map to same weapon area.
    return PORT_BOTTOM_ACT_NONE;
}

void PortBottomTouchCancel(PortBottomUiState &state)
{
    if (state.pointerDown)
        state.touchActionCounter++;
    state.pointerDown = false;
    state.pressedHit = PORT_BOTTOM_HIT_NONE;
    state.draggingMap = false;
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
        state.fullMapOverride = !state.fullMapOverride;
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_TOGGLE_TOP_HUD:
        state.topHudMode = state.topHudMode == PORT_TOP_HUD_AUTO ? PORT_TOP_HUD_ALWAYS : PORT_TOP_HUD_AUTO;
        state.touchActionCounter++;
        return true;
    case PORT_BOTTOM_ACT_OPEN_DIAG:
        if (state.diagCompiled) {
            state.diagActive = true;
            state.touchActionCounter++;
            return true;
        }
        return false;
    case PORT_BOTTOM_ACT_EXIT_DIAG:
        state.diagActive = false;
        state.touchActionCounter++;
        return true;
    default:
        return false;
    }
}

int PortBottomQuantizeMapCoord4m(float coord)
{
    return (int)floorf(coord / 4.0f);
}

int PortBottomQuantizeHeading3Deg(float headingRad, bool rotateWithCamera)
{
    if (!rotateWithCamera)
        return 0;
    const float radPer3Deg = 3.14159265f / 60.0f;
    return (int)floorf(headingRad / radPer3Deg);
}

void PortBottomStereoThrottleReset(PortBottomStereoThrottleState &throttle)
{
    memset(&throttle, 0, sizeof(throttle));
}

bool PortBottomStereoFingerprintEqual(const PortBottomStereoFingerprint &a, const PortBottomStereoFingerprint &b)
{
    return a.view == b.view && a.bottomOutputActive == b.bottomOutputActive && a.hasPlayerPed == b.hasPlayerPed &&
           a.pointerDown == b.pointerDown && a.touchActionCounter == b.touchActionCounter &&
           a.mapOriginX4m == b.mapOriginX4m && a.mapOriginY4m == b.mapOriginY4m && a.heading3Deg == b.heading3Deg &&
           a.mapRangeMeters == b.mapRangeMeters && a.followPlayer == b.followPlayer &&
           a.rotateWithCamera == b.rotateWithCamera && a.waypointActive == b.waypointActive &&
           a.topHudMode == b.topHudMode && a.weaponType == b.weaponType && a.ammoTotal == b.ammoTotal &&
           a.ammoInClip == b.ammoInClip && a.health == b.health && a.armour == b.armour &&
           a.breathScaled == b.breathScaled && a.cash == b.cash && a.clockMinutePacked == b.clockMinutePacked &&
           a.wantedLevelPacked == b.wantedLevelPacked && a.radioStatePacked == b.radioStatePacked &&
           a.lowHealthFlash == b.lowHealthFlash && a.wantedFlash == b.wantedFlash;
}

bool PortBottomStereoShouldRender(PortBottomStereoThrottleState &throttle, bool stereoActive,
                                  const PortBottomStereoFingerprint &fp)
{
    if (!stereoActive || !fp.bottomOutputActive ||
        (fp.view != PORT_BOTTOM_VIEW_SPLIT && fp.view != PORT_BOTTOM_VIEW_FULL_MAP)) {
        PortBottomStereoThrottleReset(throttle);
        return true;
    }

    if (!throttle.initialized || !PortBottomStereoFingerprintEqual(throttle.lastFingerprint, fp) ||
        throttle.idleCounter >= PORT_BOTTOM_STEREO_IDLE_FRAMES) {
        throttle.initialized = true;
        throttle.lastFingerprint = fp;
        throttle.idleCounter = 0;
        throttle.redrawFrames = PORT_BOTTOM_STEREO_DOUBLE_BUFFER_FRAMES;
    }

    if (throttle.redrawFrames > 0) {
        throttle.redrawFrames--;
        throttle.idleCounter = 0;
        return true;
    }

    throttle.idleCounter++;
    return false;
}
