#include <string.h>
#include <vector>
#include "Game.h"
#include "Camera.h"
#include "Clock.h"
#include "FileMgr.h"
#include "Fire.h"
#include "LoadMonitor.h"
#include "Pad.h"
#include "PtrList.h"
#include "TimeCycle.h"
#include "Timer.h"
#include "World.h"
#include "localisation.h"
#include "player.h"
#include "../Audio/AudioEngine.h"
#include "../Animation/CutsceneMgr.h"
#include "../Collision/ColModel.h"
#include "../FrontEnd/Frontend.h"
#include "../ModelInfo/AtomicModelInfo.h"
#include "../ModelInfo/ModelInfo.h"
#include "../Peds/PlayerPed.h"
#include "../Vehicles/Vehicle.h"
#include "../ModelInfo/VehicleModelInfo.h"
#include "../Renderer/color.h"
#include "../Renderer/sprite2d.h"
#include "../RwStuff/MemoryMgr.h"
#include "../RwStuff/setup.h"
#include "../Text/text.h"
#include "../Control/replay.h"
#ifdef PLATFORM_3DS
#include "cutscene_pause_3ds.h"
#include "population_tally_3ds.h"
#include "update_stage_3ds.h"
#else
#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_ADD(count, amount) do {} while (0)
#define PORT_UPDATE_PART(stage, statement) statement
#define PORT_UPDATE_PART_SCOPE(stage)
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_PART_ADD(count, amount)
#define PORT_POPULATION_MARK(mark)
#endif
#include "../Control/entryexits.h"
#include "../SaveLoad/GenericGameStorage.h"
#include "../FrontEnd/loadingscreen.h"
#include "../Pipes/PC_PlantsMgr.h"
#include "Pools.h"
#include "Renderer.h"
#include "../Control/shopping.h"
#include "../Renderer/specialfx.h"
#include "../Renderer/Streaming.h"
#include "../Control/stuntjump.h"
#include "../Control/tag.h"
#include "../RwStuff/TxdStore.h"
#include "../Renderer/weather.h"
#include "FileLoader.h"
#include "user.h"
#include "zones.h"
#include "ropes.h"
#include "../Audio/audiozones.h"
#include "../Collision/ColAccel.h"
#include "../Collision/Collision.h"
#include "../Collision/TempColModels.h"
#include "../Control/bridge.h"
#include "../Control/carctrl.h"
#include "../Control/cheat.h"
#include "../Control/conversations.h"
#include "../Control/darkel.h"
#include "../Control/gamelogic.h"
#include "../Control/gangwars.h"
#include "../Control/garages.h"
#include "../Control/pickups.h"
#include "../Control/record.h"
#include "../Control/restart.h"
#include "../Control/roadblocks.h"
#include "../Control/script.h"
#include "../Task/TaskAttack.h"
#include "../Control/setpieces.h"
#include "../Effects/fx.h"
#include "../Event/Events.h"
#include "../FrontEnd/Radar.h"
#include "../FrontEnd/hud.h"
#include "../FrontEnd/menusystem.h"
#include "../Interiors/InteriorManager.h"
#include "../Objects/BreakObject.h"
#include "../Objects/ProcObjects.h"
#include "../Peds/Gangs.h"
#include "../Peds/PedAttractor.h"
#include "../Peds/PedGroup.h"
#include "../Peds/PedIntelligence.h"
#include "../Peds/PopCycle.h"
#include "../Peds/population.h"
#include "../Pipes/CarFXRenderer.h"
#include "../Pipes/CustomBuildingRenderer.h"
#include "../Pipes/PC_GrassRenderer.h"
#include "../Ragdoll/BoneNode.h"
#include "../Ragdoll/IKChain.h"
#include "../Renderer/Coronas.h"
#include "../Renderer/CustomCarPlateMgr.h"
#include "../Renderer/CustomRoadsignMgr.h"
#include "../Renderer/PlayerSkin.h"
#include "../Renderer/PostEffects.h"
#include "../Renderer/RealTimeShadow.h"
#include "../Renderer/Shadows.h"
#include "../Renderer/birds.h"
#include "../Renderer/clouds.h"
#include "../Renderer/fluff.h"
#include "../Renderer/font.h"
#include "../Renderer/glass.h"
#include "../Renderer/mblur.h"
#include "../Renderer/skidmarks.h"
#include "../Renderer/watercannon.h"
#include "../Renderer/windmodifiers.h"
#include "../Task/cover.h"
#include "../Renderer/zonecull.h"
#include "../RwStuff/VisibilityPlugins.h"
#include "../RwStuff/handy.h"
#include "../RwStuff/lights.h"
#include "../Task/TaskBasic.h"
#include "../Task/TaskJumpFall.h"
#include "../Text/messages.h"
#include "../Vehicles/Heli.h"
#include "../Vehicles/Planes.h"
#include "../Vehicles/WaterCreatures.h"
#include "../Vehicles/WaterLevel.h"
#include "../Vehicles/cargen.h"
#include "../Vehicles/cranes.h"
#include "../Vehicles/train.h"
#include "../Weapons/WeaponEffects.h"
#include "../IOP/cdstream/CdStream.h"
#include "../RwStuff/TexturePool.h"

