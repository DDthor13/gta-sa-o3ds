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
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "draw_distance_3ds.h"
#include "draw_passes_3ds.h"
#include "fs_objects_3ds.h"
#include "fx_fill_3ds.h"
#include "vertex_path_3ds.h"
#include "view_aspect_3ds.h"
#include "gamma_3ds.h"
#include "vehicle_lod_3ds.h"
#include "lines_rate_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "early_screen_3ds.h"
#include "grass_3ds.h"
#include "memory_3ds.h"
#include "heap_split_3ds.h"
#include "input_3ds.h"
#include "input_script_3ds.h"
#include "local_light_cleanup_3ds.h"
#include "persistence_3ds.h"
#include "progress_screen_3ds.h"
#include "render_3ds.h"
#include "updater_3ds.h"
#include "startup_3ds.h"
#include "stream_counters_3ds.h"
#include "repeatable_3ds.h"
#include "texcache_3ds.h"
#include "texcache_generate_3ds.h"
#include "vfx_settings_3ds.h"
#include "Audio/AudioEngine.h"
#include "Audio/AEStreamingChannel.h"
#include "Animation/AnimBlendAssociation.h"
#include "Animation/AnimManager.h"
#include "Animation/CutsceneMgr.h"
#include "Animation/RpAnimBlend.h"
#include "Control/carctrl.h"
#include "Control/cheat.h"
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
#include "Peds/copped.h"
#include "Peds/population.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Vehicles/Automobile.h"
#include "Vehicles/Heli.h"
#include "Vehicles/Planes.h"
#include "Vehicles/Vehicle.h"
#include "Task/Task.h"
#include "Task/TaskCarAccessories.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Menus.h"
#include "FrontEnd/loadingscreen.h"
#include "Renderer/Lines.h"
#include "Renderer/PostEffects.h"
#include "Renderer/Streaming.h"
#include "Renderer/weather.h"
#include "RwStuff/handy.h"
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
    // task-56: progress screen fills full 400x240 widescreen
    if (PortProgressScreenActive())
        return false;
    // task-6.118: superseded
    // return FrontEndMenuManager.m_field5c != false;
    return FrontEndMenuManager.m_field5c != false || CLoadingScreen::IsActive();
}

extern "C" {
D3DGAMMARAMP savedGamma;
uint32_t __stacksize__ __attribute__((used, section(".data.__stacksize__"))) = GTASA_3DS_MAIN_STACK_SIZE;
// task-5.9: superseded static split, see heap_grant_3ds.cpp.
// uint32_t __ctru_heap_size = 0;
// uint32_t __ctru_linear_heap_size = GTASA_3DS_LINEAR_HEAP_SIZE;
}

void PortMakeUserDirectories();
bool PortTestNewGameRequested();
int PortReadTestInputScript(char *text, unsigned size);
bool PortTestFlushExplicitRequested();
bool PortTestGrassPerPlantRequested();
bool PortTestGrassGroupedRequested();
bool PortTestGrassKeptRequested();
bool PortTestStreamLegacyRequested();
// task-6.70: untimed nodes timed whole
bool PortTestDrawCostWholeRequested();
bool PortTestRepeatableRequested();
// task-6.91: the PC's two vendor logos
bool PortPcLogosRequested();
int PortReadDrawDistanceFile(char *text, unsigned size);
int PortReadVehicleLodFile(char *text, unsigned size);
bool PortTestVehicleFarWheelsRequested();
bool PortTestVehicleWheelsApartRequested();
// task-6.88: coronas and city noise at half rate
bool PortTestLinesHalfRateRequested();
// task-6.86: ETC1 encoder benchmark
bool PortTestEtc1BenchRequested();
void PortEtc1Bench();
bool PortTestDrawCitro3dRequested();
bool PortTestDrawCompareRequested();
void PortRenderSetDirectDraws(bool enabled);
// task-6.97: world program before wheel sets
void PortRenderSetWorldApart(bool apart);
// task-6.69: Im2D path switches
bool PortTestIm2DImmediateRequested();
bool PortTestIm2DCompareRequested();
void PortRenderSetIm2DBuffer(bool enabled);
void PortRenderCompareIm2D(bool im2d);
void PortRenderCompareFrame(int label, bool directPath);
// task-6.99: the command list in parts
// task-6.105: superseded, parts asked by a marker
// bool PortTestCommandPartsRequested();
bool PortTestCommandWholeRequested();
bool PortTestPartsCompareRequested();
void PortRenderSetCommandParts(bool enabled);
void PortRenderSetCommandChecksum(bool enabled);
void PortRenderSetFarVerify(bool enabled);
void PortRenderSetFarList(int mode);
void PortRenderCompareParts(bool enabled);
// task-6.106: parts at the points after the entities
void PortRenderSetPartTail(bool enabled);
// task-6.100: GPU cost session switches
void PortRenderSetViewSide(unsigned thousandths);
void PortRenderSetFillScreens(int screens);
bool PortRenderSetWorldVariant(int variant);

