#include "Renderer.h"
#include "../Renderer/Draw.h"
#include "../skeleton/skeleton.h"
#include "Camera.h"
#include "Clock.h"
#include "Entity.h"
#include "Game.h"
#include "General.h"
#include "Physical.h"
#include "PtrList.h"
#include "Sector.h"
#include "TimeCycle.h"
#include "World.h"
#include "player.h"
#include <rwcore.h>
#include <rpworld.h>
#include "../Maths/Maths.h"
#include "../ModelInfo/AtomicModelInfo.h"
#include "../ModelInfo/ModelInfo.h"
#include "../ModelInfo/TimeModelInfo.h"
#include "../Objects/CutsceneObject.h"
#include "../Objects/Object.h"
#include "../Peds/Ped.h"
#include "../Peds/PlayerPed.h"
#include "../Pipes/CarFXRenderer.h"
#include "../Renderer/PostEffects.h"
#include "../Renderer/glass.h"
#include "../Renderer/Shadows.h"
#include "../Renderer/Streaming.h"
#include "../Renderer/occlusion.h"
#include "../Renderer/specialfx.h"
#include "../Renderer/pointlights.h"
#include "../Renderer/worldscan.h"
#include "../Renderer/zonecull.h"
#include "../RwStuff/VisibilityPlugins.h"
#include "../RwStuff/lights.h"
#include "../RwStuff/setup.h"
#include "../Vehicles/Bike.h"
#include "../ModelInfo/VehicleModelInfo.h"
#include "../Vehicles/Heli.h"
#include "../Vehicles/Vehicle.h"
#include "ModelIds.h"
#include "../Control/replay.h"
#ifdef PLATFORM_3DS
#include "ModelIndices.h"
#include "command_parts_3ds.h"
#include "draw_passes_3ds.h"
#include "frame_split_3ds.h"
#include "render_hooks_3ds.h"
#include "skin_jobs_3ds.h"
#include "vfx_settings_3ds.h"
#include "visibility_3ds.h"
#include "update_stage_3ds.h"
#else
#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_ADD(count, amount) do {} while (0)
#define PORT_VIS_COUNT(count)
#define PORT_VIS_DECISION(tally)
#define PORT_VIS_DECISION_END()
#define PORT_VIS_SCOPE(stage)
#define PORT_VIS_PART(stage, statement) statement
#endif

// Renderer.cpp.h
struct EntityInfo
{
    CEntity *pEntity;
    float dist;
};

// PC_Scratch
#include "../win/osw.h"
#include "UserSettings.h"
#include <stdlib.h>

// PC_Scratch holds ConstructPtrList's five lists, then the two LOD lists
#define LOD_RENDER_LIST_START 3
#define LOD_DONT_RENDER_LIST_START 1024
// PC's model fades over a fixed distance, where Android's has a setting. The name is ours.
#define LOD_FADE_LENGTH 20.0f
#ifdef PLATFORM_3DS
#include "stream_counters_3ds.h"
#include "stream_tuning_3ds.h"
// Extend forward streaming distance along player travel velocity, capped by horizontal speed.
#define STREAM_LEAD_SECONDS 1.5f
static float gStreamLead;
// In draw reach, model not loaded
static bool gNeededNow;
#endif
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
// Accumulates entities added to visible or sorted render lists during ConstructRenderList.
static unsigned gPortVisAdded;

static inline void PortTallyPreEntity(CEntity *entity, unsigned &peds, unsigned &vehicles, unsigned &other)
{
    unsigned type = entity->GetType();
    if (type == ENTITY_TYPE_PED)
        peds++;
    else if (type == ENTITY_TYPE_VEHICLE)
        vehicles++;
    else
        other++;
}
#endif
// A LOD sector's lower edge in world units. The original's line table has its int subtraction, conversion and multiply
// at one column, a macro's, with the `+ 100.0f` after it at a column of its own. Name ours, not the original's
// (unconfirmed).
#define LOD_SECTOR_TO_WORLD(n) (((n) - 15) * 200.0f)
// WORLD_TO_SECTOR and WORLD_TO_LOD_SECTOR, the frustum triangles' conversions, are in World.h.
// The frustum scans' points (Android has the literals): 0 is the camera, 1 to 4 the far plane's corners (top left, top
// right, bottom right, bottom left), 5, 6, 9 and 10 the same corners at SECTOR_SCAN_DIST, and 7, 8, 11 and 12 those
// at a fifth of the width and height (ScanWorld works them out, nothing reads them). frustumTri is the polygon
// CWorldScan::ScanWorld fills, given with its number of points: the camera and two or four corners.
#define NUM_FRUSTUM_POINTS 13  // real name unknown
// how far the sector scans reach: ScanWorld's near scan (its LOD sector scan covers the whole far plane), and the far
// clip RequestObjectsInFrustum and GetObjectsInFrustum set
#define SECTOR_SCAN_DIST 300.0f  // real name unknown
// ConstructPtrList's lists in PC_Scratch: the sector's buildings, the repeat sector's objects, vehicles and peds, and
// the sector's dummies
#define NUM_SCAN_LISTS 5  // real name unknown
// RequestObjectsInDirection's heading conversion is Maths.h's RADTODEG: libGTASA's row 2467:34 puts the multiply and
// the divide in one column, and the + 180.0f at a column of its own (was `heading * 180.0f / PI`)

CVector CRenderer::ms_vecCameraPosition;
static CEntity **gpEntityList;
bool CRenderer::ms_bInTheSky;
bool CRenderer::m_loadingPriority;
float CRenderer::ms_fCameraHeading;
float CRenderer::ms_fFarClipPlane;
int32 CRenderer::ms_nNoOfVisibleEntities;
int32 CRenderer::ms_nNoOfVisibleLods;
int32 CRenderer::ms_nNoOfInVisibleEntities;
int32 CRenderer::ms_nNoOfVisibleSuperLods;
CEntity *CRenderer::ms_aVisibleEntityPtrs[MAX_VISIBLE_ENTITY_PTRS];
CEntity *CRenderer::ms_aVisibleLodPtrs[MAX_VISIBLE_LOD_PTRS];
CEntity *CRenderer::ms_aVisibleSuperLodPtrs[MAX_VISIBLE_SUPERLOD_PTRS];
CEntity *CRenderer::ms_aInVisibleEntityPtrs[MAX_INVISIBLE_ENTITY_PTRS];
CEntity *CRenderer::m_pFirstPersonVehicle;
EntityInfo *CRenderer::ms_pLodRenderList;
EntityInfo *CRenderer::ms_pLodDontRenderList;
// Set when the camera hardly moved since the last ScanWorld, and read by nothing here (the name is ours)
static bool gbCameraStill;
static int32 gStreamingFlags;
bool CRenderer::ms_bRenderOutsideTunnels;
bool CRenderer::ms_bRenderTunnels;
float CRenderer::ms_lodDistScale = 1.2f;
float CRenderer::ms_lowLodDistScale = 1.0f;
float CRenderer::ms_fSectorScanDist = SECTOR_SCAN_DIST;
float CRenderer::ms_fFogDrawDist = 0.0f;
float CRenderer::ms_fFogPixelScale = 0.0f;
float CRenderer::ms_fIplLoadMargin = 0.0f;
// the low LOD scale's range, as heights and a scale, which aren't folded so are variables
static float gfLowLodScaleMinHeight = 80.0f;
static float gfLowLodScaleMaxHeight = 250.0f;
static float gfLowLodScaleMax = 2.2f;
static float gfLodZShift = -100.0f;
static float gCameraHeadingFwdX = 0.0f;
static float gCameraHeadingFwdY = 1.0f;
static uint32 gVisibleIsRoadBits[(MAX_VISIBLE_ENTITY_PTRS + 31) / 32];
static int32 gVisibleIsRoadCount = -1;
// a const in .rdata, as 1.0f minus it isn't folded (the DWARF's name, Renderer.cpp:1018)
static const float TEST_BASE_LIGHTING_VAL = 0.05f;

// The float literals left bare in this file are tuning (forces, speeds, distances, times, scales) and arithmetic, most
// used once with no meaning beyond it. Android's Renderer.cpp has 45 of their 48 values as literals too, and no name is
// known for them, so they stay numbers (#4452).

void CRenderer::Init()
{
}

void CRenderer::Shutdown()
{
}

// #5729 (#5705): the Draw Distance setting (ms_lodDistScale) goes to 4.0, where PC's menu stopped at 1.8, and sa.ini's
// [Display] DrawDistanceToFog has the map drawn to the far clip, so it appears hidden in the fog. Read once
#define PC_LOD_DIST_SCALE_MAX 1.8f  // the most PC's menu set (Frontend.h's LOD_PC_MAX)
// the most SetupDrawDistances loads the map's IPLs further out than PC: the far clip is at most 1500 m (CTimeCycle),
// and an IPL loads within 200-350 m of its entities' bounds, plus 1200 m covers it
#define IPL_LOAD_MARGIN_MAX 1200.0f
// where a procedural object has faded in, with DrawDistanceToFog: PC_PlantsMgr.h's PLANTMGR_LOCTRI_RANGE (100 m, where
// they're made) less LOD_FADE_LENGTH and a margin for the triangle's size
#define PROC_OBJECT_FADE_DIST 70.0f
static int32 ChosenDrawToFog = -1;

static bool GetDrawToFog()
{
    if (ChosenDrawToFog < 0)
    {
        // UserSettingsGetNamed checks the value (UserSettings.cpp's NamedKeys) and says on stderr when it can't take one
        char value[16];
#ifdef PLATFORM_3DS
        ChosenDrawToFog = UserSettingsGetNamed("DrawDistanceToFog", value, sizeof(value)) ? atoi(value) : 0;
#else
        ChosenDrawToFog = UserSettingsGetNamed("DrawDistanceToFog", value, sizeof(value)) ? atoi(value) : 1;
#endif
    }
    return ChosenDrawToFog != 0;
}

// New (#5729): the distances ConstructRenderList draws to, from the Draw Distance setting and the far clip.
// - ms_fSectorScanDist, how far ScanWorld's near scan reaches (the map's ordinary sectors: everything but the big
//   buildings and LODs, whose own scan reaches the far clip). PC's was always SECTOR_SCAN_DIST, 300 m, so whatever had
//   a longer draw range (a model's own times the setting) faded out at 300 m: at PC's 1.8 that's anything whose own
//   range is over 167 m. Above 1.8 the scan reaches 300 m times the setting / 1.8, so that cut comes at the same
//   models' ranges as at 1.8 (667 m at 4.0), and never past the far clip, beyond which nothing is drawn.
// - ms_fFogDrawDist, with DrawDistanceToFog: the far clip, as far as GetFogDrawDistance draws anything; 0 without.
//   The fog is linear from CTimeCycle's fog start to the far clip (RenderScene: the camera's fogPlane to farPlane), so
//   at the far clip it is whole. The fog and the far clip themselves stay PC's.
// At 1.8 and below and without DrawDistanceToFog, both are PC's: 300 m and nothing.
// New (#5729): how far DrawDistanceToFog draws an entity of the map, at least (0 when it's off). The time cycle's fog is
// linear from its fog start to the far clip (RenderScene: the camera's fogPlane to farPlane), whole at the far clip, so
// an entity that starts to draw there appears hidden. Drawing everything out that far cost a lot over a city (an LS
// flight at 2560x1440 on an RX 5700 XT: 938 entities drawn against PC's 190, 80 fps against 268), mostly small things
// hardly to be seen. So an entity is drawn out to where it's FOG_DRAW_MIN_PIXELS on screen less what the fog takes of
// it (its radius in pixels times the fog's 1 - fraction there), or to the far clip if nearer: past that point it would
// appear as a speck in the haze. A detailed model in place of its LOD (a swap, not an appearance) goes to
// FOG_DRAW_MIN_PIXELS_DETAIL. Over the same flight: 476 entities, 127 fps
#define FOG_DRAW_MIN_PIXELS 4.0f
#define FOG_DRAW_MIN_PIXELS_DETAIL 16.0f
float CRenderer::GetFogDrawDistance(CEntity *pEntity, float boundRadius)
{
    if (ms_fFogDrawDist <= 0.0f)
        return 0.0f;
    float pixels = pEntity->GetLod() ? FOG_DRAW_MIN_PIXELS_DETAIL : FOG_DRAW_MIN_PIXELS;
    float rk = boundRadius * ms_fFogPixelScale;
    float fogStart = CMaths::Max(0.0f, CTimeCycle::GetFogStart());
    float farClip = ms_fFogDrawDist;
    // rk / d pixels at d; with the fog, rk / d * (farClip - d) / (farClip - fogStart) past the fog's start
    float dist = rk / pixels;
    if (dist > fogStart && farClip > fogStart)
        dist = rk * farClip / (rk + pixels * (farClip - fogStart));
    return CMaths::Min(dist, farClip);
}

// New (#5729): a map entity's draw range with DrawDistanceToFog, from PC's (lodDist: the model's own times the Draw
// Distance setting, as SetupMapEntityVisibility and CVisibilityPlugins::CalculateFadingAtomicAlpha have it). Both use
// it, so an entity fades over the LOD_FADE_LENGTH before the range it's drawn to (#5734: the fade took PC's range, so
// past it the alpha went below 0 and wrapped round in the material's 8 bits; see CalculateFadingAtomicAlpha)
float CRenderer::GetMapEntityDrawDistance(CEntity *pEntity, CBaseModelInfo *pModelInfo, float lodDist)
{
    if (ms_fFogDrawDist <= 0.0f)
        return lodDist;
    // #5729: with sa.ini's DrawDistanceToFog it starts to draw hidden in the fog instead of popping in in plain view
    // (GetFogDrawDistance, 0 when it's off: PC's draw range, the model's own times the Draw Distance setting)
    float fogDist = GetFogDrawDistance(pEntity, pModelInfo->GetColModel().GetBoundRadius());
    if (lodDist < fogDist)
        lodDist = fogDist;
    // #5729: but a procedural object (procobj.dat's bushes, grass, flowers, rubble) only exists within the plant
    // manager's 100 m of the camera (PLANTMGR_LOCTRI_RANGE, where ProcObjectMan_c makes it), so it can't be drawn out in
    // the fog: drawn from the moment it's made, it popped in at about 100 m. With DrawDistanceToFog it fades in instead,
    // over the last LOD_FADE_LENGTH before the edge (PC's range there, 59 m x 1.8, was past the edge too: a pop)
    if (pEntity->m_nFlags.bIsProcObject && ms_fFogDrawDist > 0.0f)
        lodDist = CMaths::Min(lodDist, PROC_OBJECT_FADE_DIST);
    return lodDist;
}

