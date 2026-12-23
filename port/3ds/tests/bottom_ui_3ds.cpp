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

bool RectContainsRect(const PortBottomRect &outer, const PortBottomRect &inner)
{
    return inner.x0 >= outer.x0 && inner.x1 <= outer.x1 && inner.y0 >= outer.y0 && inner.y1 <= outer.y1;
}

bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

bool RectEquals(const PortBottomRect &r, int x0, int y0, int x1, int y1)
{
    return r.x0 == x0 && r.y0 == y0 && r.x1 == x1 && r.y1 == y1;
}

struct ExpectedTarget {
    PortBottomHitId id;
    int x0, y0, x1, y1;
    bool present;
};

// Every button has its exact rectangle, and every other pixel is a map tap.
void CheckFullMapTargets(const PortBottomLayout &layout, bool diagCompiled, bool waypointActive, bool radioTunable)
{
    const int pillY0 = diagCompiled ? 42 : 10;
    const ExpectedTarget targets[] = {
        {PORT_BOTTOM_HIT_ZOOM_OUT, 11, 201, 43, 229, true},
        {PORT_BOTTOM_HIT_ZOOM_IN, 43, 201, 75, 229, true},
        {PORT_BOTTOM_HIT_CENTER, 75, 201, 151, 229, true},
        {PORT_BOTTOM_HIT_CLEAR_WP, 151, 201, 215, 229, waypointActive},
        {PORT_BOTTOM_HIT_DIAG, 257, 10, 309, 38, diagCompiled},
        {PORT_BOTTOM_HIT_QUICK_RADIO, 234, pillY0, 270, pillY0 + 28, radioTunable},
        {PORT_BOTTOM_HIT_QUICK_WEAPONS, 274, pillY0, 310, pillY0 + 28, true},
    };
    const int targetCount = (int)(sizeof(targets) / sizeof(targets[0]));
    int present = 0;
    for (int i = 0; i < targetCount; i++) {
        const ExpectedTarget &t = targets[i];
        PortBottomRect rect;
        const bool found = PortBottomFindButtonRect(layout, t.id, &rect);
        CHECK(found == t.present);
        if (found)
            CHECK(RectEquals(rect, t.x0, t.y0, t.x1, t.y1));
        present += t.present ? 1 : 0;
    }
    CHECK(layout.buttonCount == present);

    int wrongPixels = 0;
    for (int y = 0; y < PORT_BOTTOM_SCREEN_HEIGHT; y++) {
        for (int x = 0; x < PORT_BOTTOM_SCREEN_WIDTH; x++) {
            PortBottomHitId expected = PORT_BOTTOM_HIT_MAP_VIEWPORT;
            for (int i = 0; i < targetCount; i++) {
                const ExpectedTarget &t = targets[i];
                if (t.present && x >= t.x0 && x < t.x1 && y >= t.y0 && y < t.y1)
                    expected = t.id;
            }
            if (PortBottomHitTest(layout.view, diagCompiled, waypointActive, radioTunable, x, y) != expected)
                wrongPixels++;
        }
    }
    CHECK(wrongPixels == 0);
}

void CheckLayoutValidity(PortBottomUiView view, bool diagCompiled, bool waypointActive, bool radioTunable)
{
    PortBottomLayout layout;
    PortBottomGetLayout(view, diagCompiled, waypointActive, radioTunable, &layout);
    CHECK(layout.view == view);

    bool sawDiag = false;
    bool sawClear = false;
    bool sawRadio = false;
    for (int i = 0; i < layout.buttonCount; i++) {
        const PortBottomButton &btn = layout.buttons[i];
        const PortBottomRect &r = btn.rect;
        CHECK(r.x0 >= 0 && r.x1 <= PORT_BOTTOM_SCREEN_WIDTH && r.x0 < r.x1);
        CHECK(r.y0 >= 0 && r.y1 <= PORT_BOTTOM_SCREEN_HEIGHT && r.y0 < r.y1);
        CHECK(r.x1 - r.x0 >= 28);
        CHECK(r.y1 - r.y0 >= 28);

        if (btn.id == PORT_BOTTOM_HIT_DIAG)
            sawDiag = true;
        if (btn.id == PORT_BOTTOM_HIT_CLEAR_WP)
            sawClear = true;
        if (btn.id == PORT_BOTTOM_HIT_RADIO_CARD)
            sawRadio = true;

        if (layout.hasMap && !btn.overlayOnMap)
            CHECK(!RectsOverlap(r, layout.mapViewport));

        for (int j = i + 1; j < layout.buttonCount; j++)
            CHECK(!RectsOverlap(r, layout.buttons[j].rect));
    }

    CHECK(sawDiag == diagCompiled);
    PortBottomRect altCard;
    PortBottomRect horizonCard;
    if (layout.hasMap) {
        CHECK(layout.mapViewport.x0 >= 0 && layout.mapViewport.x1 <= PORT_BOTTOM_SCREEN_WIDTH);
        CHECK(layout.mapViewport.y0 >= 0 && layout.mapViewport.y1 <= PORT_BOTTOM_SCREEN_HEIGHT);
        if (layout.hasHeader)
            CHECK(!RectsOverlap(layout.mapViewport, layout.headerRect));
        if (layout.hasFooter)
            CHECK(!RectsOverlap(layout.mapViewport, layout.footerRect));
        const PortBottomRect &map = layout.mapViewport;
        // Every layout but the full-screen map shows the same distance in each direction.
        if (view != PORT_BOTTOM_VIEW_FULL_MAP)
            CHECK(map.x1 - map.x0 == map.y1 - map.y0);
        CHECK(map.x1 - map.x0 >= 120);

        CHECK(PortBottomGetAircraftCardRects(view, diagCompiled, &altCard, &horizonCard));
        CHECK(RectContainsRect(map, altCard));
        CHECK(RectContainsRect(map, horizonCard));
        CHECK(!RectsOverlap(altCard, horizonCard));
        // The player arrow at the map centre stays visible beside both cards.
        PortBottomRect arrow;
        arrow.x0 = (map.x0 + map.x1) / 2 - 6;
        arrow.y0 = (map.y0 + map.y1) / 2 - 6;
        arrow.x1 = arrow.x0 + 12;
        arrow.y1 = arrow.y0 + 12;
        CHECK(!RectsOverlap(arrow, altCard));
        CHECK(!RectsOverlap(arrow, horizonCard));
    }

    if (view == PORT_BOTTOM_VIEW_FULL_MAP) {
        CHECK(RectEquals(layout.mapViewport, 0, 0, 320, 240));
        CHECK(layout.districtX == 15 && layout.districtY == 11);
        CHECK(layout.rangeX == 15 && layout.rangeY == 32 && !layout.rangeRightAlign && layout.rangeMaxWidth == 80);
        const int expectedRight = radioTunable ? 230 : (diagCompiled ? 253 : 270);
        CHECK(layout.districtMaxWidth == expectedRight - layout.districtX - 8);
        CHECK(sawClear == waypointActive);
        CHECK(RectEquals(layout.footerRect, 11, 201, waypointActive ? 215 : 151, 229));
        CheckFullMapTargets(layout, diagCompiled, waypointActive, radioTunable);

        // Aircraft cards stay clear of every control and of the widest district label.
        CHECK(PortBottomGetAircraftCardRects(view, diagCompiled, &altCard, &horizonCard));
        PortBottomRect scrim;
        scrim.x0 = 11;
        scrim.y0 = 10;
        scrim.x1 = expectedRight;
        scrim.y1 = layout.rangeY + 14;
        CHECK(!RectsOverlap(scrim, altCard) && !RectsOverlap(scrim, horizonCard));
        for (int i = 0; i < layout.buttonCount; i++) {
            const PortBottomRect &r = layout.buttons[i].rect;
            CHECK(!RectsOverlap(r, scrim));
            CHECK(!RectsOverlap(r, altCard) && !RectsOverlap(r, horizonCard));
        }
    }

    if (view == PORT_BOTTOM_VIEW_EXPANDED_MAP) {
        CHECK(layout.mapViewport.x0 == 0 && layout.mapViewport.y0 == 0 && layout.mapViewport.x1 == 240 &&
              layout.mapViewport.y1 == 240);
        CHECK(sawClear);
        PortBottomHitId hitClearArea =
            PortBottomHitTest(view, diagCompiled, waypointActive, radioTunable, 280, 176);
        CHECK(hitClearArea == (waypointActive ? PORT_BOTTOM_HIT_CLEAR_WP : PORT_BOTTOM_HIT_NONE));
    }

    if (PortBottomViewHasHud(view)) {
        if (view == PORT_BOTTOM_VIEW_TOUCH_STICKS) {
            CHECK(!RectsOverlap(layout.mapViewport, layout.radioRect));
            CHECK(layout.mapViewport.y1 <= PORT_TOUCH_STICK_TOP);
            // Every control stays clear of the two stick zones.
            for (int i = 0; i < layout.buttonCount; i++) {
                const PortBottomRect &r = layout.buttons[i].rect;
                CHECK(PortTouchStickAt(r.x0, r.y0) == PORT_TOUCH_STICK_NONE);
                CHECK(PortTouchStickAt(r.x1 - 1, r.y1 - 1) == PORT_TOUCH_STICK_NONE);
            }
        } else {
            CHECK(layout.districtMaxWidth == (diagCompiled ? 196 : 252));
            CHECK(layout.districtX + layout.districtMaxWidth < layout.rangeX - layout.rangeMaxWidth);
        }
        CHECK(layout.radioLine1X == layout.radioSingleCenterX);
        CHECK(layout.radioLine2X == layout.radioSingleCenterX);
        CHECK(sawRadio == radioTunable);
        PortBottomHitId hitRadio = PortBottomHitTest(view, diagCompiled, waypointActive, radioTunable,
                                                     (layout.radioRect.x0 + layout.radioRect.x1) / 2, 224);
        CHECK(hitRadio == (radioTunable ? PORT_BOTTOM_HIT_RADIO_CARD : PORT_BOTTOM_HIT_NONE));

        PortBottomRect weaponIconHit;
        CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_ICON, &weaponIconHit));
        CHECK(RectContainsRect(weaponIconHit, layout.weaponIconRect));
        CHECK(layout.weaponIconRect.x1 - layout.weaponIconRect.x0 == 44);
        CHECK(layout.weaponIconRect.y1 - layout.weaponIconRect.y0 == 44);

        CHECK(!RectsOverlap(layout.mapViewport, layout.healthBar));
        CHECK(!RectsOverlap(layout.mapViewport, layout.armourBar));
        CHECK(!RectsOverlap(layout.mapViewport, layout.oxygenBar));
        CHECK(!RectsOverlap(layout.mapViewport, layout.clockRect));
        CHECK(!RectsOverlap(layout.mapViewport, layout.cashRect));
        CHECK(!RectsOverlap(layout.healthBar, layout.armourBar));
        CHECK(!RectsOverlap(layout.armourBar, layout.oxygenBar));
        CHECK(!RectsOverlap(layout.healthBar, layout.clockRect));
        CHECK(!RectsOverlap(layout.clockRect, layout.cashRect));
        CHECK(!RectsOverlap(weaponIconHit, layout.healthBar));
        CHECK(!RectsOverlap(layout.radioRect, layout.mapViewport));
        for (int s = 0; s < PORT_BOTTOM_WANTED_STARS; s++) {
            CHECK(layout.starCenterX[s] > 0 && layout.starCenterX[s] < PORT_BOTTOM_SCREEN_WIDTH);
            if (s % layout.starsPerRow > 0)
                CHECK(layout.starCenterX[s] > layout.starCenterX[s - 1]);
            else if (s > 0)
                CHECK(layout.starCenterX[s] == layout.starCenterX[0] && layout.starRowStep >= 14);
        }
    }
}

