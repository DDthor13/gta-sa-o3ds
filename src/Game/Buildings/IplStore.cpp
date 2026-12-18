#include <new>
#include "IplStore.h"
// FAKEMATCH (#4829): Pad.h is read here only for its IL (Android's IplStore.cpp doesn't include it). With it, the unit
// first parses Placeable.h (through CutsceneObject.h) past CVector2D(CVector)'s offset in the maths .pch
// (build.MATHS_PCH_UNITS), so CSimpleTransform::GetTranslate (404380) comes after it and ahead of CMatrix::GetTranslate
// (404390), and CPlaceable::GetPosition (4043a0) ahead of GetLodDistanceUnscaled (4043b0), as the original's run has
// them. None of Android's own include lines does it from here (lk1, #4475), and libGTASA's IplStore.cpp has no
// Pad.h in its line table's files, so the tag stays: readable, accepted (fm1, 2026-12-03)
#include "../Core/Pad.h"
#include "../Objects/CutsceneObject.h"
#include "Building.h"
#include "../Collision/ColAccel.h"
#include "../Control/script.h"
// Streaming.h between script.h and Ped.h: the original's layout places it there, as its IplStore.obj has Streaming.h's
// copies (404490-404530) after CMissionCleanup::GetMissionEntities (404480) and ahead of CPed::GetPedState and the CPools
// getters (404540-404580). Nothing else IplStore.cpp includes brings Streaming.h in
#include "../Renderer/Streaming.h"
#include "../Peds/Ped.h"
#include "../Core/Camera.h"
#include "../Core/Dummy.h"
#include "../Core/Entity.h"
#include "../Core/FileLoader.h"
#include "../Core/Game.h"
#include "../Core/Pools.h"
#include "../Core/QuadTree.h"
#ifndef PLATFORM_3DS
#include "../Core/Renderer.h"
#endif
#include "../Core/Timer.h"
#include "../Core/World.h"
#include "../Core/player.h"
#include "../Maths/Maths.h"
#include "../Maths/Vector2D.h"
#include "../ModelInfo/ModelInfo.h"
#include "../Objects/DummyObject.h"
#include "../Objects/Object.h"
#include "../Peds/copped.h"
#include "../Peds/PlayerPed.h"
#include "../Vehicles/Heli.h"
#include "../Vehicles/Vehicle.h"
#include "../Vehicles/cargen.h"
// the original's file defines dinput.h's 51 GUIDs at 858634-858964, ahead of its MAX_HORIZ_MOUSE_ACCEL and right after
// Building.cpp's .rdata, in its own .rdata's run: dinput.h read under INITGUID gives exactly those, in that order. cl
// writes the last definition first and the file's plain .rdata where its last member is, so they're read after the
// header constants (handlingMgr.h's, which Vehicle.h reads): Frontend.h, which reads dinput.h through
// controllerconfig.h, comes last. windows.h comes in ahead of <initguid.h>, or its own headers' GUIDs, which the run
// doesn't have, would be made too. dxguid.lib has the same GUIDs, which LINK would pull and put among the libraries' data
#include <windows.h>
#include <initguid.h>
#include "../FrontEnd/Frontend.h"

#include <string.h>
#ifdef PLATFORM_3DS
#include "progress_screen_3ds.h"
#endif

// The float literals left bare in this file are tuning (forces, speeds, distances, times, scales) and arithmetic, most
// used once with no meaning beyond it. Android's IplStore.cpp has 16 of their 16 values as literals too, and no name is
// known for them, so they stay numbers (#4452).

// the ports' (#4421): a binary IPL's header has PC's 32-bit offsets where CIPLFileBinaryHeader has pointers, so it's
// read into one field by field, as Android's arm64 build does (its CIPLFileBinaryHeaderSerialize)
static void ReadBinaryIplHeader(CIPLFileBinaryHeader *pTo, const UInt8 *pFile)
{
    void **ppOffsets = &pTo->pMultiBuildings;
    UInt32 Offset;
    Int32 i;

    memcpy(pTo, pFile, 12 * sizeof(int16));
    pFile += 12 * sizeof(int16);
    memcpy(&Offset, pFile, sizeof(Offset));
    pTo->pObjectInstances = (CFileObjectInstance *)(u_native)Offset;
    for (i = 0; i < 7; i++)
    {
        memcpy(&Offset, pFile + (1 + i) * sizeof(Offset), sizeof(Offset));
        ppOffsets[i] = (void *)(u_native)Offset;
    }
    memcpy(&Offset, pFile + 8 * sizeof(Offset), sizeof(Offset));
    pTo->pCarGenerators = (CFileCarGenerator *)(u_native)Offset;
    for (i = 0; i < 3; i++)
    {
        memcpy(&Offset, pFile + (9 + i) * sizeof(Offset), sizeof(Offset));
        (&pTo->pStuntJumps)[i] = (void *)(u_native)Offset;
    }
}

// Android's definitions, with ppEntityIndexArray ahead of numEntityIndexArrays: the original's .bss (8e3ef8-8e3fdc) is
// the plain ones reversed, entityAreaCode to ms_pPool, then m_onlyBB (8e3fb4), the header constants and gIplPosn.
// m_onlyBB's `= false` stands for that: under /Yu, a zero-initialised global comes after the plain ones
// (docs/symptoms/2026-11-20-1342-*). Android's has no initialiser (K, #3296).
CPool<IplDef, IplDef> *CIplStore::ms_pPool;
bool CIplStore::m_onlyBB = false;
CQuadTreeNode *CIplStore::ms_pQuadTree;