void CRenderer::SetupDrawDistances()
{
    ms_fFogDrawDist = GetDrawToFog() ? ms_fFarClipPlane : 0.0f;
    // pixels on screen per metre of radius at a metre away: half the screen's height over tan(half the vertical FOV;
    // CDraw's is the horizontal one at 4:3)
    ms_fFogPixelScale = RsGlobal.screenHeight * 0.5f / CMaths::Tan(DEGTORAD(CDraw::GetFOV() * 0.5f) * 0.75f);

    float scan = SECTOR_SCAN_DIST;
    if (ms_lodDistScale > PC_LOD_DIST_SCALE_MAX)
        scan *= ms_lodDistScale / PC_LOD_DIST_SCALE_MAX;
    scan = CMaths::Max(scan, ms_fFogDrawDist);
    ms_fSectorScanDist = CMaths::Min(scan, CMaths::Max(SECTOR_SCAN_DIST, ms_fFarClipPlane));

    // - ms_fIplLoadMargin: how much further out than PC the map's streamed IPLs load (CIplStore::SetIplsRequired), as
    //   far as the scans now reach past PC's 300 m, at most IPL_LOAD_MARGIN_MAX; on the main map only (an interior's
    //   own IPLs load as on PC)
    float reach = CMaths::Max(ms_fSectorScanDist, ms_fFogDrawDist) - SECTOR_SCAN_DIST;
    ms_fIplLoadMargin = CGame::currArea == AREA_MAIN_MAP ? CMaths::Min(CMaths::Max(reach, 0.0f), IPL_LOAD_MARGIN_MAX)
                                                         : 0.0f;
}

void CRenderer::ConstructRenderList()
{
    PORT_UPDATE_BEGIN(prep, PORT_UPDATE_VIS_PREP);
    Int32 TunnelAttrFlags = CCullZones::FindTunnelAttributesForCoors(TheCamera.GetPosition());

    ms_bRenderTunnels = (TunnelAttrFlags & (ATTRZONE_TUNNEL | ATTRZONE_TUNNELTRANSITION)) != 0;
    ms_bRenderOutsideTunnels = (TunnelAttrFlags & ATTRZONE_TUNNELTRANSITION) || !(TunnelAttrFlags & ATTRZONE_TUNNEL);

    ms_lowLodDistScale = 1.0f;
    ms_bInTheSky = false;
#ifdef PLATFORM_3DS
    // Convert 50 Hz travel velocity to metres per second and apply speed-scaled cap.
    if (PortStreamLegacy())
        gStreamLead = 0.0f;
    else
    {
        CVector vel(0.0f, 0.0f, 0.0f);
        if (CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle)
            vel = CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle->GetMoveSpeed();
        else if (FindPlayerPed())
            vel = FindPlayerSpeed();
        float speedMps = vel.Magnitude() * 50.0f;
        float horizSpeedMps = vel.Magnitude2D() * 50.0f;
        gStreamLead = CMaths::Min(speedMps * STREAM_LEAD_SECONDS, PortStreamLeadMax(horizSpeedMps));
    }
#endif

    // Fix from SilentPatch (MIT, by Silent): with a remote-controlled vehicle (Supply Lines' plane, the RC cars) the
    // camera follows it, not CJ, but the main map test for the camera height's LOD distance scale and the in-the-sky
    // test were CJ's: CJ's area and height, and FindPlayerVehicle without the remote vehicle. With CJ outside the main
    // map the scale stayed 1, so LODs were drawn from too near; the remote vehicle is taken in his place
    CEntity *pPlayer = FindPlayerPed();
    if (CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle)
        pPlayer = CWorld::Players[CWorld::PlayerInFocus].pRemoteVehicle;
    if (pPlayer && pPlayer->GetAreaCode() == AREA_MAIN_MAP)
    {
        float groundHeight = TheCamera.CalculateGroundHeight(0);
        float buildingHeight = TheCamera.CalculateGroundHeight(2);
        if (pPlayer->GetPosition().z - groundHeight > 50.0f && pPlayer->GetPosition().z - buildingHeight > 10.0f &&
            FindPlayerVehicle(-1, true))
            ms_bInTheSky = true;

        float height = TheCamera.GetPosition().z;

        if (height > gfLowLodScaleMinHeight)
        {
            float ratio = (height - gfLowLodScaleMinHeight) / (gfLowLodScaleMaxHeight - gfLowLodScaleMinHeight);
            if (ratio > 1.0f)
                ratio = 1.0f;

            ms_lowLodDistScale = ratio * (gfLowLodScaleMax - 1.0f) + 1.0f;
        }
    }

    ms_lowLodDistScale = CTimeCycle::GetLODMultiplier() * ms_lowLodDistScale;

    CMirrors::BeforeConstructRenderList();
    PORT_UPDATE_END(prep);

    PORT_UPDATE(PORT_UPDATE_VIS_OCCLUDERS, COcclusion::ProcessBeforeRendering());
#ifdef PLATFORM_3DS
    PortVisibilityOccluders(COcclusion::NumActiveOccluders);
#endif

    ms_nNoOfVisibleEntities = 0;
    ms_nNoOfVisibleLods = 0;
    ms_nNoOfInVisibleEntities = 0;
    gVisibleIsRoadCount = -1;

    ms_vecCameraPosition = TheCamera.GetPosition();
    ms_fCameraHeading = TheCamera.GetHeading();
    ms_fFarClipPlane = RwCameraGetFarClipPlane((RwCamera *)TheCamera);

    SetupDrawDistances();

    ResetLodRenderLists();

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    gPortVisAdded = 0;
#endif
    RequestModelsAhead();

    ScanWorld();

    PORT_UPDATE(PORT_UPDATE_VIS_LOD, ProcessLodRenderLists());

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    if (gPortVisAdded)
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_ADDED, gPortVisAdded);
#endif

    CStreaming::StartRenderEntities();
}

void CRenderer::PreRender()
{
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    unsigned peds = 0;
    unsigned vehicles = 0;
    unsigned other = 0;
#endif

    for (int32 i = 0; i < ms_nNoOfVisibleLods; i++)
    {
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        PortTallyPreEntity(ms_aVisibleLodPtrs[i], peds, vehicles, other);
#endif
        ms_aVisibleLodPtrs[i]->PreRender();
    }

    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
    {
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        PortTallyPreEntity(ms_aVisibleEntityPtrs[i], peds, vehicles, other);
#endif
        ms_aVisibleEntityPtrs[i]->PreRender();
    }

    for (int32 i = 0; i < ms_nNoOfVisibleSuperLods; i++)
    {
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        PortTallyPreEntity(ms_aVisibleSuperLodPtrs[i], peds, vehicles, other);
#endif
        ms_aVisibleSuperLodPtrs[i]->PreRender();
    }

    for (int32 i = 0; i < ms_nNoOfInVisibleEntities; i++)
    {
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        PortTallyPreEntity(ms_aInVisibleEntityPtrs[i], peds, vehicles, other);
#endif
        ms_aInVisibleEntityPtrs[i]->PreRender();
    }

    CLink<CVisibilityPlugins::AlphaObjectInfo> *pLink;

    for (pLink = CVisibilityPlugins::GetAlphaList().GetFirst()->GetNext();
         pLink != CVisibilityPlugins::GetAlphaList().GetLast(); pLink = pLink->GetNext())
    {
        if (pLink->item.RenderFn == CVisibilityPlugins::RenderEntity)
        {
            ((CEntity *)pLink->item.pObj)->m_nFlags.bOffscreen = false;
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
            PortTallyPreEntity((CEntity *)pLink->item.pObj, peds, vehicles, other);
#endif
            ((CEntity *)pLink->item.pObj)->PreRender();
        }
    }

    for (pLink = CVisibilityPlugins::GetAlphaUnderwaterList().GetFirst()->GetNext();
         pLink != CVisibilityPlugins::GetAlphaUnderwaterList().GetLast(); pLink = pLink->GetNext())
    {
        if (pLink->item.RenderFn == CVisibilityPlugins::RenderEntity)
        {
            ((CEntity *)pLink->item.pObj)->m_nFlags.bOffscreen = false;
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
            PortTallyPreEntity((CEntity *)pLink->item.pObj, peds, vehicles, other);
#endif
            ((CEntity *)pLink->item.pObj)->PreRender();
        }
    }

    CHeli::SpecialHeliPreRender();
    CShadows::RenderExtraPlayerShadows();
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    if (peds)
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_PEDS, peds);
    if (vehicles)
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_VEHICLES, vehicles);
    if (other)
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_OTHER, other);
#endif
}

#ifdef PLATFORM_3DS
static void PortQueueSkinnedEntity(CEntity *pEntity)
{
    RwObject *pObject = pEntity->GetRwObject();
    if (!pObject || RwObjectGetType(pObject) != rpCLUMP)
        return;
    // CPed::Render's and RenderPedCB's early exits
    if (pEntity->GetIsTypePed() && (((CPed *)pEntity)->m_nPedFlags.bDontRender || !pEntity->m_nFlags.bIsVisible ||
                                    !CVisibilityPlugins::PortPedInDrawRange((RpClump *)pObject)))
        return;
    PortSkinJobsAddClump((RpClump *)pObject);
}

static void PortQueueSkinnedOccupants(CVehicle *pVehicle)
{
    if (pVehicle->pDriver && pVehicle->pDriver->DoesRenderAndPreRenderThroughVehicle())
        PortQueueSkinnedEntity(pVehicle->pDriver);
    for (int32 i = 0; i < MAX_PASSENGERS; i++)
    {
        if (pVehicle->pPassengers[i] && pVehicle->pPassengers[i]->DoesRenderAndPreRenderThroughVehicle())
            PortQueueSkinnedEntity(pVehicle->pPassengers[i]);
    }
}

// Queue Core 2 skinning jobs after PreRender finalizes bones before RenderScene reads them:
// - Traverse visible entities, vehicle occupants, and alpha lists in render order.
void CRenderer::PortQueueSkinJobs()
{
    if (!PortSkinJobsBegin())
        return;
    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
    {
        CEntity *pEntity = ms_aVisibleEntityPtrs[i];
        if (pEntity->GetIsTypeVehicle() ||
            (pEntity->GetIsTypePed() && ((CPed *)pEntity)->GetPedState() == PED_DRIVING))
            continue;
        PortQueueSkinnedEntity(pEntity);
    }
    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
    {
        if (ms_aVisibleEntityPtrs[i]->GetIsTypeVehicle())
            PortQueueSkinnedOccupants((CVehicle *)ms_aVisibleEntityPtrs[i]);
    }
    CLinkList<CVisibilityPlugins::AlphaObjectInfo> *lists[2] = {&CVisibilityPlugins::GetAlphaList(),
                                                                &CVisibilityPlugins::GetAlphaUnderwaterList()};
    for (int32 k = 0; k < 2; k++)
    {
        for (CLink<CVisibilityPlugins::AlphaObjectInfo> *pLink = lists[k]->GetFirst()->GetNext();
             pLink != lists[k]->GetLast(); pLink = pLink->GetNext())
        {
            if (pLink->item.RenderFn != CVisibilityPlugins::RenderEntity)
                continue;
            CEntity *pEntity = (CEntity *)pLink->item.pObj;
            if (pEntity->GetIsTypeVehicle())
                PortQueueSkinnedOccupants((CVehicle *)pEntity);
            else
                PortQueueSkinnedEntity(pEntity);
        }
    }
    PortSkinJobsQueued();
}

static uint32 PortListMix(uint32 sum, uint32 word)
{
    sum = (sum ^ word) * 0x9E3779B1u;
    return sum ^ (sum >> 15);
}

// Checksum model index and position without pointer addresses; split static vs dynamic sums.
static void PortListEntity(uint32 *sums, uint32 *counts, CEntity *pEntity)
{
    int32 k = pEntity->GetIsTypeBuilding() || pEntity->GetIsTypeDummy() ? 0 : 1;
    const CVector &pos = pEntity->GetPosition();
    uint32 words[4];
    words[0] = (uint32)pEntity->GetModelIndex();
    memcpy(&words[1], &pos.x, sizeof(uint32));
    memcpy(&words[2], &pos.y, sizeof(uint32));
    memcpy(&words[3], &pos.z, sizeof(uint32));
    for (int32 i = 0; i < 4; i++)
        sums[k] = PortListMix(sums[k], words[i]);
    counts[k]++;
}

static void PortListEnd(uint32 *sums, uint32 *counts, uint32 list)
{
    for (int32 k = 0; k < 2; k++)
    {
        sums[k] = PortListMix(PortListMix(sums[k], list), counts[k]);
        counts[k] = 0;
    }
}

// Checksum visible, LOD, invisible, and alpha entity lists in deterministic order.
void CRenderer::PortSumRenderList()
{
    if (!PortVisibilityCounting())
        return;
    uint32 sums[2] = {0, 0};
    uint32 counts[2] = {0, 0};
    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
        PortListEntity(sums, counts, ms_aVisibleEntityPtrs[i]);
    PortListEnd(sums, counts, 1);
    for (int32 i = 0; i < ms_nNoOfVisibleLods; i++)
        PortListEntity(sums, counts, ms_aVisibleLodPtrs[i]);
    PortListEnd(sums, counts, 2);
    for (int32 i = 0; i < ms_nNoOfInVisibleEntities; i++)
        PortListEntity(sums, counts, ms_aInVisibleEntityPtrs[i]);
    PortListEnd(sums, counts, 3);
    CLinkList<CVisibilityPlugins::AlphaObjectInfo> *lists[2] = {&CVisibilityPlugins::GetAlphaList(),
                                                                &CVisibilityPlugins::GetAlphaUnderwaterList()};
    for (int32 k = 0; k < 2; k++)
    {
        for (CLink<CVisibilityPlugins::AlphaObjectInfo> *pLink = lists[k]->GetFirst()->GetNext();
             pLink != lists[k]->GetLast(); pLink = pLink->GetNext())
        {
            if (pLink->item.RenderFn == CVisibilityPlugins::RenderEntity)
                PortListEntity(sums, counts, (CEntity *)pLink->item.pObj);
        }
        PortListEnd(sums, counts, 4 + k);
    }
    PortVisibilityRenderList(sums[0], sums[1]);
}

// Read protected CEntity::m_pLastRenderedLink via standard pointer-to-member conversion.
struct PortEntityLinkAccessor : public CEntity
{
    static CLink<CEntity *> *GetLastRenderedLink(const CEntity *pEntity)
    {
        CLink<CEntity *> *CEntity::*member = &PortEntityLinkAccessor::m_pLastRenderedLink;
        return pEntity->*member;
    }
};

// Mark models with distance-fading alpha twins so Core 2 never races RenderAtomicWithAlpha.
static void PortBuildFadingModelFilter(uint32 fadingBits[8],
                                       CLinkList<CVisibilityPlugins::AlphaObjectInfo> *pReallyDrawLastList)
{
    for (int32 i = 0; i < 8; i++)
        fadingBits[i] = 0u;
    CLinkList<CVisibilityPlugins::AlphaObjectInfo> *lists[3] = {
        &CVisibilityPlugins::GetAlphaList(),
        &CVisibilityPlugins::GetAlphaUnderwaterList(),
        pReallyDrawLastList,
    };
    for (int32 k = 0; k < 3; k++)
    {
        if (!lists[k])
            continue;
        for (CLink<CVisibilityPlugins::AlphaObjectInfo> *pLink = lists[k]->GetFirst()->GetNext();
             pLink != lists[k]->GetLast(); pLink = pLink->GetNext())
        {
            if (pLink->item.RenderFn != CVisibilityPlugins::RenderEntity)
                continue;
            CEntity *pAlphaEntity = (CEntity *)pLink->item.pObj;
            if (pAlphaEntity && pAlphaEntity->m_nFlags.bDistanceFade)
            {
                uint32 idx = pAlphaEntity->GetModelIndex() & 255u;
                fadingBits[idx >> 5] |= 1u << (idx & 31u);
            }
        }
    }
}