namespace {

RwMemoryFunctions memoryFunctions = {CMemoryMgr::Malloc, CMemoryMgr::Free, CMemoryMgr::Realloc, CMemoryMgr::Calloc};
char dataPath[] = "sdmc:/3ds/gtasa";
char userPath[64];
char modeName[] = "400 X 240 X 32";
char *videoModes[] = {modeName};
int nullWindow;
const char *exitReason;
Port3dsInputState nativeInput;
// task-49: Select chord filter state
Port3dsChordState inputChordState = {};
unsigned previousActions;
// task-8.10: lower screen chords held last time
unsigned previousScreenActions;
// Control held this long counts as lasting
const int CONTROL_FRAMES = 60;
// task-6.21: test runs skip cutscenes with A
bool testSkip;
bool testSkipPress;
bool testCutsceneLogged;
bool testControlLogged;
int testControlFrames;
// task-6.91: control frames for the start-up table
int startupControlFrames;
CRunningScript *testScript;
Int32 testScriptEnd;
// task-7.9: scripted input from player control
Port3dsInputScript testInput;
bool testInputLoaded;
bool testInputActive;
uint32 testInputLast;
uint32 testInputClock;
int testInputStep;
// task-8.67: name shown by the bottom screen
char testInputName[PORT3DS_SCRIPT_NAME_MAX];
// task-7.12: stall check and its last logged side-step
Port3dsSteerState testSteer;
unsigned testAsideLogged;
// task-7.16: the sweep in progress
// - its step, start, ground height and distance
int testSweepStep = -1;
float testSweepStartX, testSweepStartY, testSweepZ, testSweepTravelled;
int testSweepMisses;
// Ground height at the last sweep's point
float testSweepGround;
bool testSweepArrived;
// task-7.15: clock and weather the script holds
// - set by a time or weather step, until the next one
bool testClockHeld;
int testClockHours;
int testClockMinutes;
bool testWeatherHeld;
int testWeatherType;
// task-6.112: traffic off: densities held at 0
bool testTrafficOff;
// task-6.125: density percentages held against scripts
bool testDensityHeld;
int testDensityPeds;
int testDensityCars;
// Cleared box half size around the player
const float TRAFFIC_CLEAR_RANGE = 400.0f;
// task-6.46: draw-compare windows after control
// - settle, then frozen windows at intervals
// - window: one settling frame, then CCDDCCDD
bool testDrawCompare;
int testCompareFrame;
const int COMPARE_SETTLE = 150;
const int COMPARE_INTERVAL = 600;
const int COMPARE_FRAMES = 9;
// task-7.13: command step to run, warp in progress
int testInputCommand = -1;
bool testInputHold;
u64 testInputHoldStart;
u64 testInputQuietSince;
// Requests idle this long count as loaded
const u64 WARP_QUIET_MS = 1000;
const u64 WARP_TIMEOUT_MS = 30000;
// task-6.119: burning aircraft and pending spawn
const Port3dsScriptStep *testBurn;
CPlane *testBurnPlane;
float testBurnZ, testBurnHeading, testBurnSpeed;
// task-6.128: damaged car and pending spawn
const Port3dsScriptStep *testDamage;
CAutomobile *testDamageCar;
float testDamageHeading, testDamageSpeed, testDamageHealth;
// task-8.16: snap waiting for streaming, frozen frames left
const Port3dsScriptStep *testSnap;
int testSnapFreeze;
const int SNAP_FREEZE_FRAMES = 150;
// task-8.31: snap whose line waits for frozen frames
// - the snap frame keeps its random state
// - the first frozen frame can still differ
const Port3dsScriptStep *testSnapLine;
const int SNAP_LINE_FRAMES = 2;
// task-8.66: frames after the last snap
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

// task-8.10: lower screen chords act on press
void ScreenActions(unsigned actions)
{
    unsigned pressed = actions & ~previousScreenActions;
    if (pressed & PORT3DS_ACTION_SCREEN_PAGE)
        PortDiagScreenNextPage();
    if (pressed & PORT3DS_ACTION_SCREEN_LOG)
        PortDiagScreenLogPages();
    previousScreenActions = actions;
}

// task-8.10: build, cores and clock for the pages
// task-6.40: both scales on the screen
// - the draw distance event only at start-up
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
    // PortDiagScreenText(PORT_TEXT_BUILD, GTASA_3DS_BUILD_ID);
    // PortDiagEvent("build", GTASA_3DS_BUILD_ID);
    // task-8.10: superseded, a direct 3dsx load has no list
    // // Loader service list: started as a 3dsx
    // snprintf(text, sizeof(text), "%s %s", GTASA_3DS_BUILD_ID, envIsHomebrew() ? "3dsx" : "cia");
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
    // task-7.19: saved bindings never outlast the port's mapping
    // - blank, then keyboard defaults: the chords send keys
    // - the joypad defaults below then set every button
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

// task-7.8: controls that are not JOY buttons
// - stick actions name the direction giving their pad state
// - chords send keyboard events, see input_3ds.cpp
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

// task-6.21: press A while a skip is possible
// - cutscenes, scripted cutscenes, widescreen scripted scenes
// - logs each skip and the first lasting player control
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
    bool skippable = cutscene || scripted || (TheCamera.m_WideScreenOn && disabled);
    // A press needs a release first
    testSkipPress = skippable && !testSkipPress;

    // The script starts behind a dark screen
    bool control = !skippable && !CCutsceneMgr::IsCutsceneProcessing() && !disabled &&
                   TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN &&
                   CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed();
    testControlFrames = control ? testControlFrames + 1 : 0;
    if (testControlFrames == CONTROL_FRAMES && !testControlLogged) {
        // task-6.91: table first, so the marker outlives rotation
        // - the table's burst could rotate the log
        if (PortStartupOpen())
            PortStartupReport();
        PortDiagEvent("test switch", "player control");
        testControlLogged = true;
        // task-7.9: script time starts here
        testInputActive = testInputLoaded;
        if (testInputActive)
            memset(&inputChordState, 0, sizeof(inputChordState));
        // task-8.58: its lines leave through the log's worker
        PortDiagScriptLines(testInputActive);
        // task-6.31: tour distances from here
        PortCountersOrigin();
        testInputLast = CTimer::GetCurrentTimeInPauseMode();
        testInputClock = 0;
        testInputStep = -1;
    }
}

// task-6.91: the start-up table ends at player control
// - test runs: when the skip test logs control
// - otherwise: the same test without the skips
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

// task-6.46: freezes the game, picks each frame's path
// - only this test sets or clears the code pause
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
    // task-6.99: repeatable: one random state per frame
    if (PortRepeatable())
        CGeneral::SetRandomSeed(PortRepeatableSeed(1));
    int window = (testCompareFrame - 1 - COMPARE_SETTLE) / COMPARE_INTERVAL;
    bool directPath = position > 0 && ((position - 1) / 2) % 2 == 1;
    PortRenderCompareFrame(position > 0 ? window * 100 + position : -1, directPath);
}

// task-6.19: scripted local lights, no default allocation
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

// task-6.15: scripted Im2D line and point overlay
bool testIm2DLines;
// task-6.22: scripted post-effect state and logged filter colours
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

