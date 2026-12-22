#ifdef GTASA_3DS_TEST_HARNESS

#include <3ds.h>

#include <rwcore.h>
#include <rwplcore.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "bottom_ui_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "draw_distance_3ds.h"
#include "draw_passes_3ds.h"
#include "frame_limit_3ds.h"
#include "fs_objects_3ds.h"
#include "frontend_3ds.h"
#include "fx_fill_3ds.h"
#ifdef GTASA_3DS_COLL_SELECT_CHECK
#include "coll_select_3ds.h"
#endif
#ifdef GTASA_3DS_GARAGE_CHECK
#include "garage_reach_3ds.h"
#endif
#include "grass_3ds.h"
#include "gyro_3ds.h"
#include "input_3ds.h"
#include "input_script_3ds.h"
#include "lines_rate_3ds.h"
#include "local_light_cleanup_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "paths_public_3ds.h"
#include "population_tally_3ds.h"
#include "render_3ds.h"
#include "repeatable_3ds.h"
#include "shot_writer_3ds.h"
#include "sound_dump_3ds.h"
#include "startup_3ds.h"
#include "stream_counters_3ds.h"
#include "sweep_ground_3ds.h"
#include "test_harness_3ds.h"
#include "texcache_reader_3ds.h"
#include "update_stage_3ds.h"
#include "vehicle_batch_3ds.h"
#include "vehicle_lod_3ds.h"
#include "vertex_path_3ds.h"
#include "vfx_settings_3ds.h"
#include "view_aspect_3ds.h"
#include "Audio/AudioEngine.h"
#include "Audio/audiozones.h"
#include "Animation/CutsceneMgr.h"
#include "Clothes/ClothesBuilder.h"
#include "Clothes/clothes.h"
#include "Collision/ColPoint.h"
#include "Collision/ColTriangle.h"
#include "Collision/Collision.h"
#include "Control/carctrl.h"
#include "Control/cheat.h"
#include "Control/commands.h"
#include "Control/entryexits.h"
#include "Control/pathfind.h"
#include "Control/roadblocks.h"
#include "Control/script.h"
#include "Core/Camera.h"
#include "Core/Clock.h"
#include "Core/Directory.h"
#include "Core/FileMgr.h"
#include "Core/Fire.h"
#include "Core/Game.h"
#include "Core/General.h"
#include "Core/ModelIds.h"
#include "Core/Pad.h"
#include "Core/Pools.h"
#include "Core/Stats.h"
#include "Core/TimeCycle.h"
#include "Core/Timer.h"
#include "Core/Wanted.h"
#include "Core/World.h"
#include "Core/player.h"
#include "Core/user.h"
#include "Effects/fxManager.h"
#include "Effects/fxSystem.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Radar.h"
#include "FrontEnd/hud.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Peds/CivilianPed.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Peds/copped.h"
#include "Peds/population.h"
#include "Renderer/Lines.h"
#include "Renderer/PostEffects.h"
#include "Renderer/Streaming.h"
#include "Renderer/font.h"
#include "Renderer/sprite2d.h"
#include "Renderer/weather.h"
#include "RwStuff/handy.h"
#include "RwStuff/setup.h"
#include "SaveLoad/GenericGameStorage.h"
#include "SaveLoad/pcsave.h"
#include "Task/TaskBasic.h"
#include "Task/TaskCarAccessories.h"
#include "Text/messages.h"
#include "Vehicles/Automobile.h"
#include "Vehicles/Bike.h"
#include "Vehicles/Heli.h"
#include "Vehicles/Planes.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/train.h"
#include "Weapons/ProjectileInfo.h"
#include "Weapons/Weapon.h"
#include "Weapons/WeaponEffects.h"
#include "Weapons/WeaponInfo.h"
#include "skeleton/skeleton.h"

// Track nodes and their counts for each track, defined with the trains.
extern CTrainNode *pTrackNodes[TTYPE_NUMBEROFTHEM];
extern Int32 NumTrackNodes[TTYPE_NUMBEROFTHEM];

namespace {

bool testNewGame;
bool repeatableStart;
bool testSkip;
bool testSkipPress;
// Heap left free before every frame by heapfill, or -1.
int testHeapKeepBytes = -1;
// Set by a script that keeps cutscenes and scripted scenes playing.
bool testCutscenesKept;
// Name and last timer value of the kept cutscene now playing.
char testCutsceneKeptName[CUTSCENE_NAME_LENGTH + 1];
uint32 testCutsceneKeptTime;
// Cutscene that a script plays by name: its stage, name and interior area.
enum { TEST_CUT_IDLE, TEST_CUT_FADING, TEST_CUT_LOADING, TEST_CUT_PLAYING, TEST_CUT_ENDING };
int testCutStage;
char testCutName[CUTSCENE_NAME_LENGTH];
int testCutArea;
// Area that was visible before it, given back at its end.
int testCutAreaBefore;
// Frames left for it to load before the harness gives it up.
int testCutLoadFrames;
const int TEST_CUT_LOAD_FRAMES = 1800;
// Seconds of the fades around it, the length most missions use.
const float TEST_CUT_FADE = 1.0f;
static_assert(PORT3DS_CUTSCENE_NAME == CUTSCENE_NAME_LENGTH, "a cutscene step holds any cutscene name");
static_assert(PORT3DS_CUTSCENE_AREA_MAX == MAX_VISIBLE_AREAS - 1, "a cutscene step names any interior area");
// Autoplay of the rhythm challenges, with the percentage of cues it leaves out:
// - beats are numbered from the start of the track, and handled up to the last one
// - the score at a press tells afterwards whether the challenge accepted it
bool testRhythmOn, testRhythmPlaying, testRhythmPressed;
int testRhythmMiss;
int testRhythmLast, testRhythmBeat, testRhythmCue, testRhythmAt, testRhythmGap, testRhythmBefore;
int testRhythmScore;
int testRhythmCues, testRhythmHits, testRhythmRefused, testRhythmWithheld, testRhythmLate;
// Text keys of the score counters that the challenges show while they take presses.
const char *const testRhythmCounters[] = {"LOWR1", "DNC_001"};
// Set while a script hides the top screen HUD and help texts.
bool testHudHidden;
// Set while the texts of the top screen are left out as well.
bool testTextsHidden;
// Set while the help box and a script's own drawing are left out too.
bool testOverlaysHidden;
// The game's script switches as they stood before, put back afterwards.
bool testHudInfo, testHudRadarOff, testHudAreaOff, testHudVehicleOff, testHudMarkers;
// Slot index of the saved game a script starts from, or -1 for a new game.
int testLoadSlot = -1;
bool testLoadAsked;
// Set for the whole run of such a script: no saved game is written or deleted.
bool testSavesRefused;
// Size and hash of the saved game's file as it was loaded.
uint32 testLoadBytes, testLoadHash;
static_assert(PORT3DS_SAVE_SLOTS == NUM_SAVE_SLOTS, "loadsave names every save slot");
bool testCutsceneLogged;
bool testControlLogged;
int testControlFrames;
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
// Step of the cue on the top screen, or -1; its text is printed even while texts are hidden.
int testCueStep = -1;
bool testCueDrawing;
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
// Scripted bottom-screen touch, and its state one frame earlier.
bool testTouchHeld;
bool testTouchWasHeld;
int testTouchX;
int testTouchY;
// Scripted bottom-screen and top-HUD mode overrides (-1 uses persisted menu settings).
int testBottomScreenOverride = -1;
int testTopHudOverride = -1;
// Script input uses the default layout until a remap command selects the stored one.
bool testStoredLayout;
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
// Highest wanted level the script allows while it holds the minimum.
int testWantedMax = WANTED_LEVEL6;
// No wanted level is allowed while this is set.
bool testWantedClean;
// Active police helicopters spawned by the scripted helis command.
enum { TEST_MAX_HELIS = 4 };
CHeli *testHelis[TEST_MAX_HELIS];
// Scripted cannon aiming at police helicopters through the pad:
// - one candidate slot per helicopter, health kept to count hits
// - shot times on the game clock, geometry counted per aimed frame
enum { TEST_AIM_MAX = 8 };
struct TestAimHeli
{
    CHeli *heli;
    float health;
    bool down;
};
bool testAimOn;
TestAimHeli testAimHelis[TEST_AIM_MAX];
CHeli *testAimTarget;
Port3dsAimSolution testAimSolution;
float testAimYawError, testAimElevationError;
// Wanted camera turn rates in degrees per second, their trims, and the camera angles last seen:
// - peak keeps the fastest measured sideways turn while aiming
bool testAimCameraSeen;
float testAimYawRate, testAimElevationRate, testAimYawTrim, testAimElevationTrim;
float testAimCameraYaw, testAimCameraElevation;
float testAimYawPeak, testAimElevationPeak;
// Measured frames, and those turning sideways faster than this share of the limit.
int testAimTurns, testAimFastTurns;
const float AIM_FAST_SHARE = 1.25f;
// Target angles and gun errors as they stood when fire was pressed.
Port3dsAimSolution testAimPressSolution;
float testAimPressYawError, testAimPressElevationError;
uint32 testAimLastShot;
int testAimPressFrames;
int testAimShots, testAimHits, testAimKills;
int testAimFrames, testAimInRange, testAimReachable, testAimAligned;
float testAimNeedMin, testAimNeedMax, testAimGunMax;
// Camera pitch cap of the scripted aim, and what stood above it:
// - spells and seconds in which the followed helicopter needed a higher pitch
// - the highest camera pitch measured while the aim steered
float testAimTilt = PORT3DS_AIM_TILT_DEFAULT;
bool testAimAboveNow;
int testAimAboveSpells;
float testAimAboveSeconds, testAimAboveSpell, testAimAboveLongest;
float testAimPitchPeak;
// Gun elevation in degrees held while no target is followed.
const float AIM_REST_ELEVATION = 8.0f;
const uint32 AIM_RELOAD_MS = 850;
const uint32 AIM_HIT_WINDOW_MS = 1500;
const int AIM_PRESS_FRAMES = 2;
// Smaller health losses come from other gunfire, not the cannon.
const float AIM_HIT_HEALTH = 20.0f;
// Scripted plane aiming: firing range in metres, 0 when off, the plane followed and the missile presses:
// - watched planes keep their health, so each loss is logged once
int testJetRange;
CVehicle *testJetTarget;
int testJetPressFrames;
uint32 testJetPressed, testJetLogged;
// Active fly step or -1, the place it started from, and whether its point is passed.
int testFlyStep = -1;
float testFlyStartX, testFlyStartY;
bool testFlyPassed;
uint32 testFlyLogged;
struct TestJet
{
    CVehicle *plane;
    float health;
    int state;
};
enum { TEST_JET_MAX = 8 };
// A plane without health falls burning, and a further hit or the ground breaks it up.
enum { TEST_JET_FLYING, TEST_JET_FALLING, TEST_JET_BROKEN };
TestJet testJets[TEST_JET_MAX];
bool testJetMissiles[MAX_PROJECTILES];
int testJetShots, testJetHits, testJetKills;
// Metres each degree off the nose counts for when choosing between planes.
const float JET_TURN_WEIGHT = 1.0f;
const float JET_KEEP_BONUS = 60.0f;
const int JET_PRESS_FRAMES = 2;
const uint32 JET_PRESS_GAP_MS = 1100;
// Degrees off the nose within which a missile is fired, so that the hit stays in view.
const float JET_FIRE_ANGLE = 20.0f;
const uint32 JET_LOG_MS = 500;
const uint32 FLY_LOG_MS = 1000;
// Share of the bearing that a scripted flight banks for, which keeps its turns calm.
const float FLY_TURN_SHARE = 0.4f;
// Height in metres below which the nose is kept above the horizon.
const float JET_FLOOR_HEIGHT = 40.0f;
const float JET_FLOOR_CLIMB = 8.0f;
// Watched main.scm variables with the value last logged, and the wait step running.
struct TestMissionVar
{
    bool local;
    int index;
    Int32 value;
};
enum { TEST_MISSION_VARS = 8 };
TestMissionVar testMissionVars[TEST_MISSION_VARS];
int testMissionVarCount;
// Scripted driving state:
// - step being driven, its start point, and the finished step awaiting its log
// - leg totals run from the first drive step to one marked as a leg end
int testDriveStep = -1;
int testDriveDone = -1;
bool testDriveOwnsTank;
bool testDriveLegOpen;
float testDriveStartX, testDriveStartY, testDriveLastX, testDriveLastY;
float testDriveLegMetres;
uint32 testDriveLegStart;
int testDriveLegs, testDriveStalls;
// Sideways shift of the driven line after a stall, held for a few seconds.
float testDriveOffset;
unsigned testDriveOffsetUntil;
const float DRIVE_OFFSET_METRES = 2.5f;
const unsigned DRIVE_OFFSET_MS = 6000;
// Scripted chase of a moving vehicle by pad input:
// - its step, the target and the trail it leaves, and the passenger's shots since the start
int testChaseStep = -1;
CVehicle *testChaseTarget;
Port3dsChaseTrail testChaseTrail;
uint32 testChaseLogged;
CPed *testChaseGunner;
uint32 testChaseShotTimer;
int testChaseShots;
const uint32 CHASE_LOG_MS = 1000;
// A driven boat is steered by the heading it swings to within this time.
const float DRIVE_BOAT_LEAD_SECONDS = 0.6f;
// Lengths of the last driven line added past its end for a halt.
const float HALT_LINE_SCALE = 4.0f;
// Road samples of the driven tank, from the wheels' ground and the traffic lanes:
// - a sample is off when a wheel touches ground that is no road surface
// - or when the tank's centre leaves the lanes of every road nearby
const uint32 ROAD_SAMPLE_MS = 250;
const uint32 ROAD_LINE_MS = 2000;
const float ROAD_SEARCH_RANGE = 60.0f;
uint32 testRoadSampled, testRoadLogged;
bool testRoadOffNow;
int testRoadSamples, testRoadOff;
float testRoadWorst;
// Camera lead over the target's relative motion, in simulation time steps.
const float AIM_LEAD_STEPS = 15.0f;
// Scripted roadblocks waiting for ground near the player, and their engine slots.
enum { TEST_ROADBLOCK_MAX = 8, TEST_ROADBLOCK_CARS = 24 };
struct TestRoadBlock
{
    float x1, y1, x2, y2;
    int slot;
    bool armed;
    // Created on this pass; it comes back only after the player has left its range.
    bool used;
};
TestRoadBlock testRoadBlocks[TEST_ROADBLOCK_MAX];
int testRoadBlockCount;
CVehicle *testRoadBlockCars[TEST_ROADBLOCK_CARS];
int testRoadBlockCarCount;
int testRoadBlocksScript, testRoadBlocksDynamic, testRoadBlocksSwat, testRoadBlocksFbi, testRoadBlocksArmy;
int testRoadBlockCrew;
bool testRoadBlockWatch;
const float ROADBLOCK_REGISTER_RANGE = 140.0f;
const float ROADBLOCK_MATCH_RANGE = 25.0f;
// Vehicles left unresolved by the frame's collision passes, counted per kind of pair:
// - a crew flag marks a roadblock vehicle whose officers are not placed yet
enum { TEST_STUCK_PAIRS = 16, TEST_STUCK_LINES = 4 };
struct TestStuckPair
{
    int model, other;
    bool crewDue, otherCrewDue;
    int frames;
    float x, y, distance;
};
TestStuckPair testStuckPairs[TEST_STUCK_PAIRS];
int testStuckPairCount;
int testStuckFrames, testStuckBodies;
// Active fire-visibility fixture smoke emitters, script fires, and player-burn state.
enum
{
    TEST_FIRE_SMOKE_COUNT = 4,
    TEST_FIRE_COUNT = 4,
};
FxSystem_c *testFireSmoke[TEST_FIRE_SMOKE_COUNT];
Int32 testFireIds[TEST_FIRE_COUNT] = {-1, -1, -1, -1};
// Weapon lock-on fixture: a pedestrian to lock on, saved gyro settings, and the watched camera.
CPed *testLockPed;
bool testLockWatch;
bool testLockHeld;
int testLockFrames;
int testLockSavedMode, testLockSavedBreak;
uint32 testLockStart, testLockLineTime;
float testLockYaw, testLockPitch, testLockStep;
const float LOCK_TEST_DISTANCE = 7.0f;
const int LOCK_TEST_AMMO = 200;
const uint32 LOCK_AIM_DELAY_MS = 2000;
// Each frame after a change is logged, then one line in every half second.
const int LOCK_LOG_FRAMES = 10;
const uint32 LOCK_LOG_MS = 500;
// Gyro aiming switched by script, and the time of the last line about the gun.
bool testGyroAimWatch;
int testGyroAimSavedMode;
uint32 testGyroAimLogged;
const uint32 GYRO_AIM_LOG_MS = 500;
bool testFireCorridorActive;
bool testFireCjBurn;
// Minimum player health held by the scripted health command, 0 when released.
int testHealthHold;
CAutomobile *testCarFires[PORT3DS_CAR_FIRES_MAX];
Int32 testCarFireIds[PORT3DS_CAR_FIRES_MAX];
// Gallery saving forced on until the scripted photo is written.
bool testPhotoForced;
// Bytecode of the script that launches a mission: launch, mission index, terminate.
UInt8 testMissionCode[7];
// Key code the mission scripts see held during this frame, 0 for none.
int testMissionKey;
// Dialogue sound playing in each speech slot of the mission scripts, -1 for none.
int testSpeech[NUM_MISSION_DIALOGUE_SLOTS] = {-1, -1};
// First mission local after the timers, by convention the mission's stage and goal.
enum { TEST_MISSION_FIRST_LOCAL = 34 };
// Pending snap waiting for streaming to settle and remaining freeze frames.
const Port3dsScriptStep *testSnap;
int testSnapFreeze;
const int SNAP_FREEZE_FRAMES = 150;
// Deferred snap log line emitted after frozen frames settle to avoid first-frame variance.
const Port3dsScriptStep *testSnapLine;
const int SNAP_LINE_FRAMES = 2;
// Frame counter elapsed since the last snap freeze ended.
int testSnapFrames = -1;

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
    // A kept cutscene is logged at its start and again, with its length, at its end.
    if (cutscene && testCutscenesKept && !testCutsceneKeptName[0]) {
        snprintf(testCutsceneKeptName, sizeof(testCutsceneKeptName), "%.*s", CUTSCENE_NAME_LENGTH,
                 CCutsceneMgr::GetCutsceneName());
        PortDiagEvent("test switch: kept cutscene", testCutsceneKeptName);
    }
    if (cutscene) {
        testCutsceneKeptTime = CCutsceneMgr::GetCutsceneTimeInMilleseconds();
    } else if (testCutsceneKeptName[0]) {
        char detail[48];
        snprintf(detail, sizeof(detail), "%s after %u ms%s", testCutsceneKeptName, (unsigned)testCutsceneKeptTime,
                 CCutsceneMgr::WasCutsceneSkipped() ? " skipped" : "");
        PortDiagEvent("test switch: cutscene over", detail);
        testCutsceneKeptName[0] = '\0';
    }

    CRunningScript *scripted = PortScriptedCutsceneScript();
    if (testScript && (scripted != testScript || testScript->EndOfScriptedCutscenePC != testScriptEnd)) {
        PortDiagEvent(testCutscenesKept ? "test switch: scripted cutscene over in"
                                        : "test switch: skipped scripted cutscene in",
                      testScript->ScriptName);
        testScript = NULL;
    }
    if (scripted && !testScript) {
        testScript = scripted;
        testScriptEnd = scripted->EndOfScriptedCutscenePC;
        if (testCutscenesKept)
            PortDiagEvent("test switch: kept scripted cutscene in", scripted->ScriptName);
    }

    bool disabled = CPad::GetPad(0)->IsDisabled();
    bool skippable = cutscene || scripted ||
                     (!testControlLogged && !CTheScripts::bMiniGameInProgress && TheCamera.m_WideScreenOn && disabled);
    // A press needs a release first
    testSkipPress = skippable && !testCutscenesKept && !testSkipPress;

