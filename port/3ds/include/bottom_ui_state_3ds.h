#ifndef GTASA_3DS_BOTTOM_UI_STATE_H
#define GTASA_3DS_BOTTOM_UI_STATE_H

#include <stdint.h>

const int PORT_BOTTOM_SCREEN_WIDTH = 320;
const int PORT_BOTTOM_SCREEN_HEIGHT = 240;

const float PORT_BOTTOM_MAP_MIN_RANGE = 120.0f;
const float PORT_BOTTOM_MAP_MAX_RANGE = 900.0f;
const float PORT_BOTTOM_MAP_DEFAULT_RANGE = 180.0f;
const float PORT_BOTTOM_WORLD_HALF_SIZE = 3000.0f;
const int PORT_BOTTOM_DRAG_THRESHOLD_SQ = 25;
const int PORT_BOTTOM_WAYPOINT_HIT_RADIUS_SQ = 256;
const int PORT_BOTTOM_MAX_BUTTONS = 12;
const int PORT_BOTTOM_WANTED_STARS = 6;
const int PORT_BOTTOM_STEREO_IDLE_FRAMES = 6;
const int PORT_BOTTOM_STEREO_DOUBLE_BUFFER_FRAMES = 2;

enum PortBottomScreenMode {
    PORT_BOTTOM_MODE_FULL_MAP = 0,
    PORT_BOTTOM_MODE_GROVE_SPLIT = 1,
    PORT_BOTTOM_MODE_PANORAMA = 2,
    PORT_BOTTOM_MODE_OFF = 3
};

enum PortBottomTopHudMode {
    PORT_TOP_HUD_AUTO = 0,
    PORT_TOP_HUD_FULL = 1,
    PORT_TOP_HUD_MINIMAL = 2
};

enum PortBottomUiView {
    PORT_BOTTOM_VIEW_NONE = 0,
    PORT_BOTTOM_VIEW_PAUSE_OR_CUTSCENE,
    PORT_BOTTOM_VIEW_FULL_MAP,
    PORT_BOTTOM_VIEW_GROVE_SPLIT,
    PORT_BOTTOM_VIEW_PANORAMA,
    PORT_BOTTOM_VIEW_EXPANDED_MAP
};

enum PortBottomHitId {
    PORT_BOTTOM_HIT_NONE = 0,
    PORT_BOTTOM_HIT_MAP_VIEWPORT,
    PORT_BOTTOM_HIT_ZOOM_OUT,
    PORT_BOTTOM_HIT_ZOOM_IN,
    PORT_BOTTOM_HIT_CENTER,
    PORT_BOTTOM_HIT_FULL_TOGGLE,
    PORT_BOTTOM_HIT_CLEAR_WP,
    PORT_BOTTOM_HIT_WEAPON_PREV,
    PORT_BOTTOM_HIT_WEAPON_NEXT,
    PORT_BOTTOM_HIT_WEAPON_ICON,
    PORT_BOTTOM_HIT_RADIO_CARD,
    PORT_BOTTOM_HIT_DIAG,
    PORT_BOTTOM_HIT_DIAG_EXIT
};

enum PortBottomAction {
    PORT_BOTTOM_ACT_NONE = 0,
    PORT_BOTTOM_ACT_MAP_TAP,
    PORT_BOTTOM_ACT_ZOOM_OUT,
    PORT_BOTTOM_ACT_ZOOM_IN,
    PORT_BOTTOM_ACT_CENTER,
    PORT_BOTTOM_ACT_TOGGLE_FULL,
    PORT_BOTTOM_ACT_CLEAR_WP,
    PORT_BOTTOM_ACT_WEAPON_PREV,
    PORT_BOTTOM_ACT_WEAPON_NEXT,
    PORT_BOTTOM_ACT_RADIO_NEXT,
    PORT_BOTTOM_ACT_OPEN_DIAG,
    PORT_BOTTOM_ACT_EXIT_DIAG
};

struct PortBottomRect {
    int x0;
    int y0;
    int x1;
    int y1;
};

struct PortBottomButton {
    PortBottomHitId id;
    PortBottomRect rect;
    bool overlayOnMap;
    bool enabled;
};

struct PortBottomLayout {
    PortBottomUiView view;
    bool hasMap;
    bool hasHud;
    bool hasHeader;
    bool hasFooter;
    bool hasFloatingPill;
    PortBottomRect headerRect;
    PortBottomRect mapViewport;
    PortBottomRect footerRect;
    PortBottomRect statusPanel;
    PortBottomRect weaponIconRect;
    PortBottomRect healthBar;
    PortBottomRect armourBar;
    PortBottomRect oxygenBar;
    PortBottomRect clockRect;
    PortBottomRect cashRect;
    PortBottomRect radioRect;
    int districtX;
    int districtY;
    int districtMaxWidth;
    int rangeX;
    int rangeY;
    bool rangeRightAlign;
    int rangeMaxWidth;
    int starCenterX[PORT_BOTTOM_WANTED_STARS];
    int starY;
    int radioSingleCenterX;
    int radioSingleY;
    int radioLine1X;
    int radioLine1Y;
    int radioLine2X;
    int radioLine2Y;
    int radioMaxWidth;
    PortBottomButton buttons[PORT_BOTTOM_MAX_BUTTONS];
    int buttonCount;
};

