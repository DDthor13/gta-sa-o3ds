// FAKEMATCH (#4979): PedIntelligence.h is read here only for its IL: with Timer.h after tag.h in the one
// precompiled header (#4885) this unit's callers of CTimer's inlines would otherwise wait on them to the end of the unit
#include "../Peds/PedIntelligence.h"
// Pad.h ahead of Frontend.h, against Android's order: with Frontend.h first, GETTIMEINMILLISECONDS's body (Frontend.h)
// sits below the precompiled CTimer::GetCurrentTimeInPauseMode in the file's own IL, so it waits to the end of the unit
// (docs/symptoms/2026-11-25-1428-*), and so do DrawContollerScreenExtraText and DisplayHelperText, which inline it. The
// original has both in place (57d8d0, 57e240). Pad.h, which the file uses (CPad), is read there for its IL: its CPad
// bodies ahead of Frontend.h are enough (#3751 fea). Which header gave the original's unit that IL isn't known
#include "../Core/Pad.h"
#include "Frontend.h"
#include "Menus.h"
#include "loadingscreen.h"  // Display > Other's Skip Intro row (#5683)
// the settings file's version (6), a const with no name. Defined before Camera.h, as the original's .rdata has it right
// before Camera.h's MAX_HORIZ_MOUSE_ACCEL, which comes before handlingMgr.h's constants (AudioEngine.h brings that): any
// other order leaves padding after the last of them before ControllerActionsAvailableOnFoot, and the data check of
// 84ee60 or 84eea0 (#383) fails
// real name unknown: named from its use: the first thing CMenuManager::SaveSettings writes (was unk_865588)
const int32 SETTINGS_FILE_VERSION = 6;
#include "../Core/Camera.h"
#include "../Audio/AudioEngine.h"
#include "../Audio/PC/GameAudioEvents.h"
#include "../Audio/RadioStations.h"  // LoadSettings's check of the radio station
#include "../Core/controllerconfig.h"
#include "../Core/Debug.h"
#include "../Core/FileMgr.h"
#include "../Core/Game.h"
#include "../Core/Stats.h"
#include "../Core/Timer.h"
#include "../Effects/fx.h"
#include "../Maths/Maths.h"
#include "../Renderer/font.h"
#include "hud_colour.h"
#include "hud.h"  // Display > Interface > Subtitles' settings
#include "../Renderer/PostEffects.h"
#include "../Renderer/sprite2d.h"
#include "../SaveLoad/pcsave.h"
#include "../Text/text.h"
#include "../Vehicles/Vehicle.h"
#include "../skeleton/skeleton.h"
#include "../win/win.h"
#include "../win/osw.h"
#include "../Core/Renderer.h"
#include "../Core/UserSettings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>

static bool8 GetFxaaSetting();  // the port's FXAA setting, for the Antialiasing setting (below)
int32 AntiAliasingInUse();  // the Antialiasing row's value in use (below)
bool ReadRegistryNumber(const char *name, int32 *value);  // osw.cpp's (osw_linux.cpp's): sa.ini's, by the registry's name
LONG WriteRegistryString(const char *name, const char *value);

#include "../Core/Main.h"

// The numbers left bare in this file (#4452) are the PC menus' layout: places and sizes on the DEFAULT_HUD_WIDTH x
// DEFAULT_HUD_HEIGHT screen that StretchX/StretchY scale (the redefine screen's box, titles and back button, its mouse
// areas), font scales, CRGBA components and full alpha, each used once or twice; Android's Frontend_PC.cpp writes
// them as literals too, so no name is known for them. Frontend.h names the ones the screens share (REDEFINE_*,
// HELPER_*, MENU_*). The GTA_FIXES and GTA_PORT blocks' numbers (frame limits, antialiasing levels, registry types, sa.ini's text since #5664)
// are explained where they are.



// the actions the redefine screens list, in order (CONT_*: rows of the controls list)
static const int ControllerActionsAvailableOnFoot[NUM_REDEFINE_FOOT_ACTIONS] = {CONT_FIRE,
                                                         CONT_NEXT_WEP,
                                                         CONT_PREV_WEP,
                                                         CONT_GROUP_CONTROL_FWD,
                                                         CONT_GROUP_CONTROL_BWD,
                                                         CONT_CONVERSATION_NO,
                                                         CONT_CONVERSATION_YES,
                                                         CONT_FORWARD,
                                                         CONT_BACKWARD,
                                                         CONT_LEFT,
                                                         CONT_RIGHT,
                                                         CONT_ZOOM_IN,
                                                         CONT_ZOOM_OUT,
                                                         CONT_VEHICLE_ENTER_EXIT,
                                                         CONT_CAMERA,
                                                         CONT_JUMPING,
                                                         CONT_SPRINT,
                                                         CONT_TARGET,
                                                         CONT_DUCK,
                                                         CONT_ANSWER_PHONE,
                                                         CONT_WALK,
                                                         CONT_LOOKBEHIND,
                                                         CONT_LOOKLEFT,
                                                         CONT_LOOKRIGHT,
                                                         CONT_1RST_PERSON_LOOK_UP,
                                                         CONT_1RST_PERSON_LOOK_DN,
                                                         CONT_CAM_CENTRE,
                                                         CONT_FIRE_ALT};

#ifdef PLATFORM_3DS
// Omit mouse look and user track skip from the 3DS vehicle controls list.
static const int ControllerActionsAvailableInCar[] = {CONT_FIRE,
                                                      CONT_FIRE_ALT,
                                                      CONT_FORWARD,
                                                      CONT_BACKWARD,
                                                      CONT_LEFT,
                                                      CONT_RIGHT,
                                                      CONT_UP,
                                                      CONT_DOWN,
                                                      CONT_VEHICLE_ENTER_EXIT,
                                                      CONT_CONVERSATION_YES,
                                                      CONT_CHANGE_RADIO_STATION_UP,
                                                      CONT_CHANGE_RADIO_STATION_DN,
                                                      CONT_HORN,
                                                      CONT_SUBMISSIONS,
                                                      CONT_CAMERA,
                                                      CONT_HANDBRAKE,
                                                      CONT_LOOKBEHIND,
                                                      CONT_LOOKLEFT,
                                                      CONT_LOOKRIGHT,
                                                      CONT_TURRETLEFT,
                                                      CONT_TURRETRIGHT,
                                                      CONT_TURRETUP,
                                                      CONT_TURRETDOWN};
#define PORT_REDEFINE_CAR_ACTIONS ((int)(sizeof(ControllerActionsAvailableInCar) / sizeof(ControllerActionsAvailableInCar[0])))
#else
static const int ControllerActionsAvailableInCar[NUM_REDEFINE_CAR_ACTIONS] = {CONT_FIRE,
                                                        CONT_FIRE_ALT,
                                                        CONT_FORWARD,
                                                        CONT_BACKWARD,
                                                        CONT_LEFT,
                                                        CONT_RIGHT,
                                                        CONT_UP,
                                                        CONT_DOWN,
                                                        CONT_VEHICLE_ENTER_EXIT,
                                                        CONT_CONVERSATION_YES,
                                                        CONT_CHANGE_RADIO_STATION_UP,
                                                        CONT_CHANGE_RADIO_STATION_DN,
                                                        CONT_RADIO_TRACK_SKIP,
                                                        CONT_HORN,
                                                        CONT_SUBMISSIONS,
                                                        CONT_CAMERA,
                                                        CONT_HANDBRAKE,
                                                        CONT_LOOKBEHIND,
                                                        CONT_MOUSELOOK,
                                                        CONT_LOOKLEFT,
                                                        CONT_LOOKRIGHT,
                                                        CONT_TURRETLEFT,
                                                        CONT_TURRETRIGHT,
                                                        CONT_TURRETUP,
                                                        CONT_TURRETDOWN};
#endif

// The PlayStation 2 menu style's Controller page (#5680, Frontend_PS2.cpp) names each pad button's actions as Controller
// Setup's lists do: the actions of the list on foot or in a vehicle, and each one's text (DrawControllerSetupScreen's)
const int *GetRedefineActions(bool8 bOnFoot, Int32 *pCount)
{
#ifdef PLATFORM_3DS
    *pCount = bOnFoot ? NUM_REDEFINE_FOOT_ACTIONS : PORT_REDEFINE_CAR_ACTIONS;
#else
    *pCount = bOnFoot ? NUM_REDEFINE_FOOT_ACTIONS : NUM_REDEFINE_CAR_ACTIONS;
#endif
    return bOnFoot ? ControllerActionsAvailableOnFoot : ControllerActionsAvailableInCar;
}

const char *GetControllerActionTextKey(Int32 Action, bool8 bOnFoot)
{
    static const char *const Keys[NUM_OF_CLASSIC_ACTIONS] = {
        "FEC_FIR", "FEC_FIA", "FEC_NWE", "FEC_PWE", "FEC_FOR", "FEC_BAC", "FEC_LEF", "FEC_RIG", "FEC_PLU", "FEC_PLD",
        "FEC_COY", "FEC_CON", "FEC_GPF", "FEC_GPB", "FEC_ZIN", "FEC_ZOT", "FEC_EEX", "FEC_RSC", "FEC_RSP", "FEC_RTS",
        "FEC_HRN", "FEC_SUB", "FEC_CMR", "FEC_JMP", "FEC_SPN", "FEC_HND", "FEC_TAR", "FEC_CRO", "FEC_ANS", "FEC_PDW",
        "FEC_TFL", "FEC_TFR", "FEC_TFU", "FEC_TFD", "FEC_LBA", "FEC_VML", "FEC_LOL", "FEC_LOR", "FEC_LDU", "FEC_LUD",
        NULL,      NULL,      "FEC_CEN",
    };
    if (!bOnFoot)
    {
        switch (Action)
        {
        case CONT_FORWARD:
            return "FEC_ACC";
        case CONT_BACKWARD:
            return "FEC_BRA";
        case CONT_CONVERSATION_YES:
            return "FEC_TSK";
        }
    }
    return Action >= 0 && Action < NUM_OF_CLASSIC_ACTIONS ? Keys[Action] : NULL;
}

// The binding behind a row of Controller Setup's lists (a CONT_* row, not an e_ControllerAction: DrawControllerBound's
// tables), for the PlayStation 2 menu style's Controller page (#5680): the action a pad's bindings are kept for, or -1
// where the row has none there. The pad's (m_ControlMethod's joypad) look left and right on foot
Int32 GetControllerActionOfRow(Int32 Row, bool8 bOnFoot)
{
    if (bOnFoot)
    {
        switch (Row)
        {
        case CONT_FIRE: return PED_FIREWEAPON;
        case CONT_FIRE_ALT: return PED_FIREWEAPON_ALT;
        case CONT_NEXT_WEP: return PED_CYCLE_WEAPON_RIGHT;
        case CONT_PREV_WEP: return PED_CYCLE_WEAPON_LEFT;
        case CONT_CONVERSATION_YES: return CONVERSATION_YES;
        case CONT_CONVERSATION_NO: return CONVERSATION_NO;
        case CONT_GROUP_CONTROL_FWD: return GROUP_CONTROL_FWD;
        case CONT_GROUP_CONTROL_BWD: return GROUP_CONTROL_BWD;
        case CONT_FORWARD: return GO_FORWARD;
        case CONT_BACKWARD: return GO_BACK;
        case CONT_LEFT: return GO_LEFT;
        case CONT_RIGHT: return GO_RIGHT;
        case CONT_ZOOM_IN: return PED_SNIPER_ZOOM_IN;
        case CONT_ZOOM_OUT: return PED_SNIPER_ZOOM_OUT;
        case CONT_VEHICLE_ENTER_EXIT: return VEHICLE_ENTER_EXIT;
        case CONT_CAMERA: return CAMERA_CHANGE_VIEW_ALL_SITUATIONS;
        case CONT_JUMPING: return PED_JUMPING;
        case CONT_SPRINT: return PED_SPRINT;
        case CONT_TARGET: return PED_LOCK_TARGET;
        case CONT_DUCK: return PED_DUCK;
        case CONT_ANSWER_PHONE: return PED_ANSWER_PHONE;
        case CONT_WALK: return PED_WALK;
        case CONT_LOOKBEHIND: return PED_LOOKBEHIND;
        case CONT_LOOKLEFT: return PED_1RST_PERSON_LOOK_LEFT;
        case CONT_LOOKRIGHT: return PED_1RST_PERSON_LOOK_RIGHT;
        case CONT_1RST_PERSON_LOOK_UP: return PED_1RST_PERSON_LOOK_UP;
        case CONT_1RST_PERSON_LOOK_DN: return PED_1RST_PERSON_LOOK_DOWN;
        case CONT_CAM_CENTRE: return PED_CENTER_CAMERA_BEHIND_PLAYER;
        }
        return -1;
    }
    switch (Row)
    {
    case CONT_FIRE: return VEHICLE_FIREWEAPON;
    case CONT_FIRE_ALT: return VEHICLE_FIREWEAPON_ALT;
    case CONT_CONVERSATION_YES: return CONVERSATION_YES;
    case CONT_FORWARD: return VEHICLE_ACCELERATE;
    case CONT_BACKWARD: return VEHICLE_BRAKE;
    case CONT_LEFT: return VEHICLE_STEER_LEFT;
    case CONT_RIGHT: return VEHICLE_STEER_RIGHT;
    case CONT_UP: return VEHICLE_STEER_UP;
    case CONT_DOWN: return VEHICLE_STEER_DOWN;
    case CONT_VEHICLE_ENTER_EXIT: return VEHICLE_ENTER_EXIT;
    case CONT_CHANGE_RADIO_STATION_UP: return VEHICLE_RADIO_STATION_UP;
    case CONT_CHANGE_RADIO_STATION_DN: return VEHICLE_RADIO_STATION_DOWN;
    case CONT_RADIO_TRACK_SKIP: return VEHICLE_RADIO_TRACK_SKIP;
    case CONT_HORN: return VEHICLE_HORN;
    case CONT_SUBMISSIONS: return TOGGLE_SUBMISSIONS;
    case CONT_CAMERA: return CAMERA_CHANGE_VIEW_ALL_SITUATIONS;
    case CONT_HANDBRAKE: return VEHICLE_HANDBRAKE;
    case CONT_LOOKBEHIND: return VEHICLE_LOOKBEHIND;
    case CONT_MOUSELOOK: return VEHICLE_MOUSELOOK;
    case CONT_LOOKLEFT: return VEHICLE_LOOKLEFT;
    case CONT_LOOKRIGHT: return VEHICLE_LOOKRIGHT;
    case CONT_TURRETLEFT: return VEHICLE_TURRETLEFT;
    case CONT_TURRETRIGHT: return VEHICLE_TURRETRIGHT;
    case CONT_TURRETUP: return VEHICLE_TURRETDOWN;  // swapped, as DrawControllerBound has them
    case CONT_TURRETDOWN: return VEHICLE_TURRETUP;
    }
    return -1;
}

// PcSaveHelper's error codes come in groups, each with its own error screen
void CMenuManager::SaveLoadFileError_SetUpErrorScreen()
{
    switch (PcSaveHelper.GetErrorCode())
    {
    case DELETE_NOT_SUCCESS_OPEN_ERR:
    case DELETE_NOT_SUCCESS_WRITE_ERR:
    case DELETE_NOT_SUCCESS_CLOSE_ERR:
        SwitchToNewScreen(SCR_ERRORDELETING);
        break;
    case SAVE_NOT_SUCCESS_OPEN_ERR:
    case SAVE_NOT_SUCCESS_WRITE_ERR:
    case SAVE_NOT_SUCCESS_CLOSE_ERR:
        SwitchToNewScreen(SCR_ERRORSAVE_PC);
        break;
    case LOAD_NOT_SUCCESS_OPEN_ERR:
    case LOAD_NOT_SUCCESS_READ_ERR:
    case LOAD_NOT_SUCCESS_CLOSE_ERR:
        SwitchToNewScreen(SCR_ERRORLOAD_PC);
        break;
    case LOAD_NOT_SUCCESS_FILE_CORRUPT:
        SwitchToNewScreen(SCR_ERROR_LOAD_CORRUPT);
        break;
    }
}

bool8 CMenuManager::CheckHover(Int32 bleft, Int32 bright, Int32 btop, Int32 bbottom)
{
    if (MousePosX > bleft && MousePosX < bright && MousePosY > btop && MousePosY < bbottom)
        return true;

    return false;
}

void CMenuManager::CentreMousePointer()
{
    RwV2d CenterOfScreen;

    CenterOfScreen.x = RsGlobal.screenWidth * 0.5f;
    CenterOfScreen.y = RsGlobal.screenHeight * 0.5f;

    if (CenterOfScreen.x != 0.0f && CenterOfScreen.y != 0.0f)
    {
        POINT Point;

        Point.x = RsGlobal.screenWidth / 2;
        Point.y = RsGlobal.screenHeight / 2;
        ClientToScreen((HWND)PSGLOBAL(m_field0), &Point);
        SetCursorPos(Point.x, Point.y);

        // the original's own second POINT: it converts the halves from slots of their own (written straight into
        // lastMousePos is 35 bytes off, through Point 8). The DWARF can't say: Android's build has no body here
        POINT HalfScreen;
        HalfScreen.x = RsGlobal.screenWidth / 2;
        HalfScreen.y = RsGlobal.screenHeight / 2;
        PSGLOBAL(lastMousePos).x = HalfScreen.x;
        PSGLOBAL(lastMousePos).y = HalfScreen.y;
    }
}

// PC only: MainWndProc calls it on FrontEndMenuManager while it waits for the CD, until Esc quits the game
void CMenuManager::DisplayNoCDScreen()
{
    DoRWStuffStartOfFrame(0, 0, 0, 0, 0, 0, 0);

    if (!RsGlobal.quit)
    {
        MessageLoop();
        if (RsGlobal.quit)
            return;
        CPad::UpdatePads();
        MessageScreen("NO_PCCD", true, false);
        RenderFontBuffer();
        DoRWStuffEndOfFrame();

        if (CPad::GetPad(0)->GetEscapeJustDown())
        {
            ExitToOS = true;
            RsEventHandler(rsQUITAPP, NULL);
        }
    }
}

int32 GetFrameLimit();  // the frame limit (below)

