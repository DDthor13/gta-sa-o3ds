#include "bottom_pickers_3ds.h"
#include "bottom_ui_state_3ds.h"
#include "pixel_font_3ds.h"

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

PortBottomRect MakeRect(int x0, int y0, int x1, int y1)
{
    PortBottomRect r;
    r.x0 = x0;
    r.y0 = y0;
    r.x1 = x1;
    r.y1 = y1;
    return r;
}

bool RectsOverlap(const PortBottomRect &a, const PortBottomRect &b)
{
    return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0;
}

bool RectContainsRect(const PortBottomRect &outer, const PortBottomRect &inner)
{
    return inner.x0 >= outer.x0 && inner.x1 <= outer.x1 && inner.y0 >= outer.y0 && inner.y1 <= outer.y1;
}

bool RectEquals(const PortBottomRect &a, int x0, int y0, int x1, int y1)
{
    return a.x0 == x0 && a.y0 == y0 && a.x1 == x1 && a.y1 == y1;
}

void CheckAdaptiveWeaponPickerGrids()
{
    // Zero mask still yields the unarmed slot in a 2x2 grid.
    PortBottomPickerLayout emptyMaskLayout;
    PortBottomBuildWeaponPickerLayout(0, 0, &emptyMaskLayout);
    CHECK(emptyMaskLayout.mode == PORT_BOTTOM_OVERLAY_WEAPONS);
    CHECK(emptyMaskLayout.cols == 2 && emptyMaskLayout.rows == 2);
    CHECK(emptyMaskLayout.tileCount == 1);
    CHECK(emptyMaskLayout.tiles[0].value == 0 && emptyMaskLayout.tiles[0].active);

    struct Case {
        uint16_t mask;
        int expectedCount;
        int expectedCols;
        int expectedRows;
        int activeSlot;
    };
    const Case cases[] = {
        {0x0001u, 1, 2, 2, 0},
        {0x0017u, 4, 2, 2, 4},
        {0x001Fu, 5, 3, 3, 2},
        {0x00FFu, 8, 3, 3, 7},
        {0x01FFu, 9, 4, 3, 8},
        {0x0FFFu, 12, 4, 3, 11},
        {0x1FFFu, 13, 4, 4, 12},
        {0xFFFFu, 13, 4, 4, 5}
    };

    for (int ci = 0; ci < (int)(sizeof(cases) / sizeof(cases[0])); ci++) {
        PortBottomPickerLayout layout;
        PortBottomBuildWeaponPickerLayout(cases[ci].mask, cases[ci].activeSlot, &layout);
        CHECK(layout.mode == PORT_BOTTOM_OVERLAY_WEAPONS);
        CHECK(RectEquals(layout.headerRect, 0, 0, 320, 26));
        CHECK(RectEquals(layout.closeRect, 256, 3, 314, 23));
        CHECK(RectEquals(layout.bodyRect, 6, 30, 314, 234));
        CHECK(layout.cols == cases[ci].expectedCols);
        CHECK(layout.rows == cases[ci].expectedRows);
        CHECK(layout.tileCount == cases[ci].expectedCount);

        int activeCount = 0;
        for (int i = 0; i < layout.tileCount; i++) {
            const PortBottomPickerTile &t = layout.tiles[i];
            CHECK(RectContainsRect(layout.bodyRect, t.rect));
            CHECK(!RectsOverlap(t.rect, layout.headerRect));
            CHECK(t.rect.x1 - t.rect.x0 >= 74);
            CHECK(t.rect.y1 - t.rect.y0 >= 48);
            CHECK(t.value >= 0 && t.value < PORT_BOTTOM_WEAPON_SLOT_COUNT);
            if (i > 0)
                CHECK(t.value > layout.tiles[i - 1].value);
            if (t.active) {
                activeCount++;
                CHECK(t.value == cases[ci].activeSlot);
            }
            for (int j = i + 1; j < layout.tileCount; j++)
                CHECK(!RectsOverlap(t.rect, layout.tiles[j].rect));

            int hitVal = -99;
            const int cx = (t.rect.x0 + t.rect.x1) / 2;
            const int cy = (t.rect.y0 + t.rect.y1) / 2;
            CHECK(PortBottomHitTestPicker(layout, cx, cy, &hitVal) == PORT_BOTTOM_PICKER_HIT_TILE);
            CHECK(hitVal == t.value);
        }
        CHECK(activeCount == 1);

        // Close button and header strip both resolve to close.
        int closeVal = 99;
        CHECK(PortBottomHitTestPicker(layout, 285, 13, &closeVal) == PORT_BOTTOM_PICKER_HIT_CLOSE);
        CHECK(closeVal == -1);
        CHECK(PortBottomHitTestPicker(layout, 40, 12, &closeVal) == PORT_BOTTOM_PICKER_HIT_CLOSE);
        CHECK(closeVal == -1);

        // Inter-tile horizontal gap misses cleanly when at least two tiles share row zero.
        if (layout.tileCount >= 2) {
            const int gapX = (layout.tiles[0].rect.x1 + layout.tiles[1].rect.x0) / 2;
            const int gapY = (layout.tiles[0].rect.y0 + layout.tiles[0].rect.y1) / 2;
            int gapVal = 99;
            CHECK(PortBottomHitTestPicker(layout, gapX, gapY, &gapVal) == PORT_BOTTOM_PICKER_HIT_NONE);
            CHECK(gapVal == -1);
        }
    }

    // All weapon slot fallback labels and short weapon names are concise and non-empty.
    for (int s = 0; s < PORT_BOTTOM_WEAPON_SLOT_COUNT; s++) {
        const char *label = PortBottomWeaponSlotShortLabel(s);
        CHECK(label != NULL && label[0] != '\0' && strlen(label) <= 10);
    }
    for (int w = 0; w <= 46; w++) {
        const char *name = PortBottomWeaponTypeShortName(w);
        CHECK(name != NULL && name[0] != '\0' && strlen(name) <= 10);
    }
}