#include "../RwStuff/RwCam.h"
#include "Main.h"
#include "../Renderer/StencilShadows.h"
// MessageLoop
#include "../win/osw.h"
#include "MovieTool.h"
#ifdef PLATFORM_3DS
#include "startup_3ds.h"
#endif
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
// Test harness camera moves, placed from this frame's positions of their subject.
void PortTestCameraUpdate();
// Test harness traffic control, applied after the scripts and before anything spawns.
void PortTestTrafficUpdate();
bool PortTestTrafficOff();
#endif

class CAutomobile;
class CBoat;

// The file's .bss (b728e4-b72928), Android's definitions in Android's order. The original has the plain ones reversed
// (gNumMemMoved to bMissionPackGame), then currArea to m_pWorkingMatrix2 in this order, the way cl lays out globals
// with an initialiser after the others (docs/decompiling.md, "The order of a file's .bss"); without one, Entity.h's
// IsInCurrentArea, which reads currArea, would put it last. Android has none on them; the `= 0`s stand for what the PC
// binary shows and neither binary can spell out. Nothing on PC reads gpCar and gpBoat (b72918, b7291c).
uint8 CGame::bMissionPackGame;
eLevelName CGame::currLevel;
int32 CGame::currArea = 0;
char CGame::aDatFile[32];  // #4452: the level's .dat file name, as Android has it
extern "C" CAutomobile *gpCar;
CAutomobile *gpCar = NULL;
extern "C" CBoat *gpBoat;
CBoat *gpBoat = NULL;
int32 gameTxdSlot;
RwMatrix *CGame::m_pWorkingMatrix1 = NULL;
RwMatrix *CGame::m_pWorkingMatrix2 = NULL;

static int32 gNumMemMoved;

bool CGame::InitialiseOnceBeforeRW()
{
    CMemoryMgr::Init();
    CLocalisation::Initialise();
    CFileMgr::Initialise();
    CdStreamInit(GAME_NUM_CD_STREAM_CHANNELS);
    CPad::Initialise();
    return true;
}

void CGame::ShutdownRenderWare()
{
    int32 i;

    RwMatrixDestroy(m_pWorkingMatrix1);
    RwMatrixDestroy(m_pWorkingMatrix2);

    CLoadingScreen::Shutdown(false);
    CHud::Shutdown();
    CFont::Shutdown();

    for (i = 0; i < WORLD_MAX_PLAYERS; i++)
        CWorld::Players[i].DeletePlayerSkin();

    CPlayerSkin::Shutdown();
    DestroyDebugFont();
    LightsDestroy(Scene.world);

    CVisibilityPlugins::Shutdown();

    RpWorldRemoveCamera(Scene.world, Scene.camera);

    RpWorldDestroy(Scene.world);
    CameraDestroy(Scene.camera);
    Scene.world = NULL;
    Scene.camera = NULL;

    D3DPoolsShutdown();

    CPostEffects::Close();
}

void CGame::FinalShutdown()
{
    ThePaths.Shutdown();
    CTempColModels::Shutdown();
    CTxdStore::Shutdown();
    CPedStats::Shutdown();
    TheText.Unload(false);
    CdStreamShutdown();
}

// A fix of the subtitles lost after a focus change in a cutscene (focB). The window's return asks for the pause menu
// (m_field33), but CGame::Process doesn't run the menu while a cutscene is processing, so the request waited until
// the script was done with its cutscenes (the intro's two: 80 s). All that time CHud::Draw, which draws nothing while
// the menu is asked for, drew no subtitles (DrawSubtitles is in Draw while CTheScripts::bDrawSubtitlesBeforeFade, its
// default). PC never showed it, as it skipped the cutscene on the window's return. Now the cutscene plays on (#5541,
// #5542), so the return doesn't ask for the menu during one: the player is back watching it
void CGame::InitAfterLostFocus()
{
    if (!FrontEndMenuManager.m_MainMenu && !FrontEndMenuManager.m_field5c && !CCutsceneMgr::IsCutsceneProcessing())
        FrontEndMenuManager.m_field33 = true;
}

bool CGame::Initialise(const char *pDatFile)
{
#ifdef PLATFORM_3DS
    // Record startup timing for init stages not reported through LoadingScreen.
    PortStartupMark("Init1");
#endif
    Init1(pDatFile);

#ifdef PLATFORM_3DS
    PortStartupMark("collision cache start");
#endif
    CColAccel::startCache();

    CFileLoader::LoadLevel("DATA\\DEFAULT.DAT");
    CFileLoader::LoadLevel(pDatFile);

#ifdef PLATFORM_3DS
    PortStartupMark("collision cache end");
#endif
    CColAccel::endCache();

    Init2(pDatFile);

    InitUnknownRenderingSubsystem();

    LoadingScreen("Loading the Game", "Start script", NULL);

    CTheScripts::StartTestScript();
    CTheScripts::Process();

    TheCamera.Process();

    Init3(pDatFile);

    return true;
}