// The settings are kept in sa.ini (#5664; Core/UserSettings.cpp; the user's decision, 2026-12-13): every setting in one
// text file in the user folder, which can be edited. PC wrote them to gta_sa.set, a binary file in PC's order (the
// settings version, ControlsManager.SaveSettings's bindings, then each setting, with three check bytes among them),
// and the builds' own settings to the registry (the ports' settings.ini). A start with no sa.ini makes it from those
// (UserSettings.cpp's import), which are no longer read or written. What gta_sa.set kept and sa.ini doesn't: the
// version and the check bytes, and RwEngineGetCurrentSubSystem's number, which LoadSettings read into m_PrefsSubSystem
// and nothing used
void CMenuManager::SaveSettings()
{
    // (fix) nothing written when the user's folder isn't there: PC wrote gta_sa.set into the current folder, the game's
    // (CFileMgr::SetDirMyDocuments)
    bool bUserFolder = CFileMgr::SetDirMyDocuments();
    CFileMgr::SetDir("");
    if (!bUserFolder)
        return;

    CMenuSettings Settings;
    Settings.mouseAccel = CCamera::m_fMouseAccelHorzntl;
    Settings.upAndDownInverted = MousePointerStateHelper.m_bUpAndDownInverted;
    Settings.mouseSteering = CVehicle::m_bEnableMouseSteering;
    Settings.mouseFlying = CVehicle::m_bEnableMouseFlying;
    Settings.sfxVolume = m_PrefsSfxVolume;
    Settings.musicVolume = m_PrefsMusicVolume;
    Settings.radioStation = m_PrefsRadioStation;
    Settings.autoRetune = m_PrefsAutoRetune != 0;
    Settings.bass = m_PrefsUseBass != 0;
    Settings.brightness = m_field3c;
    Settings.mipMap = m_PrefsMipMap;
    Settings.autoMediaScan = m_PrefsAutoMediaScan;
    // FXAA's level is the port's FXAA setting (its own key): the level beneath it is kept, as gta_sa.set had it
    Settings.antiAliasing = m_PrefsAntiAliasing == ANTIALIASING_FXAA_LEVEL ? 1 : m_PrefsAntiAliasing;
    Settings.fxQuality = g_fx.GetFxQuality();
    Settings.lod = m_PrefsLOD;
    Settings.subtitles = m_PrefsShowSubtitles != 0;
    // PC's Widescreen row: kept, as PC's file has it, and ignored (#5554: widescreen is always on)
    Settings.wideScreen = m_PrefsUseWideScreen != 0;
    Settings.controlMethod = m_ControlMethod;
    Settings.language = m_PrefsLanguage;
    Settings.hud = m_PrefsDisplayHud != 0;
    Settings.radarMode = m_field24;
    Settings.playMode = m_PrefsPlayMode;
    Settings.savePhotos = m_PrefsSavePhotosToGallery;
    Settings.joyInvert[0] = m_PrefsJoyLeftXInvert;
    Settings.joyInvert[1] = m_PrefsJoyLeftYInvert;
    Settings.joyInvert[2] = m_PrefsJoyRightXInvert;
    Settings.joyInvert[3] = m_PrefsJoyRightYInvert;
    Settings.joyInvert[4] = m_PrefsJoyLeftAxisInvert;
    Settings.joyInvert[5] = m_PrefsJoyRightAxisInvert;
    Settings.legend = m_PrefsShowLegend != 0;
    Settings.lastUserTrack = m_PrefsLastUserTrackID;
    MenuSettingsWrite(Settings, UserSettings());
    UserSettingsMarkChanged();

    // the Frame Limiter's limit (gta_sa.set kept PC's on/off, m_PrefsFrameLimiter, and the registry the others)
    char Limit[16];
    sprintf(Limit, "%d", (int)GetFrameLimit());
    UserSettingsSet("Display", "FrameLimit", Limit);

    // the resolution as its size (gta_sa.set kept its number in RenderWare's mode list, which another display or
    // renderer numbers differently): psSelectDevice finds its number again (SavedResolutionMode)
    RwVideoMode VideoMode;
    if (m_PrefsResolution > 0 && m_PrefsResolution < RwEngineGetNumVideoModes() &&
        RwEngineGetVideoModeInfo(&VideoMode, m_PrefsResolution))
    {
        char Size[48];
        sprintf(Size, "%dx%dx%d", (int)VideoMode.width, (int)VideoMode.height, (int)VideoMode.depth);
        UserSettingsSet("Display", "Resolution", Size);
        UserSettingsRemove("Port", "ImportedVideoMode");
    }

    WriteBindingsToUserSettings();
    UserSettingsFillDefaults();
#ifdef PLATFORM_3DS
    if (UserSettingsHeld())
        return;
#endif
    UserSettingsSave();
}

// psSelectDevice's (osw.cpp), once RenderWare's mode list is there: sa.ini's resolution as its number in the list, the
// menu's own while it's still that size; -1 if sa.ini has none, or the display hasn't that mode (a first start's
// choice is made then). The Linux and macOS ports find it in their own list (osw_linux.cpp's SavedVideoMode)
RwInt32 SavedResolutionMode()
{
    std::string Text;
    int Width, Height, Depth;
    if (!UserSettingsGet("Display", "Resolution", &Text))
        return -1;
    if (sscanf(Text.c_str(), "%dx%dx%d", &Width, &Height, &Depth) != 3)
    {
        fprintf(stderr, "sa.ini: [Display] Resolution=%s isn't <width>x<height>x<depth>; the default is used\n",
                Text.c_str());
        return -1;
    }
    RwVideoMode VideoMode;
    RwInt32 Count = RwEngineGetNumVideoModes();
    RwInt32 Now = FrontEndMenuManager.m_PrefsResolutionDisp;
    if (Now > 0 && Now < Count && RwEngineGetVideoModeInfo(&VideoMode, Now) && VideoMode.width == Width &&
        VideoMode.height == Height && VideoMode.depth == Depth)
        return Now;
    for (RwInt32 i = 1; i < Count; i++)
    {
        if (RwEngineGetVideoModeInfo(&VideoMode, i) && VideoMode.width == Width && VideoMode.height == Height &&
            VideoMode.depth == Depth)
            return i;
    }
    fprintf(stderr, "sa.ini: [Display] Resolution=%s isn't a mode of this display; the default is used\n",
            Text.c_str());
    return -1;
}

// Controller Setup's Vibration row (#5638, below SetVerticalSync): PC's m_PrefsUseVibration, kept in sa.ini
bool8 GetVibration();
static void SetVibration(bool8 on);
bool8 GetVerticalSync();
bool8 GetSmoothGradients();
bool8 GetFramePacing();

void CMenuManager::LoadSettings()
{
    int32 PreviousLanguage = m_PrefsLanguage;

    // the pad's vibration (#5638): PC's m_PrefsUseVibration, which gta_sa.set didn't keep
    m_PrefsUseVibration = GetVibration();
    // the settings the renderers read at every frame, from their own thread on the ports: read once here first, on
    // the main thread, so that no other thread reads sa.ini while this one writes it
    GetVerticalSync();
    GetSmoothGradients();
    GetFramePacing();

    // The settings as they are (the constructor's defaults), and each one sa.ini has and can read in their place (one
    // it can't read is said, and keeps its default). PC took gta_sa.set's whole once its check bytes were right, else
    // set the defaults; sa.ini has no check bytes, and a damaged gta_sa.set was imported as no settings. The bindings
    // are read later, once the pads are there (LoadSavedControls): PC read them here too, and WinMain set the defaults
    // over them before it read them again
    CMenuSettings Settings;
    Settings.mouseAccel = CCamera::m_fMouseAccelHorzntl;
    Settings.upAndDownInverted = MousePointerStateHelper.m_bUpAndDownInverted;
    Settings.mouseSteering = CVehicle::m_bEnableMouseSteering;
    Settings.mouseFlying = CVehicle::m_bEnableMouseFlying;
    Settings.sfxVolume = m_PrefsSfxVolume;
    Settings.musicVolume = m_PrefsMusicVolume;
    Settings.radioStation = m_PrefsRadioStation;
    Settings.autoRetune = m_PrefsAutoRetune != 0;
    Settings.bass = m_PrefsUseBass != 0;
    Settings.brightness = m_field3c;
    Settings.mipMap = m_PrefsMipMap;
    Settings.autoMediaScan = m_PrefsAutoMediaScan;
    Settings.antiAliasing = m_PrefsAntiAliasingDisp & ~ANTIALIASING_FXAA_LEVEL;  // the level (#5683: FXAA's bit)
    Settings.fxQuality = g_fx.GetFxQuality();
    Settings.lod = m_PrefsLOD;
    Settings.subtitles = m_PrefsShowSubtitles != 0;
    Settings.wideScreen = m_PrefsUseWideScreen != 0;
    Settings.controlMethod = m_ControlMethod;
    Settings.language = m_PrefsLanguage;
    Settings.hud = m_PrefsDisplayHud != 0;
    Settings.radarMode = m_field24;
    Settings.playMode = m_PrefsPlayMode;
    Settings.savePhotos = m_PrefsSavePhotosToGallery;
    Settings.joyInvert[0] = m_PrefsJoyLeftXInvert;
    Settings.joyInvert[1] = m_PrefsJoyLeftYInvert;
    Settings.joyInvert[2] = m_PrefsJoyRightXInvert;
    Settings.joyInvert[3] = m_PrefsJoyRightYInvert;
    Settings.joyInvert[4] = m_PrefsJoyLeftAxisInvert;
    Settings.joyInvert[5] = m_PrefsJoyRightAxisInvert;
    Settings.legend = m_PrefsShowLegend != 0;
    Settings.lastUserTrack = m_PrefsLastUserTrackID;
    bool bSaved = MenuSettingsRead(UserSettings(), &Settings);

    CCamera::m_fMouseAccelHorzntl = Settings.mouseAccel;
    MousePointerStateHelper.m_bUpAndDownInverted = Settings.upAndDownInverted;
    CVehicle::m_bEnableMouseSteering = Settings.mouseSteering;
    CVehicle::m_bEnableMouseFlying = Settings.mouseFlying;
    m_PrefsSfxVolume = (int8)Settings.sfxVolume;
    m_PrefsMusicVolume = (int8)Settings.musicVolume;
    m_PrefsRadioStation = (Int8)Settings.radioStation;
    m_PrefsAutoRetune = Settings.autoRetune;
    m_PrefsUseBass = Settings.bass;
    m_field3c = Settings.brightness;
    m_PrefsMipMap = Settings.mipMap;
    m_PrefsAutoMediaScan = Settings.autoMediaScan;
    m_PrefsAntiAliasingDisp = Settings.antiAliasing;
    m_PrefsLOD = Settings.lod;
    m_PrefsShowSubtitles = Settings.subtitles;
    m_PrefsUseWideScreen = Settings.wideScreen;
    m_ControlMethod = (Int8)Settings.controlMethod;
    m_PrefsLanguage = (int8)Settings.language;
    m_PrefsDisplayHud = Settings.hud;
    m_field24 = Settings.radarMode;
    m_PrefsPlayMode = (int8)Settings.playMode;
    m_PrefsSavePhotosToGallery = Settings.savePhotos;
    m_PrefsJoyLeftXInvert = Settings.joyInvert[0];
    m_PrefsJoyLeftYInvert = Settings.joyInvert[1];
    m_PrefsJoyRightXInvert = Settings.joyInvert[2];
    m_PrefsJoyRightYInvert = Settings.joyInvert[3];
    m_PrefsJoyLeftAxisInvert = Settings.joyInvert[4];
    m_PrefsJoyRightAxisInvert = Settings.joyInvert[5];
    m_PrefsShowLegend = Settings.legend;
    m_PrefsLastUserTrackID = Settings.lastUserTrack;

    // the Frame Limiter: PC's on/off is the limit 30 (GetFrameLimit)
#ifndef PLATFORM_3DS
    int32 Limit;
    if (ReadRegistryNumber("FrameLimit", &Limit))
    {
        if (!IsUserSettingsFrameLimit(Limit))
        {
            fprintf(stderr, "sa.ini: [Display] FrameLimit=%d isn't 25, 30, 60, 90, 120, 140, 300 or 0; the default "
                            "is used\n", (int)Limit);
            Limit = 30;
        }
        m_PrefsFrameLimiter = Limit == 30;
    }
#endif

    // the menu's resolution as gta_sa.set had it, a number in the mode list, until psSelectDevice finds its size
    // (an import's: sa.ini keeps the size, SavedResolutionMode)
    int32 ImportedMode;
    std::string ImportedText;
    if (UserSettingsGet("Port", "ImportedVideoMode", &ImportedText) && (ImportedMode = atoi(ImportedText.c_str())) > 0)
        m_PrefsResolutionDisp = ImportedMode;

    if (bSaved)
    {
        // what PC's LoadSettings did with gta_sa.set's settings
        CCamera::m_bUseMouse3rdPerson = m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD;
        CRenderer::SetLodDistanceScale(m_PrefsLOD);
        g_fx.SetFxQuality((FxQuality_e)Settings.fxQuality);
        gamma.setGamma(m_field3c / BRIGHTNESS_GAMMA_SCALE, true);
        m_PrefsAntiAliasing = m_PrefsAntiAliasingDisp;
        m_field1ade = true;
        AudioEngine.SetMusicMasterVolume(FrontEndMenuManager.m_PrefsMusicVolume);
        AudioEngine.SetEffectsMasterVolume(FrontEndMenuManager.m_PrefsSfxVolume);
        AudioEngine.SetBassEnhanceOnOff(FrontEndMenuManager.m_PrefsUseBass);
        AudioEngine.SetRadioAutoRetuneOnOff(FrontEndMenuManager.m_PrefsAutoRetune);
        AudioEngine.RetuneRadio(m_PrefsRadioStation);

        if (m_PrefsLanguage != PreviousLanguage)
        {
            LoadedLanguage = true;
            TheText.Load(false);
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            OutputDebugString("The previously saved language is now in use");
        }
        else
            LoadedLanguage = false;
    }

    // the Antialiasing row's value (#5683): the level, with FXAA's bit when the port's FXAA setting is on
    m_PrefsAntiAliasingDisp = AntiAliasingInUse();
#ifdef PLATFORM_3DS
    PortFrontendOnLoadSettings(this);
#endif
}

void CMenuManager::SetHelperText(int helper_type)
{
    CurrentHelperMessage = helper_type;
    DefaultsFadeCounter = HELPER_FADE_START;
}

void CMenuManager::ResetHelperText()
{
    CurrentHelperMessage = HELPER_NONE;
    DefaultsFadeCounter = HELPER_FADE_START;
}

bool ReadRegistryNumber(const char *name, int32 *value);  // osw.cpp's (osw_linux.cpp's): a REG_SZ or a REG_DWORD
LONG WriteRegistryString(const char *name, const char *value);

#ifndef PLATFORM_3DS
// The frame limit (#4932, GTA_FIXES; the user's choice, 2026-12-03): Display Setup's "Frame Limiter" cycles through
// these, 0 uncapped. gta_sa.set kept PC's on/off byte, m_PrefsFrameLimiter: on is 30 (PC's RsGlobal.maxFPS, what
// PC's limiter gives), off any other; the other limits were kept beside it in the registry ("FrameLimit"). sa.ini
// (#5664) keeps the limit itself as [Display] FrameLimit, and LoadSettings sets m_PrefsFrameLimiter from it. A .set
// PC saved with the limiter on gave 30, with it off the registry's limit (uncapped if none), as the import takes them
static const int32 FrameLimits[] = {25, 30, 60, 90, 120, 140, 300, 0};
static int32 ChosenFrameLimit = -1;  // sa.ini's, read once

int32 GetFrameLimit()
{
    if (ChosenFrameLimit < 0)
        ReadRegistryNumber("FrameLimit", &ChosenFrameLimit);  // 0 (uncapped) if there's none
    if (FrontEndMenuManager.m_PrefsFrameLimiter)
        return 30;
    for (int32 i = 0; i < (int32)(sizeof(FrameLimits) / sizeof(FrameLimits[0])); i++)
    {
        if (FrameLimits[i] == ChosenFrameLimit && ChosenFrameLimit != 30)
            return ChosenFrameLimit;
    }
    return 0;
}

// the next limit (step 1) or the one before (-1), wrapping
static void ChangeFrameLimit(int32 step)
{
    const int32 count = (int32)(sizeof(FrameLimits) / sizeof(FrameLimits[0]));
    int32 limit = GetFrameLimit();
    int32 index = 0;
    for (int32 i = 0; i < count; i++)
    {
        if (FrameLimits[i] == limit)
            index = i;
    }
    index = (index + step + count) % count;
    ChosenFrameLimit = FrameLimits[index];
    FrontEndMenuManager.m_PrefsFrameLimiter = ChosenFrameLimit == 30;
    char value[16];
    sprintf(value, "%d", (int)ChosenFrameLimit);
    WriteRegistryString("FrameLimit", value);
}
#endif

// Display Setup's "Vertical Sync" row (the user's request, 2026-12-10; in PC's Widescreen row's place, #5554): on, the
// flip in play waits for the refresh or presents through a mailbox, never tearing (#5322); off, it doesn't wait and
// may tear, for the least latency (osw.cpp's and osw_linux.cpp's PlayFlipFlags read it at every flip, so a change
// shows at the next frame). Kept as #5486 kept it, beside the frame limit, now in sa.ini (#5664) as [Display] VerticalSync,
// 1 on (the default), 0 off; the registry's name for it is "AllowTearing", its opposite. A sa.ini without
// it gets 1 written, so the choice is there to find. PC's Widescreen setting stays, ignored
static int8 ChosenVerticalSync = -1;  // sa.ini's, read once

bool8 GetVerticalSync()
{
    if (ChosenVerticalSync < 0)
    {
        int32 value;
        if (!ReadRegistryNumber("AllowTearing", &value))
            WriteRegistryString("AllowTearing", "0");
        ChosenVerticalSync = value == 1 ? 0 : 1;
    }
    return ChosenVerticalSync != 0;
}

// the row's toggle, and Display Setup's Restore Defaults (on; not in SetDefaultPreferences, which the menu's
// constructor calls before sa.ini is read)
static void SetVerticalSync(bool8 on)
{
    ChosenVerticalSync = on ? 1 : 0;
    WriteRegistryString("AllowTearing", on ? "0" : "1");
}

// Controller Setup's "Vibration" row (#5638; the user's choice, 2026-12-11): whether the pad shakes (win/PadDevices.cpp
// plays CPad's shake on its motors). It's PC's own switch, CMenuManager's m_PrefsUseVibration, which CPad's StartShake,
// StartShake_Distance and StartShake_Train test before they set a shake: PC sets it on in the constructor and never
// changes it, with no menu row (the PlayStation 2's controller menu had one, whose text, FEC_VIB, PC's GXT keeps) and
// no byte in gta_sa.set, so the choice is kept as Vertical Sync's is, in sa.ini
// ([Controls] Vibration, #5664): 0 for off, anything else or none for on (the default). A sa.ini without it
// gets "1" written, so the choice is there to find. LoadSettings puts it in m_PrefsUseVibration at the start
static int8 ChosenVibration = -1;  // sa.ini's, read once

bool8 GetVibration()
{
    if (ChosenVibration < 0)
    {
        int32 value = 1;
        if (!ReadRegistryNumber("Vibration", &value))
        {
            WriteRegistryString("Vibration", "1");
            value = 1;
        }
        ChosenVibration = value == 0 ? 0 : 1;
    }
    return ChosenVibration != 0;
}

// the row's toggle, and Controller Setup's Restore Defaults (on, as PC's constructor sets it)
static void SetVibration(bool8 on)
{
    ChosenVibration = on ? 1 : 0;
    FrontEndMenuManager.m_PrefsUseVibration = on;
    WriteRegistryString("Vibration", on ? "1" : "0");
}

// Frame Pacing (#5588; not PC's; the Screen page's row since #5683): with it on, where the renderer can tell when a frame is on screen
// (Vulkan's VK_KHR_present_wait), a frame that waits for the refresh starts only once the one before it is shown
// (osw.cpp's and osw_linux.cpp's WaitForFrameLimit), so frames don't queue up ahead of the display. Kept in the
// sa.ini ([Display] FramePacing, #5664), 1 on, anything else or none off (the default); a sa.ini
// without it gets "0" written, so the choice is there to find. $GTASA_PORT_FRAME_PACING's 0 or 1 overrides it (a
// test's). Read once
static int8 ChosenFramePacing = -1;  // sa.ini's, read once

