#include <3ds.h>

#include <windows.h>
#include <d3d9.h>
#include <prerelease/dinput.h>

#include <rwcore.h>
#include <rwplcore.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "platform/platform.h"
#include "../../linux/platform/pads.h"
#include "build_id_3ds.h"
#include "bottom_ui_3ds.h"
#include "control_map_3ds.h"
#include "controls_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "draw_distance_3ds.h"
#include "frontend_3ds.h"
#include "gamma_3ds.h"
#include "gyro_3ds.h"
#include "vehicle_lod_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "early_screen_3ds.h"
#include "frame_split_3ds.h"
#include "gpu_release_3ds.h"
#include "grass_3ds.h"
#include "memory_3ds.h"
#include "heap_split_3ds.h"
#include "heap_rescue_3ds.h"
#include "input_3ds.h"
#include "paths_3ds.h"
#include "persistence_3ds.h"
#include "playercache_3ds.h"
#include "pool_ui_3ds.h"
#include "progress_screen_3ds.h"
#include "registry_3ds.h"
#include "render_3ds.h"
#include "updater_3ds.h"
#include "startup_3ds.h"
#include "suspend_3ds.h"
#include "repeatable_3ds.h"
#include "test_harness_3ds.h"
#include "texcache_3ds.h"
#include "texcache_generate_3ds.h"
#include "update_stage_3ds.h"
#include "Audio/AECutsceneTrackManager.h"
#include "Audio/AudioEngine.h"
#include "Animation/AnimBlendAssociation.h"
#include "Animation/AnimManager.h"
#include "Animation/CutsceneMgr.h"
#include "Animation/RpAnimBlend.h"
#include "Control/cheat.h"
#include "Control/script.h"
#include "Core/Camera.h"
#include "Core/FileMgr.h"
#include "Core/Game.h"
#include "Core/Main.h"
#include "Core/Pad.h"
#include "Core/Timer.h"
#include "Core/UserSettings.h"
#include "Core/World.h"
#include "Core/controllerconfig.h"
#include "Core/player.h"
#include "Core/Pools.h"
#include "Peds/copped.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Vehicles/Heli.h"
#include "Vehicles/Vehicle.h"
#include "Task/Task.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Menus.h"
#include "FrontEnd/loadingscreen.h"
#include "Renderer/PostEffects.h"
#include "RwStuff/MemoryMgr.h"
#include "RwStuff/setup.h"
#include "SaveLoad/pcsave.h"
#include "Text/text.h"
#include "skeleton/platform.h"
#include "skeleton/skeleton.h"
#include "win/GameState.h"
#include "win/osw.h"
#include "win/win.h"

psGlobalType PsGlobal;
CJoySticks AllValidWinJoys;
CGamma gamma;
bool8 bGammaSaved;
int32 PC_Scratch[4096];
uint32 gGameState;
RwBool dontCreateVideoPlayer = TRUE;

bool PortHudFrontendActive()
{
    // Progress screen fills the full 400x240 widescreen display.
    if (PortProgressScreenActive())
        return false;
    return FrontEndMenuManager.m_field5c != false || CLoadingScreen::IsActive();
}

extern "C" {
D3DGAMMARAMP savedGamma;
uint32_t __stacksize__ __attribute__((used, section(".data.__stacksize__"))) = GTASA_3DS_MAIN_STACK_SIZE;
}

