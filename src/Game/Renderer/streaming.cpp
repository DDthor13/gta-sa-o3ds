// Android's streaming.cpp, checked against this binary.
#include "Streaming.h"
#include <rwcore.h>
#include <rpworld.h>
#include <rpuvanim.h>
#include <rtdict.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// streaming.cpp's own headers and its four stubs are placed by the original's layout: its head run of copies (406c90-407410)
// has each header's copies, and each stub, in the order below, and cl writes a function, a header's inline copies included,
// where its body is parsed (definition and include order fitted to the original's layout, untagged: maintainer's
// ruling 2026-11-28 12:43Z, #3750). The original's address of each line's first copy is beside it. ColModel.h's line is
// new (Entity.h and ClumpModelInfo.h include it too): it puts GetBoundRadius's copy ahead of Camera.h's. The headers with no copy in
// the run follow, in their old order.
// The stubs are PC-only, with no name or use in any source (was FAKEMATCH #2901; closed as unimprovable, maintainer
// 2026-11-19): EmptyStreamingFunction0 to EmptyStreamingFunction3 are written as free functions with invented names.
// Nothing in the exe refers to any of them, so their class, names and parameters are unknown, and only their addresses
// put them here.
// 406cd0: the original has the first stub after math.h's sqrtf copy (406cc0) and ahead of CMaths::Floor's (406ce0),
// ahead of every own header's copies. The unit is compiled with its own precompiled header
// (build.STREAMING_PCH_UNITS), whose order puts the maths headers' copies, and CTimer's, CAnimManager's, CFileMgr's
// and Streaming.h's, among the ones of the headers below; with it, any place ahead of
// Camera.h's line puts CMaths', CVector's, CCamera::GetMatrix's and CBaseModelInfo's copies (406ce0-406e30) in the
// original's order. math.h's three (406c90-406cc0) come ahead of the stub only once the unit has parsed enough IL of
// its own first (its key about 6,080-8,196, where the lines above give 199). No backed text gives it (sh2, #4475).
// FAKEMATCH (#4825): Placeable.h is read here only for its IL. It's ~6.9 KB with no copy in the run, and it doesn't
// reach Camera.h, which this unit parses itself (rule E1). Camera.h reads it a few lines later anyway. With it, the
// stub's key is about 7,115. CBoundingBox::GetBoundRadius's copy (406d40) comes after CVector's (406d20) because
// ColModel.h defines it after CColModel (FAKEMATCH #4863)
// Android's own lines ahead of Camera.h with no copy in the run (IplStore.h, ColStore.h, pathfind.h, record.h, in its
// order), here instead, still leave the stub ahead of math.h's copies, and libGTASA's streaming.cpp has nothing with a
// body ahead of its first function, so the tag stays: readable, accepted (fm1, 2026-12-03)
#include "../Core/Placeable.h"
void EmptyStreamingFunction0() // real name unknown: an empty function nothing calls (was nullsub_212)
{
}
#include "../Collision/ColModel.h"  // 406d40 CBoundingBox::GetBoundRadius
#include "../Core/Camera.h"  // 406dc0 CCamera::GetMatrix
#include "../ModelInfo/ModelInfo.h"  // 406dd0-406e30 CBaseModelInfo's (BaseModelInfo.h)
#include "../Peds/PopCycle.h"  // 406e60 CPopCycle::ShouldDealerBeStreamedIn
#include "../Peds/population.h"  // 406e80-406f50 CPopulation's
// carctrl.h ahead of Entity.h, as Android's streaming.cpp has it (:40, :44): its IL takes the unit past
// CAnimManager::GetAnimationBlock's offset in the .pch (precompiled_streaming.h has AnimManager.h right after Timer.h),
// so that copy (406f90) comes after CPopulation's and ahead of CEntity's, as the original's run has it (include order
// fitted to the original's layout, cen13, #4475)
#include "../Control/carctrl.h"
#include "../Core/Entity.h"  // 406fa0-407020 CEntity's
#include "../Control/script.h"  // 407060 CStreamedScripts::GetNumUsersOfStreamedScript
// Streaming.h declares it (see there). Its body is the unit's own text, here: an (RV) form (was FAKEMATCH #4199;
// maintainer's ruling 2026-11-27, #3403). Mobile can't tell where the body was: libGTASA (armv7 and arm64) and Android's
// text have no RequestTxd at all, as mobile streams no txds. PC's bytes accept only a body streaming.cpp parses itself:
// with Streaming.h precompiled, cl inlines a body in the class or after it into RequestModel (4087e0, 119 bytes off),
// where the original calls the copy (407100), and streaming.cpp's .bss needs Streaming.h precompiled (pch2, #3258). A
// plain definition without `inline` gives the same bytes (mbo, rtx). Its place is the original's layout: its copy
// (407100) comes after script.h's (407060), ahead of RequestAnimations' (407120) and EmptyStreamingFunction1 (407140).
// Under the unit's own precompiled header (build.STREAMING_PCH_UNITS) Streaming.h's CStreamingInfo copies come ahead of
// it, as the original's (407070-4070f0), and RequestAnimations' after it once Pools.h's line below is passed. After
// the include lines RequestTxd's copy would come after RequestAnimations' and leave VehicleModelInfo.h's to cheat.h's
// copies (4073a0-407410) 0x20 bytes short of the original's addresses
inline void CStreaming::RequestTxd(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_TXD, flags); }
// Pools.h here, not with the headers that have no copy in the run: its IL between RequestTxd and the stub takes the
// unit past Streaming.h's precompiled RequestAnimations, whose copy then comes ahead of the stub, as the original's
// (407120, 407140), instead of after CGeneral's (include order fitted to the original's layout, lc3, #4475)
#include "../Core/Pools.h"
// 407140: after Streaming.h's RequestAnimations copy (407120), ahead of zones.h's
void EmptyStreamingFunction1() // real name unknown: an empty function nothing calls (was sub_407140)
{
}
// zones.h is precompiled (precompiled_streaming.h), so this line is a repeat. CTheZones::GetLevelPlayerIsIn's copy
// (407150) comes once the unit's own IL passes its offset in the .pch, and these two lines move it there. They are
// Android's relative order (zones.h, Radar.h, CutsceneObject.h, Object.h, ..., General.h): their IL puts it after
// EmptyStreamingFunction1 and ahead of CGeneral's copies, as the original's run has it. This include order is
// fitted to the original's layout (cen13, #4475)
#include "../Core/zones.h"  // 407150 CTheZones::GetLevelPlayerIsIn
#include "../Objects/CutsceneObject.h"
#include "../Objects/Object.h"
#include "../Core/General.h"  // 407160-407180 CGeneral's
#include "../ModelInfo/ClumpModelInfo.h"  // 4071c0 CClumpModelInfo::SetHasComplexHierarchy
#include "../Vehicles/Vehicle.h"  // 4071e0 CVehicle::GetVehicleType
#include "../Core/PtrList.h"  // 4071f0-407210 CPtrNode's and CPtrList's
#include "../Core/Sector.h"  // 407220-407240 CSector's and CRepeatSector's
#include "../Core/World.h"  // 407250-4072e0 CWorld's
#include "../Core/Wanted.h"  // 407310 CWanted::GetWantedLevel
#include "../ModelInfo/TimeModelInfo.h"  // 407320-407330 CTimeInfo's
// 407340 and 407350: after TimeModelInfo.h's copies, ahead of Renderer.h's (407360) and VehicleModelInfo.h's
void EmptyStreamingFunction2() // real name unknown: an empty function nothing calls (was sub_407340)
{
}

void EmptyStreamingFunction3() // real name unknown: an empty function nothing calls (was sub_407350)
{
}
#include "../Core/Renderer.h"  // 407360-407380 CRenderer's
#include "../Animation/CutsceneMgr.h"  // 407390 CCutsceneMgr::IsCutsceneProcessing
#include "../ModelInfo/VehicleModelInfo.h"  // 4073a0-4073d0 CVehicleModelInfo's
#include "../Control/replay.h"  // 4073e0 CReplay::IsPlayingBack
#include "../Core/LoadMonitor.h"  // 4073f0 CLoadMonitor::SetTimeForThisFrame
#include "../Control/cheat.h"  // 407400-407410 CCheat's
#include "../Animation/AnimManager.h"
#include "../Buildings/Building.h"
#include "../Buildings/IplStore.h"
#include "../Collision/ColStore.h"
#include "../Control/gangwars.h"
#include "../Control/pathfind.h"
#include "../Control/record.h"
#include "../Core/Clock.h"
#include "../Core/Debug.h"
#include "../Core/Directory.h"
#include "../Core/Dummy.h"
#include "../Core/FileLoader.h"
#include "../Core/FileMgr.h"
#include "../Core/Game.h"
#include "../Core/KeyGen.h"
#include "../Core/ModelIndices.h"
#include "../Core/Pad.h"
#include "../Core/Timer.h"
#include "../Core/player.h"
#include "../FrontEnd/Radar.h"
#include "../FrontEnd/loadingscreen.h"
#include "../Maths/Maths.h"
#include "../ModelInfo/AtomicModelInfo.h"
#include "../Peds/Ped.h"
#include "../Peds/PlayerPed.h"
#include "../Peds/copped.h"
#include "../RwStuff/MemoryMgr.h"
#include "../RwStuff/TxdStore.h"
#include "weather.h"
#include "../Core/ModelIds.h"
#include "../IOP/cdstream/CdStream.h"
#include "../skeleton/platform.h"  // psFatalErrorMessage (#5711)
#include "MissingAssets.h"
#include "../RwStuff/VisibilityPlugins.h"
#include "../RwStuff/ClumpLoad.h"
#include "../Core/UserSettings.h"
#ifdef PLATFORM_3DS
#include "decoded_tex_3ds.h"
#include "diag_hooks_3ds.h"
#include "geocache_3ds.h"
#include "memory_3ds.h"
#include "heap_rescue_3ds.h"
#include "population_tally_3ds.h"
#include "stream_counters_3ds.h"
#include "stream_purge_3ds.h"
#include "stream_tuning_3ds.h"
#include "repeatable_3ds.h"
#include "texrefill_3ds.h"

const char *PortTexCachePath();

static PortStreamPurgeState gPurgeState;
static unsigned int gHeapGuardFrames;
static bool gHeapCapturePaused;
static bool gPreferNonTxdEvict;
static bool gPreferTxdEvict;
static bool gOnlyFreeTxdEvict;
static bool gOnlyUnusedEvict;
static bool gSkipNonTxdFallback;
static uint32 gTxdLoadedFrame[TXDSTORE_SIZE];
static float gPlayerHorizSpeedMps;
static uint32 gPrevStreamFrameUs;

static bool ChargesStreamingCounter(int32 index);

// Identify optional non-IMG 3DS cache archives that bypass VER2 scans and fatal open errors.
static bool IsOptional3dsCacheImage(const char *pImageName)
{
    if (!pImageName)
        return false;
    const char *texPath = PortTexCachePath();
    const char *geoPath = PortGeoCachePath();
    return (texPath && strcmp(pImageName, texPath) == 0) || (geoPath && strcmp(pImageName, geoPath) == 0);
}
#endif

// The numbers left bare in this file (#4452) are Android's literals too: model ids in the tables below, one-off timings
// (the channels' load times, the next ped, gang and vehicle loads, in PC's frames: STREAMING_FRAME_MS steps since
// #5709), frame staggers (STREAMING_BOATS_CHECK_* and STREAMING_NEW_CAR_CHECK_PERIOD, in frames) and random chances,
// the boats' 500 height and 80 reach, IsVeryBusy's 5 requests, LoadAllRequestedModels' 10 passes, a sector's 50 units
// (World.h's macros where the code allows), the death's 3 sectors kept, the loops' model ranges (the first 1000 ids, 50
// vehicles), the gangs' first 5 members, LoadScene's 5 zone vehicles, the dealers' and spouses' picks, the moving
// heli's 0.1f and the boot defaults of ms_memoryAvailable and desiredNumVehiclesLoaded (Streaming.h's
// STREAMING_DEFAULT_* are Init's, other values)


Int32 CurrentGangMemberToLoad;
Int32 timeBeforeNextGangLoad;
Int32 timeBeforeNextLoad;
static int32 gForcedLayer;  // not in Android's
static bool gbForceLayerRead;
static int32 gTimeBeforeChangeVehicles;
static bool gDisableCopsOnBikes;
static bool gGenerateCopsOnBikes;
bool bLoadingScene;
bool CStreaming::m_bBoatsNeeded;
int32 CStreaming::ms_bIsInitialised;
CStreamingInfo *CStreamingInfo::ms_pArrayBase;
bool CStreaming::ms_disableStreaming;
CStreamingInfo CStreaming::ms_aInfoForModel[NUM_RESOURCE_IDS];
int32 CStreaming::ms_numModelsRequested;
int32 CStreaming::ms_memoryUsed;
char *CStreaming::ms_pStreamingBuffer[NUM_STREAMING_CHANNELS];
int32 CStreaming::ms_streamingBufferSize;
bool CStreaming::ms_bEnableRequestListPurge;
uint32 CStreaming::ms_imageOffsets[NUM_STREAMING_IMAGES];
uint32 CStreaming::ms_imageSizes[NUM_STREAMING_IMAGES];
uint32 CStreaming::ms_interiorImageOffsets[2];
uint32 CStreaming::ms_imageSize;
uint32 CStreaming::ms_lastImageRead;
CStreamingInfo *CStreaming::ms_pStartLoadedList;
CStreamingInfo *CStreaming::ms_pEndLoadedList;
CStreamingInfo *CStreaming::ms_pStartRequestedList;
CStreamingInfo *CStreaming::ms_pEndRequestedList;
CLoadedCarGroup CStreaming::ms_vehiclesLoaded;
Int32 CStreaming::ms_currentZoneType;
Int32 CStreaming::ms_pedsLoaded[MAX_PEDS_LOADED];
Int32 CStreaming::ms_NextPedToLoadFromGroup[POPCYCLE_TYPEGROUPS];
int32 CStreaming::ms_numPedsLoaded;
int16 CStreaming::ms_loadedGangs;
int16 CStreaming::ms_loadedGangCars;
int32 CStreaming::ms_lastCullZone;
int32 CStreaming::ms_numPriorityRequests;
bool CStreaming::m_bStreamHarvesterModelsThisFrame;
bool CStreaming::m_bHarvesterModelsRequested;
int32 CStreaming::ms_oldSectorX;
int32 CStreaming::ms_oldSectorY;
int32 CStreaming::ms_channelError;
CStreaming::StreamChannel CStreaming::ms_channel[NUM_STREAMING_CHANNELS];
bool CStreaming::ms_bLoadingBigModel;
CStreamingFile CStreaming::ms_files[NUM_STREAMING_FILES];
CDirectory *CStreaming::ms_pExtraObjectsDir;
CLinkList<CEntity *> CStreaming::ms_rwObjectInstances;
static RwStream gStreamingStream;
static int32 gGta3ImageIndex;
static int32 gGtaIntImageIndex;  // not in Android's
static CLink<CEntity *> *pCurrentRenderLink;
uint32 CStreaming::ms_memoryAvailable = 25600000;
int32 CStreaming::desiredNumVehiclesLoaded = 12;

static bool bLoadVehiclesWhenLoadingScene = true;
// the camera's height over the ground from which Update requests only the LODs (on the main map) and streams no
// vehicles or peds, and RemoveLeastUsedModel lets the zone's peds and vehicles go first. Real name unknown: Android
// has the literal
#define STREAMING_HIGH_CAMERA_HEIGHT 50.0f  // real name unknown
// AddModelsToRequestList's and InstanceLoadedModels' reach round the camera, on the main map and in an interior. Real
// names unknown: Android has the literals
#ifdef PLATFORM_3DS
#include "draw_distance_3ds.h"
#define STREAMING_RADIUS (80.0f * PortDrawDistanceScale())  // real name unknown
#else
#define STREAMING_RADIUS 80.0f  // real name unknown
#endif
#define STREAMING_INTERIOR_RADIUS 40.0f  // real name unknown
// the fewest zone ped models StreamZoneModels loads and RemoveLeastUsedModel keeps, and the fewest vehicle models it
// keeps on the main map, or with the camera high or in an interior. Real names unknown: Android has the literals
#define STREAMING_MIN_ZONE_PEDS 4  // real name unknown
#define STREAMING_MIN_VEHICLES 7  // real name unknown
#define STREAMING_MIN_VEHICLES_HIGH 4  // real name unknown
// a request bigger than this many CdStream sectors is a large file (bIsLoadingLargeFile): RequestModelStream reads no
// other large file or vehicle with it. Real name unknown: Android has the literal
#define STREAMING_LARGE_FILE_SECTORS 200  // real name unknown
// Streaming's frame timers in game time (#5709, part of #4956): PC counted them in frames, so the zone's peds, the gang
// members and the cars changed with the frame rate, about 5 times as often at 144 fps as at 30, with 3 times the ped
// and vehicle model reads (smeas1's measurements on #5709). They count PC's frames at its 25 fps instead, 40 ms of the
// game clock each, as #4956's fixes do (Timer.h), so at 25 fps nothing changes:
// - StreamZoneModels' next ped (300 frames, 12 s) and gang member (550, 22 s) and StreamVehiclesAndPeds' next car (350,
//   14 s) count down one a frame on PC; here by STREAMING_FRAME_MS steps (StreamingFramesElapsed). They still count
//   only while those functions run (not while IsVeryBusy), as PC's frames did;
// - Update's boats check, on PC every 128th frame (the frame counter's low bits at 106), is once every
//   STREAMING_BOATS_CHECK_PERIOD ms, STREAMING_BOATS_CHECK_PHASE into it;
// - StreamVehiclesAndPeds_Always' check for too few cars, on PC every 64th frame (the low bits at 0), is once every
//   STREAMING_NEW_CAR_CHECK_PERIOD ms.
// Each happens at most once a frame, as on PC. Real names unknown
#define STREAMING_FRAME_MS 40  // real name unknown
#define STREAMING_BOATS_CHECK_PERIOD (128 * STREAMING_FRAME_MS)  // real name unknown
#define STREAMING_BOATS_CHECK_PHASE (106 * STREAMING_FRAME_MS)  // real name unknown
#define STREAMING_NEW_CAR_CHECK_PERIOD (64 * STREAMING_FRAME_MS)  // real name unknown

// Load failures (#5711, #5712), not PC's. PC requested a file again whenever its conversion failed (a corrupt or
// truncated entry), so it was read again on every sweep for as long as it was wanted (240 reads in 13 s in smeas2's
// measurement on #5711), and it read any entry into the streaming buffer whatever its size (#5712: a heap overflow
// with a modded IMG). Now a file whose conversion fails STREAMING_MAX_LOAD_FAILURES times in a row, or that can't fit
// the buffer, is given up: said once on stderr, taken off the requests, and refused by RequestModel (and so is a model
// whose TXD or animations were given up) until RequestFile or RequestSpecialModel puts another file in its slot. A
// success clears the count. With 1.0's data no conversion fails, so nothing changes. Real names unknown
#define STREAMING_MAX_LOAD_FAILURES 5  // real name unknown
#define STREAMING_GIVEN_UP 0xff  // real name unknown
static uint8 gLoadFailures[NUM_RESOURCE_IDS];

// A file for the load errors' messages: its kind and slot, and where it is: its image's name and its sector
void CStreaming::DescribeFile(int32 index, char *pText, int32 size)
{
    const char *pKind;
    int32 slot;
    CStreamingInfo &info = ms_aInfoForModel[index];
    const char *pImage = info.m_image < NUM_STREAMING_FILES && ms_files[info.m_image].m_name[0]
                             ? ms_files[info.m_image].m_name
                             : "an unknown image";

    if (index < RESOURCE_ID_TXD)
        pKind = "model", slot = index;
    else if (index < RESOURCE_ID_COL)
        pKind = "TXD", slot = index - RESOURCE_ID_TXD;
    else if (index < RESOURCE_ID_IPL)
        pKind = "collision file", slot = index - RESOURCE_ID_COL;
    else if (index < RESOURCE_ID_DAT)
        pKind = "IPL", slot = index - RESOURCE_ID_IPL;
    else if (index < RESOURCE_ID_IFP)
        pKind = "path region", slot = index - RESOURCE_ID_DAT;
    else if (index < RESOURCE_ID_RRR)
        pKind = "animation file", slot = index - RESOURCE_ID_IFP;
    else if (index < RESOURCE_ID_SCM)
        pKind = "car recording", slot = index - RESOURCE_ID_RRR;
    else
        pKind = "script", slot = index - RESOURCE_ID_SCM;
    snprintf(pText, size, "%s %d (%s, sector %u, %u sectors)", pKind, slot, pImage, info.m_cdPosn, info.m_cdSize);
}

// The stand-ins (#5711, #5712, MissingAssets.h), with sa.ini's ShowMissingAssets: a given-up TXD becomes an empty
// dictionary whose textures look up as the checker, and a given-up atomic model the MISSING box. Peds, vehicles and
// the other clump models have none: their code needs their frames and bones, so they stay not drawn
bool CStreaming::HasStandIn(int32 index)
{
    if (!MissingAssetsShown())
        return false;
    if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL)
        return CTxdStore::IsValidSlot(index - RESOURCE_ID_TXD);
    if (index < RESOURCE_ID_TXD)
    {
        CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
        return pModelInfo && pModelInfo->GetRwModelType() == rpATOMIC && pModelInfo->AsAtomicModelInfoPtr();
    }
    return false;
}

// A given-up file's stand-in, loaded as the file would be (its memory counted, so RemoveModel's count stays right),
// but kept off the loaded list, so it isn't let go to make room. If something removes it anyway, the next
// RequestModel loads it again
void CStreaming::LoadStandIn(int32 index)
{
    if (ms_aInfoForModel[index].GetStatus() != STRINFO_NOTLOADED)
        return;
    if (index >= RESOURCE_ID_TXD)
        CTxdStore::CreateStandIn(index - RESOURCE_ID_TXD);
    else
    {
        CAtomicModelInfo *pModelInfo = CModelInfo::GetModelInfo(index)->AsAtomicModelInfoPtr();
        RpAtomic *pAtomic = MissingAssetsCreateAtomic(index);
        if (pAtomic == NULL)
            return;
        // as CFileLoader::SetRelatedModelInfoCB sets up a model's atomic
        CVisibilityPlugins::SetAtomicRenderCallback(pAtomic, NULL);
        pModelInfo->SetAtomic(pAtomic);
        CVisibilityPlugins::SetModelInfoIndex(pAtomic, index);
        pModelInfo->SetAlpha(255);
    }
    ms_aInfoForModel[index].SetStatus(STRINFO_LOADED);
#ifdef PLATFORM_3DS
    if (ChargesStreamingCounter(index))
        ms_memoryUsed += ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
    PortMemoryStreamingResident(ms_memoryUsed);
#else
    ms_memoryUsed += ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#endif
}

bool CStreaming::IsModelGivenUp(int32 index)
{
    return gLoadFailures[index] == STREAMING_GIVEN_UP;
}

void CStreaming::GiveUpOnModel(int32 index, const char *pWhy)
{
    char file[160];

    if (gLoadFailures[index] == STREAMING_GIVEN_UP)
        return;
    DescribeFile(index, file, sizeof(file));
    fprintf(stderr, "streaming: gave up on %s: %s\n", file, pWhy);
    gLoadFailures[index] = STREAMING_GIVEN_UP;
    if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADREQUESTED)
        RemoveModel(index);

    // with a stand-in (MissingAssets.h) the file is loaded as that, and what needs it can load
    if (HasStandIn(index))
    {
        LoadStandIn(index);
        return;
    }

    // the requested models that need this TXD or animation file would wait for it for good: they go too. A give-up
    // takes its file off the list (and maybe others), so the scan starts again after each
    if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL || index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
    {
        bool bAgain = true;
        while (bAgain)
        {
            bAgain = false;
            for (CStreamingInfo *pInfo = ms_pStartRequestedList->GetNext(); pInfo != ms_pEndRequestedList;
                 pInfo = pInfo->GetNext())
            {
                int32 file = pInfo - ms_aInfoForModel;
                bool bNeeds = false;
                if (file < RESOURCE_ID_TXD)
                {
                    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(file);
                    bNeeds = pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD == index ||
                             pModelInfo->GetAnimFileIndex() != -1 &&
                                 pModelInfo->GetAnimFileIndex() + RESOURCE_ID_IFP == index;
                }
                else if (file < RESOURCE_ID_COL)
                {
                    int32 parent = CTxdStore::GetParentTxdSlot(file - RESOURCE_ID_TXD);
                    bNeeds = parent != -1 && parent + RESOURCE_ID_TXD == index;
                }
                if (bNeeds)
                {
                    GiveUpOnModel(file, "a file it needs was given up");
                    bAgain = true;
                    break;
                }
            }
        }
    }
}

void CStreaming::ClearLoadFailures(int32 index)
{
    gLoadFailures[index] = 0;
}

// For a conversion that failed: true if the file may be requested again (as PC always did), false once it's given up
bool CStreaming::RequestAgainAfterFailure(int32 index)
{
    if (gLoadFailures[index] != STREAMING_GIVEN_UP && ++gLoadFailures[index] < STREAMING_MAX_LOAD_FAILURES)
        return true;
    GiveUpOnModel(index, "its data didn't load (a corrupt or truncated entry?)");
    return false;
}

// the emergency services' models, by level (eLevelName), and the cop lists' bike cop after the levels. Real name
// unknown: Android has the literal
#define COP_LIST_BIKE MAX_LEVELS  // real name unknown
static int32 gCopCarList[COP_LIST_BIKE + 1] = {599, 596, 597, 598, 523};
static int32 gCopList[COP_LIST_BIKE + 1] = {283, 280, 281, 282, 284};
static int32 gAmbulanceList[MAX_LEVELS] = {-1, 416, 416, 416};
static int32 gMedicList[MAX_LEVELS] = {-1, 274, 276, 275};
static int32 gFireEngineList[MAX_LEVELS] = {-1, 407, 407, 407};
static int32 gFiremanList[MAX_LEVELS] = {-1, 277, 279, 278};
static int32 gCabDriverList[6] = {262, 261, 220, 234, 182, 206};

void CStreamingInfo::Init()
{
    SetStatus(STRINFO_NOTLOADED);
    m_nextIndex = -1;
    m_prevIndex = -1;
    m_nextModelOnCd = -1;
    m_image = 0;
    m_cdSize = 0;
    m_cdPosn = 0;
}

// PC's frames (STREAMING_FRAME_MS steps of the game clock) this frame passed, for StreamZoneModels' and
// StreamVehiclesAndPeds' countdowns (#5709). A clock that went back (a replay's end) passes none. real name unknown:
// named from what it counts
static Int32 StreamingFramesElapsed()
{
    Int32 frames = (Int32)CTimer::GetStepsElapsed(STREAMING_FRAME_MS);
    return frames < 0 ? 0 : frames;
}

// a model waiting for its read: in the request list, or in a channel being read or converted. PC's
// IsTxdUsedByRequestedModels and AreAnimsUsedByRequestedModels walked the request list and the channels for these
static bool IsPendingStatus(int32 status)
{
    return status == STRINFO_LOADREQUESTED || status == STRINFO_LOADING || status == STRINFO_LOADING_LARGEFILE;
}

void CStreamingInfo::SetStatus(int32 status)
{
    if (IsPendingStatus(m_status) != IsPendingStatus(status))
        CStreaming::CountPendingModel((int32)(this - CStreaming::ms_aInfoForModel), IsPendingStatus(status));
    m_status = status;
}

void CStreamingInfo::AddToList(CStreamingInfo *pListHead)
{
    int32 thisIndex = (int32)(this - ms_pArrayBase);
    int32 headIndex = (int32)(pListHead - ms_pArrayBase);

    m_nextIndex = pListHead->m_nextIndex;
    m_prevIndex = headIndex;
    pListHead->m_nextIndex = thisIndex;
    ms_pArrayBase[m_nextIndex].m_prevIndex = thisIndex;
}

void CStreamingInfo::RemoveFromList()
{
    ms_pArrayBase[m_nextIndex].m_prevIndex = m_prevIndex;
    ms_pArrayBase[m_prevIndex].m_nextIndex = m_nextIndex;
    m_nextIndex = -1;
    m_prevIndex = -1;
}

CStreamingInfo *CStreamingInfo::GetNext()
{
    if (m_nextIndex == -1)
        return NULL;
    return &ms_pArrayBase[m_nextIndex];
}

CStreamingInfo *CStreamingInfo::GetPrev()
{
    if (m_prevIndex == -1)
        return NULL;
    return &ms_pArrayBase[m_prevIndex];
}

// Android defines CStreamingInfo::SetNext and SetPrev here for SortRequests (its streaming.cpp:1594), which
// PC hasn't: the original has neither, and LINK 7.0's /OPT:NOREF keeps every function an object emits (#3736)

bool CStreamingInfo::InList()
{
    return m_nextIndex != -1;
}

uint32 CStreamingInfo::GetCdPosn()
{
    return m_cdPosn + CStreaming::ms_files[m_image].m_lsn;
}

uint32 CStreamingInfo::GetCdSize()
{
    return m_cdSize;
}

bool CStreamingInfo::GetCdPosnAndSize(uint32 &posn, uint32 &size)
{
    if (m_cdSize == 0)
        return false;
    posn = m_cdPosn + CStreaming::ms_files[m_image].m_lsn;
    size = m_cdSize;
    return true;
}

void CStreamingInfo::SetCdPosnAndSize(uint32 posn, uint32 size)
{
    m_cdPosn = posn;
    m_cdSize = size;
}

bool CStreaming::IsInitialised()
{
    return ms_bIsInitialised;
}

void CStreaming::InitImageList()
{
    for (int32 i = 0; i < NUM_STREAMING_FILES; i++)
    {
        ms_files[i].m_name[0] = '\0';
        ms_files[i].m_lsn = 0;
    }

    gGta3ImageIndex = AddImageToList("MODELS\\GTA3.IMG", true);
    gGtaIntImageIndex = AddImageToList("MODELS\\GTA_INT.IMG", true);
}

// Ours (#5713): an image the streaming can't use. The game can't go on without its files, so it ends with a message
static void ImageFailed(const char *pImageName, const char *pWhy)
{
    char text[512];

    snprintf(text, sizeof(text), "The game's image file %s %s.\n\nCheck the game's files (or copy them again) and "
             "the IMG lines of data\\gta.dat.", pImageName, pWhy);
    psFatalErrorMessage(text);
}

