#include "bottom_ui_state_3ds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool RectsOverlap(const PortBottomRect &a, const PortBottomRect &b)
{
    return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0;
}

bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

void CheckLayoutValidity(PortBottomUiView view, bool diagCompiled)
{
    PortBottomLayout layout;
    PortBottomGetLayout(view, diagCompiled, &layout);
    CHECK(layout.view == view);

    bool sawDiag = false;
    for (int i = 0; i < layout.buttonCount; i++) {
        const PortBottomRect &r = layout.buttons[i].rect;
        CHECK(r.x0 >= 0 && r.x1 <= PORT_BOTTOM_SCREEN_WIDTH && r.x0 < r.x1);
        CHECK(r.y0 >= 0 && r.y1 <= PORT_BOTTOM_SCREEN_HEIGHT && r.y0 < r.y1);
        if (layout.buttons[i].id == PORT_BOTTOM_HIT_DIAG)
            sawDiag = true;
        if (layout.hasMap)
            CHECK(!RectsOverlap(r, layout.mapViewport));
        for (int j = i + 1; j < layout.buttonCount; j++)
            CHECK(!RectsOverlap(r, layout.buttons[j].rect));
    }
    if (!diagCompiled)
        CHECK(!sawDiag);
    if (layout.hasMap) {
        CHECK(layout.mapViewport.x0 >= 0 && layout.mapViewport.x1 <= PORT_BOTTOM_SCREEN_WIDTH);
        CHECK(layout.mapViewport.y0 >= 0 && layout.mapViewport.y1 <= PORT_BOTTOM_SCREEN_HEIGHT);
        CHECK(!RectsOverlap(layout.mapViewport, layout.mapHeader));
    }
    if (view == PORT_BOTTOM_VIEW_SPLIT) {
        CHECK(!RectsOverlap(layout.leftCard, layout.rightCard));
        CHECK(!RectsOverlap(layout.weaponCard, layout.barsBlock));
        CHECK(!RectsOverlap(layout.barsBlock, layout.clockCashBlock));
        CHECK(!RectsOverlap(layout.clockCashBlock, layout.wantedBlock));
        CHECK(!RectsOverlap(layout.wantedBlock, layout.radioCard));
    }
}

void CheckLayouts()
{
    CheckLayoutValidity(PORT_BOTTOM_VIEW_SPLIT, true);
    CheckLayoutValidity(PORT_BOTTOM_VIEW_SPLIT, false);
    CheckLayoutValidity(PORT_BOTTOM_VIEW_FULL_MAP, true);
    CheckLayoutValidity(PORT_BOTTOM_VIEW_FULL_MAP, false);
    CheckLayoutValidity(PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE, true);
    CheckLayoutValidity(PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE, false);
}

void CheckModesAndOwnership()
{
    PortBottomUiState devState;
    PortBottomStateInit(devState, true);
    CHECK(PortBottomWantsDiagConsole(devState));
    CHECK(!PortBottomWantsGpuOutput(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_NONE);

    devState.gameplayStarted = true;
    devState.inGameplayScene = true;
    CHECK(!PortBottomWantsDiagConsole(devState));
    CHECK(PortBottomWantsGpuOutput(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_SPLIT);
    CHECK(PortBottomIsMapHudSplitActive(devState));

    devState.inGameplayScene = false;
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE);
    CHECK(!PortBottomIsMapHudSplitActive(devState));

    devState.inGameplayScene = true;
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_MAP_ONLY);
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_FULL_MAP);
    CHECK(!PortBottomIsMapHudSplitActive(devState));

    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_OFF);
    CHECK(!PortBottomWantsGpuOutput(devState));
    CHECK(!PortBottomWantsDiagConsole(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_NONE);

    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_MAP_HUD);
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_SPLIT);
    CHECK(PortBottomApplyStateAction(devState, PORT_BOTTOM_ACT_OPEN_DIAG));
    CHECK(PortBottomWantsDiagConsole(devState));
    CHECK(!PortBottomWantsGpuOutput(devState));

    PortBottomUiState prodState;
    PortBottomStateInit(prodState, false);
    CHECK(!PortBottomWantsDiagConsole(prodState));
    prodState.gameplayStarted = true;
    CHECK(PortBottomWantsGpuOutput(prodState));
    CHECK(PortBottomResolveView(prodState) == PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE);
    CHECK(!PortBottomApplyStateAction(prodState, PORT_BOTTOM_ACT_OPEN_DIAG));
    CHECK(!PortBottomWantsDiagConsole(prodState));
}