// Return the default atomic if a static building is safe for compact submission.
static RpAtomic *PortGetEligibleStaticBuildingAtomic(CEntity *pEntity)
{
    if (!pEntity->GetIsTypeBuilding())
        return NULL;
    if (pEntity->m_nFlags.bLightObject || pEntity->m_nFlags.bHasRoadsignText || pEntity->m_nFlags.bDrawLast ||
        pEntity->m_nFlags.bUnderwater || pEntity->m_nFlags.bRenderDamaged || pEntity->m_nFlags.bDistanceFade ||
        pEntity->m_nFlags.bIsTempBuilding || pEntity->m_nFlags.bIsProcObject)
        return NULL;
    RwObject *pRwObject = pEntity->GetRwObject();
    if (!pRwObject || RwObjectGetType(pRwObject) != rpATOMIC)
        return NULL;
    const uint32 modelIndex = pEntity->GetModelIndex();
    if (modelIndex == MI_JELLYFISH || modelIndex == MI_JELLYFISH01 || modelIndex == MI_GRASSHOUSE)
        return NULL;
    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(modelIndex);
    if (!pModelInfo || pModelInfo->GetRwModelType() != rpATOMIC)
        return NULL;
    if (pModelInfo->IsDynamic() || pModelInfo->GetDrawLast() || pModelInfo->GetDrawAdditive() ||
        pModelInfo->GetDontWriteZBuffer() || pModelInfo->AsDamageAtomicModelInfoPtr() != NULL)
        return NULL;
    CAtomicModelInfo *pAtomicModel = pModelInfo->AsAtomicModelInfoPtr();
    if (pAtomicModel && pAtomicModel->GetIsTag() && !pAtomicModel->GetIsUpgrade())
        return NULL;
    RpAtomic *pAtomic = (RpAtomic *)pRwObject;
    if (pAtomic->renderCallBack != AtomicDefaultRenderCallBack)
        return NULL;
    return pAtomic;
}

// Submit an already-validated static road, building, or far LOD atomic through the compact stream.
static bool PortTrySubmitFarAtomic(CEntity *pEntity, RpAtomic *pAtomic, const uint32 fadingBits[8], bool isRoad)
{
    if (!pAtomic || !PortRenderFarCanSubmitAtomic())
        return false;
    const uint32 modelIndex = pEntity->GetModelIndex();
    if ((fadingBits[(modelIndex & 255u) >> 5] & (1u << (modelIndex & 31u))) != 0u)
        return false;
    const bool cullBackface = isRoad ? true : (pEntity->m_nFlags.bBackfaceCulled != 0);
    int result = PortPipeTryQueueFarLodAtomic(pAtomic, cullBackface);
    if (result == 0)
        return false;
    if (result == 2)
    {
        // Verify mode replays the compact atomic record against an inline main-context draw.
        PortRenderFarPauseRecording(true);
        if (isRoad)
            CRenderer::RenderOneRoad(pEntity);
        else
            CRenderer::RenderOneNonRoad(pEntity);
        PortRenderFarPauseRecording(false);
        return true;
    }
    CStreaming::RenderEntity(PortEntityLinkAccessor::GetLastRenderedLink(pEntity));
#ifdef GTASA_3DS_COUNTERS
    if (PortVisibilityCounting())
    {
        PortEntityScope outerEntity = PortEnterEntity(pEntity);
        PortPipeAccountFarLodAtomic(pAtomic, cullBackface);
        PortVisibilityLeave(outerEntity);
    }
#endif
    return true;
}

// Try submitting a static building or far LOD through a compact atomic record.
static bool PortTrySubmitFarLodEntity(CEntity *pEntity, const uint32 fadingBits[8])
{
    if (!PortRenderFarCanSubmitAtomic())
        return false;
    RpAtomic *pAtomic = PortGetEligibleStaticBuildingAtomic(pEntity);
    return PortTrySubmitFarAtomic(pEntity, pAtomic, fadingBits, false);
}
#endif

void CRenderer::RenderRoads()
{
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);

    DeActivateDirectional();
    SetAmbientColours();

    gVisibleIsRoadCount = ms_nNoOfVisibleEntities;
    const int32 wordCount = (ms_nNoOfVisibleEntities + 31) >> 5;
    for (int32 w = 0; w < wordCount; w++)
        gVisibleIsRoadBits[w] = 0u;

#ifdef PLATFORM_3DS
    static const int32 MAX_BATCHED_ROADS = 256;
    CEntity *batchedRoads[MAX_BATCHED_ROADS];
    RpAtomic *batchedRoadAtomics[MAX_BATCHED_ROADS];
    int32 batchedRoadCount = 0;
    const bool batchStaticRoads = CGame::currArea == AREA_MAIN_MAP && !CPostEffects::IsVisionFXActive();
#endif

    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
    {
        CEntity *pEntity = ms_aVisibleEntityPtrs[i];
        if (pEntity->GetIsTypeBuilding() &&
            ((CAtomicModelInfo *)CModelInfo::GetModelInfo(pEntity->GetModelIndex()))->GetWetRoadReflection())
        {
            gVisibleIsRoadBits[i >> 5] |= 1u << (i & 31);
#ifdef PLATFORM_3DS
            if (batchStaticRoads && batchedRoadCount < MAX_BATCHED_ROADS)
            {
                RpAtomic *pRoadAtomic = PortGetEligibleStaticBuildingAtomic(pEntity);
                if (pRoadAtomic != NULL && PortPipeCanQueueFarAtomic(pRoadAtomic))
                {
                    batchedRoads[batchedRoadCount] = pEntity;
                    batchedRoadAtomics[batchedRoadCount] = pRoadAtomic;
                    batchedRoadCount++;
                    continue;
                }
            }
#endif
            RenderOneRoad(pEntity);
        }
#ifdef PLATFORM_3DS
        PortRenderPartPoint();
#endif
    }

#ifdef PLATFORM_3DS
    if (batchedRoadCount > 0)
    {
        PortRenderFarBegin();
        const bool roadAtomicFastPath = PortRenderFarCanSubmitAtomic() && !CPostEffects::IsVisionFXActive();
        uint32 fadingModelBits[8];
        if (roadAtomicFastPath)
            PortBuildFadingModelFilter(fadingModelBits, &CVisibilityPlugins::m_alphaReallyDrawLastList);
        for (int32 i = 0; i < batchedRoadCount; i++)
        {
            if (roadAtomicFastPath &&
                PortTrySubmitFarAtomic(batchedRoads[i], batchedRoadAtomics[i], fadingModelBits, true))
                continue;
            RenderOneRoad(batchedRoads[i]);
            PortRenderPartPoint();
        }
        PortRenderFarEnd();
    }
#endif
}

void CRenderer::RenderFadingInEntities()
{
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);

    DeActivateDirectional();
    SetAmbientColours();

    CVisibilityPlugins::RenderFadingEntities();
}

void CRenderer::RenderFadingInUnderwaterEntities()
{
    DeActivateDirectional();
    SetAmbientColours();

    CVisibilityPlugins::RenderFadingUnderwaterEntities();
}

void CRenderer::RenderEverythingBarRoads()
{
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);

    // a stricter alpha test outdoors, and a looser one below with the micro uzi (one-off references, no names known)
    if (CGame::currArea == AREA_MAIN_MAP)
        RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, (void *)140);

#ifdef PLATFORM_3DS
    // Defer opaque pedestrians and static buildings to batch shader and background work.
    const int32 MAX_BATCHED_PEDS = 128;
    CEntity *batchedPeds[MAX_BATCHED_PEDS];
    int32 batchedPedCount = 0;
    bool batchOpaquePeds = PortVfxGetGpuSkinning();
    static const int32 MAX_BATCHED_BUILDINGS = 384;
    CEntity *batchedBuildings[MAX_BATCHED_BUILDINGS];
    RpAtomic *batchedBuildingAtomics[MAX_BATCHED_BUILDINGS];
    int32 batchedBuildingCount = 0;
    bool batchStaticBuildings = CGame::currArea == AREA_MAIN_MAP && !CPostEffects::IsVisionFXActive();
#endif

    const bool useRoadBits = (gVisibleIsRoadCount == ms_nNoOfVisibleEntities);
    for (int32 i = 0; i < ms_nNoOfVisibleEntities; i++)
    {
        CEntity *pEntity = ms_aVisibleEntityPtrs[i];
        bool isWetRoad =
            useRoadBits
                ? ((gVisibleIsRoadBits[i >> 5] & (1u << (i & 31))) != 0u)
                : (pEntity->GetIsTypeBuilding() &&
                   ((CAtomicModelInfo *)CModelInfo::GetModelInfo(pEntity->GetModelIndex()))->GetWetRoadReflection() !=
                       0);
        if (isWetRoad)
            continue;

        if (pEntity->GetIsTypeVehicle() ||
            (pEntity->GetIsTypePed() &&
             CVisibilityPlugins::GetClumpAlpha((RpClump *)pEntity->GetRwObject()) != 255))
        {
            // Android assigns bUnderwater from the flag. The optimiser threads the test below only through constant stores
            // (`retarget known` from each one), and a copy of the flag leaves that path unthreaded with bUnderwater in a
            // stack slot, which the original hasn't, so the original stores only constants
            bool bUnderwater = false;
            if (pEntity->GetIsTypeVehicle())
            {
                if (((CVehicle *)pEntity)->GetBaseVehicleType() == VEHICLE_TYPE_BOAT)
                {
                    // not from the wheel camera, from first person looking to the side, or while the boat is faded
                    if (!(TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_WHEELCAM ||
                          (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_1STPERSON &&
                           TheCamera.GetLookDirection() != LOOKING_FORWARD &&
                           TheCamera.GetLookDirection() != LOOKING_BEHIND) ||
                          CVisibilityPlugins::GetClumpAlpha((RpClump *)pEntity->GetRwObject()) != 255))
                        bUnderwater = true;
                }
                else if (((CPhysical *)pEntity)->m_nPhysicalFlags.bForceFullWaterCheck)
                    bUnderwater = true;
            }

            if (bUnderwater)
            {
                if (CVisibilityPlugins::InsertEntityIntoUnderwaterList(
                        pEntity, (ms_vecCameraPosition - pEntity->GetPosition()).Magnitude()))
                    continue;
            }
            else
            {
                if (CVisibilityPlugins::InsertEntityIntoSortedList(
                        pEntity, (ms_vecCameraPosition - pEntity->GetPosition()).Magnitude()))
                    continue;
            }
        }

#ifdef PLATFORM_3DS
        if (batchOpaquePeds && pEntity->GetIsTypePed() && batchedPedCount < MAX_BATCHED_PEDS)
        {
            batchedPeds[batchedPedCount++] = pEntity;
            continue;
        }
        if (batchStaticBuildings && batchedBuildingCount < MAX_BATCHED_BUILDINGS)
        {
            RpAtomic *pBuildingAtomic = PortGetEligibleStaticBuildingAtomic(pEntity);
            if (pBuildingAtomic != NULL && PortPipeCanQueueFarAtomic(pBuildingAtomic))
            {
                batchedBuildings[batchedBuildingCount] = pEntity;
                batchedBuildingAtomics[batchedBuildingCount] = pBuildingAtomic;
                batchedBuildingCount++;
                continue;
            }
        }
#endif

        RenderOneNonRoad(pEntity);
#ifdef PLATFORM_3DS
        PortRenderPartPoint();
#endif
    }

#ifdef PLATFORM_3DS
    PortRenderFarBegin();
    int32 visibleLods = PortDrawPassOn(PORT_PASS_FAR) ? ms_nNoOfVisibleLods : 0;
    const bool farAtomicFastPath =
        (batchedBuildingCount > 0 || visibleLods > 0) && PortRenderFarCanSubmitAtomic() &&
        !CPostEffects::IsVisionFXActive();
    uint32 fadingModelBits[8];
    if (farAtomicFastPath)
        PortBuildFadingModelFilter(fadingModelBits, &CVisibilityPlugins::m_alphaReallyDrawLastList);
    for (int32 i = 0; i < batchedBuildingCount; i++)
    {
        if (farAtomicFastPath &&
            PortTrySubmitFarAtomic(batchedBuildings[i], batchedBuildingAtomics[i], fadingModelBits, false))
            continue;
        RenderOneNonRoad(batchedBuildings[i]);
        PortRenderPartPoint();
    }
    unsigned long long cameraSpan = PortVisibilitySpanBegin(PORT_SPAN_CAMERA);
#endif
    float oldZShift = Scene.camera->zShift;
    RwCameraEndUpdate(Scene.camera);
    Scene.camera->zShift += gfLodZShift;
    RwCameraBeginUpdate(Scene.camera);
#ifdef PLATFORM_3DS
    PortVisibilitySpanEnd(PORT_SPAN_CAMERA, cameraSpan);
    for (int32 i = 0; i < visibleLods; i++)
    {
        if (farAtomicFastPath && PortTrySubmitFarLodEntity(ms_aVisibleLodPtrs[i], fadingModelBits))
            continue;
        RenderOneNonRoad(ms_aVisibleLodPtrs[i]);
        PortRenderPartPoint();
    }
#else
    for (int32 i = 0; i < ms_nNoOfVisibleLods; i++)
    {
        RenderOneNonRoad(ms_aVisibleLodPtrs[i]);
    }
#endif

#ifdef PLATFORM_3DS
    PortRenderFarEnd();
    cameraSpan = PortVisibilitySpanBegin(PORT_SPAN_CAMERA);
#endif
    RwCameraEndUpdate(Scene.camera);
    Scene.camera->zShift = oldZShift;
    RwCameraBeginUpdate(Scene.camera);
#ifdef PLATFORM_3DS
    PortVisibilitySpanEnd(PORT_SPAN_CAMERA, cameraSpan);
    // Render deferred GPU-skinned pedestrians while Core 2 builds the offloaded far list.
    const bool deferPedWeapons = batchedPedCount > 1 && !CPostEffects::IsVisionFXActive();
    if (deferPedWeapons)
        CVisibilityPlugins::PortBeginDeferredPedWeapons();
    for (int32 i = 0; i < batchedPedCount; i++)
    {
        RenderOneNonRoad(batchedPeds[i]);
        PortRenderPartPoint();
    }
    if (deferPedWeapons)
        CVisibilityPlugins::PortEndAndRenderDeferredPedWeapons();
    PortRenderCollectFarList();
#endif
}

void CRenderer::RenderFirstPersonVehicle()
{
    if (m_pFirstPersonVehicle)
    {
        bool bDontDrawWindows = false;
        CPlayerPed *pPlayer = CWorld::Players[0].pPed;
        if (pPlayer->GetWeapon()->GetWeaponType() == WEAPONTYPE_MICRO_UZI)
        {
            bDontDrawWindows = true;
            RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, (void *)80);
        }

        RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);

        RenderOneNonRoad(m_pFirstPersonVehicle);

        RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);

        if (bDontDrawWindows == true)
            RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, (void *)0);
    }
}