void CGame::ReInitGameObjectVariables()
{
    // Fix from SilentPatch (MIT, by Silent): a New Game (or a load) started from a game in progress keeps these from
    // that game, as nothing below sets them again: they're only set at the start (static initialisers, CCarCtrl::Init,
    // CGarages::Init) or by the scripts. So the girlfriends' "keep weapons after wasted/busted", free resprays and
    // bombs, the ambulance and fire truck timers (in milliseconds of the old game's clock,
    // which starts at 0 again, so none came for as long as the old game had run), the mad driver timer, the "To stop
    // Carl..." help text shown once, and the stats' running counters (skills levelled up sooner) carried over. A load
    // sets the saved ones again after this
    CGameLogic::bPenaltyForDeathApplies = true;
    CGameLogic::bPenaltyForArrestApplies = true;
    CGarages::RespraysAreFree = false;
    CGarages::BombsAreFree = false;
    CCarCtrl::LastTimeAmbulanceCreated = 0;
    CCarCtrl::LastTimeFireTruckCreated = 0;
    CCarCtrl::TimeNextMadDriverChaseCreated =
        CGeneral::GetRandomNumberInRange(MAD_DRIVER_CHASE_MIN_TIME, MAD_DRIVER_CHASE_MAX_TIME);
    CPlayerPed::bHasDisplayedPlayerQuitEnterCarHelpText = false;
    CStats::m_CycleSkillCounter = 0;
    CStats::m_SwimUnderWaterCounter = 0;
    CStats::m_WeaponCounter = 0;
    CStats::m_LastWeaponTypeFired = 0;
    CStats::m_DeathCounter = 0;
    CStats::m_MaxHealthCounter = 0;
    CStats::m_AddToHealthCounter = 0;
    // A fix of PC's own bug (#4427, GTA_FIXES: the wiki's Fixes page). A mission's script switches these, and only
    // CMissionCleanup::Process, at the mission's end, puts them back. A load or a New Game chosen from the pause menu
    // while a mission runs ends its script without that cleanup (CTheScripts::Init only empties the list), and nothing
    // here, in ShutDownForRestart or in the save sets them, so the next game kept them until a mission of its own
    // ended: CRASH4's gang war training and gang wars on missions, MAF4's military zones with no wanted level, no
    // ambient crime after MUSIC3, MUSIC5, SWEET1B or TWAR7, no remote detonation after ZERO2 or ZERO4, and the SAM
    // sites and the pause menu in widescreen as a mission left them. Android saves the two gang war flags in its gang
    // war block, where PC's has no room, so each game starts with the values a new process has (the cleanup's)
    CGangWars::bTrainingMission = false;
    CGangWars::bCanTriggerGangWarWhenOnAMission = false;
    CCullZones::bMilitaryZonesDisabled = false;
    g_LoadMonitor.EnableAmbientCrime();
    CVehicle::bDisableRemoteDetonation = false;
    CVehicle::bDisableRemoteDetonationOnContact = false;
    CObject::bArea51SamSiteDisabled = false;
    CObject::bAircraftCarrierSamSiteDisabled = true;
    FrontEndMenuManager.bPauseWhenInWidescreen = false;

    TheCamera.Init();

    CGameLogic::InitAtStartOfGame();
    CGangWars::InitAtStartOfGame();

    CWanted::InitialiseStaticVariables();

    TheCamera.Init();
    TheCamera.SetRwCamera(Scene.camera);

    CSkidmarks::Clear();
    CWeather::Init();
    CCover::Init();
    CUserDisplay::Init();
    CMessages::Init();

    CRestart::Initialise();
    CPostEffects::ScriptResetForEffects();

    CWorld::bDoingCarCollisions = false;

    CHud::ReInitialise();

    CRadar::Initialise();

    CCarCtrl::ReInit();
    ThePaths.ReInit();

    CTimeCycle::Initialise(false);

    CPopCycle::Initialise();

    CDraw::SetFOV(INITIAL_FOV);

    CDraw::SetLODDistance(INITIAL_LOD_DISTANCE);
    currArea = AREA_MAIN_MAP;

    CPed::Initialise();

    CWeapon::InitialiseWeapons();

    CPopulation::Initialise();

    for (Int16 C = 0; C < WORLD_MAX_PLAYERS; C++)
        CWorld::Players[C].Clear();

    CWorld::PlayerInFocus = 0;

    CGlass::Init();
    gbLARiots = gbLARiots_NoPoliceCars = false;

    CTheScripts::Init();

    CMenuSystem::Initialise();

    CGangs::Initialise();

    CTimer::Initialise();

    CClock::Initialise(CLOCK_DEFAULT_MS_PER_GAME_MINUTE);
    CTheCarGenerators::Init();

    CHeli::InitHelis();
    CMovingThings::Init();
    CDarkel::Init();

    CStats::Init();

    CGarages::Init_AfterRestart();
    CRoadBlocks::Init();
    CStreaming::DisableCopBikes(false);

    CSpecialFX::Init();
    CRopes::Init();
    CWaterCannons::Init();

    CDecisionMakerTypesFileLoader::ReStart();
    CVehicleRecording::Init();
    gFireManager.Init();
    g_interiorMan.Init();
    g_procObjMan.Init();
    g_waterCreatureMan.Init();
    g_realTimeShadowMan.Init();
    CStreaming::RemoveInappropriatePedModels();

    AudioEngine.ResetStatistics();

    if (!FrontEndMenuManager.WantsToLoad)
    {
        // Fix from SilentPatch (MIT, by Silent): a New Game gets the text IPLs' pickups, car generators and stunt
        // jumps back (a load has them in the save, and its stunt jumps would be added twice)
        CFileLoader::ReloadSceneEntriesForNewGame();
        CCranes::InitCranes();

        CTheScripts::StartTestScript();
        CTheScripts::Process();

        TheCamera.Process();
        CTrain::InitTrains();
    }

    CPad::GetPad(0)->Clear(true, true);
    CPad::GetPad(1)->Clear(true, true);
}