namespace {

// RenderWare passes a memory hint, which must not be read as a PortMemoryNeed.
void *RwMalloc3ds(size_t size, RwUInt32)
{
    return PortMemoryMalloc(size, PORT_MEMORY_RETRIED);
}

RwMemoryFunctions memoryFunctions = {RwMalloc3ds, CMemoryMgr::Free, CMemoryMgr::Realloc, CMemoryMgr::Calloc};
char dataPath[] = "sdmc:/3ds/gtasa";
char userPath[64];
char modeName[] = "400 X 240 X 32";
char *videoModes[] = {modeName};
int nullWindow;
const char *exitReason;
bool resumedFromSuspend;
Port3dsInputState nativeInput;
// Filter state suppressing standalone Select while a chord is active.
Port3dsChordState inputChordState = {};
Port3dsRemapState inputRemapState = {};
unsigned previousActions;
// Lower-screen chord action bits held on the previous frame.
unsigned previousScreenActions;
int startupControlFrames;

struct NativeButton
{
    u32 native;
    unsigned port;
};

const NativeButton nativeButtons[] = {
    {KEY_A, PORT3DS_BUTTON_A},           {KEY_B, PORT3DS_BUTTON_B},
    {KEY_SELECT, PORT3DS_BUTTON_SELECT}, {KEY_START, PORT3DS_BUTTON_START},
    {KEY_DRIGHT, PORT3DS_BUTTON_DPAD_RIGHT}, {KEY_DLEFT, PORT3DS_BUTTON_DPAD_LEFT},
    {KEY_DUP, PORT3DS_BUTTON_DPAD_UP},   {KEY_DDOWN, PORT3DS_BUTTON_DPAD_DOWN},
    {KEY_R, PORT3DS_BUTTON_R},           {KEY_L, PORT3DS_BUTTON_L},
    {KEY_X, PORT3DS_BUTTON_X},           {KEY_Y, PORT3DS_BUTTON_Y},
    {KEY_ZL, PORT3DS_BUTTON_ZL},         {KEY_ZR, PORT3DS_BUTTON_ZR},
};

void ScanNativeInput()
{
    u32 held = hidKeysHeld();
    nativeInput.buttons = 0;
    for (unsigned i = 0; i < sizeof(nativeButtons) / sizeof(nativeButtons[0]); i++)
        if (held & nativeButtons[i].native)
            nativeInput.buttons |= nativeButtons[i].port;

    circlePosition circle;
    hidCircleRead(&circle);
    nativeInput.circleX = circle.dx;
    nativeInput.circleY = circle.dy;
    circlePosition cStick;
    hidCstickRead(&cStick);
    nativeInput.cStickX = cStick.dx;
    nativeInput.cStickY = cStick.dy;
}

void SendNativeActions(unsigned actions)
{
    const unsigned actionBits[] = {PORT3DS_ACTION_ESCAPE, PORT3DS_ACTION_WALK, PORT3DS_ACTION_RADIO_TRACK_SKIP};
    const RsKeyCodes keyCodes[] = {rsESC, rsLALT, rsF5};
    unsigned changed = actions ^ previousActions;
    for (int i = 0; i < 3; i++) {
        if (!(changed & actionBits[i]))
            continue;
        RsKeyStatus key = {keyCodes[i]};
        RsKeyboardEventHandler(actions & actionBits[i] ? rsKEYDOWN : rsKEYUP, &key);
    }
    previousActions = actions;
}

// Handle lower-screen diagnostic actions on initial chord press.
void ScreenActions(unsigned actions)
{
    unsigned pressed = actions & ~previousScreenActions;
    if (pressed & PORT3DS_ACTION_SCREEN_PAGE)
        PortDiagScreenNextPage();
    if (pressed & PORT3DS_ACTION_SCREEN_LOG)
        PortDiagScreenLogPages();
    previousScreenActions = actions;
}

// The cleared pad would read a button held through the menu as pressed again:
// - put it into the last frame, which the pad update takes as old
void ResumeHeldInputs(const Port3dsControlMap &map, unsigned held)
{
    Port3dsMappedState mapped;
    memset(&mapped, 0, sizeof(mapped));
    Port3dsMapHeldInputs(map, held, &mapped);
    const DIJOYSTATE2 last = ControlsManager.m_NewJoyState;
    memcpy(ControlsManager.m_NewJoyState.rgbButtons, mapped.buttons, sizeof(mapped.buttons));
    int padID = 0;
    RsPadEventHandler(rsPADBUTTONDOWN, &padID);
    ControlsManager.m_NewJoyState = last;
    CPad *pad = CPad::GetPad(0);
    pad->NewState = pad->PCTempJoyState;
    pad->PCTempJoyState.Clear();
}

bool DescribeSystem()
{
    char text[48];
    // Our CIA's title id; anything else ran the 3dsx
    u64 program = 0;
    const u64 titleId = 0x0004000000000000ULL | ((u64)GTASA_3DS_CIA_UNIQUE_ID << 8);
    bool installed = R_SUCCEEDED(APT_GetProgramID(&program)) && program == titleId;
    snprintf(text, sizeof(text), "%s %s", GTASA_3DS_BUILD_ID, installed ? "cia" : "3dsx");
    PortDiagScreenText(PORT_TEXT_BUILD, text);
    PortDiagEvent("build", text);
    u32 limit = 0;
    if (R_SUCCEEDED(APT_GetAppCpuTimeLimit(&limit)))
        snprintf(text, sizeof(text), "main on %d, core 1 limit %lu%%", svcGetProcessorID(), (unsigned long)limit);
    else
        snprintf(text, sizeof(text), "main on %d", svcGetProcessorID());
    PortDiagScreenText(PORT_TEXT_CORES, text);
    bool newModel = false;
    if (R_FAILED(APT_CheckNew3DS(&newModel)))
        return installed;
    PortDiagScreenText(PORT_TEXT_CPU, newModel ? "New 3DS, 804 MHz and L2 requested" : "Old 3DS, 268 MHz");
    return installed;
}

void InitialiseNativeControls()
{
    // ReinitControls has no native DirectInput device.
    AllValidWinJoys.JoyStickNum[0].bJoyAttachedToPort = false;
    // Reset to joypad defaults so saved bindings never override the port's native mapping:
    // - chords send keyboard events while joypad bindings cover all physical buttons
    FrontEndMenuManager.m_ControlMethod = CONTROL_METHOD_JOYPAD;
    ControlsManager.ReinitControls();
    AllValidWinJoys.JoyStickNum[0].bZAxisPresent = true;
    AllValidWinJoys.JoyStickNum[0].bZRotPresent = true;
    ControlsManager.InitDefaultControlConfigJoyPad(JOYBUTTON_SIXTEEN);
    ControlsManager.SetControllerKeyAssociatedWithAction(PED_CENTER_CAMERA_BEHIND_PLAYER, JOYBUTTON_SEVEN, JOY_STICK);
    ControlsManager.SetControllerKeyAssociatedWithAction(PED_CYCLE_TARGET_LEFT, JOYBUTTON_FIVE, JOY_STICK);
    ControlsManager.SetControllerKeyAssociatedWithAction(PED_CYCLE_TARGET_RIGHT, JOYBUTTON_SIX, JOY_STICK);
    FrontEndMenuManager.m_ControlMethod = CONTROL_METHOD_JOYPAD;
    CCamera::m_bUseMouse3rdPerson = false;
}

// Game axis directions of stick actions, which have no JOY button.
struct StickControl
{
    e_ControllerAction action;
    int axis;
    // Right and down are the positive pad directions.
    bool positive;
};

const StickControl stickControls[] = {
    {GO_FORWARD, PORT3DS_AXIS_MOVE_Y, false},
    {GO_BACK, PORT3DS_AXIS_MOVE_Y, true},
    {GO_LEFT, PORT3DS_AXIS_MOVE_X, false},
    {GO_RIGHT, PORT3DS_AXIS_MOVE_X, true},
    {VEHICLE_STEER_UP, PORT3DS_AXIS_MOVE_Y, false},
    {VEHICLE_STEER_DOWN, PORT3DS_AXIS_MOVE_Y, true},
    {VEHICLE_STEER_LEFT, PORT3DS_AXIS_MOVE_X, false},
    {VEHICLE_STEER_RIGHT, PORT3DS_AXIS_MOVE_X, true},
    {VEHICLE_TURRETLEFT, PORT3DS_AXIS_CAMERA_X, false},
    {VEHICLE_TURRETRIGHT, PORT3DS_AXIS_CAMERA_X, true},
    {VEHICLE_TURRETUP, PORT3DS_AXIS_CAMERA_Y, true},
    {VEHICLE_TURRETDOWN, PORT3DS_AXIS_CAMERA_Y, false},
    {PED_1RST_PERSON_LOOK_LEFT, PORT3DS_AXIS_CAMERA_X, false},
    {PED_1RST_PERSON_LOOK_RIGHT, PORT3DS_AXIS_CAMERA_X, true},
    {PED_1RST_PERSON_LOOK_UP, PORT3DS_AXIS_CAMERA_Y, true},
    {PED_1RST_PERSON_LOOK_DOWN, PORT3DS_AXIS_CAMERA_Y, false},
};

// Tuned percentage of the physical stick that drives a game axis.
int AxisStickSensitivity(const Port3dsControlMap &map, int axis)
{
    return map.axes[axis] >= PORT3DS_SOURCE_CSTICK_X ? GetCStickSensitivity() : GetCirclePadSensitivity();
}

// Emit the startup timing table once sustained player control is reached.
void StartupControlUpdate()
{
    if (!PortStartupOpen())
        return;
    bool control = PortTestControlLogged();
    if (!PortTestSkipEnabled()) {
        bool disabled = CPad::GetPad(0)->IsDisabled();
        bool held = !CCutsceneMgr::IsCutsceneRunning() && !CCutsceneMgr::IsCutsceneProcessing() &&
                    !PortScriptedCutsceneScript() && !disabled && TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN &&
                    CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed();
        startupControlFrames = held ? startupControlFrames + 1 : 0;
        control = startupControlFrames == PORT_CONTROL_FRAMES;
    }
    if (control)
        PortStartupReport();
}

bool IsLowriderChallengeHydraulicsActive()
{
    if (FrontEndMenuManager.m_field5c || gGameState != GS_PLAYING_GAME)
        return false;
    if (!AECutsceneTrackManager.IsLowriderBeatTrackPlaying())
        return false;
    CPlayerPed *ped = FindPlayerPed();
    return ped && ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle;
}

}  // namespace

void PortRequestExit(const char *reason)
{
    exitReason = reason;
    PortDiagEvent("exit requested", exitReason);
    RsGlobal.quit = TRUE;
}

void PortResetInputChordState()
{
    memset(&inputChordState, 0, sizeof(inputChordState));
}