void CheckRadioPickerGridAndUserTrackModes()
{
    CHECK(!PortBottomIsValidRadioPickerStation(0, false));
    CHECK(!PortBottomIsValidRadioPickerStation(0, true));
    CHECK(!PortBottomIsValidRadioPickerStation(PORT_RADIO_STATION_MP3, false));
    CHECK(PortBottomIsValidRadioPickerStation(PORT_RADIO_STATION_MP3, true));
    CHECK(!PortBottomIsValidRadioPickerStation(14, false));
    CHECK(!PortBottomIsValidRadioPickerStation(14, true));
    CHECK(PortBottomGetRadioStationInfo(0) == NULL);
    const PortBottomRadioStationInfo *mp3Info = PortBottomGetRadioStationInfo(PORT_RADIO_STATION_MP3);
    CHECK(mp3Info != NULL && mp3Info->stationId == PORT_RADIO_STATION_MP3);
    CHECK(mp3Info != NULL && strcmp(mp3Info->fullName, "USER TRACK PLAYER") == 0);

    // Without custom tracks, keep the compact 3x4 12-tile layout excluding RS_MP3.
    const int expectedStations[PORT_BOTTOM_RADIO_TILE_COUNT] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13};
    for (int si = 0; si < PORT_BOTTOM_RADIO_TILE_COUNT; si++) {
        const int station = expectedStations[si];
        CHECK(PortBottomIsValidRadioPickerStation(station, false));
        const PortBottomRadioStationInfo *info = PortBottomGetRadioStationInfo(station);
        CHECK(info != NULL);
        CHECK(info->stationId == station);
        CHECK(info->fullName != NULL && info->fullName[0] != '\0');
        CHECK(info->line1 != NULL && info->line1[0] != '\0');
        CHECK(info->line2 != NULL);

        PortBottomPickerLayout layout;
        PortBottomBuildRadioPickerLayout(station, false, &layout);
        CHECK(layout.mode == PORT_BOTTOM_OVERLAY_RADIO);
        CHECK(RectEquals(layout.headerRect, 0, 0, 320, 26));
        CHECK(RectEquals(layout.closeRect, 256, 3, 314, 23));
        CHECK(RectEquals(layout.bodyRect, 6, 30, 314, 234));
        CHECK(layout.cols == 3 && layout.rows == 4);
        CHECK(layout.tileCount == 12);

        int activeCount = 0;
        for (int i = 0; i < layout.tileCount; i++) {
            const PortBottomPickerTile &t = layout.tiles[i];
            CHECK(t.value == expectedStations[i]);
            CHECK(t.value != PORT_RADIO_STATION_MP3);
            CHECK(t.value != 0);
            CHECK(t.rect.x1 - t.rect.x0 == 100);
            CHECK(t.rect.y1 - t.rect.y0 == 46);
            CHECK(RectContainsRect(layout.bodyRect, t.rect));
            CHECK(!RectsOverlap(t.rect, layout.headerRect));
            if (t.active) {
                activeCount++;
                CHECK(t.value == station);
            }
            for (int j = i + 1; j < layout.tileCount; j++)
                CHECK(!RectsOverlap(t.rect, layout.tiles[j].rect));

            int hitVal = -1;
            CHECK(PortBottomHitTestPicker(layout, (t.rect.x0 + t.rect.x1) / 2, (t.rect.y0 + t.rect.y1) / 2, &hitVal) ==
                  PORT_BOTTOM_PICKER_HIT_TILE);
            CHECK(hitVal == t.value);
        }
        CHECK(activeCount == 1);

        // Verify exact 4px horizontal and vertical gaps between adjacent radio tiles.
        CHECK(layout.tiles[1].rect.x0 - layout.tiles[0].rect.x1 == 4);
        CHECK(layout.tiles[3].rect.y0 - layout.tiles[0].rect.y1 == 4);
        int gapVal = 99;
        CHECK(PortBottomHitTestPicker(layout, layout.tiles[0].rect.x1 + 2, layout.tiles[0].rect.y0 + 20, &gapVal) ==
              PORT_BOTTOM_PICKER_HIT_NONE);
        CHECK(gapVal == -1);
    }

    // With custom tracks present, expose 12 music tiles plus a full-width Radio Off bar.
    const int expectedWithUser[PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    for (int si = 0; si < PORT_BOTTOM_RADIO_TILE_COUNT_WITH_USER; si++) {
        const int station = expectedWithUser[si];
        CHECK(PortBottomIsValidRadioPickerStation(station, true));
        PortBottomPickerLayout layout;
        PortBottomBuildRadioPickerLayout(station, true, &layout);
        CHECK(layout.mode == PORT_BOTTOM_OVERLAY_RADIO);
        CHECK(layout.cols == 3 && layout.rows == 5);
        CHECK(layout.tileCount == 13);

        int activeCount = 0;
        for (int i = 0; i < layout.tileCount; i++) {
            const PortBottomPickerTile &t = layout.tiles[i];
            CHECK(t.value == expectedWithUser[i]);
            CHECK(RectContainsRect(layout.bodyRect, t.rect));
            CHECK(!RectsOverlap(t.rect, layout.headerRect));
            if (i < 12) {
                CHECK(t.rect.x1 - t.rect.x0 == 100);
                CHECK(t.rect.y1 - t.rect.y0 == 37);
            } else {
                CHECK(t.rect.x1 - t.rect.x0 == 308);
                CHECK(t.rect.y1 - t.rect.y0 == 36);
            }
            if (t.active) {
                activeCount++;
                CHECK(t.value == station);
            }
            for (int j = i + 1; j < layout.tileCount; j++)
                CHECK(!RectsOverlap(t.rect, layout.tiles[j].rect));

            int hitVal = -1;
            CHECK(PortBottomHitTestPicker(layout, (t.rect.x0 + t.rect.x1) / 2, (t.rect.y0 + t.rect.y1) / 2, &hitVal) ==
                  PORT_BOTTOM_PICKER_HIT_TILE);
            CHECK(hitVal == t.value);
        }
        CHECK(activeCount == 1);
    }

    // Touch-selecting User Track Player succeeds when hasUserTracks is enabled.
    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    state.radioTunable = true;
    state.hasUserTracks = true;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    PortBottomPickerLayout activeLayout;
    CHECK(PortBottomBuildActivePickerLayout(state, &activeLayout));
    CHECK(activeLayout.tileCount == 13);
    const PortBottomRect &mp3Tile = activeLayout.tiles[11].rect;
    CHECK(activeLayout.tiles[11].value == PORT_RADIO_STATION_MP3);
    PortBottomTouchDown(state, (mp3Tile.x0 + mp3Tile.x1) / 2, (mp3Tile.y0 + mp3Tile.y1) / 2, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, (mp3Tile.x0 + mp3Tile.x1) / 2, (mp3Tile.y0 + mp3Tile.y1) / 2) ==
          PORT_BOTTOM_ACT_SELECT_RADIO_STATION);
    CHECK(state.pendingSelectionValue == PORT_RADIO_STATION_MP3);
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_SELECT_RADIO_STATION));
    CHECK(state.activeRadioStation == PORT_RADIO_STATION_MP3);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
}

