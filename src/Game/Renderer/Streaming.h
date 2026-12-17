// Partial: declarations are added as decompiled units need them.
#pragma once

#include "../Core/dma.h"
#include "../Templates/LinkList.h"
#ifdef PLATFORM_3DS
#include "memory_3ds.h"
#endif

class CDirectory;
class CEntity;
class CLoadedCarGroup;
class CPtrList;
struct CStreamingFile;
class CStreamingInfo;
class CVector;

// CStreamingInfo's flags
enum
{
    STRFLAG_ONHARDDRIVE = 0x1,
    STRFLAG_DONTDELETE = 0x2,
    STRFLAG_MISSION_REQUIRED = 0x4,
    STRFLAG_FORCE_LOAD = 0x8,
    STRFLAG_PRIORITY_LOAD = 0x10,
    STRFLAG_LOADSCENE = 0x20,
    STRFLAG_READFROMHD = 0x40,
    STRFLAG_CPU_TEXTURE = 0x80,
};

#define RESOURCE_ID_TXD 20000
#define RESOURCE_ID_COL 25000
#define RESOURCE_ID_IPL 25255
#define RESOURCE_ID_DAT 25511
#define RESOURCE_ID_IFP 25575
#define RESOURCE_ID_RRR 25755
#define RESOURCE_ID_SCM 26230
#define RESOURCE_ID_LISTS 26312
#define NUM_RESOURCE_IDS 26316
#define NUM_STREAMED_SCRIPTS (RESOURCE_ID_LISTS - RESOURCE_ID_SCM)  // Android's

// the streaming channels (CdStream's first two) and the models one channel's read can hold. Real names unknown:
// Android has the literals
#define NUM_STREAMING_CHANNELS 2  // real name unknown
#define NUM_STREAMING_CHANNEL_MODELS 16  // real name unknown
// the image files CStreaming can read (ms_files: gta3.img, gta_int.img and the ones the data files add), and the peds
// it keeps streamed in for the zone (ms_pedsLoaded). Real names unknown: Android has the literals
#define NUM_STREAMING_FILES 8  // real name unknown
#define MAX_PEDS_LOADED 8  // real name unknown
// the image start offsets and sizes CStreaming keeps (ms_imageOffsets, ms_imageSizes)
#define NUM_STREAMING_IMAGES 6  // real name unknown
// what CStreaming::Init2 sets up (Android has the literals): ms_pExtraObjectsDir's entries, the memory streaming may use
// and the vehicles it keeps loaded, and ms_rwObjectInstances' links. PC's Init2 runs after CStreaming::ReadIniFile, so
// it overwrote stream.ini's memory and vehicles lines (13500 KB and 12) with these: those lines never took effect on PC
// (#5708, smeas1's log). STREAMING_DEFAULT_MEMORY and STREAMING_DEFAULT_VEHICLES_LOADED are PC's values, now the least
// CStreaming::ChooseMemoryBudget takes: the budget is sa.ini's StreamingMemoryMB (streaming.cpp)
#define EXTRA_OBJECTS_DIR_SIZE 550  // real name unknown
#ifdef PLATFORM_3DS
#define STREAMING_DEFAULT_MEMORY PortMemoryStreamingBudget()
#else
#define STREAMING_DEFAULT_MEMORY (50 * 1024 * 1024)  // real name unknown
#endif
#define STREAMING_DEFAULT_VEHICLES_LOADED 22  // real name unknown
// Fix from SilentPatch (MIT, by Silent): 1000 is too few. Looking down from high up with a high draw distance, more
// than 1000 buildings and objects can be in view, and when the list is full CStreaming::AddEntity deletes the RW object
// of one not being rendered at that moment to make room, so the world flickered as objects in view lost theirs and got
// them back. SilentPatch made it 1250, which was still full in every moving run at draw distance 1.8, with 840 to
// 5970 forced deletes a run: it limited the world before the streaming memory did. With the list unbounded, the low
// flight and the drive over LS used at most 3190 links, at every budget from 128 MB up (#5708, smem1's
// measurements), so this is about twice that. A link is three pointers: 144 KB on the 64-bit builds.
// #5729: 16000 (384 KB on the 64-bit builds): with DrawDistanceToFog the 60 m/s drive over LS filled the 6000
#ifdef PLATFORM_3DS
#define NUM_RW_OBJECT_INSTANCES 1250
#else
#define NUM_RW_OBJECT_INSTANCES 16000
#endif