void CheckLayouts()
{
    const PortBottomUiView views[] = {
        PORT_BOTTOM_VIEW_FULL_MAP,
        PORT_BOTTOM_VIEW_GROVE_SPLIT,
        PORT_BOTTOM_VIEW_PANORAMA,
        PORT_BOTTOM_VIEW_EXPANDED_MAP,
        PORT_BOTTOM_VIEW_TOUCH_STICKS,
        PORT_BOTTOM_VIEW_IDLE,
        PORT_BOTTOM_VIEW_MENU,
    };
    for (int v = 0; v < (int)(sizeof(views) / sizeof(views[0])); v++) {
        for (int d = 0; d < 2; d++) {
            for (int wp = 0; wp < 2; wp++) {
                for (int rad = 0; rad < 2; rad++)
                    CheckLayoutValidity(views[v], d != 0, wp != 0, rad != 0);
            }
        }
    }
}

void CheckModesAndTopHudCoupling()
{
    CHECK(PortBottomClampScreenMode(-1) == PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(PortBottomClampScreenMode(PORT_BOTTOM_MODE_TOUCH_STICKS) == PORT_BOTTOM_MODE_TOUCH_STICKS);
    CHECK(PortBottomClampScreenMode(PORT_BOTTOM_MODE_COUNT) == PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(PortBottomClampTopHudMode(-1) == PORT_TOP_HUD_AUTO);
    CHECK(PortBottomClampTopHudMode(3) == PORT_TOP_HUD_AUTO);

    PortBottomUiState devState;
    PortBottomStateInit(devState, true);
    CHECK(devState.screenMode == PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(devState.topHudMode == PORT_TOP_HUD_AUTO);
    CHECK(PortBottomWantsDiagConsole(devState));
    CHECK(!PortBottomWantsGpuOutput(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_NONE);
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    devState.gameplayStarted = true;
    devState.inGameplayScene = true;
    CHECK(!PortBottomWantsDiagConsole(devState));
    CHECK(PortBottomWantsGpuOutput(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_FULL_MAP);
    CHECK(!PortBottomIsMapHudSplitActive(devState));
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    // Idle gameplay (cutscene/loading) never hides top radar or top stats regardless of topHudMode.
    devState.inGameplayScene = false;
    devState.inMenu = false;
    for (int th = 0; th <= 2; th++) {
        PortBottomStateSetTopHudMode(devState, th);
        CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_IDLE);
        CHECK(!PortBottomShouldHideTopRadar(devState));
        CHECK(!PortBottomShouldHideTopStats(devState));
    }

    // Main or pause menu resolves to PORT_BOTTOM_VIEW_MENU even when gameplay BottomScreen is OFF.
    devState.inMenu = true;
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_OFF);
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_MENU);
    CHECK(PortBottomWantsGpuOutput(devState));
    CHECK(!PortBottomWantsDiagConsole(devState));
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));
    devState.inMenu = false;
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_NONE);
    CHECK(!PortBottomWantsGpuOutput(devState));
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_FULL_MAP);

    devState.inGameplayScene = true;
    PortBottomStateSetTopHudMode(devState, PORT_TOP_HUD_AUTO);

    // Mode 1: Grove Split hides both in split view, keeps top stats in expanded full-map view.
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_GROVE_SPLIT);
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_GROVE_SPLIT);
    CHECK(PortBottomIsMapHudSplitActive(devState));
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(PortBottomShouldHideTopStats(devState));

    CHECK(PortBottomApplyStateAction(devState, PORT_BOTTOM_ACT_TOGGLE_FULL));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_EXPANDED_MAP);
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    // Mode 2: Panorama behaves identically with AUTO and resets expanded view on mode change.
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_PANORAMA);
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_PANORAMA);
    CHECK(PortBottomIsMapHudSplitActive(devState));
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(PortBottomShouldHideTopStats(devState));

    CHECK(PortBottomApplyStateAction(devState, PORT_BOTTOM_ACT_TOGGLE_FULL));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_EXPANDED_MAP);
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    // TOP HUD == FULL never hides top radar or top stats across active modes.
    PortBottomStateSetTopHudMode(devState, PORT_TOP_HUD_FULL);
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_GROVE_SPLIT);
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    // TOP HUD == MINIMAL hides both top radar and top stats whenever bottom map is active.
    PortBottomStateSetTopHudMode(devState, PORT_TOP_HUD_MINIMAL);
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(PortBottomShouldHideTopStats(devState));
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(PortBottomShouldHideTopRadar(devState));
    CHECK(PortBottomShouldHideTopStats(devState));

    // BottomScreen == OFF never hides top radar or top stats even in MINIMAL mode.
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_OFF);
    CHECK(!PortBottomWantsGpuOutput(devState));
    CHECK(!PortBottomWantsDiagConsole(devState));
    CHECK(PortBottomResolveView(devState) == PORT_BOTTOM_VIEW_NONE);
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    // Active diagnostics console restores top elements.
    PortBottomStateSetScreenMode(devState, PORT_BOTTOM_MODE_GROVE_SPLIT);
    CHECK(PortBottomApplyStateAction(devState, PORT_BOTTOM_ACT_OPEN_DIAG));
    CHECK(PortBottomWantsDiagConsole(devState));
    CHECK(!PortBottomWantsGpuOutput(devState));
    CHECK(!PortBottomShouldHideTopRadar(devState));
    CHECK(!PortBottomShouldHideTopStats(devState));

    PortBottomUiState prodState;
    PortBottomStateInit(prodState, false);
    CHECK(!PortBottomWantsDiagConsole(prodState));
    prodState.gameplayStarted = true;
    CHECK(PortBottomWantsGpuOutput(prodState));
    CHECK(PortBottomResolveView(prodState) == PORT_BOTTOM_VIEW_IDLE);
    prodState.inMenu = true;
    CHECK(PortBottomResolveView(prodState) == PORT_BOTTOM_VIEW_MENU);
    prodState.inMenu = false;
    CHECK(!PortBottomApplyStateAction(prodState, PORT_BOTTOM_ACT_OPEN_DIAG));
    CHECK(!PortBottomWantsDiagConsole(prodState));
}