void CGame::ReloadIPLs()
{
}

// FAKEMATCH (#4398): from here to CanSeeWaterFromCurrArea the definitions are in Android's order (Game.cpp:461-1057),
// with three invented dead references (in TidyUpMemory, EmptyGameFunction and DrasticTidyUpMemory) that hold them the
// rounds the original's Game.obj shows (53c500..53c830, around the std::vector<const CTask *> instances; tpl, #3750
// 7258887293). PC's bodies have nothing of their own that could hold them.
void CGame::ShutDownForRestart()
{
    D3DPoolsSetEnabled(0);

#ifdef PLATFORM_3DS
    // The pause menu can restart the game while a cutscene is still loaded.
    // Deleting the cutscene uses the player, so it comes before the players are cleared.
    if (CCutsceneMgr::IsCutsceneLoaded())
        CCutsceneMgr::DeleteCutsceneData();
#endif

    CVehicleRecording::ShutDown();

    CReplay::FinishPlayback();
    CReplay::EmptyReplayBuffer();

    CMovingThings::Shutdown();

    for (Int16 C = 0; C < WORLD_MAX_PLAYERS; C++)
        CWorld::Players[C].Clear();

    memset(CTheZones::ZonesVisited, 0, sizeof(CTheZones::ZonesVisited));

    CTheScripts::UndoBuildingSwaps();
    CTheScripts::UndoEntityInvisibilitySettings();

    g_interiorMan.Exit();

    g_procObjMan.Exit();

    g_waterCreatureMan.Exit();

    CRopes::Shutdown();
    CWorld::ClearForRestart();

    CGameLogic::ClearSkip(false);
    CTimer::Shutdown();

    CStreaming::ReInit();

    CRadar::RemoveRadarSections();

    FrontEndMenuManager.UnloadTextures();

    CSetPieces::Init();

    CConversations::Clear();
    CPedToPlayerConversations::Clear();

    CPedType::Shutdown();
    CSpecialFX::Shutdown();

    gFireManager.Shutdown();

    g_fx.Reset();
    g_breakMan.ResetAll();

    g_boneNodeMan.Reset();
    g_ikChainMan.Reset();

    g_realTimeShadowMan.Exit();

    CTheZones::ResetZonesRevealed();
    CEntryExitManager::ShutdownForRestart();
    CShopping::ShutdownForRestart();
    CTagManager::ShutdownForRestart();
    CStuntJumpManager::ShutdownForRestart();

    TidyUpMemory(false, false);

    CVehicle::ms_forceVehicleLightsOff = false;
}

void CGame::InitialiseWhenRestarting()
{
    CRGBA ScreenColor(255, 255, 255, 255);  // #4452: white, as an RGBA literal
    bool bWrongVersion;

    CTimer::Initialise();

    CEventScanner::m_sDeadPedWalkingTimer = 0;

    if (FrontEndMenuManager.WantsToLoad)
    {
        FrontEndMenuManager.MessageScreen("FELD_WR", true, false);

        if (FrontEndMenuManager.WantsToLoad)
        {
            CGenericGameStorage::RestoreForStartLoad();

            CStreaming::RemoveBigBuildings();
        }
    }

    ReInitGameObjectVariables();

    CTimeCycle::InitForRestart();

    CWeaponEffects::Init();

    CPlane::InitPlaneGenerationAndRemoval();

    if (FrontEndMenuManager.WantsToLoad)
    {
        FrontEndMenuManager.WantsToLoad = false;
        CGenericGameStorage::InitRadioStationPositionList();

        if (CGenericGameStorage::GenericLoad(bWrongVersion))
        {
            CTrain::InitTrains();
        }
        else
        {
            int i;
            const int WaitLoopNumIterations = 50;
            for (i = 0; i < WaitLoopNumIterations; i++)
            {
                MessageLoop();
                if (RsGlobal.quit)
                    return;
                if (bWrongVersion)
                    FrontEndMenuManager.MessageScreen("FES_LOC", true, false);
                else
                    FrontEndMenuManager.MessageScreen("FED_LFL", true, false);
            }

            TheCamera.SetFadeColour(0, 0, 0);

            ShutDownForRestart();
            CTimer::Stop();
            CTimer::Initialise();
            FrontEndMenuManager.WantsToLoad = false;

            ReInitGameObjectVariables();
            currLevel = LEVEL_GENERIC;
            bMissionPackGame = 0;
            CCollision::SortOutCollisionAfterLoad();
        }
    }

    CTimer::Update();

    AudioEngine.ResetSoundEffects();
    AudioEngine.Restart();

    AudioEngine.SetMusicMasterVolume(FrontEndMenuManager.m_PrefsMusicVolume);
    AudioEngine.SetEffectsMasterVolume(FrontEndMenuManager.m_PrefsSfxVolume);
    AudioEngine.SetBassEnhanceOnOff(FrontEndMenuManager.m_PrefsUseBass);
    AudioEngine.SetRadioAutoRetuneOnOff(FrontEndMenuManager.m_PrefsAutoRetune);
    AudioEngine.InitialiseRadioStationID(FrontEndMenuManager.m_PrefsRadioStation);

    D3DPoolsSetEnabled(1);
}