// Report draw distance and vehicle LOD scales; startup triggers the draw distance event once.
void PortDescribeScales(bool startup)
{
    char drawDistance[48], vehicleLod[48], text[96];
    PortDrawDistanceDescribe(drawDistance, sizeof(drawDistance));
    PortVehicleLodDescribe(vehicleLod, sizeof(vehicleLod));
    if (startup)
        PortDiagEvent("draw distance", drawDistance);
    PortDiagEvent("vehicle lod", vehicleLod);
    snprintf(text, sizeof(text), "%s, cars %s", drawDistance, vehicleLod);
    PortDiagScreenDrawDistance(text);
}

CRunningScript *PortScriptedCutsceneScript()
{
    for (CRunningScript *script = CTheScripts::pActiveScripts; script; script = script->pNext)
        if (script->EndOfScriptedCutscenePC)
            return script;
    return NULL;
}

#ifdef GTASA_3DS_COUNTERS
namespace {

// Track per-slot airborne ped episode state and diagnostic line budget.
bool thrownAbove[NUM_PEDS];
uint8 thrownGrounded[NUM_PEDS];
uint8 thrownReferences[NUM_PEDS];
unsigned thrownLines;

// Log details for a newly detected airborne ped episode near player.
void LogThrownPed(CPed *ped, float distance, float height)
{
    const CVector &position = ped->GetPosition();
    CVehicle *nearestVehicle = NULL;
    float vehicleDistanceSqr = 36.0f;
    CVehiclePool &vehicles = CPools::GetVehiclePool();
    for (int slot = 0; slot < vehicles.GetSize(); slot++) {
        CVehicle *vehicle = vehicles.GetSlot(slot);
        if (!vehicle)
            continue;
        float distanceSqr = (vehicle->GetPosition() - position).MagnitudeSqr();
        if (distanceSqr < vehicleDistanceSqr) {
            nearestVehicle = vehicle;
            vehicleDistanceSqr = distanceSqr;
        }
    }

    CPedIntelligence *intelligence = ped->GetPedIntelligence();
    CTask *primary = intelligence ? intelligence->GetTaskPrimary() : NULL;
    CTask *simplest = CTaskManager::GetSimplestTask(primary);
    const char *anim = "-";
    if (ped->GetRwObject()) {
        CAnimBlendAssociation *association =
            RpAnimBlendClumpGetMainAssociation((RpClump *)ped->GetRwObject(), NULL, NULL);
        if (association && association->IsFlagSet(ABA_FLAG_ISPLAYING)) {
            const char *name = CAnimManager::GetAnimName((AssocGroupId)association->GetAnimGrp(),
                                                         (AnimationId)association->GetAnimId());
            if (name)
                anim = name;
        }
    }
    const char *by = "none";
    int byModel = -1;
    CEntity *damageEntity = ped->pLastDamageEntity;
    if (damageEntity) {
        if (damageEntity->GetIsTypePed()) {
            by = "ped";
            byModel = damageEntity->GetModelIndex();
        } else if (damageEntity->GetIsTypeVehicle()) {
            by = "vehicle";
            byModel = damageEntity->GetModelIndex();
        } else if (damageEntity->GetIsTypeObject()) {
            by = "object";
            byModel = damageEntity->GetModelIndex();
        }
    }

    char detail[384];
    const CVector &move = ped->m_vecMoveSpeed;
    int used = snprintf(detail, sizeof(detail),
                        "frame=%u model=%u player=%d dist=%.2f pos=%.2f,%.2f,%.2f speed=%.3f,%.3f,%.3f "
                        "mag=%.3f height=%.2f state=%d move=%d task=%d/%d",
                        (unsigned)CTimer::m_FrameCounter, (unsigned)ped->GetModelIndex(), ped->IsPlayer() ? 1 : 0,
                        distance, position.x, position.y, position.z, move.x, move.y, move.z, move.Magnitude(), height,
                        ped->GetPedState(), (int)ped->GetMoveState(), primary ? primary->GetTaskType() : -1,
                        simplest ? simplest->GetTaskType() : -1);
    used += snprintf(detail + used, sizeof(detail) - used, " anim=%s weapon=%d by=%s byModel=%d health=%.1f", anim,
                     (int)ped->LastDamagedWeaponType, by, byModel, ped->GetHealth());
    if (nearestVehicle)
        used += snprintf(detail + used, sizeof(detail) - used, " veh=%u vehDist=%.2f vehSpeed=%.3f",
                         (unsigned)nearestVehicle->GetModelIndex(), sqrtf(vehicleDistanceSqr),
                         nearestVehicle->m_vecMoveSpeed.Magnitude());
    else
        used += snprintf(detail + used, sizeof(detail) - used, " veh=- vehDist=- vehSpeed=-");
    snprintf(detail + used, sizeof(detail) - used, " snap=%d", PortTestSnapFrames());
    PortDiagEvent("thrown ped", detail);
}

}  // namespace
#endif

// Count airborne ped episodes occurring within range of the player.
void PortThrownPedsUpdate()
{
#ifdef GTASA_3DS_COUNTERS
    CPlayerPed *player = FindPlayerPed();
    CPedPool &peds = CPools::GetPedPool();
    for (int slot = 0; slot < peds.GetSize(); slot++) {
        CPed *ped = peds.GetSlot(slot);
        if (!ped) {
            thrownAbove[slot] = false;
            thrownGrounded[slot] = 0;
            continue;
        }
        uint8 reference = (uint8)peds.GetReference(slot);
        if (thrownReferences[slot] != reference) {
            thrownReferences[slot] = reference;
            thrownAbove[slot] = false;
            thrownGrounded[slot] = 0;
        }
        float distanceSqr = player ? (ped->GetPosition() - player->GetPosition()).MagnitudeSqr() : 0.0f;
        bool above = false;
        float height = 0.0f;
        if (player && !ped->m_nPedFlags.bInVehicle && distanceSqr <= 1600.0f && !ped->GetIsStanding()) {
            // Query ground height only when a nearby ped is not standing.
            bool foundGround = false;
            const CVector &position = ped->GetPosition();
            float ground = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z, &foundGround, NULL);
            height = position.z - ground;
            above = foundGround && height > 1.6f;
        }
        if (above) {
            thrownGrounded[slot] = 0;
            if (!thrownAbove[slot]) {
                PortCountersThrown();
                if (thrownLines < 48) {
                    thrownLines++;
                    LogThrownPed(ped, sqrtf(distanceSqr), height);
                }
            }
            thrownAbove[slot] = true;
        } else if (thrownAbove[slot] && ++thrownGrounded[slot] >= 10) {
            thrownAbove[slot] = false;
            thrownGrounded[slot] = 0;
        } else if (!thrownAbove[slot]) {
            thrownGrounded[slot] = 0;
        }
    }
#endif
}