// Equivalent, and outside #ifdef NONMATCHING as InitImageList inlines it: its inlined strcpy addresses [eax + edx] in the original
// and [edx + eax] here. The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
int32 CStreaming::AddImageToList(const char *pImageName, bool bRegisterFiles)
{
#ifdef PLATFORM_3DS
    bool bOptionalCache = IsOptional3dsCacheImage(pImageName);
#endif
    for (int32 i = 0; i < NUM_STREAMING_FILES; i++)
    {
        if (ms_files[i].m_name[0] == '\0')
        {
            strcpy(ms_files[i].m_name, pImageName);
            ms_files[i].m_lsn = CdStreamOpen(pImageName, false);
            // Fix (#5713): an image that can't be opened is an error. PC kept the failure (Windows' invalid handle,
            // the port's image 0) as the image, so its files were read from another image or not at all, and a read
            // that failed hung RetryLoadFile
            if (ms_files[i].m_lsn == -1)
            {
#ifdef PLATFORM_3DS
                if (bOptionalCache)
                {
                    ms_files[i].m_name[0] = '\0';
                    ms_files[i].m_lsn = 0;
                    return 0;
                }
#endif
                ImageFailed(pImageName, "can't be opened (is it missing?), or too many image files are open");
            }
            ms_files[i].m_bRegister = bRegisterFiles;
            // Fix (#5712): an image whose files aren't registered, added after Init2 sized the buffer (player.img),
            // gets its largest entry counted (PC didn't count it)
            if (!bRegisterFiles
#ifdef PLATFORM_3DS
                && !bOptionalCache
#endif
            )
                FitStreamingBuffer(pImageName);
            return i;
        }
    }
#ifdef PLATFORM_3DS
    if (bOptionalCache)
        return 0;
#endif
    // Fix (#5713): with all NUM_STREAMING_FILES (8) in use PC returned 0, so the image's files were read from gta3.img's
    // offsets (smeas2's case on #5713: player.img's torso TXD from inside a gta3.img model, then a crash at a new game)
    ImageFailed(pImageName, "can't be used: gta.dat lists too many images (the game takes 8 with its own)");
    return 0;
}

void CStreaming::Shutdown()
{
#ifdef PLATFORM_3DS
    CdStreamSync(0);
    CdStreamSync(1);
    PortGeoCacheShutdown();
    PortTexCacheShutdown();
    PortStreamPurgeReset(&gPurgeState);
    gHeapGuardFrames = 0u;
    gHeapCapturePaused = false;
    gPreferNonTxdEvict = false;
    gPreferTxdEvict = false;
    gOnlyFreeTxdEvict = false;
    gSkipNonTxdFallback = false;
    memset(gTxdLoadedFrame, 0, sizeof(gTxdLoadedFrame));
    gPlayerHorizSpeedMps = 0.0f;
    gPrevStreamFrameUs = 0u;
    PortCdStreamSetHighPressure(false);
    if (ms_pStreamingBuffer[0])
        PortMemoryStreamingBufferFree(2 * ms_streamingBufferSize * CDSTREAM_SECTOR_SIZE);
#endif
    CMemoryMgr::FreeAlign(ms_pStreamingBuffer[0]);
    ms_pStreamingBuffer[0] = ms_pStreamingBuffer[1] = NULL;
    ms_streamingBufferSize = 0;
    delete ms_pExtraObjectsDir;
}

// Equivalent, and outside #ifdef NONMATCHING as RemoveScript's copy comes from here: only the padding differs (three nops in the
// original). The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::ReInit()
{
    CTheScripts::StreamedScripts.ReInitialise();
    FlushRequestList();
    DeleteAllRwObjects();
    RemoveAllUnusedModels();

    for (int32 i = 0; i < NUM_RESOURCE_IDS; i++)
    {
        if (ms_aInfoForModel[i].IsFlagSet(STRFLAG_MISSION_REQUIRED))
            SetMissionDoesntRequireModel(i);
    }

    for (int32 i = 0; i < NUM_STREAMED_SCRIPTS; i++)
        RemoveScript(i);

    ms_disableStreaming = false;
    ms_currentZoneType = -1;
    m_bBoatsNeeded = false;

    gGenerateCopsOnBikes = false;
    gDisableCopsOnBikes = false;
    gTimeBeforeChangeVehicles = 0;

    for (int32 i = MODEL_SPECIAL01; i <= MODEL_SPECIAL10; i++)
    {
        RemoveModel(i);
        CModelInfo::GetModelInfo(i)->SetModelName("");
    }
    for (int32 i = MODEL_CLOTHES01; i <= MODEL_CLOTHES01_393; i++)
    {
        RemoveModel(i);
        CModelInfo::GetModelInfo(i)->SetModelName("");
    }
    for (int32 i = MODEL_CUTOBJ01; i <= MODEL_CUTOBJ20; i++)
    {
        RemoveModel(i);
        CModelInfo::GetModelInfo(i)->SetModelName("");
    }
#ifdef PLATFORM_3DS
    gHeapGuardFrames = 0u;
    gPreferNonTxdEvict = false;
    gPreferTxdEvict = false;
    gOnlyFreeTxdEvict = false;
    gSkipNonTxdFallback = false;
    memset(gTxdLoadedFrame, 0, sizeof(gTxdLoadedFrame));
    gPlayerHorizSpeedMps = 0.0f;
    gPrevStreamFrameUs = 0u;
    PortCdStreamSetHighPressure(false);
    if (gHeapCapturePaused)
    {
        gHeapCapturePaused = false;
        PortGeoCacheSetCapturePaused(false);
    }
#endif
}

void CStreaming::UpdateMemoryUsed()
{
}

#ifdef PLATFORM_3DS
#ifdef GTASA_3DS_COUNTERS
// Track per-resource request age; gaps exceeding REQUEST_GAP_MS start a fresh window.
static uint32 gRequestFirstMs[NUM_RESOURCE_IDS];
static uint32 gRequestLastMs[NUM_RESOURCE_IDS];
static const uint32 REQUEST_GAP_MS = 500;

static void NoteRequest(int32 index)
{
    uint32 now = PortStreamMs();
    if (gRequestFirstMs[index] == 0 || now - gRequestLastMs[index] > REQUEST_GAP_MS)
        gRequestFirstMs[index] = now;
    gRequestLastMs[index] = now;
    if (index < RESOURCE_ID_TXD)
        PortGeoCacheNoteRequest(index);
}

// Milliseconds since first requested; clears it
static uint32 TakeRequestAge(int32 index)
{
    uint32 first = gRequestFirstMs[index];
    gRequestFirstMs[index] = 0;
    return first ? PortStreamMs() - first : 0;
}
#else
static void NoteRequest(int32 index)
{
    if (index < RESOURCE_ID_TXD)
        PortGeoCacheNoteRequest(index);
}

static uint32 TakeRequestAge(int32)
{
    return 0;
}
#endif

// Counters kind of one resource
static int StreamKind(int32 index)
{
    if (index < RESOURCE_ID_TXD)
    {
        switch (CModelInfo::GetModelInfo(index)->GetModelType())
        {
        case MI_TYPE_PED:
            return PORT_STREAM_PED;
        case MI_TYPE_VEHICLE:
            return PORT_STREAM_VEHICLE;
        case MI_TYPE_WEAPON:
        case MI_TYPE_CLUMP:
            return PORT_STREAM_CLUMP;
        default:
            return PORT_STREAM_MAP;
        }
    }
    if (index < RESOURCE_ID_COL)
        return PORT_STREAM_TXD;
    if (index < RESOURCE_ID_IPL)
        return PORT_STREAM_COL;
    return PORT_STREAM_OTHER;
}

enum ConvertPath
{
    CONVERT_PATH_NONE,
    CONVERT_PATH_TXD,         // model: dictionary not loaded
    CONVERT_PATH_TXD_PARTS,   // model: dictionary still in parts
    CONVERT_PATH_ANIM,        // model: animation block not loaded
    CONVERT_PATH_UNUSED,      // no requested model wants it
    CONVERT_PATH_PARENT,      // dictionary: parent not loaded
    CONVERT_PATH_LOAD,        // whole load failed
    CONVERT_PATH_LOAD_START,  // first half of a large file failed
    CONVERT_PATH_LOAD_PARTS,  // dictionary in parts failed
    CONVERT_PATH_LOAD_FINISH, // second half of a large file failed
    CONVERT_PATH_REMOVED      // large file removed before its end
};
static const char *const gConvertPathName[] = {"none",   "txd",  "txdparts",  "anim",      "unused",   "parent",
                                               "load",   "loadstart", "loadparts", "loadfinish", "removed"};
static int32 gConvertPath = CONVERT_PATH_NONE;

// Pack dictionary states at request time (low nibble) and read time (high nibble).
static uint8 gDictionaryStateOf[RESOURCE_ID_TXD];
enum DictionaryState
{
    // STRINFO_NOTLOADED to STRINFO_LOADING_LARGEFILE first
    DICTIONARY_SAME_READ = STRINFO_LOADING_LARGEFILE + 1,  // earlier in the model's own read
    DICTIONARY_CHANNEL0,                                    // in channel 0's read
    DICTIONARY_CHANNEL1                                     // in channel 1's read
};
static const char *const gDictionaryStateName[] = {"none", "loaded", "requested", "reading",
                                                   "large", "same",  "ch0",       "ch1"};
// The converting model's states, kept at its conversion's start
// - a failed conversion requests it again, which rewrites them
static uint8 gConvertStates;
static uint32 gReadSerial;
static uint32 gReadSerialOf[NUM_STREAMING_CHANNELS];
// Channel converted first this frame, -1 outside
static int32 gFirstConverted = -1;

// A dictionary's state; ch: the model's channel
static uint8 DictionaryStateOf(int32 txdIndex, int32 ch)
{
    int32 status = CStreaming::ms_aInfoForModel[txdIndex].GetStatus();
    int32 holder = status == STRINFO_LOADING ? CStreaming::ChannelOf(txdIndex) : -1;
    if (holder == -1)
        return (uint8)status;
    if (holder == ch)
        return DICTIONARY_SAME_READ;
    return holder == 0 ? DICTIONARY_CHANNEL0 : DICTIONARY_CHANNEL1;
}

// Log diagnostic details for a failed resource conversion on streaming channel ch:
// - Models record channel read order, conversion order, and dictionary states across stages.
// - Dictionaries record parent slot, available texture pool KiB, and name hash key.
static void ReportConvertFailed(int32 index, int32 ch)
{
    int32 dictionary = -1;
    bool loaded = false;
    char more[160];
    more[0] = '\0';
    uint32 kib = CStreaming::ms_aInfoForModel[index].GetCdSize() * (CDSTREAM_SECTOR_SIZE / 1024);
    if (index < RESOURCE_ID_TXD)
    {
        dictionary = CModelInfo::GetModelInfo(index)->GetTexDictionary();
        loaded = CTxdStore::GetTxd(dictionary) != NULL;
        uint8 states = gConvertStates;
        int32 other = 1 - ch;
        char reads[16];
        if (CStreaming::ChannelLoading(other))
        {
            bool otherFirst = (int32)(gReadSerialOf[other] - gReadSerialOf[ch]) < 0;
            snprintf(reads, sizeof(reads), "ch%d,ch%d", (int)(otherFirst ? other : ch), (int)(otherFirst ? ch : other));
        }
        else
            snprintf(reads, sizeof(reads), "ch%d", (int)ch);
        char converts[16];
        if (gFirstConverted == -1)
            snprintf(converts, sizeof(converts), "sync");
        else
            snprintf(converts, sizeof(converts), "ch%d,ch%d", (int)gFirstConverted, (int)(1 - gFirstConverted));
        snprintf(more, sizeof(more), "ch=%d kib=%u txdAtRequest=%s txdAtRead=%s txdNow=%s readOrder=%s convertOrder=%s",
                 (int)ch, (unsigned)kib, gDictionaryStateName[states & 15], gDictionaryStateName[states >> 4],
                 gDictionaryStateName[DictionaryStateOf(dictionary + RESOURCE_ID_TXD, ch)], reads, converts);
    }
    else if (index < RESOURCE_ID_COL)
        snprintf(more, sizeof(more), "ch=%d kib=%u parent=%d poolFreeKiB=%u key=%08x", (int)ch, (unsigned)kib,
                 (int)CTxdStore::GetParentTxdSlot(index - RESOURCE_ID_TXD),
                 (unsigned)(PortMemoryTexturePoolFree() / 1024),
                 (unsigned)CTxdStore::GetTxdHashKey(index - RESOURCE_ID_TXD));
    else
        snprintf(more, sizeof(more), "ch=%d kib=%u", (int)ch, (unsigned)kib);
    PortStreamConvertFailed(index, StreamKind(index), dictionary, loaded, gConvertPathName[gConvertPath], more);
    gConvertPath = CONVERT_PATH_NONE;
}

// Store lowest priority hint per resource while callers wrap RequestModel with gRequestHint.
static uint16 gRequestHintOf[NUM_RESOURCE_IDS];
static int32 gRequestHint = PORT_STREAM_HINT_GAMEPLAY;
// Ring centre for ring request distances
static float gRingCentreX, gRingCentreY;

static void NoteHint(int32 index)
{
    if (CStreaming::ms_aInfoForModel[index].GetStatus() == STRINFO_NOTLOADED || gRequestHint < gRequestHintOf[index])
        gRequestHintOf[index] = (uint16)gRequestHint;
}

static int32 MetresHint(float metres)
{
    if (!(metres > 0.0f))
        return 0;
    return metres < PORT_STREAM_HINT_METRES_MAX ? (int32)metres : PORT_STREAM_HINT_METRES_MAX;
}

static int32 RingHint(CEntity *pEntity)
{
    float dx = pEntity->GetPosition().x - gRingCentreX;
    float dy = pEntity->GetPosition().y - gRingCentreY;
    return PORT_STREAM_HINT_RING + MetresHint(CMaths::Sqrt(dx * dx + dy * dy));
}

// Per-frame reads pick by hint, sync loads by CD
static bool gHintOrder;
// Per-frame read picks feed the order statistic
static bool gPerFrameRead;

struct PortHintReadScope {
    PortHintReadScope()
    {
        gHintOrder = true;
        gPerFrameRead = true;
    }
    ~PortHintReadScope()
    {
        gHintOrder = false;
        gPerFrameRead = false;
    }
};

// Selection key: hint in 8 m steps, widened to 32 m at aircraft speeds.
static int32 HintKey(int32 index)
{
    return gRequestHintOf[index] >> PortStreamHintShift(gPlayerHorizSpeedMps);
}

void CStreaming::RequestModelWithHint(int32 index, int32 flags, int32 hint)
{
    gRequestHint = hint;
    RequestModel(index, flags);
    gRequestHint = PORT_STREAM_HINT_GAMEPLAY;
}

// A renderer request for an entity in view
void CStreaming::RequestModelInView(int32 index, float metres)
{
    RequestModelWithHint(index, 0, MetresHint(metres));
}

// Per-frame conversion budget, always converting at least one resource per frame:
// - Budget uses remaining time until the frame slot minus post-conversion work and safety margin.
static const uint32 STREAM_BUDGET_MARGIN_US = 2000;
static const uint32 STREAM_BUDGET_MIN_US = 3000;
static const uint32 STREAM_BUDGET_MAX_US = 20000;
// Zero outside the per-frame path
static uint32 gConvertDeadlineUs;
static uint32 gConvertCount;
// Timestamps tracking post-conversion frame duration up to the pacing check.
static uint32 gConvertEndUs;
static uint32 gRestUs;
// Dictionary read in parts: resource, channel, slot
static int32 gPartsIndex = -1;
static int32 gPartsChannel;
static int32 gPartsSlot;

static bool ConvertTimeLeft()
{
    // Restrict repeatable test runs to converting one resource unit per frame.
    if (PortRepeatable())
        return false;
    return (int32)(gConvertDeadlineUs - PortStreamUs()) > 0;
}

// Stop before the next resource
static bool ConvertBudgetSpent()
{
    return gConvertDeadlineUs && gConvertCount && !ConvertTimeLeft();
}

#ifdef GTASA_3DS_COUNTERS
// Queue length and oldest wanted request
static void ReportQueue(CStreamingInfo *start, CStreamingInfo *end, int32 requested)
{
    uint32 now = PortStreamMs();
    uint32 oldest = 0;
    for (CStreamingInfo *info = start->GetNext(); info != end; info = info->GetNext())
    {
        uint32 first = gRequestFirstMs[info - CStreaming::ms_aInfoForModel];
        if (first && now - first > oldest)
            oldest = now - first;
    }
    PortStreamQueue((unsigned int)requested, oldest);
}
#endif

static void MakeLinearSpaceFor(size_t bytes, size_t probeBytes = 0);
static void GuardHeapHeadroom();

// Keep requested entries queued while a dependency loads and clear once finished.
static bool IsStatusLoading(int32 status)
{
    return status == STRINFO_LOADING || status == STRINFO_LOADING_LARGEFILE;
}

static bool IsTxdChainLoading(int32 txd)
{
    int32 cur = txd;
    for (int32 depth = 0; depth < 8 && cur >= 0 && cur < TXDSTORE_SIZE; depth++)
    {
        if (IsStatusLoading(CStreaming::ms_aInfoForModel[RESOURCE_ID_TXD + cur].GetStatus()))
            return true;
        if (!CTxdStore::IsValidSlot(cur))
            break;
        cur = CTxdStore::GetParentTxdSlot(cur);
    }
    return false;
}

static bool HasLoadingDependency(int32 index)
{
    if (index < 0 || index >= NUM_RESOURCE_IDS)
        return false;
    if (index < RESOURCE_ID_TXD)
    {
        CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
        if (!pModelInfo)
            return false;
        if (IsTxdChainLoading(pModelInfo->GetTexDictionary()))
            return true;
        int32 anim = pModelInfo->GetAnimFileIndex();
        if (anim >= 0 && RESOURCE_ID_IFP + anim < RESOURCE_ID_RRR &&
            IsStatusLoading(CStreaming::ms_aInfoForModel[RESOURCE_ID_IFP + anim].GetStatus()))
            return true;
        return false;
    }
    if (index < RESOURCE_ID_COL)
    {
        int32 txd = index - RESOURCE_ID_TXD;
        if (txd < 0 || txd >= TXDSTORE_SIZE || !CTxdStore::IsValidSlot(txd))
            return false;
        return IsTxdChainLoading(CTxdStore::GetParentTxdSlot(txd));
    }
    return false;
}

static void ClearDeferredTxdChain(int32 txd)
{
    int32 cur = txd;
    for (int32 depth = 0; depth < 8 && cur >= 0 && cur < TXDSTORE_SIZE; depth++)
    {
        PortStreamPurgeClear(&gPurgeState, RESOURCE_ID_TXD + cur);
        if (!CTxdStore::IsValidSlot(cur))
            break;
        cur = CTxdStore::GetParentTxdSlot(cur);
    }
}

static void ClearDeferredRequest(int32 index)
{
    if (index < 0 || index >= NUM_RESOURCE_IDS)
        return;
    PortStreamPurgeClear(&gPurgeState, index);
    if (CStreaming::ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED)
        return;
    if (index < RESOURCE_ID_TXD)
    {
        CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
        if (pModelInfo)
        {
            ClearDeferredTxdChain(pModelInfo->GetTexDictionary());
            int32 anim = pModelInfo->GetAnimFileIndex();
            if (anim >= 0 && RESOURCE_ID_IFP + anim < RESOURCE_ID_RRR)
                PortStreamPurgeClear(&gPurgeState, RESOURCE_ID_IFP + anim);
        }
    }
    else if (index < RESOURCE_ID_COL)
    {
        int32 txd = index - RESOURCE_ID_TXD;
        if (txd >= 0 && txd < TXDSTORE_SIZE && CTxdStore::IsValidSlot(txd))
            ClearDeferredTxdChain(CTxdStore::GetParentTxdSlot(txd));
    }
}

static void PruneDeferredRequests(CStreamingInfo *start, CStreamingInfo *end)
{
    if (PortStreamPurgeDeferredCount(&gPurgeState) == 0u)
        return;
    CStreamingInfo *pRequest = start->GetNext();
    while (pRequest != end)
    {
        CStreamingInfo *pNextRequest = pRequest->GetNext();
        int32 index = (int32)(pRequest - CStreaming::ms_aInfoForModel);
        if (PortStreamPurgeShouldPrune(&gPurgeState, index, HasLoadingDependency(index)))
            CStreaming::RemoveModel(index);
        pRequest = pNextRequest;
    }
}
#endif

void CStreaming::Update()
{
    bool bOnSubway = false;  // the DWARF's const 0 (unused)

    g_LoadMonitor.SetTimeForThisFrame(eNumStreamingRequests, ms_numModelsRequested);

    if (TIMER_PAUSED)
        return;

    float height = TheCamera.CalculateGroundHeight(0);
    height = TheCamera.GetPosition().z - height;

#ifdef PLATFORM_3DS
    // Convert active 50 Hz player velocity to horizontal metres per second.
    float vxMps = 0.0f;
    float vyMps = 0.0f;
    if (CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle)
    {
        const CVector &vel = CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle->GetMoveSpeed();
        vxMps = vel.x * 50.0f;
        vyMps = vel.y * 50.0f;
    }
    else if (FindPlayerPed())
    {
        const CVector &vel = FindPlayerSpeed();
        vxMps = vel.x * 50.0f;
        vyMps = vel.y * 50.0f;
    }
    gPlayerHorizSpeedMps = CMaths::Sqrt(vxMps * vxMps + vyMps * vyMps);
#endif

    if (!ms_disableStreaming && !CRenderer::IsLoadingPriority())
    {
#ifdef PLATFORM_3DS
        CVector ringAnchor = TheCamera.GetPosition();
        if (CGame::currArea == AREA_MAIN_MAP && !PortStreamLegacy())
        {
            float dx = 0.0f;
            float dy = 0.0f;
            PortStreamRingOffsetXY(vxMps, vyMps, STREAMING_RADIUS, &dx, &dy);
            ringAnchor.x += dx;
            ringAnchor.y += dy;
        }
        if (height < STREAMING_HIGH_CAMERA_HEIGHT)
        {
            if (CRenderer::ms_bRenderOutsideTunnels)
                AddModelsToRequestList(ringAnchor, 0);
        }
        else if (CGame::currArea == AREA_MAIN_MAP)
            AddLodsToRequestList(ringAnchor, 0);
#else
        if (height < STREAMING_HIGH_CAMERA_HEIGHT)
        {
            if (CRenderer::ms_bRenderOutsideTunnels)
                AddModelsToRequestList(TheCamera.GetPosition(), 0);
        }
        else if (CGame::currArea == AREA_MAIN_MAP)
            AddLodsToRequestList(TheCamera.GetPosition(), 0);
#endif
    }

    // PC: `(CTimer::m_FrameCounter & 127) == 106`, every 128th frame (#5709). Written out, not CTimer::IsNewStep:
    // the steps are offset, as PC's frames were, so the check keeps its place among the other staggered jobs
    if ((CTimer::GetTimeInMilliseconds() + STREAMING_BOATS_CHECK_PERIOD - STREAMING_BOATS_CHECK_PHASE) /
            STREAMING_BOATS_CHECK_PERIOD !=
        (CTimer::GetPreviousTimeInMilliseconds() + STREAMING_BOATS_CHECK_PERIOD - STREAMING_BOATS_CHECK_PHASE) /
            STREAMING_BOATS_CHECK_PERIOD)
    {
        m_bBoatsNeeded = false;
        if (TheCamera.GetPosition().z < 500.0f)
            m_bBoatsNeeded = ThePaths.IsWaterNodeNearby(TheCamera.GetPosition(), 80.0f);
    }

    if (!ms_disableStreaming && !CCutsceneMgr::IsCutsceneProcessing() && CGame::currArea == AREA_MAIN_MAP &&
        !CReplay::IsPlayingBack() && height < STREAMING_HIGH_CAMERA_HEIGHT)
    {
        StreamVehiclesAndPeds_Always(FindPlayerCoors());
        if (!IsVeryBusy())
        {
            StreamVehiclesAndPeds();
            StreamZoneModels(FindPlayerCoors());
        }
    }

#ifdef PLATFORM_3DS
    // Evict resident assets before loading if linear allocation reported a shortfall.
    size_t probeBytes = 0;
    size_t shortfall = PortMemoryDrainLinearShortfall(&probeBytes);
    if (shortfall)
    {
        PortTexCacheNotePressure();
        MakeLinearSpaceFor(shortfall, probeBytes);
    }
    GuardHeapHeadroom();
    PortCdStreamSetHighPressure(ms_numModelsRequested > PORT_STREAM_HIGH_PRESSURE_REQUESTS);
    PORT_POPULATION_MARK(PORT_POPULATION_CONVERT);
#endif
    LoadRequestedModels();
#ifdef PLATFORM_3DS
    PORT_POPULATION_MARK(PORT_POPULATION_CONVERTED);
    PortCdStreamSetHighPressure(ms_numModelsRequested > PORT_STREAM_HIGH_PRESSURE_REQUESTS);
#ifdef GTASA_3DS_COUNTERS
    ReportQueue(ms_pStartRequestedList, ms_pEndRequestedList, ms_numModelsRequested);
#endif
#endif

    const CVector playerPosn = FindPlayerCoors();

    if (CWorld::Players[0].pRemoteVehicle)
    {
        CColStore::AddCollisionNeededAtPosn(playerPosn);
        CColStore::LoadCollision(CWorld::Players[0].pRemoteVehicle->GetPosition(), false);
        CColStore::EnsureCollisionIsInMemory(CWorld::Players[0].pRemoteVehicle->GetPosition());
        CIplStore::AddIplsNeededAtPosn(playerPosn);
        CIplStore::LoadIpls(CWorld::Players[0].pRemoteVehicle->GetPosition(), false);
        CIplStore::EnsureIplsAreInMemory(CWorld::Players[0].pRemoteVehicle->GetPosition());
    }
    else
    {
        CColStore::LoadCollision(playerPosn, false);
        CColStore::EnsureCollisionIsInMemory(playerPosn);
        CIplStore::LoadIpls(playerPosn, false);
        CIplStore::EnsureIplsAreInMemory(playerPosn);
    }

    if (ms_bEnableRequestListPurge)
        PurgeRequestList();
}

void CStreaming::PurgeRequestList()
{
    CStreamingInfo *pToDelete;
    CStreamingInfo *pPrev;
    int32 index;

    pToDelete = ms_pEndRequestedList->GetPrev();
    while (pToDelete != ms_pStartRequestedList)
    {
        index = (int32)(pToDelete - ms_aInfoForModel);
        pPrev = pToDelete->GetPrev();
        if (!pToDelete->IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED | STRFLAG_FORCE_LOAD |
                                  STRFLAG_PRIORITY_LOAD))
#ifdef PLATFORM_3DS
        {
            if (PortStreamPurgeShouldDefer(HasLoadingDependency(index)))
                PortStreamPurgeMarkDeferred(&gPurgeState, index);
            else
                RemoveModel(index);
        }
#else
            RemoveModel(index);
#endif
        pToDelete = pPrev;
    }
}

bool CStreaming::IsVeryBusy()
{
    return (CRenderer::IsLoadingPriority() || ms_numModelsRequested > 5) ? TRUE : FALSE;
}

void CStreaming::UpdateForAnimViewer()
{
    AddModelsToRequestList(CVector(0.0f, 0.0f, 0.0f), 0);
    LoadRequestedModels();
    sprintf(gString, "Requested %d, memory size %dK\n", ms_numModelsRequested, 2 * ms_memoryUsed);
}

// Fix (#5711): how many times RetryLoadFile reads a file again before it gives up. PC read it again for good, in a
// loop with no wait: a lasting read error (a bad sector, a removed drive, a dropped network share) froze the frame at
// 100% of a core, with no message (smeas2 measured 115,000 reads a second). The system already retries a failed read
// itself before it reports one, so a few more here are enough for a passing error; then the game ends with a message
// that names the image and the offset. Ending it, not skipping the file: the file may be one the game waits for
// (LoadAllRequestedModels, a mission's model, the player's clothes), which would then wait for good, and a drive
// that can't be read will fail the next file too. Real name unknown
#define STREAMING_MAX_READ_ATTEMPTS 8  // real name unknown

static void ReadFailed(uint32 posn, uint32 size)
{
    char text[512];
    uint32 image = posn >> CDSTREAM_IMAGE_SHIFT;
    unsigned long long offset = (unsigned long long)(posn & CDSTREAM_SECTOR_MASK) * CDSTREAM_SECTOR_SIZE;

    snprintf(text, sizeof(text),
             "The game can't read %s: %u bytes at offset %llu failed %d times.\n\nThe file may be damaged or "
             "cut short, or its drive may have gone. Check the game's files (or copy them again) and start the "
             "game again.",
             image < MAX_CDIMAGES && gCdImageNames[image][0] ? gCdImageNames[image] : "a streaming image",
             size * CDSTREAM_SECTOR_SIZE, offset, STREAMING_MAX_READ_ATTEMPTS);
    psFatalErrorMessage(text);
}

void CStreaming::RetryLoadFile(int32 ch)
{
    int32 cdStreamStatus;

    CPad::StopPadsShaking();

    if (ms_channelError != -1)
        CLoadingScreen::Pause();

    while (ms_channelError != -1)
    {
        switch (ms_channel[ch].status)
        {
        case STATUS_ERROR:
            ms_channel[ch].attempts++;
            cdStreamStatus = CdStreamGetStatus(ch);
            if (cdStreamStatus == CDSTREAM_STATUS_READING)
            {
                cdStreamStatus = CdStreamGetStatus(ch);
                if (cdStreamStatus == CDSTREAM_STATUS_READING)
                    break;
            }
            else if (cdStreamStatus == CDSTREAM_STATUS_QUEUED)
                break;
            // Fix (#5711): a bounded number of reads, then the error (above)
            if (ms_channel[ch].attempts >= STREAMING_MAX_READ_ATTEMPTS)
                ReadFailed(ms_channel[ch].loadStart, ms_channel[ch].loadSize);
        case STATUS_IDLE:
            CdStreamRead(ch, ms_pStreamingBuffer[ch], ms_channel[ch].loadStart, ms_channel[ch].loadSize);
#ifdef PLATFORM_3DS
            gReadSerialOf[ch] = ++gReadSerial;
#endif
            ms_channel[ch].status = STATUS_LOADING;
            ms_channel[ch].loadTime = -600;
            break;
        case STATUS_LOADING:
            if (ProcessLoadingChannel(ch))
            {
                if (ms_channel[ch].status == STATUS_LOADING_LARGEFILE)
                    ProcessLoadingChannel(ch);
                ms_channelError = -1;
            }
            break;
        default:
            break;
        }
    }

    CLoadingScreen::Continue();
}