    // The script starts behind a dark screen
    bool control = !skippable && !CCutsceneMgr::IsCutsceneProcessing() && !disabled &&
                   TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN &&
                   CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed();
    testControlFrames = control ? testControlFrames + 1 : 0;
    if (testControlFrames == PORT_CONTROL_FRAMES && !testControlLogged) {
        // Emit startup table before control marker because the burst can trigger log rotation.
        if (PortStartupOpen())
            PortStartupReport();
        PortDiagEvent("test switch", "player control");
        testControlLogged = true;
        testInputActive = testInputLoaded;
        if (testInputActive)
            PortResetInputChordState();
        // Flush scripted step log lines asynchronously via the diagnostic log worker.
        PortDiagScriptLines(testInputActive);
        PortCountersOrigin();
        testInputLast = CTimer::GetCurrentTimeInPauseMode();
        testInputClock = 0;
        testInputStep = -1;
    }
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
    snprintf(detail, sizeof(detail),
             "localight type=%d slot=%d radius=%d ties=%d current=%d atomic=%d aties=%d world=%d sphere=%.1f,%.1f,%.1f/%.1f",
             step.args[0], slot, step.args[4], ties, RWSRCGLOBAL(curWorld) == Scene.world, testLocalAtomic != NULL,
             atomicTies, testLocalAtomic && RpAtomicGetWorld(testLocalAtomic) == Scene.world,
             sphere ? sphere->center.x : 0.0f, sphere ? sphere->center.y : 0.0f, sphere ? sphere->center.z : 0.0f,
             sphere ? sphere->radius : 0.0f);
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

// Put back the player's gallery setting after a forced scripted photo.
void TestInputPhotoRestore()
{
    if (testPhotoForced)
        FrontEndMenuManager.m_PrefsSavePhotosToGallery = false;
    testPhotoForced = false;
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

// Forget the chased vehicle, its trail and the counted shots.
void TestInputChaseEnd()
{
    if (testChaseTarget && CPools::GetVehiclePool().IsValidPtr(testChaseTarget))
        testChaseTarget->CleanUpOldReference((CEntity **)&testChaseTarget);
    testChaseStep = -1;
    testChaseTarget = NULL;
    testChaseGunner = NULL;
    testChaseShots = 0;
    testChaseLogged = 0;
    memset(&testChaseTrail, 0, sizeof(testChaseTrail));
}

// Clear scripted aiming, driving and roadblock state with their counters.
void TestInputStripReset()
{
    testAimOn = false;
    memset(testAimHelis, 0, sizeof(testAimHelis));
    testAimTarget = NULL;
    testAimPressFrames = 0;
    testAimShots = testAimHits = testAimKills = 0;
    testAimFrames = testAimInRange = testAimReachable = testAimAligned = 0;
    testAimCameraSeen = false;
    testAimYawPeak = testAimElevationPeak = 0.0f;
    testAimTurns = testAimFastTurns = 0;
    testAimNeedMin = 90.0f;
    testAimNeedMax = testAimGunMax = -90.0f;
    testAimTilt = PORT3DS_AIM_TILT_DEFAULT;
    testAimAboveNow = false;
    testAimAboveSpells = 0;
    testAimAboveSeconds = testAimAboveLongest = 0.0f;
    testAimPitchPeak = -90.0f;
    testDriveStep = testDriveDone = -1;
    TestInputChaseEnd();
    testDriveOwnsTank = testDriveLegOpen = false;
    testDriveLegs = testDriveStalls = 0;
    testDriveOffset = 0.0f;
    testDriveOffsetUntil = 0;
    testRoadSampled = testRoadLogged = 0;
    testRoadOffNow = false;
    testRoadSamples = testRoadOff = 0;
    testRoadWorst = -100.0f;
    testRoadBlockCount = testRoadBlockCarCount = 0;
    testRoadBlocksScript = testRoadBlocksDynamic = testRoadBlocksSwat = testRoadBlocksFbi = testRoadBlocksArmy = 0;
    testRoadBlockCrew = 0;
    testRoadBlockWatch = false;
    testStuckPairCount = testStuckFrames = testStuckBodies = 0;
    testJetRange = 0;
    testJetTarget = NULL;
    testJetPressFrames = 0;
    testJetPressed = testJetLogged = 0;
    testFlyStep = -1;
    testFlyPassed = false;
    memset(testJets, 0, sizeof(testJets));
    memset(testJetMissiles, 0, sizeof(testJetMissiles));
    testJetShots = testJetHits = testJetKills = 0;
    testMissionVarCount = 0;
}

// Remove the lock-on fixture and give the player's gyro settings back.
void TestInputLockClear()
{
    PortGyroInjectRate(0, 0, 0);
    if (testLockPed) {
        CPed *target = testLockPed;
        target->CleanUpOldReference((CEntity **)&testLockPed);
        testLockPed = NULL;
        CTheScripts::RemoveThisPed(target);
    }
    if (testLockWatch) {
        PortGyroSetMode(testLockSavedMode);
        PortGyroSetLockBreak(testLockSavedBreak);
    }
    testLockWatch = false;
}

// Give the player's gyro aiming setting back.
void TestInputGyroAimClear()
{
    if (testGyroAimWatch)
        PortGyroSetMode(testGyroAimSavedMode);
    testGyroAimWatch = false;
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
    testTouchHeld = false;
    testBottomScreenOverride = -1;
    testTopHudOverride = -1;
    testStoredLayout = false;
    testDamageModel = MODEL_ADMIRAL;
    testBikeStep = NULL;
    testBike = NULL;
    testSweepVehicle = false;
    testWantedLevel = -1;
    memset(testHelis, 0, sizeof(testHelis));
    TestInputStripReset();
    for (int i = 0; i < TEST_FIRE_SMOKE_COUNT; i++)
        testFireSmoke[i] = NULL;
    for (int i = 0; i < TEST_FIRE_COUNT; i++)
        testFireIds[i] = -1;
    testFireCorridorActive = false;
    testFireCjBurn = false;
    testHealthHold = 0;
    testLockPed = NULL;
    testLockWatch = false;
    testGyroAimWatch = false;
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
    // A script that starts from a saved game keeps every saved game as it is.
    if (testInput.count && testInput.steps[0].command == PORT3DS_SCRIPT_LOAD_SAVE) {
        testLoadSlot = testInput.steps[0].args[0] - 1;
        testSavesRefused = true;
        PortDiagEvent("test switch", "saved games read-only");
    }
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
             "x=%d sq=%d tr=%d ci=%d r1=%d menu=%d,%d screen=%d,%d",
             step, elapsed, (unsigned)CTimer::m_FrameCounter, position.x, position.y, position.z, heading, camera, pitch,
             vehicle ? (int)vehicle->GetModelIndex() : -1, speed, pad.LeftStickX, pad.LeftStickY, pad.RightStickX,
             pad.RightStickY, pad.ButtonCross, pad.ButtonSquare, pad.ButtonTriangle, pad.ButtonCircle,
             pad.RightShoulder1, FrontEndMenuManager.m_field5c ? 1 : 0, FrontEndMenuManager.CurrentOption,
             (int)FrontEndMenuManager.PortCurrentScreen(), (int)FrontEndMenuManager.RedefiningControls);
    PortDiagEvent("test input: step", detail);
}

// Return the player's Rhino, or NULL in any other vehicle or on foot.
CAutomobile *TestInputPlayerRhino()
{
    CVehicle *vehicle = FindPlayerVehicle();
    return vehicle && vehicle->GetModelIndex() == MODEL_RHINO ? (CAutomobile *)vehicle : NULL;
}

// Return true for a helicopter of the given model that has not been brought down.
bool TestInputHeliModelAlive(CVehicle *vehicle, int model)
{
    return vehicle && vehicle->GetModelIndex() == model && !vehicle->m_nPhysicalFlags.bRenderScorched &&
           !vehicle->m_nVehicleFlags.bIsDrowning && vehicle->m_nHealth > 0.0f &&
           vehicle->AutoPilot.Mission != CAutoPilot::MISSION_HELI_CRASH_AND_BURN;
}

bool TestInputHeliAlive(CVehicle *vehicle)
{
    return TestInputHeliModelAlive(vehicle, MODEL_POLMAV);
}

// The game sends a news helicopter as the second one beside the police.
bool TestInputNewsHeliAlive(CVehicle *vehicle)
{
    return TestInputHeliModelAlive(vehicle, MODEL_VCNMAV);
}

// Return true for a police helicopter still flying under its own control.
bool TestInputHeliFlying(CVehicle *vehicle)
{
    return TestInputHeliAlive(vehicle) &&
           vehicle->AutoPilot.Mission != CAutoPilot::MISSION_HELI_FLY_AWAY_FROM_PLAYER;
}

// Turn the camera toward world angles by C-Stick at a limited and eased rate.
// - the wanted rate is planned here, less the camera's own swing behind the moving tank
// - a trim takes up what that estimate misses
void TestInputAimTurn(CAutomobile *tank, float yaw, float elevation, Port3dsInputState *input)
{
    CVector front = TheCamera.Cams[TheCamera.ActiveCam].Front;
    float cameraYaw = atan2f(-front.x, front.y) * 180.0f / PI;
    float cameraElevation = atan2f(front.z, front.Magnitude2D()) * 180.0f / PI + PORT3DS_AIM_CAMERA_ELEVATION;
    testAimPitchPeak = MAX(testAimPitchPeak, cameraElevation - PORT3DS_AIM_CAMERA_ELEVATION);
    float seconds = CTimer::GetTimeStepInSeconds();
    if (!testAimCameraSeen || seconds <= 0.0f) {
        testAimCameraSeen = true;
        testAimYawRate = testAimElevationRate = testAimYawTrim = testAimElevationTrim = 0.0f;
    } else {
        float yawTurn = cameraYaw - testAimCameraYaw;
        yawTurn = yawTurn > 180.0f ? yawTurn - 360.0f : yawTurn < -180.0f ? yawTurn + 360.0f : yawTurn;
        yawTurn /= seconds;
        float elevationTurn = (cameraElevation - testAimCameraElevation) / seconds;
        testAimYawPeak = MAX(testAimYawPeak, fabsf(yawTurn));
        testAimElevationPeak = MAX(testAimElevationPeak, fabsf(elevationTurn));
        testAimTurns++;
        testAimFastTurns += fabsf(yawTurn) > PORT3DS_AIM_YAW_RATE * AIM_FAST_SHARE;
        testAimYawTrim = Port3dsAimTrim(testAimYawTrim, testAimYawRate - yawTurn, seconds);
        testAimElevationTrim = Port3dsAimTrim(testAimElevationTrim, testAimElevationRate - elevationTurn, seconds);
    }
    testAimCameraYaw = cameraYaw;
    testAimCameraElevation = cameraElevation;
    testAimYawRate = Port3dsAimRate(testAimYawRate, yaw - cameraYaw, PORT3DS_AIM_YAW_RATE, PORT3DS_AIM_YAW_EASE,
                                    seconds);
    testAimElevationRate = Port3dsAimRate(testAimElevationRate, elevation - cameraElevation,
                                          PORT3DS_AIM_ELEVATION_RATE, PORT3DS_AIM_ELEVATION_EASE, seconds);
    // The trim would carry the camera on past the steering ceiling after a fast climb.
    testAimElevationTrim = Port3dsAimCapTrim(testAimElevationTrim, testAimElevationRate,
                                             Port3dsAimCeiling(testAimTilt) - cameraElevation);
    CVector move = tank->m_vecMoveSpeed;
    CVector away = tank->GetPosition() - TheCamera.Cams[TheCamera.ActiveCam].Source;
    float swing = Port3dsAimSwing(move.Magnitude2D() * 50.0f, atan2f(-move.x, move.y) * 180.0f / PI - cameraYaw,
                                  away.Magnitude2D());
    Port3dsStickConfig config;
    config.sensitivityPct = GetCStickSensitivity();
    config.deadzonePct = GetCStickDeadzone();
    config.curveMode = GetStickCurve();
    Port3dsAimStick((testAimYawRate + testAimYawTrim - swing) / Port3dsCameraScaleX(),
                    (testAimElevationRate + testAimElevationTrim) / Port3dsCameraScaleY(), config, &input->cStickX,
                    &input->cStickY);
    // The pad looks up on a pulled stick unless the look axis is inverted.
    if (!CPad::bInvertLook4Pad)
        input->cStickY = -input->cStickY;
}

// Count the spells and seconds in which the followed helicopter stands above the tilt cap.
void TestInputAimAbove(bool above)
{
    if (!above) {
        testAimAboveNow = false;
        return;
    }
    if (!testAimAboveNow) {
        testAimAboveNow = true;
        testAimAboveSpell = 0.0f;
        testAimAboveSpells++;
    }
    float seconds = CTimer::GetTimeStepInSeconds();
    testAimAboveSpell += seconds;
    testAimAboveSeconds += seconds;
    testAimAboveLongest = MAX(testAimAboveLongest, testAimAboveSpell);
}

// Steer the cannon to a police helicopter by C-Stick and press fire once aligned.
// - the game turns the gun toward the camera, so the stick turns the camera
// - the gun's own angles decide when to fire
void TestInputAimApply(Port3dsInputState *input)
{
    CAutomobile *tank = TestInputPlayerRhino();
    if (!tank || TIMER_PAUSED || TheCamera.Cams[TheCamera.ActiveCam].Mode != CCam::MODE_CAM_ON_A_STRING) {
        testAimCameraSeen = false;
        return;
    }
    CVector muzzle = tank->m_aCarNodes[CAR_MISC_C] ? CVector(RwFrameGetLTM(tank->m_aCarNodes[CAR_MISC_C])->pos)
                                                   : tank->GetPosition();
    float heading = tank->GetHeading() * 180.0f / PI;
    bool driving = testInputStep >= 0 && testInput.steps[testInputStep].command == PORT3DS_SCRIPT_DRIVE;
    CHeli *found[TEST_AIM_MAX];
    Port3dsAimSolution solutions[TEST_AIM_MAX];
    int count = 0;
    int current = -1;
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int i = 0; i < pool.GetSize() && count < TEST_AIM_MAX; i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!TestInputHeliFlying(vehicle))
            continue;
        CVector offset = Multiply3x3(vehicle->GetPosition() - muzzle, tank->GetMatrix());
        Port3dsAimSolve(offset.x, offset.y, offset.z, &solutions[count]);
        if (!Port3dsAimFollows(solutions[count], driving, vehicle == testAimTarget))
            continue;
        // A target above the tilt cap is followed sideways, but stays out of reach.
        if (Port3dsAimAbove(solutions[count], testAimTilt))
            solutions[count].reachable = false;
        if (vehicle == testAimTarget)
            current = count;
        found[count++] = (CHeli *)vehicle;
    }
    int best = Port3dsAimSelect(solutions, count, current, tank->GunOrientation * 180.0f / PI);
    testAimTarget = best >= 0 ? found[best] : NULL;
    if (best < 0) {
        testAimPressFrames = 0;
        TestInputAimAbove(false);
        TestInputAimTurn(tank, heading, AIM_REST_ELEVATION, input);
        return;
    }
    testAimSolution = solutions[best];
    TestInputAimAbove(Port3dsAimAbove(testAimSolution, testAimTilt));
    // The camera leads the target so the slower gun arrives with it.
    CVector ahead = testAimTarget->GetPosition() - muzzle +
                    (testAimTarget->m_vecMoveSpeed - tank->m_vecMoveSpeed) * AIM_LEAD_STEPS;
    TestInputAimTurn(tank, atan2f(-ahead.x, ahead.y) * 180.0f / PI, Port3dsAimElevation(testAimSolution, testAimTilt),
                     input);

    float gunElevation = tank->GunElevation * 180.0f / PI;
    testAimYawError = testAimSolution.yaw - tank->GunOrientation * 180.0f / PI;
    if (testAimYawError > 180.0f)
        testAimYawError -= 360.0f;
    else if (testAimYawError < -180.0f)
        testAimYawError += 360.0f;
    testAimElevationError = testAimSolution.elevation - gunElevation;
    bool aligned = testAimSolution.reachable &&
                   Port3dsAimAligned(testAimYawError, testAimElevationError, testAimSolution.distance);
    testAimFrames++;
    testAimInRange += testAimSolution.inRange;
    testAimReachable += testAimSolution.reachable;
    testAimAligned += aligned;
    testAimGunMax = MAX(testAimGunMax, gunElevation);
    if (testAimSolution.inRange) {
        testAimNeedMin = MIN(testAimNeedMin, testAimSolution.elevation);
        testAimNeedMax = MAX(testAimNeedMax, testAimSolution.elevation);
    }
    // Fire triggers on a press, so the button is released between shots.
    input->buttons &= ~PORT3DS_BUTTON_B;
    if (testAimPressFrames) {
        testAimPressFrames--;
        input->buttons |= PORT3DS_BUTTON_B;
    } else if (aligned &&
               CTimer::GetTimeInMilliseconds() - CWorld::Players[CWorld::PlayerInFocus].LastTimeBigGunFired >
                   AIM_RELOAD_MS &&
               CWorld::GetIsLineOfSightClear(muzzle, testAimTarget->GetPosition(), true, false, false, false, false,
                                             false, false)) {
        testAimPressFrames = AIM_PRESS_FRAMES - 1;
        testAimPressSolution = testAimSolution;
        testAimPressYawError = testAimYawError;
        testAimPressElevationError = testAimElevationError;
        input->buttons |= PORT3DS_BUTTON_B;
    }
}

// Read the score that a rhythm challenge shows, returning false while none is up.
bool TestRhythmScore(int *score)
{
    for (int i = 0; i < NUM_ONSCREEN_COUNTERS; i++) {
        const COnscreenCounterEntry &counter = CUserDisplay::OnscnTimer.CounterEntry[i];
        for (int k = 0; counter.CounterIndex > 0 && k < 2; k++) {
            if (strncmp(counter.CounterTextKey, testRhythmCounters[k], ONSCREEN_TEXT_KEY_LENGTH) == 0) {
                *score = *(const Int32 *)&CTheScripts::ScriptSpace[counter.CounterIndex];
                return true;
            }
        }
    }
    return false;
}

void TestRhythmLog(int beat, int cue, int at, const char *result)
{
    char detail[96];
    snprintf(detail, sizeof(detail), "cue %d beat=%d type=%d at=%d %s", testRhythmCues, beat, cue, at, result);
    PortDiagEvent("test input: rhythm", detail);
}

// Judge the last press by the challenge's score: only an accepted one raises it.
void TestRhythmJudge()
{
    if (!testRhythmPressed)
        return;
    testRhythmPressed = false;
    char result[32];
    if (testRhythmScore > testRhythmBefore) {
        testRhythmHits++;
        snprintf(result, sizeof(result), "hit +%d", testRhythmScore - testRhythmBefore);
    } else {
        testRhythmRefused++;
        snprintf(result, sizeof(result), "missed refused");
    }
    TestRhythmLog(testRhythmBeat, testRhythmCue, testRhythmAt, result);
}

// Log the played track's totals once, at its end or when the autoplay is switched off.
void TestRhythmEnd()
{
    if (!testRhythmPlaying)
        return;
    TestRhythmJudge();
    testRhythmPlaying = false;
    char detail[128];
    snprintf(detail, sizeof(detail), "cues=%d hits=%d missed=%d (withheld=%d refused=%d late=%d) score=%d",
             testRhythmCues, testRhythmHits, testRhythmWithheld + testRhythmRefused + testRhythmLate,
             testRhythmWithheld, testRhythmRefused, testRhythmLate, testRhythmScore);
    PortDiagEvent("test input: rhythm tally", detail);
}

// Press the cues of a rhythm challenge from the beat window its own script reads.
void TestRhythmApply(Port3dsInputState *input)
{
    const tBeatInfo *info = AudioEngine.GetBeatInfo();
    if (!TestRhythmScore(&testRhythmScore) || !info->bBeatInfoPresent) {
        TestRhythmEnd();
        return;
    }
    // The window has no numbered beat once the last one has passed.
    if (info->BeatNumber < 0)
        return;
    if (!testRhythmPlaying) {
        testRhythmPlaying = true;
        testRhythmLast = info->BeatNumber - 1;
        testRhythmCues = testRhythmHits = testRhythmRefused = testRhythmWithheld = testRhythmLate = 0;
        PortDiagEvent("test input: rhythm", "challenge started");
    }
    // Beats before the window's middle have passed, and the one there comes next.
    int first = info->BeatNumber - BEAT_WINDOW_HALF;
    if (testRhythmPressed) {
        int slot = testRhythmBeat - first;
        if (slot < 0 || !Port3dsRhythmHeld(info->BeatWindow[slot].Time, testRhythmGap))
            TestRhythmJudge();
    }
    for (int slot = 0; slot <= BEAT_WINDOW_HALF; slot++) {
        int beat = first + slot, cue = info->BeatWindow[slot].Type, at = info->BeatWindow[slot].Time;
        if (beat <= testRhythmLast)
            continue;
        bool due = Port3dsRhythmDue(at, CTimer::GetTimeElapsedInMilliseconds());
        if (!due && slot == BEAT_WINDOW_HALF)
            break;
        testRhythmLast = beat;
        Port3dsInputState press;
        memset(&press, 0, sizeof(press));
        if (!Port3dsRhythmPress(cue, &press))
            continue;
        TestRhythmJudge();
        bool withheld = Port3dsRhythmMissed(testRhythmCues++, testRhythmMiss);
        if (withheld || !due) {
            testRhythmWithheld += withheld ? 1 : 0;
            testRhythmLate += withheld ? 0 : 1;
            TestRhythmLog(beat, cue, at, withheld ? "missed withheld" : "missed late");
            continue;
        }
        testRhythmPressed = true;
        testRhythmBeat = beat;
        testRhythmCue = cue;
        testRhythmAt = at;
        testRhythmGap = info->BeatWindow[slot + 1].Type > 0 ? info->BeatWindow[slot + 1].Time - at : 0;
        testRhythmBefore = testRhythmScore;
    }
    if (testRhythmPressed)
        Port3dsRhythmPress(testRhythmCue, input);
}

// Return whether a vehicle can be chased: a train runs without a driver, any other needs a living one.
bool TestInputChaseable(CVehicle *vehicle)
{
    return vehicle->GetVehicleType() == VEHICLE_TYPE_TRAIN ||
           (vehicle->pDriver && vehicle->pDriver->m_nHealth > 0.0f);
}

// Return the vehicle of a model nearest the player that can be chased.
CVehicle *TestInputChaseFind(const char *name, CVehicle *own)
{
    char *end;
    int32 model = (int32)strtol(name, &end, 10);
    if (*end && !CModelInfo::GetModelInfo(name, &model))
        return NULL;
    CVehicle *nearest = NULL;
    float range = 0.0f;
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || vehicle == own || vehicle->GetModelIndex() != model || !TestInputChaseable(vehicle))
            continue;
        float away = (vehicle->GetPosition() - own->GetPosition()).Magnitude();
        if (!nearest || away < range) {
            nearest = vehicle;
            range = away;
        }
    }
    return nearest;
}

// Count the first passenger's shots: each one sets his weapon's timer for the next.
void TestInputChaseShots(CVehicle *own)
{
    CPed *gunner = NULL;
    for (int i = 0; i < MAX_PASSENGERS && !gunner; i++)
        gunner = own->pPassengers[i];
    uint32 timer = gunner ? gunner->GetWeapon()->m_nTimer : 0;
    if (gunner && gunner == testChaseGunner && timer != testChaseShotTimer)
        testChaseShots++;
    testChaseGunner = gunner;
    testChaseShotTimer = timer;
}

// Ride along the trail of the chased vehicle at the step's place beside it.
// While a drive step steers, only the trail and the log go on.
void TestInputChaseApply(CVehicle *own, bool steering, bool stalled, Port3dsInputState *input)
{
    const Port3dsScriptStep &step = testInput.steps[testChaseStep];
    char detail[200];
    if (TIMER_PAUSED)
        return;
    if (!testChaseTarget || !TestInputChaseable(testChaseTarget)) {
        CVehicle *found = TestInputChaseFind(step.label, own);
        if (!found)
            return;
        if (testChaseTarget)
            testChaseTarget->CleanUpOldReference((CEntity **)&testChaseTarget);
        testChaseTarget = found;
        REGREF(found, (CEntity **)&testChaseTarget);
        memset(&testChaseTrail, 0, sizeof(testChaseTrail));
        CVector place = found->GetPosition();
        snprintf(detail, sizeof(detail), "%s at %.0f,%.0f,%.1f dist=%.0f", step.label, place.x, place.y, place.z,
                 (place - own->GetPosition()).Magnitude());
        PortDiagEvent("test input: chase target", detail);
    }
    CVector place = own->GetPosition(), target = testChaseTarget->GetPosition();
    float speed = own->m_vecMoveSpeed.Magnitude() * 50.0f;
    float targetSpeed = testChaseTarget->m_vecMoveSpeed.Magnitude() * 50.0f;
    Port3dsChaseTrailAdd(&testChaseTrail, target.x, target.y);
    Port3dsChasePoint point;
    Port3dsChaseFollow(&testChaseTrail, place.x, place.y, target.x, target.y,
                       testChaseTarget->GetHeading() * 180.0f / PI, Port3dsChaseAhead(speed), (float)step.args[0],
                       &point);
    float heading = own->GetHeading() * 180.0f / PI;
    float bearing = atan2f(place.x - point.x, point.y - place.y) * 180.0f / PI;
    if (!steering)
        Port3dsChaseInput(bearing - heading, own->m_vecTurnSpeed.z * 50.0f * 180.0f / PI, speed, targetSpeed,
                          point.gap + step.args[1], (float)step.args[2], stalled, input);
    TestInputChaseShots(own);
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - testChaseLogged < CHASE_LOG_MS)
        return;
    testChaseLogged = now;
    snprintf(detail, sizeof(detail),
             "pos=%.0f,%.0f,%.1f speed=%.1f target=%.1f gap=%.1f right=%.1f dist=%.0f stick=%d riders=%d shots=%d "
             "health=%.0f,%.0f",
             place.x, place.y, place.z, speed, targetSpeed, point.gap, point.right, (target - place).Magnitude(),
             input->circleX, (int)own->m_nNumPassengers, testChaseShots, FindPlayerPed()->m_nHealth, own->m_nHealth);
    PortDiagEvent("test input: chase", detail);
}