void CRenderer::RenderOneRoad(CEntity *pEntity)
{
    if (CPostEffects::IsVisionFXActive())
    {
        CPostEffects::FilterFX_StoreAndSetDayNightBalance();
        pEntity->Render();
        CPostEffects::FilterFX_RestoreDayNightBalance();
    }
    else
    {
        pEntity->Render();
    }
}

void CRenderer::RenderOneNonRoad(CEntity *pEntity)
{
    bool ResetColours;

    if (pEntity->GetIsTypePed() && ((CPed *)pEntity)->GetPedState() == PED_DRIVING)
        return;
#ifdef PLATFORM_3DS
    PortEntityScope outerEntity = PortEnterEntity(pEntity);
    unsigned long long vehicleSetup = PortVisibilityVehicleSetupBegin(pEntity->GetIsTypeVehicle());
#endif

    ResetColours = pEntity->SetupLighting();
#ifdef PLATFORM_3DS
    PortVisibilityVehicleSetupEnd(vehicleSetup);
#endif

    if (pEntity->GetIsTypeVehicle())
    {
        CVisibilityPlugins::SetupVehicleVariables((RpClump *)pEntity->GetRwObject());
        CVisibilityPlugins::InitAlphaAtomicList();
        CVehicle *pVehicle = (CVehicle *)pEntity;
#ifdef PLATFORM_3DS
        PORT_FRAME_SPLIT_DRAWN(rwObjectGetParent(pEntity->GetRwObject()));
        {
            PortVehiclePartScope crew(PORT_VEHICLE_CREW);
            pVehicle->RenderDriverAndPassengers();
        }
        vehicleSetup = PortVisibilityVehicleSetupBegin(true);
#else
        pVehicle->RenderDriverAndPassengers();
#endif
        pVehicle->SetupRender();
#ifdef PLATFORM_3DS
        PortVisibilityVehicleSetupEnd(vehicleSetup);
#endif
    }
    else if (!pEntity->m_nFlags.bBackfaceCulled)
    {
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
    }

    if (CPostEffects::IsVisionFXActive())
    {
        if (CPostEffects::m_bNightVision)
            CPostEffects::NightVisionSetLights();
        if (CPostEffects::m_bInfraredVision)
            CPostEffects::InfraredVisionSetLightsForDefaultObjects();
        CPostEffects::FilterFX_StoreAndSetDayNightBalance();
        pEntity->Render();
        CPostEffects::FilterFX_RestoreDayNightBalance();
    }
    else
    {
        pEntity->Render();
    }

    if (pEntity->GetIsTypeVehicle())
    {
        pEntity->m_nFlags.bImBeingRendered = true;
        CVisibilityPlugins::RenderAlphaAtomics();
        pEntity->m_nFlags.bImBeingRendered = false;
#ifdef PLATFORM_3DS
        vehicleSetup = PortVisibilityVehicleSetupBegin(true);
#endif
        ((CVehicle *)pEntity)->ResetAfterRender();
    }
    else if (!pEntity->m_nFlags.bBackfaceCulled)
    {
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);
    }

    pEntity->RemoveLighting(ResetColours);
#ifdef PLATFORM_3DS
    // Non-vehicles kept 0 from the first begin
    PortVisibilityVehicleSetupEnd(vehicleSetup);
    PortVisibilityLeave(outerEntity);
#endif
}

#ifdef PLATFORM_3DS
// Estimate projected bounding-sphere diameter across the 240-pixel-tall 3DS viewport.
static float PortEntityPixels(CEntity *pEntity)
{
    CVector centre;
    float radius;
    pEntity->PortGetBoundSphere(centre, radius);
    float dist = (centre - TheCamera.GetPosition()).Magnitude();
    const RwV2d *pVw = RwCameraGetViewWindow(TheCamera.m_pRwCamera);
    return dist > radius && pVw->y > 0.0f ? 240.0f * radius / (dist * pVw->y) : 240.0f;
}

PortEntityScope PortEnterEntity(CEntity *pEntity)
{
    if (!PortVisibilityCounting())
        return PortVisibilityEnter(NULL, NULL, PORT_ENTITY_REST, 0.0f);
    unsigned long long span = PortVisibilitySpanBegin(PORT_SPAN_ENTER);
    // Preserve the outer entity scope when CEntity::Render enters recursively.
    if (PortVisibilityEntered(pEntity)) {
        PortEntityScope same = PortVisibilityEnter(pEntity, NULL, PORT_ENTITY_REST, 0.0f);
        PortVisibilitySpanEnd(PORT_SPAN_ENTER, span);
        return same;
    }
    PortEntityClass entityClass = PORT_ENTITY_DETAIL;
    if (pEntity->GetIsTypePed())
        entityClass = PORT_ENTITY_CHARACTER;
    else if (pEntity->GetIsTypeVehicle())
        entityClass = PORT_ENTITY_VEHICLE;
    else if (CModelInfo::GetModelInfo(pEntity->GetModelIndex())->GetLodDistanceUnscaled() > 300.0f)
        entityClass = PORT_ENTITY_FAR;
    PortEntityScope outer = PortVisibilityEnter(pEntity, pEntity->GetLod(), entityClass, PortEntityPixels(pEntity));
    if (entityClass == PORT_ENTITY_VEHICLE) {
        CVehicleModelInfo *pVehicleInfo = (CVehicleModelInfo *)CModelInfo::GetModelInfo(pEntity->GetModelIndex());
        PortVisibilityVehicleDistance((pEntity->GetPosition() - TheCamera.GetPosition()).Magnitude(),
                                      pEntity->GetModelIndex(), pVehicleInfo->GetGameName());
    }
    PortVisibilitySpanEnd(PORT_SPAN_ENTER, span);
    return outer;
}
#endif

bool CEntity::SetupLighting()
{
    if (m_nFlags.bLightObject)
    {
        ActivateDirectional();
        // libGTASA's rows put the call alone on LightMult's line (1028:24) and the product in the argument (1029:49)
        float LightMult = CPointLights::GenerateLightsAffectingObject(&GetPosition(), NULL, this);
        SetLightColoursForPedsCarsAndObjects(LightMult * 0.5f);
        return true;
    }
    return false;
}

void CEntity::RemoveLighting(bool reset)
{
    if (reset)
    {
        SetAmbientColours();
        DeActivateDirectional();
        CPointLights::RemoveLightsAffectingObject();
    }
}

bool CObject::SetupLighting()
{
    if (m_nPhysicalFlags.bRenderScorched)
    {
        WorldReplaceNormalLightsWithScorched(Scene.world, 0.18f);
        return true;
    }
    if (m_nFlags.bLightObject)
    {
        ActivateDirectional();
        return CRenderer::SetupVehiclePedLights(this);
    }
    return false;
}

void CObject::RemoveLighting(bool reset)
{
    if (reset)
    {
        CRenderer::RemoveVehiclePedLights(this, reset);
        SetAmbientColours();
        DeActivateDirectional();
    }
}

inline bool CRenderer::SetupVehiclePedLights(CPhysical *pEntity)
{
    float LightMult;

    CCarFXRenderer::SetFxEnvMapLightMult(1.0f);
    if (pEntity->m_nPhysicalFlags.bRenderScorched)
    {
        WorldReplaceNormalLightsWithScorched(Scene.world, 0.18f);
        return false;
    }
    else
    {
        CVector Temp = pEntity->GetPosition();
        pEntity->m_lightingFromPointLights = 0.0f;
#ifdef PLATFORM_3DS
        float *pPointLightsTotal = (pEntity->GetIsTypePed() && ((CPed *)pEntity)->IsPlayer())
                                       ? &pEntity->m_lightingFromPointLights
                                       : NULL;
        LightMult = CPointLights::GenerateLightsAffectingObject(&Temp, pPointLightsTotal, pEntity);
#else
        LightMult = CPointLights::GenerateLightsAffectingObject(&Temp, &pEntity->m_lightingFromPointLights, pEntity);
#endif
        LightMult = CMaths::MultNorm(LightMult, TEST_BASE_LIGHTING_VAL +
                                                    CMaths::MultNorm(pEntity->GetLightingFromCol(true),
                                                                     1.0f - TEST_BASE_LIGHTING_VAL));
    }

    CCarFXRenderer::SetFxEnvMapLightMult(LightMult);
    SetLightColoursForPedsCarsAndObjects(LightMult);
    return true;
}

void CRenderer::RemoveVehiclePedLights(CPhysical *pEntity, bool ResetColours)
{
    if (!pEntity->m_nPhysicalFlags.bRenderScorched)
        CPointLights::RemoveLightsAffectingObject();
}

bool CPed::SetupLighting()
{
    ActivateDirectional();
    return CRenderer::SetupVehiclePedLights(this);
}

void CPed::RemoveLighting(bool reset)
{
    CRenderer::RemoveVehiclePedLights(this, reset);
    SetAmbientColours();
    DeActivateDirectional();
}

bool CVehicle::SetupLighting()
{
    ActivateDirectional();
    return CRenderer::SetupVehiclePedLights(this);
}

void CVehicle::RemoveLighting(bool reset)
{
    CRenderer::RemoveVehiclePedLights(this, reset);
    SetAmbientColours();
    DeActivateDirectional();
}

bool CCutsceneObject::SetupLighting()
{
    ActivateDirectional();
    return CRenderer::SetupVehiclePedLights(this);
}

void CCutsceneObject::RemoveLighting(bool reset)
{
    CRenderer::RemoveVehiclePedLights(this, reset);
    SetAmbientColours();
    DeActivateDirectional();
}

float CalcNewDelta(RwV2d *pStartPoint, RwV2d *pEndPoint)
{
    return (pEndPoint->x - pStartPoint->x) / (pEndPoint->y - pStartPoint->y);
}

void LimitFrustumVector(CVector &vec, const CVector &origin, float minZ)
{
    float ratio = (minZ - origin.z) / (vec.z - origin.z);

    vec = origin + (vec - origin) * ratio;
}

