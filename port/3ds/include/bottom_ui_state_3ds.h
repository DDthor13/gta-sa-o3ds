#ifndef GTASA_3DS_BOTTOM_UI_STATE_H
#define GTASA_3DS_BOTTOM_UI_STATE_H

#include <stdint.h>

#include "bottom_pickers_3ds.h"
#include "touch_sticks_3ds.h"

const float PORT_BOTTOM_MAP_MIN_RANGE = 120.0f;
const float PORT_BOTTOM_MAP_MAX_RANGE = 900.0f;
const float PORT_BOTTOM_MAP_DEFAULT_RANGE = 380.0f;
const float PORT_BOTTOM_WORLD_HALF_SIZE = 3000.0f;
const int PORT_BOTTOM_DRAG_THRESHOLD_SQ = 25;
const int PORT_BOTTOM_WAYPOINT_HIT_RADIUS_SQ = 256;
const int PORT_BOTTOM_MAX_BUTTONS = 16;
const int PORT_BOTTOM_WANTED_STARS = 6;
const int PORT_BOTTOM_STEREO_IDLE_FRAMES = 6;
const int PORT_BOTTOM_2D_MAP_IDLE_FRAMES = 12;
const int PORT_BOTTOM_DOUBLE_BUFFER_FRAMES = 2;
const int PORT_BOTTOM_MAX_MAP_OVERLAYS = 6;

enum PortBottomScreenMode {
    PORT_BOTTOM_MODE_FULL_MAP = 0,
    PORT_BOTTOM_MODE_GROVE_SPLIT = 1,
    PORT_BOTTOM_MODE_PANORAMA = 2,
    PORT_BOTTOM_MODE_OFF = 3,
    PORT_BOTTOM_MODE_TOUCH_STICKS = 4,
    PORT_BOTTOM_MODE_COUNT = 5
};

enum PortBottomTopHudMode {
    PORT_TOP_HUD_AUTO = 0,
    PORT_TOP_HUD_FULL = 1,
    PORT_TOP_HUD_MINIMAL = 2
};

enum PortBottomUiView {
    PORT_BOTTOM_VIEW_NONE = 0,
    PORT_BOTTOM_VIEW_IDLE,
    PORT_BOTTOM_VIEW_MENU,
    PORT_BOTTOM_VIEW_FULL_MAP,
    PORT_BOTTOM_VIEW_GROVE_SPLIT,
    PORT_BOTTOM_VIEW_PANORAMA,
    PORT_BOTTOM_VIEW_EXPANDED_MAP,
    PORT_BOTTOM_VIEW_TOUCH_STICKS,
    PORT_BOTTOM_VIEW_POOL
};

enum PortBottomAircraftTelemetryMode {
    PORT_AIRCRAFT_TELEMETRY_NONE = 0,
    PORT_AIRCRAFT_TELEMETRY_ALTITUDE_ONLY = 1,
    PORT_AIRCRAFT_TELEMETRY_FULL = 2
};

enum PortBottomLandingGearState {
    PORT_LANDING_GEAR_NONE = 0,
    PORT_LANDING_GEAR_DOWN = 1,
    PORT_LANDING_GEAR_TRANSIT = 2,
    PORT_LANDING_GEAR_UP = 3
};

enum PortBottomMenuBadge {
    PORT_MENU_BADGE_NONE = 0,
    PORT_MENU_BADGE_RESTART = 1 << 0,
    PORT_MENU_BADGE_20FPS = 1 << 1,
    PORT_MENU_BADGE_2D_ONLY = 1 << 2,
    PORT_MENU_BADGE_CUSTOM_BUILD = 1 << 3
};