void CheckEmptyAndIdleUnobtrusiveness()
{
    const PortBottomUiView blockedViews[3] = {
        PORT_BOTTOM_VIEW_NONE,
        PORT_BOTTOM_VIEW_IDLE,
        PORT_BOTTOM_VIEW_MENU
    };
    for (int v = 0; v < 3; v++) {
        for (int d = 0; d < 2; d++) {
            for (int wp = 0; wp < 2; wp++) {
                for (int rad = 0; rad < 2; rad++) {
                    PortBottomLayout layout;
                    PortBottomGetLayout(blockedViews[v], d != 0, wp != 0, rad != 0, &layout);
                    CHECK(!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, NULL));
                    CHECK(!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_RADIO, NULL));
                    CHECK(!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_ICON, NULL));
                    CHECK(!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_RADIO_CARD, NULL));
                    CHECK(!PortBottomComputeMapPickerClearance(layout, NULL));
                }
            }
        }
    }

    // Mode OFF, IDLE (cutscene/fade/widescreen), MENU, and diagActive reject picker opens and touches.
    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.radioTunable = true;
    state.carriedWeaponMask = 0x001Fu;

    // 1. PORT_BOTTOM_MODE_OFF
    state.inGameplayScene = true;
    state.inMenu = false;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_OFF);
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_NONE);
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);
    PortBottomTouchDown(state, 290, 24, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, 290, 24) == PORT_BOTTOM_ACT_NONE);

    // 2. PORT_BOTTOM_VIEW_IDLE (cutscene/fade/loading/widescreen)
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);
    state.inGameplayScene = false;
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_IDLE);
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);
    PortBottomTouchDown(state, 290, 56, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, 290, 56) == PORT_BOTTOM_ACT_NONE);

    // 3. PORT_BOTTOM_VIEW_MENU
    state.inMenu = true;
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_MENU);
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);

    // 4. diagActive
    state.inMenu = false;
    state.inGameplayScene = true;
    state.diagActive = true;
    CHECK(PortBottomResolveView(state) == PORT_BOTTOM_VIEW_NONE);
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    CHECK(!PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);
}