void CheckZoomAndCoordinates()
{
    CHECK(Near(PortBottomClampRange(50.0f), PORT_BOTTOM_MAP_MIN_RANGE, 0.001f));
    CHECK(Near(PortBottomClampRange(2500.0f), PORT_BOTTOM_MAP_MAX_RANGE, 0.001f));

    CHECK(Near(PORT_BOTTOM_MAP_DEFAULT_RANGE, 380.0f, 0.001f));
    PortBottomUiState fresh;
    PortBottomStateInit(fresh, false);
    CHECK(Near(fresh.mapRange, 380.0f, 0.001f));
    float z = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    CHECK(Near(PortBottomStepZoom(z, 1), 560.0f, 0.001f));
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 260.0f, 0.001f));
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 180.0f, 0.001f));
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 120.0f, 0.001f));
    z = PortBottomStepZoom(z, -1);
    CHECK(Near(z, 120.0f, 0.001f));
    z = PortBottomStepZoom(z, 1);
    CHECK(Near(z, 180.0f, 0.001f));
    for (int i = 0; i < 10; i++)
        z = PortBottomStepZoom(z, 1);
    CHECK(Near(z, 900.0f, 0.001f));

    const PortBottomUiView mapViews[] = {
        PORT_BOTTOM_VIEW_FULL_MAP,
        PORT_BOTTOM_VIEW_GROVE_SPLIT,
        PORT_BOTTOM_VIEW_PANORAMA,
        PORT_BOTTOM_VIEW_EXPANDED_MAP,
        PORT_BOTTOM_VIEW_TOUCH_STICKS,
    };
    for (int v = 0; v < (int)(sizeof(mapViews) / sizeof(mapViews[0])); v++) {
        PortBottomLayout layout;
        PortBottomGetLayout(mapViews[v], true, true, true, &layout);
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

        // Verify 1:1 isotropic world aspect scaling for every viewport aspect ratio.
        float sxOrigin = 0.0f, syOrigin = 0.0f;
        float sxStep = 0.0f, syStep = 0.0f;
        PortBottomWorldToScreen(vp, 0.0f, 0.0f, 200.0f, 0.0f, 1.0f, 0.0f, 0.0f, &sxOrigin, &syOrigin);
        PortBottomWorldToScreen(vp, 0.0f, 0.0f, 200.0f, 0.0f, 1.0f, 100.0f, 100.0f, &sxStep, &syStep);
        CHECK(sxStep > sxOrigin);
        CHECK(syStep < syOrigin);
        CHECK(Near(fabsf(sxStep - sxOrigin), fabsf(syStep - syOrigin), 0.001f));
    }

    // The full-screen map spans twice its range across the width, less in height.
    PortBottomLayout full;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_FULL_MAP, false, false, false, &full);
    float west = 0.0f, east = 0.0f, south = 0.0f, north = 0.0f;
    PortBottomScreenToWorld(full.mapViewport, 0.0f, 0.0f, PORT_BOTTOM_MAP_DEFAULT_RANGE, 0.0f, 1.0f, 0.0f, 240.0f,
                            &west, &south);
    PortBottomScreenToWorld(full.mapViewport, 0.0f, 0.0f, PORT_BOTTOM_MAP_DEFAULT_RANGE, 0.0f, 1.0f, 320.0f, 0.0f,
                            &east, &north);
    CHECK(Near(east - west, 760.0f, 0.01f));
    CHECK(Near(north - south, 570.0f, 0.01f));
}

void CheckTouchInteraction()
{
    CHECK(PORT_BOTTOM_WAYPOINT_HIT_RADIUS_SQ >= 256);

    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_GROVE_SPLIT);
    state.radioTunable = true;
    state.mapOriginX = 500.0f;
    state.mapOriginY = -500.0f;

    PortBottomLayout layout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_GROVE_SPLIT, true, false, true, &layout);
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

    // Tapping MAP expands to temporary full-map view while preserving zoom, pan, and follow flags.
    PortBottomRect mapBtn;
    CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, &mapBtn));
    PortBottomTouchDown(state, (mapBtn.x0 + mapBtn.x1) / 2, (mapBtn.y0 + mapBtn.y1) / 2, 0.0f, 1.0f);
    PortBottomAction toFull =
        PortBottomTouchUp(state, (mapBtn.x0 + mapBtn.x1) / 2, (mapBtn.y0 + mapBtn.y1) / 2);
    CHECK(toFull == PORT_BOTTOM_ACT_TOGGLE_FULL);
    CHECK(PortBottomApplyStateAction(state, toFull));
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_EXPANDED_MAP);
    CHECK(!state.followPlayer);

    // Tapping SPLIT returns to Grove Split preserving zoom, pan, and follow state.
    PortBottomLayout expandedLayout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_EXPANDED_MAP, true, true, true, &expandedLayout);
    PortBottomRect splitBtn;
    CHECK(PortBottomFindButtonRect(expandedLayout, PORT_BOTTOM_HIT_FULL_TOGGLE, &splitBtn));
    PortBottomTouchDown(state, (splitBtn.x0 + splitBtn.x1) / 2, (splitBtn.y0 + splitBtn.y1) / 2, 0.0f, 1.0f);
    PortBottomAction backSplit =
        PortBottomTouchUp(state, (splitBtn.x0 + splitBtn.x1) / 2, (splitBtn.y0 + splitBtn.y1) / 2);
    CHECK(backSplit == PORT_BOTTOM_ACT_TOGGLE_FULL);
    CHECK(PortBottomApplyStateAction(state, backSplit));
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_GROVE_SPLIT);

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

    // Mode 0 FULL MAP never toggles into expanded override.
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_TOGGLE_FULL));
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_FULL_MAP);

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

    // Diag open and top-right exit button roundtrip.
    PortBottomLayout fullLayout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_FULL_MAP, true, false, false, &fullLayout);
    PortBottomRect diagRect;
    CHECK(PortBottomFindButtonRect(fullLayout, PORT_BOTTOM_HIT_DIAG, &diagRect));
    PortBottomTouchDown(state, (diagRect.x0 + diagRect.x1) / 2, (diagRect.y0 + diagRect.y1) / 2, 0.0f, 1.0f);
    PortBottomAction openDiag =
        PortBottomTouchUp(state, (diagRect.x0 + diagRect.x1) / 2, (diagRect.y0 + diagRect.y1) / 2);
    CHECK(openDiag == PORT_BOTTOM_ACT_OPEN_DIAG);
    CHECK(PortBottomApplyStateAction(state, openDiag));
    CHECK(state.diagActive);
    CHECK(PortBottomWantsDiagConsole(state));

    PortBottomRect exitRect = PortBottomDiagExitRect();
    CHECK(exitRect.x0 == 256 && exitRect.y0 == 0 && exitRect.x1 == 320 && exitRect.y1 == 32);
    CHECK(exitRect.x1 - exitRect.x0 >= 28 && exitRect.y1 - exitRect.y0 >= 28);
    PortBottomTouchDown(state, exitRect.x0 + 8, exitRect.y0 + 8, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, exitRect.x0 + 8, exitRect.y0 + 8) == PORT_BOTTOM_ACT_EXIT_DIAG);
    CHECK(!state.diagActive);
    CHECK(PortBottomWantsGpuOutput(state));
}

void CheckTouchSticks()
{
    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_TOUCH_STICKS);
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_TOUCH_STICKS);
    CHECK(PortBottomIsMapHudSplitActive(state));
    CHECK(PortBottomShouldHideTopRadar(state));
    CHECK(PortBottomShouldHideTopStats(state));
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);

    // A stick keeps its touch across the other zone, and release centres it.
    PortBottomTouchDown(state, 60, 180, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_LEFT);
    PortBottomTouchMove(state, 260, 100, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_LEFT);
    CHECK(state.lastX == 260 && state.lastY == 100);
    CHECK(state.followPlayer && !state.draggingMap);
    CHECK(PortBottomTouchUp(state, 260, 100) == PORT_BOTTOM_ACT_NONE);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);

    // Holding still requests no redraw, and moving requests one.
    PortBottomTouchDown(state, 260, 180, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_RIGHT);
    const uint32_t counter = state.touchActionCounter;
    PortBottomTouchMove(state, 260, 180, 0.0f, 1.0f);
    CHECK(state.touchActionCounter == counter);
    PortBottomTouchMove(state, 270, 180, 0.0f, 1.0f);
    CHECK(state.touchActionCounter == counter + 1);

    // Leaving gameplay stops a held stick without waiting for the release.
    state.inMenu = true;
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);
    state.inMenu = false;
    PortBottomTouchCancel(state);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);

    // Only stick touches steer: the map still taps and the middle column still acts.
    PortBottomTouchDown(state, 60, 60, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);
    CHECK(PortBottomTouchUp(state, 60, 60) == PORT_BOTTOM_ACT_MAP_TAP);
    PortBottomTouchDown(state, 160, 192, 0.0f, 1.0f);
    const PortBottomAction toggle = PortBottomTouchUp(state, 160, 192);
    CHECK(toggle == PORT_BOTTOM_ACT_TOGGLE_FULL);
    CHECK(PortBottomApplyStateAction(state, toggle));
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_EXPANDED_MAP);
    PortBottomTouchDown(state, 60, 180, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);
    PortBottomTouchCancel(state);
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_TOGGLE_FULL));
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_TOUCH_STICKS);

    // Other layouts never read a touch as a stick.
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_GROVE_SPLIT);
    PortBottomTouchDown(state, 60, 180, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(state) == PORT_TOUCH_STICK_NONE);
}