// Return true for another plane that chases, attacks or falls, flown without a pilot ped.
bool TestInputJetFlying(CVehicle *vehicle)
{
    if (!vehicle || vehicle->GetVehicleType() != VEHICLE_TYPE_PLANE || vehicle == FindPlayerVehicle() ||
        vehicle->m_nPhysicalFlags.bRenderScorched)
        return false;
    switch (vehicle->AutoPilot.Mission) {
        case CAutoPilot::MISSION_PLANE_FOLLOW_ENTITY:
        case CAutoPilot::MISSION_PLANE_ATTACK_PLAYER:
        case CAutoPilot::MISSION_PLANE_ATTACK_PLAYER_POLICE:
        case CAutoPilot::MISSION_PLANE_DOG_FIGHT_ENTITY:
        case CAutoPilot::MISSION_PLANE_DOG_FIGHT_PLAYER:
        case CAutoPilot::MISSION_PLANE_CRASH_AND_BURN:
            return true;
        default:
            return false;
    }
}

// Return the player's plane, or NULL when he flies none.
CPlane *TestInputOwnPlane()
{
    CVehicle *vehicle = FindPlayerVehicle();
    return vehicle && vehicle->GetVehicleType() == VEHICLE_TYPE_PLANE ? (CPlane *)vehicle : NULL;
}

// Move the player's plane into level flight at a point, with the camera behind it.
void TestInputAirStart(const Port3dsScriptStep &step)
{
    char detail[96];
    CPlane *plane = TestInputOwnPlane();
    if (!plane) {
        PortDiagEvent("test input: airstart failed", "not in a plane");
        return;
    }
    float heading = DEGTORAD((float)step.args[3]), speed = step.args[4] / 50.0f;
    plane->Teleport(CVector((float)step.args[0], (float)step.args[1], (float)step.args[2]), false);
    plane->SetOrientation(0.0f, 0.0f, heading);
    plane->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    plane->SetMoveSpeed(-sinf(heading) * speed, cosf(heading) * speed, 0.0f);
    plane->UpdateRwMatrix();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
    snprintf(detail, sizeof(detail), "%d,%d,%d heading=%d speed=%d", step.args[0], step.args[1], step.args[2],
             step.args[3], step.args[4]);
    PortDiagEvent("test input: airstart", detail);
}

// Begin a fly step from the plane's present place, or end flying.
void TestInputFlyStart(int index)
{
    testFlyStep = -1;
    testFlyPassed = false;
    testFlyLogged = 0;
    if (!testInput.steps[index].args[4])
        return;
    CPlane *plane = TestInputOwnPlane();
    if (!plane) {
        PortDiagEvent("test input: fly failed", "not in a plane");
        return;
    }
    testFlyStep = index;
    testFlyStartX = plane->GetPosition().x;
    testFlyStartY = plane->GetPosition().y;
}

// Fly the player's plane along the line of the active fly step by pad input.
void TestInputFlyApply(Port3dsInputState *input)
{
    CPlane *plane = TestInputOwnPlane();
    if (!plane || TIMER_PAUSED)
        return;
    const Port3dsScriptStep &step = testInput.steps[testFlyStep];
    const CMatrix &matrix = plane->GetMatrix();
    const CVector position = plane->GetPosition();
    const CVector nose = matrix.GetForward();
    float x, y;
    testFlyPassed = Port3dsFlightPoint(step, testFlyStartX, testFlyStartY, position.x, position.y, &x, &y);
    x -= position.x;
    y -= position.y;
    float climb = atan2f(nose.z, nose.Magnitude2D()) * 180.0f / PI;
    float bearing = (atan2f(x, y) - atan2f(nose.x, nose.y)) * 180.0f / PI;
    Port3dsFlightAim aim;
    aim.bearing = bearing > 180.0f ? bearing - 360.0f : bearing < -180.0f ? bearing + 360.0f : bearing;
    aim.bearing *= FLY_TURN_SHARE;
    aim.elevation = atan2f((float)step.args[2] - position.z, sqrtf(x * x + y * y)) * 180.0f / PI - climb;
    aim.bank = atan2f(-matrix.GetRight().z, matrix.GetUp().z) * 180.0f / PI;
    aim.rollRate = DotProduct(plane->m_vecTurnSpeed, nose) * 50.0f * 180.0f / PI;
    aim.pitchRate = DotProduct(plane->m_vecTurnSpeed, matrix.GetRight()) * 50.0f * 180.0f / PI;
    Port3dsFlightSteer(aim, input);
    float speed = plane->m_vecMoveSpeed.Magnitude() * 50.0f;
    Port3dsFlightPace(speed, (float)step.args[3], input);
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - testFlyLogged < FLY_LOG_MS)
        return;
    testFlyLogged = now;
    char detail[160];
    snprintf(detail, sizeof(detail),
             "pos=%.0f,%.0f,%.1f speed=%.1f off=%.0f,%.0f bank=%.0f climb=%.0f stick=%d,%d health=%.0f%s", position.x,
             position.y, position.z, speed, aim.bearing, aim.elevation, aim.bank, climb, input->circleX,
             input->circleY, plane->m_nHealth, testFlyPassed ? " passed" : "");
    PortDiagEvent("test input: fly", detail);
}

// Fly the player's plane at the nearest hostile plane and fire once the game has locked on.
void TestInputJetApply(Port3dsInputState *input)
{
    CVehicle *vehicle = FindPlayerVehicle();
    if (!vehicle || vehicle->GetVehicleType() != VEHICLE_TYPE_PLANE || TIMER_PAUSED)
        return;
    CPlane *plane = (CPlane *)vehicle;
    const CMatrix &matrix = plane->GetMatrix();
    const CVector position = plane->GetPosition();
    const CVector nose = matrix.GetForward();
    const float heading = atan2f(nose.x, nose.y) * 180.0f / PI;
    const float climb = atan2f(nose.z, nose.Magnitude2D()) * 180.0f / PI;
    CVehicle *best = NULL;
    float bestCost = 0.0f, distance = 0.0f;
    Port3dsFlightAim aim;
    memset(&aim, 0, sizeof(aim));
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *other = pool.GetSlot(i);
        if (!TestInputJetFlying(other))
            continue;
        CVector offset = other->GetPosition() - position;
        float bearing = atan2f(offset.x, offset.y) * 180.0f / PI - heading;
        bearing = bearing > 180.0f ? bearing - 360.0f : bearing < -180.0f ? bearing + 360.0f : bearing;
        float cost = offset.Magnitude() + fabsf(bearing) * JET_TURN_WEIGHT -
                     (other == testJetTarget ? JET_KEEP_BONUS : 0.0f);
        if (best && cost >= bestCost)
            continue;
        best = other;
        bestCost = cost;
        distance = offset.Magnitude();
        aim.bearing = bearing;
        aim.elevation = atan2f(offset.z, offset.Magnitude2D()) * 180.0f / PI - climb;
    }
    testJetTarget = best;
    if (position.z < JET_FLOOR_HEIGHT)
        aim.elevation = MAX(aim.elevation, JET_FLOOR_CLIMB - climb);
    // Without a target the plane levels out.
    if (!best)
        aim.elevation = MAX(aim.elevation, -climb);
    aim.bank = atan2f(-matrix.GetRight().z, matrix.GetUp().z) * 180.0f / PI;
    aim.rollRate = DotProduct(plane->m_vecTurnSpeed, nose) * 50.0f * 180.0f / PI;
    aim.pitchRate = DotProduct(plane->m_vecTurnSpeed, matrix.GetRight()) * 50.0f * 180.0f / PI;
    Port3dsFlightSteer(aim, input);

    // The game locks on while the button is held, and a press then sends a homing missile.
    input->buttons |= PORT3DS_BUTTON_R;
    input->buttons &= ~PORT3DS_BUTTON_L;
    uint32 now = CTimer::GetTimeInMilliseconds();
    bool locked = best && plane->m_pLastMissileTarget == best && plane->m_FireMissilePressedTime &&
                  now - plane->m_FireMissilePressedTime > PLANE_MISSILE_LOCK_ON_TIME && CWeaponEffects::IsLockedOn(0);
    if (testJetPressFrames) {
        testJetPressFrames--;
        input->buttons |= PORT3DS_BUTTON_L;
    } else if (locked && distance <= (float)testJetRange && fabsf(aim.bearing) <= JET_FIRE_ANGLE &&
               fabsf(aim.elevation) <= JET_FIRE_ANGLE && now - testJetPressed > JET_PRESS_GAP_MS) {
        testJetPressed = now;
        testJetPressFrames = JET_PRESS_FRAMES - 1;
        input->buttons |= PORT3DS_BUTTON_L;
    }
    if (now - testJetLogged < JET_LOG_MS)
        return;
    testJetLogged = now;
    char detail[200];
    snprintf(detail, sizeof(detail),
             "target=%d dist=%.0f off=%.0f,%.0f bank=%.0f climb=%.0f speed=%.0f pos=%.0f,%.0f,%.0f stick=%d,%d "
             "locked=%d health=%.0f",
             best ? (int)best->GetModelIndex() : -1, distance, aim.bearing, aim.elevation, aim.bank, climb,
             plane->m_vecMoveSpeed.Magnitude() * 50.0f, position.x, position.y, position.z, input->circleX,
             input->circleY, locked ? 1 : 0, plane->m_nHealth);
    PortDiagEvent("test input: jet aim", detail);
}

// Log the player's homing missiles and every health loss of a hostile plane.
void TestInputJetWatch()
{
    char detail[160];
    CVehicle *mine = FindPlayerVehicle();
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        const CProjectileInfo &info = gaProjectileInfo[i];
        bool own = info.m_bProjectileActive && mine && info.m_pEntProjectileOwner == mine &&
                   (info.m_eProjectileType == WEAPONTYPE_ROCKET_HS || info.m_eProjectileType == WEAPONTYPE_ROCKET);
        if (own && !testJetMissiles[i]) {
            testJetShots++;
            snprintf(detail, sizeof(detail), "%d %s target=%d dist=%.0f", testJetShots,
                     info.m_eProjectileType == WEAPONTYPE_ROCKET_HS ? "homing" : "unguided",
                     info.m_pTargetEntity ? (int)info.m_pTargetEntity->GetModelIndex() : -1,
                     info.m_pTargetEntity ? (info.m_pTargetEntity->GetPosition() - mine->GetPosition()).Magnitude()
                                          : 0.0f);
            PortDiagEvent("test input: missile", detail);
        }
        testJetMissiles[i] = own;
    }
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int k = 0; k < TEST_JET_MAX; k++)
        if (testJets[k].plane && !pool.IsValidPtr(testJets[k].plane))
            testJets[k].plane = NULL;
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        TestJet *entry = NULL;
        for (int k = 0; k < TEST_JET_MAX && vehicle; k++)
            if (testJets[k].plane == vehicle)
                entry = &testJets[k];
        if (!entry) {
            for (int k = 0; k < TEST_JET_MAX && !entry && TestInputJetFlying(vehicle); k++)
                if (!testJets[k].plane)
                    entry = &testJets[k];
            if (entry) {
                entry->plane = vehicle;
                entry->health = vehicle->m_nHealth;
                entry->state = TEST_JET_FLYING;
            }
            continue;
        }
        int state = vehicle->m_nPhysicalFlags.bRenderScorched ? TEST_JET_BROKEN
                    : vehicle->m_nHealth <= 0.0f              ? TEST_JET_FALLING
                                                              : TEST_JET_FLYING;
        // A falling plane or a wreck keeps its last attacker, so later losses are not counted as hits.
        bool flying = entry->state == TEST_JET_FLYING;
        if ((flying && vehicle->m_nHealth < entry->health - 1.0f) || state > entry->state) {
            bool own = flying && mine &&
                       (vehicle->pLastDamageEntity == mine || vehicle->pLastDamageEntity == FindPlayerPed());
            testJetHits += own;
            testJetKills += own && state != TEST_JET_FLYING;
            CVector offset = vehicle->GetPosition() - FindPlayerCoors();
            snprintf(detail, sizeof(detail), "health=%.0f>%.0f weapon=%d by=%s dist=%.0f height=%.0f %s", entry->health,
                     vehicle->m_nHealth, flying ? (int)vehicle->LastDamagedWeaponType : -1,
                     own      ? "player"
                     : flying ? "other"
                              : "fall",
                     offset.Magnitude(), vehicle->GetPosition().z,
                     state == TEST_JET_BROKEN    ? "broken"
                     : state == TEST_JET_FALLING ? "falling"
                                                 : "damaged");
            PortDiagEvent("test input: jet hit", detail);
        }
        entry->state = state;
        entry->health = vehicle->m_nHealth;
    }
}

// Return the storage of a main.scm variable, or NULL when there is none to read.
Int32 *TestMissionVariable(bool local, int index)
{
    if (local)
        return CTheScripts::bAlreadyRunningAMissionScript && index < NUM_MISSION_LOCAL_VARIABLES
                   ? &CTheScripts::LocalVariablesForCurrentMission[index]
                   : NULL;
    return index + (int)sizeof(Int32) <= SIZE_MAIN_SCRIPT ? (Int32 *)&CTheScripts::ScriptSpace[index] : NULL;
}

// Set a variable when a value is given, and watch it from now on.
void TestInputMissionVariable(const Port3dsScriptStep &step)
{
    char detail[96];
    const bool local = step.args[0] != 0;
    Int32 *variable = TestMissionVariable(local, step.args[1]);
    int slot = 0;
    while (slot < testMissionVarCount &&
           (testMissionVars[slot].local != local || testMissionVars[slot].index != step.args[1]))
        slot++;
    if (!variable || slot == TEST_MISSION_VARS) {
        snprintf(detail, sizeof(detail), "%c%d %s", local ? 'l' : 'g', step.args[1],
                 variable ? "watch list full" : "no such variable now");
        PortDiagEvent("test input: mvar failed", detail);
        return;
    }
    snprintf(detail, sizeof(detail), "%c%d=%d%s", local ? 'l' : 'g', step.args[1], (int)*variable,
             step.args[3] ? " set" : "");
    if (step.args[3]) {
        snprintf(detail, sizeof(detail), "%c%d=%d set from %d", local ? 'l' : 'g', step.args[1], step.args[2],
                 (int)*variable);
        *variable = step.args[2];
    }
    PortDiagEvent("test input: mvar", detail);
    testMissionVars[slot].local = local;
    testMissionVars[slot].index = step.args[1];
    testMissionVars[slot].value = *variable;
    if (slot == testMissionVarCount)
        testMissionVarCount++;
}

// Log every change of the watched variables with the player's place.
void TestInputMissionVariableWatch()
{
    char detail[96];
    for (int i = 0; i < testMissionVarCount; i++) {
        TestMissionVar &watched = testMissionVars[i];
        Int32 *variable = TestMissionVariable(watched.local, watched.index);
        if (!variable || *variable == watched.value)
            continue;
        CVector place = FindPlayerCoors();
        snprintf(detail, sizeof(detail), "%c%d=%d was %d at %.1f,%.1f,%.1f", watched.local ? 'l' : 'g', watched.index,
                 (int)*variable, (int)watched.value, place.x, place.y, place.z);
        PortDiagEvent("test input: mvar", detail);
        watched.value = *variable;
    }
}