int32 CStreaming::GetDiscInDrive()
{
    int32 status = CdStreamGetStatus(0);

    if (ms_channel[0].status == STATUS_LOADING)
    {
        CdStreamSync(0);
        ProcessLoadingChannel(0);
    }

    if (ms_channel[0].status == STATUS_LOADING_LARGEFILE)
        ProcessLoadingChannel(0);

    // a switch: libGTASA's compare is at the keyword's column (930:2) and CdStreamRead one level deeper (933:3)
    switch (status)
    {
    case 0:
        CdStreamRead(0, ms_pStreamingBuffer[0], 0, 1);
        return 0;
    }
    return -1;
}

void CStreaming::AddModelsToRequestList(const CVector &posn, uint32 reqFlag)
{
    float MinX, MinY, MaxX, MaxY;
    Int32 nLeft, nBottom, nRight, nTop, nMiddleX, nMiddleY, nDistX, nDistY;
    Int32 LoopX, LoopY;
    float radius;

    radius = STREAMING_RADIUS;
    if (CGame::currArea != AREA_MAIN_MAP)
        radius = STREAMING_INTERIOR_RADIUS;

    MinX = posn.x - radius;
    MaxX = posn.x + radius;
    MinY = posn.y - radius;
    MaxY = posn.y + radius;
#ifdef PLATFORM_3DS
    gRingCentreX = posn.x;
    gRingCentreY = posn.y;
#endif

    int32 visAreaSector = radius / 50.0f;
#ifdef PLATFORM_3DS
    // Clamp sector scan radius to at least one to avoid loading full neighbors.
    if (visAreaSector < 1)
        visAreaSector = 1;
#endif

    nMiddleX = SECTOR_FROM_COORD(posn.x);
    nMiddleY = SECTOR_FROM_COORD(posn.y);
    nLeft = MAX((Int32)SECTOR_FROM_COORD(MinX), 0);
    nBottom = MAX((Int32)SECTOR_FROM_COORD(MinY), 0);
    nRight = MIN((Int32)SECTOR_FROM_COORD(MaxX), NUM_SECTORS_X - 1);
    nTop = MIN((Int32)SECTOR_FROM_COORD(MaxY), NUM_SECTORS_Y - 1);

    CWorld::AdvanceCurrentScanCode();

    nDistY = nBottom - nMiddleY;
    for (LoopY = nBottom; LoopY <= nTop; LoopY++)
    {
        nDistX = nLeft - nMiddleX;
        for (LoopX = nLeft; LoopX <= nRight; LoopX++)
        {
            CSector &sector = CWorld::GetSector(LoopX, LoopY);
            CRepeatSector &rsector = CWorld::GetRepeatSector(LoopX, LoopY);
            if (nDistX * nDistX + nDistY * nDistY <= (visAreaSector - 1) * (visAreaSector - 1))
            {
                ProcessEntitiesInSectorList(sector.GetOverlapBuildingPtrList(), reqFlag);
                ProcessEntitiesInSectorList(rsector.GetOverlapObjectPtrList(), reqFlag);
                ProcessEntitiesInSectorList(sector.GetOverlapDummyPtrList(), reqFlag);
            }
            else if (nDistX * nDistX + nDistY * nDistY <= (visAreaSector + 2) * (visAreaSector + 2))
            {
                ProcessEntitiesInSectorList(sector.GetOverlapBuildingPtrList(), posn.x, posn.y, MinX, MinY, MaxX, MaxY,
                                            radius, reqFlag);
                ProcessEntitiesInSectorList(rsector.GetOverlapObjectPtrList(), posn.x, posn.y, MinX, MinY, MaxX, MaxY,
                                            radius, reqFlag);
                ProcessEntitiesInSectorList(sector.GetOverlapDummyPtrList(), posn.x, posn.y, MinX, MinY, MaxX, MaxY,
                                            radius, reqFlag);
            }
            nDistX++;
        }
        nDistY++;
    }
}

void CStreaming::ProcessEntitiesInSectorList(CPtrList &list, float CenterX, float CenterY, float MinX, float MinY,
                                             float MaxX, float MaxY, float radius, uint32 reqFlag)
{
    float DistanceSqr;
    CBaseModelInfo *pModelInfo;
    CTimeInfo *pTimeInfo;
    float maxDist;
    float radiusSqr = radius * radius;

    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (pEntity->GetScanCode() == CWorld::GetCurrentScanCode())
            continue;
        pEntity->SetScanCode(CWorld::GetCurrentScanCode());

        if (!CStreaming::HasModelLoaded(pEntity->GetModelIndex()) && !pEntity->m_nFlags.bStreamingDontDelete &&
            pEntity->IsInCurrentArea() && !pEntity->m_nFlags.bDontStream && pEntity->m_nFlags.bIsVisible)
        {
            pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
            pTimeInfo = pModelInfo->GetTimeInfo();
            if (pTimeInfo && !CClock::GetIsTimeInRange(pTimeInfo->GetTimeOn(), pTimeInfo->GetTimeOff()))
                continue;

            maxDist = pModelInfo->GetLodDistance();
            maxDist = CMaths::Min(radiusSqr, maxDist * maxDist);

            if (pEntity->GetPosition().x > MinX && pEntity->GetPosition().x < MaxX && pEntity->GetPosition().y > MinY &&
                pEntity->GetPosition().y < MaxY)
            {
                DistanceSqr = (CenterX - pEntity->GetPosition().x) * (CenterX - pEntity->GetPosition().x) +
                              (CenterY - pEntity->GetPosition().y) * (CenterY - pEntity->GetPosition().y);
                if (DistanceSqr < maxDist)
                {
                    if (pModelInfo->GetRwObject() && !pEntity->GetRwObject())
                        pEntity->CreateRwObject();
#ifdef PLATFORM_3DS
                    RequestModelWithHint(pEntity->GetModelIndex(), reqFlag, RingHint(pEntity));
#else
                    RequestModel(pEntity->GetModelIndex(), reqFlag);
#endif
                }
            }
        }
    }
}

void CStreaming::ProcessEntitiesInSectorList(CPtrList &list, uint32 reqFlag)
{
    CBaseModelInfo *pModelInfo;
    CTimeInfo *pTimeInfo;

    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (pEntity->GetScanCode() == CWorld::GetCurrentScanCode())
            continue;
        pEntity->SetScanCode(CWorld::GetCurrentScanCode());

        // One condition, an operand per line: the columns of its first two lines fit
        // `if(!CStreaming::HasModelLoaded(pEntity->GetModelIndex()) &&` and
        // `!pEntity->m_nFlags.bStreamingDontDelete &&` exactly; IsInCurrentArea is called on the third line, the
        // bitfields are tested on the fourth.
        if (!CStreaming::HasModelLoaded(pEntity->GetModelIndex()) && !pEntity->m_nFlags.bStreamingDontDelete &&
            pEntity->IsInCurrentArea() && !pEntity->m_nFlags.bDontStream && pEntity->m_nFlags.bIsVisible)
        {
            pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
            pTimeInfo = pModelInfo->GetTimeInfo();
            if (pTimeInfo && !CClock::GetIsTimeInRange(pTimeInfo->GetTimeOn(), pTimeInfo->GetTimeOff()))
                continue;

            if (pModelInfo->GetRwObject() && !pEntity->GetRwObject())
                pEntity->CreateRwObject();
#ifdef PLATFORM_3DS
            RequestModelWithHint(pEntity->GetModelIndex(), reqFlag, RingHint(pEntity));
#else
            RequestModel(pEntity->GetModelIndex(), reqFlag);
#endif
        }
    }
}

void CStreaming::AddLodsToRequestList(const CVector &posn, uint32 reqFlag)
{
    float MinX, MinY, MaxX, MaxY;
    Int32 nLeft, nBottom, nRight, nTop, nMiddleX, nMiddleY, nDistX, nDistY;
    Int32 LoopX, LoopY;
    float radius = CRenderer::ms_fFarClipPlane;

    MinX = posn.x - radius;
    MaxX = radius + posn.x;
    MinY = posn.y - radius;
    MaxY = radius + posn.y;
#ifdef PLATFORM_3DS
    gRingCentreX = posn.x;
    gRingCentreY = posn.y;
#endif

    int32 visAreaSector;

    nLeft = MAX((Int32)WORLD_TO_LOD_SECTOR(MinX), 0);
    nBottom = MAX((Int32)WORLD_TO_LOD_SECTOR(MinY), 0);
    nRight = MIN((Int32)WORLD_TO_LOD_SECTOR(MaxX), NUM_LOD_SECTORS_X - 1);
    nTop = MIN((Int32)WORLD_TO_LOD_SECTOR(MaxY), NUM_LOD_SECTORS_Y - 1);

    CWorld::AdvanceCurrentScanCode();

    for (LoopY = nBottom; LoopY <= nTop; LoopY++)
    {
        for (LoopX = nLeft; LoopX <= nRight; LoopX++)
        {
            ProcessEntitiesInSectorList(CWorld::GetLodPtrList(LoopX, LoopY), posn.x, posn.y, MinX, MinY, MaxX, MaxY,
                                        radius, reqFlag);
        }
    }
}

void CStreaming::InstanceLoadedModels(const CVector &posn)
{
    float MinX, MinY, MaxX, MaxY;
    Int32 nLeft, nBottom, nRight, nTop, nMiddleX, nMiddleY;
    Int32 LoopX, LoopY;
    float radius;

    radius = STREAMING_RADIUS;
    if (CGame::currArea != AREA_MAIN_MAP)
        radius = STREAMING_INTERIOR_RADIUS;

    MinX = posn.x - radius;
    MaxX = posn.x + radius;
    MinY = posn.y - radius;
    MaxY = posn.y + radius;

    nMiddleX = SECTOR_FROM_COORD(posn.x);
    nMiddleY = SECTOR_FROM_COORD(posn.y);
    nLeft = MAX((Int32)SECTOR_FROM_COORD(MinX), 0);
    nBottom = MAX((Int32)SECTOR_FROM_COORD(MinY), 0);
    nRight = MIN((Int32)SECTOR_FROM_COORD(MaxX), NUM_SECTORS_X - 1);
    nTop = MIN((Int32)SECTOR_FROM_COORD(MaxY), NUM_SECTORS_Y - 1);

    for (LoopY = nBottom; LoopY <= nTop; LoopY++)
    {
        for (LoopX = nLeft; LoopX <= nRight; LoopX++)
        {
            CSector &sector = CWorld::GetSector(LoopX, LoopY);
            CRepeatSector &rsector = CWorld::GetRepeatSector(LoopX, LoopY);
            InstanceLoadedModelsInSectorList(sector.GetOverlapBuildingPtrList());
            InstanceLoadedModelsInSectorList(rsector.GetOverlapObjectPtrList());
            InstanceLoadedModelsInSectorList(sector.GetOverlapDummyPtrList());
        }
    }
}

void CStreaming::InstanceLoadedModelsInSectorList(CPtrList &list)
{
    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (pEntity->IsInCurrentArea() && !pEntity->GetRwObject())
            pEntity->CreateRwObject();
    }
}

bool CStreaming::IsObjectInCdImage(int32 index)
{
    uint32 posn, size;
    return ms_aInfoForModel[index].GetCdPosnAndSize(posn, size);
}

void CStreaming::RequestModel(int32 index, int32 flags)
{
#ifdef PLATFORM_3DS
    if (PortStreamPurgeDeferredCount(&gPurgeState) > 0u)
        ClearDeferredRequest(index);
    if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADED)
    {
        NoteRequest(index);
        NoteHint(index);
    }
    if (index < RESOURCE_ID_TXD && ms_aInfoForModel[index].GetStatus() == STRINFO_NOTLOADED)
        gDictionaryStateOf[index] =
            DictionaryStateOf(CModelInfo::GetModelInfo(index)->GetTexDictionary() + RESOURCE_ID_TXD, -1);
#endif
    // FAKEMATCH (#4349): an invented dead call (rqa's), which only steers RequestAnimations' copy to its place. cl
    // holds the first precompiled partner of RequestModel's call cycle that it references: this makes that RequestIpl,
    // so RequestAnimations' copy comes out in the head run, as the original's (407120). C2 deletes it: the same bytes
    if (0)
        RequestIpl(index, flags);
    // Fix (#5711, #5712): a file the streaming gave up on isn't requested again (Load failures, above); its stand-in,
    // if it has one, is loaded instead
    if (gLoadFailures[index] == STREAMING_GIVEN_UP)
    {
        if (HasStandIn(index))
            LoadStandIn(index);
        return;
    }
    if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADREQUESTED)
    {
        if ((flags & STRFLAG_PRIORITY_LOAD) && !ms_aInfoForModel[index].IsFlagSet(STRFLAG_PRIORITY_LOAD))
        {
            ms_numPriorityRequests++;
            ms_aInfoForModel[index].SetFlag(STRFLAG_PRIORITY_LOAD);
        }
    }
    else if (ms_aInfoForModel[index].GetStatus() != STRINFO_NOTLOADED)
        flags &= ~STRFLAG_PRIORITY_LOAD;

    ms_aInfoForModel[index].SetFlag(flags);

    if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED)
    {
        if (ms_aInfoForModel[index].InList())
        {
            ms_aInfoForModel[index].RemoveFromList();
            if (index >= RESOURCE_ID_TXD || (CModelInfo::GetModelInfo(index)->GetModelType() != MI_TYPE_PED &&
                                             CModelInfo::GetModelInfo(index)->GetModelType() != MI_TYPE_VEHICLE))
            {
                if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED))
                    ms_aInfoForModel[index].AddToList(ms_pStartLoadedList);
            }
        }
    }
    else if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING &&
             ms_aInfoForModel[index].GetStatus() != STRINFO_LOADREQUESTED &&
             ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING_LARGEFILE)
    {
        if (ms_aInfoForModel[index].GetStatus() == STRINFO_NOTLOADED)
        {
            if (index < RESOURCE_ID_TXD)
            {
                CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
                RequestTxd(pModelInfo->GetTexDictionary(), flags);
                int32 animFileIndex = pModelInfo->GetAnimFileIndex();
                if (animFileIndex != -1)
                    RequestAnimations(animFileIndex, STRFLAG_FORCE_LOAD);
                // Fix (#5711, #5712): nor is a model whose TXD or animations were given up, which would wait for them
                if (IsModelGivenUp(pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD) &&
                        !HasStandIn(pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD) ||
                    animFileIndex != -1 && IsModelGivenUp(animFileIndex + RESOURCE_ID_IFP))
                {
                    ms_aInfoForModel[index].ClearFlags();
                    GiveUpOnModel(index, "a file it needs was given up");
                    return;
                }
            }
            else if (index < RESOURCE_ID_COL)
            {
                int32 parent = CTxdStore::GetParentTxdSlot(index - RESOURCE_ID_TXD);
                if (parent != -1)
                    RequestTxd(parent, flags);
                // Fix (#5711, #5712): nor a TXD whose parent was given up
                if (parent != -1 && IsModelGivenUp(parent + RESOURCE_ID_TXD) && !HasStandIn(parent + RESOURCE_ID_TXD))
                {
                    ms_aInfoForModel[index].ClearFlags();
                    GiveUpOnModel(index, "its parent TXD was given up");
                    return;
                }
            }
            ms_aInfoForModel[index].AddToList(ms_pStartRequestedList);
            ms_numModelsRequested++;
            if (flags & STRFLAG_PRIORITY_LOAD)
                ms_numPriorityRequests++;
        }
        ms_aInfoForModel[index].ClearFlags();
        ms_aInfoForModel[index].SetFlag(flags);
        ms_aInfoForModel[index].SetStatus(STRINFO_LOADREQUESTED);
    }
}

#ifdef PLATFORM_3DS
// Exclude texture dictionaries from ms_memoryUsed because they charge the dedicated texture pool.
static bool ChargesStreamingCounter(int32 index)
{
    return index < RESOURCE_ID_TXD || index >= RESOURCE_ID_COL;
}

// Save and restore TXD-focused eviction flags across texture-pool reclamation passes.
struct PortTxdEvictScope {
    bool prevPreferTxd;
    bool prevOnlyFreeTxd;
    bool prevSkipNonTxd;
    PortTxdEvictScope()
        : prevPreferTxd(gPreferTxdEvict),
          prevOnlyFreeTxd(gOnlyFreeTxdEvict),
          prevSkipNonTxd(gSkipNonTxdFallback)
    {
        gPreferTxdEvict = true;
        gOnlyFreeTxdEvict = false;
        gSkipNonTxdFallback = false;
    }
    ~PortTxdEvictScope()
    {
        gPreferTxdEvict = prevPreferTxd;
        gOnlyFreeTxdEvict = prevOnlyFreeTxd;
        gSkipNonTxdFallback = prevSkipNonTxd;
    }
};

// Evict LRU assets to reserve texture-pool space before loading a dictionary:
// - Prefer unreferenced TXDs first, then opportunistically clear spare zero-ref TXDs for hysteresis.
static void MakeTexturePoolSpaceFor(size_t bytes)
{
    const size_t maxSize = (size_t)-1;
    const size_t minNeed =
        bytes > maxSize - GTASA_3DS_TEXTURE_POOL_RESERVE ? maxSize : bytes + GTASA_3DS_TEXTURE_POOL_RESERVE;
    if (PortMemoryTexturePoolFree() >= minNeed)
        return;

    PortTxdEvictScope evictScope;
    while (PortMemoryTexturePoolFree() < minNeed)
    {
        size_t beforeFree = PortMemoryTexturePoolFree();
        if (!CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE))
            return;
        if (!gSkipNonTxdFallback && PortMemoryTexturePoolFree() <= beforeFree)
            gSkipNonTxdFallback = true;
    }

    const size_t hysteresisTarget = PortStreamTexPoolHysteresisTarget(bytes, GTASA_3DS_TEXTURE_POOL_RESERVE);
    gOnlyFreeTxdEvict = true;
    for (int extra = 0; extra < 16 && PortMemoryTexturePoolFree() < hysteresisTarget; extra++)
    {
        if (!CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE))
            break;
    }
}

static bool EvictLeastUsedModelForMemory(void *)
{
    return CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE);
}

// Prefer evicting non-TXD assets during heap recovery so app heap actually frees.
static bool EvictLeastUsedModelForHeap(void *)
{
    gPreferNonTxdEvict = true;
    bool evicted = CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE);
    gPreferNonTxdEvict = false;
    return evicted;
}

// Remove one unused file while another is converted, leaving entities and their objects alone.
static bool EvictUnusedFileForRescue(void *)
{
    gOnlyUnusedEvict = true;
    bool evicted = EvictLeastUsedModelForHeap(NULL);
    gOnlyUnusedEvict = false;
    return evicted;
}

static bool ReleaseDeferredForMemory(void *)
{
    return PortRenderReleaseDeferred();
}

// Evict LRU assets until linear room and contiguous allocation satisfy the demand.
static void MakeLinearSpaceFor(size_t bytes, size_t probeBytes)
{
    PortMemoryRecoverLinearSpace(bytes, probeBytes, EvictLeastUsedModelForMemory, ReleaseDeferredForMemory, NULL);
}

// Check sbrk heap headroom periodically so mallinfo adds no per-frame cost.
static void GuardHeapHeadroom()
{
    static const unsigned int HEAP_GUARD_INTERVAL_FRAMES = 30u;
    bool rescued = PortHeapGuardDue();
    if (++gHeapGuardFrames < HEAP_GUARD_INTERVAL_FRAMES && !rescued)
        return;
    gHeapGuardFrames = 0u;

    bool wasPaused = gHeapCapturePaused;
    PortMemoryRecoverHeapHeadroom(&gHeapCapturePaused, EvictLeastUsedModelForHeap, ReleaseDeferredForMemory, NULL);
    PortMemoryReserveRefill();
    if (gHeapCapturePaused != wasPaused)
    {
        PortGeoCacheSetCapturePaused(gHeapCapturePaused);
        char detail[96];
        snprintf(detail, sizeof(detail), "headroom geocache=%s unclaimed=%lu",
                 gHeapCapturePaused ? "paused" : "resumed", (unsigned long)PortMemoryHeapUnclaimed());
        PortDiagEvent("memory heap", detail);
    }
}
#endif

void CStreaming::RemoveModel(int32 index)
{
#ifdef PLATFORM_3DS
    PortStreamPurgeClear(&gPurgeState, index);
#endif
    if (ms_aInfoForModel[index].GetStatus() == STRINFO_NOTLOADED)
        return;

    if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED)
    {
        if (index < RESOURCE_ID_TXD)
        {
            CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
            pModelInfo->DeleteRwObject();
            if (pModelInfo->GetModelType() == MI_TYPE_PED)
            {
                for (int32 i = 0; i < MAX_PEDS_LOADED; i++)
                {
                    if (ms_pedsLoaded[i] == index)
                    {
                        ms_pedsLoaded[i] = -1;
                        ms_numPedsLoaded--;
                    }
                }
            }
            if (pModelInfo->GetModelType() == MI_TYPE_VEHICLE)
                RemoveCarModel(index);
        }
        else if (index < RESOURCE_ID_COL)
            CTxdStore::RemoveTxd(index - RESOURCE_ID_TXD);
        else if (index < RESOURCE_ID_IPL)
            CColStore::RemoveCol(index - RESOURCE_ID_COL);
        else if (index < RESOURCE_ID_DAT)
            CIplStore::RemoveIpl(index - RESOURCE_ID_IPL);
        else if (index < RESOURCE_ID_IFP)
            ThePaths.UnLoadPathFindData(index - RESOURCE_ID_DAT);
        else if (index < RESOURCE_ID_RRR)
            CAnimManager::RemoveAnimBlock(index - RESOURCE_ID_IFP);
        else if (index < RESOURCE_ID_SCM)
        {
        }
        else
            CTheScripts::StreamedScripts.RemoveStreamedScriptFromMemory(index - RESOURCE_ID_SCM);

#ifdef PLATFORM_3DS
        uint32_t cachedCharge = PortGeoCacheTakeLoadedCharge(index);
        uint32_t removedBytes =
            cachedCharge ? cachedCharge : (ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE);
        if (cachedCharge > 0 || ChargesStreamingCounter(index))
            ms_memoryUsed -= removedBytes;
        PortMemoryStreamingResident(ms_memoryUsed);
        PortStreamRemoved(index, removedBytes);
#else
        ms_memoryUsed -= ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#endif
    }

    if (ms_aInfoForModel[index].InList())
    {
        if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADREQUESTED)
        {
            ms_numModelsRequested--;
            if (ms_aInfoForModel[index].IsFlagSet(STRFLAG_PRIORITY_LOAD))
            {
                ms_aInfoForModel[index].ClearFlag(STRFLAG_PRIORITY_LOAD);
                ms_numPriorityRequests--;
            }
        }
        ms_aInfoForModel[index].RemoveFromList();
    }
    else if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADING)
    {
        for (int32 i = 0; i < NUM_STREAMING_CHANNEL_MODELS; i++)
        {
            if (ms_channel[0].currentLoading[i] == index)
                ms_channel[0].currentLoading[i] = -1;
            if (ms_channel[1].currentLoading[i] == index)
                ms_channel[1].currentLoading[i] = -1;
        }
    }

    if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADING_LARGEFILE)
    {
        if (index < RESOURCE_ID_TXD)
            RpClumpGtaCancelStream();
        else if (index < RESOURCE_ID_COL)
            CTxdStore::RemoveTxd(index - RESOURCE_ID_TXD);
        else if (index < RESOURCE_ID_IPL)
            CColStore::RemoveCol(index - RESOURCE_ID_COL);
        else if (index < RESOURCE_ID_DAT)
            CIplStore::RemoveIpl(index - RESOURCE_ID_IPL);
        else if (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
            CAnimManager::RemoveAnimBlock(index - RESOURCE_ID_IFP);
        else if (index >= RESOURCE_ID_SCM)
            CTheScripts::StreamedScripts.RemoveStreamedScriptFromMemory(index - RESOURCE_ID_SCM);
    }

#ifdef PLATFORM_3DS
    if (index < RESOURCE_ID_TXD)
        PortGeoCacheNoteRemoved(index);
#endif
    ms_aInfoForModel[index].SetStatus(STRINFO_NOTLOADED);
}

void CStreaming::RequestVehicleUpgrade(int32 modelId, int32 flags)
{
    RequestModel(modelId, flags);

    int32 otherModelId = CVehicleModelInfo::GetLinkedUpgradeList().FindOtherUpgrade(modelId);
    if (otherModelId != -1)
        RequestModel(otherModelId, flags);
}

bool CStreaming::HasVehicleUpgradeLoaded(int32 modelId)
{
    bool hasLoaded = HasModelLoaded(modelId);

    if (hasLoaded)
    {
        Int32 otherModelId = CVehicleModelInfo::GetLinkedUpgradeList().FindOtherUpgrade(modelId);
        if (otherModelId != -1)
            hasLoaded = HasModelLoaded(otherModelId);
    }
    return hasLoaded;
}

// Android's, with the PC's TXD arm and txd references written from the asm. size is the sector count and the byte
// length is `size * CDSTREAM_SECTOR_SIZE` at each use, as libGTASA's location list has it (`size` in r1 for the GetCdSize() load only).
// The `index >= RESOURCE_ID_TXD &&` that vanishes from the bytes keeps the parent's CTxdStore::GetTxd a call (the copy
// at 408340): the logging compiler scores that site weighted=100 with it and 64 without, against inlT=74. Android's
// pHasLoaded in the model arm's tail gives `mov al, [flags]; test al, 6; lea ecx, [info]` and the colouring order
// (pStream edi, the byte length ebp, index * 20 ebx), and in the tail's SetStatus it keeps the status store ahead of
// the GetCdSize() load. cl also emits the inline copies of CBaseModelInfo::SetAlpha and
// CAnimManager::GetAnimationBlock (406df0, 406f90) for this function.
// 2026-11-17: the TXD arm is written like the model arm, the parent test's failure as the else of the success path.
// The early return ahead of the flags test is gone; with this shape the second arm's IsFlagSet/AddToList also
// takes Android's pHasLoaded. pHasLoaded at the RequestModel and GetCdSize() sites still spills it to a stack slot
#ifdef PLATFORM_3DS
struct PortTxdBufferScope {
    PortTxdBufferScope(const void *buffer, uint32 cdPosn)
    {
        PortTexCacheBeginTxdBuffer(buffer, cdPosn);
    }
    ~PortTxdBufferScope()
    {
        PortTexCacheEndTxdBuffer();
    }
};
#endif

bool CStreaming::ConvertBufferToObject(char *pBuffer, int32 index, int32 ch)
{
    CBaseModelInfo *pModelInfo;
    CStreamingInfo *pHasLoaded = &ms_aInfoForModel[index];
    RwMemory memInfo;
    int32 size;
    bool fail = false, rt;  // fail is unused (libGTASA's DWARF: const 0)
#ifdef PLATFORM_3DS
    PortHeapEvictScope evictScope(EvictUnusedFileForRescue);
    uint32_t cachedCharge = 0;
#endif

    size = pHasLoaded->GetCdSize();
    memInfo.start = (RwUInt8 *)pBuffer;
    memInfo.length = size * CDSTREAM_SECTOR_SIZE;

    RwStream *pStream = _rwStreamInitialize(&gStreamingStream, FALSE, rwSTREAMMEMORY, rwSTREAMREAD, &memInfo);
#ifdef PLATFORM_3DS
    // Snapshot dictionary states before a failed conversion re-requests the model.
    if (index < RESOURCE_ID_TXD)
        gConvertStates = gDictionaryStateOf[index];
#endif

    if (index < RESOURCE_ID_TXD)
    {
        pModelInfo = CModelInfo::GetModelInfo(index);
        int32 animBlockIndex = pModelInfo->GetAnimFileIndex();

        if (CTxdStore::GetTxd(pModelInfo->GetTexDictionary()) &&
#ifdef PLATFORM_3DS
            // Hold model conversion until its multi-frame texture dictionary finishes loading.
            (pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD != gPartsIndex ||
             ms_aInfoForModel[gPartsIndex].GetStatus() != STRINFO_LOADING_LARGEFILE) &&
#endif
            (animBlockIndex == -1 || CAnimManager::GetAnimationBlock(animBlockIndex)->m_loaded))
        {
            CTxdStore::AddRef(pModelInfo->GetTexDictionary());
            if (animBlockIndex != -1)
                CAnimManager::AddAnimBlockRef(animBlockIndex);

            CTxdStore::SetCurrentTxd(pModelInfo->GetTexDictionary());

            if (pModelInfo->GetRwModelType() == rpATOMIC)
            {
#ifdef PLATFORM_3DS
                if (PortGeoCacheIsRemapped(index))
                {
                    uint64_t loadStartUs = PortStreamUs();
                    uint32_t heapBytes = 0;
                    uint32_t blockBytes = 0;
                    bool ok = PortGeoCacheBuildAtomic(index, (const uint8_t *)pBuffer,
                                                      (uint32_t)(size * CDSTREAM_SECTOR_SIZE), &heapBytes,
                                                      &blockBytes);
                    if (ok)
                    {
                        uint32_t loadUs = (uint32_t)(PortStreamUs() - loadStartUs);
                        cachedCharge = heapBytes + blockBytes;
                        if (cachedCharge == 0)
                            cachedCharge = 1;
                        PortGeoCacheSetLoadedCharge(index, cachedCharge);
                        PortGeoCacheRecordCachedAtomicLoad(index, loadUs, heapBytes, blockBytes);
                        rt = true;
                    }
                    else
                    {
                        int origImg = 0;
                        uint32_t origSector = 0;
                        uint32_t origSectors = 0;
                        if (PortGeoCacheFallback(index, &origImg, &origSector, &origSectors))
                        {
                            ms_aInfoForModel[index].SetCdImage(origImg);
                            ms_aInfoForModel[index].SetCdPosnAndSize(origSector, origSectors);
                            ms_aInfoForModel[index].SetNextModelOnCd(-1);
                        }
                        CTxdStore::RemoveRefWithoutDelete(pModelInfo->GetTexDictionary());
                        if (animBlockIndex != -1)
                            CAnimManager::RemoveAnimBlockRefWithoutDelete(animBlockIndex);
                        gConvertPath = CONVERT_PATH_LOAD;
                        RemoveModel(index);
                        RequestModel(index, ms_aInfoForModel[index].GetFlags());
                        RwStreamClose(pStream, &memInfo);
                        return false;
                    }
                }
                else
                {
                    uint64_t loadStartUs = PortStreamUs();
#endif
                    RtDict *pUVDict = NULL;
                    RwChunkHeaderInfo chunkHeader;

                    RwStreamReadChunkHeaderInfo(pStream, &chunkHeader);
                    if (chunkHeader.type == rwID_UVANIMDICT)
                    {
                        pUVDict = RtDictSchemaStreamReadDict(&_rpUVAnimDictSchema, pStream);
                        RtDictSchemaSetCurrentDict(&_rpUVAnimDictSchema, pUVDict);
                    }
                    RwStreamClose(pStream, &memInfo);
                    RwStream *pStream =
                        _rwStreamInitialize(&gStreamingStream, FALSE, rwSTREAMMEMORY, rwSTREAMREAD, &memInfo);
                    rt = CFileLoader::LoadAtomicFile(pStream, index);
#ifdef PLATFORM_3DS
                    if (pUVDict)
                        PortGeoCacheExcludeModel((int)index);
#endif
                    if (pUVDict)
                        RtDictDestroy(pUVDict);
#ifdef PLATFORM_3DS
                    if (rt)
                        PortGeoCacheRecordUncachedAtomicLoad(index, (uint32_t)(PortStreamUs() - loadStartUs));
                }
#endif
            }
            else
            {
                if (pModelInfo->GetModelType() == MI_TYPE_PED)
                {
                }
                rt = CFileLoader::LoadClumpFile(pStream, index);
            }

            if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING_LARGEFILE)
            {
                CTxdStore::RemoveRefWithoutDelete(pModelInfo->GetTexDictionary());
                if (animBlockIndex != -1)
                    CAnimManager::RemoveAnimBlockRefWithoutDelete(animBlockIndex);
                if (rt && pModelInfo->GetModelType() == MI_TYPE_VEHICLE)
                    rt = AddToLoadedVehiclesList(index);
            }

            if (!rt)
            {
#ifdef PLATFORM_3DS
                gConvertPath = CONVERT_PATH_LOAD;
#endif
                RemoveModel(index);
                // Fix (#5711): requested again only until STREAMING_MAX_LOAD_FAILURES failures (above); PC always
                // requested it again. Accepted as the original's: class U, maintainer 2026-11-20 on #3296 (was
                // FAKEMATCH #2832). ms_aInfoForModel[index] for Android's pHasLoaded, which then takes a stack slot
                if (RequestAgainAfterFailure(index))
                    RequestModel(index, ms_aInfoForModel[index].GetFlags());
                RwStreamClose(pStream, &memInfo);
                return false;
            }
        }
        else
        {
#ifdef PLATFORM_3DS
            if (!CTxdStore::GetTxd(pModelInfo->GetTexDictionary()))
                gConvertPath = CONVERT_PATH_TXD;
            else if (pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD == gPartsIndex &&
                     ms_aInfoForModel[gPartsIndex].GetStatus() == STRINFO_LOADING_LARGEFILE)
                gConvertPath = CONVERT_PATH_TXD_PARTS;
            else
                gConvertPath = CONVERT_PATH_ANIM;
#endif
            RemoveModel(index);
            // Accepted as the original's: class U, maintainer 2026-11-20 on #3296 (was FAKEMATCH #2832).
            // ms_aInfoForModel[index] for Android's pHasLoaded, which then takes a stack slot
            RequestModel(index, ms_aInfoForModel[index].GetFlags());
            RwStreamClose(pStream, &memInfo);
            return false;
        }
    }
    else if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL)
    {
#ifdef PLATFORM_3DS
        PortTxdBufferScope txdScope(pBuffer, ms_aInfoForModel[index].GetCdPosn());
#endif
        int32 txd = index - RESOURCE_ID_TXD;
        int32 parent = CTxdStore::GetParentTxdSlot(txd);

        if (parent == -1 || CTxdStore::GetTxd(parent))
        {
            if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED |
                                                   STRFLAG_FORCE_LOAD) &&
                !IsTxdUsedByRequestedModels(txd))
            {
#ifdef PLATFORM_3DS
                gConvertPath = CONVERT_PATH_UNUSED;
#endif
                RemoveModel(index);
                RwStreamClose(pStream, &memInfo);
                return false;
            }