void CheckOffMapLiveOrigin()
{
    PortBottomUiState state;
    PortBottomStateInit(state, false);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);
    state.mapRange = 900.0f;

    // Live follow mode keeps off-map coordinates unclamped so ocean targets remain navigable.
    PortBottomSetLiveOrigin(state, 4500.0f, 6000.0f);
    CHECK(Near(state.mapOriginX, 4500.0f, 0.001f));
    CHECK(Near(state.mapOriginY, 6000.0f, 0.001f));
    CHECK(PortBottomQuantizeMapCoord(state.mapOriginX, true) == 1125);
    CHECK(PortBottomQuantizeMapCoord(state.mapOriginY, true) == 1500);
    CHECK(PortBottomQuantizeMapCoord(state.mapOriginX, false) == 3000);
    CHECK(PortBottomQuantizeMapCoord(state.mapOriginY, false) == 4000);

    PortBottomLayout layout;
    PortBottomGetLayout(PORT_BOTTOM_VIEW_FULL_MAP, false, false, false, &layout);
    const PortBottomRect &vp = layout.mapViewport;
    const float cx = 160.0f;
    const float cy = 120.0f;
    const float scale = 160.0f;

    // North-up projection places a northeast off-map target at the exact screen offset.
    float sx = 0.0f;
    float sy = 0.0f;
    const float expectedOffset = scale * (500.0f / 900.0f);
    PortBottomWorldToScreen(vp, state.mapOriginX, state.mapOriginY, state.mapRange, 0.0f, 1.0f, 5000.0f, 6500.0f, &sx,
                            &sy);
    CHECK(Near(sx, cx + expectedOffset, 0.01f));
    CHECK(Near(sy, cy - expectedOffset, 0.01f));

    // Camera-rotated northeast flight places the target straight ahead before passing and behind afterward.
    const float neHeading = -3.14159265f * 0.25f;
    const float sinNe = sinf(neHeading);
    const float cosNe = cosf(neHeading);
    const float expectedAhead = scale * (500.0f * sqrtf(2.0f) / 900.0f);
    PortBottomWorldToScreen(vp, state.mapOriginX, state.mapOriginY, state.mapRange, sinNe, cosNe, 5000.0f, 6500.0f,
                            &sx, &sy);
    CHECK(Near(sx, cx, 0.01f));
    CHECK(Near(sy, cy - expectedAhead, 0.01f));

    PortBottomSetLiveOrigin(state, 5500.0f, 7000.0f);
    CHECK(Near(state.mapOriginX, 5500.0f, 0.001f));
    CHECK(Near(state.mapOriginY, 7000.0f, 0.001f));
    PortBottomWorldToScreen(vp, state.mapOriginX, state.mapOriginY, state.mapRange, sinNe, cosNe, 5000.0f, 6500.0f,
                            &sx, &sy);
    CHECK(Near(sx, cx, 0.01f));
    CHECK(Near(sy, cy + expectedAhead, 0.01f));

    // Negative off-map origins also remain unclamped while followPlayer is enabled.
    PortBottomSetLiveOrigin(state, -4500.0f, -6000.0f);
    CHECK(Near(state.mapOriginX, -4500.0f, 0.001f));
    CHECK(Near(state.mapOriginY, -6000.0f, 0.001f));

    // Starting a manual drag pan from an off-map origin clamps cleanly onto the playable map.
    PortBottomSetLiveOrigin(state, 4500.0f, 6000.0f);
    PortBottomTouchDown(state, 160, 120, sinNe, cosNe);
    PortBottomTouchMove(state, 180, 100, sinNe, cosNe);
    CHECK(state.draggingMap);
    CHECK(!state.followPlayer);
    CHECK(state.mapOriginX < PORT_BOTTOM_WORLD_HALF_SIZE && state.mapOriginX > 2500.0f);
    CHECK(state.mapOriginY < PORT_BOTTOM_WORLD_HALF_SIZE && state.mapOriginY > 2500.0f);
    CHECK(PortBottomTouchUp(state, 180, 100) == PORT_BOTTOM_ACT_NONE);

    // Live origin updates do not override a manually panned map until recentered.
    float pannedX = state.mapOriginX;
    float pannedY = state.mapOriginY;
    PortBottomSetLiveOrigin(state, 4500.0f, 6000.0f);
    CHECK(Near(state.mapOriginX, pannedX, 0.001f));
    CHECK(Near(state.mapOriginY, pannedY, 0.001f));

    // Dragging outward from an off-map origin clamps cleanly at the world boundary.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_CENTER));
    PortBottomSetLiveOrigin(state, 4500.0f, 6000.0f);
    CHECK(Near(state.mapOriginX, 4500.0f, 0.001f));
    CHECK(Near(state.mapOriginY, 6000.0f, 0.001f));
    PortBottomApplyMapPan(state, vp, 0.0f, 1.0f, -50, 50);
    CHECK(Near(state.mapOriginX, PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));
    CHECK(Near(state.mapOriginY, PORT_BOTTOM_WORLD_HALF_SIZE, 0.001f));
}

void CheckCompassNorthClearance()
{
    PortBottomRect vp;
    vp.x0 = 0;
    vp.y0 = 0;
    vp.x1 = 320;
    vp.y1 = 240;

    PortBottomRect overlays[4];
    overlays[0].x0 = 4;
    overlays[0].y0 = 4;
    overlays[0].x1 = 120;
    overlays[0].y1 = 41;
    overlays[1].x0 = 4;
    overlays[1].y0 = 208;
    overlays[1].x1 = 144;
    overlays[1].y1 = 236;
    overlays[2].x0 = 264;
    overlays[2].y0 = 4;
    overlays[2].x1 = 316;
    overlays[2].y1 = 32;
    overlays[3].x0 = 248;
    overlays[3].y0 = 213;
    overlays[3].x1 = 314;
    overlays[3].y1 = 231;

    // Clear top-center north stays near the inset perimeter without nudging.
    float x = 160.0f;
    float y = 8.0f;
    uint8_t alpha = 0;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 160.0f, 0.01f));
    CHECK(Near(y, 10.0f, 0.01f));
    CHECK(alpha == 255);

    // Top-left north colliding with zone scrim shifts cleanly below the scrim.
    x = 60.0f;
    y = 8.0f;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 60.0f, 0.01f));
    CHECK(y >= 49.0f - 0.01f);
    CHECK(alpha == 255);

    // Top-right north colliding with DIAG button shifts cleanly below DIAG.
    x = 290.0f;
    y = 8.0f;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 290.0f, 0.01f));
    CHECK(y >= 40.0f - 0.01f);
    CHECK(alpha == 255);

    // Bottom-left north colliding with floating pill shifts cleanly above pill.
    x = 80.0f;
    y = 232.0f;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 80.0f, 0.01f));
    CHECK(y <= 200.0f + 0.01f);
    CHECK(alpha == 255);

    // Bottom-right north colliding with interior badge shifts cleanly above badge.
    x = 280.0f;
    y = 230.0f;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 280.0f, 0.01f));
    CHECK(y <= 205.0f + 0.01f);
    CHECK(alpha == 255);

    // Active overlay registration roundtrip applies and clears cleanly.
    PortBottomSetMapOverlayClearance(2, overlays);
    x = 50.0f;
    y = 8.0f;
    PortBottomApplyActiveNorthClearance(vp, 6.0f, &x, &y, &alpha);
    CHECK(y >= 49.0f - 0.01f);
    PortBottomSetMapOverlayClearance(0, NULL);
    x = 50.0f;
    y = 8.0f;
    PortBottomApplyActiveNorthClearance(vp, 6.0f, &x, &y, &alpha);
    CHECK(Near(y, 10.0f, 0.01f));

    // Active bezel frame style keeps uncollided north on the inset bezel rather than pulling inward.
    PortBottomSetMapFrameStyle(6.0f, 12.0f);
    x = 160.0f;
    y = 6.0f;
    PortBottomAdjustCompassNorth(vp, 6.0f, 4, overlays, &x, &y, &alpha);
    CHECK(Near(x, 160.0f, 0.01f));
    CHECK(Near(y, 6.0f, 0.01f));
    CHECK(alpha == 255);

    // Six simultaneous overlays including horizon card and right-edge altimeter clear north cleanly.
    CHECK(PORT_BOTTOM_MAX_MAP_OVERLAYS == 6);
    PortBottomRect sixOverlays[6];
    sixOverlays[0] = overlays[0];
    sixOverlays[1] = overlays[1];
    sixOverlays[2] = overlays[2];
    sixOverlays[3] = overlays[3];
    // Horizon card at bottom-right and tall altimeter on right edge.
    sixOverlays[4].x0 = 218;
    sixOverlays[4].y0 = 165;
    sixOverlays[4].x1 = 283;
    sixOverlays[4].y1 = 229;
    sixOverlays[5].x0 = 287;
    sixOverlays[5].y0 = 40;
    sixOverlays[5].x1 = 309;
    sixOverlays[5].y1 = 218;

    PortBottomSetMapOverlayClearance(6, sixOverlays);
    // Right-edge north hitting tall altimeter shifts horizontally left, preserving bearing height.
    x = 314.0f;
    y = 110.0f;
    PortBottomApplyActiveNorthClearance(vp, 6.0f, &x, &y, &alpha);
    CHECK(x <= 279.0f + 0.01f);
    CHECK(Near(y, 110.0f, 0.01f));
    CHECK(alpha == 255);

    // Bottom-right north hitting horizon card shifts cleanly above it.
    x = 250.0f;
    y = 234.0f;
    PortBottomApplyActiveNorthClearance(vp, 6.0f, &x, &y, &alpha);
    CHECK(Near(x, 250.0f, 0.01f));
    CHECK(y <= 157.0f + 0.01f);
    CHECK(alpha == 255);

    // North near the seam between horizon card and altimeter clears both overlays.
    x = 287.0f;
    y = 200.0f;
    PortBottomApplyActiveNorthClearance(vp, 6.0f, &x, &y, &alpha);
    CHECK(x <= 279.0f + 0.01f);
    CHECK(y <= 157.0f + 0.01f);
    CHECK(alpha == 255);

    PortBottomSetMapOverlayClearance(0, NULL);
    PortBottomSetMapFrameStyle(0.0f, 0.0f);
}