// Return the New 3DS control label for a controller action.
const char *PortControlName(e_ControllerAction action, Int32 joyButton)
{
    const Port3dsControlMap &map = PortControlMap();
    if (joyButton != NO_JOYBUTTONS)
        return Port3dsJoyButtonInputName(map, joyButton);
    if (action == PED_WALK)
        return Port3dsMapInputName(map.buttons[PORT3DS_MAP_SELECT_UP]);
    if (action == VEHICLE_RADIO_TRACK_SKIP)
        return Port3dsMapInputName(map.buttons[PORT3DS_MAP_SELECT_DOWN]);
    if (action == VEHICLE_LOOKBEHIND) {
        // Looking behind holds both side-look buttons at once.
        static char pair[40];
        snprintf(pair, sizeof(pair), "%s+%s", Port3dsMapInputName(map.buttons[PORT3DS_MAP_ZL]),
                 Port3dsMapInputName(map.buttons[PORT3DS_MAP_ZR]));
        return pair;
    }
    for (unsigned i = 0; i < sizeof(stickControls) / sizeof(stickControls[0]); i++)
        if (stickControls[i].action == action)
            return Port3dsAxisDirectionName(map, stickControls[i].axis, stickControls[i].positive);
    return NULL;
}

CGamma::CGamma() {}
CGamma::~CGamma() {}
void CGamma::init() { m_field0 = 0; }
void CGamma::setGamma(float fGamma, bool bApply) { PortGammaSet(fGamma, bApply); }

CJoySticks::CJoySticks()
{
    for (int i = 0; i < 2; i++)
        ClearJoyInfo(i);
}

void CJoySticks::ClearJoyInfo(int index)
{
    JoyStickNum[index].wDeviceID = 0;
    JoyStickNum[index].bJoyAttachedToPort = false;
    JoyStickNum[index].bZAxisPresent = false;
    JoyStickNum[index].bZRotPresent = false;
}

char *InitUserDirectories()
{
    snprintf(userPath, sizeof(userPath), "%s", PortGameUserDirectory());
    // Once a run; the game calls this often
    // - a later save recovers its own file first
    static bool prepared;
    if (!prepared) {
        prepared = true;
        PortMakeUserDirectories();
        PortPersistRecoverUserFiles();
    }
    return userPath;
}

char *getDvdGamePath()
{
    return dataPath;
}

LONG ReadRegistryValue(const char *name, void *data, DWORD *type, DWORD size)
{
    if (!PortSettingsGetString("GTA:San Andreas", name, (char *)data, size))
        return -1;
    if (type)
        *type = 1;
    return 0;
}

bool ReadRegistryNumber(const char *name, int32 *value)
{
    char data[16] = "";

    *value = 0;
    if (ReadRegistryValue(name, data, NULL, sizeof(data) - 1) != 0)
        return false;
    *value = atoi(data);
    return true;
}

bool UserSettingsHeld()
{
    return FrontEndMenuManager.m_field5c != 0;
}

void PortSettingsSuspend()
{
    UserSettingsSave();
}

LONG WriteRegistryString(const char *name, const char *value)
{
    PortSettingsSetString("GTA:San Andreas", name, value);
    return 0;
}

LONG WriteRegistryDword(const char *name, DWORD value)
{
    PortSettingsSetInt("GTA:San Andreas", name, (int)value);
    return 0;
}

RwUInt32 psTimer()
{
    return GetTickCount();
}

RwImage *psGrabScreen(RwCamera *)
{
    const int width = 400;
    const int height = 240;
    RwImage *image = RwImageCreate(width, height, 32);
    if (!image)
        return NULL;
    if (!RwImageAllocatePixels(image)) {
        RwImageDestroy(image);
        return NULL;
    }
    if (!PortRenderGrabTopScreen(image->cpPixels, width, height)) {
        RwImageDestroy(image);
        return NULL;
    }
    return image;
}

void psMouseSetVisibility(RwBool) {}
void psMouseSetPos(RwV2d *pos)
{
    if (pos)
        PSGLOBAL(lastMousePos) = *pos;
}

RwMemoryFunctions *psGetMemoryFunctions()
{
    return &memoryFunctions;
}

RwBool psInstallFileSystem()
{
    return TRUE;
}

RwBool psNativeTextureSupport()
{
    return RwD3D9DeviceSupportsDXTTexture();
}

RwBool psInitialize()
{
    memset(&PsGlobal, 0, sizeof(PsGlobal));
    PsGlobal.m_field0 = &nullWindow;
    RsGlobal.ps = &PsGlobal;
    CFileMgr::Initialise();
    C_PcSave::SetSaveDirectory(InitUserDirectories());
    int32 osLanguage = LANG_ENGLISH;
    int32 gameLanguage = LANGUAGE_ENGLISH;
    if (!PortRepeatable() && R_SUCCEEDED(cfguInit())) {
        u8 sysLang = CFG_LANGUAGE_EN;
        if (R_SUCCEEDED(CFGU_GetSystemLanguage(&sysLang))) {
            switch (sysLang) {
            case CFG_LANGUAGE_FR:
                osLanguage = LANG_FRENCH;
                gameLanguage = LANGUAGE_FRENCH;
                break;
            case CFG_LANGUAGE_DE:
                osLanguage = LANG_GERMAN;
                gameLanguage = LANGUAGE_GERMAN;
                break;
            case CFG_LANGUAGE_IT:
                osLanguage = LANG_ITALIAN;
                gameLanguage = LANGUAGE_ITALIAN;
                break;
            case CFG_LANGUAGE_ES:
                osLanguage = LANG_SPANISH;
                gameLanguage = LANGUAGE_SPANISH;
                break;
            default:
                osLanguage = LANG_ENGLISH;
                gameLanguage = LANGUAGE_ENGLISH;
                break;
            }
        }
        cfguExit();
    }
    FrontEndMenuManager.OS_Language = osLanguage;
    FrontEndMenuManager.m_PrefsKeyboardLanguage = gameLanguage;
    InitialiseLanguages(gameLanguage);
    TheText.Unload(false);
    TheText.Load(false);
    gGameState = GS_START_UP;
    FrontEndMenuManager.LoadSettings();
    TheText.Unload(false);
    return TRUE;
}

void psTerminate() {}
void psErrorMessage(const RwChar *) {}
void psWarningMessage(const RwChar *) {}
void psWindowSetText(const RwChar *) {}

void psFatalErrorMessage(const RwChar *message)
{
    static bool handlingFatal = false;
    const char *text = (message && message[0]) ? message : "Fatal error";
    if (handlingFatal)
        svcExitProcess();
    handlingFatal = true;

    PortDiagFailure("fatal error", text, 0);
    PortDiagFlush();
    fprintf(stderr, "fatal: %s\n", text);
    fflush(stderr);

    // Quiesce GPU and background workers before drawing the framebuffer error card.
    PortRenderSuspend(true);
    PortAudioSuspend();
    PortStreamThreadSuspend();
    PortCdStreamSuspend();
    PortGeoCacheSuspend();
    PortPlayerCacheSuspend();
    PortGyroShutdown();

    char copy[512];
    snprintf(copy, sizeof(copy), "%s", text);
    const char *lines[12];
    int lineCount = 0;
    char *cursor = copy;
    while (lineCount < 12) {
        lines[lineCount++] = cursor;
        char *nl = strchr(cursor, '\n');
        if (!nl)
            break;
        *nl = '\0';
        cursor = nl + 1;
    }

    uint64_t timeoutMs = PortTestHarnessNewGameActive() ? 5000 : 0;
    PortEarlyErrorScreen("Fatal Error", lines, lineCount, "Press any button to exit.", timeoutMs);

    PortSuspendShutdown();
    PortDiagScreenShutdown();
    gfxExit();
    _exit(1);
}