void CheckAutoDismissTransitions()
{
    PortBottomUiState state;
    PortBottomStateInit(state, true);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    state.radioTunable = true;
    state.carriedWeaponMask = 0x001Fu;
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);

    // Radio picker auto-dismisses immediately on vehicle exit and stays closed on re-entry.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_RADIO_PICKER));
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_RADIO);
    state.radioTunable = false;
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);
    PortBottomSanitizeOverlay(state);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
    state.radioTunable = true;
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);

    // Weapon picker stays open on vehicle exit, then auto-dismisses on menu entry.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    state.radioTunable = false;
    PortBottomSanitizeOverlay(state);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_WEAPONS);
    state.inMenu = true;
    PortBottomSanitizeOverlay(state);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
    state.inMenu = false;
    CHECK(PortBottomResolveOverlay(state) == PORT_BOTTOM_OVERLAY_NONE);

    // Cutscene or fade (inGameplayScene -> false) auto-dismisses open picker.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    state.inGameplayScene = false;
    PortBottomSanitizeOverlay(state);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
    state.inGameplayScene = true;
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

    // Screen mode change auto-dismisses open picker.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_GROVE_SPLIT);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

    // Opening diagnostics console auto-dismisses open picker.
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER));
    CHECK(PortBottomApplyStateAction(state, PORT_BOTTOM_ACT_OPEN_DIAG));
    CHECK(state.diagActive);
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
}