void CheckBezelMetricsAndRoundedRectClamp()
{
    float inset = -1.0f;
    float radius = -1.0f;

    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_FULL_MAP, &inset, &radius);
    CHECK(Near(inset, 6.0f, 0.001f) && Near(radius, 12.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_EXPANDED_MAP, &inset, &radius);
    CHECK(Near(inset, 6.0f, 0.001f) && Near(radius, 11.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_GROVE_SPLIT, &inset, &radius);
    CHECK(Near(inset, 5.0f, 0.001f) && Near(radius, 10.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_PANORAMA, &inset, &radius);
    CHECK(Near(inset, 5.0f, 0.001f) && Near(radius, 10.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_MENU, &inset, &radius);
    CHECK(Near(inset, 0.0f, 0.001f) && Near(radius, 0.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_IDLE, &inset, &radius);
    CHECK(Near(inset, 0.0f, 0.001f) && Near(radius, 0.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_NONE, &inset, &radius);
    CHECK(Near(inset, 0.0f, 0.001f) && Near(radius, 0.0f, 0.001f));
    PortBottomGetMapBezelMetrics(PORT_BOTTOM_VIEW_FULL_MAP, NULL, NULL);

    // Frame style setter/getter clamps negative inputs and roundtrips cleanly.
    PortBottomSetMapFrameStyle(-3.0f, -8.0f);
    PortBottomGetMapFrameStyle(&inset, &radius);
    CHECK(Near(inset, 0.0f, 0.001f) && Near(radius, 0.0f, 0.001f));
    PortBottomSetMapFrameStyle(6.0f, 12.0f);
    PortBottomGetMapFrameStyle(&inset, &radius);
    CHECK(Near(inset, 6.0f, 0.001f) && Near(radius, 12.0f, 0.001f));
    PortBottomSetMapFrameStyle(0.0f, 0.0f);
    PortBottomGetMapFrameStyle(&inset, &radius);
    CHECK(Near(inset, 0.0f, 0.001f) && Near(radius, 0.0f, 0.001f));

    // Interior points remain untouched and return false.
    float ox = 999.0f;
    float oy = 999.0f;
    CHECK(!PortBottomClampToRoundedRect(0.0f, 0.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 0.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
    CHECK(!PortBottomClampToRoundedRect(40.0f, -30.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 40.0f, 0.001f) && Near(oy, -30.0f, 0.001f));
    CHECK(!PortBottomClampToRoundedRect(100.0f, 0.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 100.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
    // Point inside the corner quarter-circle remains untouched.
    CHECK(!PortBottomClampToRoundedRect(95.0f, 75.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 95.0f, 0.001f) && Near(oy, 75.0f, 0.001f));

    // Cardinal rays clamp cleanly to the straight edges.
    CHECK(PortBottomClampToRoundedRect(300.0f, 0.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 100.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
    CHECK(PortBottomClampToRoundedRect(-300.0f, 0.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, -100.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
    CHECK(PortBottomClampToRoundedRect(0.0f, 200.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 0.0f, 0.001f) && Near(oy, 80.0f, 0.001f));
    CHECK(PortBottomClampToRoundedRect(0.0f, -200.0f, 100.0f, 80.0f, 12.0f, &ox, &oy));
    CHECK(Near(ox, 0.0f, 0.001f) && Near(oy, -80.0f, 0.001f));

    // 45-degree diagonals on a square rounded rect hit radius r while preserving bearing.
    const float sqHalf = 100.0f;
    const float sqRad = 20.0f;
    const float sqCornerCenter = sqHalf - sqRad;
    const float expectedDiag = sqCornerCenter + sqRad * sqrtf(0.5f);
    const float signs[4][2] = {{1.0f, 1.0f}, {-1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
    for (int q = 0; q < 4; q++) {
        const float dx = signs[q][0] * 250.0f;
        const float dy = signs[q][1] * 250.0f;
        CHECK(PortBottomClampToRoundedRect(dx, dy, sqHalf, sqHalf, sqRad, &ox, &oy));
        CHECK(Near(ox, signs[q][0] * expectedDiag, 0.002f));
        CHECK(Near(oy, signs[q][1] * expectedDiag, 0.002f));
        CHECK(Near(ox * dy - oy * dx, 0.0f, 0.01f));
        const float cdx = fabsf(ox) - sqCornerCenter;
        const float cdy = fabsf(oy) - sqCornerCenter;
        CHECK(Near(sqrtf(cdx * cdx + cdy * cdy), sqRad, 0.002f));
    }

    // Point inside bounding box but outside corner cutout clamps onto the corner arc preserving bearing.
    const float fullHalfW = 154.0f;
    const float fullHalfH = 114.0f;
    const float fullR = 12.0f;
    CHECK(PortBottomClampToRoundedRect(152.0f, 112.0f, fullHalfW, fullHalfH, fullR, &ox, &oy));
    CHECK(Near(ox * 112.0f - oy * 152.0f, 0.0f, 0.02f));
    {
        const float cdx = ox - (fullHalfW - fullR);
        const float cdy = oy - (fullHalfH - fullR);
        CHECK(Near(sqrtf(cdx * cdx + cdy * cdy), fullR, 0.002f));
    }

    // Sweep across the straight-to-arc tangent angle and verify continuous perimeter clamping.
    const float tangentAngle = atan2f(fullHalfH - fullR, fullHalfW);
    float prevX = 0.0f;
    float prevY = 0.0f;
    for (int step = -5; step <= 5; step++) {
        const float ang = tangentAngle + (float)step * 0.01f;
        const float dx = 400.0f * cosf(ang);
        const float dy = 400.0f * sinf(ang);
        CHECK(PortBottomClampToRoundedRect(dx, dy, fullHalfW, fullHalfH, fullR, &ox, &oy));
        CHECK(Near(ox * dy - oy * dx, 0.0f, 0.05f));
        if (step > -5) {
            const float jump = sqrtf((ox - prevX) * (ox - prevX) + (oy - prevY) * (oy - prevY));
            CHECK(jump < 4.0f);
        }
        prevX = ox;
        prevY = oy;
    }

    // Zero or negative radius falls back cleanly to exact axis-aligned rectangle clamping.
    CHECK(PortBottomClampToRoundedRect(200.0f, 200.0f, 100.0f, 80.0f, 0.0f, &ox, &oy));
    CHECK(Near(ox, 80.0f, 0.001f) && Near(oy, 80.0f, 0.001f));
    CHECK(PortBottomClampToRoundedRect(200.0f, 200.0f, 100.0f, 80.0f, -5.0f, &ox, &oy));
    CHECK(Near(ox, 80.0f, 0.001f) && Near(oy, 80.0f, 0.001f));

    // Oversized radius clamps to min(halfW, halfH) producing a circle on a square rect.
    CHECK(PortBottomClampToRoundedRect(300.0f, 400.0f, 50.0f, 50.0f, 200.0f, &ox, &oy));
    CHECK(Near(ox, 30.0f, 0.002f) && Near(oy, 40.0f, 0.002f));

    // Degenerate rects return false and zero out coordinates safely.
    ox = 5.0f;
    oy = 5.0f;
    CHECK(!PortBottomClampToRoundedRect(10.0f, 20.0f, 0.0f, 50.0f, 10.0f, &ox, &oy));
    CHECK(Near(ox, 0.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
    ox = 5.0f;
    oy = 5.0f;
    CHECK(!PortBottomClampToRoundedRect(10.0f, 20.0f, 50.0f, -1.0f, 10.0f, &ox, &oy));
    CHECK(Near(ox, 0.0f, 0.001f) && Near(oy, 0.0f, 0.001f));
}

void CheckAircraftTelemetryQuantizationAndThrottle()
{
    // Altitude quantization: 2m in 2D, 5m in stereo, rounded around bin centers.
    CHECK(PortBottomQuantizeAltitude(100.0f, false) == 50);
    CHECK(PortBottomQuantizeAltitude(100.8f, false) == 50);
    CHECK(PortBottomQuantizeAltitude(99.2f, false) == 50);
    CHECK(PortBottomQuantizeAltitude(102.0f, false) == 51);
    CHECK(PortBottomQuantizeAltitude(100.0f, true) == 20);
    CHECK(PortBottomQuantizeAltitude(102.0f, true) == 20);
    CHECK(PortBottomQuantizeAltitude(98.0f, true) == 20);
    CHECK(PortBottomQuantizeAltitude(105.0f, true) == 21);

    // Attitude quantization: 3 deg in 2D, 6 deg in stereo, stable across zero.
    CHECK(PortBottomQuantizeAttitudeDeg(-1.0f, false) == 0);
    CHECK(PortBottomQuantizeAttitudeDeg(0.0f, false) == 0);
    CHECK(PortBottomQuantizeAttitudeDeg(1.0f, false) == 0);
    CHECK(PortBottomQuantizeAttitudeDeg(3.0f, false) == 1);
    CHECK(PortBottomQuantizeAttitudeDeg(-3.0f, false) == -1);
    CHECK(PortBottomQuantizeAttitudeDeg(-2.5f, true) == 0);
    CHECK(PortBottomQuantizeAttitudeDeg(2.5f, true) == 0);
    CHECK(PortBottomQuantizeAttitudeDeg(6.0f, true) == 1);
    CHECK(PortBottomQuantizeAttitudeDeg(-6.0f, true) == -1);

    // Airspeed quantization: 5 km/h in 2D, 10 km/h in stereo, clamped non-negative.
    CHECK(PortBottomQuantizeAirspeed(-12.0f, false) == 0);
    CHECK(PortBottomQuantizeAirspeed(2.0f, false) == 0);
    CHECK(PortBottomQuantizeAirspeed(180.0f, false) == 36);
    CHECK(PortBottomQuantizeAirspeed(182.0f, false) == 36);
    CHECK(PortBottomQuantizeAirspeed(185.0f, false) == 37);
    CHECK(PortBottomQuantizeAirspeed(180.0f, true) == 18);
    CHECK(PortBottomQuantizeAirspeed(184.0f, true) == 18);
    CHECK(PortBottomQuantizeAirspeed(190.0f, true) == 19);

    PortBottomThrottleState throttle;
    PortBottomThrottleReset(throttle);

    PortBottomRenderFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.stereoActive = false;
    fp.screenMode = PORT_BOTTOM_MODE_FULL_MAP;
    fp.view = PORT_BOTTOM_VIEW_FULL_MAP;
    fp.bottomOutputActive = true;
    fp.hasPlayerPed = true;
    fp.mapRangeMeters = 180;
    fp.aircraftTelemetryMode = PORT_AIRCRAFT_TELEMETRY_FULL;
    fp.altitudeQ = PortBottomQuantizeAltitude(120.0f, false);
    fp.pitchQ = PortBottomQuantizeAttitudeDeg(0.0f, false);
    fp.rollQ = PortBottomQuantizeAttitudeDeg(0.0f, false);
    fp.airspeedQ = PortBottomQuantizeAirspeed(180.0f, false);
    fp.landingGearState = PORT_LANDING_GEAR_UP;

    // Initial two frames render to populate both backbuffers.
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Sub-threshold straight-and-level jitter produces an identical fingerprint and skips redraw.
    PortBottomRenderFingerprint jitter = fp;
    jitter.altitudeQ = PortBottomQuantizeAltitude(120.7f, false);
    jitter.pitchQ = PortBottomQuantizeAttitudeDeg(-1.1f, false);
    jitter.rollQ = PortBottomQuantizeAttitudeDeg(1.2f, false);
    jitter.airspeedQ = PortBottomQuantizeAirspeed(181.8f, false);
    CHECK(PortBottomFingerprintEqual(fp, jitter));
    CHECK(!PortBottomShouldRender(throttle, false, jitter));

    // Each telemetry field change invalidates the fingerprint and triggers two immediate redraws.
    fp.altitudeQ = PortBottomQuantizeAltitude(124.0f, false);
    CHECK(!PortBottomFingerprintEqual(jitter, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.pitchQ = PortBottomQuantizeAttitudeDeg(9.0f, false);
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.rollQ = PortBottomQuantizeAttitudeDeg(-15.0f, false);
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.airspeedQ = PortBottomQuantizeAirspeed(195.0f, false);
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.landingGearState = PORT_LANDING_GEAR_TRANSIT;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.aircraftTelemetryMode = PORT_AIRCRAFT_TELEMETRY_ALTITUDE_ONLY;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));
}

void CheckRenderThrottle()
{
    PortBottomThrottleState throttle;
    PortBottomThrottleReset(throttle);

    PortBottomRenderFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.stereoActive = true;
    fp.screenMode = PORT_BOTTOM_MODE_GROVE_SPLIT;
    fp.view = PORT_BOTTOM_VIEW_GROVE_SPLIT;
    fp.bottomOutputActive = true;
    fp.hasPlayerPed = true;
    fp.mapRangeMeters = 180;
    fp.health = 100;

    // First entry into stereo map draws two consecutive frames to populate both backbuffers.
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    // Subsequent identical frames skip up to PORT_BOTTOM_STEREO_IDLE_FRAMES before refreshing.
    for (int i = 0; i < PORT_BOTTOM_STEREO_IDLE_FRAMES; i++)
        CHECK(!PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    // State changes (ammo, armour, oxygen, waypoint, interior, mode) trigger two redraws immediately.
    fp.ammoTotal = 30;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.armour = 50;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.breathScaled = 0x1064;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.waypointActive = true;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.inInterior = true;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.screenMode = PORT_BOTTOM_MODE_PANORAMA;
    fp.view = PORT_BOTTOM_VIEW_PANORAMA;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.view = PORT_BOTTOM_VIEW_EXPANDED_MAP;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    fp.screenMode = PORT_BOTTOM_MODE_FULL_MAP;
    fp.view = PORT_BOTTOM_VIEW_FULL_MAP;
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(PortBottomShouldRender(throttle, true, fp));
    CHECK(!PortBottomShouldRender(throttle, true, fp));

    // Switching from Stereo 3D to 2D triggers two redraws and throttles with 2D idle interval.
    fp.stereoActive = false;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    for (int i = 0; i < PORT_BOTTOM_2D_MAP_IDLE_FRAMES; i++)
        CHECK(!PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Player heading change in 2D gameplay map triggers two immediate redraws.
    fp.playerHeadingQ = 5;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Quantization checks for stereo (4m / 3 deg) and 2D (1.5m / 1.5 deg, 240 steps/rev).
    CHECK(PortBottomQuantizeMapCoord(3.9f, true) == 0);
    CHECK(PortBottomQuantizeMapCoord(4.1f, true) == 1);
    CHECK(PortBottomQuantizeHeading(0.05f, true, true) == 0);
    CHECK(PortBottomQuantizeHeading(0.06f, true, true) == 1);
    CHECK(PortBottomQuantizeHeading(1.5f, false, true) == 0);

    CHECK(PortBottomQuantizeMapCoord(1.4f, false) == 0);
    CHECK(PortBottomQuantizeMapCoord(1.6f, false) == 1);
    CHECK(PortBottomQuantizeMapCoord(4.4f, false) == 2);
    CHECK(PortBottomQuantizeMapCoord(4.6f, false) == 3);
    CHECK(PortBottomQuantizeHeading(0.02f, true, false) == 0);
    CHECK(PortBottomQuantizeHeading(0.03f, true, false) == 1);
    CHECK(PortBottomQuantizeHeading(6.2831853f, true, false) == 240);
    CHECK(PortBottomQuantizeHeading(1.5f, false, false) == 0);

    // Static menu view populates both backbuffers then skips indefinitely until state changes.
    fp.view = PORT_BOTTOM_VIEW_MENU;
    fp.menuScreen = 33;
    fp.menuOption = 0;
    fp.menuItemId = PORT_MENU_ITEM_OPT_CONTROLS;
    fp.menuMain = true;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    for (int i = 0; i < 120; i++)
        CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Menu cursor move, screen change, updater progress, and DIAG highlight redraw immediately.
    fp.menuOption = 1;
    fp.menuItemId = PORT_MENU_ITEM_OPT_AUDIO;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.menuScreen = 44;
    fp.updateState = 4;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.updateProgress = 12345u;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.updateTextHash = 0x1234abcdU;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.updateCustom = true;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Explicit force-dirty (e.g. menu transition or sleep resume) redraws two frames immediately.
    PortBottomThrottleForceDirty(throttle);
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Static idle view skips after two frames and wakes immediately on DIAG button touch.
    fp.view = PORT_BOTTOM_VIEW_IDLE;
    fp.diagCompiled = true;
    fp.diagButtonActive = false;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    for (int i = 0; i < 100; i++)
        CHECK(!PortBottomShouldRender(throttle, false, fp));
    fp.diagButtonActive = true;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Inactive output or VIEW_NONE resets throttle cleanly.
    fp.view = PORT_BOTTOM_VIEW_NONE;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!throttle.initialized);
    fp.view = PORT_BOTTOM_VIEW_MENU;
    fp.bottomOutputActive = false;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!throttle.initialized);
}

void CheckMenuDescriptionsAndWrap()
{
    CHECK(strcmp(PortBottomMenuBadgeLabel(PORT_MENU_BADGE_RESTART), "RESTART REQUIRED") == 0);
    CHECK(strcmp(PortBottomMenuBadgeLabel(PORT_MENU_BADGE_20FPS), "20 FPS ONLY") == 0);
    CHECK(strcmp(PortBottomMenuBadgeLabel(PORT_MENU_BADGE_2D_ONLY), "2D ONLY") == 0);
    CHECK(strcmp(PortBottomMenuBadgeLabel(PORT_MENU_BADGE_CUSTOM_BUILD), "CUSTOM BUILD WARNING") == 0);

    PortBottomMenuDescription desc;

    // Peer Display & HUD and Graphics options under Options.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_OPT_DISPLAY, true, false, &desc);
    CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
    CHECK(strcmp(desc.screenTitle, "OPTIONS") == 0);
    CHECK(strcmp(desc.optionTitle, "DISPLAY & HUD") == 0);
    CHECK(strstr(desc.body, "brightness") != NULL && strstr(desc.body, "HUD") != NULL);

    PortBottomDescribeMenuOption(PORT_MENU_ITEM_OPT_GRAPHICS, true, false, &desc);
    CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
    CHECK(strcmp(desc.screenTitle, "OPTIONS") == 0);
    CHECK(strcmp(desc.optionTitle, "GRAPHICS") == 0);
    CHECK(strstr(desc.body, "Top 2D Mode") != NULL && strstr(desc.body, "Advanced Effects") != NULL);

    // All Display & HUD rows share the DISPLAY & HUD header without spurious badges.
    const PortBottomMenuItemId displayHudItems[] = {
        PORT_MENU_ITEM_DISPLAY_TOP_BRIGHTNESS,
        PORT_MENU_ITEM_DISPLAY_BOTTOM_BRIGHTNESS,
        PORT_MENU_ITEM_VFX_BOTTOM_SCREEN,
        PORT_MENU_ITEM_VFX_TOP_HUD,
        PORT_MENU_ITEM_DISPLAY_RADAR_MODE,
        PORT_MENU_ITEM_DISPLAY_HUD_MODE,
        PORT_MENU_ITEM_DISPLAY_SUBTITLES,
        PORT_MENU_ITEM_DISPLAY_LEGEND,
        PORT_MENU_ITEM_DISPLAY_GALLERY,
        PORT_MENU_ITEM_DISPLAY_DEFAULTS,
    };
    for (int i = 0; i < (int)(sizeof(displayHudItems) / sizeof(displayHudItems[0])); i++) {
        PortBottomDescribeMenuOption(displayHudItems[i], true, false, &desc);
        CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
        CHECK(strcmp(desc.screenTitle, "DISPLAY & HUD") == 0);
        CHECK(desc.optionTitle[0] != '\0' && desc.body[0] != '\0');
    }
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_DISPLAY_TOP_BRIGHTNESS, true, false, &desc);
    CHECK(strcmp(desc.optionTitle, "TOP BRIGHTNESS") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_DISPLAY_BOTTOM_BRIGHTNESS, true, false, &desc);
    CHECK(strcmp(desc.optionTitle, "BOTTOM BRIGHTNESS") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_DISPLAY_DEFAULTS, true, false, &desc);
    CHECK(strstr(desc.body, "bottom screen") != NULL && strstr(desc.body, "Advanced") == NULL);

    // Graphics rows share the GRAPHICS header, including Top 2D Mode and Graphics Restore Defaults.
    const PortBottomMenuItemId graphicsItems[] = {
        PORT_MENU_ITEM_ADV_DRAW_DISTANCE,
        PORT_MENU_ITEM_ADV_FRAME_LIMITER,
        PORT_MENU_ITEM_ADV_STEREO_3D,
        PORT_MENU_ITEM_ADV_FX_QUALITY,
        PORT_MENU_ITEM_ADV_FPS_COUNTER,
        PORT_MENU_ITEM_ADV_VISUAL_EFFECTS,
        PORT_MENU_ITEM_GRAPHICS_DEFAULTS,
    };
    for (int i = 0; i < (int)(sizeof(graphicsItems) / sizeof(graphicsItems[0])); i++) {
        PortBottomDescribeMenuOption(graphicsItems[i], false, false, &desc);
        CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
        CHECK(strcmp(desc.screenTitle, "GRAPHICS") == 0);
        CHECK(desc.optionTitle[0] != '\0' && desc.body[0] != '\0');
    }
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_ADV_VISUAL_EFFECTS, false, false, &desc);
    CHECK(strcmp(desc.optionTitle, "ADVANCED EFFECTS") == 0);
    CHECK(strstr(desc.body, "bloom") != NULL && strstr(desc.body, "GPU skinning") != NULL);

    PortBottomDescribeMenuOption(PORT_MENU_ITEM_GRAPHICS_DEFAULTS, false, false, &desc);
    CHECK(strcmp(desc.optionTitle, "RESTORE DEFAULTS") == 0);
    CHECK(strstr(desc.body, "Advanced Effects") != NULL && strstr(desc.body, "Display & HUD") != NULL);

    // Top 2D Mode lives under Graphics with 2D ONLY badge and accurate 2x pixel-cost note.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_TOP_2D_MODE, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "GRAPHICS") == 0);
    CHECK(strcmp(desc.optionTitle, "TOP 2D MODE") == 0);
    CHECK(desc.badges == PORT_MENU_BADGE_2D_ONLY);
    CHECK(strstr(desc.body, "2x AA") != NULL);
    CHECK(strstr(desc.body, "equal GPU cost") != NULL && strstr(desc.body, "800x240 is sharpest") != NULL);
    CHECK(strstr(desc.body, "crisp 800px text") != NULL);
    CHECK(strstr(desc.body, "400x240") != NULL && strstr(desc.body, "800x240") != NULL);
    char top2dLines[8][64];
    int top2dWrapped = PortBottomWrapText(desc.body, 40, 8, &top2dLines[0][0], 64);
    CHECK(top2dWrapped >= 3 && top2dWrapped <= 6);

    // Restart-required advanced effects option carries the RESTART REQUIRED badge.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_HQ_TEXTURES, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "ADVANCED EFFECTS") == 0);
    CHECK(desc.badges == PORT_MENU_BADGE_RESTART);
    CHECK(strstr(desc.body, "32-bit") != NULL);
    CHECK(strstr(desc.body, "transparent") != NULL);

    // Stencil shadows carries both the 20 FPS ONLY and 2D ONLY badges.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_STENCIL_SHADOWS, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "ADVANCED EFFECTS") == 0);
    CHECK(desc.badges == (uint32_t)(PORT_MENU_BADGE_20FPS | PORT_MENU_BADGE_2D_ONLY));
    CHECK(strstr(desc.body, "20 FPS") != NULL);
    CHECK(strstr(desc.body, "Skipped automatically in Stereoscopic 3D.") != NULL);

    // Master Shadows toggle works in both 2D and Stereoscopic 3D and carries no 2D ONLY badge.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_SHADOWS, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "ADVANCED EFFECTS") == 0);
    CHECK(strcmp(desc.optionTitle, "SHADOWS") == 0);
    CHECK(desc.badges == PORT_MENU_BADGE_NONE);
    CHECK(strstr(desc.body, "headlights") != NULL && strstr(desc.body, "Default: On.") != NULL);
    char shadowsLines[8][64];
    int shadowsWrapped = PortBottomWrapText(desc.body, 40, 8, &shadowsLines[0][0], 64);
    CHECK(shadowsWrapped >= 3 && shadowsWrapped <= 6);

    // GPU skinning works in both 2D and Stereoscopic 3D and carries no 2D ONLY badge.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_GPU_SKINNING, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "ADVANCED EFFECTS") == 0);
    CHECK(strcmp(desc.optionTitle, "GPU SKINNING") == 0);
    CHECK(desc.badges == PORT_MENU_BADGE_NONE);
    CHECK(strstr(desc.body, "both 2D and Stereoscopic 3D") != NULL);

    // Remaining 2D-only advanced effects options carry the 2D ONLY badge under ADVANCED EFFECTS.
    const PortBottomMenuItemId twoDAdvEffects[] = {
        PORT_MENU_ITEM_VFX_BLOOM,
        PORT_MENU_ITEM_VFX_PLAYER_SHADOW,
        PORT_MENU_ITEM_VFX_PED_FRAG_LIGHT,
        PORT_MENU_ITEM_VFX_WORLD_REFLECTIONS,
    };
    for (int i = 0; i < (int)(sizeof(twoDAdvEffects) / sizeof(twoDAdvEffects[0])); i++) {
        PortBottomDescribeMenuOption(twoDAdvEffects[i], false, false, &desc);
        CHECK(desc.hasContent);
        CHECK(strcmp(desc.screenTitle, "ADVANCED EFFECTS") == 0);
        CHECK(desc.badges == PORT_MENU_BADGE_2D_ONLY);
        CHECK(desc.optionTitle[0] != '\0' && desc.body[0] != '\0');
    }
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_VFX_WORLD_REFLECTIONS, false, false, &desc);
    CHECK(strstr(desc.body, "vehicles") != NULL);

    // Gallery photo option and control settings and mapping items have crisp cards.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_DISPLAY_GALLERY, true, false, &desc);
    CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
    CHECK(strcmp(desc.optionTitle, "STORE GALLERY PHOTOS") == 0);
    CHECK(strstr(desc.body, "/3ds/gtasa/user/Gallery") != NULL);

    const PortBottomMenuItemId joypadItems[] = {
        PORT_MENU_ITEM_CTRL_CPAD_SENS,
        PORT_MENU_ITEM_CTRL_CSTICK_SENS,
        PORT_MENU_ITEM_CTRL_CSTICK_DEADZONE,
        PORT_MENU_ITEM_CTRL_STICK_CURVE,
        PORT_MENU_ITEM_CTRL_GYRO_AIM,
        PORT_MENU_ITEM_CTRL_GYRO_SENS,
        PORT_MENU_ITEM_CTRL_GYRO_LOCK_BREAK,
        PORT_MENU_ITEM_CTRL_GYRO_CALIBRATE,
    };
    for (int i = 0; i < (int)(sizeof(joypadItems) / sizeof(joypadItems[0])); i++) {
        PortBottomDescribeMenuOption(joypadItems[i], false, false, &desc);
        CHECK(desc.hasContent && desc.badges == PORT_MENU_BADGE_NONE);
        CHECK(strcmp(desc.screenTitle, "JOYPAD SETTINGS") == 0);
        CHECK(desc.optionTitle[0] != '\0' && desc.body[0] != '\0');
    }
    // Turret vehicles follow the gyroscope in both of their views.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_CTRL_GYRO_AIM, false, false, &desc);
    CHECK(strstr(desc.body, "turret vehicles in the chase camera and turret view") != NULL);
    const PortBottomMenuItemId stickItems[] = {
        PORT_MENU_ITEM_CTRL_STICK_PRESET,
        PORT_MENU_ITEM_CTRL_STICK_AXIS,
        PORT_MENU_ITEM_CTRL_STICK_INVERT,
        PORT_MENU_ITEM_CTRL_STICK_DEFAULTS,
    };
    for (int i = 0; i < (int)(sizeof(stickItems) / sizeof(stickItems[0])); i++) {
        PortBottomDescribeMenuOption(stickItems[i], false, false, &desc);
        CHECK(desc.hasContent && strcmp(desc.screenTitle, "STICK MAPPING") == 0);
        CHECK(desc.optionTitle[0] != '\0' && desc.body[0] != '\0');
    }
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_CTRL_BUTTON_ROW, false, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "BUTTON MAPPING") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_CTRL_BUTTON_MAP, false, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "CONTROLLER SETUP") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_CTRL_STICK_MAP, false, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "CONTROLLER SETUP") == 0);

    // Updater options omit custom-branding warning on stock builds and show it on custom builds.
    const PortBottomMenuItemId updaterItems[] = {
        PORT_MENU_ITEM_MAIN_UPDATE_AVAILABLE,
        PORT_MENU_ITEM_OPT_CHECK_UPDATES,
        PORT_MENU_ITEM_SCREEN_UPDATE,
    };
    for (int i = 0; i < (int)(sizeof(updaterItems) / sizeof(updaterItems[0])); i++) {
        PortBottomDescribeMenuOption(updaterItems[i], true, false, &desc);
        CHECK(desc.hasContent);
        CHECK((desc.badges & PORT_MENU_BADGE_CUSTOM_BUILD) == 0);
        CHECK(desc.warning[0] == '\0');
        CHECK(strstr(desc.body, "SHA256SUMS") != NULL);
        CHECK(strstr(desc.body, "3DSX") == NULL && strstr(desc.body, "3dsx") == NULL);

        PortBottomDescribeMenuOption(updaterItems[i], true, true, &desc);
        CHECK(desc.hasContent);
        CHECK((desc.badges & PORT_MENU_BADGE_CUSTOM_BUILD) != 0);
        CHECK(strstr(desc.warning, "banner, icon, and HOME tune") != NULL);
        CHECK(strstr(desc.warning, "Rebuild from source") != NULL);
        CHECK(strstr(desc.warning, "3DSX") == NULL && strstr(desc.warning, "3dsx") == NULL);
    }

    // Updater descriptions mention CIA updates cleanly without referencing 3DSX.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_SCREEN_UPDATE, true, false, &desc);
    CHECK(strstr(desc.body, "CIA updates") != NULL);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_OPT_CHECK_UPDATES, true, false, &desc);
    CHECK(strstr(desc.body, "CIA updates") != NULL);

    // Check for Updates adapts wording when viewed in the Pause Menu.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_OPT_CHECK_UPDATES, false, false, &desc);
    CHECK(strstr(desc.body, "Main Menu") != NULL);

    // Back renders a concise card keeping the current screen header; None stays blank.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_BACK_GENERIC, true, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strcmp(desc.screenTitle, "") == 0);
    CHECK(strcmp(desc.optionTitle, "BACK") == 0);
    CHECK(strcmp(desc.body, "Return to the previous menu.") == 0);
    CHECK(desc.badges == PORT_MENU_BADGE_NONE);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_NONE, true, false, &desc);
    CHECK(!desc.hasContent);

    // Map controls, Language path, Game, Audio, and Save Slots match top-screen wording.
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_SCREEN_MAP, false, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strstr(desc.body, "and A or Y to return.") != NULL);

    PortBottomDescribeMenuOption(PORT_MENU_ITEM_SCREEN_LANGUAGE, true, false, &desc);
    CHECK(desc.hasContent);
    CHECK(strstr(desc.body, "/3ds/gtasa/text/") != NULL);
    CHECK(strstr(desc.body, "sdmc:") == NULL);

    PortBottomDescribeMenuOption(PORT_MENU_ITEM_GAME_NEW, true, false, &desc);
    CHECK(strcmp(desc.screenTitle, "GAME") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_GAME_SLOTS, true, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_AUDIO_MUSIC_VOL, true, false, &desc);
    CHECK(strcmp(desc.screenTitle, "AUDIO") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_AUDIO_USER_TRACKS, true, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "AUDIO") == 0);
    CHECK(strstr(desc.body, "OGG, MP3, or WAV") != NULL);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_USER_PLAY_MODE, true, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "USER TRACK OPTIONS") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_USER_AUTO_SCAN, true, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "USER TRACK OPTIONS") == 0);
    CHECK(strstr(desc.body, "only when tracks change") != NULL && strstr(desc.body, "Default: On") != NULL);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_USER_SCAN, true, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "USER TRACK OPTIONS") == 0);
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_PAUSE_CHEATS, false, false, &desc);
    CHECK(desc.hasContent && strcmp(desc.screenTitle, "PAUSE MENU") == 0);
    CHECK(strcmp(desc.optionTitle, "CHEATS") == 0);
    CHECK(desc.warning && desc.warning[0] != '\0');

    // Word wrapping splits on word boundaries, honors newlines, and breaks long tokens safely.
    char lines[6][64];
    PortBottomDescribeMenuOption(PORT_MENU_ITEM_SCREEN_UPDATE, true, true, &desc);
    int wrapped = PortBottomWrapText(desc.warning, 42, 6, &lines[0][0], 64);
    CHECK(wrapped >= 3 && wrapped <= 5);
    for (int i = 0; i < wrapped; i++)
        CHECK((int)strlen(lines[i]) <= 42);
    CHECK(strstr(lines[wrapped - 1], "keep them.") != NULL);

    int multi = PortBottomWrapText("First line\nSecond line wraps cleanly here", 16, 4, &lines[0][0], 64);
    CHECK(multi == 4);
    CHECK(strcmp(lines[0], "First line") == 0);
    CHECK(strcmp(lines[1], "Second line") == 0);
    CHECK(strcmp(lines[2], "wraps cleanly") == 0);
    CHECK(strcmp(lines[3], "here") == 0);

    int hardBreak = PortBottomWrapText("ABCDEFGHIJKLMNOPQRSTUVWXYZ", 10, 4, &lines[0][0], 64);
    CHECK(hardBreak == 3);
    CHECK(strcmp(lines[0], "ABCDEFGHIJ") == 0);
    CHECK(strcmp(lines[1], "KLMNOPQRST") == 0);
    CHECK(strcmp(lines[2], "UVWXYZ") == 0);
}

}  // namespace

int main()
{
    CheckLayouts();
    CheckModesAndTopHudCoupling();
    CheckZoomAndCoordinates();
    CheckTouchInteraction();
    CheckTouchSticks();
    CheckOffMapLiveOrigin();
    CheckCompassNorthClearance();
    CheckBezelMetricsAndRoundedRectClamp();
    CheckAircraftTelemetryQuantizationAndThrottle();
    CheckRenderThrottle();
    CheckMenuDescriptionsAndWrap();
    printf(failures ? "FAIL %d\n" : "PASS bottom_ui_3ds\n", failures);
    return failures ? 1 : 0;
}