static CVector gIplPosn;
static bool gCheckIplPosn;
static CEntity **ppEntityIndexArray[40];
static int32 numEntityIndexArrays;
static CEntity **ppEntityArrayToUpdate;
static int32 entityAreaCode;

void CIplStore::Initialise()
{
    CRect worldBB(-WORLD_HALF_SIZE, -WORLD_HALF_SIZE, WORLD_HALF_SIZE, WORLD_HALF_SIZE);

    gCheckIplPosn = false;
    if (ms_pPool == NULL)
        ms_pPool = new CPool<IplDef, IplDef>(MAX_IPLDEFS, "IPL Files");

    AddIplSlot("generic");

    ms_pQuadTree = new CQuadTreeNode(worldBB, 3);

    numEntityIndexArrays = 0;
    ppEntityArrayToUpdate = NULL;
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): the original has
// [ecx + esi], and this gives [esi + ecx]. It also has to wait for its ??_G, Flush and ~CPool at 405a60, 4049c0 and 405960
#ifndef PLATFORM_3DS
// #5729: the pools an IPL's instances fill, and the log of what's skipped for want of room (after SetIplsRequired)
enum
{
    IPL_POOL_BUILDINGS,
    IPL_POOL_DUMMIES,
    IPL_POOL_PTRNODE_SINGLES,
    IPL_POOL_PTRNODE_DOUBLES,
    IPL_POOL_MATRICES,
    NUM_IPL_POOLS
};
static int32 IplPoolShort(const int32 *need);
static void LogIplSkip(int32 pool, const char *what, const char *ipl, int32 count, int32 model, const CVector &posn);
static void LogIplSkipSummary();
#endif

void CIplStore::Shutdown()
{
    RemoveAllIpls();
#ifndef PLATFORM_3DS
    LogIplSkipSummary();  // #5729
#endif

    for (int32 i = 0; i < GetSize(); i++)
    {
        if (ms_pPool->GetSlot(i))
            RemoveIplSlot(i);
    }

    delete ms_pPool;
    ms_pPool = NULL;

    for (int32 i = 0; i < numEntityIndexArrays; i++)
        delete[] ppEntityIndexArray[i];

    numEntityIndexArrays = 0;

    delete ms_pQuadTree;
    ms_pQuadTree = NULL;
}

// Equivalent: bytes cl doesn't give: the strcpy loop has `lea esp, [esp]` in 3 bytes as padding, [ecx + esi] and `cmp dl, bl`
// as 38 da, and the function ends in junk after the ret (docs/symptoms/*some-of-the-original-isnt-what-cl-emits*). loaded and
// required are cleared ahead of bb, as the original stores them ahead of left and bottom
int32 CIplStore::AddIplSlot(const char *pName)
{
    IplDef *pIplDef = ms_pPool->New();

    pIplDef->loaded = false;
    pIplDef->required = false;
    pIplDef->bb.Init();
    pIplDef->firstBuilding = 32767;
    pIplDef->lastBuilding = -32768;
    pIplDef->firstDummy = 32767;
    pIplDef->lastDummy = -32768;
    pIplDef->staticIplIndex = -1;
    pIplDef->interior = false;
    pIplDef->largeIpl = false;
    strcpy(pIplDef->name, pName);
    pIplDef->ignoreWhenDeleted = false;
    pIplDef->ignore = true;

    return ms_pPool->GetJustIndex(pIplDef);
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): all three
// GetSlot()s are [eax + esi] and [edx + esi], where this gives [esi + eax] and [esi + edx]
void CIplStore::RemoveIplSlot(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);

    if (pIplDef->loaded)
        RemoveIpl(index);

    ms_pQuadTree->DeleteItem(ms_pPool->GetSlot(index));
    ms_pPool->Delete(ms_pPool->GetSlot(index));
}

const char *CIplStore::GetIplName(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    return pIplDef->name;
}

void CIplStore::SetIsInterior(int32 index, bool bInterior)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    pIplDef->interior = bInterior;
}

int32 CIplStore::FindIplSlot(const char *pName)
{
    IplDef *pIplDef;
    for (int32 i = 0; i < ms_pPool->GetSize(); i++)
    {
        pIplDef = ms_pPool->GetSlot(i);
        if (pIplDef && !stricmp(pName, pIplDef->name))
            return i;
    }

    return -1;
}