bool8 GetFramePacing()
{
    if (ChosenFramePacing < 0)
    {
        int32 value;
        if (!ReadRegistryNumber("FramePacing", &value))
        {
            WriteRegistryString("FramePacing", "0");
            value = 0;
        }
        ChosenFramePacing = value == 1 ? 1 : 0;
        const char *test = getenv("GTASA_PORT_FRAME_PACING");
        if (test && *test)
            ChosenFramePacing = atoi(test) != 0 ? 1 : 0;
    }
    return ChosenFramePacing != 0;
}

// the Screen page's row (#5683) and its Restore Defaults (off): the frame loop reads it at every frame
static void SetFramePacing(bool8 on)
{
    ChosenFramePacing = on ? 1 : 0;
    WriteRegistryString("FramePacing", on ? "1" : "0");
}

// The start-up window's "Don't ask again" (the user's request, 2026-12-15; not PC's): the device selection window
// (osw.cpp's DialogFunc, the Linux port's select_dialog_sdl2.cpp) is skipped, and the saved display, resolution and
// renderer are taken as its OK would take them. The window still comes back when the last start crashed, when what was
// saved isn't there any more, or when Shift or a pad's Back is held at the start (osw.cpp's and osw_linux.cpp's
// DeviceWindowReason). The box saves it on the window's OK, and the Screen page's Start-up Window row (Show or Skip)
// changes it for the next start. Kept in sa.ini ([Display] SkipDeviceWindow), 1 skip, anything else or none show (the
// default). macOS has no window (one renderer) and no row
static int8 ChosenSkipDeviceWindow = -1;  // sa.ini's, read once

bool8 GetSkipDeviceWindow()
{
    if (ChosenSkipDeviceWindow < 0)
    {
        int32 value;
        ChosenSkipDeviceWindow = ReadRegistryNumber("SkipDeviceWindow", &value) && value == 1 ? 1 : 0;
    }
    return ChosenSkipDeviceWindow != 0;
}

void SetSkipDeviceWindow(bool8 skip)
{
    ChosenSkipDeviceWindow = skip ? 1 : 0;
    WriteRegistryString("SkipDeviceWindow", skip ? "1" : "0");
}

// The Screen page's Monitor row (#5683; the user's layout, 2026-12-14): the display the game opens on, sa.ini's
// [Display] Display, which the start-up window (osw.cpp's DialogFunc, osw_linux.cpp's PortSelectDevice) chose and saved
// before, and still does. The display is opened with the device, before the menu, so a choice here is for the next
// start, as the helper text says (FED_DNX); the platform layer (osw.cpp, osw_linux.cpp) lists the displays
int32 MenuGetNumDisplays();
int32 MenuGetDisplayInUse();
void MenuGetDisplayName(int32 Display, char *pName, int32 Size);
void MenuSetDisplay(int32 Display);
static int32 ChosenDisplay = -1;  // sa.ini's, read once; the one in use until the row changes it

int32 GetMenuDisplay()
{
    if (ChosenDisplay < 0)
        ChosenDisplay = MenuGetDisplayInUse();
    if (ChosenDisplay < 0 || ChosenDisplay >= MenuGetNumDisplays())
        ChosenDisplay = 0;
    return ChosenDisplay;
}

// the next display (step 1) or the one before (-1), wrapping; kept at once, as the registry's rows are
static void ChangeMenuDisplay(int32 Step)
{
    const int32 Count = MenuGetNumDisplays();
    ChosenDisplay = (GetMenuDisplay() + Step + Count) % Count;
    MenuSetDisplay(ChosenDisplay);
    if (ChosenDisplay != MenuGetDisplayInUse())
        FrontEndMenuManager.SetHelperText(HELPER_DISPLAY_NEXT_START);
    else
        FrontEndMenuManager.ResetHelperText();
}

// the row's text (Frontend.cpp's DrawStandardMenus): the display's number and name, at most MaxLength characters
const char *GetMenuDisplayText()
{
    static char Text[64];
    const int32 MaxLength = 26;
    MenuGetDisplayName(GetMenuDisplay(), Text, sizeof(Text));
    if ((int32)strlen(Text) > MaxLength)
        strcpy(&Text[MaxLength - 3], "...");
    return Text;
}

// Display Setup > Advanced's "Smooth Gradients" row (#5614, the user's choice, 2026-12-10): not PC's. On, the renderers
// keep the frame in 16 bits a channel until the swap (the back buffer, its resolve and the camera textures the post
// effects draw through, as unorm: they clamp as PC's 8-bit ones do) and dither the swap's 8-bit output by up to one
// level, which smooths the bands PC's colour filter (CPostEffects::ColourFilter's gain of 1.5 to 2.1 on an 8-bit frame)
// and the brightness ramp leave in gradients. On is the default (the user's choice, 2026-12-10); off is PC's 8-bit
// frame, unchanged. The renderers read it at every swap (the ports' rwmbr_os.cpp, the D3D9 driver's d3d9device.c), so a
// change shows at the next frame. Kept in sa.ini ([Display] SmoothGradients, #5664), 0 off, anything
// else or none on; a sa.ini without it gets "1" written, so the choice is there to find
static int8 ChosenSmoothGradients = -1;  // sa.ini's, read once

bool8 GetSmoothGradients()
{
    if (ChosenSmoothGradients < 0)
    {
        int32 value;
        ChosenSmoothGradients = 1;
        if (!ReadRegistryNumber("SmoothGradients", &value))
            WriteRegistryString("SmoothGradients", "1");
        else if (value == 0)
            ChosenSmoothGradients = 0;
    }
    return ChosenSmoothGradients != 0;
}

// for the renderers, in C (RenderWare's D3D9 driver): Smooth Gradients' row, or $GTASA_PORT_SMOOTH_GRADIENTS's 0 or 1
// (a test's, as $GTASA_PORT_FXAA is), which the menu doesn't show
extern "C" int PortSmoothGradients(void)
{
    const char *test = getenv("GTASA_PORT_SMOOTH_GRADIENTS");
    if (test && *test)
        return atoi(test) != 0;
    return GetSmoothGradients() != 0;
}

// the row's toggle, and Display Setup's Restore Defaults (on)
static void SetSmoothGradients(bool8 on)
{
    ChosenSmoothGradients = on ? 1 : 0;
    WriteRegistryString("SmoothGradients", on ? "1" : "0");
}

// Display's HUD page (the user's request, 2026-12-14): HUD Aspect, 4:3 (0, the default: the HUD in the 4:3 box in the
// middle, #5554) or Widescreen (1: each element at the screen's own edge, at its 4:3 shape), and HUD Scale, 50% to
// 150% in steps of 10 (100 the default), around each element's anchor (CSprite2d::SetHudAnchor, which reads them every
// frame, so a change shows at once). Kept in sa.ini, [Display] HudAspect and HudScale; a sa.ini without them gets the
// defaults written, so the choice is there to find. A scale off the steps (sa.ini's own) is kept, clamped to 50-150
#define HUD_SCALE_LOWEST 50
#define HUD_SCALE_HIGHEST 150
#define HUD_SCALE_STEP 10
static int32 ClampHudScale(int32 percent)
{
    return percent < HUD_SCALE_LOWEST ? HUD_SCALE_LOWEST : percent > HUD_SCALE_HIGHEST ? HUD_SCALE_HIGHEST : percent;
}
static int8 ChosenHudAspect = -1;  // sa.ini's, read once
static int16 ChosenHudScale = -1;

bool8 GetHudWidescreen()
{
    if (ChosenHudAspect < 0)
    {
        int32 value;
        ChosenHudAspect = 0;
        if (!ReadRegistryNumber("HudAspect", &value))
            WriteRegistryString("HudAspect", "0");
        else if (value == 1)
            ChosenHudAspect = 1;
    }
    return ChosenHudAspect != 0;
}

static void SetHudWidescreen(bool8 on)
{
    ChosenHudAspect = on ? 1 : 0;
    WriteRegistryString("HudAspect", on ? "1" : "0");
}

int32 GetHudScalePercent()
{
    if (ChosenHudScale < 0)
    {
        int32 value;
        ChosenHudScale = 100;
        if (!ReadRegistryNumber("HudScale", &value))
            WriteRegistryString("HudScale", "100");
        else
            ChosenHudScale = (int16)ClampHudScale(value);
    }
    return ChosenHudScale;
}

static void SetHudScalePercent(int32 percent)
{
    char text[8];
    ChosenHudScale = (int16)ClampHudScale(percent);
    sprintf(text, "%d", (int)ChosenHudScale);
    WriteRegistryString("HudScale", text);
}

// HUD Scale's row: a step of 10 left or right (Enter steps right), from the step below or above an off-step value,
// round from the highest to the lowest and back
static void ChangeHudScale(int8 direction)
{
    int32 percent = GetHudScalePercent();
    if (direction > 0)
        percent = percent >= HUD_SCALE_HIGHEST ? HUD_SCALE_LOWEST : (percent / HUD_SCALE_STEP + 1) * HUD_SCALE_STEP;
    else
        percent = percent <= HUD_SCALE_LOWEST ? HUD_SCALE_HIGHEST
                                              : (percent + HUD_SCALE_STEP - 1) / HUD_SCALE_STEP * HUD_SCALE_STEP - HUD_SCALE_STEP;
    SetHudScalePercent(percent);
}

// Display > Interface > Subtitles' page (the user's request, 2026-12-14): the subtitles' size, independent of HUD
// Scale (50% to 200% in steps of 10, 100 the default), their text colour (SUBTITLE_COLOUR_*, white PC's), a box
// behind them (off, PC's, or a colour) and that box's opacity (25% to 100% in steps of 25, 75 the default). They're
// the brief messages' (CHud::DrawSubtitles): the speech in cutscenes and in play and the mission text alike, one
// channel in PC's code. Kept in sa.ini, [Display] SubtitleSize, SubtitleColour, SubtitleBackground and
// SubtitleOpacity, the defaults written when missing; read every frame, so a change shows at once
struct SubtitleSetting
{
    const char *pName;  // sa.ini's key (through the registry functions)
    int32 Lowest, Highest, Step, Default;
    int32 Chosen;  // -1 until read
};
static SubtitleSetting SubtitleSettings[SUBTITLE_SETTING_COUNT] = {
    {"SubtitleSize", 50, 200, 10, 100, -1},
    {"SubtitleColour", 0, NUM_SUBTITLE_COLOURS - 1, 1, SUBTITLE_COLOUR_WHITE, -1},
    {"SubtitleBackground", 0, NUM_SUBTITLE_BACKGROUNDS - 1, 1, SUBTITLE_BACKGROUND_OFF, -1},
    {"SubtitleOpacity", 25, 100, 25, 75, -1},
};

int32 GetSubtitleSetting(int32 Setting)
{
    SubtitleSetting &s = SubtitleSettings[Setting];
    if (s.Chosen < 0)
    {
        int32 value;
        char text[16];
        s.Chosen = s.Default;
        if (!ReadRegistryNumber(s.pName, &value))
        {
            sprintf(text, "%d", (int)s.Default);
            WriteRegistryString(s.pName, text);
        }
        else
            s.Chosen = value < s.Lowest ? s.Lowest : value > s.Highest ? s.Highest : value;
    }
    return s.Chosen;
}

static void SetSubtitleSetting(int32 Setting, int32 value)
{
    SubtitleSetting &s = SubtitleSettings[Setting];
    char text[16];
    s.Chosen = value < s.Lowest ? s.Lowest : value > s.Highest ? s.Highest : value;
    sprintf(text, "%d", (int)s.Chosen);
    WriteRegistryString(s.pName, text);
}

// a row's step left or right (Enter steps right), round from the highest to the lowest and back; an off-step value
// (sa.ini's own) goes to the step below or above
static void ChangeSubtitleSetting(int32 Setting, int8 direction)
{
    const SubtitleSetting &s = SubtitleSettings[Setting];
    int32 value = GetSubtitleSetting(Setting) - s.Lowest;
    if (direction > 0)
        value = value + s.Lowest >= s.Highest ? 0 : (value / s.Step + 1) * s.Step;
    else
        value = value <= 0 ? s.Highest - s.Lowest : (value + s.Step - 1) / s.Step * s.Step - s.Step;
    SetSubtitleSetting(Setting, value + s.Lowest);
}

// Display Setup > Advanced's "Discord Presence" row (#5599; port/linux/platform/discord_presence.cpp, which keeps
// it in sa.ini, [Game] DiscordPresence)
bool8 GetDiscordPresence();
void SetDiscordPresence(bool8 on);

// The Antialiasing row's entries (#5683; the user's choice, 2026-12-14): one row for the port's FXAA and the
// multisampling level, which were PC's levels (1 none to ANTIALIASING_MAX_LEVEL, shown as OFF, "1" to "3") then the
// port's 8x, 16x and FXAA (#4941). Off, FXAA, MSAA 2X, 4X and 8X, and 4X with FXAA, in that order; a multisampling
// entry above the device's highest level (RwD3D9EngineGetMaxMultiSamplingLevels) isn't offered. Both settings stay
// as they were kept: sa.ini's [Display] Antialiasing, the level as gta_sa.set had it, and FXAA, the port's FXAA
// setting, which the renderers read with each level (docs/linux-port.md#antialiasing). The menu's value
// (m_PrefsAntiAliasingDisp) is the level with ANTIALIASING_FXAA_LEVEL's bit for FXAA; m_PrefsAntiAliasing is the level
static const struct
{
    int32 Level;
    bool8 Fxaa;
    const char *pText;  // the same in every language, so written as it is; Off is FEM_OFF
} AntiAliasingEntries[] = {
    {1, false, NULL}, {1, true, "FXAA"}, {2, false, "MSAA 2X"}, {4, false, "MSAA 4X"}, {8, false, "MSAA 8X"},
    {4, true, "MSAA 4X + FXAA"},
};
#define NUM_ANTIALIASING_ENTRIES ((int32)(sizeof(AntiAliasingEntries) / sizeof(AntiAliasingEntries[0])))

// the port's FXAA setting, read from sa.ini or written to it (render_null.cpp reads it with each level)
static bool8 GetFxaaSetting()
{
    int32 value;
    ReadRegistryNumber("FXAA", &value);  // 0 (off) if there's none
    return value != 0;
}

static void SetFxaaSetting(bool8 on) { WriteRegistryString("FXAA", on ? "1" : "0"); }

// the settings in use as the menu's value: the level, with ANTIALIASING_FXAA_LEVEL's bit when FXAA is on
int32 AntiAliasingInUse()
{
    return FrontEndMenuManager.m_PrefsAntiAliasing | (GetFxaaSetting() ? ANTIALIASING_FXAA_LEVEL : 0);
}

static bool8 AntiAliasingEntryOffered(int32 Entry)
{
    return AntiAliasingEntries[Entry].Level <= 1 ||
           AntiAliasingEntries[Entry].Level <= (int32)RwD3D9EngineGetMaxMultiSamplingLevels();
}

// the entry a menu value is: its own, or for a level that has none (PC's 3, the port's 16, one the device lacks since)
// the highest offered one below it with the same FXAA
static int32 AntiAliasingEntryOf(int32 Value)
{
    const bool8 bFxaa = (Value & ANTIALIASING_FXAA_LEVEL) != 0;
    const int32 Level = Value & ~ANTIALIASING_FXAA_LEVEL;
    int32 Best = bFxaa ? 1 : 0;
    for (int32 i = 0; i < NUM_ANTIALIASING_ENTRIES; i++)
    {
        if (!AntiAliasingEntryOffered(i) || AntiAliasingEntries[i].Fxaa != bFxaa ||
            AntiAliasingEntries[i].Level > Level)
            continue;
        if (AntiAliasingEntries[i].Level == Level ||
            AntiAliasingEntries[i].Level > AntiAliasingEntries[Best].Level)
            Best = i;
    }
    return Best;
}

// the next entry (step 1) or the one before (-1), wrapping, past the ones the device doesn't have
static void ChangeAntiAliasingLevel(int32 step)
{
    int32 Entry = AntiAliasingEntryOf(FrontEndMenuManager.m_PrefsAntiAliasingDisp);
    do
        Entry = (Entry + step + NUM_ANTIALIASING_ENTRIES) % NUM_ANTIALIASING_ENTRIES;
    while (!AntiAliasingEntryOffered(Entry));
    FrontEndMenuManager.m_PrefsAntiAliasingDisp =
        AntiAliasingEntries[Entry].Level | (AntiAliasingEntries[Entry].Fxaa ? ANTIALIASING_FXAA_LEVEL : 0);
}

// the row's text (Frontend.cpp's DrawStandardMenus): the entry's, NULL for Off (FEM_OFF)
const char *GetAntiAliasingText(int32 Value)
{
    return AntiAliasingEntries[AntiAliasingEntryOf(Value)].pText;
}

// Restore Defaults on one of Display's pages (#5683; the user's layout, 2026-12-14): that page's own settings, to
// what PC's Display Setup's Restore Defaults (SetDefaultPreferences(SCR_DISPLAY), which reset every page's at once)
// and the rows added since give them. Not reset, as PC's didn't: the resolution, and the display the game opens on
void CMenuManager::SetDisplayPageDefaults(int8 Screen)
{
    switch (Screen)
    {
    case SCR_DISPLAY_SCREEN:
        m_PrefsFrameLimiter = true;  // the limit 30 (GetFrameLimit)
        m_PrefsResolutionDisp = m_PrefsResolution;
        m_PrefsUseWideScreen = false;  // PC's Widescreen setting, kept and unused (#5554)
        SetVerticalSync(true);
        SetFramePacing(false);
        SetSkipDeviceWindow(false);  // Start-up Window: Show
        break;
    case SCR_DISPLAY_ADVANCED:
        g_fx.SetFxQuality(FX_QUALITY_HIGH);
        m_PrefsLOD = LOD_DEFAULT;
        CRenderer::SetLodDistanceScale(m_PrefsLOD);
        m_PrefsMipMap = true;
        m_PrefsAntiAliasing = 1;
        m_PrefsAntiAliasingDisp = 1;
        SetFxaaSetting(false);  // before the level: the renderers read it with it
        RwD3D9ChangeMultiSamplingLevels(m_PrefsAntiAliasing);
        CSettings__SetCurrentVideoMode(m_PrefsResolution);
        SetSmoothGradients(true);
        break;
    case SCR_DISPLAY_INTERFACE:
        m_field3c = BRIGHTNESS_DEFAULT;
        gamma.setGamma(GAMMA_DEFAULT, true);
        // and Menu Style (#5680): PS2, the default (the user's choice, 2026-12-13). From PC's style the menu goes on in
        // the PS2's, on its Interface page (MENUOPT_DEFAULT goes there). Not the language, which PC's reset kept
        if (!GetMenuStylePS2())
        {
            SetMenuStylePS2(true);
            PS2MenuStyleSwitched();
        }
        break;
    case SCR_DISPLAY_OTHER:
        SetDiscordPresence(true);
        CLoadingScreen::SetSkipIntroSetting(true);  // on by default (the user's choice, 2026-12-14)
        m_PrefsSavePhotosToGallery = true;
        break;
    case SCR_DISPLAY_SUBTITLES:
        m_PrefsShowSubtitles = false;  // PC's Display Setup default (Interface's row before the Subtitles page)
        for (int32 i = 0; i < SUBTITLE_SETTING_COUNT; i++)
            SetSubtitleSetting(i, SubtitleSettings[i].Default);
        break;
    case SCR_DISPLAY_HUD:
        m_PrefsDisplayHud = true;  // HUD Mode, Radar Mode and Legend (Interface's before the HUD page): PC's defaults
        m_field24 = 0;
        m_PrefsShowLegend = false;
        for (int32 i = 0; i < NUM_MAP_LEGEND_GROUPS; i++)
            m_field45[i] = true;
        SetHudWidescreen(false);
        SetHudScalePercent(100);
        break;
    }
}