// (tagacc, 2026-11-15) MATCHES with the gbCameraStill dot product written out as `(x + z) + y` (cl evaluates the
// bracketed pair first, z ahead of x by rank, then y), cast to float. Was FAKEMATCH #2661 (accepted, class B on
// #3296): PC-only code, and Steam goes
// against it: VC10 gives Steam's bytes from DotProduct's x, y, z text, and from this one only with the cast (the inline's
// float store and reload) and then still in this term order. Every other order or bracket placement differs.
// (cl2661, 2026-11-18) The logging compiler on DotProduct's text: oldCameraView's .y and .z are $62 and $61, the
// globals' first pool's last free numbers, so their products tie (8fb0) and keep y, z; the forward row's y, z and x are
// $1024, $1026 and $1027, the globals' overflow pool. With one data global fewer anywhere in the function (probes:
// `m_loadingPriority = false;` or `m_pFirstPersonVehicle = NULL;` left out, before or after the test) forward.y takes
// $63, z and x $1025 and $1026, and DotProduct sums z, x, y, the original's order; two fewer would too, three wouldn't.
// So the original's text has one or two fewer globals-class symbols with the same code. Constants and called functions
// aren't in that class (15.0f merged into 16.0f, ScanBigBuildingList into ScanSectorList: no change). Same count: farPlane
// and pFrame through TheCamera.m_pRwCamera, pVw through the operator, a CCamera &, CMatrix & or forward reference, the
// position by reference, a copy constructor in the view's store, the statics in one declaration, later or in the test's
// block; value locals for the position or forward row, and statics with constructor arguments, change the code.
// (steamdr, 2026-11-15) Steam's VC10 copy is 56b1d0 (by hand: the only close Steam function). VC10 compiles this text
// to it byte for byte, so Steam backs the text as it is; the DotProduct's term order left is cl 13's symbol numbering
// only, which VC10 doesn't share.
// (fresh3, 2026-11-15) The text now follows libGTASA's rows everywhere (line-diff: no hunk of ours alone, same code):
// pVw is `RwCameraGetViewWindow(TheCamera.m_pRwCamera)`, as row 1275's one column (a macro, W3) and the missing
// Camera.h row (no RwCamera * operator) show, and each frustumTri block with its ScanWorld call is in braces (one tab
// deeper, as lscan read). The gap is still only the gbCameraStill DotProduct's term order, which is PC-only code (no
// rows, no Android text), so nothing backs a form there. Exact requirement from the commute log: each product
// (mul TheCamera.forward.c oldCameraView.c) ranks 32a + 64b + 30h (a the camera member's number, b oldCameraView's), so
// in units of 32 ours has y 1024 + 2*62 = z 1026 + 2*61 > x 1027 + 2*48 and keeps y, z, x; the original's z, x, y
// needs b.y <= 49 < b.z (or a.x 28 above a.y). oldCameraView.x is 48 because the whole static is numbered in pass 1;
// its .y and .z are split later from the globals pool's free list (62, 61). Tried, no change: a reference or CVector
// local for the forward vector, the two old-camera stores turned round, the test as one assignment, the statics
// declared the other way round; TheCamera.GetForward() and `gbCameraStill = false; if (...) = true;` are far worse.
// (sched, 2026-11-15) Every code byte is the original's now: libGTASA's columns put each frustumTri line's whole
// right-hand side at one column (1362-1371, 1389-1398; GetObjectsInFrustum's 2641-2646 too), so the original used a
// macro there, and WORLD_TO_SECTOR/WORLD_TO_LOD_SECTOR in LOD_SECTOR_TO_WORLD's bracket style give the last block the
// 24 #615 nodes the scheduler regions below needed (single brackets: 52 bytes; double for 50 only: 22). Left: the
// gbCameraStill DotProduct's terms, z x y in the original and y z x here (+13f, +152, +160; the static's .bss lines
// follow from them), unchanged by the macros; swapped arguments, GetMatrix().GetForward() and a swapped subtraction
// don't turn them.
// (t34, 2026-11-13) Not a case for comparisons turned round over loops (missed-techniques T2): this function has no
// loop, and its only comparisons are gbCameraStill's two float tests, which already compile to the original's
// `fcomp; test ah, 5; jp` and `test ah, 41h; je`. The sector walks are CWorldScan::ScanWorld's. Unchanged.
// Everything matches up to the second CWorldScan::ScanWorld, whose three pushes the original schedules among the first
// few frustumTri stores, as it does before the first one. Here they stay after all ten, for the same statements.
// Also tried: parenthesis searches, valued-locals probes (no change), each block in its own scope with its own array, two
// arrays, * 0.005f, casts. Only extra IL nodes move the pushes: the product terms of the second block's first six lines in
// parentheses give 76 bytes, nested 3-6 deep 36, so the pushes follow the node count of those lines, not a natural form
// (solo47, 2026-11-14) The four `frustumPoints[n] = CVector(...)` lines are without the `*(CVector *)&` cast now, as
// libGTASA's columns have them (13 characters fewer ahead of the code); the same 147 bytes.
// (na13, 2026-11-12) Android's `frustumPoints[5] = CVector(...)` without the cast (any of the four) is the same code, and
// 1 to 5 stores to distinct globals after m_pFirstPersonVehicle leave the pushes after the seventh store (the original:
// the second). In a scratch copy of this function the pushes' place in the last block moved with statements well before
// the first call (the `*= 0.2f` lines, the copies of points 5, 6, 9 and 10), and not with 0 to 15 declarations ahead of
// the callback, so it isn't a symbol number (docs/symptoms/2026-11-12-1637)
// (rgn, 2026-11-13) The pushes' place is a scheduler region (symptom 2026-11-13-0353): the block from oldCameraPosn to
// the end is one block of 82+82+82+23 sched nodes, and the pushes can't issue before the last region, which starts at
// the second block's frustumTri[3].y here. The original's last region starts at frustumTri[0].y, so the block needs
// exactly 24 more nodes ahead of that point: 20 bracket pairs (each first-block line as `((p.x / 50.0f) + 60.0f)`) give
// 22 bytes, 22 give 15, 24 give the original's code throughout, but the extra temporaries' numbers turn two TheCamera
// operands round in the gbCameraStill test (+13f, +152). No natural source of 24 nodes found (Android's text has none).
// (rgn2, 2026-11-13) The 24 aren't in the four 300-unit lines' form: Android's plain assignment, the source through
// *(CVector *)&, built from its components, 300.0f * v, (v * 300.0f) / farPlane, * (1.0f / farPlane), a CVector(...)
// round the whole value, and Vector.h's operator*(v, f) written out (either operand order) or taking its vector by
// value all keep the 16 #615s these lines have. Nor in the 0.2f lines: points 7, 8, 11 and 12 copied through
// CVector(...) or *(CVector *)& change nothing, and built from the scaled members change the code (1112 bytes).
// (lscan, 2026-11-14) Android's line table: both frustumTri blocks and their CWorldScan::ScanWorld calls are one indent
// deeper than m_loadingPriority (frustumTri[0].x's `=` at column 19, the calls at 3), so each block is in braces of its
// own (no condition row). Braces round each block, with the function's array or one of its own: the same 147 bytes.
void CRenderer::ScanWorld()
{
    static CVector oldCameraPosn;
    static CVector oldCameraView;
    const RwV2d *pVw = RwCameraGetViewWindow(TheCamera.m_pRwCamera);
    float farPlane = RwCameraGetFarClipPlane((RwCamera *)TheCamera);
    RwV3d frustumPoints[NUM_FRUSTUM_POINTS] = {
        {0.0f, 0.0f, 0.0f},
        {-pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, -pVw->y * farPlane, farPlane},
        {-pVw->x * farPlane, -pVw->y * farPlane, farPlane},
    };
    RwV2d frustumTri[5];
    RwFrame *pFrame = RwCameraGetFrame((RwCamera *)TheCamera);
    RwMatrix *pMatrix = RwFrameGetMatrix(pFrame);

    m_pFirstPersonVehicle = NULL;

    CVisibilityPlugins::InitAlphaEntityList();

    CWorld::AdvanceCurrentScanCode();

    if ((TheCamera.GetPosition() - oldCameraPosn).MagnitudeSqr() < 16.0f &&
        // Accepted as the original's (PC-only brackets, class B, #3296, maintainer 2026-11-20; was FAKEMATCH #2661).
        // DotProduct(TheCamera.m_cameraMatrix.GetForward(), oldCameraView) gives y, z, x; the original
        // has z, x, y
        (float)((TheCamera.m_cameraMatrix.GetForward().x * oldCameraView.x +
                 TheCamera.m_cameraMatrix.GetForward().z * oldCameraView.z) +
                TheCamera.m_cameraMatrix.GetForward().y * oldCameraView.y) > 0.98f)
        gbCameraStill = true;
    else
        gbCameraStill = false;

    oldCameraPosn = TheCamera.GetPosition();
    oldCameraView = TheCamera.m_cameraMatrix.GetForward();

    // #5729: the near scan reaches ms_fSectorScanDist, PC's SECTOR_SCAN_DIST (300 m) up to a Draw Distance of 1.8
    // (SetupDrawDistances)
    frustumPoints[5] = CVector(frustumPoints[1]) * ms_fSectorScanDist / farPlane;
    frustumPoints[6] = CVector(frustumPoints[2]) * ms_fSectorScanDist / farPlane;
    frustumPoints[7] = frustumPoints[5];
    frustumPoints[8] = frustumPoints[6];
    frustumPoints[7].x *= 0.2f;
    frustumPoints[8].x *= 0.2f;
    frustumPoints[7].y *= 0.2f;
    frustumPoints[8].y *= 0.2f;
    frustumPoints[9] = CVector(frustumPoints[3]) * ms_fSectorScanDist / farPlane;
    frustumPoints[10] = CVector(frustumPoints[4]) * ms_fSectorScanDist / farPlane;
    frustumPoints[11] = frustumPoints[9];
    frustumPoints[12] = frustumPoints[10];
    frustumPoints[11].x *= 0.2f;
    frustumPoints[12].x *= 0.2f;
    frustumPoints[11].y *= 0.2f;
    frustumPoints[12].y *= 0.2f;

    RwV3dTransformPoints(frustumPoints, frustumPoints, NUM_FRUSTUM_POINTS, pMatrix);

    m_loadingPriority = false;
    gCameraHeadingFwdX = -CMaths::Sin(ms_fCameraHeading);
    gCameraHeadingFwdY = CMaths::Cos(ms_fCameraHeading);

    {
        frustumTri[0].x = WORLD_TO_SECTOR(frustumPoints[0].x);
        frustumTri[0].y = WORLD_TO_SECTOR(frustumPoints[0].y);
        frustumTri[1].x = WORLD_TO_SECTOR(frustumPoints[5].x);
        frustumTri[1].y = WORLD_TO_SECTOR(frustumPoints[5].y);
        frustumTri[2].x = WORLD_TO_SECTOR(frustumPoints[6].x);
        frustumTri[2].y = WORLD_TO_SECTOR(frustumPoints[6].y);
        frustumTri[3].x = WORLD_TO_SECTOR(frustumPoints[9].x);
        frustumTri[3].y = WORLD_TO_SECTOR(frustumPoints[9].y);
        frustumTri[4].x = WORLD_TO_SECTOR(frustumPoints[10].x);
        frustumTri[4].y = WORLD_TO_SECTOR(frustumPoints[10].y);

        PORT_UPDATE(PORT_UPDATE_VIS_SECTORS, CWorldScan::ScanWorld(frustumTri, 5, ScanSectorList));
    }

    {
        frustumTri[0].x = WORLD_TO_LOD_SECTOR(frustumPoints[0].x);
        frustumTri[0].y = WORLD_TO_LOD_SECTOR(frustumPoints[0].y);
        frustumTri[1].x = WORLD_TO_LOD_SECTOR(frustumPoints[1].x);
        frustumTri[1].y = WORLD_TO_LOD_SECTOR(frustumPoints[1].y);
        frustumTri[2].x = WORLD_TO_LOD_SECTOR(frustumPoints[2].x);
        frustumTri[2].y = WORLD_TO_LOD_SECTOR(frustumPoints[2].y);
        frustumTri[3].x = WORLD_TO_LOD_SECTOR(frustumPoints[3].x);
        frustumTri[3].y = WORLD_TO_LOD_SECTOR(frustumPoints[3].y);
        frustumTri[4].x = WORLD_TO_LOD_SECTOR(frustumPoints[4].x);
        frustumTri[4].y = WORLD_TO_LOD_SECTOR(frustumPoints[4].y);

        PORT_UPDATE(PORT_UPDATE_VIS_LOD_SECTORS, CWorldScan::ScanWorld(frustumTri, 5, ScanBigBuildingList));
    }
}

void CRenderer::AddEntityToRenderList(CEntity *pEntity, float dist)
{
    PORT_VIS_SCOPE(PORT_UPDATE_VIS_ADD);
    CModelInfo::GetModelInfo(pEntity->GetModelIndex())->SetHasBeenPreRendered(false);
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    gPortVisAdded++;
#endif

    if (pEntity->m_nFlags.bDistanceFade)
    {
        if (CVisibilityPlugins::InsertEntityIntoSortedList(pEntity, dist))
            return;
    }
    else if (pEntity->m_nFlags.bDrawLast && CVisibilityPlugins::InsertEntityIntoSortedList(pEntity, dist))
    {
        pEntity->m_nFlags.bDistanceFade = false;
        return;
    }

    if (pEntity->GetNumLodChildren() > 0 && !pEntity->m_nFlags.bUnderwater)
    {
        if (ms_nNoOfVisibleLods >= MAX_VISIBLE_LOD_PTRS)  // #5729: PC wrote past the list
            return;
        ms_aVisibleLodPtrs[ms_nNoOfVisibleLods] = pEntity;
        ms_nNoOfVisibleLods++;
    }
    else
    {
        if (ms_nNoOfVisibleEntities >= MAX_VISIBLE_ENTITY_PTRS)  // #5729: PC wrote past the list
            return;
        ms_aVisibleEntityPtrs[ms_nNoOfVisibleEntities] = pEntity;
        ms_nNoOfVisibleEntities++;
    }
}

CRenderer::VisibilityState CRenderer::SetupMapEntityVisibility(CEntity *pEntity, CBaseModelInfo *pModelInfo, float dist,
                                                               bool doStream)
{
    if (!pEntity->m_nFlags.bTunnelTransition)
    {
        if (!ms_bRenderTunnels && pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
        if (!ms_bRenderOutsideTunnels && !pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
    }

    RwObject *pRwObject = pModelInfo->GetRwObject();
    CEntity *pLod = pEntity->GetLod();
    float fadeDist = LOD_FADE_LENGTH;
    float lodDist = pModelInfo->GetLodDistance();
    // Bound radii are non-negative, so skip loading collision bounds unless LOD exceeds far clip.
    if (lodDist > ms_fFarClipPlane)
        lodDist = CMaths::Min(lodDist, ms_fFarClipPlane + pModelInfo->GetColModel().GetBoundRadius());

    if (pLod == NULL)
    {
        float lodDistUnscaled = CMaths::Min(pModelInfo->GetLodDistanceUnscaled(), lodDist);
        if (lodDistUnscaled > 150.0f)
            fadeDist = (lodDistUnscaled * (1.0f / 15.0f)) + 10.0f;
        if (pEntity->m_nFlags.bIsBIGBuilding)
            lodDist *= ms_lowLodDistScale;
    }

    lodDist = GetMapEntityDrawDistance(pEntity, pModelInfo, lodDist);

    if (pRwObject == NULL)
    {
#ifdef PLATFORM_3DS
        gNeededNow = dist + fadeDist - LOD_FADE_LENGTH < lodDist;
#endif
        if (pLod && pLod->GetNumLodChildren() > 1 && dist + fadeDist - LOD_FADE_LENGTH < lodDist)
        {
            AddToLodRenderList(pEntity, dist);
            return ENTITY_STREAM_MODEL;
        }
    }
    else if (dist + fadeDist - LOD_FADE_LENGTH < lodDist)
    {
        if (pEntity->GetRwObject() == NULL)
        {
            pEntity->CreateRwObject();
            if (pEntity->GetRwObject() == NULL)
                return ENTITY_INVISIBLE;
        }
        if (!pEntity->m_nFlags.bIsVisible)
            return ENTITY_INVISIBLE;
#ifdef PLATFORM_3DS
        if (pEntity->GetIsOnScreen() && !pEntity->IsEntityOccluded())
#else
        if (pEntity->GetIsOnScreen() && !pEntity->IsEntityOccluded())
#endif
        {
            if (pModelInfo->GetAlpha() != MI_ALPHA_OPAQUE)
                pEntity->m_nFlags.bDistanceFade = true;
            else
                pEntity->m_nFlags.bDistanceFade = false;
            if (pLod)
            {
                if (pModelInfo->GetAlpha() == MI_ALPHA_OPAQUE)
                    pLod->AddLodChildRendered();
                if (pLod->GetNumLodChildren() > 1)
                {
                    AddToLodRenderList(pEntity, dist);
                    return ENTITY_INVISIBLE;
                }
            }
            return ENTITY_VISIBLE;
        }
        else
        {
            if (!pModelInfo->GetHasBeenPreRendered())
                pModelInfo->SetAlpha(MI_ALPHA_OPAQUE);
            pModelInfo->SetHasBeenPreRendered(false);
            return ENTITY_OFFSCREEN;
        }
    }

    if (pEntity->m_nFlags.bDontStream)
        return ENTITY_INVISIBLE;

    if (pRwObject && dist - LOD_FADE_LENGTH < lodDist)
    {
        if (pEntity->GetRwObject() == NULL)
        {
            pEntity->CreateRwObject();
            if (pEntity->GetRwObject() == NULL)
                return ENTITY_INVISIBLE;
        }
        if (!pEntity->m_nFlags.bIsVisible)
            return ENTITY_INVISIBLE;
#ifdef PLATFORM_3DS
        else if (pEntity->GetIsOnScreen() && !pEntity->IsEntityOccluded())
#else
        else if (pEntity->GetIsOnScreen() && !pEntity->IsEntityOccluded())
#endif
        {
            pEntity->m_nFlags.bDistanceFade = true;
            if (pEntity->GetLod() && pEntity->GetLod()->GetNumLodChildren() > 1)
            {
                AddToLodRenderList(pEntity, dist);
                return ENTITY_INVISIBLE;
            }
            AddEntityToRenderList(pEntity, dist);
            return ENTITY_INVISIBLE;
        }
        else
        {
            if (!pModelInfo->GetHasBeenPreRendered())
                pModelInfo->SetAlpha(MI_ALPHA_OPAQUE);
            pModelInfo->SetHasBeenPreRendered(false);
            return ENTITY_INVISIBLE;
        }
    }

#ifdef PLATFORM_3DS
    if (dist - (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f)) - gStreamLead < lodDist && doStream &&
        pEntity->m_nFlags.bIsVisible)
#else
    if (dist - (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f)) < lodDist && doStream && pEntity->m_nFlags.bIsVisible)
#endif
    {
        if (pEntity->GetRwObject() == NULL)
            pEntity->CreateRwObject();
        return ENTITY_STREAM_MODEL;
    }

    return ENTITY_INVISIBLE;
}