bool CIplStore::LoadIpl(int32 index, uint8 *pData, int32 size)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);

    if (pIplDef->bb.IsInvalid())
    {
        bool rt = LoadIplBoundingBox(index, pData, size);

        if (rt)
        {
            if (pIplDef->largeIpl)
                pIplDef->bb.Grow(350.0f, 350.0f);
            else
                pIplDef->bb.Grow(200.0f, 200.0f);

            CColAccel::setIplDef(index, *pIplDef);
            ms_pQuadTree->AddItem(pIplDef, pIplDef->bb);
        }

        pIplDef->loaded = true;

        return rt;
    }

    // declared in the function, as libGTASA's DWARF has it (IplStore.cpp:283; LoadIplBoundingBox's at 434)
    enum IPLLoadingStatus
    {
        LOADING_NOTHING,
        LOADING_INSTANCES,
    };

    char *pLine;
    IPLLoadingStatus status = LOADING_NOTHING;
    CEntity **pEntityArray = NULL;
    CEntity *pEntity;

    if (pIplDef->staticIplIndex != -1)
        pEntityArray = GetIplEntityIndexArray(pIplDef->staticIplIndex);

    if (strncmp((char *)pData, "bnry", 4) == 0)
    {
        CIPLFileBinaryHeader Header;
        ReadBinaryIplHeader(&Header, pData + 4);
        CIPLFileBinaryHeader *p_Header = &Header;

        if (p_Header->iNumObjectInstance > 0)
        {
            p_Header->pObjectInstances = (CFileObjectInstance *)(pData + (u_native)p_Header->pObjectInstances);

#ifndef PLATFORM_3DS
            // Skip desktop pool pre-check on 3DS because its 900-entry matrix cache recycles used slots.
            // #5729: room for every instance, or none is loaded: PC's pools were sized for PC's range, and a full one
            // was a crash (LoadObjectInstance, CEntity::Add). Skipped, the IPL is asked for again (ConvertBufferToObject)
            // and loads once there's room. Each instance takes a building or a dummy, at most one matrix, and PtrNodes
            // in each sector it overlaps
            {
                int32 n = p_Header->iNumObjectInstance;
                const int32 need[NUM_IPL_POOLS] = {n, n, n * 4, n, n};
                int32 pool = IplPoolShort(need);
                if (pool >= 0)
                {
                    CFileObjectInstance *pFirst = &p_Header->pObjectInstances[0];
                    LogIplSkip(pool, "the", pIplDef->name, n, pFirst->instanceIndex,
                               CVector(pFirst->posx, pFirst->posy, pFirst->posz));
                    return false;
                }
            }
#endif

            for (UInt32 i = 0; i < p_Header->iNumObjectInstance; i++)
            {
                pEntity = CFileLoader::LoadObjectInstance(&p_Header->pObjectInstances[i], NULL);
                pEntity->SetIplIndex(index);

                if (pEntity->GetLodIndex() != -1)
                {
                    CEntity *pLod = pEntityArray[pEntity->GetLodIndex()];
                    pEntity->SetLod(pLod);
                    pLod->AddLodChild();
                }
                else
                {
                    pEntity->SetLod(NULL);
                }

                pEntity->Add();
                IncludeEntity(index, pEntity);
            }
        }

        if (p_Header->iNumCarGenerator > 0)
        {
            p_Header->pCarGenerators = (CFileCarGenerator *)(pData + (u_native)p_Header->pCarGenerators);

            for (UInt32 i = 0; i < p_Header->iNumCarGenerator; i++)
                CFileLoader::LoadCarGenerator(&p_Header->pCarGenerators[i], index);
        }
    }
    else
    {
        while ((pLine = CFileLoader::LoadLine(&pData, size)) != NULL)
        {
            if (LINE_IS_EMPTY_OR_COMMENT(pLine))
                continue;

            if (status == LOADING_NOTHING)
            {
                if (pLine[0] == 'i' && pLine[1] == 'n' && pLine[2] == 's' && pLine[3] == 't')
                    status = LOADING_INSTANCES;
            }
            else
            {
                if (pLine[0] == 'e' && pLine[1] == 'n' && pLine[2] == 'd')
                {
                    status = LOADING_NOTHING;
                }
                else
                {
                    switch (status)
                    {
                    case LOADING_INSTANCES:
                        pEntity = CFileLoader::LoadObjectInstance(pLine);
                        pEntity->SetIplIndex(index);

                        if (pEntity->GetLodIndex() != -1)
                        {
                            CEntity *pLod = pEntityArray[pEntity->GetLodIndex()];
                            pEntity->SetLod(pLod);
                            pLod->AddLodChild();
                        }
                        else
                        {
                            pEntity->SetLod(NULL);
                        }

                        pEntity->Add();
                        IncludeEntity(index, pEntity);
                        break;
                    }
                }
            }
        }
    }

    pIplDef->loaded = true;

    return true;
}