static void StopOnBrokenAudioFile()
{
    char name[64];
    if (!PortFindBrokenAudioFile(name, sizeof(name)))
        return;
    char text[256];
    snprintf(text, sizeof(text),
             "The game's sound file %s is missing or incomplete.\n\nCheck the game's files (or copy them again).", name);
    psFatalErrorMessage(text);
}

RwChar psPathGetSeparator()
{
    return '\\';
}

RwChar *psPathnameCreate(const RwChar *source)
{
    if (!source)
        return NULL;
    size_t size = strlen(source) + 1;
    RwChar *copy = (RwChar *)CMemoryMgr::Malloc(size, 0);
    if (!copy)
        return NULL;
    memcpy(copy, source, size);
    for (RwChar *c = copy; *c; c++)
        if (*c == '/')
            *c = '\\';
    return copy;
}

void psPathnameDestroy(RwChar *buffer)
{
    CMemoryMgr::Free(buffer);
}

RwBool psSelectDevice()
{
    if (!RwEngineGetNumSubSystems() || !RwEngineSetSubSystem(0) || !RwEngineSetVideoMode(0))
        return FALSE;
    RsGlobal.screenWidth = 400;
    RsGlobal.screenHeight = 240;
    PsGlobal.fullScreen = TRUE;
    FrontEndMenuManager.m_PrefsResolution = 0;
    FrontEndMenuManager.m_PrefsResolutionDisp = 0;
    FrontEndMenuManager.CurrentOption = 0;
    return TRUE;
}

RwInt32 j__RwEngineGetNumVideoModes()
{
    return RwEngineGetNumVideoModes();
}

extern "C" char **GetVideoModeStringArray_()
{
    return videoModes;
}

extern "C" void CSettings__SetCurrentVideoMode(RwInt32 mode)
{
    if (mode != 0)
        return;
    RwD3D9ChangeVideoMode(0);
    RsGlobal.screenWidth = 400;
    RsGlobal.screenHeight = 240;
    RwRect rect = {0, 0, 400, 240};
    RsEventHandler(rsCAMERASIZE, &rect);
    CPostEffects::m_HeatHazeFXTypeLast = -1;
    CPostEffects::SetupBackBufferVertex();
}

RwUInt8 isCurrentModeFullscreen()
{
    return 1;
}

RwBool psAlwaysOnTop(RwBool)
{
    return TRUE;
}

RwBool psCameraBeginUpdate(RwCamera *camera)
{
    if (RwCameraBeginUpdate(camera))
        return TRUE;
    RsEventHandler(rsACTIVATE, (void *)FALSE);
    return FALSE;
}

void psCameraShowRaster(RwCamera *camera)
{
    RwCameraShowRaster(camera, PsGlobal.m_field0, rwRASTERFLIPWAITVSYNC);
}

bool IsForeground()
{
    return aptIsActive();
}

bool isForegroundWindow()
{
    return IsForeground();
}

void MessageLoop()
{
    if (!PortSuspendPumpApt()) {
        PortSuspendOnExit();
        PortRequestExit("Home");
        return;
    }
    if (PortSuspendOnResumeFrame())
        resumedFromSuspend = true;
    hidScanInput();
    ScanNativeInput();

    bool uiReady = false;
    bool inMenu = false;
    bool inGameplay = false;
    if (gGameState == GS_PLAYING_GAME) {
        uiReady = true;
        inMenu = FrontEndMenuManager.m_field5c != 0;
        const bool darkHold = TheCamera.GetScreenFadeStatus() == DARK_SCREEN &&
                              TheCamera.GetFadingDirection() != FADING_IN;
        inGameplay = FindPlayerPed() != NULL && !inMenu && !darkHold && !CCutsceneMgr::IsCutsceneProcessing() &&
                     !TheCamera.m_WideScreenOn;
    } else if (gGameState == GS_FRONTEND) {
        uiReady = true;
        inMenu = true;
    }
    const int activeBottomMode = PortTestHarnessBottomScreenMode(GetBottomScreenMode());
    const int activeTopHudMode = PortTestHarnessTopHudMode(GetTopHudMode());
    PortBottomUiSyncState(uiReady, inMenu, inGameplay, activeBottomMode, activeTopHudMode);

    // Keep gyroscope hardware powered only during active unpaused gameplay.
    const bool gyroGameplay = inGameplay && !CTimer::m_UserPause && !CTimer::m_CodePause;
    PortGyroSyncActive(gyroGameplay);
    PortGyroSample();
    // A settings write takes several frames, which only a menu can hide.
    if (inMenu)
        PortFrontendStoreGyroBias();

    static touchPosition lastTouch = {0, 0};
    static bool touchActive = false;
    static bool diagTouchPass = false;
    u32 touchKeysDown = hidKeysDown();
    u32 touchKeysHeld = hidKeysHeld();
    u32 touchKeysUp = hidKeysUp();
    int scriptTouchX = 0;
    int scriptTouchY = 0;
    const bool scriptTouch = PortTestHarnessApplyTouch(&scriptTouchX, &scriptTouchY, KEY_TOUCH, &touchKeysDown,
                                                       &touchKeysHeld, &touchKeysUp);

    if (touchKeysDown & KEY_TOUCH) {
        hidTouchRead(&lastTouch);
        if (scriptTouch) {
            lastTouch.px = (u16)scriptTouchX;
            lastTouch.py = (u16)scriptTouchY;
        }
        touchActive = true;
        if (PortBottomUiIsDiagActive()) {
            if ((gGameState == GS_PLAYING_GAME || gGameState == GS_FRONTEND) &&
                PortBottomRectContains(PortBottomDiagExitRect(), lastTouch.px, lastTouch.py)) {
                diagTouchPass = false;
                PortBottomUiTouchDown(lastTouch.px, lastTouch.py);
            } else {
                diagTouchPass = true;
                PortDiagScreenTouch(lastTouch.px, lastTouch.py);
            }
        } else {
            diagTouchPass = false;
            PortBottomUiTouchDown(lastTouch.px, lastTouch.py);
        }
    } else if ((touchKeysHeld & KEY_TOUCH) && touchActive) {
        hidTouchRead(&lastTouch);
        if (scriptTouch) {
            lastTouch.px = (u16)scriptTouchX;
            lastTouch.py = (u16)scriptTouchY;
        }
        if (!diagTouchPass)
            PortBottomUiTouchMove(lastTouch.px, lastTouch.py);
    }

    if ((touchKeysUp & KEY_TOUCH) && touchActive) {
        // Use the last held coordinate because libctru zeros touchPosition on release.
        touchActive = false;
        if (!diagTouchPass)
            PortBottomUiTouchUp(lastTouch.px, lastTouch.py);
        diagTouchPass = false;
    }
}