#ifdef PLATFORM_3DS
            // Split texture dictionary loading across frames while holding a temporary eviction reference.
            if (gConvertDeadlineUs && gPartsIndex == -1)
            {
                rt = CTxdStore::StartLoadTxdParts(txd, pStream);
                if (rt)
                {
                    ms_aInfoForModel[index].SetStatus(STRINFO_LOADING_LARGEFILE);
                    CTxdStore::AddRef(txd);
                    gPartsIndex = index;
                }
            }
            else if (ms_bLoadingBigModel)
#else
            if (ms_bLoadingBigModel)
#endif
            {
                rt = CTxdStore::StartLoadTxd(txd, pStream);
                if (rt)
                    ms_aInfoForModel[index].SetStatus(STRINFO_LOADING_LARGEFILE);
            }
            else
                rt = CTxdStore::LoadTxd(txd, pStream);

            if (!rt)
            {
#ifdef PLATFORM_3DS
                if (gConvertDeadlineUs && gPartsIndex == -1)
                    gConvertPath = CONVERT_PATH_LOAD_PARTS;
                else if (ms_bLoadingBigModel)
                    gConvertPath = CONVERT_PATH_LOAD_START;
                else
                    gConvertPath = CONVERT_PATH_LOAD;
#endif
                RemoveModel(index);
                // Fix (#5711): requested again only until STREAMING_MAX_LOAD_FAILURES failures (above)
                if (RequestAgainAfterFailure(index))
                    RequestModel(index, ms_aInfoForModel[index].GetFlags());
                RwStreamClose(pStream, &memInfo);
                return false;
            }
        }
        else
        {
#ifdef PLATFORM_3DS
            gConvertPath = CONVERT_PATH_PARENT;
#endif
            RemoveModel(index);
            RequestModel(index, ms_aInfoForModel[index].GetFlags());
            RwStreamClose(pStream, &memInfo);
            return false;
        }
    }
    else if (index >= RESOURCE_ID_COL && index < RESOURCE_ID_IPL)
    {
        if (!CColStore::LoadCol(index - RESOURCE_ID_COL, (uint8 *)pBuffer, size * CDSTREAM_SECTOR_SIZE))
        {
#ifdef PLATFORM_3DS
            gConvertPath = CONVERT_PATH_LOAD;
#endif
            RemoveModel(index);
            // Fix (#5711): requested again only until STREAMING_MAX_LOAD_FAILURES failures (above). Accepted as the
            // original's: class U, maintainer 2026-11-20 on #3296 (was FAKEMATCH #2832). ms_aInfoForModel[index] for
            // Android's pHasLoaded, which then takes a stack slot
            if (RequestAgainAfterFailure(index))
                RequestModel(index, ms_aInfoForModel[index].GetFlags());
            RwStreamClose(pStream, &memInfo);
            return false;
        }
    }
    else if (index >= RESOURCE_ID_IPL && index < RESOURCE_ID_DAT)
    {
        if (!CIplStore::LoadIpl(index - RESOURCE_ID_IPL, (uint8 *)pBuffer, size * CDSTREAM_SECTOR_SIZE))
        {
#ifdef PLATFORM_3DS
            gConvertPath = CONVERT_PATH_LOAD;
#endif
            RemoveModel(index);
            // Fix (#5711): requested again only until STREAMING_MAX_LOAD_FAILURES failures (above). Accepted as the
            // original's: class U, maintainer 2026-11-20 on #3296 (was FAKEMATCH #2832). ms_aInfoForModel[index] for
            // Android's pHasLoaded, which then takes a stack slot
            if (RequestAgainAfterFailure(index))
                RequestModel(index, ms_aInfoForModel[index].GetFlags());
            RwStreamClose(pStream, &memInfo);
            return false;
        }
    }
    else if (index >= RESOURCE_ID_DAT && index < RESOURCE_ID_IFP)
    {
        ThePaths.LoadPathFindData(pStream, index - RESOURCE_ID_DAT);
    }
    else if (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
    {
        if (!pHasLoaded->IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED | STRFLAG_FORCE_LOAD) &&
            !AreAnimsUsedByRequestedModels(index - RESOURCE_ID_IFP))
        {
#ifdef PLATFORM_3DS
            gConvertPath = CONVERT_PATH_UNUSED;
#endif
            RemoveModel(index);
            RwStreamClose(pStream, &memInfo);
            return false;
        }
        CAnimManager::LoadAnimFile(pStream, true, NULL);
        CAnimManager::CreateAnimAssocGroups();
    }
    else if (index >= RESOURCE_ID_RRR && index < RESOURCE_ID_SCM)
    {
        CVehicleRecording::Load(pStream, index - RESOURCE_ID_RRR, size * CDSTREAM_SECTOR_SIZE);
    }
    else if (index >= RESOURCE_ID_SCM)
    {
        CTheScripts::StreamedScripts.LoadStreamedScript(pStream, index - RESOURCE_ID_SCM);
    }

    RwStreamClose(pStream, &memInfo);

    if (index < RESOURCE_ID_TXD)
    {
        if (pModelInfo->GetModelType() != MI_TYPE_VEHICLE && pModelInfo->GetModelType() != MI_TYPE_PED)
        {
            CAtomicModelInfo *pAtomicModelInfo = pModelInfo->AsAtomicModelInfoPtr();
            if (pAtomicModelInfo)
            {
                if (pHasLoaded->GetFlags() & (STRFLAG_LOADSCENE | STRFLAG_MISSION_REQUIRED))
                    pAtomicModelInfo->SetAlpha(255);
                else
                    pAtomicModelInfo->SetAlpha(0);
            }
            if (!pHasLoaded->IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED))
                pHasLoaded->AddToList(ms_pStartLoadedList);
        }
    }
    else if (index < RESOURCE_ID_COL || (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR) ||
             index >= RESOURCE_ID_SCM)
    {
        if (!pHasLoaded->IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED))
            pHasLoaded->AddToList(ms_pStartLoadedList);
    }

    ClearLoadFailures(index);  // ours (#5711): a success clears the count of failures in a row

    if (pHasLoaded->GetStatus() != STRINFO_LOADING_LARGEFILE)
    {
        pHasLoaded->SetStatus(STRINFO_LOADED);
        // Accepted as the original's: class U, maintainer 2026-11-20 on #3296 (was FAKEMATCH #2832).
        // ms_aInfoForModel[index] for Android's pHasLoaded, which then takes a stack slot
#ifdef PLATFORM_3DS
        if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL)
            gTxdLoadedFrame[index - RESOURCE_ID_TXD] = CTimer::m_FrameCounter;
        if (cachedCharge > 0)
            ms_memoryUsed += cachedCharge;
        else if (ChargesStreamingCounter(index))
            ms_memoryUsed += ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
        PortMemoryStreamingResident(ms_memoryUsed);
#else
        ms_memoryUsed += ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#endif
    }

    return true;
}

bool CStreaming::FinishLoadingLargeFile(char *pBuffer, int32 index)
{
    RwMemory memInfo;
    bool fail = false, rt;  // fail is unused (libGTASA's DWARF: const 0)
    CBaseModelInfo *pModelInfo;

#ifdef PLATFORM_3DS
    PortHeapEvictScope evictScope(EvictUnusedFileForRescue);
    // Snapshot dictionary states before a failed large-file conversion re-requests the model.
    if (index < RESOURCE_ID_TXD)
        gConvertStates = gDictionaryStateOf[index];
#endif
    if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING_LARGEFILE)
    {
        if (index < RESOURCE_ID_TXD)
            CModelInfo::GetModelInfo(index)->RemoveRef();
#ifdef PLATFORM_3DS
        gConvertPath = CONVERT_PATH_REMOVED;
#endif
        return false;
    }

    memInfo.start = (RwUInt8 *)pBuffer;
    memInfo.length = ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;

    RwStream *pStream = _rwStreamInitialize(&gStreamingStream, FALSE, rwSTREAMMEMORY, rwSTREAMREAD, &memInfo);

    if (index < RESOURCE_ID_TXD)
    {
        pModelInfo = CModelInfo::GetModelInfo(index);
        CTxdStore::SetCurrentTxd(pModelInfo->GetTexDictionary());
        rt = CFileLoader::FinishLoadClumpFile(pStream, index);
        if (rt)
            rt = AddToLoadedVehiclesList(index);
        pModelInfo->RemoveRef();
        CTxdStore::RemoveRefWithoutDelete(pModelInfo->GetTexDictionary());
        if (pModelInfo->GetAnimFileIndex() != -1)
            CAnimManager::RemoveAnimBlockRefWithoutDelete(pModelInfo->GetAnimFileIndex());
    }
    else if (index < RESOURCE_ID_COL)
    {
#ifdef PLATFORM_3DS
        PortTxdBufferScope txdScope(pBuffer, ms_aInfoForModel[index].GetCdPosn());
#endif
        CTxdStore::AddRef(index - RESOURCE_ID_TXD);
        rt = CTxdStore::FinishLoadTxd(index - RESOURCE_ID_TXD, pStream);
        CTxdStore::RemoveRefWithoutDelete(index - RESOURCE_ID_TXD);
    }

    RwStreamClose(pStream, &memInfo);

    ms_aInfoForModel[index].SetStatus(STRINFO_LOADED);
#ifdef PLATFORM_3DS
    if (ChargesStreamingCounter(index))
#endif
    ms_memoryUsed += ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
#ifdef PLATFORM_3DS
    PortMemoryStreamingResident(ms_memoryUsed);
#endif

    if (!rt)
    {
#ifdef PLATFORM_3DS
        gConvertPath = CONVERT_PATH_LOAD_FINISH;
#endif
        RemoveModel(index);
        // Fix (#5711): requested again only until STREAMING_MAX_LOAD_FAILURES failures (above)
        if (RequestAgainAfterFailure(index))
            RequestModel(index, ms_aInfoForModel[index].GetFlags());
        return false;
    }

#ifdef PLATFORM_3DS
    if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL)
        gTxdLoadedFrame[index - RESOURCE_ID_TXD] = CTimer::m_FrameCounter;
#endif
    return true;
}

bool CStreaming::ProcessLoadingChannel(int32 ch)
{
    int32 status = CdStreamGetStatus(ch);
    int32 index;
    int32 i;
    int32 size;
    int32 txd;

    if (status == 0)
    {
        if (ms_channel[ch].status == STATUS_LOADING_LARGEFILE)
        {
            index = ms_channel[ch].currentLoading[0];
            ms_channel[ch].status = STATUS_IDLE;
#ifdef PLATFORM_3DS
            PortStreamConvertBegin();
#endif
#ifdef PLATFORM_3DS
            if (!FinishLoadingLargeFile(&ms_pStreamingBuffer[ch][ms_channel[ch].bufferOffset[0] * CDSTREAM_SECTOR_SIZE], index))
                ReportConvertFailed(index, ch);
#else
            FinishLoadingLargeFile(&ms_pStreamingBuffer[ch][ms_channel[ch].bufferOffset[0] * CDSTREAM_SECTOR_SIZE], index);
#endif
#ifdef PLATFORM_3DS
            PortStreamConvertEnd(index, StreamKind(index), ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE,
                                 TakeRequestAge(index), gRequestHintOf[index]);
#endif
            ms_channel[ch].currentLoading[0] = -1;
        }
        else
        {
            ms_channel[ch].status = STATUS_IDLE;
            for (i = 0; i < NUM_STREAMING_CHANNEL_MODELS; i++)
            {
                index = ms_channel[ch].currentLoading[i];
                if (index == -1)
                    continue;
#ifdef PLATFORM_3DS
                // Pause channel conversion once the frame time budget expires until next frame.
                if (ConvertBudgetSpent())
                {
                    ms_channel[ch].status = STATUS_LOADING;
                    break;
                }
                if (index == gPartsIndex && ch == gPartsChannel && i == gPartsSlot)
                {
                    if (!ContinueTxdParts(ch, i))
                    {
                        ms_channel[ch].status = STATUS_LOADING;
                        break;
                    }
                    continue;
                }
#endif

                size = ms_aInfoForModel[index].GetCdSize();

                if (index < RESOURCE_ID_TXD && CModelInfo::GetModelInfo(index)->GetModelType() == MI_TYPE_VEHICLE &&
                    ms_vehiclesLoaded.CountMembers() >= desiredNumVehiclesLoaded && !RemoveLoadedVehicle() &&
                    !ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED))
                {
                    txd = CModelInfo::GetModelInfo(index)->GetTexDictionary();
                    RemoveModel(index);
                    if (ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED))
                        RequestModel(index, ms_aInfoForModel[index].GetFlags());
                    else if (CTxdStore::GetNumRefs(txd) == 0)
                        RemoveTxd(txd);
                    continue;
                }

#ifdef PLATFORM_3DS
                PortStreamEvictBegin();
                if (!ChargesStreamingCounter(index))
                    MakeTexturePoolSpaceFor(
                        PortDecodedTexPoolDemand((uint32_t)(size * CDSTREAM_SECTOR_SIZE), PortTexCacheIsActive()));
                else
#endif
                if (index < RESOURCE_ID_IPL || index >= RESOURCE_ID_DAT)
                    MakeSpaceFor(size * CDSTREAM_SECTOR_SIZE);
#ifdef PLATFORM_3DS
                if (index < RESOURCE_ID_TXD)
                {
                    size_t needBytes = size > 0 ? (size_t)size * CDSTREAM_SECTOR_SIZE : 0;
                    size_t probeBytes = 0;
                    if (needBytes > 0 && linearSpaceFree() < 14u * 1024u * 1024u)
                        probeBytes = needBytes < 262144u ? needBytes : 262144u;
                    MakeLinearSpaceFor(needBytes, probeBytes);
                }
                PortStreamEvictEnd();
                PortStreamConvertBegin();
#endif

#ifdef PLATFORM_3DS
                if (!ConvertBufferToObject(&ms_pStreamingBuffer[ch][ms_channel[ch].bufferOffset[i] * CDSTREAM_SECTOR_SIZE], index, ch))
                    ReportConvertFailed(index, ch);
#else
                ConvertBufferToObject(&ms_pStreamingBuffer[ch][ms_channel[ch].bufferOffset[i] * CDSTREAM_SECTOR_SIZE], index, ch);
#endif
#ifdef PLATFORM_3DS
                gConvertCount++;
                if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING_LARGEFILE)
                    PortStreamConvertEnd(index, StreamKind(index), size * CDSTREAM_SECTOR_SIZE, TakeRequestAge(index),
                                         gRequestHintOf[index]);
                else
                    PortStreamConvertEnd(index, StreamKind(index), 0, 0, gRequestHintOf[index]);
                // A dictionary in parts keeps its slot
                if (index == gPartsIndex)
                {
                    gPartsChannel = ch;
                    gPartsSlot = i;
                    if (!ContinueTxdParts(ch, i))
                    {
                        ms_channel[ch].status = STATUS_LOADING;
                        break;
                    }
                    continue;
                }
#endif

                if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADING_LARGEFILE)
                {
                    ms_channel[ch].status = STATUS_LOADING_LARGEFILE;
                    ms_channel[ch].bufferOffset[0] = ms_channel[ch].bufferOffset[i];
                    ms_channel[ch].currentLoading[0] = index;
                    if (i == 0)
                        continue;
                }
                ms_channel[ch].currentLoading[i] = -1;
            }
        }

#ifdef PLATFORM_3DS
        // Keep big-model lock active while channel zero holds or converts the combined buffer.
        if (ms_bLoadingBigModel && gPartsIndex == -1 && ms_channel[ch].status == STATUS_IDLE)
#else
        if (ms_bLoadingBigModel && ms_channel[ch].status != STATUS_LOADING_LARGEFILE)
#endif
        {
            ms_bLoadingBigModel = false;
            for (i = 0; i < NUM_STREAMING_CHANNEL_MODELS; i++)
                ms_channel[1].currentLoading[i] = -1;
        }
#ifdef PLATFORM_3DS
        PruneDeferredRequests(ms_pStartRequestedList, ms_pEndRequestedList);
#endif
        return true;
    }

    if (status == CDSTREAM_STATUS_READING || status == CDSTREAM_STATUS_QUEUED)
        return false;
    ms_channel[ch].error = status;
    ms_channel[ch].status = STATUS_ERROR;
    if (ms_channelError != -1)
        return false;
    ms_channelError = ch;
    RetryLoadFile(ch);
    return true;
}

int32 CStreaming::GetNextFileOnCd(int32 cdPosn, bool bUsePriority)
{
    CStreamingInfo *pRequest, *pNextRequest;
    uint32 nextPosnOnCd = -1;
    uint32 firstPosnOnCd = -1;
    int32 firstOnCdIndex = -1;
    int32 nextOnCdIndex = -1;
    int32 index;
    uint32 posn;
#ifdef PLATFORM_3DS
    int32 bestKey = 0x7fffffff;
    int32 minKey = 0x7fffffff;
#endif

    pRequest = ms_pStartRequestedList->GetNext();
    while (pRequest != ms_pEndRequestedList)
    {
        index = (int32)(pRequest - ms_aInfoForModel);
        pNextRequest = pRequest->GetNext();
#ifdef PLATFORM_3DS

        if (PortStreamPurgeIsDeferred(&gPurgeState, index))
        {
            bool hasDep = HasLoadingDependency(index);
            bool skipRead = PortStreamPurgeShouldSkipRead(&gPurgeState, index, hasDep);
            if (PortStreamPurgeShouldPrune(&gPurgeState, index, hasDep))
                RemoveModel(index);
            if (skipRead)
            {
                pRequest = pNextRequest;
                continue;
            }
        }
#endif

        if (bUsePriority && ms_numPriorityRequests != 0 && !pRequest->IsFlagSet(STRFLAG_PRIORITY_LOAD))
        {
            pRequest = pNextRequest;
            continue;
        }

        if (index < RESOURCE_ID_TXD)
        {
            CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
            int32 txd = pModelInfo->GetTexDictionary();
            int32 status = ms_aInfoForModel[txd + RESOURCE_ID_TXD].GetStatus();
            if (status != STRINFO_LOADED && status != STRINFO_LOADING)
            {
                pRequest = pNextRequest;
                RequestModel(txd + RESOURCE_ID_TXD, ms_aInfoForModel[index].GetFlags());
                continue;
            }
            int32 animIndex = pModelInfo->GetAnimFileIndex();
            if (animIndex != -1)
            {
                animIndex += RESOURCE_ID_IFP;
                status = ms_aInfoForModel[animIndex].GetStatus();
                if (status != STRINFO_LOADED && status != STRINFO_LOADING)
                {
                    pRequest = pNextRequest;
                    RequestModel(animIndex, STRFLAG_FORCE_LOAD);
                    continue;
                }
            }
        }
        else if (index < RESOURCE_ID_COL)
        {
            int32 parentTxd = CTxdStore::GetParentTxdSlot(index - RESOURCE_ID_TXD);
            if (parentTxd != -1)
            {
                parentTxd += RESOURCE_ID_TXD;
                int32 status = ms_aInfoForModel[parentTxd].GetStatus();
                if (status != STRINFO_LOADED && status != STRINFO_LOADING)
                {
                    pRequest = pNextRequest;
                    RequestModel(parentTxd, STRFLAG_FORCE_LOAD);
                    continue;
                }
            }
        }
        else if (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
        {
            // model 7: its anims wait for it (unnamed)
            if (CCutsceneMgr::IsCutsceneProcessing() || ms_aInfoForModel[MODEL_MALE01].GetStatus() != STRINFO_LOADED)
            {
                pRequest = pNextRequest;
                continue;
            }
        }

#ifdef PLATFORM_3DS
        // Select lowest-hint requests first, breaking ties by contiguous CD image order.
        int32 key = HintKey(index);
        if (key < minKey)
            minKey = key;
        if (gHintOrder)
        {
            if (key > bestKey)
            {
                pRequest = pNextRequest;
                continue;
            }
            if (key < bestKey)
            {
                bestKey = key;
                nextPosnOnCd = firstPosnOnCd = -1;
                nextOnCdIndex = firstOnCdIndex = -1;
            }
        }
#endif
        posn = ms_aInfoForModel[index].GetCdPosn();
        if (posn < firstPosnOnCd)
        {
            firstPosnOnCd = posn;
            firstOnCdIndex = index;
        }
        if (posn < nextPosnOnCd && posn >= cdPosn)
        {
            nextPosnOnCd = posn;
            nextOnCdIndex = index;
        }
        pRequest = pNextRequest;
    }

    if (nextOnCdIndex == -1)
        nextOnCdIndex = firstOnCdIndex;
#ifdef PLATFORM_3DS
    if (gPerFrameRead && nextOnCdIndex != -1)
    {
        int shift = PortStreamHintShift(gPlayerHorizSpeedMps);
        PortStreamPick(HintKey(nextOnCdIndex) << shift, minKey << shift);
    }
#endif

    if (nextOnCdIndex == -1 && ms_numPriorityRequests != 0)
    {
        ms_numPriorityRequests = 0;
        nextOnCdIndex = GetNextFileOnCd(cdPosn, false);
    }

    return nextOnCdIndex;
}

int32 CStreaming::GetCdImageOffset(int32 cdPosn)
{
    int32 nearestImg = -1;
    int32 nearestDist = 0x7fffffff;
    int32 dist;
    int32 i;

    if (cdPosn > ms_imageOffsets[ms_lastImageRead] && cdPosn <= ms_imageOffsets[ms_lastImageRead] + ms_imageSize)
        return ms_imageOffsets[ms_lastImageRead];

    if (CFileMgr::IsDVDDualLayer())
    {
        for (i = 0; i < NUM_STREAMING_IMAGES; i++)
        {
            if (ms_imageOffsets[i] != -1)
            {
                if (cdPosn <= ms_imageOffsets[i])
                    dist = ms_imageOffsets[i] - cdPosn;
                else
                    dist = cdPosn - ms_imageOffsets[i] - ms_imageSize;

                if (!(cdPosn < CFileMgr::GetDVDLayer1Start() && ms_imageOffsets[i] > CFileMgr::GetDVDLayer1Start()) &&
                    !(cdPosn > CFileMgr::GetDVDLayer1Start() && ms_imageOffsets[i] < CFileMgr::GetDVDLayer1Start()))
                {
                    if (dist < nearestDist)
                    {
                        nearestDist = dist;
                        nearestImg = i;
                    }
                }
            }
        }
    }

    if (nearestImg == -1)
    {
        for (i = 0; i < NUM_STREAMING_IMAGES; i++)
        {
            if (ms_imageOffsets[i] != -1)
            {
                if (cdPosn <= ms_imageOffsets[i])
                    dist = ms_imageOffsets[i] - cdPosn;
                else
                    dist = cdPosn - ms_imageOffsets[i] - ms_imageSize;

                if (dist < nearestDist)
                {
                    nearestDist = dist;
                    nearestImg = i;
                }
            }
        }
    }

    ms_lastImageRead = nearestImg;
    return ms_imageOffsets[nearestImg];
}

void CStreaming::ForceLayerToRead(int32 layer)
{
    gbForceLayerRead = true;
    gForcedLayer = layer;
}

// pToLoad is the DWARF's (a CStreamingInfo * with no location; Android's text declares it unused). Where the original
// used it is a guess read off the registers: the original keeps &ms_aInfoForModel[index] in ebp only for the status
// store, RemoveFromList's this and the ClearFlag store, and reads the rest through index * 20 in ebx, so pToLoad is set
// just before SetStatus and used for those three (SetStatus and one of the other two through it match too; reading
// IsFlagSet or GetNextModelOnCd through it, or setting it at the loop's top, doesn't). Without it cl swaps ebx and ebp, and the fill's reload of i then
// moves the breaks' block after the anim test (solo5's and free1's readings). The original stores loadSize before
// loadStart. PC's code has checks Android's doesn't (the TXD's IsTxdUsedByRequestedModels in the first loop, the model's TXD status,
// the aIndex stores), and ms_streamingBufferSize is signed, as in Android
void CStreaming::RequestModelStream(int32 ch)
{
    CStreamingInfo *pToLoad;
    uint32 startPosn;
    uint32 posn, size;
    int32 index;
    int32 totalSize = 0;
    int32 i;
    int32 cdPosn = CdStreamGetLastPosn();
    bool bIsLoadingPed = false;
    bool bIsLoadingLargeFile = false;
    // bOnHardDrive and bCopyToHardDrive are unused: libGTASA's DWARF (2589/2590, const 0)
    bool bOnHardDrive = false;
    bool bCopyToHardDrive = false;
    int32 aIndex[NUM_STREAMING_CHANNEL_MODELS];
    int32 numIndex = 0;

    index = GetNextFileOnCd(cdPosn, true);
    if (index == -1)
        return;

    while (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED |
                                              STRFLAG_FORCE_LOAD) &&
           (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL && !IsTxdUsedByRequestedModels(index - RESOURCE_ID_TXD) ||
            index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR &&
                !AreAnimsUsedByRequestedModels(index - RESOURCE_ID_IFP)))
    {
        RemoveModel(index);
        ms_aInfoForModel[index].GetCdPosnAndSize(startPosn, size);
        index = GetNextFileOnCd(startPosn + size, true);
        if (index == -1)
            return;
    }

    if (index == -1)
        return;

    ms_aInfoForModel[index].GetCdPosnAndSize(startPosn, size);

    // Fix (#5712): an entry bigger than the whole buffer (a modded image's) is refused: given up, with a message. PC
    // read it in anyway, past the buffer's end (heap overflows of 1.5 MB and more in smeas2's runs, then a crash).
    // LoadCdDirectory and FitStreamingBuffer size the buffer for every entry they see, so only a size they didn't
    // (RequestFile's, RequestSpecialModel's) can get here
    if (size > (uint32)ms_streamingBufferSize * 2)
    {
        char why[96];
        snprintf(why, sizeof(why), "it is bigger than the streaming buffer (%d sectors)", ms_streamingBufferSize * 2);
        GiveUpOnModel(index, why);
        return;
    }
    if (size > ms_streamingBufferSize)
    {
        if (ch == 1 || ms_channel[1].status != STATUS_IDLE)
            return;
        ms_bLoadingBigModel = true;
    }

    for (i = 0; i < NUM_STREAMING_CHANNEL_MODELS && index != -1; i++)
    {
        if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADREQUESTED)
            break;
#ifdef PLATFORM_3DS
        if (PortStreamPurgeShouldSkipRead(&gPurgeState, index, false))
            break;
#endif

        ms_aInfoForModel[index].GetCdPosnAndSize(posn, size);

        if (ms_numPriorityRequests != 0 && !ms_aInfoForModel[index].IsFlagSet(STRFLAG_PRIORITY_LOAD))
            break;

        if (index < RESOURCE_ID_TXD)
        {
            CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
            if (bIsLoadingPed && pModelInfo->GetModelType() == MI_TYPE_PED)
                break;
            if (bIsLoadingLargeFile && pModelInfo->GetModelType() == MI_TYPE_VEHICLE)
                break;

            int32 txd = pModelInfo->GetTexDictionary() + RESOURCE_ID_TXD;
            if (ms_aInfoForModel[txd].GetStatus() != STRINFO_LOADED &&
                ms_aInfoForModel[txd].GetStatus() != STRINFO_LOADING)
                break;

            int32 animIndex = pModelInfo->GetAnimFileIndex();
            if (animIndex != -1)
            {
                animIndex += RESOURCE_ID_IFP;
                if (ms_aInfoForModel[animIndex].GetStatus() != STRINFO_LOADED &&
                    ms_aInfoForModel[animIndex].GetStatus() != STRINFO_LOADING)
                    break;
            }
        }
        else if (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
        {
            if (CCutsceneMgr::IsCutsceneProcessing() || ms_aInfoForModel[MODEL_MALE01].GetStatus() != STRINFO_LOADED)
                break;
        }
        else if (bIsLoadingLargeFile && size > STREAMING_LARGE_FILE_SECTORS)
            break;

        ms_channel[ch].currentLoading[i] = index;
        ms_channel[ch].bufferOffset[i] = totalSize;

        totalSize += size;

        if (totalSize > ms_streamingBufferSize && i > 0)
        {
            totalSize -= size;
            break;
        }

        aIndex[numIndex++] = index;
#ifdef PLATFORM_3DS
        if (index < RESOURCE_ID_TXD)
            gDictionaryStateOf[index] = (uint8)((gDictionaryStateOf[index] & 15) |
                (DictionaryStateOf(CModelInfo::GetModelInfo(index)->GetTexDictionary() + RESOURCE_ID_TXD, ch) << 4));
#endif

        if (index < RESOURCE_ID_TXD)
        {
            if (CModelInfo::GetModelInfo(index)->GetModelType() == MI_TYPE_PED)
                bIsLoadingPed = true;
            if (CModelInfo::GetModelInfo(index)->GetModelType() == MI_TYPE_VEHICLE)
                bIsLoadingLargeFile = true;
        }
        else
        {
            if (size > STREAMING_LARGE_FILE_SECTORS)
                bIsLoadingLargeFile = true;
        }

        pToLoad = &ms_aInfoForModel[index];
        pToLoad->SetStatus(STRINFO_LOADING);
        pToLoad->RemoveFromList();
        ms_numModelsRequested--;
        if (ms_aInfoForModel[index].IsFlagSet(STRFLAG_PRIORITY_LOAD))
        {
            pToLoad->ClearFlag(STRFLAG_PRIORITY_LOAD);
            ms_numPriorityRequests--;
        }

        index = ms_aInfoForModel[index].GetNextModelOnCd();
    }

    for (; i < NUM_STREAMING_CHANNEL_MODELS; i++)
        ms_channel[ch].currentLoading[i] = -1;

    CdStreamRead(ch, ms_pStreamingBuffer[ch], startPosn, totalSize);
#ifdef PLATFORM_3DS
    gReadSerialOf[ch] = ++gReadSerial;
#endif

    ms_channel[ch].status = STATUS_LOADING;
    ms_channel[ch].loadTime = 0;
    ms_channel[ch].loadSize = totalSize;
    ms_channel[ch].loadStart = startPosn;
    ms_channel[ch].attempts = 0;

    if (gbForceLayerRead)
        gbForceLayerRead = false;
}