void CheckTouchFlowsAndMapIsolation()
{
    PortBottomUiState state;
    PortBottomStateInit(state, false);
    state.gameplayStarted = true;
    state.inGameplayScene = true;
    state.radioTunable = true;
    state.carriedWeaponMask = 0x0017u;  // slots 0, 1, 2, 4
    state.activeWeaponSlot = 2;
    state.activeRadioStation = 3;
    state.mapOriginX = 100.0f;
    state.mapOriginY = -200.0f;

    // GROVE_SPLIT and PANORAMA keep < / > instant cycling while center icon and radio card open pickers.
    const int hudModes[2] = {PORT_BOTTOM_MODE_GROVE_SPLIT, PORT_BOTTOM_MODE_PANORAMA};
    for (int mi = 0; mi < 2; mi++) {
        PortBottomStateSetScreenMode(state, hudModes[mi]);
        PortBottomLayout layout;
        PortBottomGetLayout(PortBottomResolveView(state), false, false, true, &layout);

        PortBottomRect prevR;
        PortBottomRect nextR;
        PortBottomRect iconR;
        PortBottomRect radioR;
        CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_PREV, &prevR));
        CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_NEXT, &nextR));
        CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_ICON, &iconR));
        CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_RADIO_CARD, &radioR));

        PortBottomTouchDown(state, (prevR.x0 + prevR.x1) / 2, (prevR.y0 + prevR.y1) / 2, 0.0f, 1.0f);
        CHECK(PortBottomTouchUp(state, (prevR.x0 + prevR.x1) / 2, (prevR.y0 + prevR.y1) / 2) ==
              PORT_BOTTOM_ACT_WEAPON_PREV);
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

        PortBottomTouchDown(state, (nextR.x0 + nextR.x1) / 2, (nextR.y0 + nextR.y1) / 2, 0.0f, 1.0f);
        CHECK(PortBottomTouchUp(state, (nextR.x0 + nextR.x1) / 2, (nextR.y0 + nextR.y1) / 2) ==
              PORT_BOTTOM_ACT_WEAPON_NEXT);
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

        PortBottomTouchDown(state, (iconR.x0 + iconR.x1) / 2, (iconR.y0 + iconR.y1) / 2, 0.0f, 1.0f);
        PortBottomAction openWpn = PortBottomTouchUp(state, (iconR.x0 + iconR.x1) / 2, (iconR.y0 + iconR.y1) / 2);
        CHECK(openWpn == PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER);
        CHECK(PortBottomApplyStateAction(state, openWpn));
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_WEAPONS);

        // Dragging across the open weapon picker must not pan map or emit a map tap.
        PortBottomPickerLayout wpnPicker;
        CHECK(PortBottomBuildActivePickerLayout(state, &wpnPicker));
        const int t0x = (wpnPicker.tiles[0].rect.x0 + wpnPicker.tiles[0].rect.x1) / 2;
        const int t0y = (wpnPicker.tiles[0].rect.y0 + wpnPicker.tiles[0].rect.y1) / 2;
        const int t3x = (wpnPicker.tiles[3].rect.x0 + wpnPicker.tiles[3].rect.x1) / 2;
        const int t3y = (wpnPicker.tiles[3].rect.y0 + wpnPicker.tiles[3].rect.y1) / 2;
        PortBottomTouchDown(state, t0x, t0y, 0.0f, 1.0f);
        PortBottomTouchMove(state, t3x, t3y, 0.0f, 1.0f);
        CHECK(!state.draggingMap);
        CHECK(state.followPlayer);
        CHECK(state.rotateWithCamera);
        CHECK(fabsf(state.mapOriginX - 100.0f) < 0.001f);
        CHECK(fabsf(state.mapOriginY - (-200.0f)) < 0.001f);
        CHECK(PortBottomTouchUp(state, t3x, t3y) == PORT_BOTTOM_ACT_NONE);
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_WEAPONS);

        // Tapping a gap inside the overlay produces no map tap and keeps overlay open.
        const int gapX = (wpnPicker.tiles[0].rect.x1 + wpnPicker.tiles[1].rect.x0) / 2;
        PortBottomTouchDown(state, gapX, t0y, 0.0f, 1.0f);
        CHECK(PortBottomTouchUp(state, gapX, t0y) == PORT_BOTTOM_ACT_NONE);
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_WEAPONS);

        // Tapping tile 3 (slot 4) selects slot 4 and closes overlay on apply.
        PortBottomTouchDown(state, t3x, t3y, 0.0f, 1.0f);
        PortBottomAction pickWpn = PortBottomTouchUp(state, t3x, t3y);
        CHECK(pickWpn == PORT_BOTTOM_ACT_SELECT_WEAPON_SLOT);
        CHECK(state.pendingSelectionValue == 4);
        CHECK(PortBottomApplyStateAction(state, pickWpn));
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

        // Tapping radio card opens radio picker, selecting station 6 updates station and closes.
        PortBottomTouchDown(state, (radioR.x0 + radioR.x1) / 2, (radioR.y0 + radioR.y1) / 2, 0.0f, 1.0f);
        PortBottomAction openRad = PortBottomTouchUp(state, (radioR.x0 + radioR.x1) / 2, (radioR.y0 + radioR.y1) / 2);
        CHECK(openRad == PORT_BOTTOM_ACT_OPEN_RADIO_PICKER);
        CHECK(PortBottomApplyStateAction(state, openRad));
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_RADIO);

        PortBottomPickerLayout radPicker;
        CHECK(PortBottomBuildActivePickerLayout(state, &radPicker));
        const int r5x = (radPicker.tiles[5].rect.x0 + radPicker.tiles[5].rect.x1) / 2;
        const int r5y = (radPicker.tiles[5].rect.y0 + radPicker.tiles[5].rect.y1) / 2;
        PortBottomTouchDown(state, r5x, r5y, 0.0f, 1.0f);
        PortBottomAction pickRad = PortBottomTouchUp(state, r5x, r5y);
        CHECK(pickRad == PORT_BOTTOM_ACT_SELECT_RADIO_STATION);
        CHECK(state.pendingSelectionValue == 6);
        CHECK(PortBottomApplyStateAction(state, pickRad));
        CHECK(state.activeRadioStation == 6);
        CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);
    }

    // FULL_MAP mini-pills open overlays without dropping waypoints, and CLOSE dismisses cleanly.
    PortBottomStateSetScreenMode(state, PORT_BOTTOM_MODE_FULL_MAP);
    PortBottomTouchDown(state, 292, 24, 0.0f, 1.0f);
    PortBottomAction fullOpenWpn = PortBottomTouchUp(state, 292, 24);
    CHECK(fullOpenWpn == PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER);
    CHECK(PortBottomApplyStateAction(state, fullOpenWpn));
    PortBottomTouchDown(state, 285, 13, 0.0f, 1.0f);
    PortBottomAction closeAct = PortBottomTouchUp(state, 285, 13);
    CHECK(closeAct == PORT_BOTTOM_ACT_CLOSE_PICKER);
    CHECK(PortBottomApplyStateAction(state, closeAct));
    CHECK(state.overlayMode == PORT_BOTTOM_OVERLAY_NONE);

    // On foot in FULL_MAP, RAD pill area falls through to map tap cleanly.
    state.radioTunable = false;
    PortBottomTouchDown(state, 252, 24, 0.0f, 1.0f);
    CHECK(PortBottomTouchUp(state, 252, 24) == PORT_BOTTOM_ACT_MAP_TAP);
}