long DInput_InitMouseDevice(bool)
{
    return 1;
}

long DInput8_GetMouseState(DIMOUSESTATE2 *state)
{
    if (state)
        memset(state, 0, sizeof(*state));
    return 1;
}

void DIReleaseMouse() {}
int CapturePad(unsigned int padID)
{
    if (padID != 0)
        return 0;
    // Restore defaults after shared control reset.
    if (ControlsManager.GetControllerKeyAssociatedWithAction(PED_FIREWEAPON, JOY_STICK) == NO_JOYBUTTONS)
        InitialiseNativeControls();

    Port3dsMappedState mapped;
    Port3dsInputState input = nativeInput;
    bool skipPress = false;
    PortTestHarnessApplyInput(&input, &skipPress);
    PortBottomUiMergeTouchSticks(&input.circleX, &input.circleY, &input.cStickX, &input.cStickY);
    // Menus and input scripts always use the default layout, so neither depends on stored bindings.
    const bool defaultLayout = FrontEndMenuManager.m_field5c || PortTestHarnessDefaultLayout();
    const Port3dsControlMap &controlMap = defaultLayout ? Port3dsDefaultControlMap() : PortControlMap();
    // Apply stick sensitivity to camera rates while keeping camera axes full-range.
    Port3dsSetCameraSensitivity(AxisStickSensitivity(controlMap, PORT3DS_AXIS_CAMERA_X),
                                AxisStickSensitivity(controlMap, PORT3DS_AXIS_CAMERA_Y));
    Port3dsCStickConfig cstickCfg;
    cstickCfg.sensitivityPct = PORT_3DS_CSTICK_SENS_DEFAULT;
    cstickCfg.deadzonePct = GetCStickDeadzone();
    const int stickCurve = GetStickCurve();
    // Keep menu stick navigation linear at full sensitivity regardless of gameplay tuning.
    Port3dsStickConfig circleCfg;
    circleCfg.sensitivityPct = FrontEndMenuManager.m_field5c ? PORT_3DS_CPAD_SENS_DEFAULT : GetCirclePadSensitivity();
    circleCfg.deadzonePct = PORT_3DS_CPAD_DEADZONE_DEFAULT;
    circleCfg.curveMode = FrontEndMenuManager.m_field5c ? PORT_3DS_STICK_CURVE_LINEAR : stickCurve;
    Port3dsMapInput(input, &mapped, &inputChordState, &cstickCfg, &circleCfg, stickCurve);
    PortControlCaptureFeed(Port3dsHeldMapInputs(mapped), (input.buttons & PORT3DS_BUTTON_START) != 0);
    Port3dsStickConfig cstickAxisCfg;
    cstickAxisCfg.sensitivityPct = GetCStickSensitivity();
    cstickAxisCfg.deadzonePct = cstickCfg.deadzonePct;
    cstickAxisCfg.curveMode = stickCurve;
    Port3dsRouteSticks(input, controlMap, circleCfg, cstickAxisCfg, &mapped);
    // The physical D-Pad drives hydraulics, so buttons are remapped only afterwards.
    Port3dsApplyLowriderDpadHydraulics(&mapped, IsLowriderChallengeHydraulicsActive());
    Port3dsRemapButtons(controlMap, FrontEndMenuManager.m_field5c, &inputRemapState, &mapped);
    SendNativeActions(mapped.actions);
    ScreenActions(mapped.actions);

    DIJOYSTATE2 state;
    memset(&state, 0, sizeof(state));
    state.lX = mapped.leftX;
    state.lY = mapped.leftY;
    state.lZ = mapped.rightX;
    state.lRz = mapped.rightY;
    for (int i = 0; i < 4; i++)
        state.rgdwPOV[i] = 0xffffffffu;
    memcpy(state.rgbButtons, mapped.buttons, sizeof(mapped.buttons));
    // Press Cross (button index 1) to skip active cutscenes during scripted startup.
    if (skipPress)
        state.rgbButtons[1] = 0x80;

    if (inputRemapState.resumed)
        ResumeHeldInputs(controlMap, inputRemapState.resumed);
    if (ControlsManager.m_bJoyJustInitialised) {
        ControlsManager.m_OldJoyState = state;
        ControlsManager.m_NewJoyState = state;
        ControlsManager.m_bJoyJustInitialised = false;
    } else {
        ControlsManager.m_OldJoyState = ControlsManager.m_NewJoyState;
        ControlsManager.m_NewJoyState = state;
    }

    RsPadEventHandler(rsPADBUTTONUP, &padID);
    padID = CPad::GetMapPadOneToPadTwo() != 0;
    RsPadEventHandler(rsPADBUTTONUP, &padID);
    RsPadEventHandler(rsPADBUTTONDOWN, &padID);

    CPad *pPad = CPad::GetPad(padID);
    float padX1 = state.lX * 0.0005f;
    float padY1 = state.lY * 0.0005f;
    float padX2 = state.lZ * 0.0005f;
    float padY2 = state.lRz * 0.0005f;

    if (padX1 != 0.0f)
        pPad->PCTempJoyState.LeftStickX = padX1 * PAD_STICK_RANGE;
    if (padY1 != 0.0f)
        pPad->PCTempJoyState.LeftStickY = padY1 * PAD_STICK_RANGE;
    if (padX2 != 0.0f)
        pPad->PCTempJoyState.RightStickX = padX2 * PAD_STICK_RANGE;
    if (padY2 != 0.0f)
        pPad->PCTempJoyState.RightStickY = padY2 * PAD_STICK_RANGE;
    PortPoolUiApplyPad(PortBottomUiIsPoolViewActive());
    return 0;
}
extern "C" void gtaTranslateShiftKey(RsKeyCodes *, int) {}

int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    if (maxModes <= 0)
        return 0;
    modes[0].width = 400;
    modes[0].height = 240;
    modes[0].depth = 32;
    modes[0].fullScreen = true;
    modes[0].refreshRate = 60;
    return 1;
}

void PortWindowSetVideoMode(const PortVideoMode &) {}
void PortWindowSwap(bool) {}
bool PortWindowIsHeadless() { return false; }

void PortDescribeAddress(const void *, char *text, unsigned size)
{
    if (size)
        text[0] = '\0';
}

extern "C" BOOL WINAPI ClientToScreen(HWND, LPPOINT)
{
    return TRUE;
}

extern "C" BOOL WINAPI SetCursorPos(int, int)
{
    return TRUE;
}