enum PortBottomMenuItemId {
    PORT_MENU_ITEM_NONE = 0,
    PORT_MENU_ITEM_MAIN_START_GAME,
    PORT_MENU_ITEM_MAIN_OPTIONS,
    PORT_MENU_ITEM_MAIN_QUIT,
    PORT_MENU_ITEM_MAIN_UPDATE_AVAILABLE,
    PORT_MENU_ITEM_PAUSE_RESUME,
    PORT_MENU_ITEM_PAUSE_GAME,
    PORT_MENU_ITEM_PAUSE_MAP,
    PORT_MENU_ITEM_PAUSE_STATS,
    PORT_MENU_ITEM_PAUSE_BRIEF,
    PORT_MENU_ITEM_PAUSE_OPTIONS,
    PORT_MENU_ITEM_PAUSE_CHEATS,
    PORT_MENU_ITEM_PAUSE_QUIT,
    PORT_MENU_ITEM_OPT_CONTROLS,
    PORT_MENU_ITEM_OPT_AUDIO,
    PORT_MENU_ITEM_OPT_DISPLAY,
    PORT_MENU_ITEM_OPT_GRAPHICS,
    PORT_MENU_ITEM_OPT_LANGUAGE,
    PORT_MENU_ITEM_OPT_CHECK_UPDATES,
    PORT_MENU_ITEM_DISPLAY_TOP_BRIGHTNESS,
    PORT_MENU_ITEM_DISPLAY_BOTTOM_BRIGHTNESS,
    PORT_MENU_ITEM_DISPLAY_LEGEND,
    PORT_MENU_ITEM_DISPLAY_RADAR_MODE,
    PORT_MENU_ITEM_DISPLAY_HUD_MODE,
    PORT_MENU_ITEM_DISPLAY_SUBTITLES,
    PORT_MENU_ITEM_DISPLAY_GALLERY,
    PORT_MENU_ITEM_DISPLAY_DEFAULTS,
    PORT_MENU_ITEM_ADV_DRAW_DISTANCE,
    PORT_MENU_ITEM_ADV_FRAME_LIMITER,
    PORT_MENU_ITEM_ADV_FX_QUALITY,
    PORT_MENU_ITEM_ADV_STEREO_3D,
    PORT_MENU_ITEM_ADV_FPS_COUNTER,
    PORT_MENU_ITEM_ADV_VISUAL_EFFECTS,
    PORT_MENU_ITEM_GRAPHICS_DEFAULTS,
    PORT_MENU_ITEM_VFX_BLOOM,
    PORT_MENU_ITEM_VFX_SHADOWS,
    PORT_MENU_ITEM_VFX_PLAYER_SHADOW,
    PORT_MENU_ITEM_VFX_PED_FRAG_LIGHT,
    PORT_MENU_ITEM_VFX_STENCIL_SHADOWS,
    PORT_MENU_ITEM_VFX_WORLD_REFLECTIONS,
    PORT_MENU_ITEM_VFX_HQ_TEXTURES,
    PORT_MENU_ITEM_VFX_GPU_SKINNING,
    PORT_MENU_ITEM_VFX_BOTTOM_SCREEN,
    PORT_MENU_ITEM_VFX_TOP_HUD,
    PORT_MENU_ITEM_VFX_TOP_2D_MODE,
    PORT_MENU_ITEM_AUDIO_MUSIC_VOL,
    PORT_MENU_ITEM_AUDIO_SFX_VOL,
    PORT_MENU_ITEM_AUDIO_RADIO_EQ,
    PORT_MENU_ITEM_AUDIO_AUTO_TUNE,
    PORT_MENU_ITEM_AUDIO_USER_TRACKS,
    PORT_MENU_ITEM_AUDIO_RADIO_STATION,
    PORT_MENU_ITEM_AUDIO_DEFAULTS,
    PORT_MENU_ITEM_USER_PLAY_MODE,
    PORT_MENU_ITEM_USER_AUTO_SCAN,
    PORT_MENU_ITEM_USER_SCAN,
    PORT_MENU_ITEM_CTRL_VIEW,
    PORT_MENU_ITEM_CTRL_JOYPAD,
    PORT_MENU_ITEM_CTRL_DEFAULTS,
    PORT_MENU_ITEM_CTRL_REDEFINE_FOOT,
    PORT_MENU_ITEM_CTRL_REDEFINE_CAR,
    PORT_MENU_ITEM_CTRL_REDEFINE_LIST,
    PORT_MENU_ITEM_CTRL_CPAD_SENS,
    PORT_MENU_ITEM_CTRL_CSTICK_SENS,
    PORT_MENU_ITEM_CTRL_CSTICK_DEADZONE,
    PORT_MENU_ITEM_CTRL_STICK_CURVE,
    PORT_MENU_ITEM_CTRL_GYRO_AIM,
    PORT_MENU_ITEM_CTRL_GYRO_SENS,
    PORT_MENU_ITEM_CTRL_GYRO_LOCK_BREAK,
    PORT_MENU_ITEM_CTRL_GYRO_CALIBRATE,
    PORT_MENU_ITEM_CTRL_BUTTON_MAP,
    PORT_MENU_ITEM_CTRL_STICK_MAP,
    PORT_MENU_ITEM_CTRL_BUTTON_ROW,
    PORT_MENU_ITEM_CTRL_STICK_PRESET,
    PORT_MENU_ITEM_CTRL_STICK_AXIS,
    PORT_MENU_ITEM_CTRL_STICK_INVERT,
    PORT_MENU_ITEM_CTRL_STICK_DEFAULTS,
    PORT_MENU_ITEM_GAME_NEW,
    PORT_MENU_ITEM_GAME_LOAD,
    PORT_MENU_ITEM_GAME_DELETE,
    PORT_MENU_ITEM_GAME_SLOTS,
    PORT_MENU_ITEM_SCREEN_MAP,
    PORT_MENU_ITEM_SCREEN_STATS,
    PORT_MENU_ITEM_SCREEN_BRIEF,
    PORT_MENU_ITEM_SCREEN_LANGUAGE,
    PORT_MENU_ITEM_SCREEN_UPDATE,
    PORT_MENU_ITEM_CONFIRM_DIALOG,
    PORT_MENU_ITEM_BACK_GENERIC
};