void CheckZoomAndCoordinates()
{
    CHECK(Near(PortBottomClampRange(50.0f), PORT_BOTTOM_MAP_MIN_RANGE, 0.001f));
    CHECK(Near(PortBottomClampRange(2500.0f), PORT_BOTTOM_MAP_MAX_RANGE, 0.001f));

    float z = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 120.0f, 0.001f));
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 120.0f, 0.001f));
    z = PortBottomStepZoom(z, 1);
    CHECK(Near(z, 180.0f, 0.001f));
    for (int i = 0; i < 10; i++)
        z = PortBottomStepZoom(z, 1);
    CHECK(Near(z, 900.0f, 0.001f));

    PortBottomLayout layout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_SPLIT, true, &layout);
    const PortBottomRect &vp = layout.mapViewport;

    const float originX = 1250.0f;
    const float originY = -840.0f;
    const float range = 260.0f;
    const float heading = 0.65f;
    const float s = sinf(heading);
    const float c = cosf(heading);
    const float wx = 1320.0f;
    const float wy = -790.0f;
    float sx = 0.0f;
    float sy = 0.0f;
    float rwx = 0.0f;
    float rwy = 0.0f;
    PortBottomWorldToScreen(vp, originX, originY, range, s, c, wx, wy, &sx, &sy);
    PortBottomScreenToWorld(vp, originX, originY, range, s, c, sx, sy, &rwx, &rwy);
    CHECK(Near(rwx, wx, 0.1f));
    CHECK(Near(rwy, wy, 0.1f));

    // North-up check: moving east increases screen X, moving north decreases screen Y.
    float sxOrigin = 0.0f, syOrigin = 0.0f;
    float sxNorthEast = 0.0f, syNorthEast = 0.0f;
    PortBottomWorldToScreen(vp, 0.0f, 0.0f, 200.0f, 0.0f, 1.0f, 0.0f, 0.0f, &sxOrigin, &syOrigin);
    PortBottomWorldToScreen(vp, 0.0f, 0.0f, 200.0f, 0.0f, 1.0f, 100.0f, 100.0f, &sxNorthEast, &syNorthEast);
    CHECK(sxNorthEast > sxOrigin);
    CHECK(syNorthEast < syOrigin);
}

void CheckTouchInteraction()
{
    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    state.mapOriginX = 500.0f;
    state.mapOriginY = -500.0f;

    PortBottomLayout layout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_SPLIT, true, &layout);
    int vpMidX = (layout.mapViewport.x0 + layout.mapViewport.x1) / 2;
    int vpMidY = (layout.mapViewport.y0 + layout.mapViewport.y1) / 2;

    // Small jitter < 5 px on release counts as tap and preserves follow mode.
    PortBottomTouchDown(state, vpMidX, vpMidY, 0.0f, 1.0f);
    PortBottomTouchMove(state, vpMidX + 2, vpMidY + 2, 0.0f, 1.0f);
    CHECK(!state.draggingMap);
    CHECK(state.followPlayer);
    CHECK(PortBottomTouchUp(state, vpMidX + 2, vpMidY + 2) == PORT_BOTTOM_ACT_MAP_TAP);
    CHECK(state.releaseX == vpMidX + 2 && state.releaseY == vpMidY + 2);
    CHECK(state.followPlayer);
    CHECK(state.rotateWithCamera);

    // Dragging >= 5 px pans north-up, disconnects followPlayer, and suppresses tap even if moved back.
    float beforeX = state.mapOriginX;
    float beforeY = state.mapOriginY;
    PortBottomTouchDown(state, vpMidX, vpMidY, 0.5f, 0.866f);
    PortBottomTouchMove(state, vpMidX + 20, vpMidY + 10, 0.5f, 0.866f);
    CHECK(state.draggingMap);
    CHECK(!state.followPlayer);
    CHECK(!state.rotateWithCamera);
    CHECK(state.mapOriginX < beforeX);
    CHECK(state.mapOriginY > beforeY);
    PortBottomTouchMove(state, vpMidX, vpMidY, 0.5f, 0.866f);
    CHECK(PortBottomTouchUp(state, vpMidX, vpMidY) == PORT_BOTTOM_ACT_NONE);

    // Recenter button restores followPlayer and camera rotation.
    PortBottomRect ctrRect;
    CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_CENTER, &ctrRect));
    int ctrX = (ctrRect.x0 + ctrRect.x1) / 2;
    int ctrY = (ctrRect.y0 + ctrRect.y1) / 2;
    PortBottomTouchDown(state, ctrX, ctrY, 0.0f, 1.0f);
    PortBottomAction ctrAct = PortBottomTouchUp(state, ctrX, ctrY);
    CHECK(ctrAct == PORT_BOTTOM_ACT_CENTER);
    CHECK(PortBottomApplyStateAction(state, ctrAct));
    CHECK(state.followPlayer);
    CHECK(state.rotateWithCamera);

    // Releasing off a button cancels its action.
    PortBottomRect wpnRect;
    CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_NEXT, &wpnRect));
    PortBottomTouchDown(state, wpnRect.x0 + 4, wpnRect.y0 + 4, 0.0f, 1.0f);
    PortBottomTouchMove(state, 10, 10, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, 10, 10) == PORT_BOTTOM_ACT_NONE);

    // Dragging beyond world bounds clamps cleanly along all edges.
    state.mapOriginX = 2990.0f;
    state.mapOriginY = -2990.0f;
    PortBottomApplyMapPan(state, layout.mapViewport, 0.0f, 1.0f, -500, -500);
    CHECK(Near(state.mapOriginX, PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));
    CHECK(Near(state.mapOriginY, -PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));
    state.mapOriginX = -2990.0f;
    state.mapOriginY = 2990.0f;
    PortBottomApplyMapPan(state, layout.mapViewport, 0.0f, 1.0f, 500, 500);
    CHECK(Near(state.mapOriginX, -PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));
    CHECK(Near(state.mapOriginY, PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));

    // Diag open and top-right exit strip roundtrip.
    PortBottomRect diagRect;
    CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_DIAG, &diagRect));
    PortBottomTouchDown(state, (diagRect.x0 + diagRect.x1) / 2, (diagRect.y0 + diagRect.y1) / 2, 0.0f, 1.0f);
    PortBottomAction openDiag = PortBottomTouchUp(state, (diagRect.x0 + diagRect.x1) / 2, (diagRect.y0 + diagRect.y1) / 2);
    CHECK(openDiag == PORT_BOTTOM_ACT_OPEN_DIAG);
    CHECK(PortBottomApplyStateAction(state, openDiag));
    CHECK(state.diagActive);
    CHECK(PortBottomWantsDiagConsole(state));

    PortBottomRect exitStrip = PortBottomDiagExitRect();
    CHECK(exitStrip.x0 == 256 && exitStrip.y1 == 24);
    PortBottomTouchDown(state, exitStrip.x0 + 8, exitStrip.y0 + 8, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, exitStrip.x0 + 8, exitStrip.y0 + 8) == PORT_BOTTOM_ACT_EXIT_DIAG);
    CHECK(!state.diagActive);
    CHECK(PortBottomWantsGpuOutput(state));
}