// CStreamingInfo::m_status: the DWARF's anonymous enum of Streaming.h
enum
{
    STRINFO_NOTLOADED,
    STRINFO_LOADED,
    STRINFO_LOADREQUESTED,
    STRINFO_LOADING,
    STRINFO_LOADING_LARGEFILE,
};

// 0x14 bytes: LoadEverythingBecauseCutsceneDeletedAllOfIt indexes ms_aInfoForModel with that stride, and reads m_flags at 6
class CStreamingInfo
{
    int16 m_nextIndex;
    int16 m_prevIndex;
    int16 m_nextModelOnCd;
    uint8 m_flags;
    uint8 m_image;
    uint32 m_cdPosn;
    uint32 m_cdSize;
    uint8 m_status;
    static CStreamingInfo *ms_pArrayBase;
    friend class CStreaming;
public:
    void Init();
    int32 GetStatus() { return m_status; }
    // streaming.cpp's: it keeps CStreaming's counts of the requested and loading models that use each TXD and anim
    // file up to date (#5708). PC's was the assignment alone
    void SetStatus(int32 status);
    void ClearFlags() { m_flags = 0; }
    uint8 GetFlags() { return m_flags; }
    void ClearFlag(int32 flag) { m_flags &= ~flag; }
    void SetFlag(int32 flag) { m_flags |= flag; }
    uint8 IsFlagSet(int32 flag) { return m_flags & flag; }
    void AddToList(CStreamingInfo *pListHead);
    void RemoveFromList();
    CStreamingInfo *GetNext();
    CStreamingInfo *GetPrev();
    // Android's and libGTASA's SetNext and SetPrev declarations are left out: PC has neither (streaming.cpp's note), a
    // count payment for Timer.h's GetDebugTimer (#3751, pch7)
    bool InList();
    uint32 GetCdPosn();
    uint32 GetCdSize();
    bool GetCdPosnAndSize(uint32 &posn, uint32 &size);
    void SetCdPosnAndSize(uint32 posn, uint32 size);
    int16 GetNextModelOnCd() { return m_nextModelOnCd; }
    void SetNextModelOnCd(int16 next) { m_nextModelOnCd = next; }
    void SetCdImage(int32 image) { m_image = image; }
#ifdef PLATFORM_3DS
    int32 GetCdImage() const { return m_image; }
#endif
    static void SetArrayBase(CStreamingInfo *pBase) { ms_pArrayBase = pBase; }
};

struct CStreamingFile
{
    char m_name[40];  // #4452: a streaming file's name, as Android has it
    bool m_bRegister;
    int32 m_lsn;
};