struct PortBottomMenuDescription {
    bool hasContent;
    const char *screenTitle;
    const char *optionTitle;
    const char *body;
    const char *warning;
    uint32_t badges;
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
    PORT_BOTTOM_HIT_DIAG_EXIT,
    PORT_BOTTOM_HIT_QUICK_WEAPONS,
    PORT_BOTTOM_HIT_QUICK_RADIO,
    PORT_BOTTOM_HIT_PICKER_TILE,
    PORT_BOTTOM_HIT_PICKER_CLOSE,
    PORT_BOTTOM_HIT_TOUCH_STICK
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
    PORT_BOTTOM_ACT_EXIT_DIAG,
    PORT_BOTTOM_ACT_OPEN_WEAPON_PICKER,
    PORT_BOTTOM_ACT_OPEN_RADIO_PICKER,
    PORT_BOTTOM_ACT_SELECT_WEAPON_SLOT,
    PORT_BOTTOM_ACT_SELECT_RADIO_STATION,
    PORT_BOTTOM_ACT_CLOSE_PICKER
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
    // Stars per row, with later rows drawn starRowStep pixels lower.
    int starsPerRow;
    int starRowStep;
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
    bool inMenu;
    bool inGameplayScene;
    bool poolActive;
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

    PortBottomOverlayMode overlayMode;
    int pendingSelectionValue;
    uint16_t carriedWeaponMask;
    int activeWeaponSlot;
    int activeRadioStation;
    bool hasUserTracks;
    int pressedPickerValue;
    // Stick that owns the current touch until release.
    PortTouchStick touchStick;
};