// rect is unused, but libGTASA's DWARF has it (IplStore.cpp:425, between pIplDef and pEntity), and it is what makes this
// file emit CRect's default constructor: the copy at 404a10, the first in link order, after the CPool<IplDef> copies. So
// ColAccel.obj's two copies (5b3160, 5b3180) are IplDef's and CColDefAccelItem's implicit constructors, not CRect's
bool CIplStore::LoadIplBoundingBox(int32 index, uint8 *pData, int32 size)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    CRect rect;
    CEntity *pEntity;

    enum IPLLoadingStatus
    {
        LOADING_NOTHING,
        LOADING_INSTANCES,
    };

    char *pLine;
    CEntity **pEntityArray = NULL;
    IPLLoadingStatus status = LOADING_NOTHING;
    CBaseModelInfo *pModelInfo;

    if (pIplDef->staticIplIndex != -1)
        pEntityArray = GetIplEntityIndexArray(pIplDef->staticIplIndex);

    if (strncmp((char *)pData, "bnry", 4) == 0)
    {
        CIPLFileBinaryHeader Header;
        ReadBinaryIplHeader(&Header, pData + 4);
        CIPLFileBinaryHeader *p_Header = &Header;

        if (p_Header->iNumObjectInstance > 0)
        {
            p_Header->pObjectInstances = (CFileObjectInstance *)(pData + (u_native)p_Header->pObjectInstances);

            for (UInt32 i = 0; i < p_Header->iNumObjectInstance; i++)
            {
                pEntity = CFileLoader::LoadObjectInstance(&p_Header->pObjectInstances[i], NULL);
                pEntity->SetIplIndex(index);

                if (pEntity->GetLodIndex() != -1)
                {
                    CEntity *pLod = pEntityArray[pEntity->GetLodIndex()];
                    pEntity->SetLod(pLod);
                    pLod->AddLodChild();

                    if (ppEntityArrayToUpdate)
                    {
                        *ppEntityArrayToUpdate = pEntity;
                        ppEntityArrayToUpdate++;
                    }
                }
                else
                {
                    pEntity->SetLod(NULL);
                }

                pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
                if (pModelInfo->GetLodDistanceUnscaled() > 150.0f)
                    pIplDef->largeIpl = true;

                pEntity->Add();
                IncludeEntity(index, pEntity);

                pIplDef->bb += pEntity->GetBoundRect();
            }
        }
    }
    else
    {
        while ((pLine = CFileLoader::LoadLine(&pData, size)) != NULL)
        {
            if (LINE_IS_EMPTY_OR_COMMENT(pLine))
                continue;

            if (status == LOADING_NOTHING)
            {
                if (pLine[0] == 'i' && pLine[1] == 'n' && pLine[2] == 's' && pLine[3] == 't')
                    status = LOADING_INSTANCES;
            }
            else
            {
                if (pLine[0] == 'e' && pLine[1] == 'n' && pLine[2] == 'd')
                {
                    status = LOADING_NOTHING;
                }
                else
                {
                    switch (status)
                    {
                    case LOADING_INSTANCES:
                        pEntity = CFileLoader::LoadObjectInstance(pLine);
                        pEntity->SetIplIndex(index);

                        if (pEntity->GetLodIndex() != -1)
                        {
                            CEntity *pLod = pEntityArray[pEntity->GetLodIndex()];
                            pEntity->SetLod(pLod);
                            pLod->AddLodChild();

                            if (ppEntityArrayToUpdate)
                            {
                                *ppEntityArrayToUpdate = pEntity;
                                ppEntityArrayToUpdate++;
                            }
                        }
                        else
                        {
                            pEntity->SetLod(NULL);
                        }

                        pModelInfo = CModelInfo::GetModelInfo(pEntity->GetModelIndex());
                        if (pModelInfo->GetLodDistanceUnscaled() > 150.0f)
                            pIplDef->largeIpl = true;

                        pEntity->Add();
                        IncludeEntity(index, pEntity);

                        pIplDef->bb += pEntity->GetBoundRect();
                        break;
                    }
                }
            }
        }
    }

    return true;
}

void CIplStore::RemoveIpl(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    CBuildingPool &buildingPool = CPools::GetBuildingPool();
    CDummyPool &dummyPool = CPools::GetDummyPool();
    CObjectPool &objectPool = CPools::GetObjectPool();
    CEntity *pEntity;
    int32 i;

    pIplDef->loaded = false;

    for (i = pIplDef->firstBuilding; i <= pIplDef->lastBuilding; i++)
    {
        pEntity = buildingPool.GetSlot(i);
        if (pEntity && pEntity->GetIplIndex() == index)
        {
            CWorld::Remove(pEntity);
            delete pEntity;
        }
    }

    for (i = 0; i < objectPool.GetSize(); i++)
    {
        pEntity = objectPool.GetSlot(i);
        if (pEntity && pEntity->GetIplIndex() == index)
        {
            CObject *pObject = (CObject *)pEntity;
            if (pObject->GetRelatedDummy())
                CWorld::Add(pObject->GetRelatedDummy());
            CWorld::Remove(pObject);
            delete pObject;
        }
    }

    for (i = pIplDef->firstDummy; i <= pIplDef->lastDummy; i++)
    {
        pEntity = dummyPool.GetSlot(i);
        if (pEntity && pEntity->GetIplIndex() == index)
        {
            CWorld::Remove(pEntity);
            delete pEntity;
        }
    }

    CTheCarGenerators::RemoveCarGenerators(index);
}

CRect &CIplStore::GetBoundingBox(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    return pIplDef->bb;
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): the original has
// [edx + ecx], and this gives [ecx + edx]. The out-of-line GetJustIndex copies (4047e0, 404820, 404890) come with it
void CIplStore::IncludeEntity(int32 index, CEntity *pEntity)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);

    if (pEntity->GetIsTypeBuilding())
    {
        int32 index = CPools::GetBuildingPool().GetJustIndex((CBuilding *)pEntity);
        if (index < pIplDef->firstBuilding)
            pIplDef->firstBuilding = index;
        if (index > pIplDef->lastBuilding)
            pIplDef->lastBuilding = index;
    }
    else if (pEntity->GetIsTypeDummy())
    {
        int32 index = CPools::GetDummyPool().GetJustIndex((CDummy *)pEntity);
        if (index < pIplDef->firstDummy)
            pIplDef->firstDummy = index;
        if (index > pIplDef->lastDummy)
            pIplDef->lastDummy = index;
    }
}

void CIplStore::AddIplsNeededAtPosn(const CVector &posn)
{
    gCheckIplPosn = true;
    gIplPosn = posn;
}

void CIplStore::ClearIplsNeededAtPosn()
{
    gCheckIplPosn = false;
}

void CIplStore::EnableDynamicStreaming(int32 index, bool bEnable)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    pIplDef->ignore = !bEnable;
}

int32 CIplStore::FindRelatedIplSlot(const char *pFilename)
{
    const char *pName = strrchr(pFilename, '\\');
    char name[32];

    if (pName == NULL)
        return -1;

    const char *pDot = strchr(pName, '.');
    if (pDot == NULL)
        return -1;

    pName++;
    int32 i = 0;
    while (pName != pDot)
        name[i++] = *pName++;
    strcpy(&name[i], "_stream");
    return FindIplSlot(name);
}