class CStreaming
{
    // ms_files is private in libGTASA's DWARF, which has no friend records: CStreamingInfo::GetCdPosn and
    // GetCdPosnAndSize read it directly, and Android's Streaming.h makes CStreamingInfo a friend
    friend class CStreamingInfo;
public:
    enum Status
    {
        STATUS_IDLE,
        STATUS_LOADING,
        STATUS_LOADING_LARGEFILE,
        STATUS_ERROR,
    };
    struct StreamChannel
    {
        int32 currentLoading[NUM_STREAMING_CHANNEL_MODELS];
        int32 bufferOffset[NUM_STREAMING_CHANNEL_MODELS];
        CStreaming::Status status;
        int32 loadTime;
        int32 loadStart;
        int32 loadSize;
        int32 attempts;
        int32 error;
    };
    static void Init();
    static void Init2();
    static void ReadIniFile();
    static void ReInit();
    static void Update();
    static bool IsInitialised();
    static void InitImageList();
    static int32 AddImageToList(const char *pImageName, bool bRegisterFiles);
    static void UpdateForAnimViewer();
    static void Shutdown();
    static void DisableStreaming() { ms_disableStreaming = true; }
    static void EnableStreaming() { ms_disableStreaming = false; }
    static bool IsStreamingDisabled() { return ms_disableStreaming; }
    static bool HasModelLoaded(int32 index) { return ms_aInfoForModel[index].GetStatus() == STRINFO_LOADED; }
    static uint32 GetModelFlags(int32 index) { return ms_aInfoForModel[index].GetFlags(); }
    static bool IsObjectInCdImage(int32 index);
    static int32 GetNumberModelsRequested() { return ms_numModelsRequested; }
    // Android's and libGTASA's GetMemoryUsed declaration (Streaming.h:273) is left out: no file defines it and PC has
    // no copy (it pays for CLightFxs in specialfx.h, its home, cs2)
    static void ClearFlagForAll(uint32 flag);
    static char *GetStreamingBuffer() { return ms_pStreamingBuffer[0]; }
    // PC's returns the size in bytes, the shift that Android's ClothesBuilder.cpp writes after the call: its copy
    // (5a4120, in ClothesBuilder.cpp's run) is mov eax, [ms_streamingBufferSize] / shl eax, 0Ch
    static int32 GetStreamingBufferSize() { return ms_streamingBufferSize << 12; }
    static bool IsVeryBusy();
    static void DeleteFarAwayRwObjects(const CVector &posn);
    static void DeleteAllRwObjects();
    static void DeleteRwObjectsAfterDeath(const CVector &posn);
    static void AddModelsToRequestList(const CVector &posn, uint32 reqFlag);
    static void AddLodsToRequestList(const CVector &posn, uint32 reqFlag);
    static void InstanceLoadedModels(const CVector &posn);
    static void RequestModel(int32 index, int32 flags);
    static void RemoveModel(int32 index);
    static void RemoveAllUnusedModels();
    static void RemoveUnusedModelsInLoadedList();
    static void LoadAllRequestedModels(bool bPriorityRequestsOnly);
    static void LoadRequestedModels();
    static void RequestFilesInChannel(int32 ch);
    static void FlushChannels();
    static void FlushRequestList();
    static void LoadScene(const CVector &posn);
    static void LoadSceneCollision(const CVector &posn);
    static void SetModelIsDeletable(int32 index);
    static void SetModelTxdIsDeletable(int32 index);
    static void SetMissionDoesntRequireModel(int32 index);
    static void RequestSpecialModel(int32 index, const char *pName, int32 flags);
    static void RequestPlayerSection(int32 index, const char *pName, int32 flags);
    static void RequestFile(int32 index, int32 posn, int32 size, int32 image, int32 flags);
    static void MakeSpaceFor(int32 bytes);
    static void ImGonnaUseStreamingMemory();
    static void IHaveUsedStreamingMemory();
    static void UpdateMemoryUsed();
    static void RemoveBigBuildings();
    static void RequestBigBuildings(const CVector &posn);
    static void RemoveBuildingsNotInArea(int32 area);
    static void RequestAllModels();
    static void RequestModelStream(int32 ch);
    static void PurgeRequestList();
    static int32 GetDefaultCopModel();
    static int32 GetDefaultCopCarModel(Bool bNoBikes);
    static void StreamCopModels(int32 level);
    static void DisableCopBikes(bool disable);
    static int32 GetDefaultMedicModel();
    static int32 GetDefaultAmbulanceModel();
    static int32 GetDefaultFiremanModel();
    static int32 GetDefaultFireEngineModel();
    static int32 GetDefaultCabDriverModel();
    static bool StreamAmbulanceAndMedic(bool bInMemory);
    static bool StreamFireEngineAndFireman(bool bInMemory);
    static void StreamZoneModels(const CVector &posn);
    static void StreamZoneModels_Gangs(const CVector &posn);
    static void LoadInitialPeds();
    static void RemoveInappropriatePedModels();
    static void RequestSpecialChar(int32 index, const char *pName, int32 flags);
    static bool HasSpecialCharLoaded(int32 index);
    static void SetSpecialCharIsDeletable(int32 index);
    static void SetMissionDoesntRequireSpecialChar(int32 index);
    static void ReclassifyLoadedCars();
    static bool IsCarModelNeededInCurrentZone(Int32 MI);
    static void RemoveCurrentZonesModels();
    static bool RemoveLoadedZoneModel();
    static void StreamPedsIntoRandomSlots(Int32 *pMI);
    static void RemoveDodgyPedsFromRandomSlots();
    static void LoadInitialVehicles();
    static void LoadZoneVehicle(const CVector &posn);
    static bool CarIsCandateForRemoval(Int32 MI);
    static bool RemoveLoadedVehicle();
    static void RemoveCarModel(Int32 modelId);
    static void SetLoadVehiclesInLoadScene(bool bLoad);
    static void LoadInitialWeapons();
    // The txd pair. libGTASA's Streaming.h has eight lines with no declaration between LoadInitialWeapons (:363) and
    // RequestCollisionModels (:372), just where the groups' resource-id order (COL, IPL, DAT, IFP, SCM below) puts
    // the txds' group, which mobile, streaming no txds, has no use for. PC has both copies (407100, 40c180), each
    // ahead of its IFP sibling's (407120, 40c1a0). RequestTxd's body is streaming.cpp's: cl inlines a precompiled body
    // into RequestModel, which calls the copy, and streaming.cpp's .bss needs Streaming.h precompiled (pch2, #3258)
    static void RequestTxd(int32 index, int32 flags); // real name unknown: named as the groups below (was 407100)
    static void RemoveTxd(int32 index) { RemoveModel(index + RESOURCE_ID_TXD); } // real name unknown: as RequestTxd
    static void RequestCollisionModels(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_COL, flags); }
    static void RemoveCollisionModels(int32 index) { RemoveModel(index + RESOURCE_ID_COL); }
    static uint32 GetCollisionFlags(int32 index) { return GetModelFlags(index + RESOURCE_ID_COL); }
    static void RequestIpl(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_IPL, flags); }
    static void RemoveIpl(int32 index) { RemoveModel(index + RESOURCE_ID_IPL); }
    static uint32 GetIplFlags(int32 index) { return GetModelFlags(index + RESOURCE_ID_IPL); }
    static void RequestPathRegion(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_DAT, flags); }
    // FAKEMATCH (#4382): the `0 ?` arm is an invented reference that only holds the wrapper in cl's emission order (the
    // bytes are the same without it, and it adds no symbol). The original's pathfind.obj writes this copy a round late
    // (44e4c0, after CVector2D::Normalise), and CPathFind::Shutdown, which inlines it, in that round (450950). cl holds a
    // precompiled wrapper only by its own IL, and libGTASA's and Android's body is the plain RemoveModel call.
    // RemoveScript is a later body whose copy streaming.obj keeps (40c1c0), and pathfind is the wrapper's only user. It
    // replaces #4216's dead block in Shutdown
    static void RemovePathRegion(int32 index) { 0 ? RemoveScript(index) : RemoveModel(index + RESOURCE_ID_DAT); }
    static void RequestAnimations(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_IFP, flags); }
    static void RemoveAnimations(int32 index) { RemoveModel(index + RESOURCE_ID_IFP); }
    static void SetAnimationsAreDeletable(int32 index) { SetModelIsDeletable(index + RESOURCE_ID_IFP); }
    static void SetMissionDoesntRequireAnimations(int32 index)
    {
        SetMissionDoesntRequireModel(index + RESOURCE_ID_IFP);
    }
    static void RequestScript(int32 index, int32 flags) { RequestModel(index + RESOURCE_ID_SCM, flags); }
    static void RemoveScript(int32 index) { RemoveModel(index + RESOURCE_ID_SCM); }
    static bool HasScriptLoaded(int32 index) { return HasModelLoaded(index + RESOURCE_ID_SCM); }
    static void SetMissionDoesntRequireScript(int32 index) { SetMissionDoesntRequireModel(index + RESOURCE_ID_SCM); }
    static void RequestVehicleUpgrade(int32 modelId, int32 flags);
    static bool HasVehicleUpgradeLoaded(int32 modelId);
    static CLink<CEntity *> *AddEntity(CEntity *pEntity);
    static void RenderEntity(CLink<CEntity *> *pLink);
    static void StartRenderEntities();
    static void RemoveEntity(CLink<CEntity *> *pLink);
    static bool DeleteLeastUsedEntityRwObject(bool bVisibleOnly, uint32 ignoreFlags);
    static bool Save();
    static bool Load();
    static int32 GetDiscInDrive();
    static void ForceLayerToRead(int32 layer);
    static uint32 ms_memoryAvailable;
    static void PossiblyStreamCarOutAfterCreation(Int32 MI);
    static bool WeAreTryingToPhaseVehicleOut(Int32 MI);
    static void ClearSlots(Int32 SlotsToClear);
    static void StreamPedsForInterior(Int32 InteriorType);
    static Int32 FindMIPedSlotForInterior(Int32 Slot);
    static int32 GetGta3ImageIndex();
    static void LoadCdDirectory();
    static void LoadCdDirectory(const char *pDirName, int32 imgIndex);
    static void DeleteRwObjectsInSectorList(CPtrList &list, Int32 x = -1, Int32 y = -1);
    static void ProcessEntitiesInSectorList(CPtrList &list, float CenterX, float CenterY, float MinX, float MinY,
                                            float MaxX, float MaxY, float radius, uint32 reqFlag);
    static void ProcessEntitiesInSectorList(CPtrList &list, uint32 reqFlag);
    static void InstanceLoadedModelsInSectorList(CPtrList &list);
    static bool RemoveLeastUsedModel(uint32 ignoreFlags);
    static void DeleteRwObjectsBehindCamera(int32 memory);
    static bool DeleteRwObjectsBehindCameraInSectorList(CPtrList &list, int32 memory);
    static bool DeleteRwObjectsNotInFrustumInSectorList(CPtrList &list, int32 memory);
    static bool AreAnimsUsedByRequestedModels(int32 index);
    // real name unknown: named from what it does, after AreAnimsUsedByRequestedModels (was sub_409a90)
    static bool IsTxdUsedByRequestedModels(int32 txd);
    // real name unknown: named from what it does: removes unreferenced txds until memory is free (was sub_40D270)
    static bool RemoveUnusedTxds(int32 memory);
    // real name unknown: named from what it does: removes loaded txds from the least used until memory is free (was sub_40d2f0)
    static bool RemoveLeastUsedTxds(int32 memory);
    // sa_modern's (#5708): the streaming memory budget from sa.ini's StreamingMemoryMB and stream.ini, for Init2; the
    // counts behind IsTxdUsedByRequestedModels and AreAnimsUsedByRequestedModels, kept by CStreamingInfo::SetStatus;
    // and a rendered model's move to the front of the loaded list (RenderEntity)
    static void ChooseMemoryBudget();
    static void CountPendingModel(int32 index, bool bPending);
    static void MarkModelUsed(int32 index);
    // sa_modern's (#5711, #5712): files the streaming gave up on, after STREAMING_MAX_LOAD_FAILURES failed conversions
    // or because they can't be read into the buffer (streaming.cpp, "Load failures"). RequestModel refuses them
    static bool IsModelGivenUp(int32 index);
    static void GiveUpOnModel(int32 index, const char *pWhy);
    static void ClearLoadFailures(int32 index);
    static bool RequestAgainAfterFailure(int32 index);
    static void DescribeFile(int32 index, char *pText, int32 size);
    // sa_modern's (#5711, #5712): MissingAssets.h's stand-ins for given-up files, with sa.ini's ShowMissingAssets
    static bool HasStandIn(int32 index);
    static void LoadStandIn(int32 index);
    // sa_modern's (#5712): the streaming buffer's size, from the images' largest entry and sa.ini's StreamingBufferKB
    static uint32 LargestEntryInImage(const char *pImageName);
    static void AllocateStreamingBuffer(int32 sectors);
    static void FitStreamingBuffer(const char *pImageName);
    static void RemoveModelsNotVisibleFromCullzone();
    static void RemoveModelsNotVisibleFromCullzoneInSectorList(CPtrList &list);
    static int32 GetCdImageOffset(int32 cdPosn);
    static int32 GetNextFileOnCd(int32 cdPosn, bool bUsePriority);
    static bool ProcessLoadingChannel(int32 ch);
    static bool ConvertBufferToObject(char *pBuffer, int32 index, int32 ch);
    static bool FinishLoadingLargeFile(char *pBuffer, int32 index);