CRenderer::VisibilityState CRenderer::SetupEntityVisibility(CEntity *pEntity, float &dist)
{
    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
    CAtomicModelInfo *pAtomicModelInfo = pModelInfo->AsAtomicModelInfoPtr();
    int32 otherModel;
    bool doStream = true;
#ifdef PLATFORM_3DS
    gNeededNow = false;
#endif

    if (pEntity->GetIsTypeVehicle() && !pEntity->m_nFlags.bTunnelTransition)
    {
        if (!ms_bRenderTunnels && pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
        if (!ms_bRenderOutsideTunnels && !pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
    }

    if (pAtomicModelInfo == NULL)
    {
        if (pModelInfo->GetModelType() != MI_TYPE_CLUMP && pModelInfo->GetModelType() != MI_TYPE_WEAPON)
        {
            if (FindPlayerVehicle() == pEntity)
            {
                if (gbFirstPersonRunThisFrame && CReplay::Mode != REPLAY_MODE_PLAYBACK)
                {
                    int32 lastCam = TheCamera.Cams[TheCamera.ActiveCam].DirectionWasLooking;
                    if (FindPlayerVehicle()->GetBaseVehicleType() != VEHICLE_TYPE_BIKE ||
                        !((CBike *)FindPlayerVehicle())->m_nBikeFlags.bWheelieForCamera)
                    {
                        if (lastCam == LOOKING_FORWARD)
                            return ENTITY_OFFSCREEN;
                        if (pEntity->GetModelIndex() == MODEL_RHINO || pEntity->GetModelIndex() == MODEL_COACH ||
                            TheCamera.m_bInATunnelAndABigVehicle)
                            return ENTITY_OFFSCREEN;
                        if (lastCam == LOOKING_BEHIND &&
                            (((CVehicle *)pEntity)->pHandling->mFlags & MF_NO_1STPERSON_LOOKBEHIND))
                            return ENTITY_OFFSCREEN;
                        if (lastCam != LOOKING_BEHIND || ((CVehicle *)pEntity)->GetBaseVehicleType() != VEHICLE_TYPE_BOAT ||
                            pEntity->GetModelIndex() == MODEL_REEFER || pEntity->GetModelIndex() == MODEL_TROPIC ||
                            pEntity->GetModelIndex() == MODEL_PREDATOR || pEntity->GetModelIndex() == MODEL_SKIMMER)
                        {
                            m_pFirstPersonVehicle = pEntity;
                            return ENTITY_OFFSCREEN;
                        }
                    }
                }
            }

            if (pEntity->GetRwObject() == NULL)
                return ENTITY_INVISIBLE;
            if (!pEntity->m_nFlags.bIsVisible &&
                !(CMirrors::TypeOfMirror != CMirrors::MIRTYPE_NONE && pEntity->GetModelIndex() == 0))
                return ENTITY_INVISIBLE;
            if (!pEntity->IsInCurrentArea() && pEntity->GetIsTypeVehicle())
                return ENTITY_INVISIBLE;
            if (!pEntity->GetIsOnScreen() || pEntity->IsEntityOccluded())
                return ENTITY_OFFSCREEN;
            if (pEntity->m_nFlags.bDrawLast)
            {
                pEntity->m_nFlags.bDistanceFade = false;
                AddEntityToRenderList(pEntity, (pEntity->GetPosition() - ms_vecCameraPosition).Magnitude());
                return ENTITY_INVISIBLE;
            }
            return ENTITY_VISIBLE;
        }
    }
    else if (pModelInfo->GetModelType() == MI_TYPE_TIME)
    {
        CTimeInfo *pTimeInfo = pModelInfo->GetTimeInfo();
        otherModel = pTimeInfo->GetOtherTimeModel();
        if (!CClock::GetIsTimeInRange(pTimeInfo->GetTimeOn(), pTimeInfo->GetTimeOff()))
        {
            if (otherModel == -1 || CModelInfo::GetModelInfo(otherModel)->GetRwObject())
            {
                pEntity->DeleteRwObject();
                return ENTITY_INVISIBLE;
            }
            doStream = false;
        }
        else
        {
            if (otherModel != -1 && CModelInfo::GetModelInfo(otherModel)->GetRwObject())
                pModelInfo->SetAlpha(MI_ALPHA_OPAQUE);
        }
    }
    else if (pEntity->m_nFlags.bDontStream)
    {
        if (pEntity->GetRwObject() == NULL)
            return ENTITY_INVISIBLE;
        if (!pEntity->m_nFlags.bIsVisible &&
            !(CMirrors::TypeOfMirror != CMirrors::MIRTYPE_NONE && pEntity->GetModelIndex() == 0))
            return ENTITY_INVISIBLE;
        if (!pEntity->GetIsOnScreen() || pEntity->IsEntityOccluded())
            return ENTITY_OFFSCREEN;
        if (pEntity->m_nFlags.bDrawLast)
        {
            if (CVisibilityPlugins::InsertEntityIntoSortedList(
                    pEntity, (pEntity->GetPosition() - ms_vecCameraPosition).Magnitude()))
            {
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
                gPortVisAdded++;
#endif
            }
            pEntity->m_nFlags.bDistanceFade = false;
            return ENTITY_INVISIBLE;
        }
        return ENTITY_VISIBLE;
    }

    if (!pEntity->IsInCurrentArea())
        return ENTITY_INVISIBLE;

    if (!pEntity->m_nFlags.bTunnelTransition)
    {
        if (!ms_bRenderTunnels && pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
        if (!ms_bRenderOutsideTunnels && !pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
    }

    CVector distV;
    CEntity *pLod = pEntity->GetLod();
    if (pLod)
        distV = pLod->GetPosition();
    else
        distV = pEntity->GetPosition();
    distV -= ms_vecCameraPosition;

    float maxLodDist = pModelInfo->GetLodDistance();
    if (maxLodDist > ms_fFarClipPlane)
        maxLodDist = CMaths::Min(maxLodDist, ms_fFarClipPlane + pModelInfo->GetColModel().GetBoundRadius());
    if (pLod == NULL && pEntity->m_nFlags.bIsBIGBuilding)
        maxLodDist *= ms_lowLodDistScale;
    float maxDist = maxLodDist;
    if (!pEntity->m_nFlags.bDontStream)
    {
        if (doStream && pEntity->m_nFlags.bIsVisible)
        {
#ifdef PLATFORM_3DS
            maxDist += (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f)) + gStreamLead;
#else
            maxDist += (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f));
#endif
        }
        else if (pModelInfo->GetRwObject() != NULL)
        {
            maxDist += LOD_FADE_LENGTH;
        }
    }
    float distSq = distV.MagnitudeSqr();
    if (maxDist <= 0.0f || distSq >= (maxDist + 0.01f) * (maxDist + 0.01f))
        return ENTITY_INVISIBLE;

    dist = CMaths::Sqrt(distSq);

    // An entity whose draw range goes past the near scan's edge fades out at the edge instead of being cut off there.
    // PC's edge is 300 m; #5729: the scan's own reach, ms_fSectorScanDist, which is 300 m up to a Draw Distance of 1.8
    if (dist > ms_fSectorScanDist)
    {
        float lodDist = pModelInfo->GetLodDistance();
        if (ms_fSectorScanDist < lodDist && lodDist + LOD_FADE_LENGTH > dist)
            dist += lodDist - ms_fSectorScanDist;
    }

    return SetupMapEntityVisibility(pEntity, pModelInfo, dist, doStream);
}

CRenderer::VisibilityState CRenderer::SetupBigBuildingVisibility(CEntity *pEntity, float &dist)
{
    CLodAtomicModelInfo *pModelInfo = (CLodAtomicModelInfo *)CModelInfo::GetModelInfo(pEntity->GetModelIndex());
    int32 otherModel;
    bool doStream = true;

    if (!pEntity->IsInCurrentArea())
        return ENTITY_INVISIBLE;

    if (pModelInfo->GetModelType() == MI_TYPE_TIME)
    {
        CTimeInfo *pTimeInfo = pModelInfo->GetTimeInfo();
        otherModel = pTimeInfo->GetOtherTimeModel();
        if (!CClock::GetIsTimeInRange(pTimeInfo->GetTimeOn(), pTimeInfo->GetTimeOff()))
        {
            if (otherModel == -1 || CModelInfo::GetModelInfo(otherModel)->GetRwObject())
            {
                pEntity->DeleteRwObject();
                return ENTITY_INVISIBLE;
            }
            doStream = false;
        }
        else
        {
            if (otherModel != -1 && CModelInfo::GetModelInfo(otherModel)->GetRwObject())
                pModelInfo->SetAlpha(MI_ALPHA_OPAQUE);
        }
    }
    else if (pModelInfo->GetModelType() == MI_TYPE_VEHICLE)
    {
        if (pEntity->IsVisible() && !pEntity->IsEntityOccluded())
            return ENTITY_VISIBLE;
        return ENTITY_INVISIBLE;
    }

    CEntity *pLod = pEntity->GetLod();
    if (pEntity->HasLodChildBeenRendered())
    {
        CVector distV = pLod ? pLod->GetPosition() : pEntity->GetPosition();
        distV -= ms_vecCameraPosition;
        dist = distV.Magnitude();
        if (pLod)
            pLod->AddLodChildRendered();
        if (pEntity->GetNumLodChildren() > 1)
            AddToLodRenderList(pEntity, dist);
        else
            pEntity->ResetLodRenderedCounter();
        if (pEntity->GetRwObject() == NULL)
            pEntity->CreateRwObject();
        return ENTITY_STREAM_MODEL;
    }

    if (!pEntity->m_nFlags.bTunnelTransition)
    {
        if (!ms_bRenderTunnels && pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
        if (!ms_bRenderOutsideTunnels && !pEntity->m_nFlags.bTunnel)
            return ENTITY_INVISIBLE;
    }

    CVector distV = pLod ? pLod->GetPosition() : pEntity->GetPosition();
    distV -= ms_vecCameraPosition;

    float maxLodDist = pModelInfo->GetLodDistance();
    if (maxLodDist > ms_fFarClipPlane)
        maxLodDist = CMaths::Min(maxLodDist, ms_fFarClipPlane + pModelInfo->GetColModel().GetBoundRadius());
    if (pLod == NULL && pEntity->m_nFlags.bIsBIGBuilding)
        maxLodDist *= ms_lowLodDistScale;
    float maxDist = maxLodDist;
    if (!pEntity->m_nFlags.bDontStream)
    {
        if (doStream && pEntity->m_nFlags.bIsVisible)
        {
#ifdef PLATFORM_3DS
            maxDist += (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f)) + gStreamLead;
#else
            maxDist += (LOD_FADE_LENGTH + (LOD_FADE_LENGTH + 10.0f));
#endif
        }
        else if (pModelInfo->GetRwObject() != NULL)
        {
            maxDist += LOD_FADE_LENGTH;
        }
    }
    float distSq = distV.MagnitudeSqr();
    if (maxDist <= 0.0f || distSq >= (maxDist + 0.01f) * (maxDist + 0.01f))
        return ENTITY_INVISIBLE;

    dist = CMaths::Sqrt(distSq);

    VisibilityState rt = SetupMapEntityVisibility(pEntity, pModelInfo, dist, doStream);
    if (rt == ENTITY_VISIBLE && pEntity->GetNumLodChildren() > 1)
    {
        if (pLod && pModelInfo->GetAlpha() == MI_ALPHA_OPAQUE)
            pLod->AddLodChildRendered();
        AddToLodRenderList(pEntity, dist);
        return ENTITY_INVISIBLE;
    }
    return rt;
}

// libGTASA inlines this everywhere; its abstract DIE is flat, pSector declared first (1973) and pRSector next (1974),
// with GetRepeatSector inlined from 1976 and GetSector from 1989, inside the test's arm (1986:18, body rows 1990:16 one
// tab deeper). An r15c splice of this form into Android's file gives the same scopes and depths. ppPtrList's line is
// 1980; whether it is initialised there has no row
void CRenderer::ConstructPtrList(Int32 BlockX, Int32 BlockY)
{
    CSector *pSector;
    CRepeatSector *pRSector;

    pRSector = &CWorld::GetRepeatSector(BlockX, BlockY);

    CPtrList **ppPtrList = (CPtrList **)PC_Scratch;

    if (BlockX >= 0 && BlockY >= 0 && BlockX < NUM_SECTORS_X && BlockY < NUM_SECTORS_Y)
    {
        pSector = &CWorld::GetSector(BlockX, BlockY);
        ppPtrList[0] = &pSector->GetOverlapBuildingPtrList();
        ppPtrList[1] = &pRSector->GetOverlapObjectPtrList();
        ppPtrList[2] = &pRSector->GetOverlapVehiclePtrList();
        ppPtrList[3] = &pRSector->GetOverlapPedPtrList();
        ppPtrList[4] = &pSector->GetOverlapDummyPtrList();
    }
    else
    {
        ppPtrList[0] = NULL;
        ppPtrList[1] = &pRSector->GetOverlapObjectPtrList();
        ppPtrList[2] = &pRSector->GetOverlapVehiclePtrList();
        ppPtrList[3] = &pRSector->GetOverlapPedPtrList();
        ppPtrList[4] = NULL;
    }
}

// Streaming ahead of a moving camera (#5721, #5705): sa.ini's [Game] StreamingLookAheadMs, how far ahead in time, 0 to
// 5000 (UserSettings.cpp's NamedKeys has the same default); 0 is PC's. Read once
#ifdef PLATFORM_3DS
#define STREAMING_LOOK_AHEAD_MS 0
#else
#define STREAMING_LOOK_AHEAD_MS 2000
#endif
static int32 ChosenLookAhead = -1;

static int32 GetLookAheadMs()
{
    if (ChosenLookAhead < 0)
    {
        // UserSettingsGetNamed checks the value (UserSettings.cpp's NamedKeys) and says on stderr when it can't take one
        char value[16];
        ChosenLookAhead = UserSettingsGetNamed("StreamingLookAheadMs", value, sizeof(value)) ? atoi(value)
                                                                                                : STREAMING_LOOK_AHEAD_MS;
    }
    return ChosenLookAhead;
}

// the point RequestModelsAhead scans round: where the camera will be (real name unknown: ours, #5721)
static CVector gvecAheadPosn;

// RequestModelsAhead's sector callback: as ScanSectorList_RequestModels, but for the map's entities within their draw
// range of the camera's place ahead, whose models aren't loaded, with streaming's own tests (StreamingDontDelete,
// DontStream, visible, the time of day: AddModelsToRequestList's ProcessEntitiesInSectorList). Real name unknown
static void ScanPtrList_RequestModelsAhead(CPtrList &ptrList)
{
    for (CPtrNode *pNode = ptrList.GetHeadPtr(); pNode; pNode = pNode->GetNextPtr())
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        if (pEntity->GetScanCode() == CWorld::GetCurrentScanCode())
            continue;
        pEntity->SetScanCode(CWorld::GetCurrentScanCode());
        if (CStreaming::HasModelLoaded(pEntity->GetModelIndex()) || pEntity->m_nFlags.bStreamingDontDelete ||
            pEntity->m_nFlags.bDontStream || !pEntity->m_nFlags.bIsVisible)
            continue;
        if (CRenderer::ShouldModelBeStreamed(pEntity, gvecAheadPosn, CRenderer::ms_fSectorScanDist))
            CStreaming::RequestModel(pEntity->GetModelIndex(), 0);
    }
}

static void ScanSectorList_RequestModelsAhead(Int32 BlockX, Int32 BlockY)
{
    if (BlockX < 0 || BlockY < 0 || BlockX >= NUM_SECTORS_X || BlockY >= NUM_SECTORS_Y)
        return;
    CSector *pSector = &CWorld::GetSector(BlockX, BlockY);
    CRepeatSector *pRSector = &CWorld::GetRepeatSector(BlockX, BlockY);
    ScanPtrList_RequestModelsAhead(pSector->GetOverlapBuildingPtrList());
    ScanPtrList_RequestModelsAhead(pSector->GetOverlapDummyPtrList());
    ScanPtrList_RequestModelsAhead(pRSector->GetOverlapObjectPtrList());
}

// New (#5721, #5705): PC asks for a model only once its entity is on screen in a sector ScanWorld scans (within 300 m
// of the camera, SECTOR_SCAN_DIST) and within 50 m of its draw range, so moving fast, a model was asked for a fraction
// of a second before it was drawn, and one with a draw range over 300 m not before it was due. This also asks for the
// models in view of where the camera will be StreamingLookAheadMs from now at its current speed: ScanWorld's sector
// triangle moved there, for entities within their draw range of that place. The speed is the camera's own (any
// vehicle, a cutscene's or a script's camera), from its movement over game time, smoothed, and taken as 0 after a
// jump (a cut or a teleport). Off (0), or standing, it does nothing, as PC
void CRenderer::RequestModelsAhead()
{
    static CVector lastPosn;
    static uint32 lastTime;
    static CVector velocity;
    CVector posn = TheCamera.GetPosition();
    uint32 time = CTimer::GetTimeInMilliseconds();
    uint32 elapsed = time - lastTime;
    int32 lookAhead = GetLookAheadMs();

    if (elapsed > 0 && elapsed < 1000)
    {
        CVector moved = (posn - lastPosn) / (elapsed / 1000.0f);
        // over 300 m/s is a cut or a teleport, not movement: the speed starts again from it
        if (moved.MagnitudeSqr() > 300.0f * 300.0f)
            velocity = CVector(0.0f, 0.0f, 0.0f);
        else
        {
            // about a quarter of a second's smoothing, at any frame rate
            float blend = CMaths::Min(1.0f, elapsed / 250.0f);
            velocity = velocity * (1.0f - blend) + moved * blend;
        }
    }
    else if (elapsed != 0)
        velocity = CVector(0.0f, 0.0f, 0.0f);
    lastPosn = posn;
    lastTime = time;

    if (lookAhead == 0 || CStreaming::IsStreamingDisabled() || CGame::currArea != AREA_MAIN_MAP)
        return;
    CVector ahead = velocity * (lookAhead / 1000.0f);
    // under 10 m ahead, what ScanWorld asks for already covers it
    if (ahead.MagnitudeSqr() < 10.0f * 10.0f)
        return;
    gvecAheadPosn = posn + ahead;

    // ScanWorld's triangle (the camera, then its frustum's four far corners at its near scan's reach), moved ahead
    const RwV2d *pVw = RwCameraGetViewWindow(TheCamera.m_pRwCamera);
    const float reach = ms_fSectorScanDist;  // #5729: SECTOR_SCAN_DIST up to a Draw Distance of 1.8
    RwV3d points[5] = {
        {0.0f, 0.0f, 0.0f},
        {-pVw->x * reach, pVw->y * reach, reach},
        {pVw->x * reach, pVw->y * reach, reach},
        {pVw->x * reach, -pVw->y * reach, reach},
        {-pVw->x * reach, -pVw->y * reach, reach},
    };
    RwV3dTransformPoints(points, points, 5, RwFrameGetMatrix(RwCameraGetFrame(TheCamera.m_pRwCamera)));
    RwV2d tri[5];
    for (int32 i = 0; i < 5; i++)
    {
        tri[i].x = WORLD_TO_SECTOR(points[i].x + ahead.x);
        tri[i].y = WORLD_TO_SECTOR(points[i].y + ahead.y);
    }
    CWorld::AdvanceCurrentScanCode();
    CWorldScan::ScanWorld(tri, 5, ScanSectorList_RequestModelsAhead);
}

// Streaming while flying high (#5704): sa.ini's [Game] SkyStreaming, 1 (none or one it can't read) or 0. Read once
static int32 ChosenSkyStreaming = -1;

static bool GetSkyStreaming()
{
    if (ChosenSkyStreaming < 0)
    {
        // UserSettingsGetNamed checks the value (UserSettings.cpp's NamedKeys) and says on stderr when it can't take one
        char value[16];
#ifdef PLATFORM_3DS
        ChosenSkyStreaming = UserSettingsGetNamed("SkyStreaming", value, sizeof(value)) ? atoi(value) : 0;
#else
        ChosenSkyStreaming = UserSettingsGetNamed("SkyStreaming", value, sizeof(value)) ? atoi(value) : 1;
#endif
    }
    return ChosenSkyStreaming != 0;
}

void CRenderer::ScanSectorList(Int32 BlockX, Int32 BlockY)
{
    int32 i = NUM_SCAN_LISTS;
    float DiffX, DiffY;
    VisibilityState visState;
    CPtrNode *pNode;
    float distance;
    bool bPrioritySector = false;

    // WORLD_TO_SECTOR backwards, and half a sector on: the sector's centre
    float sectorCentreX = (BlockX - 60) * 50.0f + 25.0f;
    float sectorCentreY = (BlockY - 60) * 50.0f + 25.0f;
    float diffX = sectorCentreX - ms_vecCameraPosition.x;
    float diffY = sectorCentreY - ms_vecCameraPosition.y;
    float distSqr = diffX * diffX + diffY * diffY;
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_SECTORS, 1);

    if (distSqr < 10000.0f)
        bPrioritySector = true;
    else
    {
        // Equivalent to |LimitRadianAngle(atan2(-diffX, diffY) - ms_fCameraHeading)| < 0.36.
        static const float kCosPrioritySq = 0.87590283f;
        float dot = diffX * gCameraHeadingFwdX + diffY * gCameraHeadingFwdY;
        if (dot > 0.0f && dot * dot > kCosPrioritySq * distSqr)
            bPrioritySector = true;
    }

    // A fix of PC's pop-in when flying high (#5704, #5705): PC asked for no on-screen model at all while
    // ms_bInTheSky was set (the player in a vehicle more than 50 m over the ground and 10 m over the buildings, on the
    // main map), so anything without a LOD (trees, props) stayed blank until the plane came down: about 28 entities a
    // frame at every frame rate in a flight 80 m up. Now, unless sa.ini's SkyStreaming is 0, the priority sectors
    // (within 100 m, or within 0.36 rad of the camera's heading) still ask for theirs, with PC's occlusion and
    // m_loadingPriority as they were; the rest of the wide view still asks for nothing, as on PC
    bool bRequestOnScreen = !ms_bInTheSky || (bPrioritySector && GetSkyStreaming());

    ConstructPtrList(BlockX, BlockY);

    CPtrList **ppPtrListArray = (CPtrList **)PC_Scratch;
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    unsigned nodes = 0;
#endif
    while (i--)
    {
        if (*ppPtrListArray != NULL)
        {
            pNode = (*ppPtrListArray)->GetHeadPtr();
            while (pNode)
            {
                CEntity *pEntity = (CEntity *)pNode->GetPtr();
                pNode = pNode->GetNextPtr();
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
                nodes++;
#endif

                if (pEntity->GetScanCode() == CWorld::GetCurrentScanCode())
                    continue;
                pEntity->SetScanCode(CWorld::GetCurrentScanCode());
                pEntity->m_nFlags.bOffscreen = false;

#ifdef PLATFORM_3DS
                CEntity::PortDecisionBegin();
                PortVisibilityTest(true);
                PORT_VIS_DECISION(PORT_UPDATE_COUNT_VIS_DECISIONS);
                PORT_VIS_PART(PORT_UPDATE_VIS_DECIDE, visState = SetupEntityVisibility(pEntity, distance));
                PortVisibilityTest(false);
#else
                visState = SetupEntityVisibility(pEntity, distance);
#endif
                switch (visState)
                {
                case ENTITY_STREAM_MODEL:
                    if (!CStreaming::IsStreamingDisabled() && pEntity->GetIsOnScreen() && bRequestOnScreen)
                    {
                        bool bPriorityEntity = false;
                        if (CStreaming::HasModelLoaded(pEntity->GetModelIndex()))
                            bPriorityEntity = bPrioritySector;
                        else
                        {
                            if (pEntity->IsEntityOccluded() == false)
                                bPriorityEntity = bPrioritySector;
                            if (bPriorityEntity)
                                m_loadingPriority = true;
#ifdef PLATFORM_3DS
                            if (gNeededNow && !pEntity->IsEntityOccluded())
                                PortStreamMissingInView();
#endif
                        }
                        if (bPriorityEntity || !m_loadingPriority || CStreaming::GetNumberModelsRequested() < 1)
#ifdef PLATFORM_3DS
                            // Prioritize streaming requests by camera distance for visible unloaded models.
                            PORT_VIS_PART(PORT_UPDATE_VIS_REQUEST,
                                          CStreaming::RequestModelInView(pEntity->GetModelIndex(), distance));
#else
                            CStreaming::RequestModel(pEntity->GetModelIndex(), 0);
#endif
                    }
                    break;
                case ENTITY_VISIBLE:
                    AddEntityToRenderList(pEntity, distance);
                    break;
                case ENTITY_INVISIBLE:
                    if (!CGlass::IsObjectGlass(pEntity))
                        break;
                case ENTITY_OFFSCREEN:
                    pEntity->m_nFlags.bOffscreen = true;
                    if (pEntity->m_nFlags.bHasPreRenderEffects)
                    {
                        float DistNotVisible;
                        DiffX = ms_vecCameraPosition.x - pEntity->GetPosition().x;
                        DistNotVisible = 30.0f;
                        if (pEntity->GetIsTypeVehicle() && ((CVehicle *)pEntity)->m_nVehicleFlags.bAlwaysSkidMarks)
                            DistNotVisible = 200.0f;
                        if (DiffX > -DistNotVisible && DiffX < DistNotVisible)
                        {
                            DiffY = ms_vecCameraPosition.y - pEntity->GetPosition().y;
                            if (DiffY > -DistNotVisible && DiffY < DistNotVisible)
                            {
                                if (ms_nNoOfInVisibleEntities < MAX_INVISIBLE_ENTITY_PTRS - 1)
                                {
                                    ms_aInVisibleEntityPtrs[ms_nNoOfInVisibleEntities] = pEntity;
                                    ms_nNoOfInVisibleEntities++;
                                }
                            }
                        }
                    }
                    break;
                }
                PORT_VIS_DECISION_END();
#ifdef PLATFORM_3DS
                CEntity::PortDecisionEnd();
#endif
            }
        }
        ppPtrListArray++;
    }
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
    if (nodes)
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_NODES, nodes);
#endif
}