int32 CIplStore::SetupRelatedIpls(const char *pFilename, int32 index, CEntity **ppLoadedBuildingsArray)
{
    bool bInterior = false;
    const char *pName = strrchr(pFilename, '\\');
    char name[32];

    if (pName == NULL)
        return 0;

    const char *pDot = strchr(pName, '.');
    if (pDot == NULL)
        return 0;

    pName++;
    int32 i = 0;
    while (pName != pDot)
        name[i++] = *pName++;
    name[i] = '\0';

    if (!stricmp(name, "gen_int1") || !stricmp(name, "gen_int2") || !stricmp(name, "gen_int3") ||
        !stricmp(name, "gen_int4") || !stricmp(name, "gen_int5") || !stricmp(name, "gen_intb") ||
        !stricmp(name, "savehous") || !stricmp(name, "stadint") || !stricmp(name, "int_la") ||
        !stricmp(name, "int_sf") || !stricmp(name, "int_veg") || !stricmp(name, "int_cont") ||
        !stricmp(name, "levelmap"))
        bInterior = true;

    strcpy(&name[i], "_stream");

    ppEntityArrayToUpdate = ppLoadedBuildingsArray;

    if (CColAccel::isCacheLoading())
    {
        for (int32 i = 0; i < ms_pPool->GetSize(); i++)
        {
            IplDef *pIplDef = ms_pPool->GetSlot(i);
            if (pIplDef)
            {
                if (!strnicmp(name, pIplDef->name, strlen(name)))
                {
                    *pIplDef = CColAccel::getIplDef(i);
                    pIplDef->staticIplIndex = index;
                    pIplDef->interior = bInterior;
                    pIplDef->loaded = false;
                    ms_pQuadTree->AddItem(pIplDef, pIplDef->bb);
#ifdef PLATFORM_3DS
                    // Restore the force-load flag that RequestIpl sets when loading from cache.
                    CStreaming::ms_aInfoForModel[i + RESOURCE_ID_IPL].SetFlag(STRFLAG_FORCE_LOAD);
#endif
                }
            }
        }
    }
    else
    {
        for (int32 i = 0; i < ms_pPool->GetSize(); i++)
        {
            IplDef *pIplDef = ms_pPool->GetSlot(i);
            if (pIplDef)
            {
                if (!strnicmp(name, pIplDef->name, strlen(name)))
                {
                    pIplDef->staticIplIndex = index;
                    pIplDef->interior = bInterior;
                    EnableDynamicStreaming(i, true);
                    CStreaming::RequestIpl(i, STRFLAG_FORCE_LOAD);
                }
            }
        }

        CStreaming::LoadAllRequestedModels(false);
#ifdef PLATFORM_3DS
        int32 total = 0;
        int32 done = 0;
        for (int32 j = 1; j < ms_pPool->GetSize(); j++)
        {
            IplDef *pDef = ms_pPool->GetSlot(j);
            if (pDef)
            {
                total++;
                if (!pDef->bb.IsInvalid())
                    done++;
            }
        }
        PortLoadProgressStep("Indexing map IPLs", done, total, CColAccel::isCacheSaving());
#endif
    }

    int32 num = (int32)(ppEntityArrayToUpdate - ppLoadedBuildingsArray);
    ppEntityArrayToUpdate = NULL;

    return num;
}

void CIplStore::RemoveRelatedIpls(int32 index)
{
    for (int32 i = 0; i < ms_pPool->GetSize(); i++)
    {
        IplDef *pIplDef = ms_pPool->GetSlot(i);
        if (pIplDef && pIplDef->staticIplIndex == index)
            CStreaming::RemoveIpl(i);
    }
}

void SetIfIplIsRequired(const CVector2D &posn, void *data)
{
    IplDef *pIplDef = (IplDef *)data;

    if (pIplDef->interior)
    {
        if (entityAreaCode != AREA_MAIN_MAP && pIplDef->bb.DoesIntersect(posn, -140.0f))
            pIplDef->required = true;
    }
    else
    {
        if (pIplDef->bb.IsInside(posn))
            pIplDef->required = true;
    }
}

void SetIfInteriorIplIsRequired(const CVector2D &posn, void *data)
{
    IplDef *pIplDef = (IplDef *)data;

    if (pIplDef->interior && pIplDef->bb.DoesIntersect(posn, -140.0f))
        pIplDef->required = true;
}

#ifndef PLATFORM_3DS
extern CMatrixLinkList gMatrixList;  // Placeable.cpp

// #5729: SetIplsRequired's further test: an IPL within gfIplLoadMargin of the rect's centre is required too
static float gfIplLoadMargin;

// #5729: whether the pools an IPL's instances fill have room for more than PC's range: the further IPLs load only while
// they have, so a full pool leaves them unloaded (until there's room) instead of crashing in LoadObjectInstance or
// CEntity::Add. Counted every IPL_ROOM_CHECK_FRAMES calls: each count walks a pool
#define IPL_ROOM_CHECK_FRAMES 30

static const char *const IplPoolNames[NUM_IPL_POOLS] = {"buildings", "dummies", "PtrNode singles", "PtrNode doubles",
                                                         "matrices"};