struct PortBottomUiState {
    int screenMode;
    int topHudMode;
    bool gameplayStarted;
    bool inGameplayScene;
    bool diagCompiled;
    bool diagActive;
    bool fullMapOverride;
    bool waypointActive;
    bool radioTunable;

    float mapRange;
    float mapOriginX;
    float mapOriginY;
    bool followPlayer;
    bool rotateWithCamera;

    bool pointerDown;
    PortBottomHitId pressedHit;
    int startX;
    int startY;
    int lastX;
    int lastY;
    bool draggingMap;
    int releaseX;
    int releaseY;
    uint32_t touchActionCounter;
};

struct PortBottomStereoFingerprint {
    int screenMode;
    int view;
    bool bottomOutputActive;
    bool hasPlayerPed;
    bool pointerDown;
    uint32_t touchActionCounter;
    int mapOriginX4m;
    int mapOriginY4m;
    int heading3Deg;
    int mapRangeMeters;
    bool followPlayer;
    bool rotateWithCamera;
    bool waypointActive;
    int topHudMode;
    uint32_t zoneNameHash;
    int weaponType;
    int ammoTotal;
    int ammoInClip;
    int health;
    int armour;
    int breathScaled;
    int cash;
    int clockMinutePacked;
    int wantedLevelPacked;
    int radioStatePacked;
    int lowHealthFlash;
    int wantedFlash;
};

struct PortBottomStereoThrottleState {
    bool initialized;
    PortBottomStereoFingerprint lastFingerprint;
    int idleCounter;
    int redrawFrames;
};

void PortBottomStateInit(PortBottomUiState &state, bool diagCompiled);
int PortBottomClampScreenMode(int mode);
int PortBottomClampTopHudMode(int mode);
float PortBottomClampRange(float range);
float PortBottomClampWorldCoord(float coord);
float PortBottomStepZoom(float current, int delta);

void PortBottomStateSetScreenMode(PortBottomUiState &state, int mode);
void PortBottomStateSetTopHudMode(PortBottomUiState &state, int mode);
PortBottomUiView PortBottomResolveView(const PortBottomUiState &state);
bool PortBottomViewHasMap(PortBottomUiView view);
bool PortBottomViewHasHud(PortBottomUiView view);
bool PortBottomWantsGpuOutput(const PortBottomUiState &state);
bool PortBottomWantsDiagConsole(const PortBottomUiState &state);
bool PortBottomIsMapHudSplitActive(const PortBottomUiState &state);
bool PortBottomShouldHideTopRadar(const PortBottomUiState &state);
bool PortBottomShouldHideTopStats(const PortBottomUiState &state);

PortBottomRect PortBottomDiagExitRect();
bool PortBottomRectContains(const PortBottomRect &rect, int x, int y);
void PortBottomGetLayout(PortBottomUiView view, bool diagCompiled, bool waypointActive, bool radioTunable,
                         PortBottomLayout *outLayout);
PortBottomHitId PortBottomHitTest(PortBottomUiView view, bool diagCompiled, bool waypointActive, bool radioTunable, int x,
                                  int y);
bool PortBottomFindButtonRect(const PortBottomLayout &layout, PortBottomHitId id, PortBottomRect *outRect);

void PortBottomWorldToScreen(const PortBottomRect &viewport, float originX, float originY, float range, float sinHeading,
                             float cosHeading, float worldX, float worldY, float *outScreenX, float *outScreenY);
void PortBottomScreenToWorld(const PortBottomRect &viewport, float originX, float originY, float range, float sinHeading,
                             float cosHeading, float screenX, float screenY, float *outWorldX, float *outWorldY);
void PortBottomApplyMapPan(PortBottomUiState &state, const PortBottomRect &viewport, float sinHeading, float cosHeading,
                           int deltaScreenX, int deltaScreenY);

void PortBottomTouchDown(PortBottomUiState &state, int x, int y, float sinHeading, float cosHeading);
void PortBottomTouchMove(PortBottomUiState &state, int x, int y, float sinHeading, float cosHeading);
PortBottomAction PortBottomTouchUp(PortBottomUiState &state, int x, int y);
void PortBottomTouchCancel(PortBottomUiState &state);
bool PortBottomApplyStateAction(PortBottomUiState &state, PortBottomAction action);

int PortBottomQuantizeMapCoord4m(float coord);
int PortBottomQuantizeHeading3Deg(float headingRad, bool rotateWithCamera);
void PortBottomStereoThrottleReset(PortBottomStereoThrottleState &throttle);
bool PortBottomStereoFingerprintEqual(const PortBottomStereoFingerprint &a, const PortBottomStereoFingerprint &b);
bool PortBottomStereoShouldRender(PortBottomStereoThrottleState &throttle, bool stereoActive,
                                  const PortBottomStereoFingerprint &fp);

#endif