#ifdef PLATFORM_3DS
    // Frame-budgeted streaming conversion and distance-prioritized request helpers.
    static void LoadRequestedModelsBounded(int32 &currentChannel);
    static bool ContinueTxdParts(int32 ch, int32 slot);
    static void RequestModelWithHint(int32 index, int32 flags, int32 hint);
    static void RequestModelInView(int32 index, float metres);
    // Return the streaming channel currently reading this resource, or -1 if none.
    static int32 ChannelOf(int32 index);
    // Return true while the streaming channel holds an unconverted read.
    static bool ChannelLoading(int32 ch);
#endif
    static void RetryLoadFile(int32 ch);
    static void StreamOneNewCar();
    static bool PlayerIsFlyingFast();
    static void StreamVehiclesAndPeds_Always(const CVector &posn);
    static void StreamVehiclesAndPeds();
    static bool AddToLoadedVehiclesList(int32 MI);
private:
    static bool ms_disableStreaming;
public:
    static CStreamingInfo ms_aInfoForModel[NUM_RESOURCE_IDS];
private:
    static uint32 ms_imageOffsets[NUM_STREAMING_IMAGES];
    static uint32 ms_imageSizes[NUM_STREAMING_IMAGES];
    static uint32 ms_interiorImageOffsets[2];
    static uint32 ms_imageSize;
    static uint32 ms_lastImageRead;
    static CStreamingInfo *ms_pStartLoadedList;
    static CStreamingInfo *ms_pEndLoadedList;
    static CStreamingInfo *ms_pStartRequestedList;
    static CStreamingInfo *ms_pEndRequestedList;
    static int32 ms_numModelsRequested;
    static int32 ms_memoryUsed;
    static bool ms_bEnableRequestListPurge;
    static int32 desiredNumVehiclesLoaded;
    static Int32 ms_currentZoneType;
    static int16 ms_loadedGangs;
    static int16 ms_loadedGangCars;
    static int32 ms_lastCullZone;
    static int32 ms_numPriorityRequests;
    static bool m_bHarvesterModelsRequested;
    static int32 ms_oldSectorX;
    static int32 ms_oldSectorY;
    static int32 ms_channelError;
    static int32 ms_bIsInitialised;
    static CStreaming::StreamChannel ms_channel[NUM_STREAMING_CHANNELS];
    static char *ms_pStreamingBuffer[NUM_STREAMING_CHANNELS];
    static int32 ms_streamingBufferSize;
    static bool ms_bLoadingBigModel;
    static CDirectory *ms_pExtraObjectsDir;
    static CLinkList<CEntity *> ms_rwObjectInstances;
    static CStreamingFile ms_files[NUM_STREAMING_FILES];
    static bool m_bBoatsNeeded;
public:
    static int32 ms_numPedsLoaded;
    static Int32 ms_NextPedToLoadFromGroup[18];  // one per POPCYCLE_TYPEGROUPS (PopCycle.h isn't included here, #4452)
    static Int32 ms_pedsLoaded[MAX_PEDS_LOADED];
    static bool m_bStreamHarvesterModelsThisFrame;
    static CLoadedCarGroup ms_vehiclesLoaded;
};