#define NUM_MATRICES_KNOWN 16000      // Placeable.cpp's NUM_MATRICES, for the log
static int32 IplPoolFree(int32 pool)
{
    switch (pool)
    {
    case IPL_POOL_BUILDINGS: return CPools::GetBuildingPool().GetNoOfFreeSpaces();
    case IPL_POOL_DUMMIES: return CPools::GetDummyPool().GetNoOfFreeSpaces();
    case IPL_POOL_PTRNODE_SINGLES: return CPools::GetPtrNodeSingleLinkPool().GetNoOfFreeSpaces();
    case IPL_POOL_PTRNODE_DOUBLES: return CPools::GetPtrNodeDoubleLinkPool().GetNoOfFreeSpaces();
    default: return gMatrixList.GetNumFree();
    }
}
static int32 IplPoolSize(int32 pool)
{
    switch (pool)
    {
    case IPL_POOL_BUILDINGS: return CPools::GetBuildingPool().GetSize();
    case IPL_POOL_DUMMIES: return CPools::GetDummyPool().GetSize();
    case IPL_POOL_PTRNODE_SINGLES: return CPools::GetPtrNodeSingleLinkPool().GetSize();
    case IPL_POOL_PTRNODE_DOUBLES: return CPools::GetPtrNodeDoubleLinkPool().GetSize();
    default: return NUM_MATRICES_KNOWN;
    }
}
// the first pool with less than need[pool] free, or -1
static int32 IplPoolShort(const int32 *need)
{
    for (int32 pool = 0; pool < NUM_IPL_POOLS; pool++)
    {
        if (IplPoolFree(pool) < need[pool])
            return pool;
    }
    return -1;
}

// #5729: what was left unloaded for want of room, on stderr: the first IPL_SKIP_LOG_FULL in full, then a count every
// IPL_SKIP_LOG_MS, and the totals by pool at the end (CIplStore::Shutdown). At the pools' sizes nothing should be in it
#define IPL_SKIP_LOG_FULL 20
#define IPL_SKIP_LOG_MS 5000
static int32 gIplSkips[NUM_IPL_POOLS], gIplSkipsLogged, gIplSkipsSinceLog;
static uint32 gIplSkipLogTime;
static void LogIplSkip(int32 pool, const char *what, const char *ipl, int32 count, int32 model, const CVector &posn)
{
    gIplSkips[pool]++;
    if (gIplSkipsLogged < IPL_SKIP_LOG_FULL)
    {
        gIplSkipsLogged++;
        fprintf(stderr,
                "streaming: the %s pool is full (%d of %d free): %s IPL %s skipped (%d instances; the first is model %d "
                "at %.0f %.0f %.0f)%s\n",
                IplPoolNames[pool], (int)IplPoolFree(pool), (int)IplPoolSize(pool), what, ipl, (int)count, (int)model,
                posn.x, posn.y, posn.z,
                gIplSkipsLogged == IPL_SKIP_LOG_FULL ? "; from now on a count every 5 s" : "");
        gIplSkipLogTime = CTimer::GetTimeInMilliseconds();
        return;
    }
    gIplSkipsSinceLog++;
    if (CTimer::GetTimeInMilliseconds() - gIplSkipLogTime >= IPL_SKIP_LOG_MS)
    {
        fprintf(stderr, "streaming: %d more IPLs skipped for a full pool in the last %d s (the last: %s, %s)\n",
                (int)gIplSkipsSinceLog, IPL_SKIP_LOG_MS / 1000, ipl, IplPoolNames[pool]);
        gIplSkipsSinceLog = 0;
        gIplSkipLogTime = CTimer::GetTimeInMilliseconds();
    }
}

static void LogIplSkipSummary()
{
    if (gIplSkips[0] + gIplSkips[1] + gIplSkips[2] + gIplSkips[3] + gIplSkips[4] > 0)
        fprintf(stderr, "streaming: IPLs skipped for a full pool: buildings %d, dummies %d, PtrNode singles %d, PtrNode "
                        "doubles %d, matrices %d\n",
                (int)gIplSkips[0], (int)gIplSkips[1], (int)gIplSkips[2], (int)gIplSkips[3], (int)gIplSkips[4]);
}

static bool IplRoomForFurther()
{
    static int32 sinceCheck = IPL_ROOM_CHECK_FRAMES;
    static bool room;
    if (++sinceCheck < IPL_ROOM_CHECK_FRAMES)
        return room;
    sinceCheck = 0;
    // what a few large IPLs loading at once take at most, with room to spare
    static const int32 need[NUM_IPL_POOLS] = {4000, 2000, 30000, 3000, 2000};
    int32 pool = IplPoolShort(need);
    if (pool >= 0 && room)
        LogIplSkip(pool, "further", "(any further out than PC's range)", 0, -1, TheCamera.GetPosition());
    room = pool < 0;
    return room;
}

static void SetIfIplIsRequiredFar(const CRect &rect, void *data)
{
    IplDef *pIplDef = (IplDef *)data;
    CVector2D centre((rect.left + rect.right) * 0.5f, (rect.bottom + rect.top) * 0.5f);
    if (!pIplDef->interior && pIplDef->bb.DoesIntersect(centre, gfIplLoadMargin))
        pIplDef->required = true;
}
#endif

void SetIfIplIsRequiredReducedBB(const CVector2D &posn, void *data)
{
    IplDef *pIplDef = (IplDef *)data;

    if (pIplDef->bb.DoesIntersect(posn, -160.0f) &&
        ((entityAreaCode != AREA_MAIN_MAP && pIplDef->interior) ||
         (entityAreaCode == AREA_MAIN_MAP && !pIplDef->interior)))
        pIplDef->required = true;
}

