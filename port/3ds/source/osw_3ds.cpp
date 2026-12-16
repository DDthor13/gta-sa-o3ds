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

#include "platform/platform.h"
#include "../../linux/platform/pads.h"
#include "build_id_3ds.h"
#include "bottom_ui_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "draw_distance_3ds.h"
#include "draw_passes_3ds.h"
#include "frame_limit_3ds.h"
#include "fs_objects_3ds.h"
#include "fx_fill_3ds.h"
#include "vertex_path_3ds.h"
#include "view_aspect_3ds.h"
#include "gamma_3ds.h"
#include "vehicle_batch_3ds.h"
#include "vehicle_lod_3ds.h"
#include "lines_rate_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "early_screen_3ds.h"
#include "gpu_release_3ds.h"
#include "grass_3ds.h"
#include "memory_3ds.h"
#include "heap_split_3ds.h"
#include "input_3ds.h"
#include "input_script_3ds.h"
#include "local_light_cleanup_3ds.h"
#include "persistence_3ds.h"
#include "playercache_3ds.h"
#include "progress_screen_3ds.h"
#include "render_3ds.h"
#include "updater_3ds.h"
#include "startup_3ds.h"
#include "stream_counters_3ds.h"
#include "suspend_3ds.h"
#include "repeatable_3ds.h"
#include "sweep_ground_3ds.h"
#include "texcache_3ds.h"
#include "texcache_generate_3ds.h"
#include "texcache_reader_3ds.h"
#include "vfx_settings_3ds.h"
#include "Audio/AudioEngine.h"
#include "Audio/AEStreamingChannel.h"
#include "Audio/audiozones.h"
#include "Animation/AnimBlendAssociation.h"
#include "Animation/AnimManager.h"
#include "Animation/CutsceneMgr.h"
#include "Animation/RpAnimBlend.h"
#include "Collision/ColPoint.h"
#include "Collision/ColTriangle.h"
#include "Collision/Collision.h"
#include "Control/carctrl.h"
#include "Control/cheat.h"
#include "Control/entryexits.h"
#include "Control/replay.h"
#include "Control/script.h"
#include "Core/Camera.h"
#include "Core/Clock.h"
#include "Core/FileMgr.h"
#include "Core/General.h"
#include "Core/Game.h"
#include "Core/Main.h"
#include "Core/ModelIds.h"
#include "Core/Pad.h"
#include "Core/TimeCycle.h"
#include "Core/Timer.h"
#include "Core/Wanted.h"
#include "Core/World.h"
#include "Core/controllerconfig.h"
#include "Core/player.h"
#include "Core/Pools.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Peds/copped.h"
#include "Peds/population.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Vehicles/Automobile.h"
#include "Vehicles/Bike.h"
#include "Vehicles/Heli.h"
#include "Vehicles/Planes.h"
#include "Vehicles/Vehicle.h"
#include "Task/Task.h"
#include "Task/TaskCarAccessories.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Menus.h"
#include "FrontEnd/hud.h"
#include "FrontEnd/loadingscreen.h"
#include "Renderer/Lines.h"
#include "Renderer/PostEffects.h"
#include "Renderer/Streaming.h"
#include "Renderer/weather.h"
#include "RwStuff/handy.h"
#include "RwStuff/MemoryMgr.h"
#include "RwStuff/setup.h"
#include "SaveLoad/pcsave.h"
#include "Text/messages.h"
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

void PortMakeUserDirectories();
bool PortTestNewGameRequested();
int PortReadTestInputScript(char *text, unsigned size);
bool PortTestFlushExplicitRequested();
bool PortTestFlushBlanketRequested();
bool PortTestGrassPerPlantRequested();
bool PortTestGrassRunsRequested();
bool PortTestGrassKeptRequested();
bool PortTestStreamLegacyRequested();
bool PortTestDrawCostWholeRequested();
bool PortTestRepeatableRequested();
bool PortPcLogosRequested();
int PortReadDrawDistanceFile(char *text, unsigned size);
int PortReadVehicleLodFile(char *text, unsigned size);
bool PortTestVehicleFarWheelsRequested();
bool PortTestVehicleWheelsApartRequested();
bool PortTestLinesHalfRateRequested();
bool PortTestEtc1BenchRequested();
void PortEtc1Bench();
bool PortTestDrawCitro3dRequested();
bool PortTestDrawCompareRequested();
void PortRenderSetDirectDraws(bool enabled);
void PortRenderSetWorldApart(bool apart);
bool PortTestIm2DImmediateRequested();
bool PortTestIm2DCompareRequested();
void PortRenderSetIm2DBuffer(bool enabled);
void PortRenderCompareIm2D(bool im2d);
void PortRenderCompareFrame(int label, bool directPath);
bool PortTestCommandWholeRequested();
bool PortTestPartsCompareRequested();
void PortRenderSetCommandParts(bool enabled);
void PortRenderSetCommandChecksum(bool enabled);
void PortRenderSetFarVerify(bool enabled);
void PortRenderSetFarList(int mode);
void PortRenderCompareParts(bool enabled);
void PortRenderSetPartTail(bool enabled);
void PortRenderSetViewSide(unsigned thousandths);
void PortRenderSetFillScreens(int screens);
bool PortRenderSetWorldVariant(int variant);
void PortRenderSetStereoOverride(bool active, bool enabled, float slider);
void PortRenderSetOpaqueSort(bool enabled);
void PortRenderSetEarlyDepth(bool enabled);