#ifdef PLATFORM_3DS
int32 CStreaming::ChannelOf(int32 index)
{
    for (int32 ch = 0; ch < NUM_STREAMING_CHANNELS; ch++)
        for (int32 i = 0; i < NUM_STREAMING_CHANNEL_MODELS; i++)
            if (ms_channel[ch].currentLoading[i] == index)
                return ch;
    return -1;
}

bool CStreaming::ChannelLoading(int32 ch)
{
    return ms_channel[ch].status == STATUS_LOADING;
}

// Resume incremental TXD loading; return false while textures remain, true when finished or failed.
bool CStreaming::ContinueTxdParts(int32 ch, int32 slot)
{
    int32 index = gPartsIndex;
    int32 txd = index - RESOURCE_ID_TXD;
    if (ms_aInfoForModel[index].GetStatus() != STRINFO_LOADING_LARGEFILE)
    {
        // Removed meanwhile, with its textures
        gPartsIndex = -1;
        CTxdStore::RemoveRefWithoutDelete(txd);
        ms_channel[ch].currentLoading[slot] = -1;
        return true;
    }

    char *pBuffer = &ms_pStreamingBuffer[ch][ms_channel[ch].bufferOffset[slot] * CDSTREAM_SECTOR_SIZE];
    uint32 bytes = ms_aInfoForModel[index].GetCdSize() * CDSTREAM_SECTOR_SIZE;
    RwMemory memInfo;
    memInfo.start = (RwUInt8 *)pBuffer;
    memInfo.length = bytes;
    PortStreamConvertBegin();
    PortTxdBufferScope txdScope(pBuffer, ms_aInfoForModel[index].GetCdPosn());
    RwStream *pStream = _rwStreamInitialize(&gStreamingStream, FALSE, rwSTREAMMEMORY, rwSTREAMREAD, &memInfo);
    int32 done = CTxdStore::ContinueLoadTxdParts(txd, pStream, gConvertDeadlineUs);
    RwStreamClose(pStream, &memInfo);
    gConvertCount++;
    if (done == 0)
    {
        PortStreamConvertEnd(index, PORT_STREAM_TXD, 0, 0, gRequestHintOf[index]);
        return false;
    }

    gPartsIndex = -1;
    CTxdStore::RemoveRefWithoutDelete(txd);
    if (done > 0)
    {
        if (!FinishLoadingLargeFile(pBuffer, index))
            ReportConvertFailed(index, ch);
    }
    else
    {
        RemoveModel(index);
        if (RequestAgainAfterFailure(index))
            RequestModel(index, ms_aInfoForModel[index].GetFlags());
        gConvertPath = CONVERT_PATH_LOAD_PARTS;
        ReportConvertFailed(index, ch);
    }
    PortStreamConvertEnd(index, PORT_STREAM_TXD, done > 0 ? bytes : 0, TakeRequestAge(index), gRequestHintOf[index]);
    ms_channel[ch].currentLoading[slot] = -1;
    return true;
}

// Process streaming conversions within a per-frame time budget while keeping normal CD reads:
// - Resume any partially converted channel first, then use remaining time for the second.
void CStreaming::LoadRequestedModelsBounded(int32 &currentChannel)
{
    uint32 start = PortStreamUs();
    uint32 framePeriodUs = 33333u;
    if (gPrevStreamFrameUs == 0u)
    {
        gRestUs = 0u;
        gConvertEndUs = 0u;
    }
    else
    {
        uint32 deltaUs = start - gPrevStreamFrameUs;
        if (deltaUs < 16000u)
            deltaUs = 16000u;
        else if (deltaUs > 100000u)
            deltaUs = 100000u;
        framePeriodUs = deltaUs;
    }
    gPrevStreamFrameUs = start ? start : 1u;
    // Compute conversion budget from time remaining until the pacing deadline minus smoothed trailing work.
    uint32 paceUs = PortStreamPaceUs();
    if (gConvertEndUs != 0u && (int32)(paceUs - gConvertEndUs) > 0 && (uint32)(paceUs - gConvertEndUs) < 200000u)
        gRestUs = PortStreamSmoothRestUs(gRestUs, paceUs - gConvertEndUs);
    uint32 deadlineUs = PortStreamSlotDeadlineUs();
    int32 leftUs = deadlineUs ? (int32)(deadlineUs - start) : 0;
    uint32 effectiveMinUs = PortStreamEffectiveMinBudgetUs(framePeriodUs, ms_numModelsRequested, STREAM_BUDGET_MIN_US,
                                                           STREAM_BUDGET_MAX_US);
    uint32 budgetUs = PortStreamBudgetUs(leftUs, gRestUs, framePeriodUs, ms_numModelsRequested,
                                         STREAM_BUDGET_MARGIN_US, STREAM_BUDGET_MIN_US, STREAM_BUDGET_MAX_US);
    PortStreamBudget(budgetUs, budgetUs == effectiveMinUs);
    gConvertDeadlineUs = (start + budgetUs) | 1;
    gConvertCount = 0;
    // A channel reset leaves no parts to finish
    if (gPartsIndex != -1 && (ms_channel[gPartsChannel].currentLoading[gPartsSlot] != gPartsIndex ||
                              ms_aInfoForModel[gPartsIndex].GetStatus() != STRINFO_LOADING_LARGEFILE))
    {
        if (ms_aInfoForModel[gPartsIndex].GetStatus() == STRINFO_LOADING_LARGEFILE)
            RemoveModel(gPartsIndex);
        CTxdStore::RemoveRefWithoutDelete(gPartsIndex - RESOURCE_ID_TXD);
        gPartsIndex = -1;
        PruneDeferredRequests(ms_pStartRequestedList, ms_pEndRequestedList);
    }

    int32 ch = currentChannel;
    if (ms_bLoadingBigModel)
    {
        // Channel zero holds the combined two-channel buffer during a big-model load.
        ch = 0;
    }
    // Convert the older channel read first so parent dictionaries finish before dependent models.
    else if (PortStreamReadOrder() && ms_channel[ch].status == STATUS_LOADING &&
             ms_channel[1 - ch].status == STATUS_LOADING && (int32)(gReadSerialOf[1 - ch] - gReadSerialOf[ch]) < 0)
        ch = 1 - ch;
    gFirstConverted = ms_channel[ch].status != STATUS_IDLE ? ch : 1 - ch;
    int32 resume = -1;
    bool chFinished = (ms_channel[ch].status == STATUS_IDLE);
    if (ms_channel[ch].status != STATUS_IDLE)
    {
        if (ProcessLoadingChannel(ch))
        {
            if (ms_channel[ch].status == STATUS_LOADING)
                resume = ch;
            else if (ms_channel[ch].status == STATUS_IDLE)
            {
                chFinished = true;
                // Refill the idle channel immediately so Core 1 reads while Core 0 continues converting.
                if (!PortRepeatable() && !ms_bLoadingBigModel)
                {
                    PortHintReadScope hintRead;
                    RequestModelStream(ch);
                }
            }
        }
    }
    else if (!PortRepeatable() && !ms_bLoadingBigModel && ms_channel[1 - ch].status == STATUS_LOADING)
    {
        // Kick an idle channel read before converting its peer so Core 1 overlaps work.
        PortHintReadScope hintRead;
        RequestModelStream(ch);
    }
    if (!ms_bLoadingBigModel && resume == -1 && chFinished && ms_channel[1 - ch].status == STATUS_LOADING &&
        ConvertTimeLeft())
    {
        if (ProcessLoadingChannel(1 - ch))
        {
            if (ms_channel[1 - ch].status == STATUS_LOADING)
            {
                resume = 1 - ch;
            }
            else if (ms_channel[1 - ch].status == STATUS_IDLE && !PortRepeatable() && !ms_bLoadingBigModel)
            {
                PortHintReadScope hintRead;
                RequestModelStream(1 - ch);
            }
        }
    }
    // Advance queued texture refills before a second pass so continuous streaming never starves them.
    if (ConvertTimeLeft())
    {
        size_t refillPoolBytes = PortTexCacheRefillPoolTarget();
        if (refillPoolBytes)
        {
            size_t beforePool = PortMemoryTexturePoolFree();
            int evicts = 0;
            PortStreamEvictBegin();
            while (PortMemoryTexturePoolFree() < refillPoolBytes + GTASA_3DS_TEXTURE_POOL_RESERVE &&
                   evicts < 16 && ConvertTimeLeft())
            {
                if (!RemoveLeastUsedModel(STRFLAG_LOADSCENE))
                {
                    PortTexCacheNoteEvictStall();
                    break;
                }
                evicts++;
            }
            if (evicts == 16 && PortMemoryTexturePoolFree() <= beforePool)
                PortTexCacheNoteEvictStall();
            PortStreamEvictEnd();
        }
    }
    PortTexCacheRefillStep(gConvertDeadlineUs);
    // Perform at most one non-blocking second pass if a fast refilled read already completed.
    if (!PortRepeatable() && !ms_bLoadingBigModel && ConvertTimeLeft())
    {
        int32 secondCh = -1;
        bool chReady = (ch != resume && ms_channel[ch].status == STATUS_LOADING && PortCdStreamIsReady(ch));
        bool otherReady =
            (1 - ch != resume && ms_channel[1 - ch].status == STATUS_LOADING && PortCdStreamIsReady(1 - ch));
        if (chReady && otherReady)
            secondCh =
                (PortStreamReadOrder() && (int32)(gReadSerialOf[1 - ch] - gReadSerialOf[ch]) < 0) ? 1 - ch : ch;
        else if (chReady)
            secondCh = ch;
        else if (otherReady)
            secondCh = 1 - ch;
        if (secondCh != -1)
        {
            gFirstConverted = secondCh;
            if (ProcessLoadingChannel(secondCh))
            {
                if (ms_channel[secondCh].status == STATUS_LOADING)
                {
                    if (resume == -1)
                        resume = secondCh;
                }
                else if (ms_channel[secondCh].status == STATUS_IDLE && !ms_bLoadingBigModel)
                {
                    PortHintReadScope hintRead;
                    RequestModelStream(secondCh);
                }
            }
        }
    }
    gConvertDeadlineUs = 0;
    gFirstConverted = -1;
    uint32 endUs = PortStreamUs();
    gConvertEndUs = endUs ? endUs : 1u;

    {
        PortHintReadScope hintRead;
        if (!ms_bLoadingBigModel)
        {
            if (ms_channel[1 - ch].status == STATUS_IDLE)
                RequestModelStream(1 - ch);
            if (ms_channel[ch].status == STATUS_IDLE && !ms_bLoadingBigModel)
                RequestModelStream(ch);
        }
    }

    if (resume != -1)
        currentChannel = resume;
    else if (ms_channel[ch].status != STATUS_LOADING_LARGEFILE)
        currentChannel = 1 - ch;
}
#endif

// The streaming memory budget (#5708): sa.ini's [Game] StreamingMemoryMB, the megabytes of IMG data (counted as
// ms_memoryUsed counts it: each file's sectors) streaming may keep loaded before RemoveLeastUsedModel lets models go.
// PC's was 50 MB (STREAMING_DEFAULT_MEMORY). It was full about 20 s into a drive or a low flight and stayed full, with
// 650 to 3000 models let go a minute, and above 60 fps 15% of a flight's loads were of models let go less than 5 s
// before, still in view (smeas1's measurements on #5708). A 15 km flight over the three cities used 310 MB of a
// 512 MB budget, and the i386 port's address space peaked at 926 MB; the x86 Windows exe's D3D9 managed pool keeps a
// second copy of each texture (about 490 MB of VRAM there), which still leaves most of its 4 GB (large-address-aware).
// So the default is STREAMING_MEMORY_DEFAULT everywhere, the 32-bit builds take at most STREAMING_MEMORY_MOST_32 and
// the 64-bit ones STREAMING_MEMORY_MOST_64 (ms_memoryUsed is an int32, so not much more). 50, PC's, is the least.
// UserSettings.cpp's NamedKeys has the same numbers
#define STREAMING_MEMORY_DEFAULT 512
#define STREAMING_MEMORY_MOST_64 1024
#define STREAMING_MEMORY_MOST_32 512
#define STREAMING_MEMORY_MOST (sizeof(void *) == 8 ? STREAMING_MEMORY_MOST_64 : STREAMING_MEMORY_MOST_32)

// The streaming buffer (#5712). PC sized it at start-up from the registered images' largest entry, rounded up to an
// even number of sectors, half for each channel; a file bigger than half is read alone on channel 0 into the whole
// buffer (ms_bLoadingBigModel). With 1.0's data that's vgwsthiway1.txd's 1263 sectors: 1264, 2.59 MB. Now:
// - sa.ini's [Game] StreamingBufferKB is the least size, so it can be made bigger but never too small for an entry;
//   0 (the default) is PC's size. The most it takes is STREAMING_BUFFER_MOST_KB (64 MB), which is little even in a
//   32-bit build's address space. A bigger buffer lets a channel's batch hold more files (still at most
//   NUM_STREAMING_CHANNEL_MODELS) and sends fewer files the big-file way;
// - every image's largest entry counts, with its realSize (LoadCdDirectory, FitStreamingBuffer), and RequestModelStream
//   refuses an entry that is still too big (a modded image), where PC overflowed the buffer.
// UserSettings.cpp's NamedKeys has the same numbers
#define STREAMING_BUFFER_MOST_KB 65536

uint32 CStreaming::LargestEntryInImage(const char *pImageName)
{
    uint32 largest = 0;
    s_native fid = CFileMgr::OpenFile(pImageName, "rb");

    if (fid > 0)
    {
        char tag[4];
        int32 numEntries = 0;
        CDirectory::DirectoryInfo info;

        CFileMgr::Read(fid, tag, 4);
        CFileMgr::Read(fid, (char *)&numEntries, sizeof(numEntries));
        while (numEntries-- > 0 && CFileMgr::Read(fid, (char *)&info, sizeof(info)) == sizeof(info))
        {
            uint32 size = info.realSize != 0 ? info.realSize : info.size;
            if (size > largest)
                largest = size;
        }
        CFileMgr::CloseFile(fid);
    }
    return largest;
}

void CStreaming::AllocateStreamingBuffer(int32 sectors)
{
    char value[16];
    int32 kilobytes = UserSettingsGetNamed("StreamingBufferKB", value, sizeof(value)) ? atoi(value) : 0;

    if (kilobytes < 0)
        kilobytes = 0;
    if (kilobytes > STREAMING_BUFFER_MOST_KB)
        kilobytes = STREAMING_BUFFER_MOST_KB;
    if (sectors < kilobytes * 1024 / CDSTREAM_SECTOR_SIZE)
        sectors = kilobytes * 1024 / CDSTREAM_SECTOR_SIZE;
    if (sectors & 1)
        sectors++;
#ifdef PLATFORM_3DS
    sectors = (int32)PortMemoryCapStreamingBuffer((unsigned int)sectors);
    if (sectors & 1)
        sectors--;
#endif

    ms_pStreamingBuffer[0] = (char *)CMemoryMgr::MallocAlign(sectors * CDSTREAM_SECTOR_SIZE, CDSTREAM_SECTOR_SIZE, 0);
#ifdef PLATFORM_3DS
    if (!ms_pStreamingBuffer[0])
    {
        ms_pStreamingBuffer[1] = NULL;
        ms_streamingBufferSize = 0;
        return;
    }
#endif
    ms_streamingBufferSize = sectors / 2;
    ms_pStreamingBuffer[1] = ms_pStreamingBuffer[0] + ms_streamingBufferSize * CDSTREAM_SECTOR_SIZE;
#ifdef PLATFORM_3DS
    PortMemoryStreamingBufferAlloc(2 * ms_streamingBufferSize * CDSTREAM_SECTOR_SIZE);
#endif
}

// An image added after the buffer was made (AddImageToList): a bigger one if its largest entry doesn't fit. The
// channels are finished first, as their reads are in the buffer
void CStreaming::FitStreamingBuffer(const char *pImageName)
{
    int32 largest;

    if (ms_pStreamingBuffer[0] == NULL)
        return;  // before Init2: LoadCdDirectory counts it
#ifdef PLATFORM_3DS
    if (IsOptional3dsCacheImage(pImageName))
        return;
#endif
    largest = LargestEntryInImage(pImageName);
#ifdef PLATFORM_3DS
    if (largest > (int32)GTASA_3DS_STREAMING_BUFFER_SECTORS)
        largest = (int32)GTASA_3DS_STREAMING_BUFFER_SECTORS;
#endif
    if (largest <= ms_streamingBufferSize * 2)
        return;

    FlushChannels();
#ifdef PLATFORM_3DS
    PortMemoryStreamingBufferFree(2 * ms_streamingBufferSize * CDSTREAM_SECTOR_SIZE);
#endif
    CMemoryMgr::FreeAlign(ms_pStreamingBuffer[0]);
#ifdef PLATFORM_3DS
    ms_pStreamingBuffer[0] = ms_pStreamingBuffer[1] = NULL;
    ms_streamingBufferSize = 0;
#endif
    AllocateStreamingBuffer(largest);
}

void CStreaming::ChooseMemoryBudget()
{
#ifdef PLATFORM_3DS
    // Enforce the console's grant-scaled streaming budget instead of desktop ini defaults.
    ms_memoryAvailable = STREAMING_DEFAULT_MEMORY;
    if (desiredNumVehiclesLoaded < STREAMING_DEFAULT_VEHICLES_LOADED)
        desiredNumVehiclesLoaded = STREAMING_DEFAULT_VEHICLES_LOADED;
#else
    // UserSettingsGetNamed checks the value against NamedKeys' range and says on stderr when it can't take one
    char value[16];
    uint32 megabytes = UserSettingsGetNamed("StreamingMemoryMB", value, sizeof(value)) ? atoi(value)
                                                                                         : STREAMING_MEMORY_DEFAULT;
    if (megabytes < STREAMING_DEFAULT_MEMORY / (1024 * 1024))
        megabytes = STREAMING_DEFAULT_MEMORY / (1024 * 1024);
    if (megabytes > STREAMING_MEMORY_MOST)
        megabytes = STREAMING_MEMORY_MOST;

    // stream.ini's memory and vehicles lines (ReadIniFile, which runs first) now count where they ask for more: PC's
    // Init2 overwrote them, so they never took effect, and 1.0's own (13500 KB and 12) are below PC's values. So the
    // shipped file changes nothing, and a modded one can raise the budget, up to the most this build takes
    uint32 memory = megabytes * 1024 * 1024;
    uint32 most = STREAMING_MEMORY_MOST * 1024 * 1024;
    if (ms_memoryAvailable > memory)
        memory = ms_memoryAvailable < most ? ms_memoryAvailable : most;
    ms_memoryAvailable = memory;
    if (desiredNumVehiclesLoaded < STREAMING_DEFAULT_VEHICLES_LOADED)
        desiredNumVehiclesLoaded = STREAMING_DEFAULT_VEHICLES_LOADED;
#endif
}

// The streaming time budget (#5706): sa.ini's [Game] StreamingBudgetMs, the milliseconds a frame's
// LoadRequestedModels may go on loading for, 0 to 50; none or one it can't read is 3. 0 is PC's own streaming: one
// channel's batch a frame. Read once
static int32 ChosenStreamingBudget = -1;

static int32 GetStreamingBudget()
{
    if (ChosenStreamingBudget < 0)
    {
        // UserSettingsGetNamed checks the value (0 to 50: UserSettings.cpp's NamedKeys, whose default the menu's
        // save writes when the key isn't there) and says on stderr when it can't take one
        char value[16];
        ChosenStreamingBudget = UserSettingsGetNamed("StreamingBudgetMs", value, sizeof(value)) ? atoi(value) : 3;
    }
    return ChosenStreamingBudget;
}

// A fix of PC's own frame-rate dependence (#5706, #5705): PC handled one channel a frame, the two in turn. Each frame
// processed the current channel if its read was done, asked for the next batch on each idle channel, then switched
// channels. So a frame took at most one batch (1 to 1.4 models on average), and a finished read waited two frames
// before it was used: streaming ran at the frame rate. At 30 fps a low plane flight's on-screen models waited 466 ms
// (median) for their model and about 13 visible entities a frame were drawn blank, against 15 ms and 1.5 at 144 fps
// (smeas1's measurements on #5706). Now the frame goes on, in passes, while the time budget (sa.ini's StreamingBudgetMs)
// lasts: each pass processes each channel whose read is done (ProcessLoadingChannel only takes a finished read:
// CdStreamGetStatus) and asks for a batch on each idle channel. After a pass that did nothing, while budget remains,
// it waits for the read in flight (CdStreamWait, never past the budget's end) and goes on with it: a read from the OS's
// cache or an SSD ends well inside a millisecond, but seldom before the pass that started it is over, so without the
// wait a frame took only 1 or 2 batches (sbud2's measurements on #5706). It stops once the budget is spent, checked
// after each pass and bounding each wait, or when there's no read to wait for; after a wait that ran out of budget,
// the next frames don't wait for a while (below). The first pass is always made, and it does at least PC's frame's
// work. The large files keep PC's way: while ms_bLoadingBigModel only channel 0 runs, one file at a time, its two
// stages (STATUS_LOADING_LARGEFILE) one ProcessLoadingChannel each, and currentChannel stays on a channel in its second
// stage, as PC's did. The request order (GetNextFileOnCd's disk order),
// LoadAllRequestedModels and the audio's channel are as they were. A budget of 0 is PC's code as it was
void CStreaming::LoadRequestedModels()
{
    static int32 currentChannel;

#ifdef PLATFORM_3DS
    // Use time-budgeted streaming on 3DS unless legacy mode is active.
    if (!PortStreamLegacy())
    {
        LoadRequestedModelsBounded(currentChannel);
        return;
    }
    gPerFrameRead = true;
#endif
    int32 budget = GetStreamingBudget();

    if (budget == 0)
    {
        if (ms_bLoadingBigModel)
            currentChannel = 0;

        if (ms_channel[currentChannel].status != STATUS_IDLE)
            ProcessLoadingChannel(currentChannel);

        if (!ms_bLoadingBigModel)
        {
            if (ms_channel[1 - currentChannel].status == STATUS_IDLE)
                RequestModelStream(1 - currentChannel);
            if (ms_channel[currentChannel].status == STATUS_IDLE && !ms_bLoadingBigModel)
                RequestModelStream(currentChannel);
        }

        if (ms_channel[currentChannel].status != STATUS_LOADING_LARGEFILE)
            currentChannel = 1 - currentChannel;
#ifdef PLATFORM_3DS
        gPerFrameRead = false;
#endif
        return;
    }

    // After a wait that ran out of budget (a disk slower than the budget: an 8 ms read on a hard disk), the next calls
    // don't wait, 1, then 3, 7, 15 and at most 31 of them in a row, so a slow disk doesn't spend the budget idle every
    // frame for nothing; the first wait that ends in time starts over
    static int32 waitBackoff, waitBackoffLength;
    bool mayWait = waitBackoff == 0;
    if (waitBackoff > 0)
        waitBackoff--;

    uint32 start = CTimer::GetCurrentTimeInCycles();
    uint32 cyclesPerMs = CTimer::GetCyclesPerMillisecond();
    uint32 budgetCycles = (uint32)budget * cyclesPerMs;
    bool progressed;

    for (;;)
    {
        progressed = false;

        if (ms_bLoadingBigModel)
            currentChannel = 0;

        // the finished reads, the current channel's first (only channel 0's while a big model loads)
        for (int32 i = 0; i < 2; i++)
        {
            int32 ch = i == 0 ? currentChannel : 1 - currentChannel;
            if (ms_bLoadingBigModel && ch != 0)
                continue;
            if (ms_channel[ch].status != STATUS_IDLE && ProcessLoadingChannel(ch))
                progressed = true;
        }

        // the next batches, in PC's order. A batch counts as work only if it took a request (a read of nothing,
        // which RequestModelStream can start when its first model can't go, doesn't keep the loop going)
        if (!ms_bLoadingBigModel)
        {
            int32 requested = ms_numModelsRequested;
            if (ms_channel[1 - currentChannel].status == STATUS_IDLE)
                RequestModelStream(1 - currentChannel);
            if (ms_channel[currentChannel].status == STATUS_IDLE && !ms_bLoadingBigModel)
                RequestModelStream(currentChannel);
            if (ms_numModelsRequested != requested)
                progressed = true;
        }

        if (ms_channel[currentChannel].status != STATUS_LOADING_LARGEFILE)
            currentChannel = 1 - currentChannel;

        uint32 spent = CTimer::GetCurrentTimeInCycles() - start;
        if (spent >= budgetCycles)
            break;
        if (progressed)
            continue;

        // Nothing finished and nothing to start: wait for a read in flight, the current channel's (after the switch
        // above, the one asked for first, which the stream thread reads first), else the other's; channel 0's only
        // while a big model loads. Not past the budget: a read that takes longer (a cold or slow disk) is left to a
        // later pass or frame
        int32 waitChannel = -1;
        if (ms_channel[currentChannel].status != STATUS_IDLE && (!ms_bLoadingBigModel || currentChannel == 0))
            waitChannel = currentChannel;
        else if (ms_channel[1 - currentChannel].status != STATUS_IDLE && (!ms_bLoadingBigModel || currentChannel == 1))
            waitChannel = 1 - currentChannel;
        if (waitChannel < 0 || !mayWait)
            break;
        uint32 microseconds = (uint32)((uint64)(budgetCycles - spent) * 1000 / cyclesPerMs);
        if (microseconds == 0)
            break;
        if (!CdStreamWait(waitChannel, microseconds))
        {
            waitBackoffLength = waitBackoffLength * 2 + 1 > 31 ? 31 : waitBackoffLength * 2 + 1;
            waitBackoff = waitBackoffLength;
            break;
        }
        waitBackoffLength = 0;
    }
#ifdef PLATFORM_3DS
    gPerFrameRead = false;
#endif
}

// Android's sorted, numberOfEntries, hasSortError, CompareRequest and SortRequests (a qsort of a request list by CD
// position, which nothing in libGTASA calls) aren't here: the PC binary has no such function, and this file's .bss
// (8e48a0-965524) is the definitions above with only alignment between them, so the three globals have no room

void CStreaming::LoadAllRequestedModels(bool bPriorityRequestsOnly)
{
    static bool bInsideLoadAll;
    int32 ch = 0;
    int32 numRequests;

    if (bInsideLoadAll)
        return;

    bInsideLoadAll = true;
#ifdef PLATFORM_3DS
    uint32 syncStart = PortStreamMs();
    int32 syncRequests = ms_numModelsRequested;
#endif

    FlushChannels();

    numRequests = MAX(10, 2 * ms_numModelsRequested);

    while ((ms_pEndRequestedList->GetPrev() != ms_pStartRequestedList || ms_channel[0].status != STATUS_IDLE ||
            ms_channel[1].status != STATUS_IDLE) &&
           numRequests > 0)
    {
        if (ms_bLoadingBigModel)
            ch = 0;

        if (ms_channel[ch].status != STATUS_IDLE)
        {
            CdStreamSync(ch);
            ms_channel[ch].loadTime = 100;
        }

        if (ms_channel[ch].status == STATUS_LOADING)
        {
            ProcessLoadingChannel(ch);
            if (ms_channel[ch].status == STATUS_LOADING_LARGEFILE)
                ProcessLoadingChannel(ch);
        }

        if (bPriorityRequestsOnly && ms_numPriorityRequests == 0)
            break;

        if (!ms_bLoadingBigModel)
        {
            if (ms_channel[1 - ch].status == STATUS_IDLE)
                RequestModelStream(1 - ch);
            if (ms_channel[ch].status == STATUS_IDLE && !ms_bLoadingBigModel)
                RequestModelStream(ch);
        }

        if (ms_channel[0].status == STATUS_IDLE && ms_channel[1].status == STATUS_IDLE)
            break;

        ch = 1 - ch;
        numRequests--;
    }

    FlushChannels();
    bInsideLoadAll = false;
#ifdef PLATFORM_3DS
    PortStreamSyncLoad(PortStreamMs() - syncStart, (unsigned int)syncRequests, __builtin_return_address(0));
#endif

}