// Return true once the variable of a wait step has reached its value.
bool TestInputAwaited(const Port3dsScriptStep &step)
{
    if (step.command != PORT3DS_SCRIPT_AWAIT)
        return false;
    Int32 *variable = TestMissionVariable(step.args[0] != 0, step.args[1]);
    return variable && *variable >= step.args[2];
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
        PortResetInputChordState();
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
                    testSweepArrived ||
                    (testDriveStep == testInputStep &&
                     Port3dsInputScriptPassed(testInput.steps[testInputStep], testDriveStartX, testDriveStartY,
                                              position.x, position.y)));
    const bool flown = testFlyStep >= 0 && testFlyStep == testInputStep && testFlyPassed;
    const bool awaited = testInputStep >= 0 && TestInputAwaited(testInput.steps[testInputStep]);
    int step = Port3dsInputScriptStep(testInput, testInputStep, elapsed, arrived || awaited || flown);
    if (step != testInputStep) {
        if (testInputStep >= 0 && testInput.steps[testInputStep].command == PORT3DS_SCRIPT_AWAIT) {
            // A wait that is over moves the script clock on, so step times act as time limits.
            char detail[48];
            snprintf(detail, sizeof(detail), "%c%d %s after %u ms", testInput.steps[testInputStep].args[0] ? 'l' : 'g',
                     testInput.steps[testInputStep].args[1], awaited ? "reached" : "timed out",
                     elapsed - testInput.steps[testInputStep].time);
            PortDiagEvent("test input: await", detail);
            if (awaited && elapsed < testInput.steps[step].time)
                elapsed = testInputClock = testInput.steps[step].time;
        }
        if (testFlyStep >= 0 && testFlyStep == testInputStep) {
            PortDiagEvent("test input: fly", flown ? "arrived" : "timed out");
            if (flown && elapsed < testInput.steps[step].time)
                elapsed = testInputClock = testInput.steps[step].time;
        }
        if (testDriveStep >= 0 && testDriveStep == testInputStep) {
            // An early arrival moves the script clock on, so step times act as time limits.
            if (arrived) {
                testDriveDone = testDriveStep;
                if (elapsed < testInput.steps[step].time)
                    elapsed = testInputClock = testInput.steps[step].time;
                testSteer.x = position.x;
                testSteer.y = position.y;
                testSteer.checked = elapsed;
                testSteer.asideUntil = 0;
            } else {
                PortDiagEvent("test input: drive", "timed out");
            }
        }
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
        *input = Port3dsInputScriptHeld(testInput, step);
    if (testAimOn)
        TestInputAimApply(input);
    if (testRhythmOn)
        TestRhythmApply(input);
    if (testJetRange)
        TestInputJetApply(input);
    else if (testFlyStep >= 0)
        TestInputFlyApply(input);
    if (testLockWatch && CTimer::GetTimeInMilliseconds() - testLockStart >= LOCK_AIM_DELAY_MS)
        input->buttons |= PORT3DS_BUTTON_R;
    bool halting = step >= 0 && testInput.steps[step].command == PORT3DS_SCRIPT_HALT && vehicle;
    if (halting) {
        // Carry the last driven line on past its end, so braking stays on the road.
        Port3dsScriptStep target;
        memset(&target, 0, sizeof(target));
        target.steer = testDriveStep >= 0;
        if (target.steer) {
            const Port3dsScriptStep &driven = testInput.steps[testDriveStep];
            target.targetX = driven.targetX + (int)((driven.targetX - testDriveStartX) * HALT_LINE_SCALE);
            target.targetY = driven.targetY + (int)((driven.targetY - testDriveStartY) * HALT_LINE_SCALE);
            Port3dsInputScriptFollow(&target, testDriveStartX, testDriveStartY, position.x, position.y, 0.0f);
            Port3dsInputScriptSteer(target, position.x, position.y, body->GetHeading() * 180.0f / PI, 0.0f, true,
                                    input);
        }
        Port3dsInputScriptHalt(DotProduct(body->m_vecMoveSpeed, body->GetMatrix().GetForward()) * 50.0f, input);
    }
    bool chasing = testChaseStep >= 0 && vehicle;
    bool steering = step >= 0 && testInput.steps[step].steer && body;
    // Cannon recoil holds the tank back, which is no reason to steer round anything.
    bool recoil = testAimOn && testAimShots && CTimer::GetTimeInMilliseconds() - testAimLastShot < AIM_HIT_WINDOW_MS;
    float aside = Port3dsInputScriptAside(&testSteer, (steering || chasing) && (!recoil || testSteer.asideUntil),
                                          position.x, position.y, elapsed);
    if (chasing)
        TestInputChaseApply(vehicle, steering, aside != 0.0f, input);
    if (!steering)
        return;
    // Log each side-step maneuver once when its timer changes.
    if (aside != 0.0f && testSteer.asideUntil != testAsideLogged) {
        testAsideLogged = testSteer.asideUntil;
        if (testInput.steps[step].command == PORT3DS_SCRIPT_DRIVE) {
            testDriveStalls++;
            testDriveOffset = aside > 0.0f ? -DRIVE_OFFSET_METRES : DRIVE_OFFSET_METRES;
            testDriveOffsetUntil = elapsed + DRIVE_OFFSET_MS;
        }
        char detail[96];
        snprintf(detail, sizeof(detail), "t=%u pos=%.1f,%.1f side=%s veh=%d", elapsed, position.x, position.y,
                 aside > 0.0f ? "left" : "right", vehicle ? (int)vehicle->GetModelIndex() : -1);
        PortDiagEvent("test input: aside", detail);
    }
    // On foot it steps aside; a vehicle is left
    CVector forward = TheCamera.GetForward();
    Port3dsScriptStep target = testInput.steps[step];
    if (testDriveStep == step)
        Port3dsInputScriptFollow(&target, testDriveStartX, testDriveStartY, position.x, position.y,
                                 elapsed < testDriveOffsetUntil ? testDriveOffset : 0.0f);
    bool boat = vehicle && vehicle->GetBaseVehicleType() == VEHICLE_TYPE_BOAT;
    float heading = body->GetHeading();
    if (boat && testInput.steps[step].command == PORT3DS_SCRIPT_DRIVE)
        heading += body->m_vecTurnSpeed.z * 50.0f * DRIVE_BOAT_LEAD_SECONDS;
    Port3dsInputScriptSteer(target, position.x, position.y, heading * 180.0f / PI,
                            atan2f(-forward.x, forward.y) * 180.0f / PI, vehicle != NULL, input,
                            vehicle ? 0.0f : aside);
    if (vehicle && testInput.steps[step].command == PORT3DS_SCRIPT_DRIVE)
        Port3dsInputScriptDrive(body->m_vecMoveSpeed.Magnitude() * 50.0f, (float)testInput.steps[step].args[2],
                                aside != 0.0f, input, boat);
    else if (vehicle)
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
    testDriveOwnsTank = false;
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
    // Pad driving keeps the protections but leaves motion to the vehicle's own physics.
    if (!testDriveOwnsTank) {
        testDamageCar->SetOrientation(0.0f, 0.0f, testDamageHeading);
        CVector move = testDamageCar->GetMatrix().GetForward() * testDamageSpeed;
        move.z = testDamageCar->m_vecMoveSpeed.z;
        testDamageCar->SetMoveSpeed(move);
        testDamageCar->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    }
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

void TestInputWanted(CPlayerPed *ped, int level, int maximum)
{
    char detail[48];
    testWantedClean = maximum == 0;
    if (level > 0) {
        testWantedLevel = level;
        testWantedMax = maximum;
        CWanted::SetMaximumWantedLevel(maximum);
        CHeli::SwitchPoliceHelis(true);
        TestInputClearWantedBackoff(ped->GetPlayerWanted());
        ped->CheatWantedLevel(level);
        TestInputSyncHelis();
    } else {
        testWantedLevel = 0;
        ped->CheatWantedLevel(0);
    }
    snprintf(detail, sizeof(detail), "level=%d%s active=%d", level, testWantedClean ? " clean" : "",
             (int)ped->GetWantedLevel());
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
void TestInputTrafficReport(const char *label);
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

// Path of the running sound file, empty while none is written.
char testSoundPath[64];
// A file opened by the last step, whose sound starts with the next frame.
bool testSoundOpened;

// Complete the running sound file and log its length against the game clock.
void TestInputSoundStop()
{
    if (!testSoundPath[0])
        return;
    char detail[160];
    PortSoundDumpResult result;
    uint32 clock = CTimer::GetTimeInMilliseconds();
    memset(&result, 0, sizeof(result));
    PortSoundDumpStop(&result);
    snprintf(detail, sizeof(detail), "stop %s samples=%u dropped=%u clock=%u frame=%u%s",
             strrchr(testSoundPath, '/') + 1, (unsigned)result.frames, (unsigned)result.dropped, (unsigned)clock,
             (unsigned)CTimer::m_FrameCounter, result.ok ? "" : " WRITE FAILED");
    PortDiagEvent("test input: soundfile", detail);
    testSoundPath[0] = '\0';
    testSoundOpened = false;
}

// Log the start of a sound file against the game clock.
void TestInputSoundLog(const char *what)
{
    char detail[160];
    snprintf(detail, sizeof(detail), "%s %s samples=0 clock=%u frame=%u", what, strrchr(testSoundPath, '/') + 1,
             (unsigned)CTimer::GetTimeInMilliseconds(), (unsigned)CTimer::m_FrameCounter);
    PortDiagEvent("test input: soundfile", detail);
}

// Start the sound once the game clock has counted the time spent opening the file.
void TestInputSoundStart()
{
    if (!testSoundOpened)
        return;
    testSoundOpened = false;
    PortSoundDumpStart();
    TestInputSoundLog("start");
}

// Open a sound file named after the script and the label, or only end the running one for "-".
void TestInputSoundFile(const char *label)
{
    static const char dir[] = "sdmc:/3ds/gtasa/user/Sound";
    TestInputSoundStop();
    if (strcmp(label, "-") == 0)
        return;
    mkdir(dir, 0777);
    snprintf(testSoundPath, sizeof(testSoundPath), "%s/%s-%s.wav", dir,
             testInputName[0] ? testInputName : "run", label);
    testSoundOpened = PortSoundDumpOpen(testSoundPath);
    if (!testSoundOpened) {
        TestInputSoundLog("START FAILED");
        testSoundPath[0] = '\0';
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
        if (testTrafficOff)
            TestInputTrafficReport(step.label);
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

// Log area, player state, mission progress, and fires near the camera at a labeled snap.
void TestInputSnapFires(const Port3dsScriptStep &step)
{
    int fires = 0, nearFires = 0;
    float nearest = 0.0f;
    const CVector &camera = TheCamera.GetPosition();
    for (int i = 0; i < MAX_NUM_FIRES; i++) {
        const CFire &fire = gFireManager.m_Fires[i];
        if (!fire.m_bActive)
            continue;
        float distance = (fire.m_vLocation - camera).Magnitude();
        if (!fires || distance < nearest)
            nearest = distance;
        fires++;
        if (distance < 40.0f)
            nearFires++;
    }
    CPlayerPed *ped = FindPlayerPed();
    CVector position = ped ? ped->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
    bool mission = CTheScripts::bAlreadyRunningAMissionScript != FALSE;
    char detail[256];
    snprintf(detail, sizeof(detail),
             "%s area=%d step_ms=%u fires=%d near=%d nearest=%.1f pos=%.1f,%.1f,%.1f health=%.0f burning=%d weapon=%d "
             "mission=%d stage=%d,%d",
             step.label, (int)CGame::currArea, (unsigned)CTimer::GetTimeElapsedInMilliseconds(), fires, nearFires,
             nearest, position.x, position.y, position.z, ped ? (double)ped->m_nHealth : 0.0,
             ped && ped->m_pFire ? 1 : 0, ped ? (int)ped->GetWeapon()->GetWeaponType() : -1, mission ? 1 : 0,
             mission ? (int)CTheScripts::LocalVariablesForCurrentMission[TEST_MISSION_FIRST_LOCAL] : 0,
             mission ? (int)CTheScripts::LocalVariablesForCurrentMission[TEST_MISSION_FIRST_LOCAL + 1] : 0);
    PortDiagEvent("test input: fires", detail);
}

// Log the player's held weapon and its ammunition at a labeled snap.
void TestInputSnapWeapon(const char *label)
{
    CPlayerPed *ped = FindPlayerPed();
    if (!ped)
        return;
    CWeapon *weapon = ped->GetWeapon();
    char detail[96];
    snprintf(detail, sizeof(detail), "%s type=%d state=%d clip=%d total=%d menu=%d", label, (int)weapon->GetWeaponType(),
             (int)weapon->GetWeaponState(), weapon->GetWeaponAmmoInClip(), weapon->GetWeaponAmmoTotal(),
             FrontEndMenuManager.m_field5c ? 1 : 0);
    PortDiagEvent("test input: weapon", detail);
}

// Log what the game has sent after the player, as a labeled snap finds it:
// - the wanted stars, police and news helicopters not brought down, and roadblocks met so far
// - the health of the player's vehicle
// - law enforcement vehicles on the ground by model, without wrecks and the player's own
void TestInputSnapPursuit(const char *label)
{
    CPlayerPed *ped = FindPlayerPed();
    CVehicle *own = FindPlayerVehicle();
    Port3dsPursuitCount units;
    memset(&units, 0, sizeof(units));
    int helis = 0, news = 0;
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || vehicle == own)
            continue;
        if (TestInputHeliAlive(vehicle))
            helis++;
        else if (TestInputNewsHeliAlive(vehicle))
            news++;
        else if (vehicle->IsLawEnforcementVehicle() && vehicle->GetStatus() != STATUS_WRECKED)
            Port3dsPursuitAdd(&units, vehicle->GetModelIndex());
    }
    char detail[200];
    int used = snprintf(detail, sizeof(detail), "%s wanted=%d helis=%d news=%d roadblocks=%d vehicle=%.0f units=%d", label,
                        ped ? (int)ped->GetWantedLevel() : 0, helis, news, testRoadBlocksScript + testRoadBlocksDynamic,
                        own ? own->m_nHealth : 0.0f, units.total);
    if (used < (int)sizeof(detail))
        Port3dsPursuitText(units, detail + used, (int)sizeof(detail) - used);
    PortDiagEvent("test input: pursuit", detail);
}

// Total and longest time of one part of the frame, in microseconds.
struct TestTimeSpan {
    u64 total;
    unsigned most;

    void Add(unsigned us)
    {
        total += us;
        if (us > most)
            most = us;
    }
};

// Loading time and population calls of the unpaused frames since the last snap.
struct TestPopulation {
    unsigned frames, pedCalls, carCalls;
    // Frames that reach the PC's limit by loading, then also by the pedestrian call
    unsigned busy, busyCars;
    // Frames that reach it without conversions and radar tiles
    unsigned busyRest;
    // Most frames in a row that reach it by loading
    unsigned busyRun, busyLongest;
    // Made by the two calls
    unsigned pedsMade, carsMade;
    // Highest number of pool slots in use
    int pedSlots, vehicleSlots;
    TestTimeSpan radar, convert, rest, pedCall, carCall;
    // Both calls together in the frames counted by busyCars
    TestTimeSpan busyCalls;
};
TestPopulation testPopulation;
// Start of the running part, in microseconds and on the game's millisecond clock
unsigned testPopulationUs, testPopulationMs;
unsigned testPopulationRadarUs, testPopulationConvertUs, testPopulationRestUs, testPopulationStreamUs;
unsigned testPopulationPedCallUs, testPopulationCount;
bool testPopulationBusy, testPopulationBusyCars;

// Log how often a part of the run made pedestrians and cars, then start the next part.
void TestInputSnapPopulation(const char *label)
{
    const TestPopulation &p = testPopulation;
    if (strcmp(label, "-") != 0 && p.frames) {
        char detail[256];
        snprintf(detail, sizeof(detail),
                 "%s frames=%u noPeds=%u noCars=%u busy=%u/%u/%u run=%u peds=%u-%u call=%u vehicles=%u-%u call=%u "
                 "slots=%d/%d",
                 label, p.frames, p.frames - p.pedCalls, p.frames - p.carCalls, p.busy, p.busyCars, p.busyRest,
                 p.busyLongest, PortUpdateCounted(PORT_UPDATE_COUNT_PED_CREATED),
                 PortUpdateCounted(PORT_UPDATE_COUNT_PED_REMOVED), p.pedsMade,
                 PortUpdateCounted(PORT_UPDATE_COUNT_VEH_CREATED), PortUpdateCounted(PORT_UPDATE_COUNT_VEH_REMOVED),
                 p.carsMade, p.pedSlots, p.vehicleSlots);
        PortDiagEvent("test input: population", detail);
        // Average and longest time of each part, busyCalls over its own frames
        snprintf(detail, sizeof(detail),
                 "%s us radar=%u/%u convert=%u/%u rest=%u/%u pedCall=%u/%u carCall=%u/%u busyCalls=%u/%u", label,
                 (unsigned)(p.radar.total / p.frames), p.radar.most, (unsigned)(p.convert.total / p.frames),
                 p.convert.most, (unsigned)(p.rest.total / p.frames), p.rest.most,
                 (unsigned)(p.pedCall.total / p.frames), p.pedCall.most, (unsigned)(p.carCall.total / p.frames),
                 p.carCall.most, p.busyCars ? (unsigned)(p.busyCalls.total / p.busyCars) : 0, p.busyCalls.most);
        PortDiagEvent("test input: population", detail);
    }
    memset(&testPopulation, 0, sizeof(testPopulation));
}

// Record frame counters and linear heap memory for a labeled snap.
void TestInputSnapCounters(const Port3dsScriptStep &step)
{
    TestInputSnapPopulation(step.label);
    PortCountersSnap(step.label);
    // Snapshot linear heap usage only when the snap carries a label.
    if (strcmp(step.label, "-") != 0) {
        PortRenderLinearSnap(step.label);
        TestInputSnapFires(step);
        TestInputSnapWeapon(step.label);
        if (testRoadBlockWatch)
            TestInputSnapPursuit(step.label);
    }
}

// Log cannon shots and helicopter damage from the game's own state.
void TestInputAimWatch()
{
    char detail[160];
    uint32 now = CTimer::GetTimeInMilliseconds();
    uint32 fired = CWorld::Players[CWorld::PlayerInFocus].LastTimeBigGunFired;
    if (fired != testAimLastShot) {
        testAimLastShot = fired;
        testAimShots++;
        snprintf(detail, sizeof(detail), "%d dist=%.1f need=%.1f,%.1f error=%.1f,%.1f", testAimShots,
                 testAimPressSolution.distance, testAimPressSolution.yaw, testAimPressSolution.elevation,
                 testAimPressYawError, testAimPressElevationError);
        PortDiagEvent("test input: cannon", detail);
    }
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int k = 0; k < TEST_AIM_MAX; k++)
        if (testAimHelis[k].heli && !pool.IsValidPtr(testAimHelis[k].heli))
            testAimHelis[k].heli = NULL;
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || vehicle->GetModelIndex() != MODEL_POLMAV)
            continue;
        TestAimHeli *entry = NULL;
        for (int k = 0; k < TEST_AIM_MAX && !(entry && entry->heli == vehicle); k++)
            if (testAimHelis[k].heli == vehicle || (!entry && !testAimHelis[k].heli))
                entry = &testAimHelis[k];
        if (!entry)
            continue;
        bool down = vehicle->m_nPhysicalFlags.bRenderScorched ||
                    vehicle->AutoPilot.Mission == CAutoPilot::MISSION_HELI_CRASH_AND_BURN ||
                    vehicle->m_nHealth <= 0.0f;
        if (entry->heli != vehicle) {
            entry->heli = (CHeli *)vehicle;
            entry->down = down;
        } else if (testAimShots && now - testAimLastShot < AIM_HIT_WINDOW_MS && !entry->down &&
                   (down || vehicle->m_nHealth < entry->health - AIM_HIT_HEALTH)) {
            testAimHits++;
            testAimKills += down;
            CVector offset = vehicle->GetPosition() - FindPlayerCoors();
            snprintf(detail, sizeof(detail), "%d health=%.0f>%.0f dist=%.1f height=%.1f %s", testAimHits,
                     entry->health, vehicle->m_nHealth, offset.Magnitude(), offset.z, down ? "down" : "damaged");
            PortDiagEvent("test input: heli hit", detail);
        }
        entry->down = entry->down || down;
        entry->health = vehicle->m_nHealth;
    }
}

// Register pending roadblocks near the player and log every one the game creates.
void TestInputRoadBlockWatch()
{
    char detail[160];
    CVector player = FindPlayerCoors();
    int triggered = -1;
    for (int i = 0; i < testRoadBlockCount; i++) {
        TestRoadBlock &block = testRoadBlocks[i];
        if (block.slot >= 0) {
            bool armed = CRoadBlocks::aScriptRoadBlocks[block.slot].bSafeToCreate;
            if (block.armed && !armed) {
                // The game would create it again on each crossing of its range, into its own vans.
                triggered = i;
                CRoadBlocks::aScriptRoadBlocks[block.slot].bActive = false;
                block.slot = -1;
                block.used = true;
            }
            block.armed = armed;
            continue;
        }
        CVector2D centre((block.x1 + block.x2) * 0.5f, (block.y1 + block.y2) * 0.5f);
        if ((centre - CVector2D(player)).Magnitude() > ROADBLOCK_REGISTER_RANGE) {
            block.used = false;
            continue;
        }
        if (block.used)
            continue;
        bool ground1 = false, ground2 = false;
        CVector point1(block.x1, block.y1, 0.0f), point2(block.x2, block.y2, 0.0f);
        point1.z = CWorld::FindGroundZFor3DCoord(block.x1, block.y1, player.z + 3.0f, &ground1, NULL);
        point2.z = CWorld::FindGroundZFor3DCoord(block.x2, block.y2, player.z + 3.0f, &ground2, NULL);
        if (!ground1 || !ground2)
            continue;
        int slot = 0;
        while (slot < CRoadBlocks::MAXNUMSCRIPTROADBLOCKS && CRoadBlocks::aScriptRoadBlocks[slot].bActive)
            slot++;
        if (slot == CRoadBlocks::MAXNUMSCRIPTROADBLOCKS)
            continue;
        CRoadBlocks::RegisterScriptRoadBlock(point1, point2, false);
        block.slot = slot;
        block.armed = true;
    }

    // Cars placed this frame carry a pending-crew flag not seen last frame.
    CVehicle *flagged[TEST_ROADBLOCK_CARS];
    int flaggedCount = 0, fresh = 0, model = -1;
    CVector freshCentre(0.0f, 0.0f, 0.0f);
    CVehiclePool &pool = CPools::GetVehiclePool();
    for (int i = 0; i < pool.GetSize() && flaggedCount < TEST_ROADBLOCK_CARS; i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || !vehicle->m_nVehicleFlags.bCreateRoadBlockPeds)
            continue;
        flagged[flaggedCount++] = vehicle;
        bool seen = false;
        for (int k = 0; k < testRoadBlockCarCount; k++)
            seen = seen || testRoadBlockCars[k] == vehicle;
        if (seen)
            continue;
        fresh++;
        model = vehicle->GetModelIndex();
        freshCentre += vehicle->GetPosition();
    }
    memcpy(testRoadBlockCars, flagged, flaggedCount * sizeof(flagged[0]));
    testRoadBlockCarCount = flaggedCount;

    int crew = 0;
    CPedPool &peds = CPools::GetPedPool();
    for (int i = 0; i < peds.GetSize(); i++) {
        CPed *ped = peds.GetSlot(i);
        crew += ped && ped->GetPedType() == PEDTYPE_COP && ((CCopPed *)ped)->m_bRoadBlockCop;
    }
    testRoadBlockCrew = MAX(testRoadBlockCrew, crew);

    if (!fresh && triggered < 0)
        return;
    bool script = false;
    if (fresh)
        freshCentre *= 1.0f / fresh;
    if (triggered >= 0) {
        const TestRoadBlock &block = testRoadBlocks[triggered];
        CVector2D centre((block.x1 + block.x2) * 0.5f, (block.y1 + block.y2) * 0.5f);
        script = !fresh || (centre - CVector2D(freshCentre)).Magnitude() < ROADBLOCK_MATCH_RANGE;
        if (!fresh)
            freshCentre = CVector(centre.x, centre.y, player.z);
    }
    if (fresh) {
        if (script)
            testRoadBlocksScript++;
        else
            testRoadBlocksDynamic++;
        testRoadBlocksSwat += model == MODEL_ENFORCER;
        testRoadBlocksFbi += model == MODEL_FBIRANCH;
        testRoadBlocksArmy += model == MODEL_BARRACKS;
    }
    const char *unit = model == MODEL_ENFORCER   ? " swat"
                       : model == MODEL_FBIRANCH ? " fbi"
                       : model == MODEL_BARRACKS ? " army"
                                                 : "";
    snprintf(detail, sizeof(detail), "%d %s at %.0f,%.0f cars=%d model=%d%s dist=%.0f wanted=%d",
             testRoadBlocksScript + testRoadBlocksDynamic, script ? "script" : "dynamic", freshCentre.x, freshCentre.y,
             fresh, model, unit, (freshCentre - player).Magnitude(), (int)FindPlayerPed()->GetWantedLevel());
    PortDiagEvent("test input: roadblock", detail);
}

// Count every vehicle still stuck after the last frame with the vehicle nearest to it.
void TestInputStuckWatch()
{
    CVehiclePool &pool = CPools::GetVehiclePool();
    testStuckFrames++;
    for (int i = 0; i < pool.GetSize(); i++) {
        CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || !vehicle->GetIsStuck())
            continue;
        testStuckBodies++;
        CVehicle *nearest = NULL;
        float distance = vehicle->GetColModel().GetBoundRadius();
        for (int k = 0; k < pool.GetSize(); k++) {
            CVehicle *other = pool.GetSlot(k);
            if (!other || other == vehicle)
                continue;
            float gap = (other->GetPosition() - vehicle->GetPosition()).Magnitude();
            if (gap < distance + (nearest ? 0.0f : other->GetColModel().GetBoundRadius())) {
                nearest = other;
                distance = gap;
            }
        }
        TestStuckPair pair;
        memset(&pair, 0, sizeof(pair));
        pair.model = vehicle->GetModelIndex();
        pair.other = nearest ? nearest->GetModelIndex() : -1;
        pair.crewDue = vehicle->m_nVehicleFlags.bCreateRoadBlockPeds;
        pair.otherCrewDue = nearest && nearest->m_nVehicleFlags.bCreateRoadBlockPeds;
        int slot = 0;
        while (slot < testStuckPairCount &&
               (testStuckPairs[slot].model != pair.model || testStuckPairs[slot].other != pair.other ||
                testStuckPairs[slot].crewDue != pair.crewDue || testStuckPairs[slot].otherCrewDue != pair.otherCrewDue))
            slot++;
        if (slot == TEST_STUCK_PAIRS)
            continue;
        if (slot == testStuckPairCount)
            testStuckPairs[testStuckPairCount++] = pair;
        testStuckPairs[slot].frames++;
        testStuckPairs[slot].x = vehicle->GetPosition().x;
        testStuckPairs[slot].y = vehicle->GetPosition().y;
        testStuckPairs[slot].distance = nearest ? distance : 0.0f;
    }
}

// Log the most frequent stuck pairs since the last call and start over.
void TestInputStuckReport(const char *label)
{
    char detail[160];
    snprintf(detail, sizeof(detail), "%s frames=%d bodies=%d kinds=%d", label, testStuckFrames, testStuckBodies,
             testStuckPairCount);
    PortDiagEvent("test input: stuck", detail);
    for (int line = 0; line < TEST_STUCK_LINES; line++) {
        int top = -1;
        for (int i = 0; i < testStuckPairCount; i++)
            if (testStuckPairs[i].frames && (top < 0 || testStuckPairs[i].frames > testStuckPairs[top].frames))
                top = i;
        if (top < 0)
            break;
        const TestStuckPair &pair = testStuckPairs[top];
        snprintf(detail, sizeof(detail), "%s model=%d%s with=%d%s frames=%d last=%.1f,%.1f dist=%.1f", label,
                 pair.model, pair.crewDue ? " crew due" : "", pair.other, pair.otherCrewDue ? " crew due" : "",
                 pair.frames, pair.x, pair.y, pair.distance);
        PortDiagEvent("test input: stuck pair", detail);
        testStuckPairs[top].frames = 0;
    }
    testStuckPairCount = testStuckFrames = testStuckBodies = 0;
}

// Begin a drive step from the vehicle's present place.
void TestInputDriveStart(int index)
{
    CVehicle *vehicle = FindPlayerVehicle();
    if (!vehicle) {
        PortDiagEvent("test input: drive failed", "no vehicle");
        return;
    }
    CVector position = vehicle->GetPosition();
    // A chain of drive steps follows the lines between their points.
    bool chained = testDriveDone >= 0 && testDriveDone == index - 1;
    testDriveStep = index;
    testDriveStartX = chained ? (float)testInput.steps[index - 1].targetX : position.x;
    testDriveStartY = chained ? (float)testInput.steps[index - 1].targetY : position.y;
    if (vehicle == testDamageCar)
        testDriveOwnsTank = true;
    if (!testDriveLegOpen) {
        testDriveLegOpen = true;
        testDriveLegMetres = 0.0f;
        testDriveLegStart = CTimer::GetTimeInMilliseconds();
        testDriveLastX = position.x;
        testDriveLastY = position.y;
    }
}