bool8 CMenuManager::ProcessPCMenuOptions(int8 LeftRight, bool8 EnterMenuOption)
{
    bool8 action_done = true;

    switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
    {
    case MENUOPT_ONOFF_MS_Y_INVERSION:
        MousePointerStateHelper.SetUpAndDownInverted(!MousePointerStateHelper.m_bUpAndDownInverted);
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_LEFT_X_INVERSION:
        m_PrefsJoyLeftXInvert = !m_PrefsJoyLeftXInvert;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_LEFT_Y_INVERSION:
        m_PrefsJoyLeftYInvert = !m_PrefsJoyLeftYInvert;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_RIGHT_X_INVERSION:
        m_PrefsJoyRightXInvert = !m_PrefsJoyRightXInvert;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_RIGHT_Y_INVERSION:
        m_PrefsJoyRightYInvert = !m_PrefsJoyRightYInvert;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_LEFT_AXIS_INVERSION:
        m_PrefsJoyLeftAxisInvert = !m_PrefsJoyLeftAxisInvert;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_JOY_RIGHT_AXIS_INVERSION:
        m_PrefsJoyRightAxisInvert = !m_PrefsJoyRightAxisInvert;
        SaveSettings();
        break;
    case MENUOPT_MOUSE_STEERING:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
        {
            CVehicle::m_bEnableMouseSteering = !CVehicle::m_bEnableMouseSteering;
            SaveSettings();
        }
        break;
    case MENUOPT_MOUSE_FLYING:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
        {
            CVehicle::m_bEnableMouseFlying = !CVehicle::m_bEnableMouseFlying;
            SaveSettings();
        }
        break;
    case MENUOPT_ONOFF_FRAME:
#ifdef PLATFORM_3DS
        PortFrontendChangeFrameLimit(LeftRight < 0 ? -1 : 1);
#else
        ChangeFrameLimit(LeftRight < 0 ? -1 : 1);  // the frame limit (#4932): Enter steps on as the right arrow does
#endif
        SaveSettings();
        break;
    case MENUOPT_ONOFF_VSYNC:
        SetVerticalSync(!GetVerticalSync());  // kept in sa.ini ([Display] VerticalSync)
        break;
    case MENUOPT_ONOFF_SMOOTH_GRADIENTS:
        SetSmoothGradients(!GetSmoothGradients());  // kept in sa.ini (#5614)
        break;
    case MENUOPT_ONOFF_DISCORD:
        SetDiscordPresence(!GetDiscordPresence());  // Discord Rich Presence (#5599), kept in sa.ini
        break;
    // Display's pages' rows that aren't PC's (#5683): kept in sa.ini at once, as the ones above
    case MENUOPT_ONOFF_FRAME_PACING:
        SetFramePacing(!GetFramePacing());
        break;
    case MENUOPT_STARTUP_WINDOW:
        SetSkipDeviceWindow(!GetSkipDeviceWindow());  // the start-up window's "Don't ask again", for the next start
        break;
    case MENUOPT_DISPLAY_MONITOR:
        ChangeMenuDisplay(LeftRight < 0 ? -1 : 1);  // Enter steps on as the right arrow does
        break;
    case MENUOPT_ONOFF_SKIP_INTRO:
        CLoadingScreen::SetSkipIntroSetting(!CLoadingScreen::SkipIntroSetting());  // #5539: for the next start
        break;
    // Display's HUD page: kept in sa.ini at once, and drawn so from the next frame
    case MENUOPT_HUD_ASPECT:
        SetHudWidescreen(!GetHudWidescreen());
        break;
    case MENUOPT_HUD_SCALE:
        ChangeHudScale(LeftRight < 0 ? -1 : 1);
        break;
    // the Subtitles page's: kept in sa.ini at once, and drawn so from the next frame
    case MENUOPT_SUBTITLE_SIZE:
        ChangeSubtitleSetting(SUBTITLE_SETTING_SIZE, LeftRight < 0 ? -1 : 1);
        break;
    case MENUOPT_SUBTITLE_COLOUR:
        ChangeSubtitleSetting(SUBTITLE_SETTING_COLOUR, LeftRight < 0 ? -1 : 1);
        break;
    case MENUOPT_SUBTITLE_BACKGROUND:
        ChangeSubtitleSetting(SUBTITLE_SETTING_BACKGROUND, LeftRight < 0 ? -1 : 1);
        break;
    case MENUOPT_SUBTITLE_OPACITY:
        ChangeSubtitleSetting(SUBTITLE_SETTING_OPACITY, LeftRight < 0 ? -1 : 1);
        break;
    case MENUOPT_ONOFF_VIBRATION:
        SetVibration(!m_PrefsUseVibration);  // the pad's vibration (#5638), kept in sa.ini
        break;
    case MENUOPT_ONOFF_MIPMAP:
        if (m_MainMenu)
        {
            m_PrefsMipMap = !m_PrefsMipMap;
            RwTextureSetMipmapping(m_PrefsMipMap);
            SaveSettings();
        }
        break;
    case MENUOPT_ONOFF_MP3_MEDIA_SCAN:
        m_PrefsAutoMediaScan = !m_PrefsAutoMediaScan;
        SaveSettings();
        break;
    case MENUOPT_ONOFF_GALLERY:
        m_PrefsSavePhotosToGallery = !m_PrefsSavePhotosToGallery;
        SaveSettings();
        break;
    case MENUOPT_CONTROLMETHOD:
        if (m_ControlMethod == CONTROL_METHOD_JOYPAD)
        {
            m_ControlMethod = CONTROL_METHOD_MOUSE_KEYBOARD;
            CCamera::m_bUseMouse3rdPerson = true;
        }
        else
        {
            m_ControlMethod = CONTROL_METHOD_JOYPAD;
            CCamera::m_bUseMouse3rdPerson = false;
        }
        SaveSettings();
        break;
    case MENUOPT_RESOLUTION:
        if (!EnterMenuOption)
        {
            char **VideoModes = GetVideoModeStringArray_();

            if (LeftRight > 0)
            {
                m_PrefsResolutionDisp++;

                while (!VideoModes[m_PrefsResolutionDisp])
                    m_PrefsResolutionDisp++;

                if (m_PrefsResolutionDisp >= j__RwEngineGetNumVideoModes())
                {
                    m_PrefsResolutionDisp = 0;

                    while (!VideoModes[m_PrefsResolutionDisp])
                        m_PrefsResolutionDisp++;
                }
            }
            else
            {
                m_PrefsResolutionDisp--;

                while (!VideoModes[m_PrefsResolutionDisp])
                    m_PrefsResolutionDisp--;

                if (m_PrefsResolutionDisp < 0)
                {
                    m_PrefsResolutionDisp = j__RwEngineGetNumVideoModes() - 1;

                    while (!VideoModes[m_PrefsResolutionDisp])
                        m_PrefsResolutionDisp--;
                }
            }
        }
        else if (m_PrefsResolutionDisp != m_PrefsResolution)
        {
            const RwInt32 PreviousResolution = m_PrefsResolution;
            m_PrefsResolution = m_PrefsResolutionDisp;
            CSettings__SetCurrentVideoMode(m_PrefsResolution);
            // (#5683) a mode the device couldn't take (D3D9's Reset failing; RwD3D9ChangeVideoMode then keeps the
            // mode it had) goes back to the one before, said on the output, where PC kept the new one as chosen
            if (RwEngineGetCurrentVideoMode() != m_PrefsResolution)
            {
                fprintf(stderr, "menu: the resolution (mode %d) couldn't be set; back to mode %d\n",
                        (int)m_PrefsResolution, (int)PreviousResolution);
                m_PrefsResolution = m_PrefsResolutionDisp = PreviousResolution;
                CSettings__SetCurrentVideoMode(m_PrefsResolution);
            }
            CentreMousePointer();
            DisplayTheMouse = true;
            // the Resolution row again: PC's was a bare 5, its row on Advanced; it's the Screen page's since #5683
            for (Int32 i = 0; i < NUM_MENU_ENTRIES; i++)
            {
                if (aScreens[CurrentScreen].m_aEntries[i].m_nAction == MENUOPT_RESOLUTION)
                    CurrentOption = i;
            }
            SaveSettings();
            CPostEffects::DoScreenModeDependentInitializations();
        }
        break;
    case MENUOPT_ANTIALIASING:
        if (!EnterMenuOption)
        {
            ChangeAntiAliasingLevel(LeftRight > 0 ? 1 : -1);  // its entries: FXAA and multisampling (#5683)
        }
        else if (m_PrefsAntiAliasingDisp != AntiAliasingInUse())
        {
            // the entry's level and FXAA (#5683): FXAA first, as the renderers read it with the level
            SetFxaaSetting((m_PrefsAntiAliasingDisp & ANTIALIASING_FXAA_LEVEL) != 0);
            m_PrefsAntiAliasing = m_PrefsAntiAliasingDisp & ~ANTIALIASING_FXAA_LEVEL;
            RwD3D9ChangeMultiSamplingLevels(m_PrefsAntiAliasing);
            CSettings__SetCurrentVideoMode(m_PrefsResolution);
            SaveSettings();
        }
        break;
    case MENUOPT_FX_QUALITY:
        // the quality after this one, wrapping, as PC's; and the one before with the left arrow (#5683: PC's stepped
        // on with either, so going back from Low took three steps through every quality)
        if (LeftRight < 0)
        {
            if (g_fx.GetFxQuality() == FX_QUALITY_LOW)
                g_fx.SetFxQuality(FX_QUALITY_VERY_HIGH);
            else if (g_fx.GetFxQuality() == FX_QUALITY_MEDIUM)
                g_fx.SetFxQuality(FX_QUALITY_LOW);
            else if (g_fx.GetFxQuality() == FX_QUALITY_HIGH)
                g_fx.SetFxQuality(FX_QUALITY_MEDIUM);
            else if (g_fx.GetFxQuality() == FX_QUALITY_VERY_HIGH)
                g_fx.SetFxQuality(FX_QUALITY_HIGH);
        }
        else if (g_fx.GetFxQuality() == FX_QUALITY_VERY_HIGH)
            g_fx.SetFxQuality(FX_QUALITY_LOW);
        else if (g_fx.GetFxQuality() == FX_QUALITY_HIGH)
            g_fx.SetFxQuality(FX_QUALITY_VERY_HIGH);
        else if (g_fx.GetFxQuality() == FX_QUALITY_MEDIUM)
            g_fx.SetFxQuality(FX_QUALITY_HIGH);
        else if (g_fx.GetFxQuality() == FX_QUALITY_LOW)
            g_fx.SetFxQuality(FX_QUALITY_MEDIUM);
        SaveSettings();
        break;
    case MENUOPT_PLAY_MODE:
        m_PrefsPlayMode += LeftRight;
        if (m_PrefsPlayMode < 0)
            m_PrefsPlayMode = AE_PLAY_MODE_SEQUENTIAL;
        if (m_PrefsPlayMode > AE_PLAY_MODE_SEQUENTIAL)
            m_PrefsPlayMode = AE_PLAY_MODE_RADIO;
        SaveSettings();
        break;
    case MENUOPT_RESUME:
        m_field32 = true;
        break;
    case MENUOPT_MENU_STYLE:
        // Display's Menu Style row (#5680): PS2 or PC, either way round; kept at once, as the registry's rows are
        SetMenuStylePS2(!GetMenuStylePS2());
        PS2MenuStyleSwitched();
        break;
    case MENUOPT_DEFAULT:
    {
        // the screen the defaults are for, kept: Interface's may switch the menu style, and the screen with it
        const int8 DefaultsScreen = aScreens[CurrentScreen].m_aEntries[2].m_nTargetMenu;
        switch (DefaultsScreen)
        {
#ifdef PLATFORM_3DS
        case SCR_DISPLAY:
            SetDefaultPreferences(DefaultsScreen);
            PortFrontendResetDisplayHudDefaults();
            break;
        case SCR_DISPLAY_ADVANCED:
            SetDefaultPreferences(DefaultsScreen);
            PortFrontendResetGraphicsDefaults();
            break;
#endif
        case SCR_DISPLAY_SCREEN:
#ifndef PLATFORM_3DS
        case SCR_DISPLAY_ADVANCED:
#endif
        case SCR_DISPLAY_INTERFACE:
        case SCR_DISPLAY_OTHER:
        case SCR_DISPLAY_HUD:
        case SCR_DISPLAY_SUBTITLES:
            // Display's pages (#5683): each one's own settings (PC's Display Setup's Restore Defaults reset them all)
            SetDisplayPageDefaults(DefaultsScreen);
            break;
        default:
            SetDefaultPreferences(DefaultsScreen);
            break;
        }

        switch (DefaultsScreen)
        {
        case SCR_CONTROLLER_CONFIG_PC:
            ControlsManager.ReinitControls();
            SetVibration(true);  // Controller Setup's Vibration row (#5638): its default, on, as PC's constructor sets it
#ifdef PLATFORM_3DS
            PortFrontendResetControlsDefaults();
#endif
            break;
        }
        SaveSettings();
        SwitchToNewScreen(DefaultsScreen);
        SetHelperText(HELPER_DEFAULTS);
        break;
    }
    case MENUOPT_JUMP_MOUSEJOYPAD:
        if (m_ControlMethod == CONTROL_METHOD_JOYPAD)
            SwitchToNewScreen(SCR_CONTROLLER_JOYPADSETTINGS);
        else
            SwitchToNewScreen(SCR_CONTROLLER_MOUSESETTINGS);
        break;
    case MENUOPT_JUMP_CONTROLS_FOOT:
        RedefiningControls = REDEFINE_FOOT;
        SwitchToNewScreen(SCR_CONTROLLER_REDEFINE);
        ListSelection = 0;
        break;
    case MENUOPT_JUMP_CONTROLS_CAR:
        RedefiningControls = REDEFINE_CAR;
        SwitchToNewScreen(SCR_CONTROLLER_REDEFINE);
        ListSelection = 0;
        break;
    case MENUOPT_CONTROL_CONFIGURATOR:
        OptionToChange = CurrentOption;
        CanBeDefined = true;
        m_EditingControlOptions = true;
        m_bJustEnteredOption = true;
        pControlEdit = &m_KeyPressedCode;
        break;
    case MENUOPT_QUITGAME:
        SwitchToNewScreen(SCR_QUITTING_TO_OS);
        break;
    case MENUOPT_NOSELECTED:
        SwitchToNewScreen(SCREEN_GO_BACK);
        break;
    case MENUOPT_SCAN:
        DisplayWarningScreenForUserTrackScanning = true;
        break;
    case MENUOPT_RADAR_MODE:
        // the next mode, wrapping, as PC's; and the one before with the left arrow (#5683: PC's stepped on with either,
        // and returned before ProcessMenuOptions' own radar case, which takes the direction, could run)
        if (LeftRight < 0)
            m_field24 = m_field24 == RADAR_MODE_MAP_AND_BLIPS ? RADAR_MODE_OFF : m_field24 - 1;
        else
        {
            m_field24++;
            if (m_field24 > RADAR_MODE_OFF)
                m_field24 = RADAR_MODE_MAP_AND_BLIPS;
        }
        SaveSettings();
        break;
    case MENUOPT_LANGUAGE_FRENCH:
        if (m_PrefsLanguage != LANGUAGE_FRENCH)
        {
            m_PrefsLanguage = LANGUAGE_FRENCH;
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            SaveSettings();
        }
        break;
    case MENUOPT_LANGUAGE_GERMAN:
        if (m_PrefsLanguage != LANGUAGE_GERMAN)
        {
            m_PrefsLanguage = LANGUAGE_GERMAN;
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            SaveSettings();
        }
        break;
    case MENUOPT_LANGUAGE_ITALIAN:
        if (m_PrefsLanguage != LANGUAGE_ITALIAN)
        {
            m_PrefsLanguage = LANGUAGE_ITALIAN;
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            SaveSettings();
        }
        break;
    case MENUOPT_LANGUAGE_SPANISH:
        if (m_PrefsLanguage != LANGUAGE_SPANISH)
        {
            m_PrefsLanguage = LANGUAGE_SPANISH;
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            SaveSettings();
        }
        break;
    case MENUOPT_LANGUAGE_ENGLISH:
        if (m_PrefsLanguage != LANGUAGE_ENGLISH)
        {
            m_PrefsLanguage = LANGUAGE_ENGLISH;
            bFrontEnd_ReloadObrTxtGxt = true;
            InitialiseChangedLanguageSettings(false);
            SaveSettings();
        }
        break;
    default:
#ifdef PLATFORM_3DS
        if (PortFrontendHandleOption(this, aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction, LeftRight))
            break;
#endif
        action_done = false;
        break;
    }

    return action_done;
}

// The ports' languages (docs/linux-port.md#languages, not PC's). PC 1.0's US exe offers English and Spanish only
// (aScreens's language screen), though the code above and CText::Load handle all five; its files have american.gxt
// and spanish.gxt only. The European release's french.gxt, german.gxt and italian.gxt are the player's to copy into
// text\. The language screen lists the languages whose GXT is there, in LANGUAGE order, with PC's first entry's place
// and Back kept last; the system's language is the one in use when its GXT is there, else English (PC's US exe:
// Spanish for a Spanish user, else English). sa.ini's saved language, read after this, wins as gta_sa.set's did on PC.
static bool8 LanguageTextExists(int32 Language)
{
    static const char *const Filenames[] = {"AMERICAN.GXT", "FRENCH.GXT", "GERMAN.GXT", "ITALIAN.GXT", "SPANISH.GXT"};

    CFileMgr::SetDir("TEXT");
    s_native fid = CFileMgr::OpenFile(Filenames[Language], "rb");
    CFileMgr::SetDir("");
    if (!fid)
        return false;
    CFileMgr::CloseFile(fid);
    return true;
}

void InitialiseLanguages(int32 SystemLanguage)
{
    static const char *const Keys[] = {"FEL_ENG", "FEL_FRE", "FEL_GER", "FEL_ITA", "FEL_SPA"};
    sMenuEntry *pEntries = aScreens[SCR_LANGUAGE].m_aEntries;
    // PC's three entries, kept from the first call: English at the screen's place, Spanish placed after it, Back
    static sMenuEntry First = pEntries[0];
    static sMenuEntry Next = pEntries[1];
    static sMenuEntry Back = pEntries[2];
    int32 NumEntries = 0;

    for (int32 Language = LANGUAGE_ENGLISH; Language <= LANGUAGE_SPANISH; Language++)
    {
        // English always: the game doesn't start without american.gxt
        if (Language != LANGUAGE_ENGLISH && !LanguageTextExists(Language))
            continue;
        sMenuEntry Entry = NumEntries == 0 ? First : Next;
        Entry.m_nAction = MENUOPT_LANGUAGE_ENGLISH + Language;
        strncpy(Entry.m_szName, Keys[Language], sizeof(Entry.m_szName));
        pEntries[NumEntries++] = Entry;
    }
    pEntries[NumEntries++] = Back;
    memset(&pEntries[NumEntries], 0, (NUM_MENU_ENTRIES - NumEntries) * sizeof(sMenuEntry));

    FrontEndMenuManager.m_PrefsLanguage =
        SystemLanguage != LANGUAGE_ENGLISH && LanguageTextExists(SystemLanguage) ? SystemLanguage : LANGUAGE_ENGLISH;
}