void CIplStore::SetIplsRequired(const CVector &posn, int32 areaCode)
{
    if (areaCode == -1)
    {
        CPlayerPed *pPlayer = FindPlayerPed();
        if (pPlayer)
            entityAreaCode = pPlayer->GetAreaCode();
        else
            entityAreaCode = CGame::currArea;
    }
    else
        entityAreaCode = areaCode;

    if (entityAreaCode != AREA_MAIN_MAP && posn.z >= 900.0f)
        ms_pQuadTree->ForAllMatching(CVector2D(posn), SetIfInteriorIplIsRequired);
    else if (entityAreaCode == CGame::currArea)
    {
        ms_pQuadTree->ForAllMatching(CVector2D(posn), SetIfIplIsRequired);
#ifndef PLATFORM_3DS
        // #5729: PC loads a map IPL (its buildings, props and trees) once the camera is within 200 m of its entities'
        // bounds (350 m with one whose draw range is over 150 m: LoadIpl's Grow). That was as far as PC drew them; with
        // a larger Draw Distance or DrawDistanceToFog they're drawn further, so an IPL loading as the camera came up to
        // it put a whole block of them on screen at once, 200-450 m away. It's loaded that much further out
        // (CRenderer::GetIplLoadMargin, 0 at PC's 1.8 and below without DrawDistanceToFog)
        gfIplLoadMargin = CRenderer::GetIplLoadMargin();
        if (gfIplLoadMargin > 0.0f && IplRoomForFurther())
            ms_pQuadTree->ForAllMatching(CRect(CVector2D(posn), gfIplLoadMargin), SetIfIplIsRequiredFar);
#endif
    }
    else
        ms_pQuadTree->ForAllMatching(CVector2D(posn), SetIfIplIsRequiredReducedBB);
}

void CIplStore::LoadIpls(CVector posn, bool bLoadScene)
{
    if (CStreaming::IsStreamingDisabled())
        return;

    CEntity *pPlayer = FindPlayerPed();
    if (pPlayer && !bLoadScene)
    {
        CVehicle *pVehicle = FindPlayerVehicle();
        if (pVehicle)
        {
            CVector vel = pVehicle->GetMoveSpeed();
            posn.x += CMaths::Min(40.0f, vel.x * 80.0f);
            posn.y += CMaths::Min(40.0f, vel.y * 80.0f);
        }
    }

    SetIplsRequired(posn, -1);

    if (gCheckIplPosn)
        SetIplsRequired(gIplPosn, CGame::currArea);

    cleanup_entity_struct *pMissionEntities = CTheScripts::MissionCleanUp.GetMissionEntities();

    for (int32 j = 0; j < 75; j++)
    {
        cleanup_entity_struct *pMissionEntity = &pMissionEntities[j];
        CPhysical *pEntity = NULL;

        if (pMissionEntity->Type == CLEANUP_CAR)
        {
            pEntity = CPools::GetVehiclePool().GetAt(pMissionEntity->Id);
            if (pEntity)
            {
                if (pEntity->m_pAttachToEntity)
                    continue;
                if (pEntity->GetStatus() != STATUS_PHYSICS && pEntity->GetStatus() != STATUS_SIMPLE &&
                    pEntity->GetStatus() != STATUS_ABANDONED)
                    continue;
            }
        }
        else if (pMissionEntity->Type == CLEANUP_CHAR)
        {
            CPed *pPed = CPools::GetPedPool().GetAt(pMissionEntity->Id);
            if (pPed)
            {
                if (pPed->m_pAttachToEntity)
                    continue;
                if (pPed->GetPedState() == PED_DIE || pPed->GetPedState() == PED_DEAD)
                    continue;
            }
            pEntity = pPed;
        }
        else
        {
            continue;
        }

        if (pEntity && !pEntity->m_nPhysicalFlags.bCoorsFrozenByScript && !pEntity->m_nPhysicalFlags.bDontLoadCollision)
        {
            entityAreaCode = pEntity->GetAreaCode();
            ms_pQuadTree->ForAllMatching(CVector2D(pEntity->GetPosition()), SetIfIplIsRequiredReducedBB);
        }
    }

    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        if (IsValidSlot(i))
        {
            IplDef *pIplDef = ms_pPool->GetSlot(i);
            if (!pIplDef->ignore)
            {
                if (pIplDef->required)
                {
                    if (!pIplDef->loaded)
                        CStreaming::RequestIpl(i, STRFLAG_FORCE_LOAD | STRFLAG_PRIORITY_LOAD);
                    pIplDef->required = false;
                }
                else if (pIplDef->loaded)
                {
                    CStreaming::RemoveIpl(i);
                    if (pIplDef->ignoreWhenDeleted)
                        pIplDef->ignore = true;
                }
            }
        }
    }

    if (!bLoadScene)
        gCheckIplPosn = false;
}