int main(int argc, char **argv)
{
    osSetSpeedupEnable(true);
    PortStartupMark("system and data directory");
    bool firstRun = true;
    bool menuMemoryLogged = false;
    RwV2d pos;

    PortDiagScreenInit();
    PortDiagEvent("startup", "native citro3d");
    bool installedCia = DescribeSystem();
    if (!PortHeapGrantReport()) {
        PortHeapGrantHalt();
        PortDiagScreenShutdown();
        return 1;
    }
    PortMemoryInit();
    PortGpuReleaseReserve(PORT_GPU_RELEASE_INITIAL_CAPACITY);
    if (!PortSelectDataDirectory(NULL, NULL)) {
        PortDiagEvent("startup failed", "data directory");
        const char *missingLines[] = {
            "Game files were not found on the SD card.",
            "",
            "Expected folder:",
            "  /3ds/gtasa",
            "",
            "Copy the PC game data (data/gta.dat and",
            "models/gta3.img) there and relaunch.",
        };
        PortEarlyErrorScreen("Missing Game Files", missingLines,
                             (int)(sizeof(missingLines) / sizeof(missingLines[0])),
                             "Press any button to exit.", 0);
        PortGpuReleaseShutdown();
        PortDiagScreenShutdown();
        gfxExit();
        return 1;
    }
    // Plan the texture cache before RenderWare starts and defer UI until rsCAMERASIZE.
    PortTexCachePlanResult texCachePlan = PortTexCachePlan();
    if (texCachePlan == PORT_TEXCACHE_NEEDS_UI)
        PortTexCacheSetSuspended(true);
    // Record the installed version, package mode, and executable path for updates.
    PortUpdateInit(argc, argv, installedCia);
    // Apply production rendering defaults before optional test-harness overrides run.
    PortGpuSetExplicitFlush(true);
    PortGrassSetMode(PORT_GRASS_GROUPS);
    PortRenderSetDirectDraws(true);
    PortRenderSetIm2DBuffer(true);
    PortRenderSetCommandParts(true);
    PortVehicleLodSetFarWheels(false);
    PortVehicleLodSetWheelSets(true);
    PortRenderSetWorldApart(false);
    PortTestHarnessInit();
    PortStartupMark("rsINITIALIZE");
    if (RsEventHandler(rsINITIALIZE, NULL) == rsEVENTERROR) {
        PortDiagFailure("startup initialize", "rsINITIALIZE", 0);
        PortDiagFlush();
        PortGpuReleaseShutdown();
        PortDiagScreenShutdown();
        return 1;
    }

    ControlsManager.MakeControllerActionsBlank();
    ControlsManager.InitDefaultControlConfiguration();
    ControlsManager.InitDefaultControlConfigMouse(MousePointerStateHelper.GetMouseSetUp(),
                                                  FrontEndMenuManager.m_ControlMethod == 0);
    PortStartupMark("rsRWINITIALIZE");
    if (!RsEventHandler(rsRWINITIALIZE, PsGlobal.m_field0)) {
        PortDiagFailure("startup initialize", "rsRWINITIALIZE", 0);
        RsEventHandler(rsTERMINATE, NULL);
        PortGpuReleaseShutdown();
        PortDiagFlush();
        PortDiagScreenShutdown();
        return 1;
    }

    PortStartupMark("settings and controls");
    PortMemorySnapshot("renderer");
    RwRect rect = {0, 0, RsGlobal.screenWidth, RsGlobal.screenHeight};
    RsEventHandler(rsCAMERASIZE, &rect);
    // Run texture cache conversion or notice inside the native GTA SA UI.
    if (texCachePlan == PORT_TEXCACHE_NEEDS_UI) {
        bool texCacheOk = PortTexCacheRun();
        PortTexCacheSetSuspended(false);
        if (!texCacheOk) {
            RsEventHandler(rsRWTERMINATE, NULL);
            RsEventHandler(rsTERMINATE, NULL);
            PortGpuReleaseShutdown();
            CMemoryMgr::Shutdown();
            PortDiagEvent("clean exit", "Home");
            PortDiagScreenShutdown();
            return 0;
        }
    }
    InitialiseNativeControls();
    if (!UserSettingsHasMenuAndControls())
        FrontEndMenuManager.SaveSettings();
    PortBottomUiInit();

    for (;;) {
        memset(&inputChordState, 0, sizeof(inputChordState));
        pos.x = RsGlobal.screenWidth * 0.5f;
        pos.y = RsGlobal.screenHeight * 0.5f;
        RsMouseSetPos(&pos);
        gamma.init();

        while (!RsGlobal.quit && !FrontEndMenuManager.m_WantsToRestartGame) {
            unsigned long long frameStartNs = PortNanoseconds();
            PortCountersFrameStart();
            PORT_UPDATE(PORT_UPDATE_OTHER_INPUT, MessageLoop());
            if (RsGlobal.quit)
                break;
            // Reap finished updater worker threads and release APT sleep locks.
            PortUpdatePoll();
            if (resumedFromSuspend) {
                resumedFromSuspend = false;
                frameStartNs = PortNanoseconds();
                PortCountersFrameStart();
            }
            if (!IsForeground()) {
                memset(&inputChordState, 0, sizeof(inputChordState));
                PortBottomUiTouchCancel();
                Sleep(100);
                continue;
            }

            switch (gGameState) {
            case GS_START_UP:
                PortStartupMark("movie states");
                gGameState = GS_INIT_LOGO_MPEG;
                break;
            case GS_INIT_LOGO_MPEG:
                gGameState = GS_LOGO_MPEG;
                break;
            case GS_LOGO_MPEG:
                CPad::UpdatePads();
                gGameState = GS_INIT_INTRO_MPEG;
                break;
            case GS_INIT_INTRO_MPEG:
                gGameState = GS_INTRO_MPEG;
                break;
            case GS_INTRO_MPEG:
                CPad::UpdatePads();
                gGameState = GS_INIT_ONCE;
                break;
            case GS_INIT_ONCE:
                PortDiagEvent("state", "GS_INIT_ONCE");
                if (!PortUpdateSkipInitialBanner()) {
                    PortStartupMark("title splashes");
                    CLoadingScreen::Init(true);
                    PortStartupMark("title fade in");
                    CLoadingScreen::DoPCTitleFadeIn();
                }
                PortStartupMark("essentials after RW");
                if (!CGame::InitialiseEssentialsAfterRW()) {
                    RsGlobal.quit = TRUE;
                    break;
                }
                PortStartupMark("core data after RW");
                // The sound engine reports no reason when one of its files is bad.
                StopOnBrokenAudioFile();
                CGame::InitialiseCoreDataAfterRW();
                PortMemorySnapshot("init");
                gGameState = GS_INIT_FRONTEND;
                break;
            case GS_INIT_FRONTEND:
                FrontEndMenuManager.m_field33 = true;
                FrontEndMenuManager.m_MainMenu = true;
                gGameState = GS_FRONTEND;
                PortDiagEvent("state", "GS_FRONTEND");
                PortMemorySnapshot("frontend");
                if (CLoadingScreen::IsActive()) {
                    PortStartupMark("title fade out");
                    CLoadingScreen::DoPCTitleFadeOut();
                    PortStartupMark("splash release");
                    CLoadingScreen::Shutdown(false);
                    PortMemorySnapshot("splash release");
                }
                PortStartupMark("menu");
                // Start the background update check only when entering the interactive menu.
                if (!PortTestHarnessNewGameActive())
                    PortUpdateStartBackgroundCheck();
                break;
            case GS_FRONTEND:
                RsEventHandler(rsFRONTENDIDLE, NULL);
                if (!menuMemoryLogged) {
                    PortMemorySnapshot("menu");
                    menuMemoryLogged = true;
                    // Open the update screen directly when mock updater testing is active.
                    if (PortUpdateConsumeAutoOpen()) {
                        aScreens[SCR_UPDATE].m_nParentScreen = SCR_MAINMENU;
                        aScreens[SCR_UPDATE].m_nParentOption = 0;
                        FrontEndMenuManager.SwitchToNewScreen(SCR_UPDATE);
                    }
                }
                if (PortTestHarnessShouldAutoStartNewGame() && FrontEndMenuManager.m_field5c) {
                    // Exit the menu immediately when the new-game test marker is set.
                    FrontEndMenuManager.m_field5c = false;
                    // Release menu textures explicitly as SwitchMenuOnAndOff does on normal exit.
                    FrontEndMenuManager.UnloadTextures();
                    CTimer::EndUserPause();
                    gamma.setGamma(FrontEndMenuManager.m_field3c / BRIGHTNESS_GAMMA_SCALE, true);
                }
                if (FrontEndMenuManager.m_field5c && !FrontEndMenuManager.WantsToLoad)
                    break;
                if (FrontEndMenuManager.WantsToLoad)
                    gGameState = GS_INIT_PLAYING_GAME;
                else if (PortTestHarnessShouldAutoStartNewGame()) {
                    gGameState = GS_INIT_PLAYING_GAME;
                    break;
                } else
                    break;
            case GS_INIT_PLAYING_GAME:
                // Release updater network services before starting gameplay allocations.
                PortUpdateShutdown();
                PortStartupMark("loading tune");
                AudioEngine.StartLoadingTune();
                // Clear both bottom buffers so the menu card does not freeze during load.
                for (int i = 0; i < 2; i++) {
                    if (DoRWStuffStartOfFrame(0, 0, 0, 0, 0, 0, 255)) {
                        PortBottomUiClearForTransition();
                        DoRWStuffEndOfFrame();
                    }
                }
                // Show top-screen loading and collision cache progress while initializing.
                PortLoadProgressBegin();
                InitialiseGame();
                PortLoadProgressEnd();
                gGameState = GS_PLAYING_GAME;
                if (RsGlobal.quit || PortSuspendExiting()) {
                    RsGlobal.quit = TRUE;
                    break;
                }
                PortDiagEvent("state", "GS_PLAYING_GAME");
                PortMemorySnapshot("playing");
                FrontEndMenuManager.m_MainMenu = false;
                PortStartupMark("audio after loading");
                AudioEngine.InitialisePostLoading();
                PortStartupMark("intro to control");
                PortTestHarnessOnPlayingStart();
                break;
            case GS_PLAYING_GAME:
                PORT_UPDATE(PORT_UPDATE_OTHER_HARNESS, PortTestHarnessTickPlaying());
                StartupControlUpdate();
                RsEventHandler(rsIDLE, (void *)TRUE);
                // Record the player world coordinates for frame performance counters.
                if (FindPlayerPed()) {
                    CVector place = FindPlayerCoors();
                    PortCountersPlace(place.x, place.y, place.z);
                }
                break;
            }
            // Hand pending log lines to the background worker every frame.
            PortDiagPoll();
            PortHeapPoll();
            // Attribute lower-screen diagnostic redraw time to the diagnostics counter.
            unsigned long long diagnostics = PortCountersNow();
            PortDiagScreenFrame(frameStartNs);
            PortCountersAdd(PORT_COST_DIAGNOSTICS, diagnostics);
            PortCountersFrameEnd();
        }

        FrontEndMenuManager.UnloadTextures();
        PortBottomUiResetForMenu();
        PortBottomUiSyncState(false, false, false,
                              PortTestHarnessBottomScreenMode(GetBottomScreenMode()),
                              PortTestHarnessTopHudMode(GetTopHudMode()));
        if (RsGlobal.quit || !FrontEndMenuManager.m_WantsToRestartGame)
            break;
        CCheat::ResetCheats();
        CPad::StopPadsShaking();
        CTimer::Stop();
        if (FrontEndMenuManager.WantsToLoad) {
            CGame::ShutDownForRestart();
            CGame::InitialiseWhenRestarting();
            FrontEndMenuManager.WantsToLoad = false;
        } else if (firstRun) {
            gGameState = FrontEndMenuManager.m_field5e == 1 ? GS_INIT_FRONTEND : GS_INIT_PLAYING_GAME;
        } else {
            CGame::ShutDownForRestart();
            CGame::InitialiseWhenRestarting();
        }
        firstRun = false;
        FrontEndMenuManager.m_field5e = false;
        FrontEndMenuManager.m_WantsToRestartGame = false;
    }

    PortFrontendStoreGyroBias();
    // Write what the menu still held when the game was left from inside it.
    UserSettingsSave();
    // Disable gyroscope sensor and stop any running updater worker before tearing down.
    PortGyroShutdown();
    PortUpdateShutdown();
    // Finish any pending asynchronous player cache write before releasing memory.
    PortPlayerCacheFlush();
    // Remove test fixture lights from the scene before world teardown.
    PortTestHarnessShutdown();
#ifdef GTASA_3DS_PED_ROOT_CHECK
    PortPedRootCheckWrite("exit");
#endif
    // Destroy world entities before shutting down audio so vehicle radio teardown stays valid.
    if (gGameState == GS_PLAYING_GAME)
        CGame::Shutdown();
    AudioEngine.Shutdown();
    RsEventHandler(rsRWTERMINATE, NULL);
    RsEventHandler(rsTERMINATE, NULL);
    PortGpuReleaseShutdown();
    PortMemorySnapshot("shutdown");
    CMemoryMgr::Shutdown();
    PortDiagEvent(exitReason ? "clean exit" : "shutdown", exitReason ? exitReason : "game");
    PortDiagScreenShutdown();
    if (PortUpdateRestartPending()) {
        const u64 titleId = 0x0004000000000000ULL | ((u64)GTASA_3DS_CIA_UNIQUE_ID << 8);
        PortUpdateFinishRestart(titleId);
    }
    return 0;
}

void ProcessPadShake() {}

bool PortPadsActive() { return false; }

bool PortPadGetState(int index, PortPadState *state)
{
    (void)index;
    (void)state;
    return false;
}

int PortPadFamily(int) { return PORT_PAD_FAMILY_NONE; }

int PortPadButtonOf(int, int) { return PORT_PAD_BUTTON_NONE; }

int32 MenuGetNumDisplays() { return 1; }

int32 MenuGetDisplayInUse() { return 0; }

void MenuGetDisplayName(int32, char *pName, int32 Size)
{
    if (!pName || Size <= 0)
        return;
    snprintf(pName, (size_t)Size, "New 3DS");
}

void MenuSetDisplay(int32) {}

bool8 GetDiscordPresence() { return false; }

void SetDiscordPresence(bool8) {}

void DiscordPresenceMissionTitle(const char *) {}

void DiscordPresenceProcess() {}

void DiscordPresenceShutdown() {}