void CGame::Process()
{
    uint32 millisecondTimer;
    PORT_UPDATE_PART_SCOPE(PORT_UPDATE_GAME_MISC);

    PORT_UPDATE(PORT_UPDATE_OTHER_INPUT, CPad::UpdatePads());

    g_LoadMonitor.BeginFrame();

#ifdef PLATFORM_3DS
    PORT_POPULATION_MARK(PORT_POPULATION_LOAD);
    PORT_UPDATE(PORT_UPDATE_OTHER_RADAR, CRadar::PortUpdateRadarTileStreaming());
    PORT_POPULATION_MARK(PORT_POPULATION_STREAM);
    PORT_UPDATE(PORT_UPDATE_STREAM, CStreaming::Update());
    PORT_POPULATION_MARK(PORT_POPULATION_LOADED);
    // A PC frame adds no pedestrians or cars after a slow disc read.
    // Model conversion and the slower processor would reach that limit without any slow read.
    // Every frame therefore counts as one of a PC that is not busy.
    millisecondTimer = 0;
#else
    millisecondTimer = CTimer::GetCurrentTimeInMilleseconds();
    CStreaming::Update();
    millisecondTimer = CTimer::GetCurrentTimeInMilleseconds() - millisecondTimer;
#endif

    PORT_UPDATE_BEGIN(menu, PORT_UPDATE_OTHER_MENU);
    CCutsceneMgr::Update();

#ifdef PLATFORM_3DS
    Port3dsCutsceneSkipSync(Port3dsCutsceneSkipState(), FrontEndMenuManager.m_field5c != 0, TIMER_PAUSED,
                            CPad::GetPad(0)->NewState.ButtonCross != 0);
    if (Port3dsCanProcessMenuInCutscene(CCutsceneMgr::IsCutsceneProcessing(), CCutsceneMgr::IsCutsceneLoaded(),
                                        FrontEndMenuManager.m_field5c != 0, CTimer::m_CodePause))
        FrontEndMenuManager.Process();
#else
    if (!CCutsceneMgr::IsCutsceneProcessing() && !CTimer::m_CodePause)
        FrontEndMenuManager.Process();
#endif
    PORT_UPDATE_END(menu);

    PORT_UPDATE_BEGIN(zones, PORT_UPDATE_ZONES);
    CTheZones::Update();
    CCover::Update();
    CAudioZones::Update(false, TheCamera.GetPosition());

    CWindModifiers::Update();
    PORT_UPDATE_END(zones);

    if (TIMER_NOT_PAUSED)
    {
        PORT_UPDATE_BEGIN(weather, PORT_UPDATE_OTHER_WEATHER);
        CSprite2d::SetRecipNearClip();
        CSprite2d::InitPerFrame();
        CFont::InitPerFrame();

        CCheat::DoCheats();

        CClock::Update();

        CWeather::Update();
        PORT_UPDATE_END(weather);

        PORT_UPDATE(PORT_UPDATE_SCRIPT, CTheScripts::Process());
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        PORT_UPDATE(PORT_UPDATE_OTHER_HARNESS, PortTestTrafficUpdate());
#endif
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_SCRIPTS, CTheScripts::ScriptsUpdated);
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_SCRIPT_COMMANDS, CTheScripts::CommandsExecuted);

        PORT_UPDATE(PORT_UPDATE_COLLISION, CCollision::Update());

        PORT_UPDATE(PORT_UPDATE_STREAM, ThePaths.UpdateStreaming(false));

        PORT_UPDATE(PORT_UPDATE_CARS, CTrain::UpdateTrains());

        PORT_UPDATE(PORT_UPDATE_CARS, CHeli::UpdateHelis());
        PORT_UPDATE_BEGIN(darkel, PORT_UPDATE_OTHER_WANTED);
        CDarkel::Update();
        PORT_UPDATE_END(darkel);

        PORT_UPDATE(PORT_UPDATE_EFFECTS, CSkidmarks::Update());

        PORT_UPDATE(PORT_UPDATE_EFFECTS, CGlass::Update());
        PORT_UPDATE_BEGIN(wanted, PORT_UPDATE_OTHER_WANTED);
        CWanted::UpdateEachFrame();
        CCreepingFire::Update();

        CSetPieces::Update();
        PORT_UPDATE_END(wanted);

        PORT_UPDATE(PORT_UPDATE_EFFECTS, gFireManager.Update());

        PORT_POPULATION_MARK(PORT_POPULATION_FRAME);
        if (millisecondTimer < GAME_STREAMING_BUSY_TIME)
        {
            PORT_POPULATION_MARK(PORT_POPULATION_PEDS);
#ifdef PLATFORM_3DS
            PORT_UPDATE(PORT_UPDATE_POPULATION, CPopulation::Update(true));
#else
            millisecondTimer = CTimer::GetCurrentTimeInMilleseconds();
            CPopulation::Update(true);
            millisecondTimer = CTimer::GetCurrentTimeInMilleseconds() - millisecondTimer;
#endif
            PORT_POPULATION_MARK(PORT_POPULATION_PEDS_DONE);
        }
        else
        {
            PORT_UPDATE(PORT_UPDATE_POPULATION, CPopulation::Update(false));
        }

        PORT_UPDATE(PORT_UPDATE_OTHER_WEAPONS, CWeapon::UpdateWeapons());