// List the mission packs (MPACK//MPACK<n>//MPACK.DAT in the user's documents, n up to 24): each file holds
// '#'-separated fields, alternately a pack's id and its name. Then the pack list screen, or a "none found" one
void CMenuManager::ProcessMissionPackNewGame()
{
    uint8 c;
    bool8 packFound = false;
    s_native fid;
    char mpname[256];  // a path buffer

    for (c = 0; c < NUM_MISSION_PACKS; c++)
        MissionPack[c].id = 0;

    uint8 CurrentMissionPackNum = 0;

#ifdef PLATFORM_3DS
    packFound = PortFrontendScanMissionPacks(this);
#else
    for (uint8 d = 0; d < NUM_MISSION_PACKS; d++)
    {
        CFileMgr::SetDirMyDocuments();

        sprintf(gString, "MPACK//MPACK%d//MPACK.DAT", d);
        fid = CFileMgr::OpenFile(gString, "rb");

        if (fid > 0)
        {
            packFound = true;

            int32 ends = CFileMgr::GetTotalSize(fid);
            bool8 doing_id = true;
            char tempname;
            uint8 count = 0;

            // A fix of PC's own bug (#4427): PC's counter was a uint8, so a file over 255 bytes never ended the loop
            // (the game hung on "New Game" with such a pack). The pack names and ids are read as before
            for (int32 c = 0; c < ends; c++)
            {
                CFileMgr::Read(fid, &tempname, 1);

                if (tempname == '#')
                {
                    if (count > 0)
                    {
                        mpname[count] = '\0';

                        if (doing_id)
                            MissionPack[CurrentMissionPackNum].id = atoi(mpname);
                        else
                        {
                            strcpy(MissionPack[CurrentMissionPackNum].name, mpname);
                            CurrentMissionPackNum++;
                        }

                        doing_id = !doing_id;
                        count = 0;
                    }
                }
                else if (tempname != '\n' && tempname != '\r')
                {
                    mpname[count] = tempname;
                    count++;
                }
            }

            CFileMgr::CloseFile(fid);
        }
    }
#endif

    // A fix of PC's own bug (#4758, GTA_FIXES: docs/decompiling.md): the scan leaves the working directory in the
    // user's documents (57d520 calls SetDirMyDocuments and never SetDir), so until something sets it back the game's
    // relative opens fail there. With the menu over a game that has a stream track, the frame loop's
    // IsBeatInfoPresent reads the track's header from AUDIO\STREAMS\ in that folder: the open fails, and PC reads from
    // INVALID_HANDLE_VALUE, which Windows fails and the port's shim used to crash on
    CFileMgr::SetDir("");

    if (packFound)
        SwitchToNewScreen(SCR_MISSIONPACKLIST);
    else
    {
        SwitchToNewScreen(SCR_NEWGAME);

        if (CGame::bMissionPackGame > 0)
            strncpy(aScreens[CurrentScreen].m_aEntries[0].m_szName, "FESZ_MR", MENU_TEXT_KEY_LENGTH);
        else
            strncpy(aScreens[CurrentScreen].m_aEntries[0].m_szName, "FESZ_QR", MENU_TEXT_KEY_LENGTH);
    }
}

// A mission pack needs its script and its text: without them, show NO_PAK until the player confirms and go back to
// the main game
bool8 CMenuManager::CheckMissionPackValidMenu()
{
    s_native fid1, fid2;

    CFileMgr::SetDirMyDocuments();

    sprintf(gString, "MPACK//MPACK%d//SCR.SCM", CGame::bMissionPackGame);
    fid1 = CFileMgr::OpenFile(gString, "rb");

    sprintf(gString, "MPACK//MPACK%d//TEXT.GXT", CGame::bMissionPackGame);
    fid2 = CFileMgr::OpenFile(gString, "rb");

    CFileMgr::SetDir("");

    if (fid1 > 0 && fid2 > 0)
    {
        CFileMgr::CloseFile(fid1);
        CFileMgr::CloseFile(fid2);
        return true;
    }

    if (fid1 > 0)
        CFileMgr::CloseFile(fid1);
    if (fid2 > 0)
        CFileMgr::CloseFile(fid2);

    CTimer::StartUserPause();

    while (true)
    {
        MessageLoop();
        if (RsGlobal.quit)
            break;
        CPad::UpdatePads();
        FrontEndMenuManager.MessageScreen("NO_PAK", true, false);
        DoRWStuffStartOfFrame(0, 0, 0, 0, 0, 0, 0);
        DoRWStuffEndOfFrame();

        if (CPad::GetPad(0)->GetReturnJustDown() || CPad::GetPad(0)->ButtonCrossJustDown())
            break;
    }

    CTimer::EndUserPause();

    CGame::bMissionPackGame = 0;
    FrontEndMenuManager.DoSettingsBeforeStartingAGame();
    m_field33 = false;

    return false;
}

void CMenuManager::DrawQuitGameScreen()
{
    DisplayTheMouse = false;

    CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth, RsGlobal.screenHeight), CRGBA(0, 0, 0, 255));

    SaveSettings();

    RsEventHandler(rsQUITAPP, NULL);
}

void CMenuManager::DrawContollerScreenExtraText(int StartingYPos)
{
    int x_pos;
    uint32 NumOptions = 0;
    int OptionToDisplay;
    int CurrentYPos = StartingYPos;
    char *ControllerActionText;

    uint8 NewLineSize;

    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            NewLineSize = REDEFINE_LINE_SIZE_FOOT;
        else
            NewLineSize = REDEFINE_LINE_SIZE_FOOT_JOYPAD;
        break;
    case REDEFINE_CAR:
        NewLineSize = REDEFINE_LINE_SIZE_CAR;
        break;
    }

    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            NumOptions = NUM_REDEFINE_FOOT_ACTIONS_MOUSE;
        else
            NumOptions = NUM_REDEFINE_FOOT_ACTIONS;
        break;
    case REDEFINE_CAR:
#ifdef PLATFORM_3DS
        NumOptions = PORT_REDEFINE_CAR_ACTIONS;
#else
        NumOptions = NUM_REDEFINE_CAR_ACTIONS;
#endif
        break;
    }

    for (OptionToDisplay = 0; OptionToDisplay < NumOptions; OptionToDisplay++)
    {
        x_pos = StretchX(REDEFINE_EXTRA_BINDINGS_X);
        UInt32 TimeForFlash = 1500;  // unused: libGTASA's DWARF (944, const 1500)
        int8 OptionOrderToDisplay;

        for (OptionOrderToDisplay = FIRST; OptionOrderToDisplay < NUM_OR_ORDER_STATES; OptionOrderToDisplay++)
        {
            ControllerActionText = ControlsManager.GetControllerSettingTextWithOrderNumber(
                (e_ControllerAction)OptionToDisplay, (eContSetOrder)OptionOrderToDisplay);

            if (ControllerActionText)
            {
                CFont::PrintString(x_pos, StretchY(CurrentYPos), ControllerActionText);
                x_pos += StretchX(REDEFINE_COLUMN_WIDTH);
            }
        }

        if (OptionToDisplay == CurrentOption)
        {
            if (m_EditingControlOptions)
            {
                static bool ColourSwitch = false;
                static UInt32 LastFlash = 0;

                if (GETTIMEINMILLISECONDS() - LastFlash > REDEFINE_FLASH_TIME)
                {
                    ColourSwitch = !ColourSwitch;
                    LastFlash = GETTIMEINMILLISECONDS();
                }

                if (ColourSwitch)
                {
                    CFont::SetColor(CRGBA(0, 0, 0, 255));
                    ControllerActionText = TheText.Get("FEC_QUE");
                    CFont::PrintString(x_pos, CurrentYPos, ControllerActionText);
                    CFont::SetColor(CRGBA(74, 90, 107, 255));
                }
            }
        }

        CurrentYPos += NewLineSize;
    }

    // the DWARF's ErrText (line 992, function level, no location): mobile compiles this PC-only block out, so its
    // locals aren't in the DWARF
    char *ErrText;

    if (m_field1ae8)
    {
        ErrText = ControlsManager.GetButtonComboText((e_ControllerAction)CurrentOption);

        if (ErrText)
        {
            // a named colour, as the asm shows: the original copies it from its stack slot after the constructor,
            // where the two SetColor(CRGBA(...)) temporaries above read theirs through the constructor's eax (with
            // SetColor(CRGBA(200, 50, 50, 255)) it's 58 bytes off). Nothing contradicts it: mobile compiles this
            // PC-only block out, so its DWARF can't list the block's locals (#2387)
            CRGBA ComboColour(200, 50, 50, 255);

            CFont::SetColor(ComboColour);
            CFont::PrintString(x_pos, StretchY(CurrentYPos + 10), ErrText);
        }
    }
}

void CMenuManager::CheckCodesForControls(int WhereInputHasCameFrom)
{
    // unused: libGTASA's DWARF declares the three counts (const 0) and EnterSettingPart (const 1: set, never cleared or
    // read, so no initialiser). Where it's set is Android's reading; the DWARF shows only its value
    int NumOfKeyBoardSettingsAlreadyFound = 0;
    int NumOfMouseSettingsAlreadyFound = 0;
    int NumOfJoySettingsAlreadyFound = 0;
    bool EnterSettingPart;
    bool EscapeKeyPressed = false;
    bool RestrictedKeyPressed = false;

    int Action = OptionToChange;

    eControllerType ArrayToEnter;

    m_field1ae8 = false;

    if (WhereInputHasCameFrom == KEYBOARD)
    {
        if (*pControlEdit == rsESC)
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
            EscapeKeyPressed = true;
        }
        // Fix from SilentPatch (MIT, by Silent): Num5 can be bound, as the 1.01 patch allows. The 1.0 exe refused it
        // here, though the key is read and named like the other numpad keys (CControllerConfigManager, gtaTranslateKey)
        else if (*pControlEdit == 0 || *pControlEdit == rsF1 || *pControlEdit == rsF2 || *pControlEdit == rsF3 ||
                 *pControlEdit == rsF9 || *pControlEdit == rsLEFT_WINDOW_KEY || *pControlEdit == rsRIGHT_WINDOW_KEY ||
                 *pControlEdit == rsRALT)
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
            RestrictedKeyPressed = true;
        }
        else
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
            EnterSettingPart = true;
            ArrayToEnter = KEYBOARD;

            if (ControlsManager.GetControllerKeyAssociatedWithAction((e_ControllerAction)Action, KEYBOARD) != rsNULL)
            {
                if (ControlsManager.GetControllerKeyAssociatedWithAction((e_ControllerAction)Action, KEYBOARD) !=
                    *pControlEdit)
                    ArrayToEnter = OPTIONAL_EXTRA_KEY;
            }
        }
    }
    else if (WhereInputHasCameFrom == MOUSE)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        EnterSettingPart = true;
        ArrayToEnter = MOUSE;
    }
    else if (WhereInputHasCameFrom == JOY_STICK)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        EnterSettingPart = true;
        ArrayToEnter = JOY_STICK;

        if (ControlsManager.GetIsActionAButtonCombo((e_ControllerAction)Action))
            m_field1ae8 = true;
    }

    if (!m_field1ae8 && !EscapeKeyPressed && !RestrictedKeyPressed)
    {
        if (m_DeleteAllNextDefine)
        {
            for (int ArraytoClear = 0; ArraytoClear < MAX_WAYS_OF_CONTROL; ArraytoClear++)
                ControlsManager.ClearSettingsAssociatedWithAction((e_ControllerAction)OptionToChange,
                                                                  (eControllerType)ArraytoClear);

            m_DeleteAllNextDefine = false;
        }

        ControlsManager.ClearSettingsAssociatedWithAction((e_ControllerAction)Action, ArrayToEnter);

        // the deletes and the sets are two chains of tests, which cl threads into one: the registers the loads take
        // show the order it generated them in
        if (WhereInputHasCameFrom == KEYBOARD)
        {
            ControlsManager.DeleteMatchingActionInitiators((e_ControllerAction)Action, *pControlEdit, KEYBOARD);
            ControlsManager.DeleteMatchingActionInitiators((e_ControllerAction)Action, *pControlEdit,
                                                           OPTIONAL_EXTRA_KEY);
        }
        else if (WhereInputHasCameFrom == MOUSE)
            ControlsManager.DeleteMatchingActionInitiators((e_ControllerAction)Action, MouseButtonJustClicked, MOUSE);
        else if (WhereInputHasCameFrom == JOY_STICK)
            ControlsManager.DeleteMatchingActionInitiators((e_ControllerAction)Action, JoyButtonJustClicked, JOY_STICK);

        if (WhereInputHasCameFrom == KEYBOARD)
            ControlsManager.SetControllerKeyAssociatedWithAction((e_ControllerAction)Action, *pControlEdit,
                                                                 ArrayToEnter);
        else if (WhereInputHasCameFrom == MOUSE)
            ControlsManager.SetControllerKeyAssociatedWithAction((e_ControllerAction)Action, MouseButtonJustClicked,
                                                                 ArrayToEnter);
        else if (WhereInputHasCameFrom == JOY_STICK)
            ControlsManager.SetControllerKeyAssociatedWithAction((e_ControllerAction)Action, JoyButtonJustClicked,
                                                                 ArrayToEnter);

        pControlEdit = NULL;
        m_EditingControlOptions = false;
        m_KeyPressedCode = -1;
        m_bJustEnteredOption = false;

        SaveSettings();
    }
    else if (EscapeKeyPressed)
    {
        m_DeleteAllNextDefine = false;
        pControlEdit = NULL;
        m_EditingControlOptions = false;
        m_KeyPressedCode = -1;
        m_bJustEnteredOption = false;
    }
}

void CMenuManager::SaveStatsToFile()
{
    Char *StatsString;
    char StatsDate[9];  // _strdate's "mm/dd/yy" and its terminator
    char *MissionName;
    FILE *fid;
    bool Saved = false;

    // (fix) nothing written when the user's folder isn't there: PC wrote stats.html into the current folder, the game's
    // (CFileMgr::SetDirMyDocuments)
    bool InUserFolder = CFileMgr::SetDirMyDocuments();

    _strdate(StatsDate);

    if (CStats::LastMissionPassedName[0])
        MissionName = TheText.Get(CStats::LastMissionPassedName);
    else
        MissionName = TheText.Get("ITBEG");

    fid = InUserFolder ? fopen("stats.html", "w") : NULL;

    if (fid)
    {
        fprintf(fid, "<title>Grand Theft Auto San Andreas Stats</title>\n");
        fprintf(
            fid,
            "<body bgcolor=\"#000000\" leftmargin=\"10\" topmargin=\"10\" marginwidth=\"10\" marginheight=\"10\">\n");
        fprintf(fid, "<table width=\"560\" align=\"center\" border=\"0\" cellpadding=\"5\" cellspacing=\"0\">\n");
        fprintf(fid, "<tr align=\"center\" valign=\"top\"> \n");
        fprintf(
            fid,
            "<td height=\"59\" colspan=\"2\" bgcolor=\"#000000\"><div align=\"center\"><font color=\"#FFFFFF\" size=\"5\" face=\"Arial, \n");
        fprintf(
            fid,
            "Helvetica, sans-serif\">-------------------------------------------------------------------</font><font \n");
        fprintf(fid, "size=\"5\" face=\"Arial, Helvetica, sans-serif\"><br>\n");
        fprintf(fid, "<strong><font color=\"#FFFFFF\">GRAND THEFT AUTO SAN ANDREAS ");
        fprintf(fid, "%s</font></strong><br><font\n", strupr(GxtCharToAscii(TheText.Get("FEH_STA"), 0)));
        fprintf(
            fid,
            "color=\"#FFFFFF\">-------------------------------------------------------------------</font></font></div></td> </tr>\n");
        fprintf(
            fid,
            "<tr align=\"center\" valign=\"top\" bgcolor=\"#000000\">     <td height=\"22\" colspan=\"2\">&nbsp;</td>  </tr>\n");
        fprintf(fid, "<tr align=\"center\" valign=\"top\" bgcolor=\"#000000\"> \n");
        fprintf(
            fid,
            "<td height=\"40\" colspan=\"2\"> <p><font color=\"#F0000C\" size=\"2\" face=\"Arial, Helvetica, sans-serif\"><strong><font color=\"#F0000C\" size=\"1\">%s: \n",
            GxtCharToAscii(TheText.Get("FES_DAT"), 0));
        fprintf(fid, "%s</font><br>        %s: </strong>", StatsDate, GxtCharToAscii(TheText.Get("FES_CMI"), 0));
        fprintf(fid, "%s<strong><br></strong> </font></p></td></tr>\n", strupr(GxtCharToAscii(MissionName, 0)));
        fprintf(
            fid,
            "<tr align=\"center\" valign=\"top\" bgcolor=\"#000000\"> <td height=\"5\" colspan=\"2\"></td> </tr> <tr align=\"center\" valign=\"top\" bgcolor=\"#000000\"> \n");
        fprintf(
            fid,
            "<td height=\"10\" colspan=\"2\"></td> </tr> <tr align=\"center\" valign=\"top\" bgcolor=\"#000000\"> \n");
        fprintf(
            fid,
            "<td height=\"20\" colspan=\"2\"><font color=\"#F0000C\" size=\"2\" face=\"Arial, Helvetica, sans-serif\"><strong>%s</strong>\n",
            GxtCharToAscii(TheText.Get("CRIMRA"), 0));

        GxtCharStrcpy(gGxtString, (char *)CStats::FindCriminalRatingString());
        StatsString = GxtCharToAscii(gGxtString, 0);

        fprintf(
            fid,
            "%s (%d)</font></td>  </tr>  <tr align=\"left\" valign=\"top\" bgcolor=\"#000000\"><td height=\"10\" colspan=\"2\"></td>  </tr>\n",
            StatsString, CStats::FindCriminalRatingNumber());

        for (uint8 CurrentStatOption = 0; CurrentStatOption < NUM_STATS_CATEGORIES; CurrentStatOption++)
        {
            Int32 LinesWithStuff = CStats::ConstructStatLine(STATS_COUNT_LINES, CurrentStatOption);

            fprintf(
                fid,
                "</font></strong></div></td> </tr> <tr align=\"left\" valign=\"top\" bgcolor=\"#000000\">  <td height=\"25\" colspan=\"2\"></td> </tr>\n");
            fprintf(
                fid,
                "<tr align=\"left\" valign=\"top\"><td height=\"30\" bgcolor=\"#000000\"><font color=\"#009900\" size=\"4\" face=\"Arial, Helvetica, sans-serif\"><strong>\n");

            // the stats screen's categories, in SCR_STATS's order (Menus.cpp); Android's Frontend_PC.cpp numbers them
            // the same, with no names
            switch (CurrentStatOption)
            {
            case 0:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_PLA"), 0));
                break;
            case 1:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_MON"), 0));
                break;
            case 2:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_WEA"), 0));
                break;
            // Fix from SilentPatch (MIT, by Silent): stats.html's GANGS and CRIMES headings (by sndth)
            // aren't swapped. CStats::ConstructStatLine's category 3 is the crime stats and 4 the gang stats (the
            // stats menu's FES_CRI and FES_GAN, in that order), and PC headed 3 GANGS and 4 CRIMES
            case 3:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_CRI"), 0));
                break;
            case 4:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_GAN"), 0));
                break;
            case 5:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_ACH"), 0));
                break;
            case 6:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_MIS"), 0));
                break;
            case 7:
                fprintf(fid, "%s", GxtCharToAscii(TheText.Get("FES_MSC"), 0));
                break;
            }

            fprintf(
                fid,
                "</strong></font></td> <td width=\"500\" align=\"right\" valign=\"middle\" bgcolor=\"#000000\"> <div align=\"right\"><strong><font color=\"#FF0CCC\">\n");

            for (Int32 Line = 0; Line < LinesWithStuff; Line++)
            {
                CStats::ConstructStatLine(Line, CurrentStatOption);

                StatsString = GxtCharToAscii(gGxtString, 0);

                if (StatsString[0])
                    fprintf(
                        fid,
                        "</font></strong></div></td> </tr> <tr align=\"left\" valign=\"top\" bgcolor=\"#000000\">  <td height=\"10\" colspan=\"2\"></td> </tr>\n");

                fprintf(
                    fid,
                    "<tr align=\"left\" valign=\"top\"><td width=\"500\" height=\"22\" bgcolor=\"#555555\"><font color=\"#FFFFFF\" size=\"2\" face=\"Arial, Helvetica, sans-serif\"><strong>\n");

                if (StatsString[0])
                    fprintf(fid, "%s", StatsString);
                else
                    fprintf(fid, " ");

                fprintf(
                    fid,
                    "</strong></font></td> <td width=\"500\" align=\"right\" valign=\"middle\" bgcolor=\"#555555\"> <div align=\"right\"><strong><font color=\"#FFFFFF\">\n");

                StatsString = GxtCharToAscii(gGxtString2, 0);

                if (CStats::m_ThisStatIsABarChart)
                {
                    // a bar chart's stat is out of 1000, shown as a percentage capped at 100 (PrintStats' bar too)
                    float perc_value = atoi(StatsString) / 1000.0f;
                    perc_value = CMaths::Min(perc_value * 100.0f, 100.0f);
                    sprintf(StatsString, "%0.0f%%", perc_value);
                }

                for (uint32 letter_count = 0; StatsString[letter_count] != '\0'; letter_count++)
                {
                    if (StatsString[letter_count] == '|')
                        StatsString[letter_count] = 0xba;  // '|' written as Latin-1's 0xba (º) in the HTML page
                }

                fprintf(fid, "%s", StatsString);
            }
        }

        fprintf(
            fid,
            "</font></strong></div></td> </tr> <tr align=\"left\" valign=\"top\" bgcolor=\"#000000\">  <td height=\"10\" colspan=\"2\"></td> </tr>\n");
        fprintf(
            fid,
            "</table><br><table width=\"560\" border=\"0\"  align=\"center\" cellspacing=\"0\" cellpadding=\"5\"><tr align=\"center\" valign=\"middle\" bgcolor=\"#000000\">");
        fprintf(
            fid,
            "<td><font color=\"#F0000C\" size=\"2\" face=\"Arial, Helvetica, sans-serif\"><a href=\"http://www.rockstargames.com/sanandreas\">rockstargames.com/sanandreas</a></font></td>\n");
        fprintf(
            fid,
            "<td><font color=\"#F0000C\" size=\"2\" face=\"Arial, Helvetica, sans-serif\"><a href=\"http://www.rockstargames.com\">rockstargames.com</a></font></td>\n");
        fprintf(
            fid,
            "<td><font color=\"#F0000C\" size=\"2\" face=\"Arial, Helvetica, sans-serif\">&nbsp;<a href=\"http://www.rockstarnorth.com\">rockstarnorth.com</a></font></td></tr>\n");
        fprintf(fid, "</table>\n</body>\n");

        // (fix) a write that failed (a full disk) is a failure too; PC didn't look at fprintf's or fclose's result
        Saved = !ferror(fid);
        if (fclose(fid) != 0)
            Saved = false;
    }

    CFileMgr::SetDir("");

    // (fix) PC said FET_STS, "stats saved", whether or not stats.html was written (no user folder, a read-only one,
    // a full disk); a failure says FET_STF, a text 1.0 hasn't
    SetHelperText(Saved ? HELPER_SAVED_STATS : HELPER_SAVE_STATS_FAILED);
}