namespace {

RwMemoryFunctions memoryFunctions = {CMemoryMgr::Malloc, CMemoryMgr::Free, CMemoryMgr::Realloc, CMemoryMgr::Calloc};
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
unsigned previousActions;
// Lower-screen chord action bits held on the previous frame.
unsigned previousScreenActions;
// Control held this long counts as lasting
const int CONTROL_FRAMES = 60;
bool testSkip;
bool testSkipPress;
bool testCutsceneLogged;
bool testControlLogged;
int testControlFrames;
int startupControlFrames;
CRunningScript *testScript;
Int32 testScriptEnd;
Port3dsInputScript testInput;
bool testInputLoaded;
bool testInputActive;
uint32 testInputLast;
uint32 testInputClock;
int testInputStep;
// Script display name shown on the bottom diagnostics screen.
char testInputName[PORT3DS_SCRIPT_NAME_MAX];
Port3dsSteerState testSteer;
unsigned testAsideLogged;
// Active scripted sweep state, start position, ground height, and travelled distance.
int testSweepStep = -1;
float testSweepStartX, testSweepStartY, testSweepStartZ, testSweepZ, testSweepTravelled;
int testSweepMisses;
bool testSweepVehicle;
// Ground height at the last sweep's point
float testSweepGround;
bool testSweepArrived;
// Pinned sweep arrival pose held while streaming settles for a snap.
bool testSweepSnapHold;
float testSweepSnapX, testSweepSnapY, testSweepSnapHeading;
// Clock and weather values held across frames by scripted commands.
bool testClockHeld;
int testClockHours;
int testClockMinutes;
bool testWeatherHeld;
int testWeatherType;
// True when traffic densities are forced to zero.
bool testTrafficOff;
// True when custom population density percentages are held against scripts.
bool testDensityHeld;
int testDensityPeds;
int testDensityCars;
// Cleared box half size around the player
const float TRAFFIC_CLEAR_RANGE = 400.0f;
// Scripted bottom-screen and top-HUD mode overrides (-1 uses persisted menu settings).
int testBottomScreenOverride = -1;
int testTopHudOverride = -1;
// Draw-compare frozen test windows scheduled after player control begins:
// - waits COMPARE_SETTLE frames, then runs frozen windows every COMPARE_INTERVAL frames
bool testDrawCompare;
int testCompareFrame;
const int COMPARE_SETTLE = 150;
const int COMPARE_INTERVAL = 600;
const int COMPARE_FRAMES = 9;
// Pending scripted command index and warp streaming wait state.
int testInputCommand = -1;
bool testInputHold;
u64 testInputHoldStart;
u64 testInputQuietSince;
// Active interior transition state and saved entry-exit link pointer.
bool testInteriorWait;
bool testInteriorSeenBusy;
bool testInteriorSettling;
const Port3dsScriptStep *testInteriorStep;
CEntryExit *testInteriorEnex;
CEntryExit *testInteriorSavedLink;
int testInteriorTargetArea;
// Requests idle this long count as loaded
const u64 WARP_QUIET_MS = 1000;
const u64 WARP_TIMEOUT_MS = 30000;
// Active burning-aircraft fixture state and spawn parameters.
const Port3dsScriptStep *testBurn;
CPlane *testBurnPlane;
float testBurnZ, testBurnHeading, testBurnSpeed;
// Active damaged-car or tank fixture state and spawn parameters.
const Port3dsScriptStep *testDamage;
CAutomobile *testDamageCar;
int testDamageModel = MODEL_ADMIRAL;
float testDamageHeading, testDamageSpeed, testDamageHealth;
// Active scripted NRG-500 motorcycle fixture and pending spawn step.
const Port3dsScriptStep *testBikeStep;
CBike *testBike;
// Scripted minimum wanted level (-1 leaves wanted behavior untouched).
int testWantedLevel = -1;
// Active police helicopters spawned by the scripted helis command.
enum { TEST_MAX_HELIS = 4 };
CHeli *testHelis[TEST_MAX_HELIS];
// Pending snap waiting for streaming to settle and remaining freeze frames.
const Port3dsScriptStep *testSnap;
int testSnapFreeze;
const int SNAP_FREEZE_FRAMES = 150;
// Deferred snap log line emitted after frozen frames settle to avoid first-frame variance.
const Port3dsScriptStep *testSnapLine;
const int SNAP_LINE_FRAMES = 2;
// Frame counter elapsed since the last snap freeze ended.
int testSnapFrames = -1;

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

// Report draw distance and vehicle LOD scales; startup triggers the draw distance event once.
void DescribeScales(bool startup = false)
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

// Display names for controls not bound as JOY buttons:
// - stick actions map to pad directions and chords map to keyboard events
struct NativeControlName
{
    e_ControllerAction action;
    const char *name;
};

const NativeControlName nativeControlNames[] = {
    {GO_FORWARD, "Circle Pad Up"},
    {GO_BACK, "Circle Pad Down"},
    {GO_LEFT, "Circle Pad Left"},
    {GO_RIGHT, "Circle Pad Right"},
    {VEHICLE_STEER_UP, "Circle Pad Up"},
    {VEHICLE_STEER_DOWN, "Circle Pad Down"},
    {VEHICLE_STEER_LEFT, "Circle Pad Left"},
    {VEHICLE_STEER_RIGHT, "Circle Pad Right"},
    {VEHICLE_TURRETLEFT, "C-Stick Left"},
    {VEHICLE_TURRETRIGHT, "C-Stick Right"},
    {VEHICLE_TURRETUP, "C-Stick Down"},
    {VEHICLE_TURRETDOWN, "C-Stick Up"},
    {PED_1RST_PERSON_LOOK_LEFT, "C-Stick Left"},
    {PED_1RST_PERSON_LOOK_RIGHT, "C-Stick Right"},
    {PED_1RST_PERSON_LOOK_UP, "C-Stick Down"},
    {PED_1RST_PERSON_LOOK_DOWN, "C-Stick Up"},
    {PED_WALK, "Select+D-Pad Up"},
    {VEHICLE_RADIO_TRACK_SKIP, "Select+D-Pad Down"},
    {VEHICLE_LOOKBEHIND, "ZL+ZR"},
};

CRunningScript *ScriptedCutsceneScript()
{
    for (CRunningScript *script = CTheScripts::pActiveScripts; script; script = script->pNext)
        if (script->EndOfScriptedCutscenePC)
            return script;
    return NULL;
}

// Pulse A during skippable cutscenes and log the transition to sustained player control.
void TestSkipUpdate()
{
    bool cutscene = CCutsceneMgr::IsCutsceneRunning();
    if (!cutscene)
        testCutsceneLogged = false;
    else if (CCutsceneMgr::WasCutsceneSkipped() && !testCutsceneLogged) {
        PortDiagEvent("test switch: skipped cutscene", CCutsceneMgr::GetCutsceneName());
        testCutsceneLogged = true;
    }

    CRunningScript *scripted = ScriptedCutsceneScript();
    if (testScript && (scripted != testScript || testScript->EndOfScriptedCutscenePC != testScriptEnd)) {
        PortDiagEvent("test switch: skipped scripted cutscene in", testScript->ScriptName);
        testScript = NULL;
    }
    if (scripted && !testScript) {
        testScript = scripted;
        testScriptEnd = scripted->EndOfScriptedCutscenePC;
    }

    bool disabled = CPad::GetPad(0)->IsDisabled();
    bool skippable = cutscene || scripted ||
                     (!testControlLogged && !CTheScripts::bMiniGameInProgress && TheCamera.m_WideScreenOn && disabled);
    // A press needs a release first
    testSkipPress = skippable && !testSkipPress;

    // The script starts behind a dark screen
    bool control = !skippable && !CCutsceneMgr::IsCutsceneProcessing() && !disabled &&
                   TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN &&
                   CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed();
    testControlFrames = control ? testControlFrames + 1 : 0;
    if (testControlFrames == CONTROL_FRAMES && !testControlLogged) {
        // Emit startup table before control marker because the burst can trigger log rotation.
        if (PortStartupOpen())
            PortStartupReport();
        PortDiagEvent("test switch", "player control");
        testControlLogged = true;
        testInputActive = testInputLoaded;
        if (testInputActive)
            memset(&inputChordState, 0, sizeof(inputChordState));
        // Flush scripted step log lines asynchronously via the diagnostic log worker.
        PortDiagScriptLines(testInputActive);
        PortCountersOrigin();
        testInputLast = CTimer::GetCurrentTimeInPauseMode();
        testInputClock = 0;
        testInputStep = -1;
    }
}

// Emit the startup timing table once sustained player control is reached.
void StartupControlUpdate()
{
    if (!PortStartupOpen())
        return;
    bool control = testControlLogged;
    if (!testSkip) {
        bool disabled = CPad::GetPad(0)->IsDisabled();
        bool held = !CCutsceneMgr::IsCutsceneRunning() && !CCutsceneMgr::IsCutsceneProcessing() &&
                    !ScriptedCutsceneScript() && !disabled && TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN &&
                    CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed();
        startupControlFrames = held ? startupControlFrames + 1 : 0;
        control = startupControlFrames == CONTROL_FRAMES;
    }
    if (control)
        PortStartupReport();
}

// Pause simulation during draw-compare windows and select each frame's render path.
void DrawCompareUpdate()
{
    int position = testCompareFrame++ - COMPARE_SETTLE;
    if (position >= 0)
        position %= COMPARE_INTERVAL;
    bool frozen = position >= 0 && position < COMPARE_FRAMES;
    if (frozen != CTimer::m_CodePause)
        CTimer::m_CodePause = frozen;
    if (!frozen)
        return;
    // Repeatable runs reseed the RNG identically on every frozen comparison frame.
    if (PortRepeatable())
        CGeneral::SetRandomSeed(PortRepeatableSeed(1));
    int window = (testCompareFrame - 1 - COMPARE_SETTLE) / COMPARE_INTERVAL;
    bool directPath = position > 0 && ((position - 1) / 2) % 2 == 1;
    PortRenderCompareFrame(position > 0 ? window * 100 + position : -1, directPath);
}

// Scripted local-light fixture slots tracked separately from default scene allocations.
struct TestLocalLight {
    RpLight *light;
    RwFrame *frame;
};
TestLocalLight testLocalLights[8];
RpAtomic *testLocalAtomic;

RpAtomic *TestInputFindLitAtomic(RpAtomic *atomic, void *data)
{
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (geometry && (geometry->flags & rpGEOMETRYLIGHT) && (geometry->flags & rpGEOMETRYNORMALS)) {
        *(RpAtomic **)data = atomic;
        return NULL;
    }
    return atomic;
}

int TestInputLocalLightClear()
{
    int cleared = 0;
    for (int i = 0; i < 8; i++) {
        RpLight *light = testLocalLights[i].light;
        RwFrame *frame = testLocalLights[i].frame;
        testLocalLights[i].light = NULL;
        testLocalLights[i].frame = NULL;
        if (light || frame) {
            PortDestroyLocalLight(light, frame);
            cleared++;
        }
    }
    if (testLocalAtomic && Scene.world) {
        RpWorldRemoveAtomic(Scene.world, testLocalAtomic);
        testLocalAtomic = NULL;
    }
    PortRenderSetLights(NULL);
    return cleared;
}

void TestInputLocalLightCreate(const Port3dsScriptStep &step)
{
    if (!Scene.world || !FindPlayerPed())
        return;
    int slot = 0;
    while (slot < 8 && testLocalLights[slot].light)
        slot++;
    if (slot == 8) {
        PortDiagEvent("test input", "localight refused: fixture full");
        return;
    }
    if (!testLocalAtomic) {
        RpClump *clump = (RpClump *)FindPlayerPed()->GetRwObject();
        if (clump)
            RpClumpForAllAtomics(clump, TestInputFindLitAtomic, &testLocalAtomic);
        if (testLocalAtomic) {
            RpWorldAddAtomic(Scene.world, testLocalAtomic);
            RwFrameUpdateObjects(RpAtomicGetFrame(testLocalAtomic));
        }
    }
    int types[3] = {rpLIGHTPOINT, rpLIGHTSPOT, rpLIGHTSPOTSOFT};
    RpLight *light = RpLightCreate(types[step.args[0]]);
    RwFrame *frame = RwFrameCreate();
    if (!light || !frame) {
        PortDestroyLocalLight(light, frame);
        PortDiagEvent("test input", "localight refused: allocation");
        return;
    }
    RpLightSetFrame(light, frame);
    RwFrameSetIdentity(frame);
    RpWorldAddLight(Scene.world, light);
    CVector player = FindPlayerPed()->GetPosition();
    RwV3d position = {player.x + step.args[1], player.y + step.args[2], player.z + step.args[3]};
    RwFrameTranslate(frame, &position, rwCOMBINEREPLACE);
    if (step.args[0] != 0) {
        RwV3d at = {-step.args[1], -step.args[2], -step.args[3]};
        if (RwV3dNormalize(&at, &at) == 0.0f) {
            at.x = 0.0f;
            at.y = 0.0f;
            at.z = -1.0f;
        }
        RwV3d reference = {0.0f, 1.0f, 0.0f};
        if (fabsf(at.y) > 0.99f) {
            reference.x = 1.0f;
            reference.y = 0.0f;
        }
        RwV3d right, up;
        RwV3dCrossProduct(&right, &reference, &at);
        RwV3dNormalize(&right, &right);
        RwV3dCrossProduct(&up, &at, &right);
        frame->modelling.right = right;
        frame->modelling.up = up;
        frame->modelling.at = at;
    }
    RpLightSetRadius(light, (float)step.args[4]);
    RpLightSetConeAngle(light, 3.14159265358979f / 6.0f);
    RwRGBAReal color = {1.0f, 1.0f, 1.0f, 1.0f};
    if (step.args[0] == 0) {
        color.red = 1.0f;
        color.green = 0.55f;
        color.blue = 0.2f;
    } else if (step.args[0] == 1) {
        color.red = 0.3f;
        color.green = 1.0f;
        color.blue = 0.3f;
    } else {
        color.red = 0.3f;
        color.green = 0.5f;
        color.blue = 1.0f;
    }
    RpLightSetColor(light, &color);
    RpLightSetFlags(light, rpLIGHTLIGHTATOMICS | rpLIGHTLIGHTWORLD);
    RwFrameUpdateObjects(frame);
    _rwFrameSyncDirty();
    testLocalLights[slot].light = light;
    testLocalLights[slot].frame = frame;
    int ties = 0;
    RwLLLink *tie = rwLinkListGetFirstLLLink(&light->WorldSectorsInLight);
    RwLLLink *end = rwLinkListGetTerminator(&light->WorldSectorsInLight);
    while (tie != end) {
        ties++;
        tie = rwLLLinkGetNext(tie);
    }
    int atomicTies = 0;
    if (testLocalAtomic) {
        RwLLLink *atomicTie = rwLinkListGetFirstLLLink(&testLocalAtomic->llWorldSectorsInAtomic);
        RwLLLink *atomicEnd = rwLinkListGetTerminator(&testLocalAtomic->llWorldSectorsInAtomic);
        while (atomicTie != atomicEnd) {
            atomicTies++;
            atomicTie = rwLLLinkGetNext(atomicTie);
        }
    }
    const RwSphere *sphere = testLocalAtomic ? RpAtomicGetWorldBoundingSphere(testLocalAtomic) : NULL;
    char detail[192];
    snprintf(detail, sizeof(detail), "localight type=%d slot=%d radius=%d ties=%d current=%d atomic=%d aties=%d world=%d sphere=%.1f,%.1f,%.1f/%.1f", step.args[0],
             slot, step.args[4], ties, RWSRCGLOBAL(curWorld) == Scene.world, testLocalAtomic != NULL, atomicTies,
             testLocalAtomic && RpAtomicGetWorld(testLocalAtomic) == Scene.world, sphere ? sphere->center.x : 0.0f,
             sphere ? sphere->center.y : 0.0f, sphere ? sphere->center.z : 0.0f, sphere ? sphere->radius : 0.0f);
    PortDiagEvent("test input", detail);
}

bool testIm2DLines;
// Scripted post-effect test state and last captured screen filter colours.
bool testPostFxActive;
bool testLastFilterValid;
RwRGBA testLastFilterCol1;
RwRGBA testLastFilterCol2;

void TestInputPostFxReset()
{
    CPostEffects::m_bDisableAllPostEffect = false;
    CPostEffects::m_bSpeedFXTestMode = false;
    CPostEffects::m_bHeatHazeFX = false;
    CPostEffects::m_bNightVision = false;
    CPostEffects::m_bInfraredVision = false;
    CPostEffects::m_bCCTV = false;
    CPostEffects::m_waterEnable = false;
    PortRenderSetCameraCopy(true);
    testPostFxActive = false;
    testLastFilterValid = false;
}

void TestInputPostFxApply(int mode)
{
    CPostEffects::m_bDisableAllPostEffect = false;
    CPostEffects::m_bSpeedFXTestMode = false;
    CPostEffects::m_bHeatHazeFX = false;
    CPostEffects::m_bNightVision = false;
    CPostEffects::m_bInfraredVision = false;
    CPostEffects::m_bCCTV = false;
    CPostEffects::m_waterEnable = false;
    testPostFxActive = true;
    testLastFilterValid = false;
    switch (mode) {
    case 1:
        CPostEffects::m_bDisableAllPostEffect = true;
        break;
    case 2:
        CPostEffects::m_bSpeedFXTestMode = true;
        break;
    case 3:
        CPostEffects::m_bHeatHazeFX = true;
        break;
    case 4:
        CPostEffects::m_bNightVision = true;
        break;
    case 5:
        CPostEffects::m_bInfraredVision = true;
        break;
    case 6:
        CPostEffects::m_bCCTV = true;
        break;
    case 7:
        CPostEffects::m_waterEnable = true;
        break;
    default:
        break;
    }
}

void TestInputEnexReset()
{
    if (testInteriorEnex)
        testInteriorEnex->pLink = testInteriorSavedLink;
    testInteriorWait = false;
    testInteriorSeenBusy = false;
    testInteriorSettling = false;
    testInteriorStep = NULL;
    testInteriorEnex = NULL;
    testInteriorSavedLink = NULL;
    testInteriorTargetArea = AREA_MAIN_MAP;
}

void TestInputLoad()
{
    TestInputLocalLightClear();
    TestInputEnexReset();
    testIm2DLines = false;
    TestInputPostFxReset();
    PortRenderRefuseEtcForMs(0);
    PortRenderSetRefuseEtcAfterWarpMs(0);
    PortRenderSetStereoOverride(false, false, 0.0f);
    PortRenderSetVramTexEnabled(true);
    testBottomScreenOverride = -1;
    testTopHudOverride = -1;
    testDamageModel = MODEL_ADMIRAL;
    testBikeStep = NULL;
    testBike = NULL;
    testSweepVehicle = false;
    testWantedLevel = -1;
    memset(testHelis, 0, sizeof(testHelis));
    char text[8192];
    int length = PortReadTestInputScript(text, sizeof(text));
    if (length < 0)
        return;
    // Isolate scripted run measurements into their own diagnostic counter session.
    PortDiagMeasureBegin(PortCountersFamilies());
    int line = length >= (int)sizeof(text) - 1 ? -1 : Port3dsParseInputScript(text, &testInput);
    char detail[32];
    if (line) {
        if (line < 0)
            snprintf(detail, sizeof(detail), "too large");
        else
            snprintf(detail, sizeof(detail), "line %d", line);
        PortDiagEvent("test input: script error", detail);
        return;
    }
    snprintf(detail, sizeof(detail), "%d steps", testInput.count);
    PortDiagEvent("test input: script loaded", detail);
    testInputLoaded = true;
}

// Measure distance to the nearest ped or vehicle ahead within half a lane width.
float TestInputAhead(CPhysical *body)
{
    const float RANGE = 25.0f;
    const float HALF_LANE = 2.0f;
    const Int16 MAX_FOUND = 16;
    CEntity *found[MAX_FOUND];
    Int16 count = 0;
    CVector position = body->GetPosition();
    CWorld::FindObjectsInRange(position, RANGE, true, &count, MAX_FOUND, found, false, true, true, false, false);
    float heading = body->GetHeading();
    float forwardX = -sinf(heading), forwardY = cosf(heading);
    float nearest = RANGE;
    for (int i = 0; i < count; i++) {
        if (found[i] == body || found[i] == FindPlayerPed())
            continue;
        CVector offset = found[i]->GetPosition() - position;
        float along = offset.x * forwardX + offset.y * forwardY;
        float across = offset.x * forwardY - offset.y * forwardX;
        if (along > 0.0f && along < nearest && fabsf(across) < HALF_LANE)
            nearest = along;
    }
    return nearest;
}

// One line per step, before its input
// - position, heading and speed of the player or vehicle
// - camera heading, pad state of the last frame
void TestInputLog(int step, unsigned elapsed)
{
    CPlayerPed *ped = FindPlayerPed();
    CVehicle *vehicle = FindPlayerVehicle();
    CPhysical *body = vehicle ? (CPhysical *)vehicle : (CPhysical *)ped;
    CVector position(0.0f, 0.0f, 0.0f);
    float heading = 0.0f;
    float speed = 0.0f;
    if (body) {
        position = body->GetPosition();
        heading = body->GetHeading() * 180.0f / PI;
        speed = body->m_vecMoveSpeed.Magnitude() * 50.0f;
    }
    CVector forward = TheCamera.GetForward();
    float camera = atan2f(-forward.x, forward.y) * 180.0f / PI;
    float pitch = asinf(forward.z < -1.0f ? -1.0f : forward.z > 1.0f ? 1.0f : forward.z) * 180.0f / PI;
    const CControllerState &pad = CPad::GetPad(0)->NewState;
    char detail[240];
    // screen: menu screen, then foot 0 or vehicle 1
    snprintf(detail, sizeof(detail),
             "%d t=%u f=%u pos=%.1f,%.1f,%.1f head=%.0f cam=%.0f,%.0f veh=%d speed=%.2f ls=%d,%d rs=%d,%d "
             "x=%d sq=%d tr=%d ci=%d menu=%d,%d screen=%d,%d",
             step, elapsed, (unsigned)CTimer::m_FrameCounter, position.x, position.y, position.z, heading, camera, pitch,
             vehicle ? (int)vehicle->GetModelIndex() : -1, speed, pad.LeftStickX, pad.LeftStickY, pad.RightStickX,
             pad.RightStickY, pad.ButtonCross, pad.ButtonSquare, pad.ButtonTriangle, pad.ButtonCircle,
             FrontEndMenuManager.m_field5c ? 1 : 0, FrontEndMenuManager.CurrentOption,
             (int)FrontEndMenuManager.PortCurrentScreen(), (int)FrontEndMenuManager.RedefiningControls);
    PortDiagEvent("test input: step", detail);
}

// Script state replaces native input
void TestInputApply(Port3dsInputState *input)
{
    // Physics time in play, real time paused
    uint32 now = CTimer::GetCurrentTimeInPauseMode();
    // Hold the script clock while a pending warp loads.
    if (testInputHold) {
        testInputLast = now;
        memset(input, 0, sizeof(*input));
        memset(&inputChordState, 0, sizeof(inputChordState));
        return;
    }
    testInputClock += TIMER_PAUSED ? now - testInputLast : CTimer::GetTimeElapsedInMilliseconds();
    testInputLast = now;
    unsigned elapsed = testInputClock;
    CVehicle *vehicle = FindPlayerVehicle();
    CPhysical *body = vehicle ? (CPhysical *)vehicle : (CPhysical *)FindPlayerPed();
    CVector position = body ? body->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
    bool arrived = body && testInputStep >= 0 &&
                   (Port3dsInputScriptArrived(testInput.steps[testInputStep], position.x, position.y) ||
                    testSweepArrived);
    int step = Port3dsInputScriptStep(testInput, testInputStep, elapsed, arrived);
    if (step != testInputStep) {
        testInputStep = step;
        testSweepArrived = false;
        TestInputLog(step, elapsed);
        // Mark the overlay test name green on the final step.
        if (testInputName[0])
            PortDiagScreenTestName(testInputName, step == testInput.count - 1);
        // Queue script commands so they run between simulation frames.
        if (testInput.steps[step].command != PORT3DS_SCRIPT_INPUT)
            testInputCommand = step;
    }
    if (step < 0)
        memset(input, 0, sizeof(*input));
    else
        *input = testInput.steps[step].input;
    bool steering = step >= 0 && testInput.steps[step].steer && body;
    float aside = Port3dsInputScriptAside(&testSteer, steering, position.x, position.y, elapsed);
    if (!steering)
        return;
    // Log each side-step maneuver once when its timer changes.
    if (aside != 0.0f && testSteer.asideUntil != testAsideLogged) {
        testAsideLogged = testSteer.asideUntil;
        char detail[96];
        snprintf(detail, sizeof(detail), "t=%u pos=%.1f,%.1f side=%s veh=%d", elapsed, position.x, position.y,
                 aside > 0.0f ? "left" : "right", vehicle ? (int)vehicle->GetModelIndex() : -1);
        PortDiagEvent("test input: aside", detail);
    }
    // On foot it steps aside; a vehicle is left
    CVector forward = TheCamera.GetForward();
    Port3dsInputScriptSteer(testInput.steps[step], position.x, position.y, body->GetHeading() * 180.0f / PI,
                            atan2f(-forward.x, forward.y) * 180.0f / PI, vehicle != NULL, input,
                            vehicle ? 0.0f : aside);
    if (vehicle)
        Port3dsInputScriptPace(true, body->m_vecMoveSpeed.Magnitude() * 50.0f, TestInputAhead(body), aside != 0.0f,
                               input);
}

// Set the player or current vehicle heading in degrees and snap the camera behind.
void TestInputLook(CPlayerPed *ped, float degrees)
{
    float heading = DEGTORAD(degrees);
    CVehicle *vehicle = FindPlayerVehicle();
    if (vehicle) {
        vehicle->SetOrientation(0.0f, 0.0f, heading);
        vehicle->SetMoveSpeed(0.0f, 0.0f, 0.0f);
        vehicle->SetTurnSpeed(0.0f, 0.0f, 0.0f);
        if (vehicle->GetVehicleType() == VEHICLE_TYPE_BIKE) {
            CBike *bike = (CBike *)vehicle;
            bike->RideAnimData.m_fLeanAngle = 0.0f;
            bike->RideAnimData.m_fDesiredLeanAngle = 0.0f;
            bike->m_bLeanMatrix = false;
            bike->m_LeanMatrix = bike->GetMatrix();
        }
        vehicle->UpdateRwMatrix();
    } else {
        ped->m_fCurrentHeading = heading;
        ped->m_fDesiredHeading = heading;
        ped->SetHeading(heading);
        ped->UpdateRwMatrix();
    }
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
}

// Return the game clock in repeatable runs or wall clock otherwise.
u64 TestInputNow()
{
    return PortRepeatable() ? (u64)CTimer::GetCurrentTimeInPauseMode() : osGetTime();
}

// Place the player as mission scripts do after loading collision.
// - Load collision first so ground height can be resolved.
// - Then load the scene while the game clock is paused.
void TestInputWarp(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[128];
    if (FindPlayerVehicle()) {
        PortDiagEvent("test input: warp", "skipped in a vehicle");
        return;
    }
    // The locked cities would raise four stars
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    float x = (float)step.args[0], y = (float)step.args[1];
    u64 start = TestInputNow();
    PortRenderNotifyWarp();
    CTimer::Stop();
    bool leftInterior = CGame::currArea != AREA_MAIN_MAP;
    if (leftInterior) {
        CGame::currArea = AREA_MAIN_MAP;
        CStreaming::RemoveBuildingsNotInArea(AREA_MAIN_MAP);
        ped->SetAreaCode(AREA_MAIN_MAP);
        ped->m_pLastEntryExit = NULL;
        CTimeCycle::StopExtraColour(false);
        CEntryExitManager::ms_entryExitStackPosn = 0;
        CPopulation::NumberOfPedsInUseInterior = 0;
    }
    CStreaming::LoadSceneCollision(CVector(x, y, 0.0f));
    bool ground = false;
    // Below a given height, else the highest
    float from = step.args[4] ? (float)step.args[3] + 2.0f : 1000.0f;
    float z = CWorld::FindGroundZFor3DCoord(x, y, from, &ground, NULL);
    if (!ground)
        z = step.args[4] ? (float)step.args[3] : 20.0f;
    ped->Teleport(CVector(x, y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    TestInputLook(ped, (float)step.args[2]);
    CStreaming::LoadScene(CVector(x, y, z));
    if (leftInterior)
        CAudioZones::Update(true, CVector(x, y, z));
    CTimer::Update();
    testInteriorSettling = false;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
    snprintf(detail, sizeof(detail), "%.0f,%.0f,%.1f ground=%d scene=%llums requests=%d", x, y, z, ground ? 1 : 0,
             (unsigned long long)(testInputHoldStart - start), (int)CStreaming::GetNumberModelsRequested());
    PortDiagEvent("test input: warp", detail);
}

// Load the target scene before spawning or moving the burning aircraft.
void TestInputBurnStart(const Port3dsScriptStep &step)
{
    // Refuse spawning a burning aircraft while another vehicle fixture is active.
    if (testDamage || CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        PortDiagEvent("test input: burn failed", "damage car active");
        return;
    }
    if (testBikeStep || CPools::GetVehiclePool().IsValidPtr(testBike)) {
        PortDiagEvent("test input: burn failed", "bike active");
        return;
    }
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    CVector position((float)step.args[0], (float)step.args[1], (float)step.args[2]);
    CTimer::Stop();
    CStreaming::LoadSceneCollision(position);
    CStreaming::LoadScene(position);
    CTimer::Update();
    testBurn = &step;
    testInteriorSettling = false;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// Create or reposition the burning aircraft and seat the player inside.
void TestInputBurnCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testBurn;
    testBurn = NULL;
    if (!ped) {
        PortDiagEvent("test input: burn failed", "no player");
        return;
    }
    // Reuse the existing test aircraft when a later burn step runs.
    CPlane *plane = CPools::GetVehiclePool().IsValidPtr(testBurnPlane) ? testBurnPlane : NULL;
    if (plane) {
        plane->Teleport(CVector((float)step.args[0], (float)step.args[1], (float)step.args[2]), false);
        plane->SetHeading(DEGTORAD(step.args[3]));
    } else {
        CStreaming::RequestModel(MODEL_DODO, STRFLAG_DONTDELETE);
        CStreaming::LoadAllRequestedModels(false);
        if (!CStreaming::HasModelLoaded(MODEL_DODO)) {
            PortDiagEvent("test input: burn failed", "model not loaded");
            return;
        }

        plane = new CPlane(MODEL_DODO, MISSION_VEHICLE);
        plane->SetPosition(CVector((float)step.args[0], (float)step.args[1], (float)step.args[2]));
        plane->SetHeading(DEGTORAD(step.args[3]));
        CWorld::Add(plane);

        ped->GetPedIntelligence()->FlushImmediately(false);
        CTaskSimpleCarSetPedInAsDriver task(plane, NULL);
        task.SetIsWarpingPedIntoCar();
        task.ProcessPed(ped);
    }
    plane->m_nHealth = VEHICLE_HEALTH_ON_FIRE - 1.0f;
    plane->SetMoveSpeed(plane->GetMatrix().GetForward() * (step.args[4] / 50.0f));
    plane->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    TheCamera.RestoreWithJumpCut();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();

    testBurnPlane = plane;
    testBurnZ = (float)step.args[2];
    testBurnHeading = DEGTORAD(step.args[3]);
    testBurnSpeed = step.args[4] / 50.0f;
    char detail[96];
    snprintf(detail, sizeof(detail), "%d %d %d %d %d", step.args[0], step.args[1], step.args[2], step.args[3],
             step.args[4]);
    PortDiagEvent("test input: burn", detail);
}

// Keep the test aircraft in level flight and burning each frame.
void TestInputBurnMove()
{
    if (!CPools::GetVehiclePool().IsValidPtr(testBurnPlane)) {
        testBurnPlane = NULL;
        PortDiagEvent("test input: burn ended");
        return;
    }
    CVector position = testBurnPlane->GetPosition();
    testBurnPlane->SetPosition(position.x, position.y, testBurnZ);
    testBurnPlane->SetOrientation(0.0f, 0.0f, testBurnHeading);
    testBurnPlane->SetMoveSpeed(testBurnPlane->GetMatrix().GetForward() * testBurnSpeed);
    testBurnPlane->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    testBurnPlane->m_BlowUpTimer = 3000.0f;
    testBurnPlane->m_nHealth = VEHICLE_HEALTH_ON_FIRE - 1.0f;
}

void TestInputClearPedVehicleFlags(CPlayerPed *ped)
{
    if (!ped)
        return;
    ped->m_nPhysicalFlags.bNotDamagedByBullets = false;
    ped->m_nPhysicalFlags.bNotDamagedByFlames = false;
    ped->m_nPhysicalFlags.bIgnoresExplosions = false;
}

// Keep the tank and its player driver immune to gunfire, fire, and explosions.
void TestInputSetRhinoInvulnerable(CAutomobile *car, CPlayerPed *ped)
{
    if (car) {
        car->m_nPhysicalFlags.bNotDamagedByBullets = true;
        car->m_nPhysicalFlags.bNotDamagedByFlames = true;
        car->m_nPhysicalFlags.bIgnoresExplosions = true;
        car->SetCarDoorLocks(CARLOCK_LOCKED_PLAYER_INSIDE);
    }
    if (ped) {
        ped->m_nPhysicalFlags.bNotDamagedByBullets = true;
        ped->m_nPhysicalFlags.bNotDamagedByFlames = true;
        ped->m_nPhysicalFlags.bIgnoresExplosions = true;
        ped->m_nHealth = ped->m_nMaxHealth;
    }
}

void TestInputEjectPed(CPlayerPed *ped)
{
    if (!ped || !ped->m_nPedFlags.bInVehicle || !ped->m_pMyVehicle)
        return;
    ped->GetPedIntelligence()->FlushImmediately(false);
    CTaskSimpleCarSetPedOut taskOut(ped->m_pMyVehicle, 0, true);
    taskOut.SetIsWarpingPedOutOfCar();
    taskOut.ProcessPed(ped);
}

// Create or reposition the test car or tank and apply target health.
void TestInputDamageCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testDamage;
    testDamage = NULL;
    const char *name = testDamageModel == MODEL_RHINO ? "tank" : "damage";
    char tag[32];
    if (!ped) {
        snprintf(tag, sizeof(tag), "test input: %s failed", name);
        PortDiagEvent(tag, "no player");
        return;
    }
    float x = (float)step.args[0], y = (float)step.args[1];
    CAutomobile *car = CPools::GetVehiclePool().IsValidPtr(testDamageCar) &&
                               testDamageCar->GetModelIndex() == testDamageModel
                           ? testDamageCar
                           : NULL;
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(x, y, 1000.0f, &ground, NULL);
    // Load local collision synchronously when teleporting across the map without a scene reload.
    if (!ground && car) {
        CStreaming::LoadSceneCollision(CVector(x, y, 0.0f));
        z = CWorld::FindGroundZFor3DCoord(x, y, 1000.0f, &ground, NULL);
    }
    if (!ground) {
        testDamageCar = NULL;
        snprintf(tag, sizeof(tag), "test input: %s failed", name);
        PortDiagEvent(tag, "ground not found");
        return;
    }

    z += car ? car->GetDistanceFromCentreOfMassToBaseOfModel() : 0.0f;
    if (car) {
        car->Teleport(CVector(x, y, z), false);
        car->SetHeading(DEGTORAD(step.args[2]));
        if (!ped->m_nPedFlags.bInVehicle || ped->m_pMyVehicle != car) {
            TestInputEjectPed(ped);
            ped->GetPedIntelligence()->FlushImmediately(false);
            CTaskSimpleCarSetPedInAsDriver task(car, NULL);
            task.SetIsWarpingPedIntoCar();
            task.ProcessPed(ped);
        }
    } else {
        CStreaming::RequestModel(testDamageModel, STRFLAG_DONTDELETE);
        CStreaming::LoadAllRequestedModels(false);
        if (!CStreaming::HasModelLoaded(testDamageModel)) {
            snprintf(tag, sizeof(tag), "test input: %s failed", name);
            PortDiagEvent(tag, "model not loaded");
            return;
        }

        car = new CAutomobile(testDamageModel, MISSION_VEHICLE, true);
        z += car->GetDistanceFromCentreOfMassToBaseOfModel();
        car->SetPosition(CVector(x, y, z));
        car->SetHeading(DEGTORAD(step.args[2]));
        CWorld::Add(car);

        TestInputEjectPed(ped);
        ped->GetPedIntelligence()->FlushImmediately(false);
        CTaskSimpleCarSetPedInAsDriver task(car, NULL);
        task.SetIsWarpingPedIntoCar();
        task.ProcessPed(ped);
    }
    car->m_nHealth = (float)step.args[4];
    if (testDamageModel == MODEL_RHINO)
        TestInputSetRhinoInvulnerable(car, ped);
    else
        TestInputClearPedVehicleFlags(ped);
    CVector move = car->GetMatrix().GetForward() * (step.args[3] / 50.0f);
    move.z = car->m_vecMoveSpeed.z;
    car->SetMoveSpeed(move);
    car->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    TheCamera.RestoreWithJumpCut();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();

    testDamageCar = car;
    testDamageHeading = DEGTORAD(step.args[2]);
    testDamageSpeed = step.args[3] / 50.0f;
    testDamageHealth = (float)step.args[4];
    char detail[96];
    snprintf(tag, sizeof(tag), "test input: %s", name);
    if (testDamageModel == MODEL_RHINO)
        snprintf(detail, sizeof(detail), "%d %d %d %d", step.args[0], step.args[1], step.args[2], step.args[3]);
    else
        snprintf(detail, sizeof(detail), "%d %d %d %d %d", step.args[0], step.args[1], step.args[2], step.args[3],
                 step.args[4]);
    PortDiagEvent(tag, detail);
}

// Load collision and scene only when creating a fresh test vehicle.
void TestInputDamageStart(const Port3dsScriptStep &step)
{
    int desiredModel = step.command == PORT3DS_SCRIPT_TANK ? MODEL_RHINO : MODEL_ADMIRAL;
    const char *name = desiredModel == MODEL_RHINO ? "tank" : "damage";
    if (testBurn || CPools::GetVehiclePool().IsValidPtr(testBurnPlane)) {
        char tag[32];
        snprintf(tag, sizeof(tag), "test input: %s failed", name);
        PortDiagEvent(tag, "burn aircraft active");
        return;
    }
    if (testBikeStep || CPools::GetVehiclePool().IsValidPtr(testBike)) {
        char tag[32];
        snprintf(tag, sizeof(tag), "test input: %s failed", name);
        PortDiagEvent(tag, "bike active");
        return;
    }
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    testDamageModel = desiredModel;
    testDamage = &step;
    if (CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        if (testDamageCar->GetModelIndex() == desiredModel) {
            TestInputDamageCreate(FindPlayerPed());
            return;
        }
        // Remove an active test vehicle of a different model before loading the new one.
        CPlayerPed *ped = FindPlayerPed();
        if (ped && ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle == testDamageCar)
            TestInputEjectPed(ped);
        CWorld::Remove(testDamageCar);
        delete testDamageCar;
        testDamageCar = NULL;
    }
    CPlayerPed *ped = FindPlayerPed();
    TestInputEjectPed(ped);
    if (desiredModel != MODEL_RHINO)
        TestInputClearPedVehicleFlags(ped);
    CVector position((float)step.args[0], (float)step.args[1], 0.0f);
    CTimer::Stop();
    CStreaming::LoadSceneCollision(position);
    // Teleport the player onto resolved ground so collision stays loaded.
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(position.x, position.y, 1000.0f, &ground, NULL);
    if (ground && ped) {
        position.z = z;
        ped->Teleport(CVector(position.x, position.y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    }
    CStreaming::LoadScene(position);
    CTimer::Update();
    testInteriorSettling = false;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// Maintain the test vehicle heading, speed, health, and tank protections on each frame.
void TestInputDamageMove()
{
    if (!CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        testDamageCar = NULL;
        PortDiagEvent(testDamageModel == MODEL_RHINO ? "test input: tank ended" : "test input: damage ended");
        return;
    }
    testDamageCar->SetOrientation(0.0f, 0.0f, testDamageHeading);
    CVector move = testDamageCar->GetMatrix().GetForward() * testDamageSpeed;
    move.z = testDamageCar->m_vecMoveSpeed.z;
    testDamageCar->SetMoveSpeed(move);
    testDamageCar->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    testDamageCar->m_nHealth = testDamageHealth;
    if (testDamageHealth < VEHICLE_HEALTH_ON_FIRE)
        testDamageCar->m_BlowUpTimer = 3000.0f;
    if (testDamageModel == MODEL_RHINO) {
        CPlayerPed *ped = FindPlayerPed();
        CPlayerPed *inTank = (ped && ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle == testDamageCar) ? ped : NULL;
        TestInputSetRhinoInvulnerable(testDamageCar, inTank);
    }
}

void TestInputClearWantedBackoff(CWanted *wanted)
{
    if (wanted) {
        wanted->m_PoliceBackOff = 0;
        wanted->m_PoliceBackOffGarage = 0;
        wanted->m_EverybodyBackOff = 0;
    }
    if (CCheat::IsCheatActive(CCheat::NOTWANTED_CHEAT))
        CCheat::NotWantedCheat();
}

// Keep required random police heli slots filled by scripted helis to prevent extra spawns.
void TestInputSyncHelis()
{
    CPlayerPed *ped = FindPlayerPed();
    if (!ped || !ped->GetPlayerWanted())
        return;
    int req = ped->GetPlayerWanted()->NumOfHelisRequired();
    if (req <= 0)
        return;
    if (req > NUM_RANDOM_HELIS)
        req = NUM_RANDOM_HELIS;
    for (int slot = 0; slot < req; slot++) {
        if (CHeli::pHelis[slot])
            continue;
        for (int i = 0; i < TEST_MAX_HELIS; i++) {
            CHeli *heli = testHelis[i];
            if (!heli || heli->m_nPhysicalFlags.bRenderScorched || heli->m_nVehicleFlags.bIsDrowning ||
                heli->AutoPilot.Mission == CAutoPilot::MISSION_HELI_FLY_AWAY_FROM_PLAYER)
                continue;
            bool slotted = false;
            for (int k = 0; k < NUM_RANDOM_HELIS; k++) {
                if (CHeli::pHelis[k] == heli) {
                    slotted = true;
                    break;
                }
            }
            if (slotted)
                continue;
            CHeli::pHelis[slot] = heli;
            REGREF(CHeli::pHelis[slot], (CEntity **)&CHeli::pHelis[slot]);
            break;
        }
    }
}

void TestInputWanted(CPlayerPed *ped, int level)
{
    char detail[48];
    if (level > 0) {
        testWantedLevel = level;
        CWanted::SetMaximumWantedLevel(WANTED_LEVEL6);
        CHeli::SwitchPoliceHelis(true);
        TestInputClearWantedBackoff(ped->GetPlayerWanted());
        ped->CheatWantedLevel(level);
        TestInputSyncHelis();
    } else {
        testWantedLevel = 0;
        ped->CheatWantedLevel(0);
    }
    snprintf(detail, sizeof(detail), "level=%d active=%d", level, (int)ped->GetWantedLevel());
    PortDiagEvent("test input: wanted", detail);
}

void ClearHeliSlots(CHeli **slots, int count)
{
    for (int i = 0; i < count; i++) {
        CHeli *heli = slots[i];
        slots[i] = NULL;
        if (heli && CPools::GetVehiclePool().IsValidPtr(heli)) {
            heli->CleanUpOldReference((CEntity **)&slots[i]);
            CWorld::Remove(heli);
            delete heli;
        }
    }
}

void TestInputClearHelis()
{
    ClearHeliSlots(CHeli::pHelis, NUM_RANDOM_HELIS);
    ClearHeliSlots(testHelis, TEST_MAX_HELIS);
}

void TestInputHelis(CPlayerPed *ped, int count)
{
    TestInputClearHelis();
    CHeli::SwitchPoliceHelis(true);
    CStreaming::RequestModel(MODEL_POLMAV, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(false);
    if (!CStreaming::HasModelLoaded(MODEL_POLMAV)) {
        PortDiagEvent("test input: helis failed", "model not loaded");
        return;
    }

    int spawned = 0;
    const float HELI_RING_DIST = 150.0f;
    const CVector origin = ped->GetPosition();
    for (int i = 0; i < count && i < TEST_MAX_HELIS; i++) {
        if (CPools::GetVehiclePool().GetNoOfFreeSpaces() <= 0)
            break;
        CHeli *heli = CHeli::GenerateHeli(ped, false);
        if (!heli)
            break;
        if (count > 1) {
            float angle = (float)i * (TWOPI / (float)count) + 0.4f;
            float dx = HELI_RING_DIST * cosf(angle);
            float dy = HELI_RING_DIST * sinf(angle);
            if (origin.x + dx < -3000.0f || origin.x + dx > 3000.0f ||
                origin.y + dy < -3000.0f || origin.y + dy > 3000.0f) {
                angle += PI;
                dx = -dx;
                dy = -dy;
            }
            CVector coors(origin.x + dx, origin.y + dy, origin.z + HELI_GENERATE_HEIGHT + (float)i * 6.0f);
            coors.z = CMaths::Max(coors.z, CWorld::FindGroundZForCoord(coors.x, coors.y) + HELI_GENERATE_GROUND_CLEARANCE);
            heli->Teleport(coors, false);
            heli->SetMatrixForOrientation(angle + PI);
            heli->UpdateRwMatrix();
        }
        testHelis[spawned] = heli;
        REGREF(heli, (CEntity **)&testHelis[spawned]);
        spawned++;
    }
    TestInputSyncHelis();
    char detail[48];
    snprintf(detail, sizeof(detail), "requested=%d spawned=%d", count, spawned);
    PortDiagEvent("test input: helis", detail);
}

void TestInputSnapReport(const Port3dsScriptStep &step);
void TestInputSnapLine(const Port3dsScriptStep &step);
void TestInputSnapCounters(const Port3dsScriptStep &step);

// Return the wheel-contact ride height above ground for a scripted vehicle.
float TestInputVehicleRideHeight(CVehicle *vehicle)
{
    float height = vehicle->GetHeightAboveRoad();
    if (height <= 0.0f)
        height = vehicle->GetDistanceFromCentreOfMassToBaseOfModel();
    return height > 0.0f ? height : 0.55f;
}

// Keep a scripted motorcycle and rider invulnerable and prevent high-speed knock-offs.
void TestInputProtectBike(CVehicle *vehicle, CPlayerPed *ped)
{
    if (vehicle) {
        vehicle->m_nPhysicalFlags.bNotDamagedByCollisions = true;
        vehicle->m_nPhysicalFlags.bNotDamagedByBullets = true;
        vehicle->m_nPhysicalFlags.bNotDamagedByFlames = true;
        vehicle->m_nPhysicalFlags.bIgnoresExplosions = true;
        vehicle->m_nVehicleFlags.bTyresDontBurst = true;
        vehicle->m_nPhysicalFlags.bIsInWater = false;
        vehicle->m_nVehicleFlags.bIsDrowning = false;
        vehicle->m_nHealth = 1000.0f;
        if (vehicle->GetVehicleType() == VEHICLE_TYPE_BIKE) {
            CBike *bike = (CBike *)vehicle;
            bike->m_nBikeFlags.bWaterTight = true;
            bike->m_nBikeFlags.bOnSideStand = false;
            bike->m_BlowUpTimer = 0.0f;
        }
    }
    if (ped) {
        ped->m_nPedFlags.CantBeKnockedOffBike = KNOCKOFFBIKE_NEVER;
        ped->m_nPhysicalFlags.bNotDamagedByCollisions = true;
        ped->m_nPhysicalFlags.bNotDamagedByBullets = true;
        ped->m_nPhysicalFlags.bNotDamagedByFlames = true;
        ped->m_nPhysicalFlags.bIgnoresExplosions = true;
        ped->m_nHealth = ped->m_nMaxHealth;
    }
}

// Place a vehicle upright at the target pose with forward velocity and rear camera.
void TestInputPoseVehicle(CVehicle *vehicle, CPlayerPed *ped, float x, float y, float z, float headingDeg,
                          float speedMps)
{
    float heading = DEGTORAD(headingDeg);
    vehicle->Teleport(CVector(x, y, z), false);
    vehicle->SetOrientation(0.0f, 0.0f, heading);
    vehicle->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    TestInputProtectBike(vehicle, ped);
    if (vehicle->GetVehicleType() == VEHICLE_TYPE_BIKE) {
        CBike *bike = (CBike *)vehicle;
        bike->RideAnimData.m_fLeanAngle = 0.0f;
        bike->RideAnimData.m_fDesiredLeanAngle = 0.0f;
        bike->m_bLeanMatrix = false;
        bike->m_LeanMatrix = bike->GetMatrix();
    }
    if (speedMps > 0.0f) {
        float speed = speedMps / 50.0f;
        vehicle->SetMoveSpeed(-sinf(heading) * speed, cosf(heading) * speed, 0.0f);
    } else {
        vehicle->SetMoveSpeed(0.0f, 0.0f, 0.0f);
    }
    vehicle->UpdateRwMatrix();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
}

// Load scene collision and streaming data before spawning a scripted NRG-500.
void TestInputBikeStart(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    if (testBurn || CPools::GetVehiclePool().IsValidPtr(testBurnPlane)) {
        PortDiagEvent("test input: bike failed", "burn aircraft active");
        return;
    }
    if (testDamage || CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        PortDiagEvent("test input: bike failed", "damage car active");
        return;
    }
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    if (CPools::GetVehiclePool().IsValidPtr(testBike)) {
        if (ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle == testBike)
            TestInputEjectPed(ped);
        CWorld::Remove(testBike);
        delete testBike;
        testBike = NULL;
    }
    TestInputEjectPed(ped);
    float x = (float)step.args[0], y = (float)step.args[1];
    float zHint = step.args[4] ? (float)step.args[3] : 0.0f;
    PortRenderNotifyWarp();
    CTimer::Stop();
    bool leftInterior = CGame::currArea != AREA_MAIN_MAP;
    if (leftInterior) {
        CGame::currArea = AREA_MAIN_MAP;
        CStreaming::RemoveBuildingsNotInArea(AREA_MAIN_MAP);
        ped->SetAreaCode(AREA_MAIN_MAP);
        ped->m_pLastEntryExit = NULL;
        CTimeCycle::StopExtraColour(false);
        CEntryExitManager::ms_entryExitStackPosn = 0;
        CPopulation::NumberOfPedsInUseInterior = 0;
    }
    CStreaming::LoadSceneCollision(CVector(x, y, zHint));
    bool ground = false;
    float from = step.args[4] ? (float)step.args[3] + 2.0f : 1000.0f;
    float z = CWorld::FindGroundZFor3DCoord(x, y, from, &ground, NULL);
    if (!ground || (step.args[4] && fabsf(z - (float)step.args[3]) > 2.5f))
        z = step.args[4] ? (float)step.args[3] : 20.0f;
    ped->Teleport(CVector(x, y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    TestInputLook(ped, (float)step.args[2]);
    CStreaming::LoadScene(CVector(x, y, z));
    if (leftInterior)
        CAudioZones::Update(true, CVector(x, y, z));
    CTimer::Update();
    testBikeStep = &step;
    testInteriorSettling = false;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// Spawn the NRG-500 on resolved ground and seat the player as driver.
void TestInputBikeCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testBikeStep;
    testBikeStep = NULL;
    if (!ped) {
        PortDiagEvent("test input: bike failed", "no player");
        return;
    }
    CStreaming::RequestModel(MODEL_NRG500, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(false);
    if (!CStreaming::HasModelLoaded(MODEL_NRG500)) {
        PortDiagEvent("test input: bike failed", "model not loaded");
        return;
    }
    float x = (float)step.args[0], y = (float)step.args[1];
    bool ground = false;
    float from = step.args[4] ? (float)step.args[3] + 2.0f : 1000.0f;
    float z = CWorld::FindGroundZFor3DCoord(x, y, from, &ground, NULL);
    if (!ground || (step.args[4] && fabsf(z - (float)step.args[3]) > 2.5f))
        z = step.args[4] ? (float)step.args[3] : 20.0f;
    CBike *bike = new CBike(MODEL_NRG500, MISSION_VEHICLE);
    if (!bike) {
        PortDiagEvent("test input: bike failed", "pool full");
        return;
    }
    float rideHeight = TestInputVehicleRideHeight(bike);
    bike->SetPosition(CVector(x, y, z + rideHeight));
    bike->SetOrientation(0.0f, 0.0f, DEGTORAD(step.args[2]));
    bike->SetMoveSpeed(0.0f, 0.0f, 0.0f);
    bike->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    CWorld::Add(bike);

    TestInputEjectPed(ped);
    ped->GetPedIntelligence()->FlushImmediately(false);
    CTaskSimpleCarSetPedInAsDriver task(bike, NULL);
    task.SetIsWarpingPedIntoCar();
    task.ProcessPed(ped);

    TestInputProtectBike(bike, ped);
    bike->RideAnimData.m_fLeanAngle = 0.0f;
    bike->RideAnimData.m_fDesiredLeanAngle = 0.0f;
    bike->m_bLeanMatrix = false;
    bike->m_LeanMatrix = bike->GetMatrix();
    bike->UpdateRwMatrix();
    TheCamera.RestoreWithJumpCut();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();

    testBike = bike;
    testSweepGround = z;
    char detail[96];
    snprintf(detail, sizeof(detail), "%.0f,%.0f,%.1f head=%d ground=%d model=%d", x, y, z, step.args[2],
             ground ? 1 : 0, (int)MODEL_NRG500);
    PortDiagEvent("test input: bike", detail);
}

// Start a linear position sweep from the player or vehicle location.
void TestInputSweepStart(CPlayerPed *ped, int index)
{
    char detail[128];
    const Port3dsScriptStep &step = testInput.steps[index];
    CVehicle *vehicle = FindPlayerVehicle();
    // Traffic neither hurts nor stops it
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    ped->m_nPhysicalFlags.bNotDamagedByCollisions = true;
    if (vehicle)
        TestInputProtectBike(vehicle, ped);
    testSweepStep = index;
    testSweepVehicle = vehicle != NULL;
    if (vehicle) {
        testSweepStartX = vehicle->GetPosition().x;
        testSweepStartY = vehicle->GetPosition().y;
        testSweepZ = vehicle->GetPosition().z - TestInputVehicleRideHeight(vehicle);
    } else {
        testSweepStartX = ped->GetPosition().x;
        testSweepStartY = ped->GetPosition().y;
        testSweepZ = ped->GetPosition().z - ped->GetDistanceFromCentreOfMassToBaseOfModel();
    }
    // After a sweep, from its point, not the drift
    const Port3dsScriptStep &before = testInput.steps[index > 0 ? index - 1 : 0];
    if (index > 0 && before.command == PORT3DS_SCRIPT_SWEEP) {
        testSweepStartX = (float)before.args[0];
        testSweepStartY = (float)before.args[1];
        testSweepStartZ = before.args[4] ? (float)before.args[3] : testSweepGround;
        testSweepZ = testSweepGround;
    } else {
        testSweepStartZ = testSweepZ;
    }
    testSweepTravelled = 0.0f;
    testSweepMisses = 0;
    testSweepSnapHold = false;
    if (step.args[4])
        snprintf(detail, sizeof(detail), "from %.1f,%.1f,%.1f to %d,%d,%d speed=%d veh=%d", testSweepStartX,
                 testSweepStartY, testSweepStartZ, step.args[0], step.args[1], step.args[3], step.args[2],
                 vehicle ? (int)vehicle->GetModelIndex() : -1);
    else
        snprintf(detail, sizeof(detail), "from %.1f,%.1f,%.1f to %d,%d speed=%d veh=%d", testSweepStartX,
                 testSweepStartY, testSweepZ, step.args[0], step.args[1], step.args[2],
                 vehicle ? (int)vehicle->GetModelIndex() : -1);
    PortDiagEvent("test input: sweep", detail);
}

// Collect vertical hits across buildings while skipping hits starting inside volumes.
static int TestInputSweepCollectHits(float x, float y, float topZ, float bottomZ, float *hits, int maxHits)
{
    int count = 0;
    CWorld::AdvanceCurrentScanCode();
    int32 sectorX = SECTOR_FROM_COORD(x);
    int32 sectorY = SECTOR_FROM_COORD(y);
    const CColLine worldLine(CVector(x, y, topZ), CVector(x, y, bottomZ));
    CPtrNode *pNode = CWorld::GetSector(sectorX, sectorY).GetOverlapBuildingPtrList().GetHeadPtr();
    while (pNode && count < maxHits) {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();
        if (!pEntity || pEntity->GetScanCode() == CWorld::GetCurrentScanCode() || !pEntity->GetUsesCollision() ||
            pEntity == CWorld::pIgnoreEntity)
            continue;
        pEntity->SetScanCode(CWorld::GetCurrentScanCode());
        CColModel &colModel = pEntity->GetColModel();
        CCollisionData *pColData = colModel.GetCollisionData();
        if (!pColData)
            continue;
        CMatrix localMat;
        const CMatrix *pMat;
        if (pEntity->HasFullTransform()) {
            pMat = &((const CEntity *)pEntity)->GetMatrix();
        } else {
            pEntity->m_transform.UpdateMatrix(&localMat);
            pMat = &localMat;
        }
        const CMatrix &mat = *pMat;
        CColLine tempLine;
        float dx = worldLine.m_vecStart.x - mat.tx;
        float dy = worldLine.m_vecStart.y - mat.ty;
        float dz = worldLine.m_vecStart.z - mat.tz;
        tempLine.m_vecStart.x = dx * mat.xx + dy * mat.yx + dz * mat.zx;
        tempLine.m_vecStart.y = dx * mat.xy + dy * mat.yy + dz * mat.zy;
        tempLine.m_vecStart.z = dx * mat.xz + dy * mat.yz + dz * mat.zz;
        dx = worldLine.m_vecEnd.x - mat.tx;
        dy = worldLine.m_vecEnd.y - mat.ty;
        dz = worldLine.m_vecEnd.z - mat.tz;
        tempLine.m_vecEnd.x = dx * mat.xx + dy * mat.yx + dz * mat.zx;
        tempLine.m_vecEnd.y = dx * mat.xy + dy * mat.yy + dz * mat.zy;
        tempLine.m_vecEnd.z = dx * mat.xz + dy * mat.yz + dz * mat.zz;
        if (!CCollision::TestLineBox(tempLine, colModel.GetBoundBox()))
            continue;

        CColPoint colPoint;
        // Skip interior sphere or box hits that would otherwise hide ground below.
        for (int32 i = 0; i < pColData->m_nNoOfSpheres && count < maxHits; i++) {
            float ratio = 1.0f;
            if (CCollision::ProcessLineSphere(tempLine, pColData->m_pSphereArray[i], colPoint, ratio) &&
                ratio > 1e-4f) {
                hits[count++] = (mat * colPoint.GetPosition()).z;
            }
        }
        for (int32 i = 0; i < pColData->m_nNoOfBoxes && count < maxHits; i++) {
            float ratio = 1.0f;
            if (CCollision::ProcessLineBox(tempLine, pColData->m_pBoxArray[i], colPoint, ratio) && ratio > 1e-4f) {
                hits[count++] = (mat * colPoint.GetPosition()).z;
            }
        }
        if (pColData->m_nNoOfTriangles > 0) {
            CCollision::CalculateTrianglePlanes(pColData);
            for (int32 i = 0; i < pColData->m_nNoOfTriangles && count < maxHits; i++) {
                float ratio = 1.0f;
                if (CCollision::ProcessLineTriangle(tempLine, pColData->m_pTriCompressedVectorArray,
                                                    pColData->m_pTriangleArray[i], pColData->m_pTrianglePlaneArray[i],
                                                    colPoint, ratio, NULL)) {
                    hits[count++] = (mat * colPoint.GetPosition()).z;
                }
            }
        }
    }
    return count;
}

// Advance one frame of a linear player or vehicle sweep.
// - Guided sweeps constrain ground probing within 2.5 metres of interpolated height.
// - Apply velocity so streaming responds to forward motion along the route.
// - Face the sweep direction and keep the camera behind.
void TestInputSweepMove(CPlayerPed *ped)
{
    const float CLIMB = 3.0f;
    const float GUIDED_PROBE = 2.5f;
    const int MAX_HITS = 64;
    char detail[128];
    CVehicle *vehicle = FindPlayerVehicle();
    // A deadline ended the step, or vehicle occupancy changed unexpectedly.
    if (testSweepStep != testInputStep || (testSweepVehicle != (vehicle != NULL))) {
        if (testSweepStep == testInputStep && testSweepVehicle && !vehicle)
            PortDiagEvent("test input: sweep", "lost vehicle");
        testSweepStep = -1;
        return;
    }
    const Port3dsScriptStep &step = testInput.steps[testSweepStep];
    // The speed as the streaming last saw it
    float seen = FindPlayerSpeed().Magnitude() * 50.0f;
    float stepDist = step.args[2] * CTimer::GetTimeStepInSeconds();
    testSweepTravelled += stepDist;
    float x, y, refZ, heading;
    bool done = Port3dsInputScriptSweep3D(step, testSweepStartX, testSweepStartY, testSweepStartZ,
                                          testSweepTravelled, &x, &y, &refZ, &heading);
    float hits[MAX_HITS];
    float z = 0.0f;
    if (step.args[4]) {
        int hitCount = TestInputSweepCollectHits(x, y, refZ + GUIDED_PROBE, refZ - GUIDED_PROBE, hits, MAX_HITS);
        if (Port3dsSweepSelectGuidedZ(hits, hitCount, refZ, GUIDED_PROBE, &z)) {
            testSweepZ = z;
        } else {
            testSweepZ = refZ;
            testSweepMisses++;
        }
    } else {
        int hitCount = TestInputSweepCollectHits(x, y, testSweepZ + CLIMB, WORLD_LINE_TEST_BOTTOM_Z, hits, MAX_HITS);
        if (Port3dsSweepSelectGroundZ(hits, hitCount, testSweepZ, stepDist, CLIMB, &z))
            testSweepZ = z;
        else
            testSweepMisses++;
    }
    // Moving on into another sweep keeps the speed
    // - not into a snap that waits for streaming
    bool next =
        testSweepStep + 1 < testInput.count && testInput.steps[testSweepStep + 1].command == PORT3DS_SCRIPT_SWEEP;
    bool waits = step.label[0] && strcmp(step.label, "-") != 0 && PortRepeatable();
    float moveSpeed = (!done || (next && !waits)) ? (float)step.args[2] : 0.0f;
    if (vehicle) {
        TestInputPoseVehicle(vehicle, ped, x, y, testSweepZ + TestInputVehicleRideHeight(vehicle), heading,
                             moveSpeed);
    } else {
        ped->Teleport(CVector(x, y, testSweepZ + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
        TestInputLook(ped, heading);
        if (moveSpeed > 0.0f) {
            float speed = moveSpeed / 50.0f;
            ped->SetMoveSpeed(-sinf(DEGTORAD(heading)) * speed, cosf(DEGTORAD(heading)) * speed, 0.0f);
        }
    }
    if (!done)
        return;
    testSweepArrived = true;
    testSweepStep = -1;
    testSweepGround = testSweepZ;
    // misses: frames with no ground found
    snprintf(detail, sizeof(detail), "at %.1f,%.1f,%.1f seen=%.1f m/s misses=%d", x, y, testSweepZ, seen,
             testSweepMisses);
    PortDiagEvent("test input: sweep", detail);
    if (!step.label[0])
        return;
    // A label snaps here, as a snap step does
    if (waits) {
        testSnap = &step;
        testSweepSnapHold = true;
        testSweepSnapX = x;
        testSweepSnapY = y;
        testSweepSnapHeading = heading;
        testInputHold = true;
        testInputHoldStart = TestInputNow();
        testInputQuietSince = 0;
    } else {
        TestInputSnapReport(step);
    }
}

// Emit both the snap diagnostic line and performance counters for a step.
void TestInputSnapReport(const Port3dsScriptStep &step)
{
    TestInputSnapLine(step);
    TestInputSnapCounters(step);
}

// Log the snap diagnostic line that marks a capture point.
void TestInputSnapLine(const Port3dsScriptStep &step)
{
    char detail[160];
    if (strcmp(step.label, "-") != 0) {
        size_t used = (size_t)snprintf(detail, sizeof(detail), "%s clock=%02d:%02d weather=%d/%d far=%.0f", step.label,
                                       CClock::GetGameClockHours(), CClock::GetGameClockMinutes(),
                                       CWeather::OldWeatherType, CWeather::NewWeatherType, CTimeCycle::GetFarClip());
        // want: clock/weather the script holds, - for none
        if (used < sizeof(detail)) {
            char clock[8] = "-";
            char weather[8] = "-";
            if (testClockHeld)
                snprintf(clock, sizeof(clock), "%02d:%02d", testClockHours, testClockMinutes);
            if (testWeatherHeld)
                snprintf(weather, sizeof(weather), "%d", testWeatherType);
            snprintf(detail + used, sizeof(detail) - used, " want=%s/%s", clock, weather);
        }
        PortDiagEvent("test input: snap", detail);
        if (testPostFxActive && testLastFilterValid) {
            char fxDetail[128];
            snprintf(fxDetail, sizeof(fxDetail), "label=%s col1=%u,%u,%u,%u col2=%u,%u,%u,%u", step.label,
                     (unsigned)testLastFilterCol1.red, (unsigned)testLastFilterCol1.green,
                     (unsigned)testLastFilterCol1.blue, (unsigned)testLastFilterCol1.alpha,
                     (unsigned)testLastFilterCol2.red, (unsigned)testLastFilterCol2.green,
                     (unsigned)testLastFilterCol2.blue, (unsigned)testLastFilterCol2.alpha);
            PortDiagEvent("test input: postfx", fxDetail);
        }
    }
}

// Record frame counters and linear heap memory for a labeled snap.
void TestInputSnapCounters(const Port3dsScriptStep &step)
{
    PortCountersSnap(step.label);
    // Snapshot linear heap usage only when the snap carries a label.
    if (strcmp(step.label, "-") != 0)
        PortRenderLinearSnap(step.label);
}

// Apply and log a GPU cost tuning step during script playback.
void TestInputGpuCost(const Port3dsScriptStep &step)
{
    char detail[48];
    int value = step.args[0];
    switch (step.command) {
    case PORT3DS_SCRIPT_DRAW_PASS:
        PortDrawPassSet(value, step.args[1] != 0);
        snprintf(detail, sizeof(detail), "draw %s %s", Port3dsScriptPassName(value), step.args[1] ? "on" : "off");
        break;
    case PORT3DS_SCRIPT_DRAW_DISTANCE:
        PortDrawDistanceSet(value / 1000.0f);
        snprintf(detail, sizeof(detail), "dist %d", value);
        break;
    case PORT3DS_SCRIPT_MODEL_DETAIL:
        PortModelDetailSet(value / 1000.0f);
        snprintf(detail, sizeof(detail), "mlod %d", value);
        break;
    case PORT3DS_SCRIPT_VIEW:
        PortRenderSetViewSide((unsigned)value);
        snprintf(detail, sizeof(detail), "view %d", value);
        break;
    case PORT3DS_SCRIPT_FILL:
        PortRenderSetFillScreens(value);
        snprintf(detail, sizeof(detail), "fill %d", value);
        break;
    case PORT3DS_SCRIPT_VERTEX_PATH:
        // Report vertex-fields refusal explicitly when packed vertices are already enabled.
        if (value == PORT_VPATH_FIELDS) {
            if (!PortRenderSetVertexPath(value, step.args[1])) {
                PortDiagEvent("test input", "vpath fields refused: pack on");
                return;
            }
            snprintf(detail, sizeof(detail), "vpath fields %d", step.args[1]);
            PortDiagEvent("test input", detail);
            return;
        }
        snprintf(detail, sizeof(detail), "vpath %s %d%s", Port3dsScriptVertexPathName(value), step.args[1],
                 PortRenderSetVertexPath(value, step.args[1]) ? "" : " refused");
        break;
    default:
        snprintf(detail, sizeof(detail), "vprog %d%s", value, PortRenderSetWorldVariant(value) ? "" : " refused");
        break;
    }
    PortDiagEvent("gpu cost", detail);
}

// Count occupied slots across the pedestrian and vehicle pools.
void TestInputTrafficCount(int *peds, int *vehicles)
{
    *peds = 0;
    *vehicles = 0;
    CPedPool &pedPool = CPools::GetPedPool();
    for (int i = 0; i < pedPool.GetSize(); i++)
        *peds += pedPool.GetSlot(i) != NULL;
    CVehiclePool &vehiclePool = CPools::GetVehiclePool();
    for (int i = 0; i < vehiclePool.GetSize(); i++)
        *vehicles += vehiclePool.GetSlot(i) != NULL;
}

// Toggle ambient traffic spawning and nearby world population.
// - Off: zero spawn multipliers and clear ambient cars and peds nearby.
// - On: restore default spawn multipliers for cars and peds.
void TestInputTraffic(CPlayerPed *ped, bool on)
{
    testTrafficOff = !on;
    CPopulation::PedDensityMultiplier = on ? 1.0f : 0.0f;
    CCarCtrl::CarDensityMultiplier = on ? 1.0f : 0.0f;
    char detail[80];
    if (on) {
        PortDiagEvent("gpu cost", "traffic on");
        return;
    }
    int peds, vehicles;
    TestInputTrafficCount(&peds, &vehicles);
    CVector position = ped->GetPosition();
    const float range = TRAFFIC_CLEAR_RANGE;
    CWorld::ClearCarsFromArea(position.x - range, position.y - range, position.z - range, position.x + range,
                              position.y + range, position.z + range);
    CWorld::ClearPedsFromArea(position.x - range, position.y - range, position.z - range, position.x + range,
                              position.y + range, position.z + range);
    int pedsLeft, vehiclesLeft;
    TestInputTrafficCount(&pedsLeft, &vehiclesLeft);
    snprintf(detail, sizeof(detail), "traffic off peds=%d>%d vehicles=%d>%d", peds, pedsLeft, vehicles, vehiclesLeft);
    PortDiagEvent("gpu cost", detail);
}

// Scale future pedestrian and vehicle spawn densities without clearing existing entities.
void TestInputDensity(int peds, int cars)
{
    testDensityPeds = peds;
    testDensityCars = cars;
    testDensityHeld = peds != 100 || cars != 100;
    CPopulation::PedDensityMultiplier = peds / 100.0f;
    CCarCtrl::CarDensityMultiplier = cars / 100.0f;
    char detail[48];
    snprintf(detail, sizeof(detail), "density %d %d", peds, cars);
    PortDiagEvent("test input", detail);
}

// Terminate active mission scripts and clear mission flags and HUD prompts.
void TestInputEndMission()
{
    for (CRunningScript *script = CTheScripts::pActiveScripts, *next; script; script = next) {
        next = script->pNext;
        if (script->ThisMustBeTheOnlyMissionRunning) {
            script->RemoveScriptFromList(&CTheScripts::pActiveScripts);
            script->AddScriptToList(&CTheScripts::pIdleScripts);
            script->ShutdownThisScript();
        }
    }
    CTheScripts::MissionCleanUp.Process();
    CTheScripts::bAlreadyRunningAMissionScript = FALSE;
    if (CTheScripts::OnAMissionFlag)
        *(Int32 *)&CTheScripts::ScriptSpace[CTheScripts::OnAMissionFlag] = 0;
    CMessages::ClearMessages(false);
    CHud::GetRidOfAllHudMessages(false);
    PortDiagEvent("test input: endmission", "ok");
}

// Enter an interior by entry-exit name and hold script time until arrival.
void TestInputEnex(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    if (FindPlayerVehicle())
        TestInputEjectPed(ped);
    if (FindPlayerVehicle()) {
        PortDiagEvent("test input: enex failed", "in vehicle");
        return;
    }
    if (CEntryExitManager::GetEnterState() != EE_DOING_NOTHING) {
        PortDiagEvent("test input: enex failed", "transition active");
        return;
    }
    if (!CEntryExitManager::mp_poolEntryExits) {
        PortDiagEvent("test input: enex failed", "pool uninitialized");
        return;
    }
    int32 idx = CEntryExitManager::GetEntryExitIndex(step.label, 0, EEFLAG_LINK_TO_PAIR);
    if (idx < 0) {
        PortDiagEvent("test input: enex failed", step.label);
        return;
    }
    CEntryExit *pEE = CEntryExitManager::GetEntryExit(idx);
    if (!pEE) {
        PortDiagEvent("test input: enex failed", step.label);
        return;
    }
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    CEntryExit *savedLink = pEE->pLink;
    CEntryExitManager::GotoEntryExit(pEE);
    testInputHold = true;
    testInteriorWait = true;
    testInteriorSeenBusy = false;
    testInteriorSettling = false;
    testInteriorStep = &step;
    testInteriorEnex = pEE;
    testInteriorSavedLink = savedLink;
    testInteriorTargetArea = pEE->areacode;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
    char detail[64];
    snprintf(detail, sizeof(detail), "%s area=%d", step.label, (int)pEE->areacode);
    PortDiagEvent("test input: enex", detail);
}

// Run pending script commands and release holds once streaming finishes.
void TestInputCommandUpdate()
{
    char detail[160];
    CPlayerPed *ped = FindPlayerPed();
    // Keep the pad active each frame so the idle camera never starts.
    CPad::GetPad(0)->LastTimeTouched = CTimer::GetTimeInMilliseconds();
    // Reassert script-pinned clock and weather so game ticks cannot drift them.
    if (testClockHeld &&
        (CClock::GetGameClockHours() != testClockHours || CClock::GetGameClockMinutes() != testClockMinutes))
        CClock::SetGameClock(testClockHours, testClockMinutes, 0);
    if (testWeatherHeld)
        CWeather::ForceWeatherNow(testWeatherType);
    // Reassert custom density multipliers because game scripts periodically reset them.
    if (testDensityHeld) {
        CPopulation::PedDensityMultiplier = testDensityPeds / 100.0f;
        CCarCtrl::CarDensityMultiplier = testDensityCars / 100.0f;
    }
    // Keep spawn densities at zero while traffic is disabled.
    if (testTrafficOff) {
        CPopulation::PedDensityMultiplier = 0.0f;
        CCarCtrl::CarDensityMultiplier = 0.0f;
    }
    // Maintain scripted wanted stars and keep random heli slots occupied by scripted helis.
    if (testWantedLevel > 0 && ped) {
        CWanted::SetMaximumWantedLevel(WANTED_LEVEL6);
        CWanted *wanted = ped->GetPlayerWanted();
        TestInputClearWantedBackoff(wanted);
        if (wanted && wanted->GetWantedLevel() < testWantedLevel)
            ped->SetWantedLevelNoDrop(testWantedLevel);
        TestInputSyncHelis();
    }
    if (testInputCommand >= 0 && testInput.steps[testInputCommand].command == PORT3DS_SCRIPT_FPS_LIMIT) {
        int fps = testInput.steps[testInputCommand].args[0];
        testInputCommand = -1;
        PortRenderSetFrameLimit(fps);
        RsGlobal.maxFPS = fps;
        snprintf(detail, sizeof(detail), "%d", fps);
        PortDiagEvent("test input: fpslimit", detail);
    }
    if (testInputCommand >= 0 && !ped) {
        const char *failedTag = NULL;
        switch (testInput.steps[testInputCommand].command) {
        case PORT3DS_SCRIPT_BURN:
            failedTag = "test input: burn failed";
            break;
        case PORT3DS_SCRIPT_DAMAGE:
            failedTag = "test input: damage failed";
            break;
        case PORT3DS_SCRIPT_TANK:
            failedTag = "test input: tank failed";
            break;
        case PORT3DS_SCRIPT_BIKE:
            failedTag = "test input: bike failed";
            break;
        case PORT3DS_SCRIPT_WANTED:
            failedTag = "test input: wanted failed";
            break;
        case PORT3DS_SCRIPT_HELIS:
            failedTag = "test input: helis failed";
            break;
        case PORT3DS_SCRIPT_ENEX:
            failedTag = "test input: enex failed";
            break;
        case PORT3DS_SCRIPT_END_MISSION:
            failedTag = "test input: endmission failed";
            break;
        }
        if (failedTag) {
            testInputCommand = -1;
            PortDiagEvent(failedTag, "no player");
        }
    }
    if (testInputCommand >= 0 && ped) {
        const Port3dsScriptStep &step = testInput.steps[testInputCommand];
        testInputCommand = -1;
        switch (step.command) {
        case PORT3DS_SCRIPT_WARP:
            TestInputWarp(ped, step);
            break;
        case PORT3DS_SCRIPT_BURN:
            TestInputBurnStart(step);
            break;
        case PORT3DS_SCRIPT_DAMAGE:
        case PORT3DS_SCRIPT_TANK:
            TestInputDamageStart(step);
            break;
        case PORT3DS_SCRIPT_BIKE:
            TestInputBikeStart(ped, step);
            break;
        case PORT3DS_SCRIPT_WANTED:
            TestInputWanted(ped, step.args[0]);
            break;
        case PORT3DS_SCRIPT_HELIS:
            TestInputHelis(ped, step.args[0]);
            break;
        case PORT3DS_SCRIPT_FX_CAP:
            PortFxFillSetCap(step.args[0]);
            snprintf(detail, sizeof(detail), "fxcap %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_FX_BUDGET:
            PortFxFillSetBudget(step.args[0]);
            snprintf(detail, sizeof(detail), "fxbudget %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_FX_METER:
            PortFxMeterSet(step.args[0] != 0);
            snprintf(detail, sizeof(detail), "fxmeter %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_FX_CLASS:
            PortFxClassSet((PortFxClass)step.args[0], step.args[1] != 0);
            snprintf(detail, sizeof(detail), "fxclass %s %d", PORT_FX_CLASS_NAMES[step.args[0]], step.args[1]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_LOOK:
            TestInputLook(ped, (float)step.args[0]);
            break;
        case PORT3DS_SCRIPT_SNAP:
            // Wait for streaming to settle on labeled snaps before freezing repeatable runs.
            if (PortRepeatable() && strcmp(step.label, "-") != 0) {
                testSnap = &step;
                testInputHold = true;
                testInputHoldStart = TestInputNow();
                testInputQuietSince = 0;
                break;
            }
            TestInputSnapReport(step);
            break;
        case PORT3DS_SCRIPT_NAME:
            snprintf(testInputName, sizeof(testInputName), "%s", step.label);
            PortDiagScreenTestName(testInputName, testInputStep == testInput.count - 1);
            break;
        case PORT3DS_SCRIPT_TIME:
            CClock::SetGameClock(step.args[0], step.args[1], 0);
            // Hold the requested clock time across future simulation frames.
            testClockHeld = true;
            testClockHours = step.args[0];
            testClockMinutes = step.args[1];
            break;
        case PORT3DS_SCRIPT_WEATHER:
            CWeather::ForceWeatherNow(step.args[0]);
            testWeatherHeld = true;
            testWeatherType = step.args[0];
            break;
        case PORT3DS_SCRIPT_VEHICLE_LOD:
            PortVehicleLodSet(step.args[0] / 1000.0f);
            DescribeScales();
            break;
        case PORT3DS_SCRIPT_VEHICLE_WHEELS:
            PortVehicleLodSetFarWheels(step.args[0] != 0);
            PortDiagEvent("vehicle far wheels", step.args[0] ? "drawn script" : "skipped script");
            break;
        case PORT3DS_SCRIPT_SWEEP:
            TestInputSweepStart(ped, (int)(&step - testInput.steps));
            break;
        case PORT3DS_SCRIPT_WHEEL_SETS:
            PortVehicleLodSetWheelSets(step.args[0] != 0);
            PortDiagEvent("vehicle wheel sets", step.args[0] ? "on script" : "off script");
            break;
        case PORT3DS_SCRIPT_COMMAND_PARTS:
            PortRenderSetCommandParts(step.args[0] != 0);
            PortDiagEvent("command parts", step.args[0] ? "on script" : "off script");
            break;
        case PORT3DS_SCRIPT_COMMAND_CHECKSUM:
            PortRenderSetCommandChecksum(step.args[0] != 0);
            snprintf(detail, sizeof(detail), "cmdsum %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_FAR_VERIFY:
            PortRenderSetFarVerify(step.args[0] != 0);
            snprintf(detail, sizeof(detail), "farverify %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_FAR_LIST:
            PortRenderSetFarList(step.args[0]);
            snprintf(detail, sizeof(detail), "farlist %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_PART_TAIL:
            PortRenderSetPartTail(step.args[0] != 0);
            PortDiagEvent("command parts", step.args[0] ? "tail on script" : "tail off script");
            break;
        case PORT3DS_SCRIPT_STREAM_ORDER:
            PortStreamSetReadOrder(step.args[0] != 0);
            PortDiagEvent("stream order", step.args[0] ? "read script" : "alternate script");
            break;
        case PORT3DS_SCRIPT_GRASS_REACH: {
            PortGrassSetReach((float)step.args[0], (float)step.args[1]);
            char reach[32];
            if (step.args[1])
                snprintf(reach, sizeof(reach), "%d-%d m script", step.args[0], step.args[1]);
            else
                snprintf(reach, sizeof(reach), "game script");
            PortDiagEvent("grass reach", reach);
            break;
        }
        case PORT3DS_SCRIPT_VIEW_ASPECT: {
            PortViewAspectSetMode(step.args[0]);
            char aspect[16];
            snprintf(aspect, sizeof(aspect), "aspect %d", step.args[0]);
            PortDiagEvent("test input", aspect);
            break;
        }
        case PORT3DS_SCRIPT_HUD_LAYOUT: {
            PortHudLayoutSetMode(step.args[0]);
            char layout[16];
            snprintf(layout, sizeof(layout), "layout %d", step.args[0]);
            PortDiagEvent("test input", layout);
            break;
        }
        case PORT3DS_SCRIPT_DRAW_PASS:
        case PORT3DS_SCRIPT_DRAW_DISTANCE:
        case PORT3DS_SCRIPT_MODEL_DETAIL:
        case PORT3DS_SCRIPT_VIEW:
        case PORT3DS_SCRIPT_FILL:
        case PORT3DS_SCRIPT_WORLD_PROGRAM:
        case PORT3DS_SCRIPT_VERTEX_PATH:
            TestInputGpuCost(step);
            break;
        case PORT3DS_SCRIPT_TRAFFIC:
            TestInputTraffic(ped, step.args[0] != 0);
            break;
        case PORT3DS_SCRIPT_DENSITY:
            TestInputDensity(step.args[0], step.args[1]);
            break;
        case PORT3DS_SCRIPT_FS_PROBE:
            PortFsProbe(step.args[0]);
            break;
        case PORT3DS_SCRIPT_LOCAL_LIGHT:
            TestInputLocalLightCreate(step);
            break;
        case PORT3DS_SCRIPT_LOCAL_CLEAR: {
            int cleared = TestInputLocalLightClear();
            snprintf(detail, sizeof(detail), "localclear=%d", cleared);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_IM2D_LINES: {
            testIm2DLines = step.args[0] != 0;
            snprintf(detail, sizeof(detail), "im2dlines %d", testIm2DLines ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_POST_FX: {
            TestInputPostFxApply(step.args[0]);
            snprintf(detail, sizeof(detail), "postfx %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_CAMERA_COPY: {
            PortRenderSetCameraCopy(step.args[0] != 0);
            testPostFxActive = true;
            snprintf(detail, sizeof(detail), "camcopy %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_VFX: {
            bool on = step.args[1] != 0;
            PortVfxSetById(step.args[0], on);
            const char *name = Port3dsScriptVfxName(step.args[0]);
            snprintf(detail, sizeof(detail), "vfx %s %d", name ? name : "?", on ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_TOP_2D: {
            PortVfxSetTop2DMode(step.args[0]);
            snprintf(detail, sizeof(detail), "top2d %d", PortVfxGetTop2DMode());
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_PAUSE: {
            // Drive pause menu open or close through the game's menu request flags.
            bool open = step.args[0] != 0;
            if (open != FrontEndMenuManager.m_field5c) {
                if (open)
                    FrontEndMenuManager.m_field33 = true;
                else
                    FrontEndMenuManager.m_field32 = true;
            }
            snprintf(detail, sizeof(detail), "pause %d%s", open ? 1 : 0,
                     open == FrontEndMenuManager.m_field5c ? " already" : "");
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_TEX_REFUSE: {
            uint32_t durationMs = (uint32_t)step.args[0];
            PortRenderRefuseEtcForMs(durationMs);
            snprintf(detail, sizeof(detail), "texrefuse %ums", (unsigned int)durationMs);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_TEX_REFUSE_WARP: {
            uint32_t durationMs = (uint32_t)step.args[0];
            PortRenderSetRefuseEtcAfterWarpMs(durationMs);
            snprintf(detail, sizeof(detail), "texrefuse_warp %ums", (unsigned int)durationMs);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_STEREO: {
            bool enabled = step.args[0] != 0;
            float slider = (float)step.args[1] * 0.01f;
            PortRenderSetStereoOverride(true, enabled, slider);
            snprintf(detail, sizeof(detail), "stereo %d %.2f", enabled ? 1 : 0, (double)slider);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_BOTTOM_SCREEN: {
            testBottomScreenOverride = step.args[0];
            PortBottomUiSetScreenMode(testBottomScreenOverride);
            snprintf(detail, sizeof(detail), "bottom %d", PortBottomUiGetScreenMode());
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_TOP_HUD: {
            testTopHudOverride = step.args[0];
            PortBottomUiSetTopHudMode(testTopHudOverride);
            snprintf(detail, sizeof(detail), "tophud %d", PortBottomUiGetTopHudMode());
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_VRAM_TEX: {
            bool enabled = step.args[0] != 0;
            PortRenderSetVramTexEnabled(enabled);
            snprintf(detail, sizeof(detail), "vramtex %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_VEH_BATCH: {
            bool enabled = step.args[0] != 0;
            PortVehiclePanelBatchSetEnabled(enabled);
            snprintf(detail, sizeof(detail), "vehbatch %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_ENEX:
            TestInputEnex(ped, step);
            break;
        case PORT3DS_SCRIPT_END_MISSION:
            TestInputEndMission();
            break;
        case PORT3DS_SCRIPT_OPAQUE_SORT: {
            bool enabled = step.args[0] != 0;
            PortRenderSetOpaqueSort(enabled);
            snprintf(detail, sizeof(detail), "opaque_sort %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_EARLY_DEPTH: {
            bool enabled = step.args[0] != 0;
            PortRenderSetEarlyDepth(enabled);
            snprintf(detail, sizeof(detail), "early_depth %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_QUIT:
            // Request shutdown through RsGlobal.quit just like a Home button exit.
            TestInputLocalLightClear();
            TestInputEnexReset();
            testIm2DLines = false;
            TestInputPostFxReset();
            PortRenderRefuseEtcForMs(0);
            PortRenderSetRefuseEtcAfterWarpMs(0);
            PortRenderSetStereoOverride(false, false, 0.0f);
            testBottomScreenOverride = -1;
            testTopHudOverride = -1;
            testDamageModel = MODEL_ADMIRAL;
            testBikeStep = NULL;
            testBike = NULL;
            testSweepVehicle = false;
            testWantedLevel = -1;
            for (int i = 0; i < TEST_MAX_HELIS; i++) {
                if (testHelis[i] && CPools::GetVehiclePool().IsValidPtr(testHelis[i]))
                    testHelis[i]->CleanUpOldReference((CEntity **)&testHelis[i]);
                testHelis[i] = NULL;
            }
            exitReason = "Script";
            PortDiagEvent("exit requested", exitReason);
            RsGlobal.quit = TRUE;
            break;
        }
    }
    if (testSweepStep >= 0 && !testInputHold && ped)
        TestInputSweepMove(ped);
    if (testBurnPlane)
        TestInputBurnMove();
    if (testDamageCar)
        TestInputDamageMove();
    if (!testInputHold) {
        testSweepSnapHold = false;
        return;
    }
    // Keep the arrived sweep pose against surrounding collision while streaming settles.
    if (testSweepSnapHold && testSnap && ped) {
        CVehicle *vehicle = FindPlayerVehicle();
        if (vehicle) {
            TestInputPoseVehicle(vehicle, ped, testSweepSnapX, testSweepSnapY,
                                 testSweepGround + TestInputVehicleRideHeight(vehicle), testSweepSnapHeading, 0.0f);
        } else {
            ped->Teleport(CVector(testSweepSnapX, testSweepSnapY,
                                  testSweepGround + ped->GetDistanceFromCentreOfMassToBaseOfModel()),
                          false);
            ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
            TestInputLook(ped, testSweepSnapHeading);
        }
    }
    u64 now = TestInputNow();
    // Hold the simulation frozen for a fixed number of snap frames.
    if (testSnapFreeze) {
        // Keep the random generator deterministic across every frozen snap frame.
        CGeneral::SetRandomSeed(PortRepeatableSeed(1));
        // Emit the snap log line once the frozen frames become visible.
        if (testSnapLine && SNAP_FREEZE_FRAMES - testSnapFreeze == SNAP_LINE_FRAMES) {
            TestInputSnapLine(*testSnapLine);
            testSnapLine = NULL;
        }
        if (--testSnapFreeze == 0) {
            CTimer::m_CodePause = false;
            testInputHold = false;
            // Reset the post-snap frame counter as simulation resumes.
            testSnapFrames = 0;
        }
        return;
    }
    // Advance the post-snap frame age while the simulation runs.
    if (testSnapFrames >= 0)
        testSnapFrames++;
    if (testInteriorWait) {
        if (CEntryExitManager::GetEnterState() != EE_DOING_NOTHING ||
            TheCamera.GetScreenFadeStatus() != CLEAR_SCREEN)
            testInteriorSeenBusy = true;
        bool arrived = testInteriorSeenBusy && CGame::currArea == testInteriorTargetArea &&
                       CEntryExitManager::GetEnterState() == EE_DOING_NOTHING &&
                       TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN;
        bool timedOut = now - testInputHoldStart >= WARP_TIMEOUT_MS;
        if (!arrived && !timedOut)
            return;
        testInteriorWait = false;
        testInteriorSeenBusy = false;
        if (testInteriorEnex)
            testInteriorEnex->pLink = testInteriorSavedLink;
        const Port3dsScriptStep *interiorStep = testInteriorStep;
        testInteriorStep = NULL;
        testInteriorEnex = NULL;
        testInteriorSavedLink = NULL;
        PortRenderNotifyWarp();
        if (arrived && interiorStep && interiorStep->args[4] && ped) {
            float x = (float)interiorStep->args[0];
            float y = (float)interiorStep->args[1];
            float z = (float)interiorStep->args[3];
            bool ground = false;
            float groundZ = CWorld::FindGroundZFor3DCoord(x, y, z + 2.0f, &ground, NULL);
            if (ground && fabsf(groundZ - z) <= 4.0f)
                z = groundZ;
            ped->Teleport(CVector(x, y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
            ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
            TestInputLook(ped, (float)interiorStep->args[2]);
        }
        if (!arrived) {
            testInputHold = false;
            snprintf(detail, sizeof(detail), "timed out after %llums area=%d state=%d",
                     (unsigned long long)(now - testInputHoldStart), (int)CGame::currArea,
                     (int)CEntryExitManager::GetEnterState());
            PortDiagEvent("test input: enex", detail);
            return;
        }
        testInteriorSettling = true;
        testInputHoldStart = now;
        testInputQuietSince = 0;
        return;
    }
    int requests = CStreaming::GetNumberModelsRequested();
    if (requests)
        testInputQuietSince = 0;
    else if (!testInputQuietSince)
        testInputQuietSince = now;
    bool loaded = testInputQuietSince && now - testInputQuietSince >= WARP_QUIET_MS;
    if (!loaded && now - testInputHoldStart < WARP_TIMEOUT_MS)
        return;
    // Capture counters when streaming settles, then freeze and log the line later.
    if (testSnap) {
        // Record counters at freeze entry and emit the snap line after settling.
        TestInputSnapCounters(*testSnap);
        testSnapLine = testSnap;
        testSnap = NULL;
        testSweepSnapHold = false;
        CTimer::m_CodePause = true;
        testSnapFreeze = SNAP_FREEZE_FRAMES;
        return;
    }
    testInputHold = false;
    if (testBurn) {
        TestInputBurnCreate(ped);
        return;
    }
    if (testDamage) {
        TestInputDamageCreate(ped);
        return;
    }
    if (testBikeStep) {
        TestInputBikeCreate(ped);
        return;
    }
    const char *holdTag = testInteriorSettling ? "test input: enex" : "test input: warp";
    testInteriorSettling = false;
    snprintf(detail, sizeof(detail), "%s after %llums requests=%d", loaded ? "loaded" : "timed out",
             (unsigned long long)(now - testInputHoldStart), requests);
    PortDiagEvent(holdTag, detail);
}

}  // namespace

// Return the frame count elapsed since the last frozen snap ended.
int PortTestSnapFrames()
{
    return testSnapFrames;
}

// Record the last applied color filter parameters for snap diagnostics.
void PortPostEffectsNoteFilter(RwRGBA col1, RwRGBA col2)
{
    testLastFilterCol1 = col1;
    testLastFilterCol2 = col2;
    testLastFilterValid = true;
}

// Draw the scripted Im2D line, polyline, and point test pattern.
void PortTestDrawIm2DLines()
{
    if (!testIm2DLines)
        return;
    // Real game Im2D line caller (Lines.cpp)
    CLines::ImmediateLine2D(120, 48, 280, 128, 255, 64, 64, 255, 255, 255, 64, 255);
    CLines::ImmediateLine2D(120, 88, 280, 88, 64, 255, 255, 255, 64, 255, 255, 255);
    CLines::ImmediateLine2D(200, 48, 200, 128, 64, 255, 64, 255, 64, 255, 64, 255);

    const float z = RwIm2DGetNearScreenZ();
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);

    // Indexed polyline border (RealTimeShadow.cpp pattern)
    RwIm2DVertex box[4];
    memset(box, 0, sizeof(box));
    static const float boxXY[4][2] = {{116.0f, 44.0f}, {284.0f, 44.0f}, {284.0f, 132.0f}, {116.0f, 132.0f}};
    for (int i = 0; i < 4; i++) {
        RwIm2DVertexSetScreenX(&box[i], boxXY[i][0]);
        RwIm2DVertexSetScreenY(&box[i], boxXY[i][1]);
        RwIm2DVertexSetScreenZ(&box[i], z);
        RwIm2DVertexSetRecipCameraZ(&box[i], 1.0f);
        RwIm2DVertexSetIntRGBA(&box[i], 255, 64, 255, 255);
    }
    RwImVertexIndex boxIndices[5] = {0, 1, 2, 3, 0};
    RwIm2DRenderIndexedPrimitive_BUGFIX(rwPRIMTYPEPOLYLINE, box, 4, boxIndices, 5);

    // Plain line list diagonal
    RwIm2DVertex diag[2];
    memset(diag, 0, sizeof(diag));
    RwIm2DVertexSetScreenX(&diag[0], 120.0f);
    RwIm2DVertexSetScreenY(&diag[0], 128.0f);
    RwIm2DVertexSetScreenZ(&diag[0], z);
    RwIm2DVertexSetRecipCameraZ(&diag[0], 1.0f);
    RwIm2DVertexSetIntRGBA(&diag[0], 255, 255, 0, 255);
    RwIm2DVertexSetScreenX(&diag[1], 280.0f);
    RwIm2DVertexSetScreenY(&diag[1], 48.0f);
    RwIm2DVertexSetScreenZ(&diag[1], z);
    RwIm2DVertexSetRecipCameraZ(&diag[1], 1.0f);
    RwIm2DVertexSetIntRGBA(&diag[1], 0, 192, 255, 255);
    RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPELINELIST, diag, 2);

    // Plain and indexed point lists
    RwIm2DVertex points[16];
    memset(points, 0, sizeof(points));
    for (int i = 0; i < 16; i++) {
        RwIm2DVertexSetScreenX(&points[i], 140.0f + (float)i * 8.0f);
        RwIm2DVertexSetScreenY(&points[i], 140.0f);
        RwIm2DVertexSetScreenZ(&points[i], z);
        RwIm2DVertexSetRecipCameraZ(&points[i], 1.0f);
        RwIm2DVertexSetIntRGBA(&points[i], 255, 255, 255, 255);
    }
    RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPEPOINTLIST, points, 16);

    RwIm2DVertex idxPoints[8];
    RwImVertexIndex pointIndices[8];
    memset(idxPoints, 0, sizeof(idxPoints));
    for (int i = 0; i < 8; i++) {
        RwIm2DVertexSetScreenX(&idxPoints[i], 144.0f + (float)i * 16.0f);
        RwIm2DVertexSetScreenY(&idxPoints[i], 146.0f);
        RwIm2DVertexSetScreenZ(&idxPoints[i], z);
        RwIm2DVertexSetRecipCameraZ(&idxPoints[i], 1.0f);
        RwIm2DVertexSetIntRGBA(&idxPoints[i], 64, 255, 255, 255);
        pointIndices[i] = (RwImVertexIndex)(7 - i);
    }
    RwIm2DRenderIndexedPrimitive_BUGFIX(rwPRIMTYPEPOINTLIST, idxPoints, 8, pointIndices, 8);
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
    if (joyButton != NO_JOYBUTTONS)
        return Port3dsJoyButtonName(joyButton);
    for (unsigned i = 0; i < sizeof(nativeControlNames) / sizeof(nativeControlNames[0]); i++)
        if (nativeControlNames[i].action == action)
            return nativeControlNames[i].name;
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
    if (!aptMainLoop()) {
        PortSuspendOnExit();
        exitReason = "Home";
        PortDiagEvent("exit requested", exitReason);
        RsGlobal.quit = TRUE;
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
    const int activeBottomMode = testBottomScreenOverride >= 0 ? testBottomScreenOverride : GetBottomScreenMode();
    const int activeTopHudMode = testTopHudOverride >= 0 ? testTopHudOverride : GetTopHudMode();
    PortBottomUiSyncState(uiReady, inMenu, inGameplay, activeBottomMode, activeTopHudMode);

    static touchPosition lastTouch = {0, 0};
    static bool touchActive = false;
    static bool diagTouchPass = false;
    const u32 touchKeysDown = hidKeysDown();
    const u32 touchKeysHeld = hidKeysHeld();
    const u32 touchKeysUp = hidKeysUp();

    if (touchKeysDown & KEY_TOUCH) {
        hidTouchRead(&lastTouch);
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
    if (testInputActive)
        TestInputApply(&input);
    Port3dsMapInput(input, &mapped, &inputChordState);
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
    if (testSkipPress)
        state.rgbButtons[1] = 0x80;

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

    if (fabs(padX1) > 0.3f) {
        if (FrontEndMenuManager.m_PrefsJoyLeftXInvert)
            padX1 = -padX1;
        if (!FrontEndMenuManager.m_PrefsJoyLeftAxisInvert)
            pPad->PCTempJoyState.LeftStickX = padX1 * PAD_STICK_RANGE;
        else
            pPad->PCTempJoyState.LeftStickY = padX1 * PAD_STICK_RANGE;
    }
    if (fabs(padY1) > 0.3f) {
        if (FrontEndMenuManager.m_PrefsJoyLeftYInvert)
            padY1 = -padY1;
        if (!FrontEndMenuManager.m_PrefsJoyLeftAxisInvert)
            pPad->PCTempJoyState.LeftStickY = padY1 * PAD_STICK_RANGE;
        else
            pPad->PCTempJoyState.LeftStickX = padY1 * PAD_STICK_RANGE;
    }
    if (fabs(padX2) > 0.3f) {
        if (FrontEndMenuManager.m_PrefsJoyRightXInvert)
            padX2 = -padX2;
        if (!FrontEndMenuManager.m_PrefsJoyRightAxisInvert)
            pPad->PCTempJoyState.RightStickX = padX2 * PAD_STICK_RANGE;
        else
            pPad->PCTempJoyState.RightStickY = padX2 * PAD_STICK_RANGE;
    }
    if (fabs(padY2) > 0.3f) {
        if (FrontEndMenuManager.m_PrefsJoyRightYInvert)
            padY2 = -padY2;
        if (!FrontEndMenuManager.m_PrefsJoyRightAxisInvert)
            pPad->PCTempJoyState.RightStickY = padY2 * PAD_STICK_RANGE;
        else
            pPad->PCTempJoyState.RightStickX = padY2 * PAD_STICK_RANGE;
    }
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
    if (PortTestEtc1BenchRequested()) {
        PortDiagEvent("test switch", "etc1 bench");
        PortEtc1Bench();
    }
    bool testNewGame = PortTestNewGameRequested();
    if (testNewGame)
        PortDiagEvent("test switch", "new game");
    testSkip = testNewGame;
    if (testNewGame)
        TestInputLoad();
    // Frame end uses explicit buffer flushes by default unless flush-blanket is set.
    bool flushBlanket = PortTestFlushBlanketRequested();
    bool flushExplicitRequested = PortTestFlushExplicitRequested();
    if (flushBlanket)
        PortDiagEvent("test switch", "flush blanket");
    if (flushExplicitRequested)
        PortDiagEvent("test switch", "flush explicit");
    bool flushExplicit = !flushBlanket;
    PortGpuSetExplicitFlush(flushExplicit);
    // Select the active grass submission mode from diagnostic test markers.
    PortGrassMode grassMode = PORT_GRASS_GROUPS;
    const char *grassModeLabel = "grouped (default)";
    if (PortTestGrassPerPlantRequested()) {
        grassMode = PORT_GRASS_PER_PLANT;
        grassModeLabel = "per plant (override)";
        PortDiagEvent("test switch", "grass per plant");
    } else if (PortTestGrassRunsRequested()) {
        grassMode = PORT_GRASS_RUNS;
        grassModeLabel = "runs (override)";
        PortDiagEvent("test switch", "grass runs");
    } else if (PortTestGrassKeptRequested()) {
        // Use kept vertex buffers with vertex-shader bending for grass.
        grassMode = PORT_GRASS_KEPT;
        grassModeLabel = "kept (override)";
        PortDiagEvent("test switch", "grass kept");
    }
    PortDiagEvent("grass mode", grassModeLabel);
    PortGrassSetMode(grassMode);
    bool drawCitro3d = PortTestDrawCitro3dRequested();
    if (drawCitro3d)
        PortDiagEvent("test switch", "draw citro3d");
    PortRenderSetDirectDraws(!drawCitro3d);
    testDrawCompare = PortTestDrawCompareRequested();
    if (testDrawCompare)
        PortDiagEvent("test switch", "draw compare");
    bool im2dImmediate = PortTestIm2DImmediateRequested();
    if (im2dImmediate)
        PortDiagEvent("test switch", "im2d immediate");
    PortRenderSetIm2DBuffer(!im2dImmediate);
    bool im2dCompare = PortTestIm2DCompareRequested();
    if (im2dCompare)
        PortDiagEvent("test switch", "im2d compare");
    PortRenderCompareIm2D(im2dCompare);
    testDrawCompare = testDrawCompare || im2dCompare;
    // Submit GPU command lists in parts by default unless command-whole is requested.
    bool commandWhole = PortTestCommandWholeRequested();
    if (commandWhole)
        PortDiagEvent("test switch", "command whole");
    PortRenderSetCommandParts(!commandWhole);
    bool partsCompare = PortTestPartsCompareRequested();
    if (partsCompare)
        PortDiagEvent("test switch", "parts compare");
    PortRenderCompareParts(partsCompare);
    testDrawCompare = testDrawCompare || partsCompare;
    // Use legacy streaming behavior without the bounded active request queue.
    bool streamLegacy = PortTestStreamLegacyRequested();
    if (streamLegacy)
        PortDiagEvent("test switch", "stream legacy");
    PortStreamSetLegacy(streamLegacy);
    // Measure draw-cost lines across whole geometry nodes instead of sub-parts.
    bool drawCostWhole = PortTestDrawCostWholeRequested();
    if (drawCostWhole)
        PortDiagEvent("test switch", "draw cost whole");
    PortCountersSetWholeNodes(drawCostWhole);
    // Enable fixed seeds, frame-stepping, and deterministic streaming for repeatable test runs.
    bool repeatable = PortTestRepeatableRequested();
    if (repeatable)
        PortDiagEvent("test switch", "repeatable");
    PortRepeatableSet(repeatable);
    // Enable vendor logo splashes only when the pc-logos marker is present.
    bool pcLogos = PortPcLogosRequested();
    if (pcLogos)
        PortDiagEvent("test switch", "pc logos");
    // Flag set when a repeatable run begins a new game load.
    bool repeatableStart = false;
    // Load the optional draw-distance scale override file when present on disk.
    char drawDistanceFile[32];
    bool drawDistanceFound = PortReadDrawDistanceFile(drawDistanceFile, sizeof(drawDistanceFile)) >= 0;
    PortDrawDistanceLoad(drawDistanceFound ? drawDistanceFile : NULL);
    // Load the optional low-detail vehicle LOD scale override when present.
    char vehicleLodFile[32];
    bool vehicleLodFound = PortReadVehicleLodFile(vehicleLodFile, sizeof(vehicleLodFile)) >= 0;
    PortVehicleLodLoad(vehicleLodFound ? vehicleLodFile : NULL);
    DescribeScales(true);
    // Render wheels on low-detail vehicles like PC when the marker is set.
    bool farWheels = PortTestVehicleFarWheelsRequested();
    if (farWheels)
        PortDiagEvent("test switch", "vehicle far wheels");
    PortVehicleLodSetFarWheels(farWheels);
    // Submit vehicle wheels separately without wheel-set batching when requested.
    bool wheelsApart = PortTestVehicleWheelsApartRequested();
    if (wheelsApart)
        PortDiagEvent("test switch", "vehicle wheels apart");
    PortVehicleLodSetWheelSets(!wheelsApart);
    // Select the matching world shader variant before wheel-set rendering begins.
    PortRenderSetWorldApart(wheelsApart);
    // Throttle two line-rendering callers to update on every second frame.
    bool linesHalfRate = PortTestLinesHalfRateRequested();
    if (linesHalfRate)
        PortDiagEvent("test switch", "lines half rate");
    PortLinesHalfRateSet(linesHalfRate);
    PortStartupMark("rsINITIALIZE");
    if (RsEventHandler(rsINITIALIZE, NULL) == rsEVENTERROR) {
        PortDiagFailure("startup initialize", "rsINITIALIZE", 0);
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
    CFileMgr::SetDirMyDocuments();
    s_native file = CFileMgr::OpenFile("gta_sa.set", "rb");
    if (file) {
        if (!ControlsManager.LoadSettings(file))
            ControlsManager.ReinitControls();
        CFileMgr::CloseFile(file);
    }
    CFileMgr::SetDir("");
    InitialiseNativeControls();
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
            MessageLoop();
            if (RsGlobal.quit)
                break;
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
                (void)pcLogos;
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
                PortStartupMark("title splashes");
                CLoadingScreen::Init(true);
                PortStartupMark("title fade in");
                CLoadingScreen::DoPCTitleFadeIn();
                PortStartupMark("essentials after RW");
                if (!CGame::InitialiseEssentialsAfterRW()) {
                    RsGlobal.quit = TRUE;
                    break;
                }
                PortStartupMark("core data after RW");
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
                PortStartupMark("title fade out");
                CLoadingScreen::DoPCTitleFadeOut();
                PortStartupMark("splash release");
                CLoadingScreen::Shutdown(false);
                PortMemorySnapshot("splash release");
                PortStartupMark("menu");
                // Start the background update check only when entering the interactive menu.
                if (!testNewGame)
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
                if (testNewGame && FrontEndMenuManager.m_field5c) {
                    // Exit the menu immediately when the new-game test marker is set.
                    FrontEndMenuManager.m_field5c = false;
                    // Release menu textures explicitly as SwitchMenuOnAndOff does on normal exit.
                    FrontEndMenuManager.UnloadTextures();
                    CTimer::EndUserPause();
                    gamma.setGamma(FrontEndMenuManager.m_field3c / BRIGHTNESS_GAMMA_SCALE, true);
                }
                if (FrontEndMenuManager.m_field5c && !FrontEndMenuManager.WantsToLoad)
                    break;
                // gGameState = GS_INIT_PLAYING_GAME;
                if (FrontEndMenuManager.WantsToLoad)
                    gGameState = GS_INIT_PLAYING_GAME;
                else if (testNewGame) {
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
                repeatableStart = PortRepeatable();
                break;
            case GS_PLAYING_GAME:
                // Initialize repeatable gameplay from fixed state on the first active frame.
                // - Seed the random generator deterministically before world updates begin.
                // - Reset snap counters so loading presents are excluded from measurements.
                // - Defer population spawning until just before player control begins.
                if (repeatableStart) {
                    repeatableStart = false;
                    CGeneral::SetRandomSeed(PortRepeatableSeed(2));
                    PortCountersSnap("-");
                }
                if (testSkip)
                    TestSkipUpdate();
                StartupControlUpdate();
                // Run scripted warp and snap commands before the idle step.
                if (testInputActive)
                    TestInputCommandUpdate();
                // Advance draw-comparison captures once player control has started.
                if (testDrawCompare && testControlLogged)
                    DrawCompareUpdate();
                RsEventHandler(rsIDLE, (void *)TRUE);
                // Flush pending diagnostic log lines to the background worker every frame.
                PortDiagPoll();
                // Record the player world coordinates for frame performance counters.
                if (FindPlayerPed()) {
                    CVector place = FindPlayerCoors();
                    PortCountersPlace(place.x, place.y, place.z);
                }
                break;
            }
            // Attribute lower-screen diagnostic redraw time to the diagnostics counter.
            unsigned long long diagnostics = PortCountersNow();
            PortDiagScreenFrame(frameStartNs);
            PortCountersAdd(PORT_COST_DIAGNOSTICS, diagnostics);
            PortCountersFrameEnd();
        }

        FrontEndMenuManager.UnloadTextures();
        PortBottomUiResetForMenu();
        PortBottomUiSyncState(false, false, false,
                              testBottomScreenOverride >= 0 ? testBottomScreenOverride : GetBottomScreenMode(),
                              testTopHudOverride >= 0 ? testTopHudOverride : GetTopHudMode());
        if (!FrontEndMenuManager.m_WantsToRestartGame)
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

    // Stop any running updater worker before tearing down game systems.
    PortUpdateShutdown();
    // Finish any pending asynchronous player cache write before releasing memory.
    PortPlayerCacheFlush();
    // Remove test fixture lights from the scene before world teardown.
    TestInputLocalLightClear();
    AudioEngine.Shutdown();
    if (gGameState == GS_PLAYING_GAME)
        CGame::Shutdown();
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

int PortPadFamily(int) { return PORT_PAD_FAMILY_NONE; }

int PortPadButtonOf(int, int) { return PORT_PAD_BUTTON_NONE; }

bool8 GetDiscordPresence() { return false; }

void SetDiscordPresence(bool8) {}

void DiscordPresenceMissionTitle(const char *) {}

void DiscordPresenceProcess() {}

void DiscordPresenceShutdown() {}