// #5721: sa.ini's [Game] StreamingBigBuildingsInView, 1 (none or one it can't read) or 0 (PC's). Read once
static int32 ChosenBigBuildingsInView = -1;

static bool GetBigBuildingsInView()
{
    if (ChosenBigBuildingsInView < 0)
    {
        // UserSettingsGetNamed checks the value (UserSettings.cpp's NamedKeys) and says on stderr when it can't take one
        char value[16];
#ifdef PLATFORM_3DS
        ChosenBigBuildingsInView =
            UserSettingsGetNamed("StreamingBigBuildingsInView", value, sizeof(value)) ? atoi(value) : 0;
#else
        ChosenBigBuildingsInView =
            UserSettingsGetNamed("StreamingBigBuildingsInView", value, sizeof(value)) ? atoi(value) : 1;
#endif
    }
    return ChosenBigBuildingsInView != 0;
}

void CRenderer::ScanBigBuildingList(Int32 BlockX, Int32 BlockY)
{
    if (BlockX >= 0 && BlockY >= 0 && BlockX < NUM_LOD_SECTORS_X && BlockY < NUM_LOD_SECTORS_Y)
    {
        CPtrList *pList = &CWorld::GetLodPtrList(BlockX, BlockY);
        VisibilityState visState;
        CPtrNode *pNode = pList->GetHeadPtr();
        int32 time;  // unused: libGTASA's DWARF declares it here, with no location
        float distance;
        bool bPrioritySector = false;

        float sectorCentreX = LOD_SECTOR_TO_WORLD(BlockX) + 100.0f;
        float sectorCentreY = LOD_SECTOR_TO_WORLD(BlockY) + 100.0f;
        float diffX = sectorCentreX - ms_vecCameraPosition.x;
        float diffY = sectorCentreY - ms_vecCameraPosition.y;
        float distSqr = diffX * diffX + diffY * diffY;
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_LOD_SECTORS, 1);

        if (distSqr < 80000.0f)
            bPrioritySector = true;
        else
        {
            // Equivalent to |LimitRadianAngle(atan2(-diffX, diffY) - ms_fCameraHeading)| <= 0.7.
            static const float kCosLodPrioritySq = 0.58498359f;
            float dot = diffX * gCameraHeadingFwdX + diffY * gCameraHeadingFwdY;
            if (dot > 0.0f && dot * dot >= kCosLodPrioritySq * distSqr)
                bPrioritySector = true;
        }

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        unsigned nodes = 0;
#endif
        for (; pNode; pNode = pNode->GetNextPtr())
        {
            CEntity *pEntity = (CEntity *)pNode->GetPtr();
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
            nodes++;
#endif
            if (pEntity->GetScanCode() == CWorld::GetCurrentScanCode())
                continue;
            pEntity->SetScanCode(CWorld::GetCurrentScanCode());

#ifdef PLATFORM_3DS
            CEntity::PortDecisionBegin();
            PortVisibilityTest(true);
            PORT_VIS_DECISION(PORT_UPDATE_COUNT_VIS_LOD_DECISIONS);
            PORT_VIS_PART(PORT_UPDATE_VIS_DECIDE, visState = SetupBigBuildingVisibility(pEntity, distance));
            PortVisibilityTest(false);
#else
            visState = SetupBigBuildingVisibility(pEntity, distance);
#endif

            switch (visState)
            {
            case ENTITY_STREAM_MODEL:
                // A fix of PC's distant pop-in (#5721, #5705): PC asked for a big building's or a LOD's model only in a
                // priority sector (within 283 m, or within 0.7 rad of the camera's heading), so one in view further
                // off to the side stayed blank until the camera turned to it: in a 60 m/s drive through LS, buildings
                // 400-900 m away with no LOD were missing for up to 8 s, about 1.8 a frame. Now, unless sa.ini's
                // StreamingBigBuildingsInView is 0, one on screen is asked for wherever it is; with #5719's memory
                // budget it costs about 1 MB
                if (!CStreaming::IsStreamingDisabled() &&
                    (bPrioritySector || (GetBigBuildingsInView() && pEntity->GetIsOnScreen())))
                {
                    bool bPriorityEntity;  // unused: libGTASA's DWARF declares it here, with no location
#ifdef PLATFORM_3DS
                    PORT_VIS_PART(PORT_UPDATE_VIS_REQUEST,
                                  CStreaming::RequestModelInView(pEntity->GetModelIndex(), distance));
#else
                    CStreaming::RequestModel(pEntity->GetModelIndex(), 0);
#endif
                }
                break;
            case ENTITY_VISIBLE:
                AddEntityToRenderList(pEntity, distance + 0.01f);
                pEntity->m_nFlags.bOffscreen = false;
                break;
            }
            PORT_VIS_DECISION_END();
#ifdef PLATFORM_3DS
            CEntity::PortDecisionEnd();
#endif
        }
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
        if (nodes)
            PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_LOD_NODES, nodes);