#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        if (!CCutsceneMgr::IsCutsceneRunning() && !PortTestTrafficOff())
#else
        if (!CCutsceneMgr::IsCutsceneRunning())
#endif
            PORT_UPDATE(PORT_UPDATE_CARS, CTheCarGenerators::Process());

        if (CReplay::Mode != REPLAY_MODE_PLAYBACK)
            PORT_UPDATE(PORT_UPDATE_OTHER_THINGS, CCranes::UpdateCranes());

        PORT_UPDATE(PORT_UPDATE_EFFECTS, CClouds::Update());

        PORT_UPDATE_BEGIN(things, PORT_UPDATE_OTHER_THINGS);
        CMovingThings::Update();
        CWaterCannons::Update();

        CUserDisplay::Process();
        PORT_UPDATE_END(things);

        PORT_UPDATE(PORT_UPDATE_REPLAY, CReplay::Update());

        PORT_UPDATE(PORT_UPDATE_WORLD, CWorld::Process());

        // ME (#3296): libGTASA's eOldMode, eMode, TotalCarsOnMap, bCpraceActive and bHeist4Active are mobile's traffic
        // setting (MobileSettings MS_Traffic) and cprace/heist4 car density here (Android's text), which PC doesn't
        // have (rvn2, 2026-11-21)
        g_LoadMonitor.EndFrame();

        if (!CTimer::bSkipProcessThisFrame)
        {
            PORT_UPDATE_BEGIN(pickups, PORT_UPDATE_PICKUPS);
            CPickups::Update();
            PORT_UPDATE(PORT_UPDATE_CARS, CCarCtrl::PruneVehiclesOfInterest());

            PORT_UPDATE(PORT_UPDATE_OTHER_GARAGES, CGarages::Update());
            CEntryExitManager::Update();
            CStuntJumpManager::Update();
            CBirds::Update();

            PORT_UPDATE(PORT_UPDATE_EFFECTS, CSpecialFX::Update());
            CRopes::Update();
            PORT_UPDATE_END(pickups);
        }

        PORT_UPDATE_BEGIN(timecycle, PORT_UPDATE_OTHER_TIMECYCLE);
        CPostEffects::Update();

        CTimeCycle::Update();
        CPopCycle::Update();
        PORT_UPDATE_END(timecycle);

        if (g_InterestingEvents.IsActive())
            PORT_UPDATE(PORT_UPDATE_OTHER_INTEREST, g_InterestingEvents.ScanForNearbyEntities());

#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        PORT_UPDATE(PORT_UPDATE_OTHER_HARNESS, PortTestCameraUpdate());
#endif
        if (replayNotInProgress())
            PORT_UPDATE(PORT_UPDATE_CAMERA, TheCamera.Process());
        else
            TheCamera.ProcessFade();

        PORT_UPDATE_BEGIN(logic, PORT_UPDATE_OTHER_LOGIC);
        CCullZones::Update();

        if (CReplay::Mode != REPLAY_MODE_PLAYBACK)
        {
            CGameLogic::Update();
            CGangWars::Update();
        }

        CConversations::Update();
        CPedToPlayerConversations::Update();

        CBridge::Update();

        CCoronas::DoSunAndMoon();
        PORT_UPDATE_END(logic);
        PORT_UPDATE(PORT_UPDATE_EFFECTS, CCoronas::Update());

        PORT_UPDATE(PORT_UPDATE_SHADOWS,
                    PORT_UPDATE_PART(PORT_UPDATE_SHADOW_PERMANENT, CShadows::UpdatePermanentShadows()));

        PORT_UPDATE(PORT_UPDATE_PLANTS, CPlantMgr::Update(TheCamera.GetPosition()));

        CCustomBuildingRenderer::Update();

        CVector vecShadowDir(
            CTimeCycle::m_fShadowFrontX[CTimeCycle::m_CurrentStoredValue] * GAME_STENCIL_SHADOW_DIR_SCALE,
            CTimeCycle::m_fShadowFrontY[CTimeCycle::m_CurrentStoredValue] * GAME_STENCIL_SHADOW_DIR_SCALE,
            GAME_STENCIL_SHADOW_DIR_Z);
        SetStencilShadowLightDirection(vecShadowDir);

        PORT_UPDATE(PORT_UPDATE_SHADOWS,
                    PORT_UPDATE_PART(PORT_UPDATE_SHADOW_STENCIL, CStencilShadows__Process(TheCamera.GetPosition())));

        if (CReplay::Mode != REPLAY_MODE_PLAYBACK)
        {
            if (millisecondTimer < GAME_STREAMING_BUSY_TIME)
            {
                PORT_POPULATION_MARK(PORT_POPULATION_CARS);
                PORT_UPDATE(PORT_UPDATE_CARS, CCarCtrl::GenerateRandomCars());
                PORT_POPULATION_MARK(PORT_POPULATION_CARS_DONE);
            }

            PORT_UPDATE(PORT_UPDATE_OTHER_ROADBLOCKS, CRoadBlocks::GenerateRoadBlocks());
            PORT_UPDATE(PORT_UPDATE_CARS, CCarCtrl::RemoveDistantCars());
            PORT_UPDATE(PORT_UPDATE_CARS, CCarCtrl::RemoveCarsIfThePoolGetsFull());
        }

        PORT_UPDATE(PORT_UPDATE_PARTICLES, g_fx.Update(TheCamera.m_pRwCamera, CTimer::GetTimeStepInSeconds()));

        PORT_UPDATE_BEGIN(managers, PORT_UPDATE_OBJECT_MANAGERS);
        g_breakMan.Update(CTimer::ms_fTimeStep);

        g_interiorMan.Update();

        g_procObjMan.Update();

        g_waterCreatureMan.Update(CTimer::GetTimeStepInSeconds());
        PORT_UPDATE_END(managers);