void CStreaming::SetLoadVehiclesInLoadScene(bool bLoad)
{
    bLoadVehiclesWhenLoadingScene = bLoad;
}

void CStreaming::RequestFilesInChannel(int32 ch)
{
    for (int32 i = 0; i < NUM_STREAMING_CHANNEL_MODELS; i++)
    {
        int32 index = ms_channel[ch].currentLoading[i];
        if (index != -1)
        {
            int32 flags = ms_aInfoForModel[index].GetFlags();
            RemoveModel(index);
            RequestModel(index, flags);
        }
    }
}

void CStreaming::FlushChannels()
{
    if (ms_channel[1].status == STATUS_LOADING_LARGEFILE)
        ProcessLoadingChannel(1);

    if (ms_channel[0].status == STATUS_LOADING)
    {
        CdStreamSync(0);
        ms_channel[0].loadTime = 100;
        ProcessLoadingChannel(0);
    }
    if (ms_channel[0].status == STATUS_LOADING_LARGEFILE)
        ProcessLoadingChannel(0);

    if (ms_channel[1].status == STATUS_LOADING)
    {
        CdStreamSync(1);
        ms_channel[1].loadTime = 100;
        ProcessLoadingChannel(1);
    }
    if (ms_channel[1].status == STATUS_LOADING_LARGEFILE)
        ProcessLoadingChannel(1);

}

void CStreaming::FlushRequestList()
{
    CStreamingInfo *pRequest;
    CStreamingInfo *pNextRequest;

    pRequest = ms_pStartRequestedList->GetNext();
    while (pRequest != ms_pEndRequestedList)
    {
        pNextRequest = pRequest->GetNext();
        RemoveModel((int32)(pRequest - ms_aInfoForModel));
        pRequest = pNextRequest;
    }
    FlushChannels();
#ifdef PLATFORM_3DS
    PortStreamPurgeReset(&gPurgeState);
#endif
}

void CStreaming::LoadScene(const CVector &posn)
{
    eLevelName level = CTheZones::GetLevelFromPosition(&posn);
    CVector playerCoors(0.0f, 0.0f, 0.0f);
#ifdef PLATFORM_3DS
    uint32 sceneStart = PortStreamMs();
#endif

    bLoadingScene = true;

    if (CWorld::Players[0].pPed)
        playerCoors = FindPlayerCoors();

    CStreamingInfo *pToDelete, *pPrev;
    int32 index;

    pToDelete = ms_pEndRequestedList->GetPrev();
    while (pToDelete != ms_pStartRequestedList)
    {
        index = (int32)(pToDelete - ms_aInfoForModel);
        pPrev = pToDelete->GetPrev();
        if (!pToDelete->IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED | STRFLAG_FORCE_LOAD |
                                  STRFLAG_PRIORITY_LOAD | STRFLAG_LOADSCENE))
            RemoveModel(index);
        pToDelete = pPrev;
    }

    CRenderer::SetIsLoadingPriority(false);
    DeleteAllRwObjects();
    RequestBigBuildings(posn);
    CIplStore::LoadIpls(posn, true);
    LoadAllRequestedModels(false);
    AddModelsToRequestList(posn, STRFLAG_LOADSCENE);
    CRadar::StreamRadarSections(posn);
    ThePaths.LoadSceneForPathNodes(posn);

    if (CGame::currArea == AREA_MAIN_MAP)
    {
        if (bLoadVehiclesWhenLoadingScene &&
            CTheZones::GetZoneInfo(&posn, NULL) != CTheZones::GetZoneInfo(&playerCoors, NULL))
        {
            for (int32 i = 0; i < 5; i++)
                LoadZoneVehicle(posn);
        }
        StreamCopModels(level);
    }

    LoadAllRequestedModels(false);
    InstanceLoadedModels(posn);
    ClearFlagForAll(STRFLAG_LOADSCENE);
    bLoadingScene = false;

    if (CWorld::Players[0].pPed)
        CPopulation::ManageAllPopulation();
#ifdef PLATFORM_3DS
    PortStreamLoadScene(PortStreamMs() - sceneStart, __builtin_return_address(0));
    PortMemoryStackCheck();
#endif
}

// Equivalent: only the padding differs, as the original has a jmp over three nops, which no source gives. It stays out of
// #ifdef NONMATCHING, as LoadScene inlines it
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::ClearFlagForAll(uint32 flag)
{
    for (int32 i = 0; i < NUM_RESOURCE_IDS; i++)
        ms_aInfoForModel[i].ClearFlag(flag);
}

void CStreaming::LoadSceneCollision(const CVector &posn)
{
    CColStore::LoadCollision(posn, true);
    CIplStore::LoadIpls(posn, true);
    LoadAllRequestedModels(false);
}

void CStreaming::DeleteFarAwayRwObjects(const CVector &posn)
{
}

void CStreaming::DeleteAllRwObjects()
{
    CVector cameraPosn;
    int32 posnSectorX, posnSectorY;
    int32 nLeft, nBottom, nRight, nTop;
    int32 i;

    cameraPosn = TheCamera.GetPosition();
    // the camera's sector, written out: WORLD_TO_SECTOR's brackets (World.h) change 5 bytes of this function's code
    posnSectorX = floor(cameraPosn.x / 50.0f + 60.0f);
    posnSectorY = floor(cameraPosn.y / 50.0f + 60.0f);

    for (i = 0; i < NUM_SECTORS_X; i++)
    {
        for (int32 j = 0; j < NUM_SECTORS_Y; j++)
        {
            DeleteRwObjectsInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList());
            DeleteRwObjectsInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList());
            DeleteRwObjectsInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList());
        }
    }
}

void CStreaming::DeleteRwObjectsAfterDeath(const CVector &posn)
{
    CVector cameraPosn;
    int32 posnSectorX, posnSectorY;
    int32 nLeft, nBottom, nRight, nTop;
    int32 i;

    posnSectorX = SECTOR_FROM_COORD(posn.x);
    posnSectorY = SECTOR_FROM_COORD(posn.y);

    for (i = 0; i < NUM_SECTORS_X; i++)
    {
        for (int32 j = 0; j < NUM_SECTORS_Y; j++)
        {
            if (CMaths::Abs(posnSectorX - i) <= 3.0f || CMaths::Abs(posnSectorY - j) <= 3.0f)
                continue;

            DeleteRwObjectsInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList());
            DeleteRwObjectsInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList());
            DeleteRwObjectsInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList());
        }
    }
}

void CStreaming::DeleteRwObjectsInSectorList(CPtrList &list, Int32 x, Int32 y)
{
    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (x < 0 || pEntity->LivesInThisNonOverlapSector(x, y))
        {
            if (pEntity->m_nFlags.bImBeingRendered || pEntity->m_nFlags.bStreamingDontDelete)
                continue;

            pEntity->DeleteRwObject();
        }
    }
}

void CStreaming::RemoveBigBuildings()
{
    CBuildingPool &pool = CPools::GetBuildingPool();
    CEntity *pEntity;
    int32 i;

    for (i = pool.GetSize(); i--;)
    {
        pEntity = pool.GetSlot(i);
        if (pEntity && pEntity->m_nFlags.bIsBIGBuilding)
        {
            CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
            if (!pEntity->m_nFlags.bImBeingRendered)
            {
                pEntity->DeleteRwObject();
                if (pModelInfo->GetNumRefs() == 0)
                    RemoveModel(pEntity->GetModelIndex());
            }
        }
    }
}

void CStreaming::RequestBigBuildings(const CVector &posn)
{
    int32 i;

    CBuildingPool &pool = CPools::GetBuildingPool();
    CEntity *pEntity;
    i = pool.GetSize();
    float farPlane = RwCameraGetFarClipPlane(TheCamera.m_pRwCamera);

    while (i--)
    {
        pEntity = pool.GetSlot(i);
        if (pEntity && pEntity->m_nFlags.bIsBIGBuilding)
        {
            if (CRenderer::ShouldModelBeStreamed(pEntity, posn, farPlane))
                RequestModel(pEntity->GetModelIndex(), 0);
        }
    }
}

void CStreaming::RemoveBuildingsNotInArea(int32 area)
{
    int32 i;
    CBuildingPool &pool = CPools::GetBuildingPool();
    CEntity *pEntity;

    for (i = pool.GetSize(); i--;)
    {
        pEntity = pool.GetSlot(i);
        if (pEntity && pEntity->GetRwObject())
        {
            if (!pEntity->IsInArea(area) && !pEntity->m_nFlags.bIsBIGBuilding && !pEntity->m_nFlags.bImBeingRendered)
            {
                CBaseModelInfo *pModelInfo;
                pEntity->DeleteRwObject();
            }
        }
    }

    CObjectPool &pool3 = CPools::GetObjectPool();
    CObject *pObject;

    for (i = pool3.GetSize(); i--;)
    {
        pObject = pool3.GetSlot(i);
        if (pObject && pObject->GetRwObject())
        {
            if (!pObject->IsInArea(area) && !pObject->m_nFlags.bImBeingRendered &&
                pObject->ObjectCreatedBy == RANDOM_OBJECT)
            {
                CBaseModelInfo *pModelInfo;
                pObject->DeleteRwObject();
            }
        }
    }

    CDummyPool &pool4 = CPools::GetDummyPool();

    for (i = pool4.GetSize(); i--;)
    {
        pEntity = pool4.GetSlot(i);
        if (pEntity && pEntity->GetRwObject())
        {
            if (!pEntity->IsInArea(area) && !pEntity->m_nFlags.bImBeingRendered)
            {
                CBaseModelInfo *pModelInfo;
                pEntity->DeleteRwObject();
            }
        }
    }
}

void CStreaming::RequestAllModels()
{
    CEntity *pEntity;
    int32 i;
    CBuildingPool &pool = CPools::GetBuildingPool();
    CDummyPool &pool3 = CPools::GetDummyPool();

    for (i = pool.GetSize(); i--;)
    {
        pEntity = pool.GetSlot(i);
        if (pEntity)
            RequestModel(pEntity->GetModelIndex(), 0);
    }

    for (i = pool3.GetSize(); i--;)
    {
        pEntity = pool3.GetSlot(i);
        if (pEntity)
            RequestModel(pEntity->GetModelIndex(), 0);
    }
}

// Equivalent: only the padding differs, and the original has junk after its ret, which no source gives
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::RemoveAllUnusedModels()
{
    bool bOnHardDrive = false;  // unused: libGTASA's DWARF (3881, const 0)

    for (int32 i = 0; i < 50; i++)
        RemoveLoadedVehicle();

    for (int32 i = 1000; i < RESOURCE_ID_TXD; i++)
    {
        if (ms_aInfoForModel[i].GetStatus() == STRINFO_LOADED && CModelInfo::GetModelInfo(i)->GetNumRefs() == 0)
        {
            RemoveModel(i);
            ms_aInfoForModel[i].ClearFlags();
        }
    }
}

void CStreaming::RemoveUnusedModelsInLoadedList()
{
}

void CStreaming::MakeSpaceFor(int32 bytes)
{
    // never assigned: the DWARF has it constant 0 over the whole function, and the test calls RemoveLeastUsedModel
    bool deleted = false;

    while (ms_memoryUsed >= ms_memoryAvailable - bytes)
    {
        if (!RemoveLeastUsedModel(STRFLAG_LOADSCENE))
        {
            DeleteRwObjectsBehindCamera(ms_memoryAvailable - bytes);
            return;
        }
    }
}

#include "fluff.h"

// An escalator's owner deletes the escalator's step objects with its RwObject (CEntity::DeleteRwObject ->
// RemoveEscalatorsForEntity -> CEscalator::SwitchOff). AddEntity's eviction runs inside CreateRwObject, mostly in the
// middle of CRenderer's world scan, so evicting an owner deletes steps the scan is still using: the step being created
// (its CreateRwObject then reads its NULL m_pRwObject: the crash at 1716,-1618, Commerce), or steps already on this
// frame's render lists (CRenderer::PreRender then calls into freed objects) (#4860)
static bool EntityOwnsActiveEscalator(CEntity *pEntity)
{
    for (Int32 C = 0; C < NUM_ESCALATORS; C++)
    {
        if (CEscalators::aArray[C].bUsed && CEscalators::aArray[C].bActive &&
            CEscalators::aArray[C].pOwnerEntity == pEntity)
            return true;
    }
    return false;
}

CLink<CEntity *> *CStreaming::AddEntity(CEntity *pEntity)
{
    if (pEntity->GetIsTypePed() || pEntity->GetIsTypeVehicle())
        return NULL;

    CLink<CEntity *> *pLink = ms_rwObjectInstances.Insert(pEntity);
    if (pLink == NULL)
    {
        CLink<CEntity *> *pLastLink = ms_rwObjectInstances.GetLast()->GetPrevious();
        while (pLastLink != ms_rwObjectInstances.GetFirst())
        {
            // never an escalator's owner with its steps out: deleting its RwObject deletes them, perhaps pEntity
            if (!pLastLink->item->m_nFlags.bImBeingRendered && !pLastLink->item->m_nFlags.bStreamingDontDelete &&
                !EntityOwnsActiveEscalator(pLastLink->item))
            {
                pLastLink->item->DeleteRwObject();
                break;
            }
            pLastLink = pLastLink->GetPrevious();
        }
        pLink = ms_rwObjectInstances.Insert(pEntity);
    }
    return pLink;
}

void CStreaming::StartRenderEntities()
{
    pCurrentRenderLink = ms_rwObjectInstances.GetFirst();
}

void CStreaming::RenderEntity(CLink<CEntity *> *pLink)
{
    // a rendered model, and its TXD, go to the front of the loaded list (#5708): PC's list kept the order models were
    // loaded in, moved only by a RequestModel of a loaded model, so RemoveLeastUsedModel let go of models in view
    // that happened to load early, and they were read again moments later
    if (pLink)
        MarkModelUsed(pLink->item->GetModelIndex());
    if (pLink && pLink != pCurrentRenderLink)
    {
        pLink->Remove();
        pCurrentRenderLink->Insert(pLink);
        pCurrentRenderLink = pLink;
    }
}

void CStreaming::RemoveEntity(CLink<CEntity *> *pLink)
{
    if (pLink)
    {
        if (pLink == pCurrentRenderLink)
            pCurrentRenderLink = pCurrentRenderLink->GetPrevious();
        ms_rwObjectInstances.Remove(pLink);
    }
}