void CheckMapMiniPillNonOverlapMatrix()
{
    const PortBottomUiView mapViews[2] = {PORT_BOTTOM_VIEW_FULL_MAP, PORT_BOTTOM_VIEW_EXPANDED_MAP};
    for (int vi = 0; vi < 2; vi++) {
        const PortBottomUiView view = mapViews[vi];
        const PortBottomRect horizonCard =
            (view == PORT_BOTTOM_VIEW_FULL_MAP) ? MakeRect(218, 165, 309, 229) : MakeRect(218, 136, 309, 198);
        const PortBottomRect interiorBadge =
            (view == PORT_BOTTOM_VIEW_FULL_MAP) ? MakeRect(248, 213, 314, 231) : MakeRect(248, 184, 314, 202);

        for (int d = 0; d < 2; d++) {
            const bool diag = d != 0;
            const int expectedY0 = diag ? 42 : 10;
            const int expectedY1 = expectedY0 + 28;
            const PortBottomRect altCard =
                (view == PORT_BOTTOM_VIEW_FULL_MAP) ? MakeRect(287, diag ? 74 : 40, 309, 218)
                                                    : MakeRect(287, diag ? 74 : 40, 309, 190);

            for (int wp = 0; wp < 2; wp++) {
                const bool waypoint = wp != 0;
                for (int rad = 0; rad < 2; rad++) {
                    const bool tunable = rad != 0;
                    PortBottomLayout layout;
                    PortBottomGetLayout(view, diag, waypoint, tunable, &layout);

                    PortBottomRect wpnRect;
                    CHECK(PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, &wpnRect));
                    CHECK(RectEquals(wpnRect, 274, expectedY0, 310, expectedY1));

                    PortBottomRect radRect;
                    const bool hasRad = PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_RADIO, &radRect);
                    CHECK(hasRad == tunable);
                    if (hasRad) {
                        CHECK(RectEquals(radRect, 234, expectedY0, 270, expectedY1));
                        CHECK(!RectsOverlap(radRect, wpnRect));
                    }

                    PortBottomRect clearance;
                    CHECK(PortBottomComputeMapPickerClearance(layout, &clearance));
                    CHECK(RectEquals(clearance, tunable ? 234 : 274, expectedY0, 310, expectedY1));

                    // Non-overlap with DIAG, bottom zoom pill/footer, horizon card, altimeter, interior badge, and scrim.
                    PortBottomRect diagRect;
                    if (PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_DIAG, &diagRect))
                        CHECK(!RectsOverlap(clearance, diagRect));
                    CHECK(!RectsOverlap(clearance, layout.footerRect));
                    CHECK(!RectsOverlap(clearance, horizonCard));
                    CHECK(!RectsOverlap(clearance, altCard));
                    CHECK(!RectsOverlap(clearance, interiorBadge));

                    if (view == PORT_BOTTOM_VIEW_FULL_MAP) {
                        const PortBottomRect worstScrim =
                            MakeRect(11, 10, layout.districtX + layout.districtMaxWidth + 8, layout.rangeY + 14);
                        CHECK(!RectsOverlap(clearance, worstScrim));
                    }

                    // Registering mini-pill clearance pushes top-right compass North cleanly below pills.
                    PortBottomRect overlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
                    int count = 0;
                    if (diag)
                        overlays[count++] = diagRect;
                    overlays[count++] = clearance;
                    PortBottomSetMapOverlayClearance(count, overlays);
                    float nx = 290.0f;
                    float ny = 8.0f;
                    uint8_t alpha = 0;
                    PortBottomApplyActiveNorthClearance(layout.mapViewport, 6.0f, &nx, &ny, &alpha);
                    CHECK(ny >= (float)expectedY1 + 8.0f - 0.01f);
                    CHECK(alpha == 255);
                    PortBottomSetMapOverlayClearance(0, NULL);
                }
            }
        }
    }
}