// Accumulate the driven distance and log a finished drive step or leg.
void TestInputDriveUpdate()
{
    CVehicle *vehicle = FindPlayerVehicle();
    if (testDriveLegOpen && vehicle) {
        CVector position = vehicle->GetPosition();
        float dx = position.x - testDriveLastX, dy = position.y - testDriveLastY;
        testDriveLegMetres += sqrtf(dx * dx + dy * dy);
        testDriveLastX = position.x;
        testDriveLastY = position.y;
    }
    if (testDriveDone < 0)
        return;
    const Port3dsScriptStep &step = testInput.steps[testDriveDone];
    testDriveDone = -1;
    if (step.args[3]) {
        char detail[128];
        testDriveLegs++;
        testDriveLegOpen = false;
        snprintf(detail, sizeof(detail), "%d %s time=%.1fs distance=%.0fm at %.0f,%.0f stalls=%d", testDriveLegs,
                 step.label, (CTimer::GetTimeInMilliseconds() - testDriveLegStart) / 1000.0f, testDriveLegMetres,
                 testDriveLastX, testDriveLastY, testDriveStalls);
        PortDiagEvent("test input: leg", detail);
    }
    if (step.label[0]) {
        TestInputSnapReport(step);
        TestInputStuckReport(step.label);
    }
}

// Return how far a point lies beyond the lanes of the nearest road, negative inside them.
float TestInputRoadGap(float x, float y)
{
    float gap = ROAD_SEARCH_RANGE;
    for (int region = 0; region < NUM_PATH_MAP_AREAS; region++) {
        if (!ThePaths.pNodes[region] || !ThePaths.pAdjacentLinks[region])
            continue;
        for (int i = 0; i < ThePaths.NumNodesCarNodes[region]; i++) {
            CPathNode &node = ThePaths.pNodes[region][i];
            CVector from = node.GetCoors();
            if (fabsf(from.x - x) > ROAD_SEARCH_RANGE || fabsf(from.y - y) > ROAD_SEARCH_RANGE)
                continue;
            for (int k = 0; k < node.NumberAdjNodes; k++) {
                CNodeAddress other = ThePaths.pAdjacentNodes[region][node.IndexAdjacentNodes + k];
                CLinkAddress link = ThePaths.pAdjacentLinks[region][node.IndexAdjacentNodes + k];
                if (!ThePaths.IsRegionLoaded(other) || !ThePaths.IsRegionLoaded(link))
                    continue;
                CVector to = ThePaths.FindNodePointer(other)->GetCoors();
                const CCarPathLink *lanes = ThePaths.FindLinkPointer(link);
                float half = (lanes->LanesTo + lanes->LanesFro) * LANE_WIDTH * 0.5f;
                gap = MIN(gap, Port3dsScriptRoadGap(x, y, from.x, from.y, to.x, to.y, half));
            }
        }
    }
    return gap;
}

// Sample the ground under the driven tank and log where it leaves or regains the road.
void TestInputRoadWatch()
{
    CAutomobile *tank = TestInputPlayerRhino();
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (!tank || now - testRoadSampled < ROAD_SAMPLE_MS)
        return;
    testRoadSampled = now;
    CVector position = tank->GetPosition();
    float gap = TestInputRoadGap(position.x, position.y);
    bool off = gap > 0.0f;
    int ground[MAX_WHEELS];
    for (int i = 0; i < MAX_WHEELS; i++) {
        ground[i] = tank->m_aWheelRatios[i] < 1.0f ? tank->m_aWheelColPoints[i].GetSurfaceTypeB() : -1;
        off = off || !Port3dsScriptRoadSurface(ground[i]);
    }
    testRoadSamples++;
    testRoadOff += off;
    testRoadWorst = MAX(testRoadWorst, gap);
    if (off == testRoadOffNow && now - testRoadLogged < ROAD_LINE_MS)
        return;
    testRoadOffNow = off;
    testRoadLogged = now;
    char detail[160];
    snprintf(detail, sizeof(detail), "%s pos=%.1f,%.1f head=%.0f speed=%.1f gap=%.1f ground=%d,%d,%d,%d off=%d/%d",
             off ? "off" : "on", position.x, position.y, tank->GetHeading() * 180.0f / PI,
             tank->m_vecMoveSpeed.Magnitude() * 50.0f, gap, ground[0], ground[1], ground[2], ground[3], testRoadOff,
             testRoadSamples);
    PortDiagEvent("test input: road", detail);
    if (testAimOn) {
        snprintf(detail, sizeof(detail),
                 "camera=%.0f,%.0f rate=%.1f,%.1f target=%d dist=%.0f need=%.0f,%.0f gun=%.0f,%.0f",
                 testAimCameraYaw, testAimCameraElevation, testAimYawRate, testAimElevationRate, testAimTarget != NULL,
                 testAimSolution.distance, testAimSolution.yaw, testAimSolution.elevation,
                 tank->GunOrientation * 180.0f / PI, tank->GunElevation * 180.0f / PI);
        PortDiagEvent("test input: aim", detail);
    }
}