bool CStreaming::DeleteLeastUsedEntityRwObject(bool bVisibleOnly, uint32 ignoreFlags)
{
    CLink<CEntity *> *pLastLink = ms_rwObjectInstances.GetLast()->GetPrevious();
    CPlayerPed *pPlayerPed = FindPlayerPed();
    float farPlane = RwCameraGetFarClipPlane(TheCamera.m_pRwCamera);

    while (pLastLink != ms_rwObjectInstances.GetFirst())
    {
        CEntity *pEntity = pLastLink->item;
        pLastLink = pLastLink->GetPrevious();

        if (!pEntity->m_nFlags.bImBeingRendered && !pEntity->m_nFlags.bStreamingDontDelete)
        {
            int32 index = pEntity->GetModelIndex();
            float lodDist = CModelInfo::GetModelInfo(index)->GetLodDistance();
            if (pEntity->m_nFlags.bIsBIGBuilding)
                lodDist *= CRenderer::GetLowLodDistanceScale();
            // #5729: drawn to the far clip with DrawDistanceToFog (CRenderer::SetupMapEntityVisibility), so kept as far
            lodDist = CMaths::Max(lodDist, CRenderer::GetFogDrawDistance(pEntity, pEntity->GetBoundRadius()));

            CVector distV;
            CEntity *pLod = pEntity->GetLod();
            if (pLod)
                distV = pLod->GetPosition();
            else
                distV = pEntity->GetPosition();
            distV -= TheCamera.GetPosition();

            float dist = distV.Magnitude();

            pLod = pEntity;
            while (pLod->m_pLod)
                pLod = pLod->m_pLod;

            if (bLoadingScene || (bVisibleOnly && !pLod->GetIsOnScreen()) || !pEntity->IsInCurrentArea() ||
                dist > lodDist + 50.0f ||
                dist > farPlane + pEntity->GetBoundRadius())
            {
                if (ms_aInfoForModel[index].InList() && !ms_aInfoForModel[index].IsFlagSet(ignoreFlags))
                {
                    if (pPlayerPed == NULL || pPlayerPed->m_nPedFlags.bInVehicle ||
                        pPlayerPed->m_pEntityStandingOn != pEntity)
                    {
                        pEntity->DeleteRwObject();
                        if (CModelInfo::GetModelInfo(index)->GetNumRefs() == 0)
                        {
                            RemoveModel(index);
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

// how many sectors either side of the camera, and ahead of it, DeleteRwObjectsBehindCamera looks through. Real name
// unknown: Android has the literal
#define BEHIND_CAMERA_SECTORS 10  // real name unknown

// PC calls RemoveLeastUsedTxds before the last loop of the y branch, which Android doesn't. The second pass's bounds are nStart
// (the near end) and nEnd (the far end), walked from nEnd back, where Android swaps the two names: the original keeps
// the second pass's start in the first pass's nEnd slot and its end in the slot nStart shares with dirX.
void CStreaming::DeleteRwObjectsBehindCamera(int32 memory)
{
    float dirY, dirX;
    int32 i, j;
    int32 posnSectorX, posnSectorY;
    int32 nLeft, nBottom, nRight, nTop;
    int32 nStart, nEnd;
    int32 direction;

    if (ms_memoryUsed < memory)
        return;

    posnSectorX = SECTOR_FROM_COORD(TheCamera.GetPosition().x);
    posnSectorY = SECTOR_FROM_COORD(TheCamera.GetPosition().y);

    // the forward vector's members read in place, not through CMatrix::GetForward: libGTASA's DWARF has no GetForward
    // inlined here (GetPosition, two lines up, is), and the original has GetForward's copy (41bd10) among carai.cpp's,
    // a later object (#3751)
    dirX = TheCamera.GetMatrix().xy;
    dirY = TheCamera.GetMatrix().yy;

    if (CMaths::Abs(dirX) > CMaths::Abs(dirY))
    {
        nBottom = posnSectorY - BEHIND_CAMERA_SECTORS > 0 ? posnSectorY - BEHIND_CAMERA_SECTORS : 0;
        nTop = posnSectorY + BEHIND_CAMERA_SECTORS < NUM_SECTORS_Y - 1
                   ? posnSectorY + BEHIND_CAMERA_SECTORS : NUM_SECTORS_Y - 1;

        if (dirX > 0.0f)
        {
            nStart = posnSectorX - BEHIND_CAMERA_SECTORS > 0 ? posnSectorX - BEHIND_CAMERA_SECTORS : 0;
            nEnd = posnSectorX - 2 > 0 ? posnSectorX - 2 : 0;
            direction = 1;
        }
        else
        {
            nEnd = posnSectorX + 2 < NUM_SECTORS_X - 1 ? posnSectorX + 2 : NUM_SECTORS_X - 1;
            nStart = posnSectorX + BEHIND_CAMERA_SECTORS < NUM_SECTORS_X - 1
                         ? posnSectorX + BEHIND_CAMERA_SECTORS : NUM_SECTORS_X - 1;
            direction = -1;
        }

        CWorld::AdvanceCurrentScanCode();
        for (i = nStart; i != nEnd; i += direction)
        {
            for (j = nBottom; j <= nTop; j++)
            {
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }

        if (dirX > 0.0f)
        {
            nStart = posnSectorX - 2 > 0 ? posnSectorX - 2 : 0;
            nEnd = posnSectorX + BEHIND_CAMERA_SECTORS < NUM_SECTORS_X - 1
                       ? posnSectorX + BEHIND_CAMERA_SECTORS : NUM_SECTORS_X - 1;
            direction = 1;
        }
        else
        {
            nStart = posnSectorX + 2 < NUM_SECTORS_X - 1 ? posnSectorX + 2 : NUM_SECTORS_X - 1;
            nEnd = posnSectorX - BEHIND_CAMERA_SECTORS > 0 ? posnSectorX - BEHIND_CAMERA_SECTORS : 0;
            direction = -1;
        }

        CWorld::AdvanceCurrentScanCode();
        for (i = nEnd; i != nStart; i -= direction)
        {
            for (j = nBottom; j <= nTop; j++)
            {
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }

        CWorld::AdvanceCurrentScanCode();
        for (i = nEnd; i != nStart; i -= direction)
        {
            for (j = nBottom; j <= nTop; j++)
            {
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }
    }
    else
    {
        nLeft = posnSectorX - BEHIND_CAMERA_SECTORS > 0 ? posnSectorX - BEHIND_CAMERA_SECTORS : 0;
        nRight = posnSectorX + BEHIND_CAMERA_SECTORS < NUM_SECTORS_X - 1
                     ? posnSectorX + BEHIND_CAMERA_SECTORS : NUM_SECTORS_X - 1;

        if (dirY > 0.0f)
        {
            nStart = posnSectorY - BEHIND_CAMERA_SECTORS > 0 ? posnSectorY - BEHIND_CAMERA_SECTORS : 0;
            nEnd = posnSectorY - 2 > 0 ? posnSectorY - 2 : 0;
            direction = 1;
        }
        else
        {
            nEnd = posnSectorY + 2 < NUM_SECTORS_Y - 1 ? posnSectorY + 2 : NUM_SECTORS_Y - 1;
            nStart = posnSectorY + BEHIND_CAMERA_SECTORS < NUM_SECTORS_Y - 1
                         ? posnSectorY + BEHIND_CAMERA_SECTORS : NUM_SECTORS_Y - 1;
            direction = -1;
        }

        CWorld::AdvanceCurrentScanCode();
        for (j = nStart; j != nEnd; j += direction)
        {
            for (i = nLeft; i <= nRight; i++)
            {
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }

        if (dirY > 0.0f)
        {
            nStart = posnSectorY - 2 > 0 ? posnSectorY - 2 : 0;
            nEnd = posnSectorY + BEHIND_CAMERA_SECTORS < NUM_SECTORS_Y - 1
                       ? posnSectorY + BEHIND_CAMERA_SECTORS : NUM_SECTORS_Y - 1;
            direction = 1;
        }
        else
        {
            nStart = posnSectorY + 2 < NUM_SECTORS_Y - 1 ? posnSectorY + 2 : NUM_SECTORS_Y - 1;
            nEnd = posnSectorY - BEHIND_CAMERA_SECTORS > 0 ? posnSectorY - BEHIND_CAMERA_SECTORS : 0;
            direction = -1;
        }

        CWorld::AdvanceCurrentScanCode();
        for (j = nEnd; j != nStart; j -= direction)
        {
            for (i = nLeft; i <= nRight; i++)
            {
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsNotInFrustumInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }

#ifndef PLATFORM_3DS
        // Skip TXD eviction here because dictionaries do not charge ms_memoryUsed on 3DS.
        if (RemoveLeastUsedTxds(memory))
            return;
#endif

        for (j = nEnd; j != nStart; j -= direction)
        {
            for (i = nLeft; i <= nRight; i++)
            {
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapBuildingPtrList(),
                                                            memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetSector(i, j).GetOverlapDummyPtrList(), memory))
                    return;
                if (DeleteRwObjectsBehindCameraInSectorList(CWorld::GetRepeatSector(i, j).GetOverlapObjectPtrList(),
                                                            memory))
                    return;
            }
        }
    }

    while (ms_memoryUsed >= memory)
    {
        if (!RemoveLeastUsedModel(0))
            break;
    }
}

// the only user of CStreamedScripts::GetNumUsersOfStreamedScript's inline copy (407060). PC tests for TXDs (with
// IsTxdUsedByRequestedModels) where Android doesn't, and steps the index down in place for each kind, so each removal
// is RemoveModel of the index stepped back up: RemoveTxd's, RemoveAnimations' and RemoveScript's bodies. The original
// has the three copies together among this file's (40c180, 40c1a0, 40c1c0), and nothing else here calls
// RemoveAnimations, so they're written as the calls (#3751)
bool CStreaming::RemoveLeastUsedModel(uint32 ignoreFlags)
{
    CStreamingInfo *pToDelete;
    int32 index;
#ifdef PLATFORM_3DS
    int32 fallbackTxd = -1;
    int32 fallbackModel = -1;
    int32 lruSteps = 0;
#endif

    pToDelete = ms_pEndLoadedList->GetPrev();
    while (pToDelete != ms_pStartLoadedList)
    {
#ifdef PLATFORM_3DS
        // Protect recently loaded dictionaries and cap hysteresis scans to the LRU tail.
        if (gOnlyFreeTxdEvict && lruSteps >= 128)
            break;
        lruSteps++;
#endif
        index = (int32)(pToDelete - ms_aInfoForModel);
        if (pToDelete->IsFlagSet(ignoreFlags))
        {
            pToDelete = pToDelete->GetPrev();
            continue;
        }
        if (index < RESOURCE_ID_TXD)
        {
            if (CModelInfo::GetModelInfo(index)->GetNumRefs() == 0)
            {
#ifdef PLATFORM_3DS
                if (gPreferTxdEvict)
                {
                    if (!gOnlyFreeTxdEvict && fallbackModel == -1)
                        fallbackModel = index;
                    pToDelete = pToDelete->GetPrev();
                    continue;
                }
#endif
                RemoveModel(index);
                return true;
            }
        }
        else if (index < RESOURCE_ID_COL)
        {
            index -= RESOURCE_ID_TXD;
            if (CTxdStore::GetNumRefs(index) == 0 && !IsTxdUsedByRequestedModels(index))
            {
#ifdef PLATFORM_3DS
                if (gOnlyFreeTxdEvict && (uint32)(CTimer::m_FrameCounter - gTxdLoadedFrame[index]) < 8u)
                {
                    pToDelete = pToDelete->GetPrev();
                    continue;
                }
                if (gPreferNonTxdEvict)
                {
                    if (fallbackTxd == -1)
                        fallbackTxd = index;
                    pToDelete = pToDelete->GetPrev();
                    continue;
                }
#endif
                RemoveTxd(index);
                return true;
            }
        }
        else if (index >= RESOURCE_ID_IFP && index < RESOURCE_ID_RRR)
        {
            index -= RESOURCE_ID_IFP;
            if (CAnimManager::GetNumRefsToAnimBlock(index) == 0 && !AreAnimsUsedByRequestedModels(index))
            {
#ifdef PLATFORM_3DS
                if (gPreferTxdEvict)
                {
                    if (!gOnlyFreeTxdEvict && fallbackModel == -1)
                        fallbackModel = index + RESOURCE_ID_IFP;
                    pToDelete = pToDelete->GetPrev();
                    continue;
                }
#endif
                RemoveAnimations(index);
                return true;
            }
        }
        else if (index >= RESOURCE_ID_SCM)
        {
            index -= RESOURCE_ID_SCM;
            if (CTheScripts::StreamedScripts.GetNumUsersOfStreamedScript(index) == 0)
            {
#ifdef PLATFORM_3DS
                if (gPreferTxdEvict)
                {
                    if (!gOnlyFreeTxdEvict && fallbackModel == -1)
                        fallbackModel = index + RESOURCE_ID_SCM;
                    pToDelete = pToDelete->GetPrev();
                    continue;
                }
#endif
                RemoveScript(index);
                return true;
            }
        }
        pToDelete = pToDelete->GetPrev();
    }
#ifdef PLATFORM_3DS
    if (fallbackTxd != -1)
    {
        RemoveTxd(fallbackTxd);
        return true;
    }
    if (gOnlyFreeTxdEvict || gOnlyUnusedEvict)
        return false;
    if (!gSkipNonTxdFallback && fallbackModel != -1)
    {
        RemoveModel(fallbackModel);
        return true;
    }
#endif

    if (TheCamera.GetPosition().z - TheCamera.CalculateGroundHeight(0) > STREAMING_HIGH_CAMERA_HEIGHT)
    {
        if (ms_numPedsLoaded > STREAMING_MIN_ZONE_PEDS && RemoveLoadedZoneModel())
            return true;
        if (ms_vehiclesLoaded.CountMembers() > STREAMING_MIN_VEHICLES_HIGH && RemoveLoadedVehicle())
            return true;
    }

    if (!bLoadingScene)
    {
        if (DeleteLeastUsedEntityRwObject(false, ignoreFlags))
            return true;
        if (ms_numPedsLoaded > STREAMING_MIN_ZONE_PEDS && RemoveLoadedZoneModel())
            return true;
        if ((ms_vehiclesLoaded.CountMembers() > STREAMING_MIN_VEHICLES ||
             (CGame::currArea != AREA_MAIN_MAP && ms_vehiclesLoaded.CountMembers() > STREAMING_MIN_VEHICLES_HIGH)) &&
            RemoveLoadedVehicle())
            return true;
    }

    if (DeleteLeastUsedEntityRwObject(true, ignoreFlags))
        return true;
    if ((ms_vehiclesLoaded.CountMembers() > STREAMING_MIN_VEHICLES ||
         (CGame::currArea != AREA_MAIN_MAP && ms_vehiclesLoaded.CountMembers() > STREAMING_MIN_VEHICLES_HIGH)) &&
        RemoveLoadedVehicle())
        return true;
    if (ms_numPedsLoaded > STREAMING_MIN_ZONE_PEDS && RemoveLoadedZoneModel())
        return true;

#ifdef PLATFORM_3DS
    // Fall back to unreferenced non-TXD models only after entity, vehicle, and ped eviction exhausts.
    if (fallbackModel != -1 && ms_aInfoForModel[fallbackModel].GetStatus() == STRINFO_LOADED)
    {
        RemoveModel(fallbackModel);
        return true;
    }
#endif
    return false;
}

bool CStreaming::DeleteRwObjectsBehindCameraInSectorList(CPtrList &list, int32 memory)
{
    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (pEntity->GetScanCode() != CWorld::GetCurrentScanCode())
        {
            pEntity->SetScanCode(CWorld::GetCurrentScanCode());
            if (!pEntity->m_nFlags.bImBeingRendered && !pEntity->m_nFlags.bStreamingDontDelete && pEntity->m_pRwObject)
            {
                int32 index = pEntity->GetModelIndex();
                if (ms_aInfoForModel[index].InList() && FindPlayerPed()->m_pEntityStandingOn != pEntity)
                {
                    pEntity->DeleteRwObject();
                    if (CModelInfo::GetModelInfo(index)->GetNumRefs() == 0)
                    {
                        RemoveModel(index);
                        if (ms_memoryUsed < memory)
                            return true;
                    }
                }
            }
        }
    }

    return false;
}

bool CStreaming::DeleteRwObjectsNotInFrustumInSectorList(CPtrList &list, int32 memory)
{
    CPtrNode *pNode = list.GetHeadPtr();

    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();

        if (pEntity->GetScanCode() != CWorld::GetCurrentScanCode())
        {
            pEntity->SetScanCode(CWorld::GetCurrentScanCode());
            if (!pEntity->m_nFlags.bImBeingRendered && !pEntity->m_nFlags.bStreamingDontDelete &&
                pEntity->m_pRwObject && (!pEntity->IsVisible() || pEntity->m_nFlags.bOffscreen))
            {
                int32 index = pEntity->GetModelIndex();
                if (ms_aInfoForModel[index].InList())
                {
                    pEntity->DeleteRwObject();
                    if (CModelInfo::GetModelInfo(index)->GetNumRefs() == 0)
                    {
                        RemoveModel(index);
                        if (ms_memoryUsed < memory)
                            return true;
                    }
                }
            }
        }
    }

    return false;
}

bool CStreaming::RemoveUnusedTxds(int32 memory)
{
    for (int32 i = 0; i < TXDSTORE_SIZE; i++)
    {
        if (CTxdStore::IsValidSlot(i) && CTxdStore::GetTxd(i) && CTxdStore::GetNumRefs(i) == 0 && !IsTxdUsedByRequestedModels(i))
        {
            RemoveModel(i + RESOURCE_ID_TXD);
            if (ms_memoryUsed < memory)
                return true;
        }
    }

    return false;
}

// sa_modern's counts of the waiting models (IsPendingStatus: requested, or in a channel) that use each TXD and each
// anim file, kept by CStreamingInfo::SetStatus (#5708). The TXD a model counted is kept with it, so it's taken off
// the same one when the model stops waiting
static uint16 TxdPendingUsers[TXDSTORE_SIZE];
static uint16 AnimPendingUsers[NUM_ANIM_BLOCKS];
static int16 PendingModelTxd[NUM_RESOURCE_IDS];
static int16 PendingModelAnims[NUM_RESOURCE_IDS];

void CStreaming::CountPendingModel(int32 index, bool bPending)
{
    if (bPending)
    {
        int32 txd = -1;
        int32 anims = -1;
        if (index < RESOURCE_ID_TXD)
        {
            CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
            if (pModelInfo)
            {
                txd = pModelInfo->GetTexDictionary();
                anims = pModelInfo->GetAnimFileIndex();
            }
        }
        else if (index < RESOURCE_ID_COL)
            txd = CTxdStore::GetParentTxdSlot(index - RESOURCE_ID_TXD);
        if (txd < 0 || txd >= TXDSTORE_SIZE)
            txd = -1;
        if (anims < 0 || anims >= NUM_ANIM_BLOCKS)
            anims = -1;
        PendingModelTxd[index] = (int16)txd;
        PendingModelAnims[index] = (int16)anims;
        if (txd != -1)
            TxdPendingUsers[txd]++;
        if (anims != -1)
            AnimPendingUsers[anims]++;
    }
    else
    {
        // a model's first SetStatus (CStreamingInfo::Init's) is never a pending one, so the arrays' zeros are never
        // read as TXD 0 here
        if (PendingModelTxd[index] != -1 && TxdPendingUsers[PendingModelTxd[index]] > 0)
            TxdPendingUsers[PendingModelTxd[index]]--;
        if (PendingModelAnims[index] != -1 && AnimPendingUsers[PendingModelAnims[index]] > 0)
            AnimPendingUsers[PendingModelAnims[index]]--;
        PendingModelTxd[index] = -1;
        PendingModelAnims[index] = -1;
    }
}

// PC walked the request list and both channels' models for each TXD it thought of removing, so RemoveLeastUsedModel,
// RemoveUnusedTxds and RequestModelStream cost the loaded list times the request list, which a bigger budget makes
// longer (#5708). Now it reads TxdPendingUsers. That also fixes a bug of PC's (#5713): for a TXD in a channel, PC
// tested the loop's counter (i) against the TXD range, not the model (index), so a parent TXD whose child TXD was
// being read wasn't seen as in use. It could be removed, and the child's conversion then failed and was read again
bool CStreaming::IsTxdUsedByRequestedModels(int32 txd)
{
    return txd >= 0 && txd < TXDSTORE_SIZE && TxdPendingUsers[txd] != 0;
}

bool CStreaming::RemoveLeastUsedTxds(int32 memory)
{
    CStreamingInfo *pToDelete;
    CStreamingInfo *pPrev;
    int32 index;

    pToDelete = ms_pEndLoadedList->GetPrev();
    while (pToDelete != ms_pStartLoadedList)
    {
        index = (int32)(pToDelete - ms_aInfoForModel);
        pPrev = pToDelete->GetPrev();
        if (index >= RESOURCE_ID_TXD && index < RESOURCE_ID_COL && !pToDelete->IsFlagSet(STRFLAG_LOADSCENE))
        {
            index -= RESOURCE_ID_TXD;
            if (CTxdStore::GetNumRefs(index) == 0)
            {
                // RemoveTxd: the same call, and the original waits on its late copy (40c180), coming out after
                // RemoveUnusedTxds as this does (#3750)
                RemoveTxd(index);
                if (ms_memoryUsed < memory)
                    return true;
            }
        }
        pToDelete = pPrev;
    }

    return false;
}

// as IsTxdUsedByRequestedModels: PC walked the request list and the channels (#5708)
bool CStreaming::AreAnimsUsedByRequestedModels(int32 index)
{
    return index >= 0 && index < NUM_ANIM_BLOCKS && AnimPendingUsers[index] != 0;
}

// sa_modern's (#5708): a rendered model goes to the front of the loaded list, so the list's end, where
// RemoveLeastUsedModel starts, has the models used longest ago. Its TXD and that TXD's parent go with it. Models
// outside the list (peds, vehicles, the ones kept for a mission) stay out of it
static void MoveToFrontOfLoadedList(CStreamingInfo *pInfo, CStreamingInfo *pStart)
{
    if (pInfo->GetStatus() == STRINFO_LOADED && pInfo->InList() && pStart->GetNext() != pInfo)
    {
        pInfo->RemoveFromList();
        pInfo->AddToList(pStart);
    }
}

void CStreaming::MarkModelUsed(int32 index)
{
    if (index < 0 || index >= RESOURCE_ID_TXD)
        return;
    MoveToFrontOfLoadedList(&ms_aInfoForModel[index], ms_pStartLoadedList);
    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
    int32 txd = pModelInfo ? pModelInfo->GetTexDictionary() : -1;
    if (txd >= 0 && txd < TXDSTORE_SIZE)
    {
        MoveToFrontOfLoadedList(&ms_aInfoForModel[txd + RESOURCE_ID_TXD], ms_pStartLoadedList);
        int32 parent = CTxdStore::GetParentTxdSlot(txd);
        if (parent >= 0 && parent < TXDSTORE_SIZE)
            MoveToFrontOfLoadedList(&ms_aInfoForModel[parent + RESOURCE_ID_TXD], ms_pStartLoadedList);
    }
}

void CStreaming::RemoveModelsNotVisibleFromCullzone()
{
}

void CStreaming::RemoveModelsNotVisibleFromCullzoneInSectorList(CPtrList &list)
{
}

void CStreaming::ImGonnaUseStreamingMemory()
{
}

void CStreaming::IHaveUsedStreamingMemory()
{
}

// The flag test is an `&&` whose operator starts a continuation line (the surviving test's branch has column 3 on
// the line after the `if`, here and in SetMissionDoesntRequireModel), one operand being the flag just cleared. Read
// through GetModelFlags, the tests' loads reach instruction selection unforwarded, so the cleared flags are computed
// before the old ones are tested, as in the original. All-IsFlagSet operands also match, but only with the other
// flag first in each function (the columns rule the same order out); plain m_flags reads don't (unconfirmed which).
void CStreaming::SetModelIsDeletable(int32 index)
{
    ms_aInfoForModel[index].ClearFlag(STRFLAG_DONTDELETE);
    if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_MISSION_REQUIRED))
    {
        if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED)
        {
            if (!ms_aInfoForModel[index].InList())
                ms_aInfoForModel[index].AddToList(ms_pStartLoadedList);
        }
        else if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_FORCE_LOAD))
            RemoveModel(index);
    }
}

void CStreaming::SetModelTxdIsDeletable(int32 index)
{
    SetModelIsDeletable(CModelInfo::GetModelInfo(index)->GetTexDictionary() + RESOURCE_ID_TXD);
}

void CStreaming::SetMissionDoesntRequireModel(int32 index)
{
    ms_aInfoForModel[index].ClearFlag(STRFLAG_MISSION_REQUIRED);
    if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_DONTDELETE))
    {
        if (ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED)
        {
            if (!ms_aInfoForModel[index].InList())
                ms_aInfoForModel[index].AddToList(ms_pStartLoadedList);
        }
        else if (!ms_aInfoForModel[index].IsFlagSet(STRFLAG_FORCE_LOAD))
            RemoveModel(index);
    }

    if (index < RESOURCE_ID_TXD)
    {
        int32 txdIndex = CModelInfo::GetModelInfo(index)->GetTexDictionary();
        SetMissionDoesntRequireModel(txdIndex + RESOURCE_ID_TXD);
    }
}

void CStreaming::RequestSpecialModel(int32 index, const char *pName, int32 flags)
{
    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
    uint32 size, posn;
    int32 txdIndex;
    bool rt;
    int32 PoolIndex;
    CPed *pPed;
    CObject *pObj;

    if (CKeyGen::GetUppercaseKey(pName) == pModelInfo->GetHashKey() &&
        ms_aInfoForModel[index].GetCdPosnAndSize(posn, size))
    {
        RequestModel(index, flags);
        return;
    }

    if (pModelInfo->GetNumRefs() > 0)
    {
        PoolIndex = CPools::GetPedPool().GetSize();

        while ((PoolIndex--) && pModelInfo->GetNumRefs() > 0)
        {
            pPed = CPools::GetPedPool().GetSlot(PoolIndex);
            // Nested ifs, each a level deeper (line table); `== false` from the IsPlayer call's column.
            if (pPed)
            {
                if (pPed->GetModelIndex() == index)
                {
                    if (pPed->IsPlayer() == false)
                    {
                        if (pPed->CanBeDeletedEvenInVehicle())
                            CTheScripts::RemoveThisPed(pPed);
                    }
                }
            }
        }

        PoolIndex = CPools::GetObjectPool().GetSize();

        while ((PoolIndex--) && pModelInfo->GetNumRefs() > 0)
        {
            pObj = CPools::GetObjectPool().GetSlot(PoolIndex);
            if (pObj)
            {
                if (pObj->GetModelIndex() == index)
                {
                    if (pObj->CanBeDeleted())
                    {
                        CWorld::Remove(pObj);
                        CWorld::RemoveReferencesToDeletedObject(pObj);
                        delete pObj;
                    }
                }
            }
        }
    }

    uint32 oldHashKey = pModelInfo->GetHashKey();
    pModelInfo->SetModelName(pName);

    CBaseModelInfo *pOtherModelInfo = NULL;
    for (int32 i = 0; i < 1000; i++)
    {
        if (CModelInfo::GetModelInfo(i) && CModelInfo::GetModelInfo(i)->GetHashKey() == oldHashKey)
            pOtherModelInfo = CModelInfo::GetModelInfo(i);
    }

    if (pOtherModelInfo)
    {
        txdIndex = pOtherModelInfo->GetTexDictionary();
        if (txdIndex != -1 && CTxdStore::GetTxd(txdIndex))
        {
            CTxdStore::AddRef(txdIndex);
            RemoveModel(index);
            CTxdStore::RemoveRefWithoutDelete(txdIndex);
        }
        else
            RemoveModel(index);
    }
    else
        RemoveModel(index);

    rt = ms_pExtraObjectsDir->FindItem(pName, posn, size);

    // Fix (#5712): a name the extra objects' directory doesn't have (a modded cutscene.img or gta3.img) isn't
    // requested. PC requested what FindItem left in posn and size, uninitialised: an image and a size from the stack
    // (25,708 sectors read into a 1,264-sector buffer in smeas2's run), read again on every sweep. Now the slot has no
    // file, is said once on stderr, and is given up, so nothing waits for it
    ClearLoadFailures(index);
    if (!rt)
    {
        fprintf(stderr, "streaming: special model %s (model %d) isn't in the images\n", pName, index);
        posn = 0;
        size = 0;
    }

    pModelInfo->ClearTexDictionary();
    if (CTxdStore::FindTxdSlot(pName) == -1)
        pModelInfo->SetTexDictionary("generic");
    else
        pModelInfo->SetTexDictionary(pName);

    ms_aInfoForModel[index].SetCdPosnAndSize(posn & CDSTREAM_SECTOR_MASK, size);
    ms_aInfoForModel[index].SetCdImage(posn >> CDSTREAM_IMAGE_SHIFT);
    ms_aInfoForModel[index].SetNextModelOnCd(-1);
    if (!rt)
    {
        GiveUpOnModel(index, "it isn't in the images");
        return;
    }
    RequestModel(index, flags);
}

// an early return for the model already loaded: written as one if round the reload, index and pModelInfo swap registers
void CStreaming::RequestPlayerSection(int32 index, const char *pName, int32 flags)
{
    CClumpModelInfo *pModelInfo = (CClumpModelInfo *)CModelInfo::GetModelInfo(index);
    uint32 size, posn;
    bool rt;

    if (CKeyGen::GetUppercaseKey(pName) == pModelInfo->GetHashKey())
    {
        RequestModel(index, flags);
        return;
    }

    RemoveModel(index);
    pModelInfo->SetModelName(pName);
    pModelInfo->SetHasComplexHierarchy(true);
    rt = ms_pExtraObjectsDir->FindItem(pName, posn, size);
    // Fix (#5712): as RequestSpecialModel's (above), though nothing calls this
    ClearLoadFailures(index);
    if (!rt)
    {
        ms_aInfoForModel[index].SetCdPosnAndSize(0, 0);
        GiveUpOnModel(index, "it isn't in the images");
        return;
    }
    ms_aInfoForModel[index].SetCdPosnAndSize(posn & CDSTREAM_SECTOR_MASK, size);
    ms_aInfoForModel[index].SetCdImage(posn >> CDSTREAM_IMAGE_SHIFT);
    RequestModel(index, flags);
}

void CStreaming::RequestFile(int32 index, int32 posn, int32 size, int32 image, int32 flags)
{
    uint32 oldSize, oldPosn;

    posn |= image << 24;

    if (ms_aInfoForModel[index].GetCdPosnAndSize(oldPosn, oldSize))
    {
        if (oldPosn == posn && oldSize == size)
        {
            RequestModel(index, flags);
            return;
        }
    }

    RemoveModel(index);
    ms_aInfoForModel[index].SetCdPosnAndSize(posn & CDSTREAM_SECTOR_MASK, size);
    ms_aInfoForModel[index].SetCdImage(image);
    ClearLoadFailures(index);  // ours (#5711): another file in the slot, so its failures start again
    RequestModel(index, flags);
}

void CStreaming::LoadInitialPeds()
{
    RequestModel(MODEL_MALE01, STRFLAG_DONTDELETE);
    StreamCopModels(LEVEL_LOSANGELES);
}

void CStreaming::LoadInitialWeapons()
{
    RequestModel(MODEL_COLT45, STRFLAG_DONTDELETE);
    RequestModel(MODEL_NITESTICK, STRFLAG_DONTDELETE);
    RequestModel(MODEL_MISSILE, STRFLAG_DONTDELETE);
}

// Equivalent: only an encoding differs: cmp bl, dl is 38 d3 in the original, where cl writes 3a da
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
int32 CStreaming::GetDefaultCopModel()
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    int32 desiredCop = gCopList[level];

    if (HasModelLoaded(desiredCop))
        return desiredCop;

    for (int32 i = 0; i < MAX_LEVELS; i++)
    {
        if (HasModelLoaded(gCopList[i]))
            return gCopList[i];
    }
    return -1;
}

int32 CStreaming::GetDefaultCopCarModel(Bool bNoBikes)
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    int32 desiredCop;
    int32 desiredCopCar;

    if (gGenerateCopsOnBikes && !bNoBikes && HasModelLoaded(gCopList[COP_LIST_BIKE]) &&
        HasModelLoaded(gCopCarList[COP_LIST_BIKE]))
        return gCopCarList[COP_LIST_BIKE];

    desiredCop = gCopList[level];
    desiredCopCar = gCopCarList[level];

    if (HasModelLoaded(desiredCop) && HasModelLoaded(desiredCopCar))
        return desiredCopCar;

    Int32 LoopMax = COP_LIST_BIKE + 1;
    if (bNoBikes)
        LoopMax = MAX_LEVELS;

    for (int32 i = 0; i < LoopMax; i++)
    {
        if (HasModelLoaded(gCopList[i]) && HasModelLoaded(gCopCarList[i]))
            return gCopCarList[i];
    }
    return -1;
}

// Equivalent: only the encoding of one instruction differs, which no source gives: the original's cmp al, cl at 40a1f1 is 38 c8,
// where cl emits 3a c1. The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::StreamCopModels(int32 level)
{
    if (CGame::currArea != AREA_MAIN_MAP)
        return;

    if (FindPlayerWanted() && FindPlayerWanted()->GetWantedLevel() < WANTED_LEVEL3 && level != LEVEL_GENERIC &&
        !gDisableCopsOnBikes)
    {
        // A fix of PC's own (#4427, wrapA): PC tests only `gTimeBeforeChangeVehicles < now`, so once the clock wrapped
        // past 2^32 ms (49.7 days) cops stayed on bikes or in cars for 49.7 days. The clock's signed difference counts
        // too; PC's own test still holds for a time far behind
        if (gTimeBeforeChangeVehicles < CTimer::GetTimeInMilliseconds() ||
            CTimer::HasPassed((UInt32)gTimeBeforeChangeVehicles))
        {
            gGenerateCopsOnBikes = !gGenerateCopsOnBikes;
            gTimeBeforeChangeVehicles = CTimer::GetTimeInMilliseconds() + CGeneral::GetRandomNumberInRange(30000, 50000);
        }
        if (gGenerateCopsOnBikes)
            level = COP_LIST_BIKE;
    }
    else
        gGenerateCopsOnBikes = false;

    bool bLoaded = HasModelLoaded(gCopList[level]);
    bool bCarLoaded = HasModelLoaded(gCopCarList[level]);

    if (bLoaded && bCarLoaded)
    {
        for (int32 i = 0; i < MAX_LEVELS; i++)
        {
            if (i != level)
            {
                if (level != COP_LIST_BIKE)
                {
                    SetModelIsDeletable(gCopList[i]);
                    SetModelTxdIsDeletable(gCopList[i]);
                }
                SetModelIsDeletable(gCopCarList[i]);
                SetModelTxdIsDeletable(gCopCarList[i]);
            }
        }
    }

    RequestModel(gCopList[level], STRFLAG_DONTDELETE);
    RequestModel(gCopCarList[level], STRFLAG_DONTDELETE);
}

void CStreaming::DisableCopBikes(bool disable)
{
    gDisableCopsOnBikes = disable;
}

int32 CStreaming::GetDefaultMedicModel()
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    return gMedicList[level];
}

int32 CStreaming::GetDefaultAmbulanceModel()
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    return gAmbulanceList[level];
}

int32 CStreaming::GetDefaultFiremanModel()
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    return gFiremanList[level];
}

int32 CStreaming::GetDefaultCabDriverModel()
{
    static int32 lastCabbie;
    int32 cabbie = gCabDriverList[lastCabbie];

    if (ms_aInfoForModel[cabbie].GetStatus() != STRINFO_NOTLOADED)
        return cabbie;

    int32 level = CTheZones::GetLevelPlayerIsIn();
    if (level != LEVEL_GENERIC)
        lastCabbie = level * 2 + CGeneral::GetRandomNumberInRange(0, 2) - 2;

    return gCabDriverList[lastCabbie];
}

int32 CStreaming::GetDefaultFireEngineModel()
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    return gFireEngineList[level];
}

bool CStreaming::StreamAmbulanceAndMedic(bool bInMemory)
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    // medic and ambulance are unused: libGTASA's DWARF declares them here, with no location
    int32 medic;
    int32 ambulance;

    SetModelIsDeletable(gMedicList[LEVEL_LOSANGELES]);
    SetModelTxdIsDeletable(gMedicList[LEVEL_LOSANGELES]);
    SetModelIsDeletable(gMedicList[LEVEL_SANFRANCISCO]);
    SetModelTxdIsDeletable(gMedicList[LEVEL_SANFRANCISCO]);
    SetModelIsDeletable(gMedicList[LEVEL_LASVEGAS]);
    SetModelTxdIsDeletable(gMedicList[LEVEL_LASVEGAS]);
    SetModelIsDeletable(gAmbulanceList[LEVEL_LOSANGELES]);
    SetModelTxdIsDeletable(gAmbulanceList[LEVEL_LOSANGELES]);
    SetModelIsDeletable(gAmbulanceList[LEVEL_SANFRANCISCO]);
    SetModelTxdIsDeletable(gAmbulanceList[LEVEL_SANFRANCISCO]);
    SetModelIsDeletable(gAmbulanceList[LEVEL_LASVEGAS]);
    SetModelTxdIsDeletable(gAmbulanceList[LEVEL_LASVEGAS]);

    if (level == LEVEL_GENERIC || !bInMemory)
        return false;
    RequestModel(gMedicList[level], STRFLAG_FORCE_LOAD);
    RequestModel(gAmbulanceList[level], STRFLAG_FORCE_LOAD);
    if (HasModelLoaded(gMedicList[level]) && HasModelLoaded(gAmbulanceList[level]))
        return true;
    return false;
}

// Equivalent: only an encoding differs, near the end, 2 bytes
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
bool CStreaming::StreamFireEngineAndFireman(bool bInMemory)
{
    int32 level = CTheZones::GetLevelPlayerIsIn();
    // medic and ambulance are unused: libGTASA's DWARF declares them here, with no location
    int32 medic;
    int32 ambulance;

    SetModelIsDeletable(gFiremanList[LEVEL_LOSANGELES]);
    SetModelTxdIsDeletable(gFiremanList[LEVEL_LOSANGELES]);
    SetModelIsDeletable(gFiremanList[LEVEL_SANFRANCISCO]);
    SetModelTxdIsDeletable(gFiremanList[LEVEL_SANFRANCISCO]);
    SetModelIsDeletable(gFiremanList[LEVEL_LASVEGAS]);
    SetModelTxdIsDeletable(gFiremanList[LEVEL_LASVEGAS]);
    SetModelIsDeletable(gFireEngineList[LEVEL_LOSANGELES]);
    SetModelTxdIsDeletable(gFireEngineList[LEVEL_LOSANGELES]);
    SetModelIsDeletable(gFireEngineList[LEVEL_SANFRANCISCO]);
    SetModelTxdIsDeletable(gFireEngineList[LEVEL_SANFRANCISCO]);
    SetModelIsDeletable(gFireEngineList[LEVEL_LASVEGAS]);
    SetModelTxdIsDeletable(gFireEngineList[LEVEL_LASVEGAS]);

    if (level == LEVEL_GENERIC || !bInMemory)
        return false;
    RequestModel(gFiremanList[level], STRFLAG_FORCE_LOAD);
    RequestModel(gFireEngineList[level], STRFLAG_FORCE_LOAD);
    if (HasModelLoaded(gFiremanList[level]) && HasModelLoaded(gFireEngineList[level]))
        return true;
    return false;
}

void CStreaming::StreamZoneModels(const CVector &posn)
{
    int32 index, i, index2;

    if (!CPopCycle::m_pCurrZoneInfo)
        return;

    if (CCheat::IsPopulationCheatActive())
        return;

    if (CPopCycle::m_pCurrZoneInfo->ZonePopulationType != ms_currentZoneType)
    {
        int32 pedsLoaded = ms_numPedsLoaded;

        for (i = 0; i < MAX_PEDS_LOADED; i++)
        {
            if (ms_pedsLoaded[i] >= 0)
            {
                SetModelIsDeletable(ms_pedsLoaded[i]);
                SetModelTxdIsDeletable(ms_pedsLoaded[i]);
                ms_pedsLoaded[i] = -1;
            }
        }

        ms_currentZoneType = CPopCycle::m_pCurrZoneInfo->ZonePopulationType;
        ms_numPedsLoaded = 0;

        if (pedsLoaded < STREAMING_MIN_ZONE_PEDS)
            pedsLoaded = STREAMING_MIN_ZONE_PEDS;
        for (i = 0; i < pedsLoaded; i++)
        {
            index = CPopCycle::PickPedMIToStreamInForCurrentZone();
            if (index >= 0)
            {
                RequestModel(index, STRFLAG_DONTDELETE | STRFLAG_FORCE_LOAD);
                ms_aInfoForModel[index].ClearFlag(STRFLAG_DONTDELETE);
                ms_pedsLoaded[i] = index;
                ms_numPedsLoaded++;
            }
            else
                ms_pedsLoaded[i] = -1;
        }

        timeBeforeNextLoad = 300;
    }

    // the next ped and gang member: PC tried, or counted one down, every frame; here every 40 ms step (#5709)
    Int32 frames = StreamingFramesElapsed();
    if (frames != 0 && timeBeforeNextLoad < 0)
    {
        for (i = 0; i < MAX_PEDS_LOADED; i++)
        {
            index = ms_pedsLoaded[i];
            if (index == -1 || CModelInfo::GetModelInfo(index)->GetNumRefs() == 0)
                break;
        }

        if (i != MAX_PEDS_LOADED)
        {
            index2 = CPopCycle::PickPedMIToStreamInForCurrentZone();
            if (index2 != index && index2 >= 0)
            {
                RequestModel(index2, STRFLAG_DONTDELETE | STRFLAG_FORCE_LOAD);
                ms_aInfoForModel[index2].ClearFlag(STRFLAG_DONTDELETE);
                if (ms_numPedsLoaded == MAX_PEDS_LOADED)
                {
                    SetModelIsDeletable(index);
                    SetModelTxdIsDeletable(index);
                    ms_pedsLoaded[i] = -1;
                }
                else
                {
                    ms_numPedsLoaded++;
                }

                i = 0;
                while (ms_pedsLoaded[i] >= 0)
                    i++;
                ms_pedsLoaded[i] = index2;
                timeBeforeNextLoad = 300;
            }
        }
    }
    else
        timeBeforeNextLoad -= frames;

    if (frames != 0 && timeBeforeNextGangLoad < 0)
    {
        timeBeforeNextGangLoad = 550;
        Int32 OldGangMemberToLoad = CurrentGangMemberToLoad;
        CurrentGangMemberToLoad = (CurrentGangMemberToLoad + 1) % MAX_PEDS_IN_PED_GROUP;

        // ped groups 18 to 27: the gangs (unnamed)
        for (i = 0; i < NUM_GANGS; i++)
        {
            int32 mask = 1 << i;
            if (ms_loadedGangs & mask)
            {
                Int32 NumPedsInGroup = CPopulation::GetNumPedsInGroup(i + POPCYCLE_TYPEGROUPS, POP_WORLD_ZONE_DEFAULT);
                Int32 OldInMemory1 = OldGangMemberToLoad % NumPedsInGroup;
                Int32 OldInMemory2 = (OldGangMemberToLoad + 1) % NumPedsInGroup;
                Int32 NewInMemory1 = CurrentGangMemberToLoad % NumPedsInGroup;
                Int32 NewInMemory2 = (CurrentGangMemberToLoad + 1) % NumPedsInGroup;

                for (Int32 Index = 0; Index < NumPedsInGroup; Index++)
                {
                    if ((Index == OldInMemory1 || Index == OldInMemory2) &&
                        !(Index == NewInMemory1 || Index == NewInMemory2))
                    {
                        SetModelIsDeletable(
                            CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS, Index, POP_WORLD_ZONE_DEFAULT));
                        SetModelTxdIsDeletable(
                            CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS, Index, POP_WORLD_ZONE_DEFAULT));
                    }
                    else if ((Index == NewInMemory1 || Index == NewInMemory2) &&
                             !(Index == OldInMemory1 || Index == OldInMemory2))
                        RequestModel(
                            CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS, Index, POP_WORLD_ZONE_DEFAULT),
                            STRFLAG_DONTDELETE);
                }
            }
        }
    }
    else
        timeBeforeNextGangLoad -= frames;
}