void CMenuManager::DisplayHelperText(char *passedHelper)
{
#ifdef PLATFORM_3DS
    if (PortFrontendDrawHelperText(this, passedHelper))
        return;
#endif
    char *pHelperString;
    static bool ColourSwitch = false; // unused: libGTASA's DWARF lists it with the statics (line 1727)
    static UInt32 LastFlash = 0;
    int fade_value = 255;

    if (CurrentScreen != SCR_MAP)
        CFont::SetScale(StretchX(0.4f), StretchY(0.6f));
    else
        CFont::SetScale(StretchX(0.4f), StretchY(0.5f));

    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetEdge(0);

    if (passedHelper)
    {
        pHelperString = TheText.Get(passedHelper);
        CFont::SetColor(CRGBA(255, 255, 255, 255));
        CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
    }
    else
    {
        // helper messages 0 and 1 stay; the others fade out from DefaultsFadeCounter (HELPER_FADE_START, set with the message), HELPER_FADE_STEP
        // every HELPER_FADE_TIME ms, and reset to 0 when it runs out
        if (CurrentHelperMessage != HELPER_NONE && CurrentHelperMessage != HELPER_APPLY)
        {
            // A fix of PC's own frame-rate dependence (#4956, GTA_FIXES: the wiki's Fixes page). The fade steps in a
            // frame more than HELPER_FADE_TIME (10) ms after the last step, which at 25 fps is every frame and at 300 one
            // frame in 4, so a helper text faded out in 6 s at 25 fps and 2 s at 140 and 300. Here a step is taken once a
            // frame that starts a new HELPER_FADE_FRAME_MS, one of PC's 25 fps frames, so at 25 fps nothing changes
            if (CTimer::IsNewStepSince(GETTIMEINMILLISECONDS(), LastFlash, HELPER_FADE_FRAME_MS))
            {
                LastFlash = GETTIMEINMILLISECONDS();
                DefaultsFadeCounter -= HELPER_FADE_STEP;
            }

            if (DefaultsFadeCounter < 1)
                ResetHelperText();

            fade_value = DefaultsFadeCounter;

            if (fade_value > 255)
                fade_value = 255;
        }

        CFont::SetColor(CRGBA(255, 255, 255, fade_value));

        switch (CurrentHelperMessage)
        {
        case HELPER_SCAN_SUCCESS:
            pHelperString = TheText.Get("FEA_SCS");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        case HELPER_SCAN_FAILED:
            pHelperString = TheText.Get("FEA_SCF");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        case HELPER_DEFAULTS:
            pHelperString = TheText.Get("FET_HRD");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        case HELPER_ORIGINAL:
            pHelperString = TheText.Get("FET_RSO");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        case HELPER_SAVED_STATS:
            pHelperString = TheText.Get("FET_STS");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        case HELPER_SAVE_STATS_FAILED:
        {
            // not PC's (SaveStatsToFile's failure). 1.0's texts have no FET_STF; the releases' texts, built from
            // sa_data_files (README, "The data files"), add it in each language, and its English text stands in for
            // it in a text without it, as GOODBOY's does
            static char SaveStatsFailedText[] = "FAILED TO SAVE STATS TO 'STATS.HTML'";
            pHelperString = TheText.Get("FET_STF");
            if (pHelperString[0] == '\0')
                pHelperString = SaveStatsFailedText;
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        }
        case HELPER_DISPLAY_NEXT_START:
        {
            // not PC's: the Screen page's Monitor row (#5683). Its text (FED_DNX) is sa_data_files' in each language,
            // with its English standing in for a text without it, as FET_STF's does
            static char NextStartText[] = "THE GAME OPENS ON THIS DISPLAY AT THE NEXT START";
            pHelperString = TheText.Get("FED_DNX");
            if (pHelperString[0] == '\0')
                pHelperString = NextStartText;
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        }
        case HELPER_APPLY:
            pHelperString = TheText.Get("FET_APP");
            CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
            break;
        default:
            switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
            {
            case MENUOPT_SCAN:
                pHelperString = TheText.Get("FEH_SNC");
                CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
                break;
            case MENUOPT_JUMP:
            case MENUOPT_JUMP_MOUSEJOYPAD:
            case MENUOPT_JUMP_CONTROLS_FOOT:
            case MENUOPT_JUMP_CONTROLS_CAR:
                pHelperString = TheText.Get("FEH_JMP");
                CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
                break;
            case MENUOPT_BACK:
                pHelperString = TheText.Get("FEH_BPO");
                CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
                break;
            case MENUOPT_RESOLUTION:
                pHelperString = TheText.Get("FET_MIG");
                CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), pHelperString);
                break;
            default:
                if (CurrentScreen == SCR_STATS)
                    pHelperString = TheText.Get("FEH_SSA");
                else
                    pHelperString = TheText.Get("FET_MIG");

                if (CurrentScreen == SCR_MAP)
                    CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(2.0f),
                                                 pHelperString);
                else
                    CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM),
                                                 pHelperString);
                break;
            }
            break;
        }
    }
}

bool8 CMenuManager::CheckRedefineControlInput()
{
    if (m_EditingControlOptions)
    {
        if (m_bJustEnteredOption)
            m_bJustEnteredOption = false;
        else
        {
            pControlEdit = CPad::EditCodesForControls(pControlEdit, 1);
            MouseButtonJustClicked = NO_BUTTON;
            JoyButtonJustClicked = NO_JOYBUTTONS;

            if (CPad::GetPad(0)->GetLeftMouseButtonJustDown())
                MouseButtonJustClicked = LEFT_MS_BUTTON;
            else if (CPad::GetPad(0)->GetRightMouseButtonJustDown())
                MouseButtonJustClicked = RIGHT_MS_BUTTON;
            else if (CPad::GetPad(0)->GetMiddleMouseButtonJustDown())
                MouseButtonJustClicked = MIDDLE_MS_BUTTON;
            else if (CPad::GetPad(0)->GetMouseWheelForwardJustDown())
                MouseButtonJustClicked = WHEEL_MS_UP;
            else if (CPad::GetPad(0)->GetMouseWheelBackwardJustDown())
                MouseButtonJustClicked = WHEEL_MS_DOWN;
            else if (CPad::GetPad(0)->GetFirstXButtonMouseButtonJustDown())
                MouseButtonJustClicked = FIRST_MS_X_BUTTON;
            else if (CPad::GetPad(0)->GetSecondXButtonMouseButtonJustDown())
                MouseButtonJustClicked = SECOND_MS_X_BUTTON;

            JoyButtonJustClicked = ControlsManager.GetJoyButtonJustDown();

            eControllerType ControllerTypeJustUsed;

            if (JoyButtonJustClicked)
                ControllerTypeJustUsed = JOY_STICK;

            if (MouseButtonJustClicked)
                ControllerTypeJustUsed = MOUSE;

            // the bracket is libGTASA's: its row 2277 has a column for it
            if ((*pControlEdit) != rsNULL)
                ControllerTypeJustUsed = KEYBOARD;

            if (CanBeDefined)
            {
                if (m_DeleteAllBoundControls)
                {
                    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);

                    int ArraytoClear = 0; // libGTASA's DWARF (const 0, in this block): its use isn't in the code

                    CanBeDefined = false;
                    m_DeleteAllNextDefine = true;
                    m_DeleteAllBoundControls = false;
                }
                else
                {
                    if (*pControlEdit != rsNULL || MouseButtonJustClicked || JoyButtonJustClicked)
                        CheckCodesForControls(ControllerTypeJustUsed);

                    JustExitedRedefine = true;
                }
            }
            else
            {
                pControlEdit = NULL;
                m_EditingControlOptions = false;
                m_KeyPressedCode = -1;
                m_bJustEnteredOption = false;
            }
        }
    }

    if (m_fieldec || pControlEdit)
        return true;
    return false;
}

void CMenuManager::DrawControllerBound(uint16 StartingYPos, bool bOppositeScreen)
{
    uint8 NewLineSize;

    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            NewLineSize = REDEFINE_LINE_SIZE_FOOT;
        else
            NewLineSize = REDEFINE_LINE_SIZE_FOOT_JOYPAD;
        break;
    case REDEFINE_CAR:
        NewLineSize = REDEFINE_LINE_SIZE_CAR;
        break;
    }
#ifdef PLATFORM_3DS
    NewLineSize = PORT_REDEFINE_LINE;
#endif

    int x_pos;
    int OptionToDisplay = 0;
    int OptionProcessing = 0;
    int CurrentYPos = StretchY(StartingYPos);
    char *ControllerActionText;
    uint8 NumOptions;

    // rows of ControllerActionsAvailableOnFoot/InCar to list: with mouse and keyboard (m_ControlMethod 0) the
    // on-foot screen stops before the last six (the look actions, CONT_CAM_CENTRE and CONT_FIRE_ALT: the mouse does those)
    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            NumOptions = NUM_REDEFINE_FOOT_ACTIONS_MOUSE;
        else
            NumOptions = NUM_REDEFINE_FOOT_ACTIONS;
        break;
    case REDEFINE_CAR:
#ifdef PLATFORM_3DS
        NumOptions = PORT_REDEFINE_CAR_ACTIONS;
#else
        NumOptions = NUM_REDEFINE_CAR_ACTIONS;
#endif
        break;
    }

    OptionProcessing = 0;

    StretchY(StartingYPos);

#ifdef PLATFORM_3DS
    int FirstRow = PortFrontendRedefineFirst(ListSelection, NumOptions);