// Log the counters of scripted aiming, driving and roadblocks, then the pursuit as it stands.
void TestInputTally()
{
    char detail[200];
    snprintf(detail, sizeof(detail), "shots=%d hits=%d kills=%d roadblocks=%d script=%d dynamic=%d swat=%d fbi=%d "
                                     "army=%d officers=%d legs=%d stalls=%d",
             testAimShots, testAimHits, testAimKills, testRoadBlocksScript + testRoadBlocksDynamic,
             testRoadBlocksScript, testRoadBlocksDynamic, testRoadBlocksSwat, testRoadBlocksFbi, testRoadBlocksArmy,
             testRoadBlockCrew, testDriveLegs, testDriveStalls);
    PortDiagEvent("test input: tally", detail);
    snprintf(detail, sizeof(detail), "frames=%d range=%d reachable=%d aligned=%d need=%.1f..%.1f gunmax=%.1f",
             testAimFrames, testAimInRange, testAimReachable, testAimAligned, testAimNeedMin, testAimNeedMax,
             testAimGunMax);
    PortDiagEvent("test input: aim cone", detail);
    snprintf(detail, sizeof(detail), "limit=%.0f,%.0f peak=%.1f,%.1f fast=%d/%d", PORT3DS_AIM_YAW_RATE,
             PORT3DS_AIM_ELEVATION_RATE, testAimYawPeak, testAimElevationPeak, testAimFastTurns, testAimTurns);
    PortDiagEvent("test input: aim turn", detail);
    snprintf(detail, sizeof(detail), "tilt=%.0f steer=%.0f peak=%.1f above=%d seconds=%.1f longest=%.1f", testAimTilt,
             Port3dsAimCeiling(testAimTilt) - PORT3DS_AIM_CAMERA_ELEVATION, testAimPitchPeak, testAimAboveSpells,
             testAimAboveSeconds, testAimAboveLongest);
    PortDiagEvent("test input: aim cap", detail);
    snprintf(detail, sizeof(detail), "off=%d samples=%d worst=%.1f", testRoadOff, testRoadSamples, testRoadWorst);
    PortDiagEvent("test input: road tally", detail);
    TestInputSnapPursuit("tally");
    snprintf(detail, sizeof(detail), "missiles=%d hits=%d kills=%d", testJetShots, testJetHits, testJetKills);
    PortDiagEvent("test input: jet tally", detail);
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

// Log the vehicles near the player, his own left out, while traffic is off.
void TestInputTrafficReport(const char *label)
{
    CVehiclePool &pool = CPools::GetVehiclePool();
    const CVehicle *own = FindPlayerVehicle();
    const CVector player = FindPlayerCoors();
    int random = 0, parked = 0, mission = 0, nearestModel = -1;
    float nearest = TRAFFIC_CLEAR_RANGE;
    for (int i = 0; i < pool.GetSize(); i++) {
        const CVehicle *vehicle = pool.GetSlot(i);
        if (!vehicle || vehicle == own)
            continue;
        const float distance = (vehicle->GetPosition() - player).Magnitude();
        if (distance > TRAFFIC_CLEAR_RANGE)
            continue;
        const int source = vehicle->GetVehicleCreatedBy();
        random += source == RANDOM_VEHICLE;
        parked += source == PARKED_VEHICLE;
        mission += source != RANDOM_VEHICLE && source != PARKED_VEHICLE;
        if (distance < nearest) {
            nearest = distance;
            nearestModel = vehicle->GetModelIndex();
        }
    }
    char detail[128];
    snprintf(detail, sizeof(detail), "%s others=%d random=%d parked=%d mission=%d nearest=%d dist=%.0f", label,
             random + parked + mission, random, parked, mission, nearestModel, nearestModel < 0 ? 0.0f : nearest);
    PortDiagEvent("test input: traffic", detail);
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

// Destroy spawned test smoke emitters and extinguish test and player fires.
void TestInputFireTestClear(CPlayerPed *ped)
{
    int smokeCleared = 0;
    for (int i = 0; i < TEST_FIRE_SMOKE_COUNT; i++) {
        if (testFireSmoke[i]) {
            g_fxMan.DestroyFxSystem(testFireSmoke[i]);
            testFireSmoke[i] = NULL;
            smokeCleared++;
        }
    }
    int firesCleared = 0;
    for (int i = 0; i < TEST_FIRE_COUNT; i++) {
        if (testFireIds[i] != -1) {
            int32 idx = CTheScripts::GetActualScriptThingIndex(testFireIds[i], SCRIPT_THING_FIRE);
            if (idx >= 0 && idx < MAX_NUM_FIRES) {
                gFireManager.RemoveScriptFire((Int16)idx);
                firesCleared++;
            }
            testFireIds[i] = -1;
        }
    }
    testFireCorridorActive = false;
    testFireCjBurn = false;
    if (ped && ped->m_pFire) {
        ped->m_pFire->m_bCreatedByScript = false;
        ped->m_pFire->Extinguish();
    }
    char detail[64];
    snprintf(detail, sizeof(detail), "clear smoke=%d fires=%d", smokeCleared, firesCleared);
    PortDiagEvent("test input: firetest", detail);
}

// Spawn dense smoke emitters and script fires directly ahead of the camera.
void TestInputFireTestCorridor(CPlayerPed *ped)
{
    if (!ped)
        return;
    if (testFireCorridorActive)
        TestInputFireTestClear(ped);

    CVector pedPos = ped->GetPosition();
    CVector camPos = TheCamera.GetPosition();
    CVector fwd = TheCamera.GetForward();
    fwd.z = 0.0f;
    if (fwd.MagnitudeSqr() > 0.0001f) {
        fwd.Normalise();
    } else {
        float heading = ped->GetHeading();
        fwd = CVector(-sinf(heading), cosf(heading), 0.0f);
    }
    CVector right(fwd.y, -fwd.x, 0.0f);
    float baseZ = pedPos.z - ped->GetDistanceFromCentreOfMassToBaseOfModel();

    static const char *const smokeNames[TEST_FIRE_SMOKE_COUNT] = {"smoke30m", "smoke30lit", "smoke30m", "smoke30lit"};
    static const float smokeForward[TEST_FIRE_SMOKE_COUNT] = {3.0f, 3.6f, 4.3f, 5.0f};
    static const float smokeSide[TEST_FIRE_SMOKE_COUNT] = {-1.0f, 1.0f, -0.5f, 0.6f};
    int smokeSpawned = 0;
    for (int i = 0; i < TEST_FIRE_SMOKE_COUNT; i++) {
        CVector pos = camPos + fwd * smokeForward[i] + right * smokeSide[i];
        pos.z = baseZ + 0.35f;
        RwV3d rwPos;
        rwPos.x = pos.x;
        rwPos.y = pos.y;
        rwPos.z = pos.z;
        FxSystem_c *sys = g_fxMan.CreateFxSystem((char *)smokeNames[i], &rwPos, NULL, true);
        if (sys) {
            sys->SetRateMult(1.0f);
            sys->Play();
            testFireSmoke[i] = sys;
            smokeSpawned++;
        }
    }

    static const float fireForward[TEST_FIRE_COUNT] = {2.5f, 3.5f, 4.5f, 5.5f};
    static const float fireSide[TEST_FIRE_COUNT] = {-1.3f, 1.6f, -1.0f, 0.9f};
    static const Int32 fireStrength[TEST_FIRE_COUNT] = {3, 2, 3, 2};
    int firesSpawned = 0;
    for (int i = 0; i < TEST_FIRE_COUNT; i++) {
        CVector pos = camPos + fwd * fireForward[i] + right * fireSide[i];
        // Keep corridor fires outside player ignition range before cjburn starts.
        float dx = pos.x - pedPos.x;
        float dy = pos.y - pedPos.y;
        if (dx * dx + dy * dy < 1.5f * 1.5f) {
            float push = fireSide[i] < 0.0f ? -0.8f : 0.8f;
            pos += right * push;
        }
        bool ground = false;
        float gz = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, baseZ + 2.0f, &ground, NULL);
        pos.z = (ground && fabsf(gz - baseZ) <= 3.0f) ? gz : baseZ;
        Int32 id = gFireManager.StartScriptFire(pos, NULL, FIRE_DEFAULT_SIZE, true, 0, fireStrength[i]);
        testFireIds[i] = id;
        if (id != -1)
            firesSpawned++;
    }

    testFireCorridorActive = true;
    char detail[64];
    snprintf(detail, sizeof(detail), "corridor smoke=%d fires=%d", smokeSpawned, firesSpawned);
    PortDiagEvent("test input: firetest", detail);
}

// Keep corridor smoke and fires active while igniting the player ped.
void TestInputFireTestCjBurn(CPlayerPed *ped)
{
    if (!ped)
        return;
    if (!testFireCorridorActive)
        TestInputFireTestCorridor(ped);
    testFireCjBurn = true;
    ped->m_nPhysicalFlags.bNotDamagedByFlames = false;
    if (ped->m_nHealth < 80.0f)
        ped->m_nHealth = 80.0f;
    CFire *fire = ped->m_pFire;
    if (!fire || !fire->m_bActive)
        fire = gFireManager.StartFire(ped, NULL, FIRE_DEFAULT_SIZE, true, 10000, 0);
    if (fire)
        fire->m_nTimeToBurn = CTimer::GetTimeInMilliseconds() + 5000;
    char detail[64];
    snprintf(detail, sizeof(detail), "cjburn active=%d health=%.0f", fire ? 1 : 0, (double)ped->m_nHealth);
    PortDiagEvent("test input: firetest", detail);
}

void TestInputCarFiresClear()
{
    for (int i = 0; i < PORT3DS_CAR_FIRES_MAX; i++) {
        if (!testCarFires[i])
            continue;
        int32 fire = CTheScripts::GetActualScriptThingIndex(testCarFireIds[i], SCRIPT_THING_FIRE);
        if (fire >= 0 && fire < MAX_NUM_FIRES)
            gFireManager.RemoveScriptFire((Int16)fire);
        if (CPools::GetVehiclePool().IsValidPtr(testCarFires[i])) {
            CWorld::Remove(testCarFires[i]);
            delete testCarFires[i];
        }
        testCarFires[i] = NULL;
    }
}

// Park cars in rows of four facing the camera, each with an engine fire and a body fire.
void TestInputCarFires(CPlayerPed *ped, int count)
{
    TestInputCarFiresClear();
    char detail[64];
    int made = 0;
    if (count) {
        CStreaming::RequestModel(MODEL_ADMIRAL, STRFLAG_DONTDELETE);
        CStreaming::LoadAllRequestedModels(false);
        CVector forward = TheCamera.GetForward();
        forward.z = 0.0f;
        forward.Normalise();
        const CVector right(forward.y, -forward.x, 0.0f);
        const CVector base = ped->GetPosition();
        for (int i = 0; i < count && CStreaming::HasModelLoaded(MODEL_ADMIRAL); i++) {
            CVector position = base + forward * (7.0f + 7.0f * (i / 4)) + right * (4.0f * (i % 4) - 6.0f);
            bool ground = false;
            float z = CWorld::FindGroundZFor3DCoord(position.x, position.y, base.z + 3.0f, &ground, NULL);
            if (!ground || fabsf(z - base.z) > 6.0f)
                continue;
            CAutomobile *car = new CAutomobile(MODEL_ADMIRAL, MISSION_VEHICLE, true);
            car->SetPosition(CVector(position.x, position.y, z + car->GetDistanceFromCentreOfMassToBaseOfModel()));
            car->SetHeading(atan2f(forward.x, -forward.y));
            CWorld::Add(car);
            testCarFireIds[made] = gFireManager.StartScriptFire(car->GetPosition(), car, FIRE_DEFAULT_SIZE, true, 0, 2);
            testCarFires[made++] = car;
        }
    }
    snprintf(detail, sizeof(detail), "%d of %d", made, count);
    PortDiagEvent(made == count ? "test input: carfires" : "test input: carfires failed", detail);
}

// Hold each car below the burning health and restart its explosion countdown.
void TestInputCarFiresHold()
{
    for (int i = 0; i < PORT3DS_CAR_FIRES_MAX; i++) {
        if (!CPools::GetVehiclePool().IsValidPtr(testCarFires[i]))
            continue;
        testCarFires[i]->m_nHealth = VEHICLE_HEALTH_ON_FIRE - 1.0f;
        testCarFires[i]->m_BlowUpTimer = 0.0f;
    }
}

// Launch a main.scm mission by running the game's own launch command in a new script.
void TestInputMission(int index)
{
    char detail[96];
    const char *refused = NULL;
    if (CTheScripts::IsPlayerOnAMission() || CTheScripts::bAlreadyRunningAMissionScript)
        refused = "mission active";
    else if (CPad::GetPad(0)->IsDisabled() || CCutsceneMgr::IsCutsceneProcessing() ||
             TheCamera.GetScreenFadeStatus() != CLEAR_SCREEN ||
             CWorld::Players[0].PlayerState != CPlayerInfo::PLAYERSTATE_PLAYING)
        refused = "no player control";
    else if (index >= CTheScripts::NumberOfMissionScripts || !CTheScripts::MultiScriptArray[index].StartOfScriptIndex)
        refused = "no such mission";
    else if (CTheScripts::AllScriptsRunning())
        refused = "no free script";
    if (refused) {
        snprintf(detail, sizeof(detail), "%d %s", index, refused);
        PortDiagEvent("test input: mission failed", detail);
        return;
    }
    testMissionCode[0] = COMMAND_LOAD_AND_LAUNCH_MISSION_INTERNAL & 0xff;
    testMissionCode[1] = COMMAND_LOAD_AND_LAUNCH_MISSION_INTERNAL >> 8;
    testMissionCode[2] = ARGLIST_VALUE16;
    testMissionCode[3] = index & 0xff;
    testMissionCode[4] = index >> 8;
    testMissionCode[5] = COMMAND_TERMINATE_THIS_SCRIPT & 0xff;
    testMissionCode[6] = COMMAND_TERMINATE_THIS_SCRIPT >> 8;
    // The world script raises the mission flag before it launches a mission.
    if (CTheScripts::OnAMissionFlag)
        *(Int32 *)&CTheScripts::ScriptSpace[CTheScripts::OnAMissionFlag] = 1;
    CTheScripts::StartNewScript(testMissionCode);
    snprintf(detail, sizeof(detail), "%d offset=%d", index,
             (int)CTheScripts::MultiScriptArray[index].StartOfScriptIndex);
    PortDiagEvent("test input: mission", detail);
}

// Log each mission dialogue sound by its audio event number as it starts and ends.
void TestInputSpeechWatch()
{
    for (int slot = 0; slot < NUM_MISSION_DIALOGUE_SLOTS; slot++) {
        int event = AudioEngine.IsMissionAudioSampleFinished(slot) ? -1 : (int)AudioEngine.GetMissionAudioEvent(slot);
        if (event == testSpeech[slot])
            continue;
        char detail[32];
        if (testSpeech[slot] >= 0) {
            snprintf(detail, sizeof(detail), "%d ends", testSpeech[slot]);
            PortDiagEvent("test input: speech", detail);
        }
        if (event >= 0) {
            snprintf(detail, sizeof(detail), "%d starts", event);
            PortDiagEvent("test input: speech", detail);
        }
        testSpeech[slot] = event;
    }
}

// Release a live molotov at a point so mission projectile checks see a real throw.
void TestInputMolotov(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[96];
    int32 model = CWeaponInfo::GetWeaponInfo(WEAPONTYPE_MOLOTOV, WEAPONSKILL_STD)->GetModelId();
    CStreaming::RequestModel(model, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(true);
    bool added = CStreaming::HasModelLoaded(model) &&
                 CProjectileInfo::AddProjectile(ped, WEAPONTYPE_MOLOTOV,
                                                CVector((float)step.args[0], (float)step.args[1], (float)step.args[2]),
                                                0.0f, NULL, NULL);
    snprintf(detail, sizeof(detail), "%d,%d,%d", step.args[0], step.args[1], step.args[2]);
    PortDiagEvent(added ? "test input: molotov" : "test input: molotov failed", detail);
}

// Move the player inside the current area, standing on the nearest floor.
void TestInputPlace(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[96];
    if (FindPlayerVehicle()) {
        PortDiagEvent("test input: place failed", "in vehicle");
        return;
    }
    float x = (float)step.args[0], y = (float)step.args[1], z = (float)step.args[3];
    bool ground = false;
    float groundZ = CWorld::FindGroundZFor3DCoord(x, y, z + 1.0f, &ground, NULL);
    if (ground && fabsf(groundZ - z) <= 2.0f)
        z = groundZ;
    ped->Teleport(CVector(x, y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
    TestInputLook(ped, (float)step.args[2]);
    snprintf(detail, sizeof(detail), "%.0f,%.0f,%.1f ground=%d area=%d", x, y, z, ground ? 1 : 0,
             (int)CGame::currArea);
    PortDiagEvent("test input: place", detail);
}

// Arm the player, stand a pedestrian ahead, and switch gyro aiming on for this run only.
void TestInputLockTest(CPlayerPed *ped, int level)
{
    char detail[96];
    TestInputLockClear();
    if (level < 0) {
        PortDiagEvent("test input: locktest", "clear");
        return;
    }
    const int gun = CWeaponInfo::GetWeaponInfo(WEAPONTYPE_PISTOL, WEAPONSKILL_STD)->GetModelId();
    CStreaming::RequestModel(MODEL_MALE01, STRFLAG_DONTDELETE);
    CStreaming::RequestModel(gun, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(false);
    if (!ped || !CStreaming::HasModelLoaded(MODEL_MALE01) || !CStreaming::HasModelLoaded(gun) ||
        CPools::GetPedPool().GetNoOfFreeSpaces() <= 0) {
        PortDiagEvent("test input: locktest failed", "no player, model or free slot");
        return;
    }
    ped->GetPlayerData()->m_nChosenWeapon = ped->GiveWeapon(WEAPONTYPE_PISTOL, LOCK_TEST_AMMO, true);

    CVector place = ped->GetPosition() + ped->GetMatrix().GetForward() * LOCK_TEST_DISTANCE;
    place.z = CWorld::FindGroundZFor3DCoord(place.x, place.y, place.z + 2.0f, NULL, NULL) + 1.0f;
    CPed *target = new CCivilianPed(PEDTYPE_CIVMALE, MODEL_MALE01);
    target->SetCharCreatedBy(MISSION_CHAR);
    // The player's decision maker leaves an aimed gun unanswered.
    target->GetPedIntelligence()->SetPedDecisionMakerType(CDecisionMakerTypes::PLAYER_DECISION_MAKER);
    target->GetPedIntelligence()->AddTaskDefault(new CTaskSimpleStandStill(0, true, false, 8.0f), false);
    target->SetPosition(place);
    target->SetHeading(ped->GetHeading() + PI);
    CWorld::Add(target);
    CPopulation::ms_nTotalMissionPeds++;
    testLockPed = target;
    REGREF(target, (CEntity **)&testLockPed);

    testLockSavedMode = PortGyroGetMode();
    testLockSavedBreak = PortGyroGetLockBreak();
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSetLockBreak(level);
    testLockWatch = true;
    testLockHeld = false;
    testLockFrames = LOCK_LOG_FRAMES;
    testLockStart = testLockLineTime = CTimer::GetTimeInMilliseconds();
    testLockStep = 0.0f;
    snprintf(detail, sizeof(detail), "level=%d at %.1f,%.1f,%.1f", level, place.x, place.y, place.z);
    PortDiagEvent("test input: locktest", detail);
}

// Log the lock-on state with the camera direction and its largest turn in one frame, in degrees.
void TestInputLockLog(CPlayerPed *ped)
{
    const CVector &front = TheCamera.Cams[TheCamera.ActiveCam].Front;
    const float yaw = atan2f(-front.x, front.y) * 180.0f / PI;
    const float pitch = asinf(MAX(-1.0f, MIN(1.0f, front.z))) * 180.0f / PI;
    float turn = fabsf(yaw - testLockYaw);
    if (turn > 180.0f)
        turn = 360.0f - turn;
    testLockYaw = yaw;
    testLockStep = MAX(testLockStep, MAX(turn, fabsf(pitch - testLockPitch)));
    testLockPitch = pitch;

    const uint32 now = CTimer::GetTimeInMilliseconds();
    const bool locked = ped->GetWeaponLockOnTarget() != NULL;
    testLockFrames++;
    if (locked != testLockHeld)
        testLockFrames = 0;
    testLockHeld = locked;
    if (testLockFrames >= LOCK_LOG_FRAMES && now - testLockLineTime < LOCK_LOG_MS)
        return;
    char detail[128];
    snprintf(detail, sizeof(detail), "locked=%d target=%d free=%d frame=%d dt=%u yaw=%.2f pitch=%.2f step=%.2f",
             locked ? 1 : 0, locked && ped->GetWeaponLockOnTarget() == testLockPed ? 1 : 0,
             ped->GetPlayerData()->m_bFreeAiming ? 1 : 0, testLockFrames, (unsigned)(now - testLockLineTime), yaw,
             pitch, testLockStep);
    PortDiagEvent("test input: lock", detail);
    testLockLineTime = now;
    testLockStep = 0.0f;
}

// Switch gyro aiming for this run only and start logging the gun.
void TestInputGyroAim(bool on)
{
    if (!testGyroAimWatch)
        testGyroAimSavedMode = PortGyroGetMode();
    testGyroAimWatch = true;
    testGyroAimLogged = CTimer::GetTimeInMilliseconds();
    PortGyroSetMode(on ? PORT_GYRO_AIMING : PORT_GYRO_OFF);
    PortDiagEvent("test input: gyroaim", on ? "1" : "0");
}

// Log the player's vehicle, its gun and the camera in degrees:
// - the gun turns relative to the vehicle, the headings are the world's
void TestInputGyroAimLog()
{
    CVehicle *vehicle = FindPlayerVehicle();
    const uint32 now = CTimer::GetTimeInMilliseconds();
    if (!vehicle || vehicle->GetBaseVehicleType() != VEHICLE_TYPE_CAR || now - testGyroAimLogged < GYRO_AIM_LOG_MS)
        return;
    testGyroAimLogged = now;
    const CAutomobile *car = (const CAutomobile *)vehicle;
    const CCam &camera = TheCamera.Cams[TheCamera.ActiveCam];
    char detail[160];
    snprintf(detail, sizeof(detail), "model=%d gyro=%d mode=%d gun=%.2f,%.2f camera=%.2f,%.2f heading=%.2f",
             (int)vehicle->GetModelIndex(), PortGyroGetMode(), (int)camera.Mode, car->GunOrientation * 180.0f / PI,
             car->GunElevation * 180.0f / PI, atan2f(-camera.Front.x, camera.Front.y) * 180.0f / PI,
             asinf(MAX(-1.0f, MIN(1.0f, camera.Front.z))) * 180.0f / PI, vehicle->GetHeading() * 180.0f / PI);
    PortDiagEvent("test input: gun", detail);
}

// Scripted camera state:
// - the commanded move's step, pending until the camera is next processed
// - whether a move holds the camera, and its start on the game clock
// - the next path's start and look-at point, and whether the running path looks at a point
// - a requested return of the game camera, and one log line due after it
const Port3dsScriptStep *testCamStep;
bool testCamPending, testCamHeld;
uint32 testCamStart, testCamLogged;
float testCamHeading;
bool testCamFromSet, testCamLookSet, testCamLookFixed;
CVector testCamFrom, testCamLook;
enum { TEST_CAMERA_KEEP, TEST_CAMERA_CUT, TEST_CAMERA_EASE };
int testCamOff;
bool testCamBack;
// A place computed each frame is handed over as a move that stands still.
const float CAMERA_POSE_MS = 1000.0f;
const uint32 CAMERA_LOG_MS = 500;

CVector TestCameraPoint(const Port3dsScriptStep &step)
{
    return CVector((float)step.args[0], (float)step.args[1], (float)step.args[2]) / (float)PORT3DS_CAMERA_UNITS;
}

// Log the camera as last drawn, with its mode and who controls it.
void TestCameraLog(const char *state, uint32 elapsed)
{
    const CVector &position = TheCamera.GetPosition();
    CVector forward = TheCamera.GetForward();
    char detail[160];
    snprintf(detail, sizeof(detail), "%s t=%u pos=%.2f,%.2f,%.2f dir=%.1f,%.1f mode=%d control=%d", state,
             (unsigned)elapsed, position.x, position.y, position.z, atan2f(-forward.x, forward.y) * 180.0f / PI,
             asinf(MAX(-1.0f, MIN(1.0f, forward.z))) * 180.0f / PI, (int)TheCamera.Cams[TheCamera.ActiveCam].Mode,
             (int)TheCamera.WhoIsInControlOfTheCamera);
    PortDiagEvent("test input: camera", detail);
}

// Keep a camera command; the camera update acts on it with this frame's positions.
void TestInputCamera(const Port3dsScriptStep &step)
{
    switch (step.command) {
    case PORT3DS_SCRIPT_CAM_FROM:
        testCamFrom = TestCameraPoint(step);
        testCamFromSet = true;
        break;
    case PORT3DS_SCRIPT_CAM_LOOK:
        testCamLook = TestCameraPoint(step);
        testCamLookSet = step.args[3] == 0;
        break;
    case PORT3DS_SCRIPT_CAM_OFF:
        if (testCamStep)
            testCamOff = step.args[0] ? TEST_CAMERA_EASE : TEST_CAMERA_CUT;
        else
            PortDiagEvent("test input: camera", "off without a move");
        break;
    default:
        testCamStep = &step;
        testCamPending = true;
        testCamOff = TEST_CAMERA_KEEP;
        break;
    }
}

// Give the game camera back as mission scripts do, behind the player after a cut.
void TestCameraEnd(uint32 now)
{
    if (testCamHeld) {
        TheCamera.InitialiseScriptableComponents();
        if (testCamOff == TEST_CAMERA_EASE) {
            TheCamera.Restore();
        } else {
            TheCamera.RestoreWithJumpCut();
            TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
        }
        TestCameraLog(testCamOff == TEST_CAMERA_EASE ? "end ease" : "end cut", now - testCamStart);
        testCamBack = true;
        testCamLogged = now;
    }
    testCamStep = NULL;
    testCamPending = testCamHeld = false;
    testCamOff = TEST_CAMERA_KEEP;
}

// Take the camera as a mission script does: fixed, then carried by scripted moves.
// - a path is one timed engine move, and a look-at point one engine track
// - a place or look-at that follows the subject is handed over each frame
void TestCameraBegin(const Port3dsScriptStep &step, const CVector &place, const CVector &look, CVehicle *vehicle)
{
    bool path = step.command == PORT3DS_SCRIPT_CAM_PATH;
    TheCamera.InitialiseScriptableComponents();
    TheCamera.SetCamPositionForFixedMode(place, CVector(0.0f, 0.0f, 0.0f));
    TheCamera.TakeControlNoEntity(look, CCamera::TRANS_JUMP_CUT, SCRIPT_CAM_CONTROL);
    // Persisting keeps the last place when a frame falls after a move's end.
    TheCamera.PersistPosition(true);
    TheCamera.PersistLookAt(true);
    if (path) {
        CVector from = place, to = TestCameraPoint(step), at = look;
        TheCamera.VectorMoveLinear(&to, &from, (float)step.args[3], step.args[4] != 0);
        if (testCamLookFixed)
            TheCamera.VectorTrackLinear(&at, &at, (float)step.args[3], false);
    }
    testCamHeld = true;
    char detail[160];
    snprintf(detail, sizeof(detail), "%s %dms from=%.2f,%.2f,%.2f look=%s%.2f,%.2f,%.2f veh=%d",
             path ? "path" : step.command == PORT3DS_SCRIPT_CAM_TRACK ? "track" : "orbit", step.args[3], place.x,
             place.y, place.z, testCamLookFixed ? "" : "subject ", look.x, look.y, look.z,
             vehicle ? (int)vehicle->GetModelIndex() : -1);
    PortDiagEvent("test input: camera", detail);
}

// Start, carry or end the scripted move from the subject's place in this frame.
void TestCameraUpdate()
{
    if (!testCamStep && !testCamBack)
        return;
    CPlayerPed *ped = FindPlayerPed();
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (testCamBack && now - testCamLogged >= CAMERA_LOG_MS) {
        testCamBack = false;
        TestCameraLog("game", now - testCamLogged);
    }
    if (!testCamStep || !ped)
        return;
    const Port3dsScriptStep &step = *testCamStep;
    if (!testCamPending && testCamOff == TEST_CAMERA_KEEP && now - testCamStart >= (uint32)step.args[3])
        testCamOff = TEST_CAMERA_CUT;
    if (testCamOff != TEST_CAMERA_KEEP) {
        TestCameraEnd(now);
        return;
    }
    CVehicle *vehicle = FindPlayerVehicle();
    CPhysical *subject = vehicle ? (CPhysical *)vehicle : (CPhysical *)ped;
    CVector centre = subject->GetPosition();
    float heading = subject->GetHeading() * 180.0f / PI;
    bool path = step.command == PORT3DS_SCRIPT_CAM_PATH;
    bool begin = testCamPending;
    if (begin) {
        testCamPending = testCamBack = false;
        testCamStart = testCamLogged = now;
        testCamHeading = heading;
        testCamLookFixed = path && testCamLookSet;
    }
    CVector offset(0.0f, 0.0f, 0.0f);
    if (step.command == PORT3DS_SCRIPT_CAM_TRACK)
        Port3dsCameraTrackOffset(step, heading, &offset.x, &offset.y, &offset.z);
    else if (step.command == PORT3DS_SCRIPT_CAM_ORBIT)
        Port3dsCameraOrbitOffset(step, testCamHeading, now - testCamStart, &offset.x, &offset.y, &offset.z);
    CVector place = centre + offset;
    if (begin) {
        if (path) {
            place = testCamFromSet ? testCamFrom : TheCamera.GetPosition();
            testCamFromSet = false;
        }
        TestCameraBegin(step, place, testCamLookFixed ? testCamLook : centre, vehicle);
    }
    if (!path)
        TheCamera.VectorMoveLinear(&place, &place, CAMERA_POSE_MS, false);
    if (!testCamLookFixed)
        TheCamera.VectorTrackLinear(&centre, &centre, CAMERA_POSE_MS, false);
    if (now - testCamLogged >= CAMERA_LOG_MS) {
        testCamLogged = now;
        TestCameraLog("move", now - testCamStart);
    }
}

// Texture slots of the clothes command's body parts, in the order of their names.
const int testClothesSlots[PORT3DS_CLOTHES_PARTS] = {
    CLOTHES_TEX_SHIRT, CLOTHES_TEX_HEAD,    CLOTHES_TEX_TROUSERS, CLOTHES_TEX_SHOES,  CLOTHES_TEX_NECKLACE,
    CLOTHES_TEX_WATCH, CLOTHES_TEX_GLASSES, CLOTHES_TEX_HAT,      CLOTHES_TEX_EXTRA1,
};

// Put a clothing item into the player's clothes description, as a shop does.
void TestInputClothes(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[96];
    char texture[PORT3DS_CLOTHES_TEXTURE + 1];
    Port3dsScriptClothesTexture(step, texture);
    const int slot = testClothesSlots[step.args[0]];
    CPedClothesDesc *clothes = ped->GetPlayerData()->m_pClothes;
    const uint32 oldTexture = clothes->GetTexture(slot);
    const uint32 oldModel = clothes->GetModel(CClothes::GetTextureDependency(slot));
    clothes->SetTextureAndModel(strcmp(texture, "-") ? texture : NULL, strcmp(step.label, "-") ? step.label : NULL,
                                slot);
    snprintf(detail, sizeof(detail), "%s %s %s", Port3dsScriptClothesPart(step.args[0]), texture, step.label);
    // A name missing from the player image would crash the next rebuild.
    if (!CClothesBuilder::AreClothesKeysInImage(*clothes)) {
        clothes->SetTextureAndModel(oldTexture, oldModel, slot);
        PortDiagEvent("test input: clothes failed", detail);
        return;
    }
    PortDiagEvent("test input: clothes", detail);
}

// Rebuild the player model from the clothes description and the body statistics.
void TestInputRebuild(CPlayerPed *ped)
{
    char detail[96];
    // The game itself leaves a driving player as he is.
    if (ped->GetPedState() == PED_DRIVING) {
        PortDiagEvent("test input: rebuild failed", "in a vehicle");
        return;
    }
    CClothes::RebuildPlayer(ped, false);
    snprintf(detail, sizeof(detail), "fat=%.0f muscle=%.0f", CStats::GetStatValue(FAT),
             CStats::GetStatValue(BODY_MUSCLE));
    PortDiagEvent("test input: rebuild", detail);
}

// Scripted vehicle or train the player drives, and its step while loading.
const Port3dsScriptStep *testVehicleStep;
CVehicle *testVehicle;
// Rotor and propeller speeds the game gives aircraft that a script starts in flight.
const float VEHICLE_ROTOR_SPEED = 0.22f;
const float VEHICLE_PROPELLER_SPEED = 0.18f;
// Train configurations of an engine and three carriages, and their vehicle count.
enum
{
    TRAIN_PASSENGER_CONFIG = 5,
    TRAIN_FREIGHT_CONFIG = 3,
    TRAIN_CARS = 4,
};
// Farthest track from the given point that still places a train, in metres.
const float TRAIN_TRACK_RANGE = 50.0f;

// Remove the scripted vehicle or train made before, after putting the player out.
void TestInputVehicleRemove(CPlayerPed *ped)
{
    TestInputEjectPed(ped);
    CVehicle *vehicle = testVehicle;
    if (!vehicle)
        return;
    vehicle->CleanUpOldReference((CEntity **)&testVehicle);
    testVehicle = NULL;
    if (vehicle->GetBaseVehicleType() == VEHICLE_TYPE_TRAIN) {
        CTrain::RemoveOneMissionTrain((CTrain *)vehicle);
        CTrain::DisableRandomTrains(false);
    } else {
        CWorld::Remove(vehicle);
        delete vehicle;
    }
}

// Load the scene at a scripted vehicle's or train's point before it is created.
void TestInputVehicleStart(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    const char *failed =
        step.command == PORT3DS_SCRIPT_TRAIN ? "test input: train failed" : "test input: vehicle failed";
    if (testBurn || CPools::GetVehiclePool().IsValidPtr(testBurnPlane)) {
        PortDiagEvent(failed, "burn aircraft active");
        return;
    }
    if (testDamage || CPools::GetVehiclePool().IsValidPtr(testDamageCar)) {
        PortDiagEvent(failed, "damage car active");
        return;
    }
    if (CGame::currArea != AREA_MAIN_MAP) {
        PortDiagEvent(failed, "in an interior");
        return;
    }
    if (testWantedLevel <= 0)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    TestInputVehicleRemove(ped);
    const bool high = step.args[4] != PORT3DS_SCRIPT_NO_HEIGHT;
    float x = (float)step.args[0], y = (float)step.args[1];
    PortRenderNotifyWarp();
    CTimer::Stop();
    CStreaming::LoadSceneCollision(CVector(x, y, 0.0f));
    // The player waits on the ground below while the scene loads.
    bool ground = false;
    float z = CWorld::FindGroundZFor3DCoord(x, y, 1000.0f, &ground, NULL);
    if (!ground)
        z = high ? (float)step.args[4] : 20.0f;
    ped->Teleport(CVector(x, y, z + ped->GetDistanceFromCentreOfMassToBaseOfModel()), false);
    TestInputLook(ped, (float)step.args[2]);
    CStreaming::LoadScene(CVector(x, y, high ? (float)step.args[4] : z));
    CTimer::Update();
    testVehicleStep = &step;
    testInteriorSettling = false;
    testInputHold = true;
    testInputHoldStart = TestInputNow();
    testInputQuietSince = 0;
}

// Seat the player as driver the way a mission warps him into a vehicle.
void TestInputVehicleSeat(CPlayerPed *ped, CVehicle *vehicle)
{
    ped->GetPedIntelligence()->FlushImmediately(false);
    CTaskSimpleCarSetPedInAsDriver task(vehicle, NULL);
    task.SetIsWarpingPedIntoCar();
    task.ProcessPed(ped);
    TheCamera.RestoreWithJumpCut();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
    testVehicle = vehicle;
    REGREF(vehicle, (CEntity **)&testVehicle);
}

// Find the track piece nearest a point, and the point on that piece.
float TestInputTrainTrack(const CVector &place, bool high, Int32 *track, Int32 *node, CVector *nearest)
{
    float best = 1.0e9f;
    for (Int32 type = 0; type < TTYPE_NUMBEROFTHEM; type++) {
        for (Int32 i = 0; i < NumTrackNodes[type]; i++) {
            const CVector from = pTrackNodes[type][i].GetCoors();
            CVector along = pTrackNodes[type][(i + 1) % NumTrackNodes[type]].GetCoors() - from;
            CVector offset = place - from;
            const float rise = along.z;
            // A point without a height is compared on the map only.
            if (!high)
                along.z = offset.z = 0.0f;
            float length = along.MagnitudeSqr();
            float part = length > 0.0f ? DotProduct(offset, along) / length : 0.0f;
            part = part < 0.0f ? 0.0f : part > 1.0f ? 1.0f : part;
            float away = (along * part - offset).Magnitude();
            if (away < best) {
                best = away;
                *track = type;
                *node = i;
                *nearest = from + along * part;
                nearest->z = from.z + rise * part;
            }
        }
    }
    return best;
}

// Place a mission train on the nearest track, facing nearest the given heading.
void TestInputTrainCreate(CPlayerPed *ped, const Port3dsScriptStep &step)
{
    char detail[160];
    const bool freight = strcmp(step.label, "freight") == 0;
    const int engineModel = freight ? MODEL_FREIGHT : MODEL_STREAK;
    const int carriageModel = freight ? MODEL_FREIFLAT : MODEL_STREAKC;
    CStreaming::RequestModel(engineModel, STRFLAG_DONTDELETE);
    CStreaming::RequestModel(carriageModel, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(false);
    const bool loaded = CStreaming::HasModelLoaded(engineModel) && CStreaming::HasModelLoaded(carriageModel);

    const bool high = step.args[4] != PORT3DS_SCRIPT_NO_HEIGHT;
    const CVector place((float)step.args[0], (float)step.args[1], high ? (float)step.args[4] : 0.0f);
    CVector start = place;
    Int32 track = TTYPE_MAIN, node = 0;
    const float away = TestInputTrainTrack(place, high, &track, &node, &start);
    CVector along =
        pTrackNodes[track][(node + 1) % NumTrackNodes[track]].GetCoors() - pTrackNodes[track][node].GetCoors();
    // Trains run in node order or against it, whichever is nearer the heading.
    const float heading = DEGTORAD((float)step.args[2]);
    const bool direction = along.y * cosf(heading) - along.x * sinf(heading) > 0.0f;

    CTrain *engine = NULL;
    if (loaded && away <= TRAIN_TRACK_RANGE) {
        // The game's train missions also clear other trains off the track first.
        CTrain::RemoveAllTrains();
        if (CPools::GetVehiclePool().GetNoOfFreeSpaces() >= TRAIN_CARS)
            CTrain::CreateMissionTrain(start, direction, freight ? TRAIN_FREIGHT_CONFIG : TRAIN_PASSENGER_CONFIG,
                                       &engine, NULL, node, track, true);
    }
    CStreaming::SetModelIsDeletable(engineModel);
    CStreaming::SetModelTxdIsDeletable(engineModel);
    CStreaming::SetModelIsDeletable(carriageModel);
    CStreaming::SetModelTxdIsDeletable(carriageModel);
    if (!engine) {
        snprintf(detail, sizeof(detail), "%s loaded=%d track=%d node=%d away=%.0f free=%d", step.label, loaded ? 1 : 0,
                 (int)track, (int)node, away, (int)CPools::GetVehiclePool().GetNoOfFreeSpaces());
        PortDiagEvent("test input: train failed", detail);
        return;
    }
    CTrain::DisableRandomTrains(true);
    // The player takes the place of the driver the game seats.
    if (engine->pDriver)
        CTheScripts::RemoveThisPed(engine->pDriver);
    CTrain::SetTrainSpeed(engine, (float)step.args[3]);
    TestInputVehicleSeat(ped, engine);
    const CVector &at = engine->GetPosition();
    snprintf(detail, sizeof(detail), "%s track=%d node=%d dir=%d away=%.0f at %.0f,%.0f,%.1f head=%.0f speed=%d",
             step.label, (int)track, (int)node, direction ? 1 : 0, away, at.x, at.y, at.z,
             engine->GetHeading() * 180.0f / PI, step.args[3]);
    PortDiagEvent("test input: train", detail);
}

// Create the scripted vehicle as a mission script does and seat the player as driver.
void TestInputVehicleCreate(CPlayerPed *ped)
{
    const Port3dsScriptStep &step = *testVehicleStep;
    testVehicleStep = NULL;
    char detail[160];
    if (!ped) {
        PortDiagEvent(step.command == PORT3DS_SCRIPT_TRAIN ? "test input: train failed" : "test input: vehicle failed",
                      "no player");
        return;
    }
    if (step.command == PORT3DS_SCRIPT_TRAIN) {
        TestInputTrainCreate(ped, step);
        return;
    }
    // A label of digits is a model number, anything else a model name.
    char *end;
    int32 model = (int32)strtol(step.label, &end, 10);
    if (*end && !CModelInfo::GetModelInfo(step.label, &model))
        model = -1;
    if (model < 0 || CModelInfo::IsVehicleModelType(model) < 0 || CModelInfo::IsTrainModel(model)) {
        snprintf(detail, sizeof(detail), "%s is no vehicle this command creates", step.label);
        PortDiagEvent("test input: vehicle failed", detail);
        return;
    }
    CStreaming::RequestModel(model, STRFLAG_DONTDELETE);
    CStreaming::LoadAllRequestedModels(false);
    if (!CStreaming::HasModelLoaded(model) || CPools::GetVehiclePool().GetNoOfFreeSpaces() <= 0) {
        CStreaming::SetModelIsDeletable(model);
        CStreaming::SetModelTxdIsDeletable(model);
        PortDiagEvent("test input: vehicle failed", "model not loaded or pool full");
        return;
    }
    const bool high = step.args[4] != PORT3DS_SCRIPT_NO_HEIGHT;
    if (step.args[5] != PORT3DS_SCRIPT_ANY_EXTRA)
        CVehicleModelInfo::SetComponentsToUse((int8)step.args[5], -1);
    CVehicle *vehicle = CCarCtrl::CreateCarForScript(
        model, CVector((float)step.args[0], (float)step.args[1], high ? (float)step.args[4] : SCRIPT_FIND_GROUND_Z),
        false);
    CStreaming::SetModelIsDeletable(model);
    CStreaming::SetModelTxdIsDeletable(model);
    vehicle->SetHeading(DEGTORAD((float)(step.args[2] < 0 ? step.args[2] + 360 : step.args[2])));
    // The game set its wheels down facing north, so they are set down again.
    if (!high && vehicle->GetBaseVehicleType() == VEHICLE_TYPE_CAR)
        ((CAutomobile *)vehicle)->PlaceOnRoadProperly();
    else if (!high && vehicle->GetBaseVehicleType() == VEHICLE_TYPE_BIKE)
        ((CBike *)vehicle)->PlaceOnRoadProperly();
    vehicle->UpdateRwMatrix();
    vehicle->SetMoveSpeed(vehicle->GetMatrix().GetForward() * (step.args[3] / 50.0f));
    vehicle->SetTurnSpeed(0.0f, 0.0f, 0.0f);
    if (high && vehicle->GetVehicleType() == VEHICLE_TYPE_PLANE) {
        CPlane *plane = (CPlane *)vehicle;
        // A mission starts a plane in flight like this, wheels up where they retract.
        plane->IsAlreadyFlying();
        plane->m_fEngineSpeed = VEHICLE_PROPELLER_SPEED;
        if (plane->pFlyingHandling->fGearUpResMult < 1.0f)
            plane->SetGearUp();
        // A Hydra's nozzles point back for forward flight.
        if (model == MODEL_HYDRA)
            plane->m_nSuspensionHydraulics = 0;
    } else if (high && vehicle->GetVehicleType() == VEHICLE_TYPE_HELI) {
        ((CAutomobile *)vehicle)->m_aWheelAngularVelocity[1] = VEHICLE_ROTOR_SPEED;
    }
    TestInputVehicleSeat(ped, vehicle);
    const CVector &at = vehicle->GetPosition();
    snprintf(detail, sizeof(detail), "%s model=%d at %.0f,%.0f,%.1f head=%d speed=%d air=%d", step.label, (int)model,
             at.x, at.y, at.z, step.args[2], step.args[3], high ? 1 : 0);
    PortDiagEvent("test input: vehicle", detail);
}

// Return whether the cutscene archive holds a cutscene of this name.
bool TestCutsceneKnown(const char *name)
{
    CDirectory directory(CUTSCENE_DIR_SIZE);
    directory.ReadDirFile("ANIM\\CUTS.IMG");
    char file[CUTSCENE_NAME_LENGTH + 4];
    snprintf(file, sizeof(file), "%s.CUT", name);
    uint32 posn, size;
    return directory.FindItem(file, posn, size);
}

// Make one area's buildings the visible ones, as a mission does around an interior cutscene.
void TestCutsceneArea(int area)
{
    if (CGame::currArea == area)
        return;
    CGame::currArea = area;
    CStreaming::RemoveBuildingsNotInArea(area);
}

// Start playing a cutscene by name: the screen fades out before it loads.
void TestInputCutscene(const Port3dsScriptStep &step)
{
    char detail[64];
    const char *refused = NULL;
    if (!TestCutsceneKnown(step.label))
        refused = "no such cutscene";
    else if (testCutStage != TEST_CUT_IDLE || CCutsceneMgr::IsCutsceneProcessing())
        refused = "cutscene active";
    else if (CPad::GetPad(0)->IsDisabled() || TheCamera.GetScreenFadeStatus() != CLEAR_SCREEN ||
             CWorld::Players[0].PlayerState != CPlayerInfo::PLAYERSTATE_PLAYING)
        refused = "no player control";
    if (refused) {
        snprintf(detail, sizeof(detail), "%s %s", step.label, refused);
        PortDiagEvent("test input: cutscene failed", detail);
        return;
    }
    snprintf(testCutName, sizeof(testCutName), "%s", step.label);
    testCutArea = step.args[0];
    // The skip presses of a scripted run would end it in its first frames.
    testCutscenesKept = true;
    TheCamera.SetFadeColour(0, 0, 0);
    TheCamera.Fade(TEST_CUT_FADE, CCamera::FADE_OUT);
    testCutStage = TEST_CUT_FADING;
    snprintf(detail, sizeof(detail), "%s area=%d", testCutName, testCutArea);
    PortDiagEvent("test input: cutscene", detail);
}

// End the cutscene played by name and give the game back, as a mission does.
void TestCutsceneEnd(const char *result, bool failed)
{
    char detail[64];
    CCutsceneMgr::DeleteCutsceneData();
    TestCutsceneArea(testCutAreaBefore);
    // The cutscene loaded its own place, which may be far from the player.
    CPlayerPed *ped = FindPlayerPed();
    if (ped) {
        CTimer::Stop();
        CStreaming::LoadScene(ped->GetPosition());
        CTimer::Update();
    }
    TheCamera.RestoreWithJumpCut();
    TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
    TheCamera.Fade(TEST_CUT_FADE, CCamera::FADE_IN);
    testCutStage = TEST_CUT_IDLE;
    snprintf(detail, sizeof(detail), "%s %s", testCutName, result);
    PortDiagEvent(failed ? "test input: cutscene failed" : "test input: cutscene", detail);
}

// Carry the cutscene played by name through the steps a mission script takes.
void TestCutsceneUpdate()
{
    char detail[64];
    switch (testCutStage) {
    case TEST_CUT_FADING:
        if (TheCamera.GetFading())
            break;
        testCutAreaBefore = CGame::currArea;
        TestCutsceneArea(testCutArea);
        CCutsceneMgr::LoadCutsceneData(testCutName);
        testCutLoadFrames = TEST_CUT_LOAD_FRAMES;
        testCutStage = TEST_CUT_LOADING;
        break;
    case TEST_CUT_LOADING:
        if (!CCutsceneMgr::IsCutsceneLoaded()) {
            if (--testCutLoadFrames <= 0)
                TestCutsceneEnd("not loaded", true);
            break;
        }
        // Cars and people at its place would stand in the picture.
        CWorld::ClearExcitingStuffFromArea(CCutsceneMgr::GetCutsceneOffset(), CUTSCENE_CLEAR_AREA_RADIUS, true);
        CCutsceneMgr::StartCutscene();
        TheCamera.Fade(TEST_CUT_FADE, CCamera::FADE_IN);
        testCutStage = TEST_CUT_PLAYING;
        snprintf(detail, sizeof(detail), "%s started clock=%u", testCutName, (unsigned)testInputClock);
        PortDiagEvent("test input: cutscene", detail);
        break;
    case TEST_CUT_PLAYING:
        if (!CCutsceneMgr::HasCutsceneFinished())
            break;
        TheCamera.Fade(0.0f, CCamera::FADE_OUT);
        testCutStage = TEST_CUT_ENDING;
        break;
    case TEST_CUT_ENDING:
        if (!TheCamera.GetFading())
            TestCutsceneEnd(CCutsceneMgr::WasCutsceneSkipped() ? "skipped" : "over", false);
        break;
    default:
        break;
    }
}

// Hold the game's HUD switches off and drop a help text that is up.
void TestHudHold()
{
    CTheScripts::bDisplayHud = false;
    CHud::bScriptDontDisplayRadar = true;
    CHud::bScriptDontDisplayAreaName = true;
    CHud::bScriptDontDisplayVehicleName = true;
    CHud::m_Wants_To_Draw_3dMarkers = false;
    if (CHud::m_HelpMessage[0]) {
        CHud::SetHelpMessage(NULL, true, false, false);
        // The game keeps a help text while a cutscene or a title is up.
        if (!CHud::m_HelpMessage[0])
            PortDiagEvent("test input: hud", "help text dropped");
    }
}

// Hide the top screen HUD for a shot, or put it back as it was:
// - level 1 leaves out the texts too, level 2 also the help box and the script's drawing
void TestInputHud(bool shown, int level)
{
    bool textsHidden = level >= 1, overlaysHidden = level >= 2;
    if (overlaysHidden != testOverlaysHidden) {
        testOverlaysHidden = overlaysHidden;
        PortDiagEvent("test input: hud", overlaysHidden ? "overlays hidden" : "overlays shown");
    }
    if (textsHidden != testTextsHidden) {
        testTextsHidden = textsHidden;
        PortDiagEvent("test input: hud", textsHidden ? "texts hidden" : "texts shown");
    }
    if (shown == !testHudHidden) {
        PortDiagEvent("test input: hud", shown ? "already shown" : "already hidden");
        return;
    }
    testHudHidden = !shown;
    if (shown) {
        CTheScripts::bDisplayHud = testHudInfo;
        CHud::bScriptDontDisplayRadar = testHudRadarOff;
        CHud::bScriptDontDisplayAreaName = testHudAreaOff;
        CHud::bScriptDontDisplayVehicleName = testHudVehicleOff;
        CHud::m_Wants_To_Draw_3dMarkers = testHudMarkers;
    } else {
        testHudInfo = CTheScripts::bDisplayHud;
        testHudRadarOff = CHud::bScriptDontDisplayRadar;
        testHudAreaOff = CHud::bScriptDontDisplayAreaName;
        testHudVehicleOff = CHud::bScriptDontDisplayVehicleName;
        testHudMarkers = CHud::m_Wants_To_Draw_3dMarkers;
        TestHudHold();
    }
    PortDiagEvent("test input: hud", shown ? "shown" : "hidden");
}

// Run pending script commands and release holds once streaming finishes.
void TestInputCommandUpdate()
{
    char detail[160];
    CPlayerPed *ped = FindPlayerPed();
    testMissionKey = 0;
    TestInputSpeechWatch();
    // Keep the pad active each frame so the idle camera never starts.
    CPad::GetPad(0)->LastTimeTouched = CTimer::GetTimeInMilliseconds();
    // Reassert script-pinned clock and weather so game ticks cannot drift them.
    if (testClockHeld &&
        (CClock::GetGameClockHours() != testClockHours || CClock::GetGameClockMinutes() != testClockMinutes))
        CClock::SetGameClock(testClockHours, testClockMinutes, 0);
    if (testWeatherHeld)
        CWeather::ForceWeatherNow(testWeatherType);
    if (testWantedClean)
        CWanted::SetMaximumWantedLevel(WANTED_CLEAN);
    // Maintain scripted wanted stars and keep random heli slots occupied by scripted helis.
    if (testWantedLevel > 0 && ped) {
        CWanted::SetMaximumWantedLevel(testWantedMax);
        CWanted *wanted = ped->GetPlayerWanted();
        TestInputClearWantedBackoff(wanted);
        if (wanted && wanted->GetWantedLevel() < testWantedLevel)
            ped->SetWantedLevelNoDrop(testWantedLevel);
        TestInputSyncHelis();
    }
    if (testPhotoForced && !CWeapon::ms_bTakePhoto)
        TestInputPhotoRestore();
    if (testHealthHold && ped && ped->m_nHealth > 0.0f && ped->m_nHealth < (float)testHealthHold)
        ped->m_nHealth = (float)testHealthHold;
    // Keep burning CJ alive and visibly alight while the cjburn fixture is active.
    if (testFireCjBurn && ped) {
        if (ped->m_nHealth < 80.0f)
            ped->m_nHealth = 80.0f;
        if (ped->m_pFire && ped->m_pFire->m_bActive) {
            ped->m_pFire->m_nTimeToBurn = CTimer::GetTimeInMilliseconds() + 5000;
        } else {
            ped->m_nPhysicalFlags.bNotDamagedByFlames = false;
            gFireManager.StartFire(ped, NULL, FIRE_DEFAULT_SIZE, true, 10000, 0);
        }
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
        case PORT3DS_SCRIPT_FIRE_TEST:
            failedTag = "test input: firetest failed";
            break;
        case PORT3DS_SCRIPT_MISSION:
            failedTag = "test input: mission failed";
            break;
        case PORT3DS_SCRIPT_MOLOTOV:
            failedTag = "test input: molotov failed";
            break;
        case PORT3DS_SCRIPT_CAR_FIRES:
            failedTag = "test input: carfires failed";
            break;
        case PORT3DS_SCRIPT_PLACE:
            failedTag = "test input: place failed";
            break;
        case PORT3DS_SCRIPT_CLOTHES:
            failedTag = "test input: clothes failed";
            break;
        case PORT3DS_SCRIPT_REBUILD:
            failedTag = "test input: rebuild failed";
            break;
        case PORT3DS_SCRIPT_VEHICLE:
            failedTag = "test input: vehicle failed";
            break;
        case PORT3DS_SCRIPT_TRAIN:
            failedTag = "test input: train failed";
            break;
        default:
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
            TestInputWanted(ped, step.args[0], step.args[1]);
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
        case PORT3DS_SCRIPT_CUE:
            testCueStep = strcmp(step.label, "-") != 0 ? testInputStep : -1;
            if (testCueStep < 0)
                break;
            // A cue names the script as well, so the name step follows.
            // fall through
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
            PortDescribeScales(false);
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
        case PORT3DS_SCRIPT_HEAP_FILL:
            testHeapKeepBytes = step.args[1] ? step.args[0] * 1024 : -1;
            snprintf(detail, sizeof(detail), "keep=%dKiB every=%d taken=%lu", step.args[0], step.args[1],
                     (unsigned long)PortMemoryTestFill((size_t)step.args[0] * 1024));
            PortDiagEvent("test input: heapfill", detail);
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
        case PORT3DS_SCRIPT_REMAP: {
            testStoredLayout = step.args[0] != 0;
            snprintf(detail, sizeof(detail), "remap %d", testStoredLayout ? 1 : 0);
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
        case PORT3DS_SCRIPT_PHOTO:
            PortDiagEvent("test input: photo",
                          FrontEndMenuManager.m_PrefsSavePhotosToGallery ? "gallery=on" : "gallery=forced");
            if (!FrontEndMenuManager.m_PrefsSavePhotosToGallery) {
                FrontEndMenuManager.m_PrefsSavePhotosToGallery = true;
                testPhotoForced = true;
            }
            CWeapon::ms_bTakePhoto = true;
            break;
        case PORT3DS_SCRIPT_FIRE_TEST:
            if (step.args[0] == PORT3DS_FIRE_TEST_CORRIDOR)
                TestInputFireTestCorridor(ped);
            else if (step.args[0] == PORT3DS_FIRE_TEST_CJBURN)
                TestInputFireTestCjBurn(ped);
            else
                TestInputFireTestClear(ped);
            break;
        case PORT3DS_SCRIPT_SHOT:
            PortShotTake(testInputName[0] ? testInputName : "run", step.label);
            break;
        case PORT3DS_SCRIPT_GYRO_LOG:
            PortGyroCaptureStart(step.args[0]);
            snprintf(detail, sizeof(detail), "%d", step.args[0]);
            PortDiagEvent("test input: gyrolog", detail);
            break;
        case PORT3DS_SCRIPT_TOUCH:
            testTouchHeld = step.args[2] != 0;
            if (testTouchHeld) {
                testTouchX = step.args[0];
                testTouchY = step.args[1];
            }
            break;
        case PORT3DS_SCRIPT_AIM_HELI:
            testAimOn = step.args[0] != 0;
            testAimTilt = (float)step.args[1];
            testAimAboveNow = false;
            testAimTarget = NULL;
            testAimPressFrames = 0;
            testAimLastShot = CWorld::Players[CWorld::PlayerInFocus].LastTimeBigGunFired;
            testRoadBlockWatch = true;
            snprintf(detail, sizeof(detail), "on tilt=%d", step.args[1]);
            PortDiagEvent("test input: aimheli", testAimOn ? detail : "off");
            break;
        case PORT3DS_SCRIPT_DRIVE:
            TestInputDriveStart((int)(&step - testInput.steps));
            break;
        case PORT3DS_SCRIPT_ROADBLOCK:
            testRoadBlockWatch = true;
            if (testRoadBlockCount == TEST_ROADBLOCK_MAX) {
                PortDiagEvent("test input: roadblock failed", "list full");
                break;
            }
            testRoadBlocks[testRoadBlockCount].x1 = (float)step.args[0];
            testRoadBlocks[testRoadBlockCount].y1 = (float)step.args[1];
            testRoadBlocks[testRoadBlockCount].x2 = (float)step.args[2];
            testRoadBlocks[testRoadBlockCount].y2 = (float)step.args[3];
            testRoadBlocks[testRoadBlockCount].used = false;
            testRoadBlocks[testRoadBlockCount++].slot = -1;
            break;
        case PORT3DS_SCRIPT_TALLY:
            TestInputTally();
            break;
        case PORT3DS_SCRIPT_MISSION:
            TestInputMission(step.args[0]);
            break;
        case PORT3DS_SCRIPT_MISSION_KEY:
            testMissionKey = step.args[0];
            snprintf(detail, sizeof(detail), "%c", testMissionKey);
            PortDiagEvent("test input: missionkey", detail);
            break;
        case PORT3DS_SCRIPT_HEALTH:
            testHealthHold = step.args[0];
            snprintf(detail, sizeof(detail), "health %d", testHealthHold);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_CAR_FIRES:
            TestInputCarFires(ped, step.args[0]);
            break;
        case PORT3DS_SCRIPT_FLAME_SHARE:
            PortFxFillSetFlameShare(step.args[0]);
            snprintf(detail, sizeof(detail), "flameshare %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_MOLOTOV:
            TestInputMolotov(ped, step);
            break;
        case PORT3DS_SCRIPT_PLACE:
            TestInputPlace(ped, step);
            break;
        case PORT3DS_SCRIPT_GYRO_RATE:
            PortGyroInjectRate(step.args[0], step.args[1], step.args[2]);
            snprintf(detail, sizeof(detail), "%d %d %d", step.args[0], step.args[1], step.args[2]);
            PortDiagEvent("test input: gyrorate", detail);
            break;
        case PORT3DS_SCRIPT_LOCK_TEST:
            TestInputLockTest(ped, step.args[0]);
            break;
        case PORT3DS_SCRIPT_GYRO_AIM:
            TestInputGyroAim(step.args[0] != 0);
            break;
        case PORT3DS_SCRIPT_MAP_ROADS: {
            int32 links, dropped;
            CRadar::PortSetMapRoads(step.args[0] != 0);
            CRadar::PortGetMapRoadLinks(&links, &dropped);
            snprintf(detail, sizeof(detail), "maproads %d links=%d dropped=%d", step.args[0], (int)links,
                     (int)dropped);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_MAP_UPSCALE:
            CRadar::PortSetMapUpscale(step.args[0] != 0);
            snprintf(detail, sizeof(detail), "mapupscale %d", step.args[0]);
            PortDiagEvent("test input", detail);
            break;
        case PORT3DS_SCRIPT_OPAQUE_SORT: {
            bool enabled = step.args[0] != 0;
            snprintf(detail, sizeof(detail), "opaque_sort %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_EARLY_DEPTH: {
            bool enabled = step.args[0] != 0;
            snprintf(detail, sizeof(detail), "early_depth %d", enabled ? 1 : 0);
            PortDiagEvent("test input", detail);
            break;
        }
        case PORT3DS_SCRIPT_QUIT:
            // Request shutdown through RsGlobal.quit just like a Home button exit.
            TestInputLocalLightClear();
            if (testFireCorridorActive || testFireCjBurn)
                TestInputFireTestClear(ped);
            PortGyroCaptureStop();
            TestInputPhotoRestore();
            TestRhythmEnd();
            testRhythmOn = false;
            if (testHudHidden)
                TestInputHud(true, 0);
            testHealthHold = 0;
            TestInputCarFiresClear();
            PortFxFillSetFlameShare(-1);
            TestInputLockClear();
            TestInputGyroAimClear();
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
            TestInputStripReset();
            for (int i = 0; i < TEST_MAX_HELIS; i++) {
                if (testHelis[i] && CPools::GetVehiclePool().IsValidPtr(testHelis[i]))
                    testHelis[i]->CleanUpOldReference((CEntity **)&testHelis[i]);
                testHelis[i] = NULL;
            }
            PortRequestExit("Script");
            break;
        case PORT3DS_SCRIPT_CUTSCENES:
            testCutscenesKept = step.args[0] != 0;
            PortDiagEvent("test input: cutscenes", testCutscenesKept ? "kept" : "skipped");
            break;
        case PORT3DS_SCRIPT_LOAD_SAVE: {
            // The game was loaded at the start; this step reports where the player stands.
            const CVector &place = ped->GetPosition();
            snprintf(detail, sizeof(detail), "slot %d loaded at %.1f,%.1f,%.1f area=%d", step.args[0], place.x,
                     place.y, place.z, (int)CGame::currArea);
            PortDiagEvent("test input: loadsave", detail);
            break;
        }
        case PORT3DS_SCRIPT_CAM_FROM:
        case PORT3DS_SCRIPT_CAM_LOOK:
        case PORT3DS_SCRIPT_CAM_PATH:
        case PORT3DS_SCRIPT_CAM_TRACK:
        case PORT3DS_SCRIPT_CAM_ORBIT:
        case PORT3DS_SCRIPT_CAM_OFF:
            TestInputCamera(step);
            break;
        case PORT3DS_SCRIPT_CLOTHES:
            TestInputClothes(ped, step);
            break;
        case PORT3DS_SCRIPT_BODY:
            CStats::SetStatValue(FAT, (float)step.args[0]);
            CStats::SetStatValue(BODY_MUSCLE, (float)step.args[1]);
            snprintf(detail, sizeof(detail), "fat=%d muscle=%d", step.args[0], step.args[1]);
            PortDiagEvent("test input: body", detail);
            break;
        case PORT3DS_SCRIPT_REBUILD:
            TestInputRebuild(ped);
            break;
        case PORT3DS_SCRIPT_VEHICLE:
        case PORT3DS_SCRIPT_TRAIN:
            TestInputVehicleStart(ped, step);
            break;
        case PORT3DS_SCRIPT_SOUND_FILE:
            TestInputSoundFile(step.label);
            break;
        case PORT3DS_SCRIPT_CUTSCENE:
            TestInputCutscene(step);
            break;
        case PORT3DS_SCRIPT_HUD:
            TestInputHud(step.args[0] != 0, step.args[1]);
            break;
        case PORT3DS_SCRIPT_RHYTHM:
            TestRhythmEnd();
            testRhythmOn = step.args[0] != 0;
            testRhythmMiss = step.args[1];
            snprintf(detail, sizeof(detail), "%s miss=%d%%", testRhythmOn ? "on" : "off", testRhythmMiss);
            PortDiagEvent("test input: rhythm", detail);
            break;
        case PORT3DS_SCRIPT_CHASE:
            // A new place beside the same kind of target keeps the target and its trail.
            if (!step.args[3] || testChaseStep < 0 ||
                strcmp(step.label, testInput.steps[testChaseStep].label) != 0)
                TestInputChaseEnd();
            if (step.args[3])
                testChaseStep = (int)(&step - testInput.steps);
            break;
        case PORT3DS_SCRIPT_MISSION_VAR:
            TestInputMissionVariable(step);
            break;
        case PORT3DS_SCRIPT_AIM_JET:
            testJetRange = step.args[0];
            testJetTarget = NULL;
            testJetPressFrames = 0;
            snprintf(detail, sizeof(detail), "range %d", testJetRange);
            PortDiagEvent("test input: aimjet", detail);
            break;
        case PORT3DS_SCRIPT_AIR_START:
            TestInputAirStart(step);
            break;
        case PORT3DS_SCRIPT_FLY:
            TestInputFlyStart((int)(&step - testInput.steps));
            break;
        default:
            break;
        }
    }
    if (testSweepStep >= 0 && !testInputHold && ped)
        TestInputSweepMove(ped);
    if (testBurnPlane)
        TestInputBurnMove();
    if (testDamageCar)
        TestInputDamageMove();
    if (testRoadBlockWatch && ped) {
        TestInputAimWatch();
        TestInputRoadBlockWatch();
        TestInputStuckWatch();
    }
    if (testDriveStep >= 0) {
        TestInputDriveUpdate();
        TestInputRoadWatch();
    }
    TestInputCarFiresHold();
    if (testMissionVarCount)
        TestInputMissionVariableWatch();
    if (testInputActive)
        TestInputJetWatch();
    if (testLockWatch && ped)
        TestInputLockLog(ped);
    if (testGyroAimWatch)
        TestInputGyroAimLog();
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
    if (testVehicleStep) {
        TestInputVehicleCreate(ped);
        return;
    }
    const char *holdTag = testInteriorSettling ? "test input: enex" : "test input: warp";
    testInteriorSettling = false;
    snprintf(detail, sizeof(detail), "%s after %llums requests=%d", loaded ? "loaded" : "timed out",
             (unsigned long long)(now - testInputHoldStart), requests);
    PortDiagEvent(holdTag, detail);
}

// Hash the bytes of a saved game's file, returning false when it cannot be read.
bool TestSaveFileHash(int slot, uint32 *bytes, uint32 *hash)
{
    char name[MAX_PATH];
    PcSaveHelper.GenerateGameFilename(slot, name);
    s_native file = CFileMgr::OpenFile(name, "rb");
    if (!file)
        return false;
    char block[512];
    int32 count;
    *bytes = 0;
    *hash = 2166136261u;
    while ((count = CFileMgr::Read(file, block, sizeof(block))) > 0) {
        for (int32 i = 0; i < count; i++)
            *hash = (*hash ^ (uint8)block[i]) * 16777619u;
        *bytes += (uint32)count;
    }
    CFileMgr::CloseFile(file);
    return true;
}

// Ask for the script's saved game the way the main menu's load option does.
void TestLoadSaveRequest()
{
    char detail[96];
    testLoadAsked = true;
    if (!TestSaveFileHash(testLoadSlot, &testLoadBytes, &testLoadHash) ||
        !CGenericGameStorage::CheckSlotDataValid(testLoadSlot)) {
        // A new game follows, without the script that was written for the saved one.
        snprintf(detail, sizeof(detail), "loadsave slot %d missing or damaged", testLoadSlot + 1);
        PortDiagEvent("test input: script error", detail);
        testInputLoaded = false;
        testLoadSlot = -1;
        return;
    }
    CGame::bMissionPackGame = 0;
    FrontEndMenuManager.WantsToLoad = true;
    snprintf(detail, sizeof(detail), "slot %d asked bytes=%u fnv=%08x", testLoadSlot + 1, (unsigned)testLoadBytes,
             (unsigned)testLoadHash);
    PortDiagEvent("test input: loadsave", detail);
}

// Log whether the saved game's file still holds the bytes that were loaded.
void TestLoadSaveVerify()
{
    if (testLoadSlot < 0)
        return;
    uint32 bytes = 0, hash = 0;
    bool same = TestSaveFileHash(testLoadSlot, &bytes, &hash) && bytes == testLoadBytes && hash == testLoadHash;
    char detail[96];
    snprintf(detail, sizeof(detail), "slot %d file %s bytes=%u fnv=%08x", testLoadSlot + 1,
             same ? "unchanged" : "CHANGED", (unsigned)bytes, (unsigned)hash);
    PortDiagEvent("test input: loadsave", detail);
}

}  // namespace

void PortTestHarnessInit()
{
    if (PortTestEtc1BenchRequested()) {
        PortDiagEvent("test switch", "etc1 bench");
        PortEtc1Bench();
    }
    testNewGame = PortTestNewGameRequested();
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
    repeatableStart = false;
    // Load the optional draw-distance scale override file when present on disk.
    char drawDistanceFile[32];
    bool drawDistanceFound = PortReadDrawDistanceFile(drawDistanceFile, sizeof(drawDistanceFile)) >= 0;
    PortDrawDistanceLoad(drawDistanceFound ? drawDistanceFile : NULL);
    // Load the optional low-detail vehicle LOD scale override when present.
    char vehicleLodFile[32];
    bool vehicleLodFound = PortReadVehicleLodFile(vehicleLodFile, sizeof(vehicleLodFile)) >= 0;
    PortVehicleLodLoad(vehicleLodFound ? vehicleLodFile : NULL);
    PortDescribeScales(true);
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
}

void PortTestHarnessOnPlayingStart()
{
    repeatableStart = PortRepeatable();
}

void PortTestHarnessTickPlaying()
{
    // Initialize repeatable gameplay from fixed state on the first active frame.
    // - Seed the random generator deterministically before world updates begin.
    // - Reset snap counters so loading presents are excluded from measurements.
    // - Defer population spawning until just before player control begins.
    if (repeatableStart) {
        repeatableStart = false;
        CGeneral::SetRandomSeed(PortRepeatableSeed(2));
        PortCountersSnap("-");
    }
    if (testHeapKeepBytes >= 0)
        PortMemoryTestFill((size_t)testHeapKeepBytes);
    if (testSkip)
        TestSkipUpdate();
    TestInputSoundStart();
    PortShotPoll();
    // Run scripted warp and snap commands before the idle step.
    if (testInputActive)
        TestInputCommandUpdate();
    if (testCutStage != TEST_CUT_IDLE)
        TestCutsceneUpdate();
    // Advance draw-comparison captures once player control has started.
    if (testDrawCompare && testControlLogged)
        DrawCompareUpdate();
}

void PortTestHarnessApplyInput(Port3dsInputState *input, bool *outSkipPress)
{
    if (testInputActive)
        TestInputApply(input);
    if (outSkipPress)
        *outSkipPress = testSkipPress;
}

bool PortTestHarnessApplyTouch(int *x, int *y, unsigned touchKey, uint32_t *down, uint32_t *held, uint32_t *up)
{
    if (!testInputActive)
        return false;
    *down &= ~touchKey;
    *held &= ~touchKey;
    *up &= ~touchKey;
    if (testTouchHeld)
        *held |= touchKey;
    if (testTouchHeld && !testTouchWasHeld)
        *down |= touchKey;
    if (!testTouchHeld && testTouchWasHeld)
        *up |= touchKey;
    testTouchWasHeld = testTouchHeld;
    *x = testTouchX;
    *y = testTouchY;
    return true;
}

bool PortTestHarnessDefaultLayout()
{
    return testInputActive && !testStoredLayout;
}

int PortTestHarnessBottomScreenMode(int persisted)
{
    return testBottomScreenOverride >= 0 ? testBottomScreenOverride : persisted;
}

int PortTestHarnessTopHudMode(int persisted)
{
    return testTopHudOverride >= 0 ? testTopHudOverride : persisted;
}

bool PortTestHudHidden()
{
    return testHudHidden;
}

bool PortTestTextsHidden()
{
    return testTextsHidden && !testCueDrawing && !FrontEndMenuManager.m_field5c && !PortRenderIsBottomPass();
}

bool PortTestOverlaysHidden()
{
    return testOverlaysHidden && !FrontEndMenuManager.m_field5c && !PortRenderIsBottomPass();
}

// Cue layout in top screen pixels, and the time before its end that changes the colours.
static const float CUE_BOX_SIDE = 12.0f;
static const float CUE_BOX_TOP = 18.0f;
static const float CUE_BOX_BOTTOM = 106.0f;
static const float CUE_MARGIN = 24.0f;
static const float CUE_WORD_TOP = 13.0f;
static const float CUE_WORD_SCALE_X = 1.9f;
static const float CUE_WORD_SCALE_Y = 3.4f;
static const float CUE_SECONDS_WIDTH = 90.0f;
static const float CUE_TEXT_TOP = 78.0f;
static const float CUE_TEXT_SCALE_X = 0.75f;
static const float CUE_TEXT_SCALE_Y = 1.2f;
static const unsigned CUE_ENDING_MS = 1000;

// Print one line of a cue, narrowed when it is wider than maxWidth.
static void TestCuePrint(const char *text, float x, float y, float scaleX, float scaleY, float maxWidth,
                         uint8 orientation, const CRGBA &colour)
{
    char gxt[PORT3DS_SCRIPT_CUE_TEXT + 1];
    AsciiToGxtChar(text, gxt);
    CFont::SetOrientation(orientation);
    CFont::SetColor(colour);
    CFont::SetScale(scaleX, scaleY);
    const float width = CFont::GetStringWidth(gxt, true, false);
    if (width > maxWidth)
        CFont::SetScale(scaleX * maxWidth / width, scaleY);
    CFont::PrintString(x, y, gxt);
}

void PortTestDrawCue()
{
    if (!testInputActive || testCueStep < 0 || PortRenderIsBottomPass())
        return;
    const Port3dsScriptStep &cue = testInput.steps[testCueStep];
    const unsigned end = Port3dsInputScriptCueEnd(testInput, testCueStep);
    const unsigned left = end > testInputClock ? end - testInputClock : 0;
    const bool ending = left <= CUE_ENDING_MS;
    char word[PORT3DS_SCRIPT_NAME_MAX];
    for (int i = 0; i < PORT3DS_SCRIPT_NAME_MAX; i++)
        word[i] = cue.label[i] >= 'a' && cue.label[i] <= 'z' ? (char)(cue.label[i] - 'a' + 'A') : cue.label[i];
    char seconds[12];
    snprintf(seconds, sizeof(seconds), "%u", (left + 999) / 1000);
    char text[PORT3DS_SCRIPT_CUE_TEXT + 1];
    Port3dsScriptCueText(cue, text);

    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    const CFontDetails saved = CFont::GetDetails();
    const float width = (float)RsGlobal.screenWidth;
    CSprite2d::DrawRect(CRect(CUE_BOX_SIDE, CUE_BOX_TOP, width - CUE_BOX_SIDE, text[0] ? CUE_BOX_BOTTOM : CUE_TEXT_TOP),
                        ending ? CRGBA(150, 0, 0, 235) : CRGBA(0, 0, 0, 215));

    CFont::SetBackground(false, false);
    CFont::SetJustify(false);
    CFont::SetProportional(true);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetCentreSize(width);
    CFont::SetWrapx(width);
    CFont::SetRightJustifyWrap(0.0f);
    CFont::SetSlant(0.0f);
    CFont::SetAlphaFade(255.0f);
    CFont::SetEdge(0);
    CFont::SetDropShadowPosition(0);
    const float inner = width - 2.0f * CUE_MARGIN;
    const CRGBA white(255, 255, 255, 255), yellow(255, 225, 0, 255);
    testCueDrawing = true;
    TestCuePrint(word, CUE_MARGIN, CUE_WORD_TOP, CUE_WORD_SCALE_X, CUE_WORD_SCALE_Y, inner - CUE_SECONDS_WIDTH,
                 FO_LEFT, ending ? yellow : white);
    TestCuePrint(seconds, width - CUE_MARGIN, CUE_WORD_TOP, CUE_WORD_SCALE_X, CUE_WORD_SCALE_Y, CUE_SECONDS_WIDTH,
                 FO_RIGHT, yellow);
    if (text[0])
        TestCuePrint(text, CUE_MARGIN, CUE_TEXT_TOP, CUE_TEXT_SCALE_X, CUE_TEXT_SCALE_Y, inner, FO_LEFT, white);
    testCueDrawing = false;
    CFont::RenderFontBuffer();
    CFont::SetDetails(saved);
}

bool PortTestMissionKeyDown(int key)
{
    return testMissionKey != 0 && key == testMissionKey;
}

bool PortTestHarnessNewGameActive()
{
    return testNewGame;
}

bool PortTestHarnessShouldAutoStartNewGame()
{
    // The main menu asks this first, which is when a saved game is asked for.
    if (testLoadSlot >= 0 && !testLoadAsked)
        TestLoadSaveRequest();
    return testNewGame;
}

bool PortTestControlLogged()
{
    return testControlLogged;
}

bool PortTestSkipEnabled()
{
    return testSkip;
}

void PortTestHarnessShutdown()
{
    PortShotShutdown();
    TestInputSoundStop();
    TestInputLocalLightClear();
    TestLoadSaveVerify();
#ifdef GTASA_3DS_GARAGE_CHECK
    PortGarageCheckWrite("exit");
#endif
#ifdef GTASA_3DS_COLL_SELECT_CHECK
    PortCollSelectCheckWrite("exit");
#endif
}

bool PortTestSaveRefused(const char *action, int slot)
{
    if (!testSavesRefused)
        return false;
    char detail[32];
    if (slot >= 0)
        snprintf(detail, sizeof(detail), "%s slot %d", action, slot + 1);
    else
        snprintf(detail, sizeof(detail), "%s", action);
    PortDiagEvent("test input: save refused", detail);
    return true;
}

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

// Set the scripted densities again after the game scripts and before anything spawns.
// The end of any mission puts both multipliers back to one in the middle of a frame.
void PortTestTrafficUpdate()
{
    if (!testInputActive)
        return;
    if (testDensityHeld) {
        CPopulation::PedDensityMultiplier = testDensityPeds / 100.0f;
        CCarCtrl::CarDensityMultiplier = testDensityCars / 100.0f;
    }
    if (testTrafficOff) {
        CPopulation::PedDensityMultiplier = 0.0f;
        CCarCtrl::CarDensityMultiplier = 0.0f;
    }
}

// Time loading and the two population calls, and count what the calls make.
void PortTestPopulationMark(int mark)
{
    TestPopulation &p = testPopulation;
    const unsigned now = PortStreamUs();
    const unsigned part = now - testPopulationUs;
    switch (mark) {
    case PORT_POPULATION_LOAD:
        testPopulationMs = CTimer::GetCurrentTimeInMilleseconds();
        testPopulationConvertUs = 0;
        break;
    case PORT_POPULATION_STREAM:
        testPopulationRadarUs = part;
        testPopulationStreamUs = now;
        break;
    case PORT_POPULATION_CONVERTED:
        testPopulationConvertUs = part;
        break;
    case PORT_POPULATION_LOADED:
        testPopulationRestUs = now - testPopulationStreamUs - testPopulationConvertUs;
        testPopulationBusy = CTimer::GetCurrentTimeInMilleseconds() - testPopulationMs >= GAME_STREAMING_BUSY_TIME;
        break;
    case PORT_POPULATION_FRAME: {
        p.frames++;
        p.busy += testPopulationBusy;
        p.busyCars += testPopulationBusy;
        testPopulationBusyCars = testPopulationBusy;
        testPopulationPedCallUs = 0;
        p.busyRest += testPopulationRestUs >= GAME_STREAMING_BUSY_TIME * 1000;
        p.busyRun = testPopulationBusy ? p.busyRun + 1 : 0;
        p.busyLongest = MAX(p.busyLongest, p.busyRun);
        p.radar.Add(testPopulationRadarUs);
        p.convert.Add(testPopulationConvertUs);
        p.rest.Add(testPopulationRestUs);
        CPedPool &peds = CPools::GetPedPool();
        CVehiclePool &vehicles = CPools::GetVehiclePool();
        p.pedSlots = MAX(p.pedSlots, peds.GetSize() - peds.GetNoOfFreeSpaces());
        p.vehicleSlots = MAX(p.vehicleSlots, vehicles.GetSize() - vehicles.GetNoOfFreeSpaces());
        break;
    }
    case PORT_POPULATION_PEDS:
        p.pedCalls++;
        testPopulationMs = CTimer::GetCurrentTimeInMilleseconds();
        testPopulationCount = PortUpdateCounted(PORT_UPDATE_COUNT_PED_CREATED);
        break;
    case PORT_POPULATION_PEDS_DONE:
        p.pedCall.Add(part);
        p.pedsMade += PortUpdateCounted(PORT_UPDATE_COUNT_PED_CREATED) - testPopulationCount;
        testPopulationPedCallUs = part;
        if (!testPopulationBusyCars &&
            CTimer::GetCurrentTimeInMilleseconds() - testPopulationMs >= GAME_STREAMING_BUSY_TIME) {
            testPopulationBusyCars = true;
            p.busyCars++;
        }
        break;
    case PORT_POPULATION_CARS:
        p.carCalls++;
        testPopulationCount = PortUpdateCounted(PORT_UPDATE_COUNT_VEH_CREATED);
        break;
    case PORT_POPULATION_CARS_DONE:
        p.carCall.Add(part);
        if (testPopulationBusyCars)
            p.busyCalls.Add(testPopulationPedCallUs + part);
        p.carsMade += PortUpdateCounted(PORT_UPDATE_COUNT_VEH_CREATED) - testPopulationCount;
        break;
    }
    testPopulationUs = PortStreamUs();
}

// True while a script keeps the parked car generators from making cars.
bool PortTestTrafficOff()
{
    return testInputActive && testTrafficOff;
}

// Wall milliseconds between the log lines of a stunt jump in the air.
const u64 STUNT_JUMP_LOG_MS = 500;

// Log a unique stunt jump of the game as its manager sees it:
// - stage is 0 started, 1 in the air, 2 landed, 3 finished and 4 inside a start box
// - a jump starts from its box at 20 m/s or more, on a frame without a collision
// - game time runs slower than wall time while the jump lasts
void PortTestStuntJump(int stage, int jump, CVehicle *vehicle, bool reward)
{
    static const char *const names[] = {"started", "air", "landed", "finished", "box"};
    static CVector start, last;
    static float top;
    static uint32 startGame;
    static u64 startWall, logged;
    char detail[192];
    if (stage == 4) {
        snprintf(detail, sizeof(detail), "%d %s speed=%.1f collisions=%d", jump, names[stage],
                 vehicle->m_vecMoveSpeed.Magnitude() * 50.0f, (int)vehicle->m_nNoOfCollisionRecords);
        PortDiagEvent("test input: stunt jump", detail);
        return;
    }
    u64 now = osGetTime();
    CVector position = vehicle ? vehicle->GetPosition() : last;
    if (stage == 0) {
        start = position;
        top = position.z;
        startGame = CTimer::GetTimeInMilliseconds();
        startWall = now;
    }
    top = MAX(top, position.z);
    last = position;
    if (stage == 1 && now - logged < STUNT_JUMP_LOG_MS)
        return;
    logged = now;
    CPlayerPed *ped = FindPlayerPed();
    float dx = position.x - start.x, dy = position.y - start.y;
    snprintf(detail, sizeof(detail),
             "%d %s pos=%.1f,%.1f,%.1f speed=%.1f up=%.2f scale=%.2f game=%u wall=%u rise=%.1f distance=%.1f riding=%d "
             "health=%d vehicle=%d reward=%d",
             jump, names[stage], position.x, position.y, position.z,
             vehicle ? vehicle->m_vecMoveSpeed.Magnitude() * 50.0f : 0.0f,
             vehicle ? vehicle->GetMatrix().GetUp().z : 0.0f, CTimer::GetTimeScale(),
             (unsigned)(CTimer::GetTimeInMilliseconds() - startGame), (unsigned)(now - startWall), top - start.z,
             sqrtf(dx * dx + dy * dy), FindPlayerVehicle() ? 1 : 0, ped ? (int)ped->m_nHealth : 0,
             vehicle ? (int)vehicle->m_nHealth : 0, reward ? 1 : 0);
    PortDiagEvent("test input: stunt jump", detail);
}

// Run the scripted camera after the world has moved and before the camera is processed.
// A hidden HUD is held here too, after the frame's mission scripts have run.
void PortTestCameraUpdate()
{
    TestCameraUpdate();
    if (testHudHidden)
        TestHudHold();
}

#endif