#ifdef PLATFORM_3DS
        PORT_UPDATE(PORT_UPDATE_OTHER_CHECKS, PortThrownPedsUpdate());
#endif
    }

    PORT_UPDATE(PORT_UPDATE_WATER, CWaterLevel::PreRenderWater());
}

void CGame::GenerateTempPedAtStartOfNetworkGame()
{
}

bool MoveMem(void **ppMem)
{
    void *pNewMem;

    if (*ppMem)
    {
        gNumMemMoved++;
        pNewMem = CMemoryMgr::MoveMemory(*ppMem);
        if (pNewMem != *ppMem)
        {
            *ppMem = pNewMem;
            return true;
        }
    }
    return false;
}

bool MoveColModelMemory(CColModel &colModel, bool bQuit)
{
    CCollisionData *pColData = colModel.GetCollisionData();

    if (pColData == NULL)
        return false;

    if (colModel.m_useSingleAlloc)
    {
        CCollisionData *pNewColData = (CCollisionData *)CMemoryMgr::MoveMemory(pColData);
        if (pNewColData != pColData)
        {
            s_native offset = (uint8 *)pNewColData - (uint8 *)pColData;
            colModel.m_pColData = pNewColData;

            if (pNewColData->m_pSphereArray)
                pNewColData->m_pSphereArray = (CColSphere *)((uint8 *)pNewColData->m_pSphereArray + offset);
            if (pNewColData->m_pBoxArray)
                pNewColData->m_pBoxArray = (CColBox *)((uint8 *)pNewColData->m_pBoxArray + offset);
            if (pNewColData->m_pLineArray)
                pNewColData->m_pLineArray = (CColLine *)((uint8 *)pNewColData->m_pLineArray + offset);
            if (pNewColData->m_pTriCompressedVectorArray)
                pNewColData->m_pTriCompressedVectorArray =
                    (CollisionVector *)((uint8 *)pNewColData->m_pTriCompressedVectorArray + offset);
            if (pNewColData->m_pTriangleArray)
                pNewColData->m_pTriangleArray = (CColTriangle *)((uint8 *)pNewColData->m_pTriangleArray + offset);

            if (pNewColData->m_pTrianglePlaneArray)
            {
                CLink<CCollisionData *> *pLink = pNewColData->GetLinkPtr();
                pLink->item = pNewColData;
            }
            pColData = pNewColData;
            if (bQuit)
                return true;
        }
    }
    else
    {
        if (MoveMem((void **)&pColData->m_pSphereArray) && bQuit)
            return true;
        if (MoveMem((void **)&pColData->m_pLineArray) && bQuit)
            return true;
        if (MoveMem((void **)&pColData->m_pBoxArray) && bQuit)
            return true;
        if (MoveMem((void **)&pColData->m_pTriCompressedVectorArray) && bQuit)
            return true;
        if (MoveMem((void **)&pColData->m_pTriangleArray) && bQuit)
            return true;
    }

    if (MoveMem((void **)&pColData->m_pTrianglePlaneArray) && bQuit)
        return true;

    return false;
}

RpGeometry *MoveGeometryMemory(RpGeometry *pGeom)
{
    RpGeometry *pNewGeom = (RpGeometry *)CMemoryMgr::MoveMemory(pGeom);
    s_native offset;

    if (pNewGeom != pGeom)
    {
        offset = (s_native)pNewGeom - (s_native)pGeom;

        if (pNewGeom->triangles)
            pNewGeom->triangles = (RpTriangle *)((s_native)pNewGeom->triangles + offset);
        if (pNewGeom->preLitLum)
            pNewGeom->preLitLum = (RwRGBA *)((s_native)pNewGeom->preLitLum + offset);
        if (pNewGeom->texCoords[0])
            pNewGeom->texCoords[0] = (RwTexCoords *)((s_native)pNewGeom->texCoords[0] + offset);
        if (pNewGeom->texCoords[1])
            pNewGeom->texCoords[1] = (RwTexCoords *)((s_native)pNewGeom->texCoords[1] + offset);
        pNewGeom->morphTarget->parentGeom = pNewGeom;
        return pNewGeom;
    }
    return NULL;
}