#endif

    while (OptionProcessing < NumOptions)
    {
        x_pos = StretchX(REDEFINE_BINDINGS_X);
#ifdef PLATFORM_3DS
        // Push scrolled-out binding rows offscreen rather than skipping loop logic that updates flags.
        x_pos = StretchX(PORT_REDEFINE_BINDINGS_X);
        if (OptionProcessing < FirstRow || OptionProcessing >= FirstRow + PORT_REDEFINE_ROWS)
            CurrentYPos = -RsGlobal.screenHeight;
        else
            CurrentYPos = StretchY(StartingYPos + (OptionProcessing - FirstRow) * NewLineSize);
#endif
        char *NoOptionSetText;
        UInt32 TimeForFlash = 1500;  // unused: libGTASA's DWARF (1073, const 1500)
        int OptionOrderToDisplay = FIRST;
        int NumOfOptionsFoundWithOrder = 0;

        CFont::SetColor(CRGBA(255, 255, 255, 255));

        switch (RedefiningControls)
        {
        case REDEFINE_FOOT:
            switch (ControllerActionsAvailableOnFoot[OptionProcessing])
            {
            case CONT_FIRE:
                OptionToDisplay = PED_FIREWEAPON;
                break;
            case CONT_FIRE_ALT:
                OptionToDisplay = PED_FIREWEAPON_ALT;
                break;
            case CONT_NEXT_WEP:
                OptionToDisplay = PED_CYCLE_WEAPON_RIGHT;
                break;
            case CONT_PREV_WEP:
                OptionToDisplay = PED_CYCLE_WEAPON_LEFT;
                break;
            case CONT_CONVERSATION_YES:
                OptionToDisplay = CONVERSATION_YES;
                break;
            case CONT_GROUP_CONTROL_FWD:
                OptionToDisplay = GROUP_CONTROL_FWD;
                break;
            case CONT_GROUP_CONTROL_BWD:
                OptionToDisplay = GROUP_CONTROL_BWD;
                break;
            case CONT_CONVERSATION_NO:
                OptionToDisplay = CONVERSATION_NO;
                break;
            case CONT_FORWARD:
                OptionToDisplay = GO_FORWARD;
                break;
            case CONT_BACKWARD:
                OptionToDisplay = GO_BACK;
                break;
            case CONT_LEFT:
                OptionToDisplay = GO_LEFT;
                break;
            case CONT_RIGHT:
                OptionToDisplay = GO_RIGHT;
                break;
            case CONT_ZOOM_IN:
                OptionToDisplay = PED_SNIPER_ZOOM_IN;
                break;
            case CONT_ZOOM_OUT:
                OptionToDisplay = PED_SNIPER_ZOOM_OUT;
                break;
            case CONT_VEHICLE_ENTER_EXIT:
                OptionToDisplay = VEHICLE_ENTER_EXIT;
                break;
            case CONT_CHANGE_RADIO_STATION_UP:
                OptionToDisplay = -1;
                break;
            case CONT_CHANGE_RADIO_STATION_DN:
                OptionToDisplay = -1;
                break;
            case CONT_RADIO_TRACK_SKIP:
                OptionToDisplay = -1;
                break;
            case CONT_HORN:
                OptionToDisplay = -1;
                break;
            case CONT_SUBMISSIONS:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_CAMERA:
                OptionToDisplay = CAMERA_CHANGE_VIEW_ALL_SITUATIONS;
                break;
            case CONT_JUMPING:
                OptionToDisplay = PED_JUMPING;
                break;
            case CONT_SPRINT:
                OptionToDisplay = PED_SPRINT;
                break;
            case CONT_HANDBRAKE:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_TARGET:
                OptionToDisplay = PED_LOCK_TARGET;
                break;
            case CONT_DUCK:
                OptionToDisplay = PED_DUCK;
                break;
            case CONT_ANSWER_PHONE:
                OptionToDisplay = PED_ANSWER_PHONE;
                break;
            case CONT_WALK:
                OptionToDisplay = PED_WALK;
                break;
            case CONT_LOOKBEHIND:
                OptionToDisplay = PED_LOOKBEHIND;
                break;
            case CONT_MOUSELOOK:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_LOOKLEFT:
                if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
                    OptionToDisplay = REDEFINE_NO_ACTION;
                else
                    OptionToDisplay = PED_1RST_PERSON_LOOK_LEFT;
                break;
            case CONT_LOOKRIGHT:
                if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
                    OptionToDisplay = REDEFINE_NO_ACTION;
                else
                    OptionToDisplay = PED_1RST_PERSON_LOOK_RIGHT;
                break;
            case CONT_TURRETLEFT:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_TURRETRIGHT:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_TURRETUP:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_TURRETDOWN:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_1RST_PERSON_LOOK_UP:
                OptionToDisplay = PED_1RST_PERSON_LOOK_UP;
                break;
            case CONT_1RST_PERSON_LOOK_DN:
                OptionToDisplay = PED_1RST_PERSON_LOOK_DOWN;
                break;
            case CONT_CAM_CENTRE:
                OptionToDisplay = PED_CENTER_CAMERA_BEHIND_PLAYER;
                break;
            }
            break;
        case REDEFINE_CAR:
            switch (ControllerActionsAvailableInCar[OptionProcessing])
            {
            case CONT_FIRE:
                OptionToDisplay = VEHICLE_FIREWEAPON;
                break;
            case CONT_FIRE_ALT:
                OptionToDisplay = VEHICLE_FIREWEAPON_ALT;
                break;
            case CONT_NEXT_WEP:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_PREV_WEP:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_CONVERSATION_YES:
                OptionToDisplay = CONVERSATION_YES;
                break;
            case CONT_GROUP_CONTROL_FWD:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_GROUP_CONTROL_BWD:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_CONVERSATION_NO:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_FORWARD:
                OptionToDisplay = VEHICLE_ACCELERATE;
                break;
            case CONT_BACKWARD:
                OptionToDisplay = VEHICLE_BRAKE;
                break;
            case CONT_LEFT:
                OptionToDisplay = VEHICLE_STEER_LEFT;
                break;
            case CONT_RIGHT:
                OptionToDisplay = VEHICLE_STEER_RIGHT;
                break;
            case CONT_UP:
                OptionToDisplay = VEHICLE_STEER_UP;
                break;
            case CONT_DOWN:
                OptionToDisplay = VEHICLE_STEER_DOWN;
                break;
            case CONT_ZOOM_IN:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_ZOOM_OUT:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_VEHICLE_ENTER_EXIT:
                OptionToDisplay = VEHICLE_ENTER_EXIT;
                break;
            case CONT_CHANGE_RADIO_STATION_UP:
                OptionToDisplay = VEHICLE_RADIO_STATION_UP;
                break;
            case CONT_CHANGE_RADIO_STATION_DN:
                OptionToDisplay = VEHICLE_RADIO_STATION_DOWN;
                break;
            case CONT_RADIO_TRACK_SKIP:
                OptionToDisplay = VEHICLE_RADIO_TRACK_SKIP;
                break;
            case CONT_HORN:
                OptionToDisplay = VEHICLE_HORN;
                break;
            case CONT_SUBMISSIONS:
                OptionToDisplay = TOGGLE_SUBMISSIONS;
                break;
            case CONT_CAMERA:
                OptionToDisplay = CAMERA_CHANGE_VIEW_ALL_SITUATIONS;
                break;
            case CONT_JUMPING:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_SPRINT:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_HANDBRAKE:
                OptionToDisplay = VEHICLE_HANDBRAKE;
                break;
            case CONT_TARGET:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_DUCK:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_ANSWER_PHONE:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_WALK:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_LOOKBEHIND:
                OptionToDisplay = VEHICLE_LOOKBEHIND;
                break;
            case CONT_MOUSELOOK:
                OptionToDisplay = VEHICLE_MOUSELOOK;
                break;
            case CONT_LOOKLEFT:
                OptionToDisplay = VEHICLE_LOOKLEFT;
                break;
            case CONT_LOOKRIGHT:
                OptionToDisplay = VEHICLE_LOOKRIGHT;
                break;
            case CONT_TURRETLEFT:
                OptionToDisplay = VEHICLE_TURRETLEFT;
                break;
            case CONT_TURRETRIGHT:
                OptionToDisplay = VEHICLE_TURRETRIGHT;
                break;
            case CONT_TURRETUP:
                OptionToDisplay = VEHICLE_TURRETDOWN;
                break;
            case CONT_TURRETDOWN:
                OptionToDisplay = VEHICLE_TURRETUP;
                break;
            case CONT_1RST_PERSON_LOOK_UP:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_1RST_PERSON_LOOK_DN:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            case CONT_CAM_CENTRE:
                OptionToDisplay = REDEFINE_NO_ACTION;
                break;
            }
            break;
        }

        if (ListSelection == OptionProcessing && !bOppositeScreen)
        {
            Int16 TopBox = StartingYPos + ListSelection * NewLineSize + 1;

#ifdef PLATFORM_3DS
            TopBox = StartingYPos + (ListSelection - FirstRow) * NewLineSize + PORT_REDEFINE_BAR_TOP;
            CSprite2d::DrawRect(CRect(StretchX(PORT_REDEFINE_BINDINGS_X - 10.0f), StretchY(TopBox),
                                      StretchX(PORT_REDEFINE_SCROLL_X - 4.0f), StretchY(TopBox + NewLineSize)),
                                CRGBA(172, 203, 241, 255));
#else
            CSprite2d::DrawRect(CRect(StretchX(260.0f), StretchY(TopBox), RsGlobal.screenWidth - StretchX(20.0f),
                                      StretchY(TopBox + 10)),
                                CRGBA(172, 203, 241, 255));
#endif
            CFont::SetColor(CRGBA(255, 255, 255, 255));
#ifdef PLATFORM_3DS
            // Use black text because white bindings are unreadable over the light highlight bar.
            CFont::SetColor(CRGBA(0, 0, 0, 255));
#endif
        }

        CFont::SetOrientation(FO_LEFT);
        CFont::SetScale(StretchX(0.3f), StretchY(0.6f));
#ifdef PLATFORM_3DS
        CFont::SetScale(StretchX(PORT_REDEFINE_BINDING_SCALE_X), StretchY(PORT_REDEFINE_SCALE_Y));
#endif
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        CFont::SetWrapx(RsGlobal.screenWidth + StretchX(100.0f));

        for (; OptionOrderToDisplay < NUM_OR_ORDER_STATES && OptionToDisplay != REDEFINE_NO_ACTION &&
                                           !(m_DeleteAllNextDefine && ListSelection == OptionProcessing);
             OptionOrderToDisplay++)
        {
            ControllerActionText = ControlsManager.GetControllerSettingTextWithOrderNumber(
                (e_ControllerAction)OptionToDisplay, (eContSetOrder)OptionOrderToDisplay);

            if (ControllerActionText)
                NumOfOptionsFoundWithOrder++;

            if (ControllerActionText)
            {
#ifdef PLATFORM_3DS
                PortFrontendRedefineFit(ControllerActionText, StretchX(PORT_REDEFINE_BINDING_SCALE_X),
                                        StretchY(PORT_REDEFINE_SCALE_Y),
                                        StretchX(PORT_REDEFINE_BINDINGS_X + PORT_REDEFINE_BINDING_WIDTH) - x_pos);
#endif
                if (!bOppositeScreen)
                    CFont::PrintString(x_pos, CurrentYPos, ControllerActionText);

#ifdef PLATFORM_3DS
                x_pos += CFont::GetStringWidth(ControllerActionText, true, false) + StretchX(10.0f);
#else
                x_pos += StretchX(REDEFINE_COLUMN_WIDTH);
#endif
            }
        }

        // OptionToDisplay REDEFINE_NO_ACTION: an action this screen lists without bindings; REDEFINE_COMBO is never
        // set here, so FEC_CMP's branch is dead
        if (OptionToDisplay != REDEFINE_NO_ACTION)
        {
            if (OptionToDisplay == REDEFINE_COMBO)
            {
                CFont::SetColor(CRGBA(0, 0, 0, 255));

                if (!bOppositeScreen)
                    CFont::PrintString(x_pos, CurrentYPos, TheText.Get("FEC_CMP"));
            }
            else if (NumOfOptionsFoundWithOrder == 0)
            {
#ifdef PLATFORM_3DS
                // Leave menu exit unblocked because controls are read-only on 3DS.
#else
                MenuIsAbleToQuit = false;
#endif

                if (ListSelection != OptionProcessing)
                {
                    CFont::SetColor(CRGBA(200, 50, 50, 255));

                    if (!bOppositeScreen)
                        CFont::PrintString(x_pos, CurrentYPos, TheText.Get("FEC_UNB"));
                }
                else if (!m_EditingControlOptions)
                {
                    CFont::SetColor(CRGBA(200, 50, 50, 255));

                    if (!bOppositeScreen)
                        CFont::PrintString(x_pos, CurrentYPos, TheText.Get("FEC_UNB"));
                }
            }
        }

        if (OptionProcessing == ListSelection && OptionToDisplay != REDEFINE_NO_ACTION && OptionToDisplay != REDEFINE_COMBO)
        {
            OptionToChange = OptionToDisplay;

            if (m_EditingControlOptions)
            {
                static bool8 ColourSwitch = false;
                static UInt32 LastFlash = 0;

                if (GETTIMEINMILLISECONDS() - LastFlash > REDEFINE_FLASH_TIME)
                {
                    ColourSwitch = !ColourSwitch;
                    LastFlash = GETTIMEINMILLISECONDS();
                }

                if (ColourSwitch)
                {
                    CFont::SetColor(CRGBA(0, 0, 0, 255));
                    NoOptionSetText = TheText.Get("FEC_QUE");

                    if (!bOppositeScreen)
                        CFont::PrintString(x_pos, CurrentYPos, NoOptionSetText);
                }

#ifndef PLATFORM_3DS
                if (!m_DeleteAllBoundControls)
                    DisplayHelperText((char *)"FET_RIG");
                else
                    DisplayHelperText((char *)"FET_CIG");
#endif

                CanBeDefined = true;
            }
            else
            {
#ifndef PLATFORM_3DS
                // Omit the clear-binding prompt because 3DS controls cannot be rebound.
                DisplayHelperText((char *)"FET_CIG");
#endif
                CanBeDefined = false;
                m_DeleteAllBoundControls = false;
            }
        }
#ifndef PLATFORM_3DS
        else if (OptionProcessing == ListSelection)
            DisplayHelperText((char *)"FET_EIG");
#endif

        OptionProcessing++;

        CurrentYPos = StretchY(StartingYPos + OptionProcessing * NewLineSize);
    }
}

// PC's: the keyboard is read through CPad's key states rather than Android's LIB_KeyboardIsDown, the analogue stick
// moves the selection too, max_list_items comes from a switch on RedefiningControls, and Return only counts
// when m_field30 is negative (no CMenuSystem menu)
void CMenuManager::RedefineScreenUserInput(bool8 *EnterMenuOption, bool8 *GoBackOneMenu)
{
    if (m_EditingControlOptions)
        return;

    uint8 max_list_items;

    if (CurrentScreen == SCR_CONTROLLER_REDEFINE)
    {
        switch (RedefiningControls)
        {
        case REDEFINE_FOOT:
            if (!m_ControlMethod)
                max_list_items = NUM_REDEFINE_FOOT_ACTIONS_MOUSE;
            else
                max_list_items = NUM_REDEFINE_FOOT_ACTIONS;
            break;
        case REDEFINE_CAR:
#ifdef PLATFORM_3DS
            max_list_items = PORT_REDEFINE_CAR_ACTIONS;
#else
            max_list_items = NUM_REDEFINE_CAR_ACTIONS;
#endif
            break;
        }
    }

#ifdef PLATFORM_3DS
    // Disable control rebinding and clearing because 3DS bindings come from fixed port tables.
    JustExitedRedefine = false;
#else
    if ((CPad::GetPad(0)->GetReturnJustDown() && m_field30 < 0) || CPad::GetPad(0)->ButtonCrossJustDown())
    {
        DisplayTheMouse = false;
        *EnterMenuOption = true;
    }

    if (CPad::GetPad(0)->GetBackspaceJustDown() && CurrentScreen == SCR_CONTROLLER_REDEFINE && !JustExitedRedefine)
    {
        MouseInBounds = NO_SELECTION;
        m_EditingControlOptions = true;
        m_bJustEnteredOption = true;
        m_DeleteAllBoundControls = true;
        pControlEdit = &m_KeyPressedCode;
    }
    else
        JustExitedRedefine = false;
#endif

    static UInt32 LastPressed;

    if (GETTIMEINMILLISECONDS() - LastPressed > MENU_KEY_REPEAT_TIME)
    {
        for (Int8 counta = 0; counta < NUM_MENU_KEYS; counta++)
            key_pressed[counta] = false;

        LastPressed = GETTIMEINMILLISECONDS();
    }

    bool8 CursorMovement = false;

    if (CPad::GetPad(0)->NewKeyState.kUP || CPad::GetPad(0)->GetAnaloguePadUp() || CPad::GetPad(0)->DPadUpJustDown())
    {
        CursorMovement = true;
        DisplayTheMouse = false;
    }
    else if (CPad::GetPad(0)->GetMouseWheelForwardJustDown())
    {
        CursorMovement = true;
        DisplayTheMouse = true;
    }

    if (CursorMovement)
    {
        if (!key_pressed[MENU_KEY_UP])
        {
            key_pressed[MENU_KEY_UP] = true;
            LastPressed = GETTIMEINMILLISECONDS();

            if (ListSelection == 0)
                ListSelection = max_list_items - 1;
            else if (ListSelection > 0)
                ListSelection--;
        }
    }
    else
        key_pressed[MENU_KEY_UP] = false;

    CursorMovement = false;

    if (CPad::GetPad(0)->NewKeyState.kDOWN || CPad::GetPad(0)->GetAnaloguePadDown() ||
        CPad::GetPad(0)->DPadDownJustDown())
    {
        CursorMovement = true;
        DisplayTheMouse = false;
    }
    else if (CPad::GetPad(0)->GetMouseWheelBackwardJustDown())
    {
        CursorMovement = true;
        DisplayTheMouse = true;
    }

    if (CursorMovement)
    {
        if (!key_pressed[MENU_KEY_DOWN])
        {
            key_pressed[MENU_KEY_DOWN] = true;
            LastPressed = GETTIMEINMILLISECONDS();

            if (ListSelection == max_list_items - 1)
                ListSelection = 0;
            else if (ListSelection < max_list_items - 1)
                ListSelection++;
        }
    }
    else
        key_pressed[MENU_KEY_DOWN] = false;

    if (CPad::GetPad(0)->GetEscapeJustDown() || CPad::GetPad(0)->ButtonTriangleJustDown())
    {
        DisplayTheMouse = false;
        *GoBackOneMenu = true;
    }

#ifdef PLATFORM_3DS
    // Map the 3DS B button to cancel and step back one menu screen.
    if (CPad::GetPad(0)->ButtonCircleJustDown())
    {
        DisplayTheMouse = false;
        *GoBackOneMenu = true;
    }
#endif

    if (CPad::GetPad(0)->GetLeftMouseButtonJustDown())
    {
        if (MouseInBounds == BACK_MENU_ITEM)
            *GoBackOneMenu = true;
    }

    if (CPad::GetPad(0)->GetLeftMouseButtonJustDown())
    {
        if (MouseInBounds == GAME_SELECTION)
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
            MouseInBounds = GAME_CLICK_SELECTION;
        }
    }

    if (*GoBackOneMenu)
    {
        if (MenuIsAbleToQuit)
        {
            // check the other screen's controls too: bOppositeScreen counts its unbound actions without drawing
            RedefiningControls = !RedefiningControls;

            DrawControllerBound(REDEFINE_LIST_Y, true);

            if (!MenuIsAbleToQuit)
                DisplayWarningScreenForUnboundControls =
                    !RedefiningControls ? REDEFINE_ERROR_UNBOUND_FOOT : REDEFINE_ERROR_UNBOUND_VEHICLE;
        }
        else
            DisplayWarningScreenForUnboundControls = REDEFINE_ERROR_UNBOUND_GENERAL;
    }
}

void CMenuManager::DrawControllerSetupScreen()
{
    char *ControllerList[NUM_OF_CLASSIC_ACTIONS + 1];  // NULL-terminated

    ControllerList[CONT_FIRE] = TheText.Get("FEC_FIR");
    ControllerList[CONT_FIRE_ALT] = TheText.Get("FEC_FIA");
    ControllerList[CONT_NEXT_WEP] = TheText.Get("FEC_NWE");
    ControllerList[CONT_PREV_WEP] = TheText.Get("FEC_PWE");

    if (RedefiningControls == REDEFINE_FOOT)
    {
        ControllerList[CONT_FORWARD] = TheText.Get("FEC_FOR");
        ControllerList[CONT_BACKWARD] = TheText.Get("FEC_BAC");
        ControllerList[CONT_CONVERSATION_YES] = TheText.Get("FEC_COY");
    }
    else
    {
        ControllerList[CONT_FORWARD] = TheText.Get("FEC_ACC");
        ControllerList[CONT_BACKWARD] = TheText.Get("FEC_BRA");
        ControllerList[CONT_CONVERSATION_YES] = TheText.Get("FEC_TSK");
    }

    ControllerList[CONT_LEFT] = TheText.Get("FEC_LEF");
    ControllerList[CONT_RIGHT] = TheText.Get("FEC_RIG");
    ControllerList[CONT_UP] = TheText.Get("FEC_PLU");
    ControllerList[CONT_DOWN] = TheText.Get("FEC_PLD");
    ControllerList[CONT_CONVERSATION_NO] = TheText.Get("FEC_CON");
    ControllerList[CONT_GROUP_CONTROL_FWD] = TheText.Get("FEC_GPF");
    ControllerList[CONT_GROUP_CONTROL_BWD] = TheText.Get("FEC_GPB");
    ControllerList[CONT_ZOOM_IN] = TheText.Get("FEC_ZIN");
    ControllerList[CONT_ZOOM_OUT] = TheText.Get("FEC_ZOT");
    ControllerList[CONT_VEHICLE_ENTER_EXIT] = TheText.Get("FEC_EEX");
    ControllerList[CONT_CHANGE_RADIO_STATION_UP] = TheText.Get("FEC_RSC");
    ControllerList[CONT_CHANGE_RADIO_STATION_DN] = TheText.Get("FEC_RSP");
    ControllerList[CONT_RADIO_TRACK_SKIP] = TheText.Get("FEC_RTS");
    ControllerList[CONT_HORN] = TheText.Get("FEC_HRN");
    ControllerList[CONT_SUBMISSIONS] = TheText.Get("FEC_SUB");
    ControllerList[CONT_CAMERA] = TheText.Get("FEC_CMR");
    ControllerList[CONT_JUMPING] = TheText.Get("FEC_JMP");
    ControllerList[CONT_SPRINT] = TheText.Get("FEC_SPN");
    ControllerList[CONT_HANDBRAKE] = TheText.Get("FEC_HND");
    ControllerList[CONT_TARGET] = TheText.Get("FEC_TAR");
    ControllerList[CONT_DUCK] = TheText.Get("FEC_CRO");
    ControllerList[CONT_ANSWER_PHONE] = TheText.Get("FEC_ANS");
    ControllerList[CONT_WALK] = TheText.Get("FEC_PDW");
    ControllerList[CONT_TURRETLEFT] = TheText.Get("FEC_TFL");
    ControllerList[CONT_TURRETRIGHT] = TheText.Get("FEC_TFR");
    ControllerList[CONT_TURRETUP] = TheText.Get("FEC_TFU");
    ControllerList[CONT_TURRETDOWN] = TheText.Get("FEC_TFD");
    ControllerList[CONT_LOOKBEHIND] = TheText.Get("FEC_LBA");
    ControllerList[CONT_MOUSELOOK] = TheText.Get("FEC_VML");
    ControllerList[CONT_LOOKLEFT] = TheText.Get("FEC_LOL");
    ControllerList[CONT_LOOKRIGHT] = TheText.Get("FEC_LOR");
    ControllerList[CONT_1RST_PERSON_LOOK_DN] = TheText.Get("FEC_LUD");
    ControllerList[CONT_1RST_PERSON_LOOK_UP] = TheText.Get("FEC_LDU");
    ControllerList[CONT_CAM_CENTRE] = TheText.Get("FEC_CEN");
    ControllerList[NUM_OF_CLASSIC_ACTIONS] = NULL;

    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    CFont::SetScale(StretchX(0.9f), StretchY(1.7f));
    CFont::SetEdge(0);
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE));
    CFont::SetOrientation(FO_RIGHT);

#ifdef PLATFORM_3DS
    AsciiToGxtChar("New 3DS", gGxtString);
    CFont::PrintString(RsGlobal.screenWidth - StretchX(48.0f), StretchY(11.0f), gGxtString);
#else
    if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
        CFont::PrintString(RsGlobal.screenWidth - StretchX(48.0f), StretchY(11.0f), TheText.Get("FET_SCN"));
    else
        CFont::PrintString(RsGlobal.screenWidth - StretchX(48.0f), StretchY(11.0f), TheText.Get("FET_CCN"));
#endif

    CFont::SetOrientation(FO_LEFT);

    uint8 NewLineSize;

    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        CFont::PrintString(StretchX(48.0f), StretchY(11.0f), TheText.Get("FET_CFT"));

        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            NewLineSize = REDEFINE_LINE_SIZE_FOOT;
        else
            NewLineSize = REDEFINE_LINE_SIZE_FOOT_JOYPAD;
        break;
    case REDEFINE_CAR:
        CFont::PrintString(StretchX(48.0f), StretchY(11.0f), TheText.Get("FET_CCR"));
        NewLineSize = REDEFINE_LINE_SIZE_CAR;
        break;
    }

    CSprite2d::DrawRect(CRect(StretchX(20.0f), StretchY(50.0f), RsGlobal.screenWidth - StretchX(20.0f),
                              RsGlobal.screenHeight - StretchY(50.0f)),
                        CRGBA(49, 101, 148, 100));

