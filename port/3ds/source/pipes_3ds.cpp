// The building pipelines on the native node
// - day and night colours blend in the shader
// - env-map passes are TASK-6.3
// - plugin code from port/linux/renderer/pipes
#include "Pipes/MBR/CustomBuildingDNPipeline.h"
#include "Pipes/MBR/CustomBuildingPipeline.h"
#include "RwStuff/MemoryMgr.h"
#include "RwStuff/PipelinePlugin.h"

#include <string.h>

#include "pipeline_3ds.h"

#define DNGEOMEXTENSION(_geometry) \
    ((CDNGeomExtension *)((uint8 *)(_geometry) + CCustomBuildingDNPipeline::ms_extraVertColourPluginOffset))

RxPipeline *CCustomBuildingPipeline::ObjPipeline;

RwBool CCustomBuildingPipeline::CreatePipe()
{
    ObjPipeline = PortPipeCreateAtomicPipe(CUSTOM_BUILDING_PIPE_ID, PORT_ATOMIC_RENDER_BUILDING);
    return ObjPipeline != NULL;
}

void CCustomBuildingPipeline::DestroyPipe()
{
    if (ObjPipeline) {
        RxPipelineDestroy(ObjPipeline);
        ObjPipeline = NULL;
    }
}

RpAtomic *CCustomBuildingPipeline::CustomPipeAtomicSetup(RpAtomic *pAtomic)
{
    pAtomic->pipeline = ObjPipeline;
    SetPipelineID(pAtomic, CUSTOM_BUILDING_PIPE_ID);
    return pAtomic;
}

int32 CCustomBuildingDNPipeline::ms_extraVertColourPluginOffset = -1;
float CCustomBuildingDNPipeline::m_fDNBalanceParam = 1.0f;
RwBool CCustomBuildingDNPipeline::m_bDeviceSupportsVS11;
RxPipeline *CCustomBuildingDNPipeline::ObjPipeline;
uint32 CCustomBuildingDNPipeline::m_AtmDNWorkingIndex;
RwBool CCustomBuildingDNPipeline::m_bCameraChange;

RwBool CCustomBuildingDNPipeline::CreatePipe()
{
    ObjPipeline = PortPipeCreateAtomicPipe(CUSTOM_BUILDING_DN_PIPE_ID, PORT_ATOMIC_RENDER_BUILDING_DN);
    return ObjPipeline != NULL;
}

void CCustomBuildingDNPipeline::DestroyPipe()
{
    if (ObjPipeline) {
        RxPipelineDestroy(ObjPipeline);
        ObjPipeline = NULL;
    }
}

RpAtomic *CCustomBuildingDNPipeline::CustomPipeAtomicSetup(RpAtomic *pAtomic)
{
    pAtomic->pipeline = ObjPipeline;
    SetPipelineID(pAtomic, CUSTOM_BUILDING_DN_PIPE_ID);
    return pAtomic;
}

void *CCustomBuildingDNPipeline::pluginExtraVertColourConstructorCB(void *object, RwInt32, RwInt32)
{
    if (ms_extraVertColourPluginOffset > 0)
        memset((uint8 *)object + ms_extraVertColourPluginOffset, 0, sizeof(CDNGeomExtension));
    return object;
}

void *CCustomBuildingDNPipeline::pluginExtraVertColourDestructorCB(void *object, RwInt32, RwInt32)
{
    CDNGeomExtension *extension = DNGEOMEXTENSION(object);
    if (extension->m_pNightColTable) {
        CMemoryMgr::Free(extension->m_pNightColTable);
        extension->m_pNightColTable = NULL;
    }
    if (extension->m_pDayColTable) {
        CMemoryMgr::Free(extension->m_pDayColTable);
        extension->m_pDayColTable = NULL;
    }
    return object;
}

RwStream *CCustomBuildingDNPipeline::pluginExtraVertColourStreamWriteCB(RwStream *pStream, RwInt32,
                                                                        const void *pData, RwInt32, RwInt32)
{
    const RpGeometry *geometry = (const RpGeometry *)pData;
    const RwRGBA *night = DNGEOMEXTENSION(geometry)->m_pNightColTable;
    RwUInt32 present = night != NULL;
    RwStreamWrite(pStream, &present, sizeof(present));
    if (night)
        RwStreamWrite(pStream, night, geometry->numVertices * sizeof(RwRGBA));
    return pStream;
}