bool TidyUpModelInfo2(CEntity *pEntity, bool bQuit)
{
    CAtomicModelInfo *pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex())->AsAtomicModelInfoPtr();
    if (pModelInfo == NULL)
        return false;

    RpAtomic *pLodAtomic;
    RpAtomic *pAtomic = (RpAtomic *)pEntity->GetRwObject();
    if (pModelInfo->GetNumRefs() > 1)
        return false;

    pLodAtomic = pModelInfo->GetAtomic();
    RpGeometry *pGeom = MoveGeometryMemory(pLodAtomic->geometry);
    if (pGeom)
    {
        if (pAtomic->geometry == pLodAtomic->geometry)
            pAtomic->geometry = pGeom;
        pLodAtomic->geometry = pGeom;
        if (bQuit)
            return true;
    }
    return false;
}

void CGame::DrasticTidyUpMemory(bool bWait)
{
    if (0)
        TidyUpMemory(false, false);  // FAKEMATCH (#4398)
    D3DPoolsReleaseTextures(GAME_TIDY_UP_NUM_TEXTURES);
    D3DPoolsReleaseIndexBuffers(GAME_TIDY_UP_NUM_INDEX_BUFFERS);
}

void CGame::TidyUpMemory(bool bMoveTextures, bool bWait)
{
    if (0)
        CanSeeOutSideFromCurrArea();  // FAKEMATCH (#4398)
    if (FindPlayerPed(0) && bWait)
    {
        D3DPoolsReleaseTextures(GAME_TIDY_UP_NUM_TEXTURES);
        D3DPoolsReleaseIndexBuffers(GAME_TIDY_UP_NUM_INDEX_BUFFERS);
    }
}

// PC-only stub with no name or use in any source (was FAKEMATCH #2911; closed as unimprovable, maintainer 2026-11-19)
// EmptyGameFunction is written as a free function with an invented name: nothing in the exe
// refers to it, so its class, name and parameters are unknown, and only its address puts it here.
void EmptyGameFunction() // real name unknown: an empty function nothing calls (was sub_53C530)
{
    if (0)
        CGame::CanSeeOutSideFromCurrArea();  // FAKEMATCH (#4398)
}

bool CGame::CanSeeOutSideFromCurrArea()
{
    return currArea == AREA_MAIN_MAP;
}

bool CGame::CanSeeWaterFromCurrArea()
{
    return currArea == AREA_MAIN_MAP || currArea == AREA_STRIP_CLUB;
}

bool CGame::Shutdown()
{
    g_breakMan.Exit();
    g_interiorMan.Exit();
    g_procObjMan.Exit();
    g_waterCreatureMan.Exit();

    D3DPoolsSetEnabled(0);
    ShutdownStencilShadows();

    CPlantMgr::Shutdown();
    CGrassRenderer::Shutdown();

    CRopes::Shutdown();
    CVehicleRecording::ShutDown();

    CReplay::FinishPlayback();
    CReplay::EmptyReplayBuffer();

    CTrain::Shutdown();

    CBirds::Shutdown();

    CSpecialFX::Shutdown();
    CGarages::Shutdown();

    CStuntJumpManager::Shutdown();
    CMovingThings::Shutdown();

    CWeapon::ShutdownWeapons();
    CPedType::Shutdown();

    for (Int32 C = 0; C < WORLD_MAX_PLAYERS; C++)
    {
        if (CWorld::Players[C].pPed)
        {
            CWorld::Remove(CWorld::Players[C].pPed);
            delete CWorld::Players[C].pPed;
            CWorld::Players[C].pPed = NULL;
        }
        CWorld::Players[C].Clear();
    }

    CRenderer::Shutdown();
    CWorld::ShutDown();

    CEntryExitManager::Shutdown();

    g_fx.Exit();

    g_boneNodeMan.Exit();
    g_ikChainMan.Exit();

    g_realTimeShadowMan.Exit();

    CModelInfo::ShutDown();
    CAnimManager::Shutdown();
    CCutsceneMgr::Shutdown();
    CVehicleModelInfo::DeleteVehicleColourTextures();
    CVehicleModelInfo::ShutdownEnvironmentMaps();
    CRadar::Shutdown();
    CStreaming::Shutdown();
    CTxdStore::GameShutdown();

    CCollision::Shutdown();

    CWaterLevel::Shutdown();

    CClouds::Shutdown();
    CShadows::Shutdown();
    CCoronas::Shutdown();
    CSkidmarks::Shutdown();
    CWeaponEffects::Shutdown();
    CTimeCycle::Shutdown();
    CCover::CleanUpForShutdown();

    CPedGroups::CleanUpForShutDown();
    CTaskSequences::CleanUpForShutdown();

    CInformGroupEventQueue::Flush();
    CInformFriendsEventQueue::Flush();

    CPools::ShutDown();

    CCarFXRenderer::Shutdown();

    CCustomBuildingRenderer::Shutdown();

    CVehicleModelInfo::ShutdownLightTexture();

    CVehicle::Shutdown();

    CCarFXRenderer::Shutdown();

    CCustomCarPlateMgr::Shutdown();
    CCustomRoadsignMgr::Shutdown();

    CHud::ReInitialise();

    CTxdStore::RemoveTxdSlot(gameTxdSlot);

    CTxdStore::RemoveTxdSlot(CTxdStore::FindTxdSlot("particle"));

    CTaskSimpleFight::Shutdown();
    CTaskSimpleClimb::Shutdown();
    CPedAttractor::Shutdown();
    CTheScripts::Shutdown();

    CMBlur::MotionBlurClose();
    CdStreamRemoveImages();
    D3DPoolsClear();

    return true;
}