#endif
    }
}

void CRenderer::ScanSectorList_RequestModels(Int32 BlockX, Int32 BlockY)
{
    CSector *pSector;
    CRepeatSector *pRSector;

    if (BlockX >= 0 && BlockY >= 0 && BlockX < NUM_SECTORS_X && BlockY < NUM_SECTORS_Y)
    {
        pRSector = &CWorld::GetRepeatSector(BlockX, BlockY);
        pSector = &CWorld::GetSector(BlockX, BlockY);

        ScanPtrList_RequestModels(pSector->GetOverlapBuildingPtrList());
        ScanPtrList_RequestModels(pSector->GetOverlapDummyPtrList());
        ScanPtrList_RequestModels(pRSector->GetOverlapObjectPtrList());
    }
}

void CRenderer::ScanPtrList_RequestModels(CPtrList &ptrList)
{
    CPtrNode *pNode = ptrList.GetHeadPtr();
    while (pNode)
    {
        CEntity *pEntity = (CEntity *)pNode->GetPtr();
        pNode = pNode->GetNextPtr();
        if (pEntity->GetScanCode() != CWorld::GetCurrentScanCode())
        {
            pEntity->SetScanCode(CWorld::GetCurrentScanCode());
            if (ShouldModelBeStreamed(pEntity, ms_vecCameraPosition, ms_fFarClipPlane))
                CStreaming::RequestModel(pEntity->GetModelIndex(), gStreamingFlags);
        }
    }
}

void CRenderer::RequestObjectsInDirection(const CVector &posn, float heading, int32 flags)
{
    RwMatrix matrix;
    RwV3d xAxis = {1.0f, 0.0f, 0.0f};
    RwV3d zAxis = {0.0f, 0.0f, 1.0f};

    RwMatrixSetIdentityMacro(&matrix);
    RwMatrixRotate(&matrix, &xAxis, 90.0f, rwCOMBINEREPLACE);
    RwMatrixRotate(&matrix, &zAxis, RADTODEG(heading) + 180.0f, rwCOMBINEPOSTCONCAT);
    RwMatrixTranslate(&matrix, &posn, rwCOMBINEPOSTCONCAT);

    RequestObjectsInFrustum(&matrix, STRFLAG_LOADSCENE);
}

void CRenderer::RequestObjectsInFrustum(RwMatrix *pMatrix, int32 flags)
{
    const RwV2d *pVw = &TheCamera.m_pRwCamera->viewWindow;
    float farPlane = RwCameraGetFarClipPlane((RwCamera *)TheCamera);
    RwV3d frustumPoints[NUM_FRUSTUM_POINTS] = {
        {0.0f, 0.0f, 0.0f},
        {-pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, -pVw->y * farPlane, farPlane},
        {-pVw->x * farPlane, -pVw->y * farPlane, farPlane},
    };
    RwV2d frustumTri[4];

    CWorld::AdvanceCurrentScanCode();

    if (pMatrix == NULL)
    {
        RwFrame *pFrame = RwCameraGetFrame(TheCamera.m_pRwCamera);
        pMatrix = RwFrameGetMatrix(pFrame);
    }

    ms_vecCameraPosition = *(CVector *)&pMatrix->pos;
    ms_fFarClipPlane = SECTOR_SCAN_DIST;
    gStreamingFlags = flags;

    if (pMatrix->at.z <= 0.0f)
    {
        *(CVector *)&frustumPoints[5] = CVector(frustumPoints[1]) * SECTOR_SCAN_DIST / farPlane;
        *(CVector *)&frustumPoints[6] = CVector(frustumPoints[2]) * SECTOR_SCAN_DIST / farPlane;
    }
    else
    {
        *(CVector *)&frustumPoints[5] = CVector(frustumPoints[4]) * SECTOR_SCAN_DIST / farPlane;
        *(CVector *)&frustumPoints[6] = CVector(frustumPoints[3]) * SECTOR_SCAN_DIST / farPlane;
    }

    RwV3dTransformPoints(frustumPoints, frustumPoints, NUM_FRUSTUM_POINTS, pMatrix);

    uint32 camMode; // unused: libGTASA's DWARF declares it here (2513) with no location

    frustumTri[0].x = WORLD_TO_SECTOR(frustumPoints[0].x);
    frustumTri[0].y = WORLD_TO_SECTOR(frustumPoints[0].y);
    frustumTri[1].x = WORLD_TO_SECTOR(frustumPoints[5].x);
    frustumTri[1].y = WORLD_TO_SECTOR(frustumPoints[5].y);
    frustumTri[2].x = WORLD_TO_SECTOR(frustumPoints[6].x);
    frustumTri[2].y = WORLD_TO_SECTOR(frustumPoints[6].y);

    CWorldScan::ScanWorld(frustumTri, 3, ScanSectorList_RequestModels);
}

void CRenderer::ScanSectorList_ListModels(Int32 BlockX, Int32 BlockY)
{
    int32 i = NUM_SCAN_LISTS;
    CPtrNode *pNode;

    ConstructPtrList(BlockX, BlockY);

    CPtrList **ppPtrListArray = (CPtrList **)PC_Scratch;

    while (i--)
    {
        if (*ppPtrListArray)
        {
            for (pNode = (*ppPtrListArray)->GetHeadPtr(); pNode;)
            {
                CEntity *pEntity = (CEntity *)pNode->GetPtr();
                pNode = pNode->GetNextPtr();
                if (pEntity->GetScanCode() != CWorld::GetCurrentScanCode())
                {
                    pEntity->SetScanCode(CWorld::GetCurrentScanCode());
                    if (pEntity->IsInCurrentArea())
                    {
                        *gpEntityList = pEntity;
                        gpEntityList++;
                    }
                }
            }
        }
        ppPtrListArray++;
    }
}

void CRenderer::ScanSectorList_ListModelsVisible(Int32 BlockX, Int32 BlockY)
{
    int32 i = NUM_SCAN_LISTS;
    CPtrNode *pNode;

    ConstructPtrList(BlockX, BlockY);

    CPtrList **ppPtrListArray = (CPtrList **)PC_Scratch;

    while (i--)
    {
        if (*ppPtrListArray)
        {
            pNode = (*ppPtrListArray)->GetHeadPtr();
            ppPtrListArray++;

            while (pNode)
            {
                CEntity *pEntity = (CEntity *)pNode->GetPtr();
                pNode = pNode->GetNextPtr();

                if (pEntity->GetScanCode() != CWorld::GetCurrentScanCode())
                {
                    pEntity->SetScanCode(CWorld::GetCurrentScanCode());
                    if (pEntity->IsInCurrentArea() && pEntity->IsVisible())
                    {
                        *gpEntityList = pEntity;
                        gpEntityList++;
                    }
                }
            }
        }
    }
}

int32 CRenderer::GetObjectsInFrustum(CEntity **pEntityList, float farPlane, RwMatrix *pMatrix)
{
    const RwV2d *pVw = &TheCamera.m_pRwCamera->viewWindow;
    RwV3d frustumPoints[NUM_FRUSTUM_POINTS] = {
        {0.0f, 0.0f, 0.0f},
        {-pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, pVw->y * farPlane, farPlane},
        {pVw->x * farPlane, -pVw->y * farPlane, farPlane},
        {-pVw->x * farPlane, -pVw->y * farPlane, farPlane},
    };
    RwV2d frustumTri[4];

    CWorld::AdvanceCurrentScanCode();

    // libGTASA's pMatrix2 has no location before the test ([+d0,+d0) and [+10e,+132), r3): an r15c splice gives that
    // only with the copy in an else arm; Android's `RwMatrix *pMatrix2 = pMatrix;` adds [+a,+d0)
    RwMatrix *pMatrix2;

    if (pMatrix == NULL)
    {
        RwFrame *pFrame = RwCameraGetFrame(TheCamera.m_pRwCamera);
        pMatrix2 = RwFrameGetMatrix(pFrame);
    }
    else
        pMatrix2 = pMatrix;

    ms_vecCameraPosition = TheCamera.GetPosition();
    ms_fFarClipPlane = SECTOR_SCAN_DIST;

    if (pMatrix2->at.z > 0.0f)
    {
        frustumPoints[1] = frustumPoints[4];
        frustumPoints[2] = frustumPoints[3];
    }

    RwV3dTransformPoints(frustumPoints, frustumPoints, NUM_FRUSTUM_POINTS, pMatrix2);

    frustumTri[0].x = WORLD_TO_SECTOR(frustumPoints[0].x);
    frustumTri[0].y = WORLD_TO_SECTOR(frustumPoints[0].y);
    frustumTri[1].x = WORLD_TO_SECTOR(frustumPoints[1].x);
    frustumTri[1].y = WORLD_TO_SECTOR(frustumPoints[1].y);
    frustumTri[2].x = WORLD_TO_SECTOR(frustumPoints[2].x);
    frustumTri[2].y = WORLD_TO_SECTOR(frustumPoints[2].y);

    gpEntityList = pEntityList;

    if (pMatrix)
        CWorldScan::ScanWorld(frustumTri, 3, ScanSectorList_ListModels);
    else
        CWorldScan::ScanWorld(frustumTri, 3, ScanSectorList_ListModelsVisible);

    return (int32)(gpEntityList - pEntityList);
}

bool CRenderer::ShouldModelBeStreamed(CEntity *pEntity, const CVector &posn, float farPlane)
{
    if (!pEntity->IsInCurrentArea())
        return false;

    CAtomicModelInfo *pModelInfo = (CAtomicModelInfo *)CModelInfo::GetModelInfo(pEntity->GetModelIndex());
    CTimeInfo *pTimeInfo = pModelInfo->GetTimeInfo();
    if (pTimeInfo && !CClock::GetIsTimeInRange(pTimeInfo->GetTimeOn(), pTimeInfo->GetTimeOff()))
        return false;

    CVector distV = pEntity->GetPosition();
    float dist;

    distV -= posn;
    dist = distV.Magnitude();
    if (dist > farPlane + pEntity->GetBoundRadius())
        return false;
    if (pModelInfo->GetLodDistance() > dist)
        return true;
    // #5729: as SetupMapEntityVisibility, with DrawDistanceToFog everything is drawn up to the far clip
    if (GetFogDrawDistance(pEntity, pModelInfo->GetColModel().GetBoundRadius()) > dist)
        return true;
    return false;
}

EntityInfo *CRenderer::GetLodRenderListBase()
{
    // #5729: a list of its own; PC's was in PC_Scratch from LOD_RENDER_LIST_START, room for 1021 entries (and on a
    // 64-bit build, with EntityInfo twice the size, its end was PC_Scratch's)
    static EntityInfo lodRenderList[MAX_LOD_RENDER_LIST];
    return lodRenderList;
}

EntityInfo *CRenderer::GetLodDontRenderListBase()
{
    return (EntityInfo *)PC_Scratch + LOD_DONT_RENDER_LIST_START;
}

void CRenderer::ResetLodRenderLists()
{
    ms_pLodRenderList = GetLodRenderListBase();
    ms_pLodDontRenderList = GetLodDontRenderListBase();
}

void CRenderer::AddToLodRenderList(CEntity *pEntity, float dist)
{
    if (ms_pLodRenderList >= GetLodRenderListBase() + MAX_LOD_RENDER_LIST)  // #5729: full
        return;
    ms_pLodRenderList->pEntity = pEntity;
    ms_pLodRenderList->dist = dist;
    ms_pLodRenderList++;
}

void CRenderer::AddToLodDontRenderList(CEntity *pEntity, float dist)
{
    ms_pLodDontRenderList->pEntity = pEntity;
    ms_pLodDontRenderList->dist = dist;
    ms_pLodDontRenderList++;
}

void CRenderer::ProcessLodRenderLists()
{
    EntityInfo *pDoRenderList;
    CEntity *pEntity;
    CEntity *pLod;
    bool bAction;

    pDoRenderList = GetLodRenderListBase();
    while (pDoRenderList != ms_pLodRenderList)
    {
        PORT_VIS_COUNT(PORT_UPDATE_COUNT_VIS_LOD_LIST);
        pEntity = pDoRenderList->pEntity;
        if (pEntity)
        {
            if (!pEntity->m_nFlags.bIsVisible)
            {
                pEntity->ResetLodRenderedCounter();
                pDoRenderList->pEntity = NULL;
            }
        }
        pDoRenderList++;
    }

    do
    {
        bAction = false;
        pDoRenderList = GetLodRenderListBase();
        while (pDoRenderList != ms_pLodRenderList)
        {
            pEntity = pDoRenderList->pEntity;
            if (pEntity)
            {
                if (pEntity->GetNumLodChildren() > 0 &&
                    pEntity->GetNumLodChildrenRendered() == pEntity->GetNumLodChildren())
                {
                    pEntity->ResetLodRenderedCounter();
                    pDoRenderList->pEntity = NULL;
                    bAction = true;
                    pDoRenderList++;
                    continue;
                }

                pLod = pEntity->GetLod();
                if (pLod)
                {
                    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
                    if (pModelInfo->GetAlpha() < MI_ALPHA_OPAQUE && pLod->CanLodChildRender() &&
                        pLod->m_nFlags.bDisplayedSuperLowLOD)
                        pLod->ResetLodRenderedCounter();
                    if (pEntity->GetRwObject() == NULL)
                    {
                        if (pLod->m_nFlags.bDisplayedSuperLowLOD)
                            pLod->SetLodChildCannotRender();
                        pDoRenderList->pEntity = NULL;
                        pEntity->ResetLodRenderedCounter();
#ifdef PLATFORM_3DS
                        CStreaming::RequestModelInView(pEntity->GetModelIndex(), pDoRenderList->dist);
#else
                        CStreaming::RequestModel(pEntity->GetModelIndex(), 0);
#endif
                    }
                }
            }
            pDoRenderList++;
        }
    } while (bAction);

    pDoRenderList = GetLodRenderListBase();
    while (pDoRenderList != ms_pLodRenderList)
    {
        pEntity = pDoRenderList->pEntity;
        if (pEntity)
        {
            if (pEntity->GetNumLodChildrenRendered() > 0)
            {
                pEntity->m_nFlags.bDisplayedSuperLowLOD = false;
                pEntity->ResetLodRenderedCounter();
                pDoRenderList->pEntity = NULL;
            }
        }
        pDoRenderList++;
    }

    pDoRenderList = GetLodRenderListBase();
    while (pDoRenderList != ms_pLodRenderList)
    {
        pEntity = pDoRenderList->pEntity;
        if (pEntity)
        {
            if (!pEntity->CanLodChildRender() || pEntity->GetNumLodChildrenRendered() == 0)
            {
                CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
                pEntity->m_nFlags.bDisplayedSuperLowLOD = true;
                if (pModelInfo->GetAlpha() != MI_ALPHA_OPAQUE)
                    pEntity->m_nFlags.bDistanceFade = true;
                AddEntityToRenderList(pEntity, pDoRenderList->dist);
            }
            pEntity->ResetLodRenderedCounter();
        }
        pDoRenderList++;
    }
}