struct PortBottomRenderFingerprint {
    bool stereoActive;
    int screenMode;
    int view;
    bool bottomOutputActive;
    bool diagCompiled;
    bool diagButtonActive;
    bool hasPlayerPed;
    bool inInterior;
    bool pointerDown;
    uint32_t touchActionCounter;
    int mapOriginXQ;
    int mapOriginYQ;
    int headingQ;
    int playerHeadingQ;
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
    int menuScreen;
    int menuOption;
    int menuItemId;
    bool menuMain;
    int updateState;
    bool updateCustom;
    bool updateIsCia;
    uint32_t updateProgress;
    uint32_t updateTextHash;
    int aircraftTelemetryMode;
    int altitudeQ;
    int pitchQ;
    int rollQ;
    int airspeedQ;
    int landingGearState;
    int overlayMode;
    uint16_t carriedWeaponMask;
    int activeWeaponSlot;
    int activeRadioStation;
    bool hasUserTracks;
    int pressedPickerValue;
    uint32_t weaponInventoryHash;
    bool radioTunable;
    uint32_t poolHash;
};

struct PortBottomThrottleState {
    bool initialized;
    PortBottomRenderFingerprint lastFingerprint;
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
PortBottomOverlayMode PortBottomResolveOverlay(const PortBottomUiState &state);
void PortBottomSanitizeOverlay(PortBottomUiState &state);
bool PortBottomBuildActivePickerLayout(const PortBottomUiState &state, PortBottomPickerLayout *outLayout);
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
bool PortBottomComputeMapPickerClearance(const PortBottomLayout &layout, PortBottomRect *outRect);
// Aircraft altimeter and horizon card rectangles inside a view's map.
bool PortBottomGetAircraftCardRects(PortBottomUiView view, bool diagCompiled, PortBottomRect *outAlt,
                                    PortBottomRect *outHorizon);

void PortBottomSetLiveOrigin(PortBottomUiState &state, float worldX, float worldY);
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
// Return the stick held by touch, or none outside the touch stick view.
PortTouchStick PortBottomActiveTouchStick(const PortBottomUiState &state);
bool PortBottomApplyStateAction(PortBottomUiState &state, PortBottomAction action);

int PortBottomQuantizeMapCoord(float coord, bool stereoActive);
int PortBottomQuantizeHeading(float headingRad, bool rotateWithCamera, bool stereoActive);
int PortBottomQuantizeAltitude(float meters, bool stereoActive);
int PortBottomQuantizeAttitudeDeg(float degrees, bool stereoActive);
int PortBottomQuantizeAirspeed(float kmh, bool stereoActive);
void PortBottomThrottleReset(PortBottomThrottleState &throttle);
void PortBottomThrottleForceDirty(PortBottomThrottleState &throttle);
bool PortBottomFingerprintEqual(const PortBottomRenderFingerprint &a, const PortBottomRenderFingerprint &b);
bool PortBottomShouldRender(PortBottomThrottleState &throttle, bool stereoActive,
                            const PortBottomRenderFingerprint &fp);

void PortBottomGetMapBezelMetrics(PortBottomUiView view, float *outInsetPx, float *outCornerRadiusPx);
void PortBottomSetMapFrameStyle(float insetPx, float cornerRadiusPx);
void PortBottomGetMapFrameStyle(float *outInsetPx, float *outCornerRadiusPx);
bool PortBottomClampToRoundedRect(float dx, float dy, float halfW, float halfH, float radius, float *outX,
                                  float *outY);

void PortBottomSetMapOverlayClearance(int count, const PortBottomRect *rects);
void PortBottomAdjustCompassNorth(const PortBottomRect &viewport, float blipHalfSize, int overlayCount,
                                  const PortBottomRect *overlays, float *ioX, float *ioY, uint8_t *outAlpha);
void PortBottomApplyActiveNorthClearance(const PortBottomRect &viewport, float blipHalfSize, float *ioX, float *ioY,
                                         uint8_t *outAlpha);

void PortBottomDescribeMenuOption(PortBottomMenuItemId itemId, bool inMainMenu, bool customBranding,
                                  PortBottomMenuDescription *outDesc);
const char *PortBottomMenuBadgeLabel(PortBottomMenuBadge badge);
int PortBottomWrapText(const char *text, int maxCharsPerLine, int maxLines, char *outLines, int lineStride);

#endif