void CheckPixelFontTierCompliance()
{
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_HEADER_SX, PORT_PICKER_FONT_HEADER_SY, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_SUBHEADER_SX, PORT_PICKER_FONT_SUBHEADER_SY, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_PILL_SX, PORT_PICKER_FONT_PILL_SY, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, 1.0f) == 0);
    CHECK(PortPixelFontSelectTier(true, 0.0f, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                  1.0f) == 0);
}

void CheckFingerprintAndThrottleWakeup()
{
    PortBottomThrottleState throttle;
    PortBottomThrottleReset(throttle);

    PortBottomRenderFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.screenMode = PORT_BOTTOM_MODE_FULL_MAP;
    fp.view = PORT_BOTTOM_VIEW_FULL_MAP;
    fp.bottomOutputActive = true;
    fp.hasPlayerPed = true;
    fp.mapRangeMeters = 180;
    fp.carriedWeaponMask = 0x0005u;
    fp.activeWeaponSlot = 0;
    fp.activeRadioStation = PORT_RADIO_STATION_OFF;
    fp.pressedPickerValue = -1;
    fp.overlayMode = PORT_BOTTOM_OVERLAY_NONE;

    // Initial two frames populate both buffers then throttle skips idle frames.
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Entering a vehicle toggles radioTunable and wakes immediately to show RAD mini-pill.
    fp.radioTunable = true;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Opening Weapon Picker wakes immediately and stays static without periodic map idle redraws.
    fp.overlayMode = PORT_BOTTOM_OVERLAY_WEAPONS;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    for (int i = 0; i < 40; i++)
        CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Pressing a tile, changing inventory mask/ammo hash, or changing active slot wakes immediately.
    fp.pressedPickerValue = 2;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.pressedPickerValue = -1;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.carriedWeaponMask = 0x0015u;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.weaponInventoryHash = 0xdeadbeefu;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.activeWeaponSlot = 4;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Switching to Radio Picker and changing station wakes immediately.
    fp.overlayMode = PORT_BOTTOM_OVERLAY_RADIO;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.activeRadioStation = 6;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    fp.hasUserTracks = true;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));

    // Closing drawer wakes immediately back to map rendering.
    fp.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(PortBottomShouldRender(throttle, false, fp));
    CHECK(!PortBottomShouldRender(throttle, false, fp));
}

}  // namespace

int main()
{
    CheckAdaptiveWeaponPickerGrids();
    CheckRadioPickerGridAndUserTrackModes();
    CheckEmptyAndIdleUnobtrusiveness();
    CheckAutoDismissTransitions();
    CheckTouchFlowsAndMapIsolation();
    CheckMapMiniPillNonOverlapMatrix();
    CheckPixelFontTierCompliance();
    CheckFingerprintAndThrottleWakeup();
    printf(failures ? "FAIL %d\n" : "PASS bottom_pickers_3ds\n", failures);
    return failures ? 1 : 0;
}