void CStreaming::StreamZoneModels_Gangs(const CVector &posn)
{
    Int32 i;

    if (!CPopCycle::m_pCurrZoneInfo)
        return;

    int32 requiredGangs = 0;
    int32 requiredGangCars = 0;

    // ped and car groups 18 to 27: the gangs (unnamed)
    for (i = 0; i < NUM_GANGS; i++)
    {
        if (CPopCycle::m_pCurrZoneInfo->aGangStrengths[i])
            requiredGangs |= 1 << i;
    }

    if (CCheat::IsCheatActive(CCheat::GANGLAND_CHEAT))
        requiredGangs |= 0xff;

    CGangWars::TellStreamingWhichGangsAreNeeded(&requiredGangs);

    requiredGangCars = requiredGangs;

    if (requiredGangs != ms_loadedGangs || requiredGangCars != ms_loadedGangCars)
    {
        for (i = 0; i < NUM_GANGS; i++)
        {
            int32 mask = 1 << i;

            if ((requiredGangs & mask) && !(ms_loadedGangs & mask))
            {
                RequestModel(CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS,
                                                         CurrentGangMemberToLoad %
                                                             CPopulation::GetNumPedsInGroup(i + POPCYCLE_TYPEGROUPS,
                                                                                            POP_WORLD_ZONE_DEFAULT),
                                                         POP_WORLD_ZONE_DEFAULT),
                             STRFLAG_FORCE_LOAD);
                RequestModel(CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS,
                                                         (CurrentGangMemberToLoad + 1) %
                                                             CPopulation::GetNumPedsInGroup(i + POPCYCLE_TYPEGROUPS,
                                                                                            POP_WORLD_ZONE_DEFAULT),
                                                         POP_WORLD_ZONE_DEFAULT),
                             STRFLAG_FORCE_LOAD);
                ms_loadedGangs |= mask;
            }
            else if (!(requiredGangs & mask) && (ms_loadedGangs & mask))
            {
                for (Int32 C = 0; C < CPopulation::GetNumPedsInGroup(i + POPCYCLE_TYPEGROUPS, POP_WORLD_ZONE_DEFAULT);
                     C++)
                {
                    SetModelIsDeletable(
                        CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS, C, POP_WORLD_ZONE_DEFAULT));
                    SetModelTxdIsDeletable(
                        CPopulation::GetPedGroupPed(i + POPCYCLE_TYPEGROUPS, C, POP_WORLD_ZONE_DEFAULT));
                }
                ms_loadedGangs &= ~mask;
            }

            if (CPopulation::m_LoadedGangCars[i].CountMembers() >= 1)
                continue;

            if ((requiredGangCars & mask) && !(ms_loadedGangCars & mask))
            {
                Int32 RandomIndex =
                    CGeneral::GetRandomNumber() % CPopulation::GetNumCarsInGroup(i + POPCYCLE_TYPEGROUPS);
                Int32 MI = CPopulation::GetCarGroupCar(i + POPCYCLE_TYPEGROUPS, RandomIndex);
                if (!HasModelLoaded(MI))
                    RequestModel(MI, STRFLAG_FORCE_LOAD);
            }
            else if (!(requiredGangCars & mask) && (ms_loadedGangCars & mask))
            {
                CLoadedCarGroup TempList = CPopulation::m_LoadedGangCars[i];
                for (Int32 C = 0; C < TempList.CountMembers(); C++)
                {
                    Int32 ToBeRemovedMI = TempList.GetMember(C);
                    bool bStillNeeded = false;

                    for (Int32 A = 0; A < CPopulation::m_AppropriateLoadedCars.CountMembers(); A++)
                    {
                        if (ToBeRemovedMI == CPopulation::m_AppropriateLoadedCars.GetMember(A))
                            bStillNeeded = true;
                    }

                    for (Int32 GangLoop = 0; GangLoop < NUM_GANGS; GangLoop++)
                    {
                        if (GangLoop != i)
                        {
                            if (ms_loadedGangs & (1 << GangLoop))
                            {
                                for (Int32 K = 0; K < MAX_CARS_IN_CAR_GROUP; K++)
                                {
                                    if (!CPopulation::GetCarGroupCarIsEmpty(GangLoop + POPCYCLE_TYPEGROUPS, K))
                                    {
                                        if (CPopulation::GetCarGroupCar(GangLoop + POPCYCLE_TYPEGROUPS, K) ==
                                            ToBeRemovedMI)
                                            bStillNeeded = true;
                                    }
                                }
                            }
                        }
                    }

                    if (!bStillNeeded)
                    {
                        SetModelIsDeletable(ToBeRemovedMI);
                        SetModelTxdIsDeletable(ToBeRemovedMI);
                    }
                }
            }
        }

        ms_loadedGangCars = requiredGangCars;
    }
}

void CStreaming::ReclassifyLoadedCars()
{
    CLoadedCarGroup Temp1 = CPopulation::m_AppropriateLoadedCars;
    CLoadedCarGroup Temp2 = CPopulation::m_InAppropriateLoadedCars;

    CPopulation::m_AppropriateLoadedCars.Clear();
    CPopulation::m_InAppropriateLoadedCars.Clear();

    for (Int32 C = 0; C < Temp1.CountMembers(); C++)
    {
        Int32 MI = Temp1.GetMember(C);
        if (IsCarModelNeededInCurrentZone(MI))
            CPopulation::m_AppropriateLoadedCars.AddMember(MI);
        else
            CPopulation::m_InAppropriateLoadedCars.AddMember(MI);
    }

    for (Int32 C = 0; C < Temp2.CountMembers(); C++)
    {
        Int32 MI = Temp2.GetMember(C);
        if (IsCarModelNeededInCurrentZone(MI))
            CPopulation::m_AppropriateLoadedCars.AddMember(MI);
        else
            CPopulation::m_InAppropriateLoadedCars.AddMember(MI);
    }
}

// Equivalent: only the padding differs: a 2-byte lea ebx, [ebx] in the original, which no source gives
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
bool CStreaming::IsCarModelNeededInCurrentZone(Int32 MI)
{
    if (!CPopCycle::m_pCurrZoneInfo)
        return false;

    if (CCheat::IsCheatActive(CCheat::BEACHPARTY_CHEAT))
        return CPopulation::IsCarInCarGroup(POPCYCLE_GROUP_BEACHFOLK, MI);
    if (CCheat::IsCheatActive(CCheat::COUNTRYSIDEINVASION_CHEAT))
        return CPopulation::IsCarInCarGroup(POPCYCLE_GROUP_FARMERS, MI);
    if (CCheat::IsCheatActive(CCheat::ALLCARSARESHIT_CHEAT))
        return CPopulation::IsCarInCarGroup(POP_CAR_GROUP_CHEAP_CARS, MI);
    if (CCheat::IsCheatActive(CCheat::ALLCARSAREGREAT_CHEAT))
        return CPopulation::IsCarInCarGroup(POP_CAR_GROUP_GREAT_CARS, MI);
    if (CCheat::IsCheatActive(CCheat::NINJA_CHEAT))
        return CPopulation::IsCarInCarGroup(POP_CAR_GROUP_NINJA, MI);
    if (CCheat::IsCheatActive(CCheat::FUNHOUSE_CHEAT))
        return CPopulation::IsCarInCarGroup(POP_CAR_GROUP_FUNHOUSE, MI);

    for (Int32 PopGroup = 0; PopGroup < POPCYCLE_TYPEGROUPS; PopGroup++)
    {
        if (CPopCycle::m_nPercTypeGroup[CPopCycle::m_nCurrentTimeIndex][CPopCycle::m_nCurrentTimeOfWeek]
                                       [CPopCycle::m_pCurrZoneInfo->ZonePopulationType][PopGroup] > 0 &&
            CPopulation::IsCarInCarGroup(PopGroup, MI))
            return true;
    }

    for (Int32 Gang = 0; Gang < NUM_GANGS; Gang++)
    {
        if (CPopCycle::m_pCurrZoneInfo->aGangStrengths[Gang] > 0 && CPopulation::IsCarInCarGroup(Gang + POPCYCLE_TYPEGROUPS, MI))
            return true;
    }

    return false;
}

// Equivalent: only padding differs, which no source gives: the original's two loop-alignment leas are 8d 1b and 8d 09, where cl
// emits 8d 9b 00000000 and 8d 49 00, and the five bytes this saves sit after its ret as ff eb 99 eb 81. The cracked exe
// jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::RemoveCurrentZonesModels()
{
    int32 i;

    for (i = 0; i < MAX_PEDS_LOADED; i++)
    {
        if (ms_pedsLoaded[i] >= 0)
        {
            SetModelIsDeletable(ms_pedsLoaded[i]);
            SetModelTxdIsDeletable(ms_pedsLoaded[i]);
            ms_pedsLoaded[i] = -1;
        }
    }
    ms_numPedsLoaded = 0;

    RequestModel(MODEL_MALE01, STRFLAG_DONTDELETE);

    for (i = 0; i < NUM_GANGS; i++)
    {
        for (Int32 C = 0; C < 5; C++)
        {
            if (!CPopulation::GetPedGroupPedIsEmpty(i + POPCYCLE_TYPEGROUPS, C, POP_WORLD_ZONE_DEFAULT))
            {
                SetModelIsDeletable(
                    CPopulation::m_PedGroups[CPopulation::m_TranslationArray[i + POPCYCLE_TYPEGROUPS][0]][C]);
                SetModelTxdIsDeletable(
                    CPopulation::m_PedGroups[CPopulation::m_TranslationArray[i + POPCYCLE_TYPEGROUPS][0]][C]);
            }
        }
    }

    ms_currentZoneType = -1;
    ms_loadedGangs = 0;
    ms_loadedGangCars = 0;
}

bool CStreaming::RemoveLoadedZoneModel()
{
    Int32 i, MI;

    if (ms_currentZoneType == -1)
        return false;

    if (CCheat::IsPopulationCheatActive())
        return false;

    for (i = 0; i < MAX_PEDS_LOADED; i++)
    {
        MI = ms_pedsLoaded[i];
        if (MI >= 0)
        {
            if (HasModelLoaded(MI) &&
                !ms_aInfoForModel[MI].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED) &&
                CModelInfo::GetModelInfo(MI)->GetNumRefs() == 0)
            {
                RemoveModel(MI);
                return true;
            }
        }
    }

    return false;
}

void CStreaming::RemoveInappropriatePedModels()
{
    if (CPopCycle::m_pCurrZoneInfo)
    {
        for (Int32 i = 0; i < MAX_PEDS_LOADED; i++)
        {
            if (ms_pedsLoaded[i] >= 0 && !CPopCycle::IsPedAppropriateForCurrentZone(ms_pedsLoaded[i]))
            {
                SetModelIsDeletable(ms_pedsLoaded[i]);
                SetModelTxdIsDeletable(ms_pedsLoaded[i]);
                ms_pedsLoaded[i] = -1;
                ms_numPedsLoaded--;
            }
        }
    }
    else
    {
        for (Int32 i = 0; i < MAX_PEDS_LOADED; i++)
        {
            if (ms_pedsLoaded[i] >= 0)
            {
                SetModelIsDeletable(ms_pedsLoaded[i]);
                SetModelTxdIsDeletable(ms_pedsLoaded[i]);
                ms_pedsLoaded[i] = -1;
            }
        }
        ms_numPedsLoaded = 0;
    }
}

void CStreaming::RequestSpecialChar(int32 index, const char *pName, int32 flags)
{
    RequestSpecialModel(index + MODEL_SPECIAL01, pName, flags);
}

bool CStreaming::HasSpecialCharLoaded(int32 index)
{
    return HasModelLoaded(index + MODEL_SPECIAL01);
}

void CStreaming::SetSpecialCharIsDeletable(int32 index)
{
    SetModelIsDeletable(index + MODEL_SPECIAL01);
}

void CStreaming::SetMissionDoesntRequireSpecialChar(int32 index)
{
    SetMissionDoesntRequireModel(index + MODEL_SPECIAL01);
}

void CStreaming::LoadInitialVehicles()
{
}

void CStreaming::LoadZoneVehicle(const CVector &posn)
{
    if (CPopCycle::m_pCurrZoneInfo == NULL)
        return;
    CZoneInfo *pCurrZoneInfo;
    int32 CarModel;

    pCurrZoneInfo = CTheZones::GetZoneInfo(&posn, NULL);
    CarModel = CCarCtrl::ChooseCarModelToLoad(CPopCycle::PickARandomGroupOfOtherPeds());
    if (CarModel >= 0)
    {
        RequestModel(CarModel, STRFLAG_FORCE_LOAD);
    }
}

// Equivalent: only the encoding of one instruction differs, which no source gives: the original's cmp cl, al at 40b5b0 is 38 c1,
// where cl emits 3a c8. The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::StreamOneNewCar()
{
    Int32 MI = -1;

    if (!CPopCycle::m_pCurrZoneInfo)
        return;

    if (CCheat::IsCheatActive(CCheat::BEACHPARTY_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POPCYCLE_GROUP_BEACHFOLK);
    else if (CCheat::IsCheatActive(CCheat::COUNTRYSIDEINVASION_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POPCYCLE_GROUP_FARMERS);
    else if (CCheat::IsCheatActive(CCheat::ALLCARSARESHIT_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POP_CAR_GROUP_CHEAP_CARS);
    else if (CCheat::IsCheatActive(CCheat::ALLCARSAREGREAT_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POP_CAR_GROUP_GREAT_CARS);
    else if (CCheat::IsCheatActive(CCheat::NINJA_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POP_CAR_GROUP_NINJA);
    else if (CCheat::IsCheatActive(CCheat::FUNHOUSE_CHEAT))
        MI = CCarCtrl::ChooseCarModelToLoad(POP_CAR_GROUP_FUNHOUSE);
    else
    {
        if (m_bBoatsNeeded)
        {
            if (CPopulation::m_LoadedBoats.CountMembers() < 2 ||
                (CPopulation::m_LoadedBoats.CountMembers() <= 2 && (CGeneral::GetRandomNumber() & 7) == 3))
            {
                MI = CCarCtrl::ChooseCarModelToLoad(POP_CAR_GROUP_BOATS);
            }
        }

        if (MI < 0)
        {
            static UInt32 LastLoadedTaxi;
            Int32 TaxiToLoad = -1;

            // the taxis (models 420 and 438, unnamed)
            if (!HasModelLoaded(MODEL_TAXI) && !HasModelLoaded(MODEL_CABBIE))
            {
                if (LastLoadedTaxi == MODEL_TAXI)
                {
                    if (IsCarModelNeededInCurrentZone(MODEL_CABBIE))
                        TaxiToLoad = MODEL_CABBIE;
                    else if (IsCarModelNeededInCurrentZone(MODEL_TAXI))
                        TaxiToLoad = MODEL_TAXI;
                }
                else
                {
                    if (IsCarModelNeededInCurrentZone(MODEL_TAXI))
                        TaxiToLoad = MODEL_TAXI;
                    else if (IsCarModelNeededInCurrentZone(MODEL_CABBIE))
                        TaxiToLoad = MODEL_CABBIE;
                }

                if (TaxiToLoad != -1)
                {
                    MI = TaxiToLoad;
                    LastLoadedTaxi = TaxiToLoad;
                }
            }

            if (MI < 0)
            {
                Int32 Group = CPopCycle::PickARandomGroupOfOtherPeds();
                MI = CCarCtrl::ChooseCarModelToLoad(Group);
            }
        }
    }

    if (MI >= 0)
    {
        RequestModel(MI, STRFLAG_FORCE_LOAD);
        CPopulation::LoadSpecificDriverModelsForCar(MI);
    }
}

bool CStreaming::PlayerIsFlyingFast()
{
    CVehicle *pVeh = FindPlayerVehicle();

    if (pVeh)
    {
        if (pVeh->GetVehicleType() == VEHICLE_TYPE_PLANE ||
            (pVeh->GetVehicleType() == VEHICLE_TYPE_HELI && pVeh->GetMoveSpeed().Magnitude2D() > 0.1f))
            return true;
    }
    return false;
}

void CStreaming::StreamVehiclesAndPeds_Always(const CVector &posn)
{
    if (PlayerIsFlyingFast())
        return;

    // PC: `!(CTimer::m_FrameCounter & 63)`, every 64th frame (#5709)
    if (CTimer::IsNewStep(STREAMING_NEW_CAR_CHECK_PERIOD))
    {
        if (CPopulation::m_AppropriateLoadedCars.CountMembers() < 3)
            StreamOneNewCar();
    }

    StreamZoneModels_Gangs(posn);

    static Int32 LoadCarPopType;
    if (CPopCycle::m_pCurrZoneInfo && CPopCycle::m_pCurrZoneInfo->ZonePopulationType != LoadCarPopType)
    {
        ReclassifyLoadedCars();
        LoadCarPopType = CPopCycle::m_pCurrZoneInfo->ZonePopulationType;
    }
}

void CStreaming::StreamVehiclesAndPeds()
{
    static int32 timeBeforeNextLoad;
    // unused; libGTASA's DWARF lists it with the statics (its DIE before the located locals, no location)
    static int32 modelQualityClass;
    int32 time;

    // models (unnamed): 427 enforcer, 285 swat, 490 fbi rancher, 286 fbi, 432 rhino, 433 barracks, 287 army,
    // 497 police maverick, 488 news chopper; ped group 28: the dealers
    StreamCopModels(CTheZones::GetLevelPlayerIsIn());

    if (FindPlayerWanted()->AreSwatRequired())
    {
        RequestModel(MODEL_ENFORCER, STRFLAG_DONTDELETE);
        RequestModel(MODEL_SWAT, STRFLAG_DONTDELETE);
    }
    else
    {
        SetModelIsDeletable(MODEL_ENFORCER);
        if (!HasModelLoaded(MODEL_ENFORCER))
        {
            SetModelIsDeletable(MODEL_SWAT);
        }
    }

    if (FindPlayerWanted()->AreFbiRequired())
    {
        RequestModel(MODEL_FBIRANCH, STRFLAG_DONTDELETE);
        RequestModel(MODEL_FBI, STRFLAG_DONTDELETE);
    }
    else
    {
        SetModelIsDeletable(MODEL_FBIRANCH);
        if (!HasModelLoaded(MODEL_FBIRANCH))
        {
            SetModelIsDeletable(MODEL_FBI);
        }
    }

    if (FindPlayerWanted()->AreArmyRequired())
    {
        RequestModel(MODEL_RHINO, STRFLAG_DONTDELETE);
        RequestModel(MODEL_BARRACKS, STRFLAG_DONTDELETE);
        RequestModel(MODEL_ARMY, STRFLAG_DONTDELETE);
    }
    else
    {
        SetModelIsDeletable(MODEL_BARRACKS);
        SetModelIsDeletable(MODEL_RHINO);
        if (!HasModelLoaded(MODEL_BARRACKS) && !HasModelLoaded(MODEL_RHINO))
        {
            SetModelIsDeletable(MODEL_ARMY);
        }
    }

    if (FindPlayerWanted()->NumOfHelisRequired() > 0)
    {
        RequestModel(MODEL_POLMAV, STRFLAG_DONTDELETE);
        if (FindPlayerWanted()->NumOfHelisRequired() > 1 && CWanted::bUseNewsHeliInAdditionToPolice)
            RequestModel(MODEL_VCNMAV, STRFLAG_DONTDELETE);
        else
        {
            SetModelIsDeletable(MODEL_VCNMAV);
        }
    }
    else
    {
        SetModelIsDeletable(MODEL_VCNMAV);
        SetModelIsDeletable(MODEL_POLMAV);
    }

    Int32 WhichDealer = -1;
    if (CPopCycle::ShouldDealerBeStreamedIn())
    {
        if (CWeather::WeatherRegion == WEATHERREGION_SF)
            WhichDealer = 3;
        else if (CPopCycle::m_pCurrZoneInfo)
        {
            if (CPopCycle::m_pCurrZoneInfo->ZonePopulationRace & POPRACE_B)
                WhichDealer = 0;
            else if (CPopCycle::m_pCurrZoneInfo->ZonePopulationRace & POPRACE_W)
                WhichDealer = 1;
            else
                WhichDealer = 2;
        }
    }

    for (Int32 C = 0; C < CPopulation::GetNumPedsInGroup(POP_PED_GROUP_DEALERS, POP_WORLD_ZONE_DEFAULT); C++)
    {
        if (C == WhichDealer)
            RequestModel(CPopulation::GetPedGroupPed(POP_PED_GROUP_DEALERS, C, POP_WORLD_ZONE_DEFAULT),
                         STRFLAG_DONTDELETE);
        else
        {
            SetModelIsDeletable(CPopulation::GetPedGroupPed(POP_PED_GROUP_DEALERS, C, POP_WORLD_ZONE_DEFAULT));
        }
    }

    // the next car: PC tried, or counted one down, every frame; here every 40 ms step (#5709)
    Int32 frames = StreamingFramesElapsed();
    if (frames != 0 && timeBeforeNextLoad < 0)
    {
        if (ms_vehiclesLoaded.CountMembers() <= desiredNumVehiclesLoaded && CPopCycle::m_pCurrZoneInfo)
        {
            StreamOneNewCar();
            timeBeforeNextLoad = 350;
        }
    }
    else
        timeBeforeNextLoad -= frames;

    if (m_bStreamHarvesterModelsThisFrame)
    {
        RequestModel(MI_HARVESTERBODYPART1, STRFLAG_DONTDELETE);
        RequestModel(MI_HARVESTERBODYPART2, STRFLAG_DONTDELETE);
        RequestModel(MI_HARVESTERBODYPART3, STRFLAG_DONTDELETE);
        RequestModel(MI_HARVESTERBODYPART4, STRFLAG_DONTDELETE);
        m_bHarvesterModelsRequested = true;
    }
    else
    {
        if (m_bHarvesterModelsRequested)
        {
            RemoveModel(MI_HARVESTERBODYPART1);
            RemoveModel(MI_HARVESTERBODYPART2);
            RemoveModel(MI_HARVESTERBODYPART3);
            RemoveModel(MI_HARVESTERBODYPART4);
            m_bHarvesterModelsRequested = false;
        }
    }
    m_bStreamHarvesterModelsThisFrame = false;
}

void CStreaming::PossiblyStreamCarOutAfterCreation(Int32 MI)
{
    CVehicleModelInfo *pModelInfo = (CVehicleModelInfo *)CModelInfo::GetModelInfo(MI);

    if (pModelInfo->GetFlag(VEHICLE_MODINFO_FLAGS_STREAM_OUT_QUICKLY))
    {
        if (CGeneral::GetRandomNumber() & 1)
            SetModelIsDeletable(MI);
    }
}

bool CStreaming::WeAreTryingToPhaseVehicleOut(Int32 MI)
{
    return ms_aInfoForModel[MI].GetStatus() == STRINFO_LOADED &&
           (ms_aInfoForModel[MI].m_nextIndex >= 0 || ms_aInfoForModel[MI].m_prevIndex >= 0);
}

void CStreaming::ClearSlots(Int32 SlotsToClear)
{
    for (Int32 C = 0; C < SlotsToClear; C++)
    {
        if (ms_pedsLoaded[C] >= 0)
        {
            SetModelIsDeletable(ms_pedsLoaded[C]);
            SetModelTxdIsDeletable(ms_pedsLoaded[C]);
            ms_pedsLoaded[C] = -1;
            ms_numPedsLoaded--;
        }
    }
}

void CStreaming::StreamPedsForInterior(Int32 InteriorType)
{
    // ped groups 29 to 32: the shop keepers, office workers, husbands and wives (unnamed)
    switch (InteriorType)
    {
    case 0:
    {
        Int32 IndexHusband =
            CGeneral::GetRandomNumber() %
            CPopulation::GetNumPedsInGroup(POP_PED_GROUP_HUSBANDS, POP_WORLD_ZONE_DEFAULT);
        Int32 IndexWife = IndexHusband - CGeneral::GetRandomNumberInRange(-3, 3);
        IndexWife = MAX(0, IndexWife);
        IndexWife = MIN(CPopulation::GetNumPedsInGroup(POP_PED_GROUP_WIVES, POP_WORLD_ZONE_DEFAULT) - 1, IndexWife);
        Int32 HusbandMI =
            CPopulation::GetPedGroupPed(POP_PED_GROUP_HUSBANDS, IndexHusband, CPopulation::CurrentWorldZone);
        Int32 WifeMI = CPopulation::GetPedGroupPed(POP_PED_GROUP_WIVES, IndexWife, CPopulation::CurrentWorldZone);

        ClearSlots(2);

        RequestModel(HusbandMI, STRFLAG_FORCE_LOAD);
        ms_pedsLoaded[0] = HusbandMI;
        ms_numPedsLoaded++;

        RequestModel(WifeMI, STRFLAG_FORCE_LOAD);
        ms_pedsLoaded[1] = WifeMI;
        ms_numPedsLoaded++;
        break;
    }
    case 1:
    {
        Int32 IndexShopKeeper =
            CGeneral::GetRandomNumber() %
            CPopulation::GetNumPedsInGroup(POP_PED_GROUP_SHOPKEEPERS, POP_WORLD_ZONE_DEFAULT);
        Int32 ShopKeeperMI =
            CPopulation::GetPedGroupPed(POP_PED_GROUP_SHOPKEEPERS, IndexShopKeeper, CPopulation::CurrentWorldZone);

        ClearSlots(1);

        RequestModel(ShopKeeperMI, STRFLAG_FORCE_LOAD);
        ms_pedsLoaded[0] = ShopKeeperMI;
        ms_numPedsLoaded++;
        break;
    }
    case 2:
    {
        ClearSlots(MAX_PEDS_LOADED);

        Int32 RandomIndex =
            CGeneral::GetRandomNumberInRange(0, CPopulation::GetNumPedsInGroup(POP_PED_GROUP_OFFICE_WORKERS,
                                                                               POP_WORLD_ZONE_DEFAULT));
        for (Int32 C = 0; C < MAX_PEDS_LOADED; C++)
        {
            Int32 OfficeWorkerMI = CPopulation::GetPedGroupPed(
                POP_PED_GROUP_OFFICE_WORKERS,
                (RandomIndex + C) %
                    CPopulation::GetNumPedsInGroup(POP_PED_GROUP_OFFICE_WORKERS, POP_WORLD_ZONE_DEFAULT),
                CPopulation::CurrentWorldZone);
            RequestModel(OfficeWorkerMI, STRFLAG_FORCE_LOAD);
            ms_pedsLoaded[C] = OfficeWorkerMI;
            ms_numPedsLoaded++;
        }
        break;
    }
    }
}

Int32 CStreaming::FindMIPedSlotForInterior(Int32 Slot)
{
    for (Int32 C = 0; C < MAX_PEDS_LOADED; C++)
    {
        Int32 MI = ms_pedsLoaded[(Slot + C) % MAX_PEDS_LOADED];
        if (MI >= 0 && HasModelLoaded(MI))
            return MI;
    }
    return MODEL_MALE01;
}

bool CStreaming::AddToLoadedVehiclesList(Int32 MI)
{
    ((CVehicleModelInfo *)CModelInfo::GetModelInfo(MI))->ResetNumTimesUsed();

    if (CPopulation::IsCarInCarGroup(POP_CAR_GROUP_BOATS, MI))
        CPopulation::m_LoadedBoats.AddMember(MI);
    else
    {
        if (IsCarModelNeededInCurrentZone(MI))
            CPopulation::m_AppropriateLoadedCars.AddMember(MI);
        else
            CPopulation::m_InAppropriateLoadedCars.AddMember(MI);
    }

    for (Int32 Gang = 0; Gang < NUM_GANGS; Gang++)
    {
        if (CPopulation::IsCarInCarGroup(Gang + POPCYCLE_TYPEGROUPS, MI))
            CPopulation::m_LoadedGangCars[Gang].AddMember(MI);
    }

    ms_vehiclesLoaded.AddMember(MI);
    return true;
}

// Equivalent: only encodings and padding differ, which no source gives: the original's loop-alignment lea is 8d 09 where cl
// emits 8d 49 00, its [esi + edi] loads swap base and index (8b 04 3e, where cl emits 8b 04 37), and the byte this saves
// sits after its ret. The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::StreamPedsIntoRandomSlots(Int32 *pMI)
{
    for (Int32 C = 0; C < MAX_PEDS_LOADED; C++)
    {
        if (pMI[C] >= 0)
        {
            if (ms_pedsLoaded[C] >= 0)
            {
                SetModelIsDeletable(ms_pedsLoaded[C]);
                SetModelTxdIsDeletable(ms_pedsLoaded[C]);
                ms_pedsLoaded[C] = -1;
                ms_numPedsLoaded--;
            }
            RequestModel(pMI[C], STRFLAG_FORCE_LOAD);
            ms_pedsLoaded[C] = pMI[C];
            ms_numPedsLoaded++;
        }
        else if (pMI[C] == -2)
        {
            if (ms_pedsLoaded[C] >= 0)
            {
                SetModelIsDeletable(ms_pedsLoaded[C]);
                SetModelTxdIsDeletable(ms_pedsLoaded[C]);
                ms_pedsLoaded[C] = -1;
                ms_numPedsLoaded--;
            }
        }
    }
}

void CStreaming::RemoveDodgyPedsFromRandomSlots()
{
    for (Int32 i = 0; i < MAX_PEDS_LOADED; i++)
    {
        switch (ms_pedsLoaded[i])
        {
        case MODEL_VWFYST1:
        case MODEL_VBFYST2:
        case MODEL_VHFYST3:
        case MODEL_SBFYSTR:
        case MODEL_SWFYSTR:
            SetModelIsDeletable(ms_pedsLoaded[i]);
            SetModelTxdIsDeletable(ms_pedsLoaded[i]);
            ms_pedsLoaded[i] = -1;
            ms_numPedsLoaded--;
            break;
        }
    }
}

bool CStreaming::CarIsCandateForRemoval(Int32 MI)
{
    return CModelInfo::GetModelInfo(MI)->GetNumRefs() == 0 &&
           !ms_aInfoForModel[MI].IsFlagSet(STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED) && HasModelLoaded(MI);
}

bool CStreaming::RemoveLoadedVehicle()
{
    for (Int32 C = 0; C < CPopulation::m_InAppropriateLoadedCars.CountMembers(); C++)
    {
        Int32 MI = CPopulation::m_InAppropriateLoadedCars.GetMember(C);
        if (CarIsCandateForRemoval(MI))
        {
            RemoveModel(MI);
            return true;
        }
    }

    Int32 NumBoatsWanted = 0;
    if (m_bBoatsNeeded)
        NumBoatsWanted = 2;

    if (CPopulation::m_LoadedBoats.CountMembers() > NumBoatsWanted)
    {
        for (Int32 C = 0; C < CPopulation::m_LoadedBoats.CountMembers(); C++)
        {
            Int32 MI = CPopulation::m_LoadedBoats.GetMember(C);
            if (CarIsCandateForRemoval(MI))
            {
                RemoveModel(MI);
                return true;
            }
        }
    }

    CLoadedCarGroup Temp = CPopulation::m_AppropriateLoadedCars;
    Temp.SortBasedOnUsage();
    for (Int32 C = 0; C < Temp.CountMembers(); C++)
    {
        Int32 MI = Temp.GetMember(C);
        if (CarIsCandateForRemoval(MI))
        {
            RemoveModel(MI);
            return true;
        }
    }

    return false;
}

// Equivalent: only the padding differs: a 3-byte lea esp, [esp] in the original, which no source gives
// The cracked exe jumps into .HOODLUM at this function's start, so the protection rewrote these bytes
void CStreaming::RemoveCarModel(Int32 modelId)
{
    CPopulation::m_AppropriateLoadedCars.RemoveMember(modelId);
    CPopulation::m_InAppropriateLoadedCars.RemoveMember(modelId);
    CPopulation::m_LoadedBoats.RemoveMember(modelId);
    for (Int32 C = 0; C < NUM_LOADED_GANG_CAR_GROUPS; C++)
        CPopulation::m_LoadedGangCars[C].RemoveMember(modelId);
    ms_vehiclesLoaded.RemoveMember(modelId);
    CPopulation::RemoveSpecificDriverModelsForCar(modelId);
}

int32 CStreaming::GetGta3ImageIndex()
{
    return gGta3ImageIndex;
}