#ifdef PLATFORM_3DS
    if (PortFrontendDrawControllerSetupBody(
            this, ControllerList,
            RedefiningControls == REDEFINE_FOOT ? ControllerActionsAvailableOnFoot : ControllerActionsAvailableInCar,
            RedefiningControls == REDEFINE_FOOT
                ? (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD ? NUM_REDEFINE_FOOT_ACTIONS_MOUSE
                                                                    : NUM_REDEFINE_FOOT_ACTIONS)
                : PORT_REDEFINE_CAR_ACTIONS))
        return;
#endif

    uint8 ypos = 0;

    int max_action;

    switch (RedefiningControls)
    {
    case REDEFINE_FOOT:
        if (m_ControlMethod == CONTROL_METHOD_MOUSE_KEYBOARD)
            max_action = NUM_REDEFINE_FOOT_ACTIONS_MOUSE;
        else
            max_action = NUM_REDEFINE_FOOT_ACTIONS;
        break;
    case REDEFINE_CAR:
        max_action = NUM_REDEFINE_CAR_ACTIONS;
        break;
    }

    for (uint8 i = 0; i < max_action; i++)
    {
        if (!m_EditingControlOptions && MousePosX > StretchX(20.0f) && MousePosX < StretchX(600.0f) &&
            MousePosY > StretchY(ypos * NewLineSize + REDEFINE_LIST_Y) &&
            MousePosY < StretchY(ypos * NewLineSize + NewLineSize + REDEFINE_LIST_Y))
        {
            CurrentMouseOption = i;

            if (oldMousePosX != MousePosX || oldMousePosY != MousePosY)
                ListSelection = i;

            if (MouseInBounds == GAME_CLICK_SELECTION)
            {
                if (i == ListSelection)
                {
                    MouseInBounds = NO_SELECTION;
                    m_EditingControlOptions = true;
                    m_bJustEnteredOption = true;
                    pControlEdit = &m_KeyPressedCode;
                }
            }
            else
                MouseInBounds = NO_SELECTION;
        }

        // the same colour either way, as in the original
        if (ypos != ListSelection)
            CFont::SetColor(CRGBA(74, 90, 107, 255));
        else
            CFont::SetColor(CRGBA(74, 90, 107, 255));

        CFont::SetScale(StretchX(0.4f), StretchY(0.6f));
        CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
        CFont::SetWrapx(RsGlobal.screenWidth + StretchX(100.0f));

        switch (RedefiningControls)
        {
        case REDEFINE_FOOT:
            CFont::PrintString(StretchX(40.0f), StretchY(ypos * NewLineSize + REDEFINE_LIST_Y),
                               ControllerList[ControllerActionsAvailableOnFoot[i]]);
            break;
        case REDEFINE_CAR:
            CFont::PrintString(StretchX(40.0f), StretchY(ypos * NewLineSize + REDEFINE_LIST_Y),
                               ControllerList[ControllerActionsAvailableInCar[i]]);
            break;
        }

        ypos++;
    }

    DrawControllerBound(REDEFINE_LIST_Y, false);

    if (!m_EditingControlOptions)
    {
        CFont::SetScale(StretchX(0.7f), StretchY(1.0f));

        if (MousePosX < StretchX(35.0f) + StretchX(CFont::GetStringWidth(TheText.Get("FEDS_TB"), true, false)) &&
            MousePosX > StretchX(15.0f) && MousePosY > RsGlobal.screenHeight - StretchY(33.0f) &&
            MousePosY < RsGlobal.screenHeight - StretchY(10.0f))
            MouseInBounds = BACK_MENU_ITEM;
        else if (MousePosX > StretchX(20.0f) && MousePosX < StretchX(600.0f) && MousePosY > StretchY(48.0f) &&
                 MousePosY < RsGlobal.screenHeight - StretchY(33.0f))
            MouseInBounds = GAME_SELECTION;
        else
            MouseInBounds = NO_SELECTION;
    }

    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetScale(StretchX(0.7f), StretchY(1.0f));
    CFont::SetOrientation(FO_LEFT);
    CFont::SetEdge(0);
    CFont::SetColor(CRGBA(74, 90, 107, 255));
    CFont::PrintString(StretchX(33.0f), RsGlobal.screenHeight - StretchY(38.0f), TheText.Get("FEDS_TB"));
}

void CMenuManager::UserInput()
{
    if (DisplayWarningScreenForUserTrackScanning || DisplayWarningScreenForUnboundControls)
        return;

    // the PlayStation 2 menu style (#5680, Frontend_PS2.cpp): its table, and its tabs and pages' own input
    if (UseMenuStyleTable() && PS2UserInput())
        return;

    Int8 LeftRight;
    bool8 GoDownMenu, GoUpMenu, EnterMenuOption, GoBackOneMenu;

    GoDownMenu = GoUpMenu = EnterMenuOption = GoBackOneMenu = false;

#ifdef PLATFORM_3DS
    DisplayTheMouse = false;
#else
    if (!DisplayTheMouse && oldMousePosX && oldMousePosY)
    {
        if (oldMousePosX != MousePosX || oldMousePosY != MousePosY)
            DisplayTheMouse = true;
    }

    static Int8 oldOption = FRONTEND_NONE;
    static Int8 oldMouseOption = FRONTEND_NONE;

    oldOption = CurrentOption;

    for (Int8 OptionLoop = 0; OptionLoop < NUM_MENU_ENTRIES; OptionLoop++)
    {
        // an option the mouse can pick: not MENUOPT_NONE or a MENU_SUBTITLE
        if (aScreens[CurrentScreen].m_aEntries[OptionLoop].m_nAction != MENUOPT_NONE &&
            aScreens[CurrentScreen].m_aEntries[OptionLoop].m_nAction != MENU_SUBTITLE)
        {
            Int32 text_size = CFont::GetStringWidth(
                TheText.Get(aScreens[CurrentScreen].m_aEntries[OptionLoop].m_szName), true, false);

            if (MousePosY > StretchY(aScreens[CurrentScreen].m_aEntries[OptionLoop].m_nY) &&
                MousePosY < StretchY(aScreens[CurrentScreen].m_aEntries[OptionLoop].m_nY + MENU_OPTION_HOVER_HEIGHT))
            {
                static Int32 oldScreen = CurrentScreen;

                oldMouseOption = CurrentMouseOption;
                CurrentMouseOption = OptionLoop;

                if (oldMousePosX && oldMousePosY && (oldMousePosX != MousePosX || oldMousePosY != MousePosY))
                {
                    CurrentOption = OptionLoop;
                    DisplayTheMouse = true;
                }

                switch (aScreens[CurrentScreen].m_aEntries[OptionLoop].m_nAction)
                {
                case MENUOPT_SLIDER_BRIGHTNESS:
                case MENUOPT_SLIDER_MUSICVOLUME:
                case MENUOPT_SLIDER_SFXVOLUME:
                case MENUOPT_SLIDER_LOD:
                case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
                    break;
                default:
                    MouseInBounds = STANDARD_MENU_ITEM;
                    break;
                }
                break;
            }
            else
            {
                if (DisplayTheMouse)
                {
                    CurrentMouseOption = oldOption;
                    CurrentOption = oldOption;
                }
            }
        }
    }

    if (DisplayTheMouse && oldOption != CurrentOption)
    {
        if (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction == MENU_SUBTITLE)
        {
            CurrentOption++;
            CurrentMouseOption++;
        }

        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
    }

    oldMousePosX = MousePosX;
    oldMousePosY = MousePosY;

    MousePosX = WinMousePosX;
    MousePosY = WinMousePosY;

    // the 4:3 front end in the middle (#5554, drawMenu): the pointer's place on PC's stretched
    // screen the menus are laid out on
    if (CDraw::GetWideScreenScale() > 1.0f)
        MousePosX = (Int32)((WinMousePosX - RsGlobal.screenWidth * (1.0f - 1.0f / CDraw::GetWideScreenScale()) * 0.5f) *
                            CDraw::GetWideScreenScale());

    if (MousePosX < 0)
        MousePosX = 0;
    if (MousePosX > RsGlobal.screenWidth)
        MousePosX = RsGlobal.screenWidth;
    if (MousePosY < 0)
        MousePosY = 0;
    if (MousePosY > RsGlobal.screenHeight)
        MousePosY = RsGlobal.screenHeight;
#endif

    LeftRight = 0;
    const bool8 frontEndRight = CheckFrontEndRightInput();
    const bool8 frontEndLeft = CheckFrontEndLeftInput();

    if (CurrentScreen == SCR_CONTROLLER_REDEFINE)
    {
        if (!DisplayWarningScreenForUnboundControls)
            RedefineScreenUserInput(&EnterMenuOption, &GoBackOneMenu);
    }
    else
    {
#ifdef PLATFORM_3DS
        if (GetNumberOfMenuOptions() > 1 || CurrentScreen == SCR_UPDATE || CurrentScreen == SCR_3DS_CHEATS ||
            CurrentScreen == SCR_3DS_BUTTON_MAP)
#else
        if (GetNumberOfMenuOptions() > 1)
#endif
        {
            AdditionalOptionInput(&GoUpMenu, &GoDownMenu);

            if (CheckFrontEndDownInput())
            {
                DisplayTheMouse = false;
                GoDownMenu = true;
            }
            else if (CheckFrontEndUpInput())
            {
                DisplayTheMouse = false;
                GoUpMenu = true;
            }
        }

        if (CurrentOption == 0 && CurrentScreen == SCR_PAUSEMENU)
        {
            if ((CPad::GetPad(0)->GetReturnJustUp() && m_field30 < 0) || CPad::GetPad(0)->ButtonCrossJustUp())
            {
                DisplayTheMouse = false;
                EnterMenuOption = true;
            }
        }
        else
        {
            if ((CPad::GetPad(0)->GetReturnJustDown() && m_field30 < 0) || CPad::GetPad(0)->ButtonCrossJustDown())
            {
                DisplayTheMouse = false;
                EnterMenuOption = true;
            }
        }

#ifndef PLATFORM_3DS
        if (CPad::GetPad(0)->GetLeftMouseButtonJustUp())
        {
            switch (MouseInBounds)
            {
            case STANDARD_MENU_ITEM:
                if (CurrentScreen == SCR_MAP)
                {
                    if (MousePosY > StretchY(MAP_WINDOW_BOTTOM))
                        EnterMenuOption = true;
                }
                else if (DisplayTheMouse)
                    EnterMenuOption = true;
                break;
            }
        }

        if (CPad::GetPad(0)->GetLeftMouseButtonOn())
        {
            switch (MouseInBounds)
            {
            case BRIGHTNESS_UP_MENU_ITEM:
            case LOD_UP_MENU_ITEM:
            case MUSVOL_UP_MENU_ITEM:
            case SFXVOL_UP_MENU_ITEM:
            case MS_SPD_UP_MENU_ITEM:
                CheckSliderMovement(1);
                break;
            case BRIGHTNESS_DN_MENU_ITEM:
            case LOD_DN_MENU_ITEM:
            case MUSVOL_DN_MENU_ITEM:
            case SFXVOL_DN_MENU_ITEM:
            case MS_SPD_DN_MENU_ITEM:
                CheckSliderMovement(-1);
                break;
            }
        }
#endif

        if (CPad::GetPad(0)->GetLeftMouseButtonJustDown() || frontEndLeft || frontEndRight ||
            CPad::GetPad(0)->GetMouseWheelForwardJustDown() ||
            CPad::GetPad(0)->GetMouseWheelBackwardJustDown())
        {
            switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
            {
            case MENUOPT_SLIDER_SFXVOLUME:
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_NOISE_TEST, 0.0f, 1.0f);
                break;
            case MENUOPT_SLIDER_BRIGHTNESS:
#ifdef PLATFORM_3DS
            case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
            case MENUOPT_SLIDER_CPAD_SENS:
            case MENUOPT_SLIDER_CSTICK_SENS:
            case MENUOPT_SLIDER_CSTICK_DEADZONE:
            case MENUOPT_SLIDER_GYRO_SENS:
#endif
            case MENUOPT_SLIDER_MUSICVOLUME:
            case MENUOPT_SLIDER_LOD:
            case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
                break;
            }
        }

        if (CPad::GetPad(0)->ButtonTriangleJustDown() || CPad::GetPad(0)->GetEscapeJustDown())
        {
            if (CurrentScreen != SCR_MAINMENU && CurrentScreen != SCR_PAUSEMENU && CurrentScreen != SCR_SAVEGAMELIST &&
                CurrentScreen != SCR_SAVE_AND_CHEAT_SCR && CurrentScreen != SCR_SAVE_WARNING_SCR &&
                CurrentScreen != SCR_DELETE_WARNING && CurrentScreen != SCR_QUITTING_TO_OS
#ifdef PLATFORM_3DS
                && CurrentScreen != SCR_3DS_CHEATS
#endif
            )
            {
                DisplayTheMouse = false;
                GoBackOneMenu = true;
            }
        }

#ifdef PLATFORM_3DS
        PortFrontendHandleCancelButton(this, &GoBackOneMenu);
#endif

        if (GoDownMenu || GoUpMenu || EnterMenuOption)
            GoBackOneMenu = false;
    }

    // the original calls GetPad(0) twice for the walk input, as calling the static GetPad through a pad does.
    // Android calls LIB_KeyboardIsDown for the arrow keys here. Both arrows are read through GetPad(0), as
    // ControllerConfig.cpp reads the keys: the original has no copy of an inline CPad::GetLeftArrow (#3901, #811)
    if (CPad::GetPad(0)->NewKeyState.kLEFT || CPad::GetPad(0)->GetPad(0)->GetPedWalkLeftRight() < 0 ||
#ifdef PLATFORM_3DS
        CPad::GetPad(0)->NewState.LeftStickX < -PAD_ANALOGUE_PAD_PRESS ||
#endif
        CPad::GetPad(0)->DPadLeftDown())
    {
        static UInt32 LastKeyPress;

        if (GETTIMEINMILLISECONDS() - LastKeyPress > MENU_KEY_REPEAT_TIME)
        {
            switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
            {
            case MENUOPT_SCROLL_STATS:
            case MENUOPT_SLIDER_BRIGHTNESS:
#ifdef PLATFORM_3DS
            case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
            case MENUOPT_SLIDER_CPAD_SENS:
            case MENUOPT_SLIDER_CSTICK_SENS:
            case MENUOPT_SLIDER_CSTICK_DEADZONE:
            case MENUOPT_SLIDER_GYRO_SENS:
#endif
            case MENUOPT_SLIDER_MUSICVOLUME:
            case MENUOPT_SLIDER_SFXVOLUME:
            case MENUOPT_SLIDER_LOD:
            case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
                LeftRight = -1;
                break;
            }
            LastKeyPress = GETTIMEINMILLISECONDS();
        }
    }
    else if (CPad::GetPad(0)->NewKeyState.kRIGHT || CPad::GetPad(0)->GetPad(0)->GetPedWalkLeftRight() > 0 ||
#ifdef PLATFORM_3DS
             CPad::GetPad(0)->NewState.LeftStickX > PAD_ANALOGUE_PAD_PRESS ||
#endif
             CPad::GetPad(0)->DPadRightDown())
    {
        static UInt32 LastKeyPress;

        if (GETTIMEINMILLISECONDS() - LastKeyPress > MENU_KEY_REPEAT_TIME)
        {
            switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
            {
            case MENUOPT_SCROLL_STATS:
            case MENUOPT_SLIDER_BRIGHTNESS:
#ifdef PLATFORM_3DS
            case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
            case MENUOPT_SLIDER_CPAD_SENS:
            case MENUOPT_SLIDER_CSTICK_SENS:
            case MENUOPT_SLIDER_CSTICK_DEADZONE:
            case MENUOPT_SLIDER_GYRO_SENS:
#endif
            case MENUOPT_SLIDER_MUSICVOLUME:
            case MENUOPT_SLIDER_SFXVOLUME:
            case MENUOPT_SLIDER_LOD:
            case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
                LeftRight = 1;
                break;
            }
            LastKeyPress = GETTIMEINMILLISECONDS();
        }
    }

#ifndef PLATFORM_3DS
    if (CPad::GetPad(0)->GetMouseWheelForwardJustDown())
    {
        if (CurrentScreen != SCR_MAP)
            LeftRight = 1;
    }
    else if (CPad::GetPad(0)->GetMouseWheelBackwardJustDown())
    {
        if (CurrentScreen != SCR_MAP)
            LeftRight = -1;
    }
#endif

    if (frontEndRight)
    {
        DisplayTheMouse = false;
        LeftRight = 1;
    }
    else if (frontEndLeft)
    {
        DisplayTheMouse = false;
        LeftRight = -1;
    }

    // PC only: a click for the options that change with left and right on the settings screens
    if (LeftRight)
    {
        if (CurrentScreen == SCR_AUDIO || CurrentScreen == SCR_AUDIO_MP3 || CurrentScreen == SCR_DISPLAY ||
            CurrentScreen == SCR_DISPLAY_ADVANCED ||
#ifdef PLATFORM_3DS
            CurrentScreen == SCR_3DS_EFFECTS || CurrentScreen == SCR_CONTROLLER_JOYPADSETTINGS ||
            CurrentScreen == SCR_3DS_STICK_MAP ||
#endif
            CurrentScreen == SCR_CONTROLLER_CONFIG_PC || CurrentScreen == SCR_CONTROLLER_MOUSESETTINGS ||
            CurrentScreen == SCR_PS2_CONTROLS || CurrentScreen == SCR_DISPLAY_SCREEN ||
            CurrentScreen == SCR_DISPLAY_INTERFACE || CurrentScreen == SCR_DISPLAY_OTHER ||
            CurrentScreen == SCR_DISPLAY_HUD || CurrentScreen == SCR_DISPLAY_SUBTITLES)
        {
            switch (aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction)
            {
            case MENUOPT_BACK:
            case MENUOPT_JUMP:
            case MENUOPT_JUMP_MOUSEJOYPAD:
            case MENUOPT_JUMP_CONTROLS_FOOT:
            case MENUOPT_JUMP_CONTROLS_CAR:
            case MENUOPT_SLIDER_BRIGHTNESS:
#ifdef PLATFORM_3DS
            case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
            case MENUOPT_SLIDER_CPAD_SENS:
            case MENUOPT_SLIDER_CSTICK_SENS:
            case MENUOPT_SLIDER_CSTICK_DEADZONE:
            case MENUOPT_SLIDER_GYRO_SENS:
            case MENUOPT_3DS_BUTTON_MAP:
            case MENUOPT_3DS_STICK_DEFAULTS:
#endif
            case MENUOPT_SLIDER_MUSICVOLUME:
            case MENUOPT_SLIDER_SFXVOLUME:
            case MENUOPT_CHANNEL:
            case MENUOPT_DEFAULT:
            case MENUOPT_SLIDER_LOD:
            case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
                break;
            default:
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
                break;
            }
        }
    }

    ProcessUserInput(GoDownMenu, GoUpMenu, EnterMenuOption, GoBackOneMenu, LeftRight);
}