void CheckStereoThrottle()
{
    PortBottomStereoThrottleState throttle;
    PortBottomStereoThrottleReset(throttle);

    PortBottomStereoFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.view = PORT_BOTTOM_VIEW_SPLIT;
    fp.bottomOutputActive = true;
    fp.hasPlayerPed = true;
    fp.mapRangeMeters = 180;
    fp.health = 100;

    // First entry into stereo draws two consecutive frames to populate both backbuffers.
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    // Subsequent identical frames skip up to PORT_BOTTOM_STEREO_IDLE_FRAMES before refreshing.
    for (int i = 0; i < PORT_BOTTOM_STEREO_IDLE_FRAMES; i++)
        CHECK(!PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(!PortBottomStereoShouldRender(throttle, true, fp));

    // State changes (ammo, health, origin 4m, heading 3 deg, touch) trigger two redraws immediately.
    fp.ammoTotal = 30;
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(!PortBottomStereoShouldRender(throttle, true, fp));

    fp.heading3Deg += 1;
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(!PortBottomStereoShouldRender(throttle, true, fp));

    // Full-map view is also throttled and re-latches on view switches.
    fp.view = PORT_BOTTOM_VIEW_FULL_MAP;
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(!PortBottomStereoShouldRender(throttle, true, fp));

    // Mono mode resets throttle and always renders every frame.
    CHECK(PortBottomStereoShouldRender(throttle, false, fp));
    CHECK(PortBottomStereoShouldRender(throttle, false, fp));
    CHECK(!throttle.initialized);
    // Re-entering stereo renders two consecutive frames cleanly.
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(PortBottomStereoShouldRender(throttle, true, fp));
    CHECK(!PortBottomStereoShouldRender(throttle, true, fp));

    // Quantization checks for 4m origin and 3 deg heading steps.
    CHECK(PortBottomQuantizeMapCoord4m(3.9f) == 0);
    CHECK(PortBottomQuantizeMapCoord4m(4.1f) == 1);
    CHECK(PortBottomQuantizeHeading3Deg(0.05f, true) == 0);
    CHECK(PortBottomQuantizeHeading3Deg(0.06f, true) == 1);
    CHECK(PortBottomQuantizeHeading3Deg(1.5f, false) == 0);
}

}  // namespace

int main()
{
    CheckLayouts();
    CheckModesAndOwnership();
    CheckZoomAndCoordinates();
    CheckTouchInteraction();
    CheckStereoThrottle();
    printf(failures ? "FAIL %d\n" : "PASS bottom_ui_3ds\n", failures);
    return failures ? 1 : 0;
}