// task-7.9: script file beside the test switch
void TestInputLoad()
{
    TestInputLocalLightClear();
    testIm2DLines = false;
    TestInputPostFxReset();
    char text[8192];
    int length = PortReadTestInputScript(text, sizeof(text));
    if (length < 0)
        return;
    // task-8.19: a scripted run keeps its measurements apart
    // task-8.21: superseded, no header
    // PortDiagMeasureBegin();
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

// task-7.12: metres to traffic in the lane
// - vehicles and peds ahead of the body
// - within half a lane either side
// - the player and the ridden vehicle skipped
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
    // task-7.17: superseded, without the menu screen
    // snprintf(detail, sizeof(detail),
    //          "%d t=%u f=%u pos=%.1f,%.1f,%.1f head=%.0f cam=%.0f,%.0f veh=%d speed=%.2f ls=%d,%d rs=%d,%d "
    //          "x=%d sq=%d tr=%d ci=%d menu=%d,%d",
    //          step, elapsed, (unsigned)CTimer::m_FrameCounter, position.x, position.y, position.z, heading, camera,
    //          pitch, vehicle ? (int)vehicle->GetModelIndex() : -1, speed, pad.LeftStickX, pad.LeftStickY,
    //          pad.RightStickX, pad.RightStickY, pad.ButtonCross, pad.ButtonSquare, pad.ButtonTriangle,
    //          pad.ButtonCircle, FrontEndMenuManager.m_field5c ? 1 : 0, FrontEndMenuManager.CurrentOption);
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
    // task-7.13: script time waits for a warp
    if (testInputHold) {
        testInputLast = now;
        memset(input, 0, sizeof(*input));
        memset(&inputChordState, 0, sizeof(inputChordState));
        return;
    }
    testInputClock += TIMER_PAUSED ? now - testInputLast : CTimer::GetTimeElapsedInMilliseconds();
    testInputLast = now;
    unsigned elapsed = testInputClock;
    // task-7.11: superseded, time alone
    // int step = Port3dsInputScriptStep(testInput, testInputStep, elapsed);
    CVehicle *vehicle = FindPlayerVehicle();
    CPhysical *body = vehicle ? (CPhysical *)vehicle : (CPhysical *)FindPlayerPed();
    CVector position = body ? body->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
    // task-7.16: superseded, steering arrival alone
    // bool arrived = body && testInputStep >= 0 &&
    //                Port3dsInputScriptArrived(testInput.steps[testInputStep], position.x, position.y);
    bool arrived = body && testInputStep >= 0 &&
                   (Port3dsInputScriptArrived(testInput.steps[testInputStep], position.x, position.y) ||
                    testSweepArrived);
    int step = Port3dsInputScriptStep(testInput, testInputStep, elapsed, arrived);
    if (step != testInputStep) {
        testInputStep = step;
        testSweepArrived = false;
        TestInputLog(step, elapsed);
        // task-8.67: the last step turns the name green
        if (testInputName[0])
            PortDiagScreenTestName(testInputName, step == testInput.count - 1);
        // task-7.13: commands run between frames
        if (testInput.steps[step].command != PORT3DS_SCRIPT_INPUT)
            testInputCommand = step;
    }
    if (step < 0)
        memset(input, 0, sizeof(*input));
    else
        *input = testInput.steps[step].input;
    // task-7.11: steering steps follow the player
    // task-7.12: superseded, without pace or side-steps
    // if (step >= 0 && testInput.steps[step].steer && body) {
    //     CVector forward = TheCamera.GetForward();
    //     Port3dsInputScriptSteer(testInput.steps[step], position.x, position.y, body->GetHeading() * 180.0f / PI,
    //                             atan2f(-forward.x, forward.y) * 180.0f / PI, vehicle != NULL, input);
    // }
    bool steering = step >= 0 && testInput.steps[step].steer && body;
    float aside = Port3dsInputScriptAside(&testSteer, steering, position.x, position.y, elapsed);
    if (!steering)
        return;
    // task-7.12: one line per side-step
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

// task-7.13: player heading in degrees, camera behind
void TestInputLook(CPlayerPed *ped, float degrees)
{
    float heading = DEGTORAD(degrees);
    ped->m_fCurrentHeading = heading;
    ped->m_fDesiredHeading = heading;
    ped->SetHeading(heading);
    ped->UpdateRwMatrix();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
}

// task-8.16: game clock in repeatable runs
u64 TestInputNow()
{
    return PortRepeatable() ? (u64)CTimer::GetCurrentTimeInPauseMode() : osGetTime();
}

// task-7.13: place the player as mission scripts do
// - collision first, so the ground can be found
// - then the scene, with the game clock stopped
void TestInputWarp(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[128];
    if (FindPlayerVehicle()) {
        PortDiagEvent("test input: warp", "skipped in a vehicle");
        return;
    }
    // The locked cities would raise four stars
    CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    float x = (float)step.args[0], y = (float)step.args[1];
    // task-8.16: superseded, wall clock
    // u64 start = osGetTime();
    u64 start = TestInputNow();
    CTimer::Stop();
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
    CTimer::Update();
    testInputHold = true;
    // task-8.16: superseded, wall clock
    // testInputHoldStart = osGetTime();
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
    snprintf(detail, sizeof(detail), "%.0f,%.0f,%.1f ground=%d scene=%llums requests=%d", x, y, z, ground ? 1 : 0,
             (unsigned long long)(testInputHoldStart - start), (int)CStreaming::GetNumberModelsRequested());
    PortDiagEvent("test input: warp", detail);
}

// task-6.119: load the scene before spawning
void TestInputBurnStart(const Port3dsScriptStep &step)
{
    // task-6.128: refuse during car damage
    if (testDamage || CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        PortDiagEvent("test input: burn failed", "damage car active");
        return;
    }
    CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    CVector position((float)step.args[0], (float)step.args[1], (float)step.args[2]);
    CTimer::Stop();
    CStreaming::LoadSceneCollision(position);
    CStreaming::LoadScene(position);
    CTimer::Update();
    testBurn = &step;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// task-6.119: create the aircraft and its driver
void TestInputBurnCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testBurn;
    testBurn = NULL;
    if (!ped) {
        PortDiagEvent("test input: burn failed", "no player");
        return;
    }
    // task-6.119: a later burn step moves the aircraft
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

        // task-6.119: superseded, declared above
        // CPlane *plane = new CPlane(MODEL_DODO, MISSION_VEHICLE);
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

// task-6.119: hold straight level flight and burning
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

// task-6.128: create or move the car
void TestInputDamageCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testDamage;
    testDamage = NULL;
    if (!ped) {
        PortDiagEvent("test input: damage failed", "no player");
        return;
    }
    float x = (float)step.args[0], y = (float)step.args[1];
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(x, y, 1000.0f, &ground, NULL);
    if (!ground) {
        testDamageCar = NULL;
        PortDiagEvent("test input: damage failed", "ground not found");
        return;
    }

    CAutomobile *car = CPools::GetVehiclePool().IsValidPtr(testDamageCar) ? testDamageCar : NULL;
    z += car ? car->GetDistanceFromCentreOfMassToBaseOfModel() : 0.0f;
    if (car) {
        car->Teleport(CVector(x, y, z), false);
        car->SetHeading(DEGTORAD(step.args[2]));
    } else {
        CStreaming::RequestModel(MODEL_ADMIRAL, STRFLAG_DONTDELETE);
        CStreaming::LoadAllRequestedModels(false);
        if (!CStreaming::HasModelLoaded(MODEL_ADMIRAL)) {
            PortDiagEvent("test input: damage failed", "model not loaded");
            return;
        }

        car = new CAutomobile(MODEL_ADMIRAL, MISSION_VEHICLE, true);
        z += car->GetDistanceFromCentreOfMassToBaseOfModel();
        car->SetPosition(CVector(x, y, z));
        car->SetHeading(DEGTORAD(step.args[2]));
        CWorld::Add(car);

        ped->GetPedIntelligence()->FlushImmediately(false);
        CTaskSimpleCarSetPedInAsDriver task(car, NULL);
        task.SetIsWarpingPedIntoCar();
        task.ProcessPed(ped);
    }
    car->m_nHealth = (float)step.args[4];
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
    snprintf(detail, sizeof(detail), "%d %d %d %d %d", step.args[0], step.args[1], step.args[2], step.args[3],
             step.args[4]);
    PortDiagEvent("test input: damage", detail);
}

// task-6.128: load only before car creation
void TestInputDamageStart(const Port3dsScriptStep &step)
{
    if (testBurn || CPools::GetVehiclePool().IsValidPtr(testBurnPlane)) {
        PortDiagEvent("test input: damage failed", "burn aircraft active");
        return;
    }
    CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    testDamage = &step;
    if (CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        TestInputDamageCreate(FindPlayerPed());
        return;
    }
    CVector position((float)step.args[0], (float)step.args[1], 0.0f);
    CTimer::Stop();
    CStreaming::LoadSceneCollision(position);
    // task-6.128: stand there, collision stays loaded
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(position.x, position.y, 1000.0f, &ground, NULL);
    CPlayerPed *ped = FindPlayerPed();
    if (ground && ped) {
        position.z = z;
        ped->Teleport(CVector(position.x, position.y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    }
    CStreaming::LoadScene(position);
    CTimer::Update();
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// task-6.128: hold damage, heading and speed
void TestInputDamageMove()
{
    if (!CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        testDamageCar = NULL;
        PortDiagEvent("test input: damage ended");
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
}

void TestInputSnapReport(const Port3dsScriptStep &step);
void TestInputSnapLine(const Port3dsScriptStep &step);
void TestInputSnapCounters(const Port3dsScriptStep &step);

// task-7.16: start a sweep where the player stands
void TestInputSweepStart(CPlayerPed *ped, int index)
{
    char detail[128];
    const Port3dsScriptStep &step = testInput.steps[index];
    if (FindPlayerVehicle()) {
        PortDiagEvent("test input: sweep", "skipped in a vehicle");
        testSweepArrived = true;
        return;
    }
    // Traffic neither hurts nor stops it
    CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    ped->m_nPhysicalFlags.bNotDamagedByCollisions = true;
    testSweepStep = index;
    testSweepStartX = ped->GetPosition().x;
    testSweepStartY = ped->GetPosition().y;
    testSweepZ = ped->GetPosition().z - ped->GetDistanceFromCentreOfMassToBaseOfModel();
    // After a sweep, from its point, not the drift
    const Port3dsScriptStep &before = testInput.steps[index > 0 ? index - 1 : 0];
    if (index > 0 && before.command == PORT3DS_SCRIPT_SWEEP) {
        testSweepStartX = (float)before.args[0];
        testSweepStartY = (float)before.args[1];
        testSweepZ = testSweepGround;
    }
    testSweepTravelled = 0.0f;
    testSweepMisses = 0;
    snprintf(detail, sizeof(detail), "from %.1f,%.1f,%.1f to %d,%d speed=%d", testSweepStartX, testSweepStartY,
             testSweepZ, step.args[0], step.args[1], step.args[2]);
    PortDiagEvent("test input: sweep", detail);
}

// task-7.16: one frame of a sweep
// - placed on the ground below the last height
// - velocity set, so streaming sees the motion
// - facing along the line, camera behind
void TestInputSweepMove(CPlayerPed *ped)
{
    const float CLIMB = 3.0f;
    char detail[128];
    // A deadline ended the step
    if (testSweepStep != testInputStep || FindPlayerVehicle()) {
        testSweepStep = -1;
        return;
    }
    const Port3dsScriptStep &step = testInput.steps[testSweepStep];
    // The speed as the streaming last saw it
    float seen = FindPlayerSpeed().Magnitude() * 50.0f;
    testSweepTravelled += step.args[2] * CTimer::GetTimeStepInSeconds();
    float x, y, heading;
    bool done = Port3dsInputScriptSweep(step, testSweepStartX, testSweepStartY, testSweepTravelled, &x, &y, &heading);
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(x, y, testSweepZ + CLIMB, &ground, NULL);
    if (ground)
        testSweepZ = z;
    else
        testSweepMisses++;
    ped->Teleport(CVector(x, y, testSweepZ + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    TestInputLook(ped, heading);
    // Moving on into another sweep keeps the speed
    // - not into a snap that waits for streaming
    bool next =
        testSweepStep + 1 < testInput.count && testInput.steps[testSweepStep + 1].command == PORT3DS_SCRIPT_SWEEP;
    bool waits = step.label[0] && strcmp(step.label, "-") != 0 && PortRepeatable();
    if (!done || (next && !waits)) {
        float speed = step.args[2] / 50.0f;
        ped->SetMoveSpeed(-sinf(DEGTORAD(heading)) * speed, cosf(DEGTORAD(heading)) * speed, 0.0f);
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
        testInputHold = true;
        testInputHoldStart = TestInputNow();
        testInputQuietSince = 0;
    } else {
        TestInputSnapReport(step);
    }
}

// task-8.16: snap line and counters, as a step logs them
void TestInputSnapReport(const Port3dsScriptStep &step)
{
    TestInputSnapLine(step);
    TestInputSnapCounters(step);
}

// task-8.31: the snap line, the capture's cue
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

// task-8.31: counters and linear memory of the snap
void TestInputSnapCounters(const Port3dsScriptStep &step)
{
    PortCountersSnap(step.label);
    // task-6.62: linear memory at the snap
    if (strcmp(step.label, "-") != 0)
        PortRenderLinearSnap(step.label);
}

// task-6.100: a GPU cost session step, logged
// - "gpu cost: draw far off", "dist 500", ...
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
    // task-6.112: one part of the vertex path
    case PORT3DS_SCRIPT_VERTEX_PATH:
        // task-6.124: fields have their own refusal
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

// task-6.112: used slots of the ped and vehicle pools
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

// task-6.112: traffic 0: no new cars or peds
// - those near the player removed, mission ones stay
// - traffic 1: the game's densities back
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

// task-6.125: density changes future population only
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

// task-7.13: run a command step, release a loaded warp
void TestInputCommandUpdate()
{
    char detail[160];
    CPlayerPed *ped = FindPlayerPed();
    // task-8.53: the pad counts as touched every frame
    // - the idle camera starts after 90 s untouched
    CPad::GetPad(0)->LastTimeTouched = CTimer::GetTimeInMilliseconds();
    // task-7.15: the game's own changes do not stay
    if (testClockHeld &&
        (CClock::GetGameClockHours() != testClockHours || CClock::GetGameClockMinutes() != testClockMinutes))
        CClock::SetGameClock(testClockHours, testClockMinutes, 0);
    if (testWeatherHeld)
        CWeather::ForceWeatherNow(testWeatherType);
    // task-6.125: scripts reset these multipliers too
    if (testDensityHeld) {
        CPopulation::PedDensityMultiplier = testDensityPeds / 100.0f;
        CCarCtrl::CarDensityMultiplier = testDensityCars / 100.0f;
    }
    // task-6.112: scripts reset the densities
    if (testTrafficOff) {
        CPopulation::PedDensityMultiplier = 0.0f;
        CCarCtrl::CarDensityMultiplier = 0.0f;
    }
    if (testInputCommand >= 0 && !ped &&
        testInput.steps[testInputCommand].command == PORT3DS_SCRIPT_BURN) {
        testInputCommand = -1;
        PortDiagEvent("test input: burn failed", "no player");
    }
    // task-6.128: damage also needs a player
    if (testInputCommand >= 0 && !ped &&
        testInput.steps[testInputCommand].command == PORT3DS_SCRIPT_DAMAGE) {
        testInputCommand = -1;
        PortDiagEvent("test input: damage failed", "no player");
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
            TestInputDamageStart(step);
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
        // task-6.130: class meter and effect switches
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
            // task-8.16: a labelled snap waits for streaming, then freezes
            if (PortRepeatable() && strcmp(step.label, "-") != 0) {
                testSnap = &step;
                testInputHold = true;
                testInputHoldStart = TestInputNow();
                testInputQuietSince = 0;
                break;
            }
            // task-8.16: superseded, shared report
            // if (strcmp(step.label, "-") != 0) {
            //     // task-7.15: superseded, no stated values
            //     // snprintf(detail, sizeof(detail), "%s clock=%02d:%02d weather=%d/%d far=%.0f", step.label,
            //     //          CClock::GetGameClockHours(), CClock::GetGameClockMinutes(), CWeather::OldWeatherType,
            //     //          CWeather::NewWeatherType, CTimeCycle::GetFarClip());
            //     size_t used = (size_t)snprintf(detail, sizeof(detail), "%s clock=%02d:%02d weather=%d/%d far=%.0f",
            //                                    step.label, CClock::GetGameClockHours(), CClock::GetGameClockMinutes(),
            //                                    CWeather::OldWeatherType, CWeather::NewWeatherType,
            //                                    CTimeCycle::GetFarClip());
            //     // want: clock/weather the script holds, - for none
            //     if (used < sizeof(detail)) {
            //         char clock[8] = "-";
            //         char weather[8] = "-";
            //         if (testClockHeld)
            //             snprintf(clock, sizeof(clock), "%02d:%02d", testClockHours, testClockMinutes);
            //         if (testWeatherHeld)
            //             snprintf(weather, sizeof(weather), "%d", testWeatherType);
            //         snprintf(detail + used, sizeof(detail) - used, " want=%s/%s", clock, weather);
            //     }
            //     PortDiagEvent("test input: snap", detail);
            // }
            // PortCountersSnap(step.label);
            // // task-6.62: linear memory at the snap
            // if (strcmp(step.label, "-") != 0)
            //     PortRenderLinearSnap(step.label);
            TestInputSnapReport(step);
            break;
        case PORT3DS_SCRIPT_NAME:
            // task-8.67: the step names its script
            snprintf(testInputName, sizeof(testInputName), "%s", step.label);
            PortDiagScreenTestName(testInputName, testInputStep == testInput.count - 1);
            break;
        case PORT3DS_SCRIPT_TIME:
            CClock::SetGameClock(step.args[0], step.args[1], 0);
            // task-7.15: held from here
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
            // task-61: toggle runtime visual effects for benchmarks
            bool on = step.args[1] != 0;
            PortVfxSetById(step.args[0], on);
            const char *name = Port3dsScriptVfxName(step.args[0]);
            snprintf(detail, sizeof(detail), "vfx %s %d", name ? name : "?", on ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_PAUSE: {
            // task-6.123: use the game's menu requests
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
        case PORT3DS_SCRIPT_QUIT:
            // task-5.13: the loop ends as on Home
            TestInputLocalLightClear();
            testIm2DLines = false;
            TestInputPostFxReset();
            exitReason = "Script";
            PortDiagEvent("exit requested", exitReason);
            RsGlobal.quit = TRUE;
            break;
        }
    }
    // task-7.16: one sweep move per frame
    if (testSweepStep >= 0 && !testInputHold && ped)
        TestInputSweepMove(ped);
    if (testBurnPlane)
        TestInputBurnMove();
    if (testDamageCar)
        TestInputDamageMove();
    if (!testInputHold)
        return;
    // task-8.16: superseded, wall clock
    // u64 now = osGetTime();
    u64 now = TestInputNow();
    // task-8.16: frozen snap, the game resumes after the frames
    if (testSnapFreeze) {
        // task-8.16: same random state every frozen frame
        CGeneral::SetRandomSeed(PortRepeatableSeed(1));
        // task-8.31: the line once frozen frames show
        if (testSnapLine && SNAP_FREEZE_FRAMES - testSnapFreeze == SNAP_LINE_FRAMES) {
            TestInputSnapLine(*testSnapLine);
            testSnapLine = NULL;
        }
        if (--testSnapFreeze == 0) {
            CTimer::m_CodePause = false;
            testInputHold = false;
            // task-8.66: resume at snap age zero
            testSnapFrames = 0;
        }
        return;
    }
    // task-8.66: age each frame outside freezes
    if (testSnapFrames >= 0)
        testSnapFrames++;
    int requests = CStreaming::GetNumberModelsRequested();
    if (requests)
        testInputQuietSince = 0;
    else if (!testInputQuietSince)
        testInputQuietSince = now;
    bool loaded = testInputQuietSince && now - testInputQuietSince >= WARP_QUIET_MS;
    if (!loaded && now - testInputHoldStart < WARP_TIMEOUT_MS)
        return;
    // task-8.16: snap logs when quiet, then freezes the game
    if (testSnap) {
        // task-8.31: superseded, line on the snap frame
        // TestInputSnapReport(*testSnap);
        // task-8.31: counters from the freeze, line later
        TestInputSnapCounters(*testSnap);
        testSnapLine = testSnap;
        testSnap = NULL;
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
    snprintf(detail, sizeof(detail), "%s after %llums requests=%d", loaded ? "loaded" : "timed out",
             (unsigned long long)(now - testInputHoldStart), requests);
    PortDiagEvent("test input: warp", detail);
}

}  // namespace

// task-8.66: expose frames since the freeze
int PortTestSnapFrames()
{
    return testSnapFrames;
}

// task-6.22: record last applied colour filter parameters
void PortPostEffectsNoteFilter(RwRGBA col1, RwRGBA col2)
{
    testLastFilterCol1 = col1;
    testLastFilterCol2 = col2;
    testLastFilterValid = true;
}

// task-6.15: scripted Im2D line, polyline and point draw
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

namespace {

// task-8.66: episode state and detail limit
bool thrownAbove[NUM_PEDS];
uint8 thrownGrounded[NUM_PEDS];
uint8 thrownReferences[NUM_PEDS];
unsigned thrownLines;

// task-8.66: describe a new airborne episode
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

// task-8.66: count airborne episodes near player
void PortThrownPedsUpdate()
{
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
            // task-8.66: query ground only when unstanding
            bool foundGround = false;
            const CVector &position = ped->GetPosition();
            float ground = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z, &foundGround, NULL);
            height = position.z - ground;
            above = foundGround && height > 1.6f;
        }
        // task-8.66: superseded
        // bool above = !ped->m_nPedFlags.bInVehicle && (speedSqr > 0.0256f || ped->m_vecMoveSpeed.z > 0.08f);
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
}

// task-7.8: name of the New 3DS control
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
// task-6.101: superseded, the setting had no effect
// void CGamma::setGamma(float, bool) {}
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
    // task-6.91: superseded, on every call
    // PortMakeUserDirectories();
    // PortPersistRecoverUserFiles();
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

// task-7.3: superseded non-persistent registry stubs.
// LONG ReadRegistryValue(const char *, void *, DWORD *, DWORD) { return -1; }
// LONG WriteRegistryString(const char *, const char *) { return -1; }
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
    // task-60: superseded
    // return NULL;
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
    // task-60: superseded
    // FrontEndMenuManager.OS_Language = LANG_ENGLISH;
    // FrontEndMenuManager.m_PrefsKeyboardLanguage = LANGUAGE_ENGLISH;
    // InitialiseLanguages(LANGUAGE_ENGLISH);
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
        exitReason = "Home";
        PortDiagEvent("exit requested", exitReason);
        RsGlobal.quit = TRUE;
        return;
    }
    hidScanInput();
    ScanNativeInput();
    // task-8.10: touch picks a lower screen page
    if (hidKeysDown() & KEY_TOUCH) {
        touchPosition touch;
        hidTouchRead(&touch);
        PortDiagScreenTouch(touch.px, touch.py);
    }
    // task-7.1: superseded Start exit.
    // if (hidKeysDown() & KEY_START) {
    //     exitReason = "Start";
    //     PortDiagEvent("exit requested", exitReason);
    //     RsGlobal.quit = TRUE;
    // }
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
    // task-7.9: superseded
    // Port3dsMapInput(nativeInput, &mapped);
    Port3dsInputState input = nativeInput;
    if (testInputActive)
        TestInputApply(&input);
    // task-49: superseded
    // Port3dsMapInput(input, &mapped);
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
    // task-6.21: A is Cross, the skip control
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
    // task-6.91: first stage of the start-up table
    PortStartupMark("system and data directory");
    bool firstRun = true;
    bool menuMemoryLogged = false;
    RwV2d pos;

    PortDiagScreenInit();
    PortDiagEvent("startup", "native citro3d");
    bool installedCia = DescribeSystem();
    if (!PortHeapGrantReport()) {
        PortHeapGrantHalt();
        return 1;
    }
    // task-56: superseded single-phase pre-RW texture conversion
    // if (!PortTexCacheGenerate()) {
    //     PortDiagEvent("clean exit", "Home");
    //     return 0;
    // }
    // PortMemoryInit();
    // if (!PortSelectDataDirectory(NULL, NULL)) {
    //     PortDiagEvent("startup failed", "data directory");
    //     return 1;
    // }
    PortMemoryInit();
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
        gfxExit();
        return 1;
    }
    // task-56: plan texture cache before RW; run conversion UI after rsCAMERASIZE
    PortTexCachePlanResult texCachePlan = PortTexCachePlan();
    if (texCachePlan == PORT_TEXCACHE_NEEDS_UI)
        PortTexCacheSetSuspended(true);
    // task-43: capture version, package mode, and 3dsx path
    PortUpdateInit(argc, argv, installedCia);
    // task-6.86: encoder benchmark, then the game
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
    // task-8.6: frame end without whole-heap flush
    bool flushExplicit = PortTestFlushExplicitRequested();
    if (flushExplicit)
        PortDiagEvent("test switch", "flush explicit");
    PortGpuSetExplicitFlush(flushExplicit);
    // task-6.53: grass per plant, or one draw per texture
    PortGrassMode grassMode = PORT_GRASS_RUNS;
    if (PortTestGrassPerPlantRequested()) {
        grassMode = PORT_GRASS_PER_PLANT;
        PortDiagEvent("test switch", "grass per plant");
    } else if (PortTestGrassGroupedRequested()) {
        grassMode = PORT_GRASS_GROUPS;
        PortDiagEvent("test switch", "grass grouped");
    } else if (PortTestGrassKeptRequested()) {
        // task-6.78: kept vertices, grass shader bend
        grassMode = PORT_GRASS_KEPT;
        PortDiagEvent("test switch", "grass kept");
    }
    PortGrassSetMode(grassMode);
    // task-6.46: world draw path switches
    bool drawCitro3d = PortTestDrawCitro3dRequested();
    if (drawCitro3d)
        PortDiagEvent("test switch", "draw citro3d");
    PortRenderSetDirectDraws(!drawCitro3d);
    testDrawCompare = PortTestDrawCompareRequested();
    if (testDrawCompare)
        PortDiagEvent("test switch", "draw compare");
    // task-6.69: Im2D path switches
    bool im2dImmediate = PortTestIm2DImmediateRequested();
    if (im2dImmediate)
        PortDiagEvent("test switch", "im2d immediate");
    PortRenderSetIm2DBuffer(!im2dImmediate);
    bool im2dCompare = PortTestIm2DCompareRequested();
    if (im2dCompare)
        PortDiagEvent("test switch", "im2d compare");
    PortRenderCompareIm2D(im2dCompare);
    testDrawCompare = testDrawCompare || im2dCompare;
    // task-6.99: command list parts, or compares of both
    // task-6.105: superseded, parts asked by a marker
    // bool commandParts = PortTestCommandPartsRequested();
    // if (commandParts)
    //     PortDiagEvent("test switch", "command parts");
    // PortRenderSetCommandParts(commandParts);
    // - parts by default; the marker sends it whole
    bool commandWhole = PortTestCommandWholeRequested();
    if (commandWhole)
        PortDiagEvent("test switch", "command whole");
    PortRenderSetCommandParts(!commandWhole);
    bool partsCompare = PortTestPartsCompareRequested();
    if (partsCompare)
        PortDiagEvent("test switch", "parts compare");
    PortRenderCompareParts(partsCompare);
    testDrawCompare = testDrawCompare || partsCompare;
    // task-6.34: streaming as before the bound
    bool streamLegacy = PortTestStreamLegacyRequested();
    if (streamLegacy)
        PortDiagEvent("test switch", "stream legacy");
    PortStreamSetLegacy(streamLegacy);
    // task-6.70: draw cost lines from whole nodes
    bool drawCostWhole = PortTestDrawCostWholeRequested();
    if (drawCostWhole)
        PortDiagEvent("test switch", "draw cost whole");
    PortCountersSetWholeNodes(drawCostWhole);
    // task-8.16: fixed seeds, frame step and streaming
    bool repeatable = PortTestRepeatableRequested();
    if (repeatable)
        PortDiagEvent("test switch", "repeatable");
    PortRepeatableSet(repeatable);
    // task-6.91: vendor logos only with the marker
    // - decision-22
    bool pcLogos = PortPcLogosRequested();
    if (pcLogos)
        PortDiagEvent("test switch", "pc logos");
    // task-8.33: set by a new game's load
    bool repeatableStart = false;
    // task-8.7: optional draw distance scale
    char drawDistanceFile[32];
    bool drawDistanceFound = PortReadDrawDistanceFile(drawDistanceFile, sizeof(drawDistanceFile)) >= 0;
    PortDrawDistanceLoad(drawDistanceFound ? drawDistanceFile : NULL);
    // task-6.40: superseded, both scales together
    // char drawDistanceText[48];
    // PortDrawDistanceDescribe(drawDistanceText, sizeof(drawDistanceText));
    // PortDiagEvent("draw distance", drawDistanceText);
    // PortDiagScreenDrawDistance(drawDistanceText);
    // task-6.40: optional vehicle low-detail scale
    char vehicleLodFile[32];
    bool vehicleLodFound = PortReadVehicleLodFile(vehicleLodFile, sizeof(vehicleLodFile)) >= 0;
    PortVehicleLodLoad(vehicleLodFound ? vehicleLodFile : NULL);
    DescribeScales(true);
    // task-6.79: wheels of low-detail vehicles, as on PC
    bool farWheels = PortTestVehicleFarWheelsRequested();
    if (farWheels)
        PortDiagEvent("test switch", "vehicle far wheels");
    PortVehicleLodSetFarWheels(farWheels);
    // task-6.83: wheels apart, as before
    bool wheelsApart = PortTestVehicleWheelsApartRequested();
    if (wheelsApart)
        PortDiagEvent("test switch", "vehicle wheels apart");
    PortVehicleLodSetWheelSets(!wheelsApart);
    // task-6.97: and the world program before them
    PortRenderSetWorldApart(wheelsApart);
    // task-6.88: two callers' lines every second frame
    bool linesHalfRate = PortTestLinesHalfRateRequested();
    if (linesHalfRate)
        PortDiagEvent("test switch", "lines half rate");
    PortLinesHalfRateSet(linesHalfRate);
    PortStartupMark("rsINITIALIZE");
    if (RsEventHandler(rsINITIALIZE, NULL) == rsEVENTERROR) {
        PortDiagFailure("startup initialize", "rsINITIALIZE", 0);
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
        return 1;
    }

    PortStartupMark("settings and controls");
    // task-5.15: superseded, the renderer keeps the lower screen
    // PortDiagScreenReset();
    PortMemorySnapshot("renderer");
    RwRect rect = {0, 0, RsGlobal.screenWidth, RsGlobal.screenHeight};
    RsEventHandler(rsCAMERASIZE, &rect);
    // task-56: run texture conversion or notice in native GTA SA UI
    if (texCachePlan == PORT_TEXCACHE_NEEDS_UI) {
        bool texCacheOk = PortTexCacheRun();
        PortTexCacheSetSuspended(false);
        if (!texCacheOk) {
            RsEventHandler(rsRWTERMINATE, NULL);
            RsEventHandler(rsTERMINATE, NULL);
            CMemoryMgr::Shutdown();
            PortDiagEvent("clean exit", "Home");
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
            if (!IsForeground()) {
                memset(&inputChordState, 0, sizeof(inputChordState));
                Sleep(100);
                continue;
            }

            switch (gGameState) {
            case GS_START_UP:
                // task-47: superseded
                // // task-6.91: the logos only with pc-logos
                // // - decision-22; the title loads loadscs.txd
                // if (pcLogos) {
                //     PortStartupMark("logo 1 splashes");
                //     CLoadingScreen::LoadSplashes(true, false);
                //     PortStartupMark("logo 1 fades");
                //     CLoadingScreen::Init(true, true);
                //     CLoadingScreen::DoPCTitleFadeIn();
                //     CLoadingScreen::DoPCTitleFadeOut();
                //     CLoadingScreen::Shutdown(false);
                //     PortStartupMark("logo 2 splashes");
                //     CLoadingScreen::LoadSplashes(true, true);
                //     PortStartupMark("logo 2 fades");
                //     CLoadingScreen::Init(true, true);
                //     CLoadingScreen::DoPCTitleFadeIn();
                //     CLoadingScreen::DoPCTitleFadeOut();
                //     CLoadingScreen::Shutdown(false);
                // }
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
                if (!CGame::InitialiseEssentialsAfterRW())
                    RsGlobal.quit = TRUE;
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
                // task-43: background check only in interactive menu
                if (!testNewGame)
                    PortUpdateStartBackgroundCheck();
                break;
            case GS_FRONTEND:
                RsEventHandler(rsFRONTENDIDLE, NULL);
                if (!menuMemoryLogged) {
                    PortMemorySnapshot("menu");
                    menuMemoryLogged = true;
                    // task-43: mock UI jump straight into update screen
                    if (PortUpdateConsumeAutoOpen()) {
                        aScreens[SCR_UPDATE].m_nParentScreen = SCR_MAINMENU;
                        aScreens[SCR_UPDATE].m_nParentOption = 0;
                        FrontEndMenuManager.SwitchToNewScreen(SCR_UPDATE);
                    }
                }
                // task-6.1: superseded automatic frontend exit.
                // FrontEndMenuManager.m_field5c = false;
                // CTimer::EndUserPause();
                // gamma.setGamma(FrontEndMenuManager.m_field3c / BRIGHTNESS_GAMMA_SCALE, true);
                if (testNewGame && FrontEndMenuManager.m_field5c) {
                    // task-6.9: marker file leaves the menu
                    FrontEndMenuManager.m_field5c = false;
                    // task-6.13: as SwitchMenuOnAndOff releases them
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
                // task-43: free network services before gameplay starts
                PortUpdateShutdown();
                PortStartupMark("loading tune");
                AudioEngine.StartLoadingTune();
                // task-56: top-screen GTA SA loading and collision cache progress
                PortLoadProgressBegin();
                InitialiseGame();
                PortLoadProgressEnd();
                gGameState = GS_PLAYING_GAME;
                PortDiagEvent("state", "GS_PLAYING_GAME");
                PortMemorySnapshot("playing");
                FrontEndMenuManager.m_MainMenu = false;
                PortStartupMark("audio after loading");
                AudioEngine.InitialisePostLoading();
                PortStartupMark("intro to control");
                repeatableStart = PortRepeatable();
                break;
            case GS_PLAYING_GAME:
                // task-8.33: repeatable play starts from fixed state
                // - first frame of the game: generator seeded
                // - snap counters restart, the load's presents left out
                // - the population forms later, before player control
                if (repeatableStart) {
                    repeatableStart = false;
                    CGeneral::SetRandomSeed(PortRepeatableSeed(2));
                    PortCountersSnap("-");
                }
                if (testSkip)
                    TestSkipUpdate();
                StartupControlUpdate();
                // task-7.13: scripted warps and snaps
                if (testInputActive)
                    TestInputCommandUpdate();
                // task-6.46: frozen frames after control
                if (testDrawCompare && testControlLogged)
                    DrawCompareUpdate();
                RsEventHandler(rsIDLE, (void *)TRUE);
                // task-8.58: the frame's script lines to the worker
                if (testInputActive)
                    PortDiagPoll();
                // task-6.31: player position for the counters
                if (FindPlayerPed()) {
                    CVector place = FindPlayerCoors();
                    PortCountersPlace(place.x, place.y, place.z);
                }
                break;
            }
            // task-8.5: screen redraw counts as diagnostics
            unsigned long long diagnostics = PortCountersNow();
            PortDiagScreenFrame(frameStartNs);
            PortCountersAdd(PORT_COST_DIAGNOSTICS, diagnostics);
            PortCountersFrameEnd();
        }

        FrontEndMenuManager.UnloadTextures();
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

    // task-43: stop any updater worker before teardown
    PortUpdateShutdown();
    // task-6.19: unlink fixture lights before world teardown
    TestInputLocalLightClear();
    if (gGameState == GS_PLAYING_GAME)
        CGame::Shutdown();
    if (gGameState > GS_INIT_ONCE)
        AudioEngine.Shutdown();
    RsEventHandler(rsRWTERMINATE, NULL);
    RsEventHandler(rsTERMINATE, NULL);
    PortMemorySnapshot("shutdown");
    CMemoryMgr::Shutdown();
    PortDiagEvent(exitReason ? "clean exit" : "shutdown", exitReason ? exitReason : "game");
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