RwInt32 CCustomBuildingDNPipeline::pluginExtraVertColourStreamGetSizeCB(const void *pData, RwInt32, RwInt32)
{
    const RpGeometry *geometry = (const RpGeometry *)pData;
    if (!geometry)
        return 0;
    return (RwInt32)(sizeof(uint32) + geometry->numVertices * 2 * sizeof(RwRGBA));
}

RwStream *CCustomBuildingDNPipeline::pluginExtraVertColourStreamReadCB(RwStream *pStream, RwInt32, void *pData,
                                                                       RwInt32, RwInt32)
{
    RpGeometry *geometry = (RpGeometry *)pData;
    CDNGeomExtension *extension = DNGEOMEXTENSION(geometry);
    uint32 present;
    if (RwStreamRead(pStream, &present, sizeof(present)) != sizeof(present))
        return NULL;
    if (!present)
        return pStream;
    size_t bytes = geometry->numVertices * sizeof(RwRGBA);
    extension->m_pNightColTable = (RwRGBA *)CMemoryMgr::Malloc(bytes, 0);
    extension->m_pDayColTable = (RwRGBA *)CMemoryMgr::Malloc(bytes, 0);
    extension->m_fCurrentDNValue = 1.0f;
    if (!extension->m_pNightColTable || !extension->m_pDayColTable) {
        // Skip the table; draw day colours
        CMemoryMgr::Free(extension->m_pNightColTable);
        CMemoryMgr::Free(extension->m_pDayColTable);
        extension->m_pNightColTable = NULL;
        extension->m_pDayColTable = NULL;
        RwStreamSkip(pStream, (RwUInt32)bytes);
        return pStream;
    }
    RwStreamRead(pStream, extension->m_pNightColTable, (RwUInt32)bytes);
    if (geometry->preLitLum)
        memcpy(extension->m_pDayColTable, geometry->preLitLum, bytes);
    else
        memcpy(extension->m_pDayColTable, extension->m_pNightColTable, bytes);
    return pStream;
}

RwBool CCustomBuildingDNPipeline::ExtraVertColourPluginAttach()
{
    ms_extraVertColourPluginOffset =
        RpGeometryRegisterPlugin(sizeof(CDNGeomExtension), rwID_EXTRAVERTCOLOURPLUGIN,
                                 pluginExtraVertColourConstructorCB, pluginExtraVertColourDestructorCB, NULL);
    if (ms_extraVertColourPluginOffset != -1 &&
        RpGeometryRegisterPluginStream(rwID_EXTRAVERTCOLOURPLUGIN, pluginExtraVertColourStreamReadCB,
                                       pluginExtraVertColourStreamWriteCB, pluginExtraVertColourStreamGetSizeCB) < 0)
        ms_extraVertColourPluginOffset = -1;
    return ms_extraVertColourPluginOffset != -1;
}

uint8 *CCustomBuildingDNPipeline::GetExtraVertColourPtr(RpGeometry *pGeom)
{
    if (ms_extraVertColourPluginOffset <= 0)
        return NULL;
    return (uint8 *)DNGEOMEXTENSION(pGeom)->m_pNightColTable;
}

void UpdateDNWorkingIndex(uint32 index)
{
    CCustomBuildingDNPipeline::m_bCameraChange = (CCustomBuildingDNPipeline::m_bCameraChange + 1) & 0xF;
    CCustomBuildingDNPipeline::m_AtmDNWorkingIndex = index;
}

// The shader blends; prelit colours stay day
void nvc(RpAtomic *, RwBool)
{
}

void nvcClump(RpClump *, RwBool)
{
}

const RwRGBA *PortPipeNightColours(const RpGeometry *geometry)
{
    return (const RwRGBA *)CCustomBuildingDNPipeline::GetExtraVertColourPtr((RpGeometry *)geometry);
}

RwReal PortPipeDayNightBalance()
{
    float balance = CCustomBuildingDNPipeline::GetDNBalanceParam();
    if (balance < 0.0f)
        return 0.0f;
    return balance > 1.0f ? 1.0f : balance;
}