void CIplStore::EnsureIplsAreInMemory(const CVector &posn)
{
    if (CStreaming::IsStreamingDisabled())
        return;

    // libGTASA's rows put the area test at depth 1 four lines below the second FindPlayerPed (1028:14, 1032:5), past
    // an else; an r15c splice of this if/else gives libGTASA's rows exactly, Android's test inside the block doesn't
    int32 areaCode;
    CEntity *pPlayer = FindPlayerPed();
    if (pPlayer)
        areaCode = FindPlayerPed()->GetAreaCode();
    else
        areaCode = CGame::currArea;

    if (areaCode != CGame::currArea)
        return;

    SetIplsRequired(posn, -1);

    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        IplDef *pIplDef = ms_pPool->GetSlot(i);

        if (pIplDef == NULL || pIplDef->ignore)
            continue;

        if (pIplDef->required)
        {
            if (pIplDef->bb.DoesIntersect(CVector2D(posn), -190.0f) && !CStreaming::HasModelLoaded(i + RESOURCE_ID_IPL))
            {
                CStreaming::RequestIpl(i, STRFLAG_FORCE_LOAD | STRFLAG_PRIORITY_LOAD);
                if (TheCamera.GetScreenFadeStatus() == CLEAR_SCREEN)
                    FrontEndMenuManager.MessageScreen("LOADCOL", false, false);
                CTimer::Suspend();
                CStreaming::LoadAllRequestedModels(true);
                CTimer::Resume();
            }
            pIplDef->required = false;
        }
    }
}

void CIplStore::RequestIpls(const CVector &posn, int32 areaCode)
{
    SetIplsRequired(posn, areaCode);

    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        IplDef *pIplDef = ms_pPool->GetSlot(i);

        if (pIplDef && pIplDef->required)
        {
            if (pIplDef->bb.DoesIntersect(CVector2D(posn), -190.0f))
                CStreaming::RequestIpl(i, STRFLAG_FORCE_LOAD | STRFLAG_PRIORITY_LOAD);
            pIplDef->required = false;
        }
    }
}

bool CIplStore::HaveIplsLoaded(const CVector &posn, int32 areaCode)
{
    SetIplsRequired(posn, areaCode);

    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        IplDef *pIplDef = ms_pPool->GetSlot(i);

        if (pIplDef && pIplDef->required)
        {
            if (pIplDef->bb.DoesIntersect(CVector2D(posn), -190.0f) && !pIplDef->loaded && !pIplDef->ignore)
            {
                while (i < MAX_IPLDEFS)
                {
                    pIplDef = ms_pPool->GetSlot(i++);
                    if (pIplDef)
                        pIplDef->required = false;
                }
                return false;
            }
            pIplDef->required = false;
        }
    }

    return true;
}

void CIplStore::RemoveAllIpls()
{
    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        if (IsValidSlot(i))
        {
            if (!(CStreaming::GetIplFlags(i) & (STRFLAG_DONTDELETE | STRFLAG_MISSION_REQUIRED)))
                CStreaming::RemoveIpl(i);
        }
    }
}

void CIplStore::LoadAllRemainingIpls()
{
#ifdef PLATFORM_3DS
    int32 remTotal = 0;
    int32 remDone = 0;
    if (!CColAccel::isCacheLoading())
    {
        for (int32 j = 1; j < MAX_IPLDEFS; j++)
        {
            IplDef *pDef = ms_pPool->GetSlot(j);
            if (pDef && pDef->bb.IsInvalid())
                remTotal++;
        }
    }
#endif
    for (int32 i = 1; i < MAX_IPLDEFS; i++)
    {
        IplDef *pIplDef = ms_pPool->GetSlot(i);

        if (pIplDef && pIplDef->bb.IsInvalid())
        {
            if (CColAccel::isCacheLoading())
            {
                *pIplDef = CColAccel::getIplDef(i);
                pIplDef->loaded = false;
                ms_pQuadTree->AddItem(pIplDef, pIplDef->bb);
#ifdef PLATFORM_3DS
                // Restore the force-load flag that RequestIpl sets when loading from cache.
                CStreaming::ms_aInfoForModel[i + RESOURCE_ID_IPL].SetFlag(STRFLAG_FORCE_LOAD);
#endif
            }
            else
            {
                CStreaming::RequestIpl(i, STRFLAG_FORCE_LOAD | STRFLAG_PRIORITY_LOAD);
                CStreaming::LoadAllRequestedModels(true);
                CStreaming::RemoveIpl(i);
#ifdef PLATFORM_3DS
                remDone++;
                PortLoadProgressStep("Indexing remaining IPLs", remDone, remTotal, CColAccel::isCacheSaving());
#endif
            }
        }
    }
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): the original has
// [edx + eax], and this gives [eax + edx]
void CIplStore::RequestIplAndIgnore(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    CStreaming::RequestIpl(index, STRFLAG_FORCE_LOAD);
    pIplDef->ignore = true;
    pIplDef->ignoreWhenDeleted = false;
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): the original has
// [edx + eax], and this gives [eax + edx]
void CIplStore::RemoveIplAndIgnore(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    CStreaming::RemoveIpl(index);
    pIplDef->ignore = true;
    pIplDef->ignoreWhenDeleted = false;
}

// Equivalent: one byte off, base and index swapped in the read of m_aFlags (docs/symptoms/*pool-flag-reads-have-two-register-orders*): the original has
// [edx + eax], and this gives [eax + edx]
void CIplStore::RemoveIplWhenFarAway(int32 index)
{
    IplDef *pIplDef = ms_pPool->GetSlot(index);
    pIplDef->ignore = false;
    pIplDef->ignoreWhenDeleted = true;
}

int32 CIplStore::GetNewIplEntityIndexArray(int32 size)
{
    ppEntityIndexArray[numEntityIndexArrays] = new CEntity *[size];
    numEntityIndexArrays++;
    return numEntityIndexArrays - 1;
}

CEntity **CIplStore::GetIplEntityIndexArray(int32 ipl)
{
    return ppEntityIndexArray[ipl];
}
