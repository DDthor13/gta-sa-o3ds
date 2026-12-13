#include <new>
#include "ColAccel.h"
#include "../Core/Entity.h"
#include "../Core/Pools.h"
#include "../Core/FileMgr.h"
#include "../ModelInfo/BaseModelInfo.h"
#include "../ModelInfo/ModelInfo.h"
// the original's file works out Camera.h and handlingMgr.h's constants at startup (850140-8501e0, #383)
#include "../Vehicles/handlingMgr.h"
#ifdef PLATFORM_3DS
#include <stdio.h>
#include <string.h>
#include "../Buildings/Building.h"
#include "../Core/Dummy.h"
#include "colcache_3ds.h"
#include "progress_screen_3ds.h"
#endif

// Android's definitions in Android's order. The original's .bss (bc4090-bc40bc) is the plain ones reversed,
// m_colBounds to m_iCachingColSize, then m_iCacheState to m_iNumColBounds in definition order. Their `= 0`s stand
// for that: under /Yu, a zero-initialised global comes after the plain ones (docs/symptoms/2026-11-20-1342-*).
// Android's have no initialisers (K, #3296).
CColAccel::CacheState CColAccel::m_iCacheState = STATE_NONE;
char *CColAccel::mp_cCacheName = "MODELS\\CINFO.BIN";
CColAccelItem *CColAccel::mp_caccColItems = NULL;
int32 CColAccel::m_iNumColItems = 0;
int32 CColAccel::m_iCachingColSize;
CIplAccelItem *CColAccel::mp_caccIPLItems = NULL;
int32 CColAccel::m_iNumIPLItems = 0;
int32 CColAccel::m_iCachingIPLSize = 20000;  // #4452: the IPL cache's starting room, Android's literal
int32 CColAccel::m_iNumSections = 0;
int32 *CColAccel::m_iSectionSize;
IplDef *CColAccel::m_iplDefs;
CColDefAccelItem *CColAccel::m_colBounds;
int32 CColAccel::m_iNumColBounds = 0;
#ifdef PLATFORM_3DS
bool CColAccel::ms_colCached;
bool CColAccel::ms_saveFailed;
int32 CColAccel::ms_section;
CColAccelTotals CColAccel::ms_totals;
CColAccelSection *CColAccel::ms_sections;
CColAccelLodCount *CColAccel::ms_lodCounts;
int32 CColAccel::ms_numLodCounts;
int32 CColAccel::ms_lodCountSize;
uint32 CColAccel::ms_randStart;

// Initial capacity for cached LOD child-count records before array growth.
#define LOD_COUNT_START 4096
// Upper bound on RNG calls checked per IPL section to avoid runaway scans.
#define MAX_RAND_CALLS (1u << 22)

uint32 CColAccel::layoutKey()
{
    // record sizes, array sizes and pool sizes
    uint32 values[] = {
        sizeof(CColAccelTotals),
        sizeof(CColAccelItem),
        sizeof(CIplAccelItem),
        sizeof(IplDef),
        sizeof(CColDefAccelItem),
        sizeof(CColAccelSection),
        sizeof(CColAccelLodCount),
        MAX_IPL_SECTIONS,
        MAX_IPLDEFS,
        MAX_COL_DEFS,
        (uint32)CPools::GetColModelPool().GetSize(),
        (uint32)CPools::GetBuildingPool().GetSize(),
        (uint32)CPools::GetDummyPool().GetSize(),
        NUM_MODEL_INFOS,
        NUM_COL_SLOTS,
    };
    return PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, values, sizeof(values));
}

bool CColAccel::growIPLItems(int32 size)
{
    CIplAccelItem *pItems = new (std::nothrow) CIplAccelItem[size];
    if (pItems == NULL)
        return false;
    memcpy(pItems, mp_caccIPLItems, m_iCachingIPLSize * sizeof(CIplAccelItem));
    delete[] mp_caccIPLItems;
    mp_caccIPLItems = pItems;
    m_iCachingIPLSize = size;
    return true;
}

bool CColAccel::growLodCounts(int32 size)
{
    CColAccelLodCount *pCounts = new (std::nothrow) CColAccelLodCount[size];
    if (pCounts == NULL)
        return false;
    memcpy(pCounts, ms_lodCounts, ms_lodCountSize * sizeof(CColAccelLodCount));
    delete[] ms_lodCounts;
    ms_lodCounts = pCounts;
    ms_lodCountSize = size;
    return true;
}

bool CColAccel::readCache()
{
    char detail[96];
    uint32 started = PortColCacheMilliseconds();
    PortColCacheReader reader;
    PortColCacheStatus status = PortColCacheOpen(&reader, GTASA_3DS_COLCACHE_PATH, layoutKey());
    CColAccelTotals totals;
    if (status == PORT_COLCACHE_OK && !PortColCacheRead(&reader, &totals, sizeof(totals)))
        status = reader.status;
    bool ok = status == PORT_COLCACHE_OK;

    // counts within the arrays and the payload
    if (ok)
    {
        uint32 left = reader.remaining;
        ok = totals.numColItems >= 0 && totals.numColItems <= m_iCachingColSize && totals.numSections >= 0 &&
             totals.numSections <= MAX_IPL_SECTIONS && totals.numColBounds >= 0 &&
             totals.numColBounds <= MAX_COL_DEFS && totals.numIPLItems >= 0 &&
             (uint32)totals.numIPLItems <= left / sizeof(CIplAccelItem) && totals.numLodCounts >= 0 &&
             (uint32)totals.numLodCounts <= left / sizeof(CColAccelLodCount);
        if (ok && totals.numIPLItems > m_iCachingIPLSize)
            ok = growIPLItems(totals.numIPLItems);
        if (ok && totals.numLodCounts > ms_lodCountSize)
            ok = growLodCounts(totals.numLodCounts);
        if (!ok)
        {
            PortColCacheAbandon(&reader);
            status = PORT_COLCACHE_LAYOUT;
        }
    }

    if (ok)
    {
        ok = PortColCacheRead(&reader, mp_caccColItems, totals.numColItems * sizeof(CColAccelItem)) &&
             PortColCacheRead(&reader, m_iSectionSize, totals.numSections * sizeof(int32)) &&
             PortColCacheRead(&reader, ms_sections, totals.numSections * sizeof(CColAccelSection)) &&
             PortColCacheRead(&reader, m_iplDefs, MAX_IPLDEFS * sizeof(IplDef)) &&
             PortColCacheRead(&reader, m_colBounds, totals.numColBounds * sizeof(CColDefAccelItem)) &&
             PortColCacheRead(&reader, mp_caccIPLItems, totals.numIPLItems * sizeof(CIplAccelItem)) &&
             PortColCacheRead(&reader, ms_lodCounts, totals.numLodCounts * sizeof(CColAccelLodCount));
        status = PortColCacheClose(&reader);
    }

    // sections in order and within the records
    if (status == PORT_COLCACHE_OK)
    {
        int32 items = 0;
        int32 counts = 0;
        for (int32 i = 0; i < totals.numSections && status == PORT_COLCACHE_OK; i++)
        {
            if (m_iSectionSize[i] < items || m_iSectionSize[i] > totals.numIPLItems ||
                ms_sections[i].lodEnd < counts || ms_sections[i].lodEnd > totals.numLodCounts)
                status = PORT_COLCACHE_LAYOUT;
            items = m_iSectionSize[i];
            counts = ms_sections[i].lodEnd;
        }
    }

    if (status != PORT_COLCACHE_OK)
    {
        if (status == PORT_COLCACHE_MISSING)
            snprintf(detail, sizeof(detail), "building: no file");
        else
            snprintf(detail, sizeof(detail), "rebuilding: %s", PortColCacheStatusName(status));
        PortColCacheReport(detail);
        memset(m_iplDefs, 0, MAX_IPLDEFS * sizeof(IplDef));
        return false;
    }

    ms_totals = totals;
    m_iNumColItems = totals.numColItems;
    snprintf(detail, sizeof(detail), "read %u bytes in %u ms",
             (unsigned)(sizeof(PortColCacheHeader) + reader.header.payloadBytes),
             (unsigned)(PortColCacheMilliseconds() - started));
    PortColCacheReport(detail);
    return true;
}

void CColAccel::writeCache()
{
    char detail[96];
    if (ms_saveFailed)
    {
        PortColCacheReport("not written: the load outgrew the cache");
        return;
    }

    PortLoadProgressFlush("Saving collision cache...", true);
    uint32 started = PortColCacheMilliseconds();
    ms_totals.numColItems = m_iNumColItems;
    ms_totals.numSections = m_iNumSections;
    ms_totals.numColBounds = m_iNumColBounds;
    ms_totals.numIPLItems = m_iNumIPLItems;
    ms_totals.numLodCounts = ms_numLodCounts;

    PortColCacheChunk chunks[] = {
        {&ms_totals, sizeof(ms_totals)},
        {mp_caccColItems, m_iNumColItems * sizeof(CColAccelItem)},
        {m_iSectionSize, m_iNumSections * sizeof(int32)},
        {ms_sections, m_iNumSections * sizeof(CColAccelSection)},
        {m_iplDefs, MAX_IPLDEFS * sizeof(IplDef)},
        {m_colBounds, m_iNumColBounds * sizeof(CColDefAccelItem)},
        {mp_caccIPLItems, m_iNumIPLItems * sizeof(CIplAccelItem)},
        {ms_lodCounts, ms_numLodCounts * sizeof(CColAccelLodCount)},
    };
    uint32_t bytes = 0;
    PortColCacheStatus status = PortColCacheWrite(GTASA_3DS_COLCACHE_DIR, GTASA_3DS_COLCACHE_PATH, layoutKey(),
                                                  chunks, sizeof(chunks) / sizeof(chunks[0]), &bytes);
    if (status == PORT_COLCACHE_OK)
        snprintf(detail, sizeof(detail), "written %u bytes in %u ms", (unsigned)bytes,
                 (unsigned)(PortColCacheMilliseconds() - started));
    else
        snprintf(detail, sizeof(detail), "not written: %s", PortColCacheStatusName(status));
    PortColCacheReport(detail);
}

// The data differs from here on: record it afresh
void CColAccel::rebuildFrom(const char *pWhere)
{
    char detail[96];
    snprintf(detail, sizeof(detail), "data changed before %s: rebuilding", pWhere);
    PortColCacheReport(detail);
    m_iCacheState = STATE_SAVING;
}

bool CColAccel::isColCacheLoading()
{
    return ms_colCached;
}

bool CColAccel::isCacheSaving()
{
    return m_iCacheState == STATE_SAVING;
}

void CColAccel::checkCollision()
{
    uint32 hash = PortColCacheDataHash();
    if (m_iCacheState == STATE_LOADING)
    {
        if (hash == ms_totals.colHash)
        {
            ms_colCached = true;
            return;
        }
        rebuildFrom("the collision bounds");
        m_iNumColItems = 0;
        memset(m_iplDefs, 0, MAX_IPLDEFS * sizeof(IplDef));
    }
    if (m_iCacheState == STATE_SAVING)
        ms_totals.colHash = hash;
}

void CColAccel::beginSection()
{
    char where[32];
    ms_section = m_iNumSections;
    if (ms_section >= MAX_IPL_SECTIONS)
    {
        // more IPL files than the cache holds
        if (m_iCacheState != STATE_NONE)
            ms_saveFailed = true;
        m_iCacheState = STATE_NONE;
        return;
    }

    ms_randStart = gtasa_rand_seed();
    uint32 hash = PortColCacheDataHash();
    if (m_iCacheState == STATE_LOADING)
    {
        if (ms_section < ms_totals.numSections && hash == ms_sections[ms_section].hash)
            return;
        snprintf(where, sizeof(where), "IPL file %d", (int)ms_section);
        rebuildFrom(where);
    }
    if (m_iCacheState == STATE_SAVING)
        ms_sections[ms_section].hash = hash;
}

void CColAccel::addRelatedLodChildren(CEntity **ppListIn, int32 iListSize, int32 extra)
{
    if (m_iCacheState == STATE_LOADING)
    {
        // the counts the related IPLs' instances gave
        for (int32 i = ms_numLodCounts; i < ms_sections[ms_section].lodEnd; i++)
        {
            CColAccelLodCount &lodCount = ms_lodCounts[i];
            if (lodCount.index >= 0 && lodCount.index < iListSize)
                for (int32 j = 0; j < lodCount.count; j++)
                    ppListIn[lodCount.index]->AddLodChild();
        }
    }
    else if (m_iCacheState == STATE_SAVING && extra > 0 && iListSize > 0)
    {
        int32 *pCounts = new int32[iListSize];
        memset(pCounts, 0, iListSize * sizeof(int32));
        for (int32 i = iListSize; i < iListSize + extra; i++)
        {
            CEntity *pLod = ppListIn[i]->GetLod();
            int32 index = ppListIn[i]->GetLodIndex();
            if (index < 0 || index >= iListSize || ppListIn[index] != pLod)
            {
                for (index = iListSize - 1; index >= 0 && ppListIn[index] != pLod; index--)
                    ;
            }
            if (index >= 0)
                pCounts[index]++;
        }
        for (int32 i = 0; i < iListSize; i++)
        {
            if (pCounts[i] == 0)
                continue;
            if (ms_numLodCounts == ms_lodCountSize && !growLodCounts(ms_lodCountSize * 2))
            {
                ms_saveFailed = true;
                break;
            }
            ms_lodCounts[ms_numLodCounts].index = i;
            ms_lodCounts[ms_numLodCounts].count = pCounts[i];
            ms_numLodCounts++;
        }
        delete[] pCounts;
    }
}

void CColAccel::endSection(CEntity **ppListIn, int32 iListSize)
{
    if (ms_section >= MAX_IPL_SECTIONS)
        return;

    CColAccelSection &section = ms_sections[ms_section];
    if (m_iCacheState == STATE_LOADING)
    {
        // as deleting the related IPLs' instances does
        for (int32 i = ms_numLodCounts; i < section.lodEnd; i++)
        {
            CColAccelLodCount &lodCount = ms_lodCounts[i];
            if (lodCount.index >= 0 && lodCount.index < iListSize)
                for (int32 j = 0; j < lodCount.count; j++)
                    ppListIn[lodCount.index]->RemoveLodChild();
        }
        ms_numLodCounts = section.lodEnd;
        // the pool slots and rand calls the loads would leave
        CPools::GetBuildingPool().SetSearchIndex(section.buildingSearch);
        CPools::GetDummyPool().SetSearchIndex(section.dummySearch);
        skipRandCalls(section.randCalls);
    }
    else if (m_iCacheState == STATE_SAVING)
    {
        section.lodEnd = ms_numLodCounts;
        section.buildingSearch = CPools::GetBuildingPool().GetSearchIndex();
        section.dummySearch = CPools::GetDummyPool().GetSearchIndex();
        section.randCalls = countRandCalls(&ms_saveFailed);
    }
}

void CColAccel::beginRemainingIpls()
{
    ms_randStart = gtasa_rand_seed();
    uint32 hash = PortColCacheDataHash();
    if (m_iCacheState == STATE_LOADING && hash != ms_totals.endHash)
        rebuildFrom("the remaining IPLs");
    if (m_iCacheState == STATE_SAVING)
        ms_totals.endHash = hash;
}

void CColAccel::endRemainingIpls()
{
    if (m_iCacheState == STATE_LOADING)
    {
        CPools::GetBuildingPool().SetSearchIndex(ms_totals.endBuildingSearch);
        CPools::GetDummyPool().SetSearchIndex(ms_totals.endDummySearch);
        skipRandCalls(ms_totals.endRandCalls);
    }
    else if (m_iCacheState == STATE_SAVING)
    {
        ms_totals.endBuildingSearch = CPools::GetBuildingPool().GetSearchIndex();
        ms_totals.endDummySearch = CPools::GetDummyPool().GetSearchIndex();
        ms_totals.endRandCalls = countRandCalls(&ms_saveFailed);
    }
}

// Count rand calls since ms_randStart without mutating the active RNG seed.
uint32 CColAccel::countRandCalls(bool *pFailed)
{
    uint32 calls = gtasa_rand_calls(ms_randStart, gtasa_rand_seed(), MAX_RAND_CALLS);
    if (calls > MAX_RAND_CALLS)
        *pFailed = true;
    return calls;
}

// Advance RNG to match the calls skipped IPL loads would have made.
void CColAccel::skipRandCalls(uint32 calls)
{
    for (uint32 made = gtasa_rand_calls(ms_randStart, gtasa_rand_seed(), calls); made < calls; made++)
        rand();
}
#endif

#ifdef PLATFORM_3DS
void CColAccel::startCache()
{
    m_iCachingColSize = CPools::GetColModelPool().GetSize();

    m_iSectionSize = new int32[MAX_IPL_SECTIONS];
    m_iplDefs = new IplDef[MAX_IPLDEFS];
    m_colBounds = new CColDefAccelItem[MAX_COL_DEFS];
    mp_caccColItems = new CColAccelItem[m_iCachingColSize];
    mp_caccIPLItems = new CIplAccelItem[m_iCachingIPLSize];
    ms_sections = new CColAccelSection[MAX_IPL_SECTIONS];
    ms_lodCountSize = LOD_COUNT_START;
    ms_lodCounts = new CColAccelLodCount[ms_lodCountSize];

    // the same bytes in every file
    memset(m_iSectionSize, 0, MAX_IPL_SECTIONS * sizeof(int32));
    memset(m_iplDefs, 0, MAX_IPLDEFS * sizeof(IplDef));
    memset(m_colBounds, 0, MAX_COL_DEFS * sizeof(CColDefAccelItem));
    memset(ms_sections, 0, MAX_IPL_SECTIONS * sizeof(CColAccelSection));
    memset(&ms_totals, 0, sizeof(ms_totals));
    m_iNumColItems = 0;
    m_iNumIPLItems = 0;
    m_iNumSections = 0;
    m_iNumColBounds = 0;
    ms_numLodCounts = 0;
    ms_colCached = false;
    ms_saveFailed = false;

    m_iCacheState = readCache() ? STATE_LOADING : STATE_SAVING;
    PortColCacheHashBegin();
}
#else
void CColAccel::startCache()
{
    m_iCachingColSize = CPools::GetColModelPool().GetSize();

    m_iSectionSize = new int32[MAX_IPL_SECTIONS];
    m_iplDefs = new IplDef[MAX_IPLDEFS];
    m_colBounds = new CColDefAccelItem[MAX_COL_DEFS];

    // Accepted as the original's: class K, maintainer 2026-11-20 on #3296 (was FAKEMATCH #3017). A stand-in for the
    // dead use the PC binary proves was there: cl emits CColAccelItem's implicit constructor (5b2ab0) only for a use,
    // and PC's startCache (5b31a0) has none live. It's Android's own `new CColAccelItem[...]` from the cache-file code
    // PC compiled out (libGTASA's DWARF inlines the constructor here, at line 63); the `if (0)` stands in for what
    // removed it. It puts no object in .bss, where the original has none (dat8 placed bc4090-bc40d8, #3603).
    if (0)
        mp_caccColItems = new CColAccelItem[m_iCachingColSize];
}
#endif

bool CColAccel::isCacheLoading()
{
    return m_iCacheState == STATE_LOADING;
}

#ifdef PLATFORM_3DS
void CColAccel::endCache()
{
    char detail[96];
    if (m_iCacheState == STATE_SAVING)
        writeCache();
    else if (m_iCacheState == STATE_LOADING)
        PortColCacheReport("used");
    snprintf(detail, sizeof(detail), "data hash over %u bytes", (unsigned)PortColCacheHashedBytes());
    PortColCacheReport(detail);
    PortColCacheHashEnd();

    delete[] mp_caccIPLItems;
    mp_caccIPLItems = NULL;
    delete[] mp_caccColItems;
    mp_caccColItems = NULL;
    delete[] m_iSectionSize;
    m_iSectionSize = NULL;
    delete[] m_iplDefs;
    m_iplDefs = NULL;
    delete[] m_colBounds;
    m_colBounds = NULL;
    delete[] ms_sections;
    ms_sections = NULL;
    delete[] ms_lodCounts;
    ms_lodCounts = NULL;

    m_iCacheState = STATE_NONE;
    ms_colCached = false;
}
#else
void CColAccel::endCache()
{
    if (m_iCacheState == STATE_SAVING)
    {
        s_native fd = CFileMgr::OpenFileForWriting(mp_cCacheName);

        CFileMgr::Write(fd, (char *)&m_iNumColItems, sizeof(int32));
        int32 writeSize = m_iNumColItems * sizeof(CColAccelItem);
        int32 outputSize = CFileMgr::Write(fd, (char *)mp_caccColItems, writeSize);

        CFileMgr::Write(fd, (char *)&m_iNumSections, sizeof(int32));
        writeSize = m_iNumSections * sizeof(int32);
        outputSize = CFileMgr::Write(fd, (char *)m_iSectionSize, writeSize);

        writeSize = MAX_IPLDEFS * sizeof(IplDef);
        outputSize = CFileMgr::Write(fd, (char *)m_iplDefs, writeSize);

        CFileMgr::Write(fd, (char *)&m_iNumColBounds, sizeof(int32));
        writeSize = m_iNumColBounds * sizeof(CColDefAccelItem);
        outputSize = CFileMgr::Write(fd, (char *)m_colBounds, writeSize);

        CFileMgr::Write(fd, (char *)&m_iNumIPLItems, sizeof(int32));
        writeSize = m_iNumIPLItems * sizeof(CIplAccelItem);
        outputSize = CFileMgr::Write(fd, (char *)mp_caccIPLItems, writeSize);

        CFileMgr::CloseFile(fd);
    }

    if (mp_caccIPLItems)
    {
        delete[] mp_caccIPLItems;
        mp_caccIPLItems = NULL;
    }

    if (mp_caccColItems)
    {
        delete[] mp_caccColItems;
        mp_caccColItems = NULL;
    }

    delete[] m_iSectionSize;
    m_iSectionSize = NULL;
    delete[] m_iplDefs;
    m_iplDefs = NULL;
    delete[] m_colBounds;
    m_colBounds = NULL;

    m_iCacheState = STATE_NONE;
}
#endif

void CColAccel::addCacheCol(int32 iModelIndex, const CColModel &r_colModel)
{
#ifdef PLATFORM_3DS
    // Abort cache save if collision entries exceed the allocated pool capacity.
    if (m_iCacheState == STATE_SAVING && m_iNumColItems == m_iCachingColSize)
    {
        ms_saveFailed = true;
        return;
    }
#endif
    if (m_iCacheState == STATE_SAVING)
    {
        mp_caccColItems[m_iNumColItems].m_iModelIndex = iModelIndex;
        mp_caccColItems[m_iNumColItems].m_bounds = (CBoundingBox)r_colModel;
        mp_caccColItems[m_iNumColItems].m_level = r_colModel.m_level;
        mp_caccColItems[m_iNumColItems].m_hasCollisionVols = r_colModel.m_hasCollisionVolumes;

        m_iNumColItems++;
    }
}

void CColAccel::cacheLoadCol()
{
    CBaseModelInfo *pModel;

    if (m_iCacheState == STATE_LOADING)
    {
        for (int32 i = 0; i < m_iNumColItems; i++)
        {
#ifdef PLATFORM_3DS
            // Skip cached collision records whose model indices are absent in current definitions.
            if ((uint32)mp_caccColItems[i].m_iModelIndex >= NUM_MODEL_INFOS ||
                CModelInfo::GetModelInfo(mp_caccColItems[i].m_iModelIndex) == NULL)
                continue;
#endif
            pModel = CModelInfo::GetModelInfo(mp_caccColItems[i].m_iModelIndex);

            CColModel *pColModel = new CColModel;

            *(CBoundingBox *)pColModel = mp_caccColItems[i].m_bounds;
            pColModel->SetLevel(mp_caccColItems[i].m_level);
            pColModel->m_hasCollisionVolumes = mp_caccColItems[i].m_hasCollisionVols;

            pModel->SetColModel(pColModel, true);

            CColStore::IncludeModelIndex(mp_caccColItems[i].m_level, mp_caccColItems[i].m_iModelIndex);
        }
    }
}

void CColAccel::addColDef(ColDef colDef)
{
#ifdef PLATFORM_3DS
    // Abort cache save if bounding records exceed the fixed MAX_COL_DEFS array.
    if (m_iNumColBounds == MAX_COL_DEFS)
    {
        ms_saveFailed = true;
        return;
    }
#endif
    m_colBounds[m_iNumColBounds].bb = colDef.bb;
    m_colBounds[m_iNumColBounds].firstModel = colDef.firstModel;
    m_colBounds[m_iNumColBounds].lastModel = colDef.lastModel;
    m_colBounds[m_iNumColBounds].inMemoryAlways = colDef.inMemoryAlways;
    m_colBounds[m_iNumColBounds].interior = colDef.interior;

    m_iNumColBounds++;
}

void CColAccel::getColDef(ColDef &colDef)
{
#ifdef PLATFORM_3DS
    // Guard against reading past the bounding records stored in the cache file.
    if (m_iNumColBounds >= ms_totals.numColBounds)
        return;
#endif
    CColDefAccelItem ret = m_colBounds[m_iNumColBounds];

    colDef.bb = ret.bb;
    colDef.firstModel = ret.firstModel;
    colDef.lastModel = ret.lastModel;
    colDef.inMemoryAlways = ret.inMemoryAlways;
    colDef.interior = ret.interior;

    m_iNumColBounds++;
}

void CColAccel::setIplDef(int32 index, IplDef rect)
{
#ifdef PLATFORM_3DS
    // Ignore out-of-range or uninitialized IPL indices outside an active cache load.
    if (m_iplDefs == NULL || (uint32)index >= MAX_IPLDEFS)
        return;
#endif
    m_iplDefs[index] = rect;
}

IplDef CColAccel::getIplDef(int32 index)
{
    return m_iplDefs[index];
}

void CColAccel::cacheIPLSection(CEntity **ppListIn, int32 iListSize)
{
    if (m_iCacheState == STATE_LOADING)
    {
        for (; m_iNumIPLItems < m_iSectionSize[m_iNumSections]; m_iNumIPLItems++)
        {
#ifdef PLATFORM_3DS
            // Skip cached IPL actions whose model or entity indices are out of bounds.
            CIplAccelItem &item = mp_caccIPLItems[m_iNumIPLItems];
            if ((uint32)item.m_iModelIndex >= NUM_MODEL_INFOS || (uint32)item.m_iLodModelIndex >= NUM_MODEL_INFOS ||
                CModelInfo::GetModelInfo(item.m_iModelIndex) == NULL ||
                CModelInfo::GetModelInfo(item.m_iLodModelIndex) == NULL ||
                ((item.m_iActions & IPLACTION_UNDERWATER) && (uint32)item.m_iLodIndex >= (uint32)iListSize))
                continue;
#endif
            if (mp_caccIPLItems[m_iNumIPLItems].m_iActions & IPLACTION_UNDERWATER)
                ppListIn[mp_caccIPLItems[m_iNumIPLItems].m_iLodIndex]->m_nFlags.bUnderwater = true;

            if (mp_caccIPLItems[m_iNumIPLItems].m_iActions & IPLACTION_IS_LOD)
            {
                CModelInfo::GetModelInfo(mp_caccIPLItems[m_iNumIPLItems].m_iModelIndex)->SetIsLod(true);
            }

            if (mp_caccIPLItems[m_iNumIPLItems].m_iActions & IPLACTION_LOD_DISTANCE)
            {
                CModelInfo::GetModelInfo(mp_caccIPLItems[m_iNumIPLItems].m_iModelIndex)
                    ->SetLodDistance(IPL_LOD_CHILD_DRAW_DISTANCE);
            }

            if (mp_caccIPLItems[m_iNumIPLItems].m_iActions & IPLACTION_SHARE_LOD_COL)
            {
                CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(mp_caccIPLItems[m_iNumIPLItems].m_iModelIndex);
                CBaseModelInfo *pLodModelInfo = CModelInfo::GetModelInfo(mp_caccIPLItems[m_iNumIPLItems].m_iLodModelIndex);

                pLodModelInfo->DeleteCollisionModel();
                pLodModelInfo->SetColModel(&pModelInfo->GetColModel(), false);
            }
        }
        m_iNumSections++;
    }
    else if (m_iCacheState == STATE_SAVING)
    {
#ifdef PLATFORM_3DS
        // Stop recording sections once m_iNumSections reaches the fixed MAX_IPL_SECTIONS limit.
        if (m_iNumSections >= MAX_IPL_SECTIONS)
            return;
#endif
        m_iSectionSize[m_iNumSections] = m_iNumIPLItems;
        m_iNumSections++;
    }
}

void CColAccel::addIPLEntity(CEntity **ppListIn, int32 iListSize, int32 iEntityIndex)
{
    CIplAccelItem add;

    if (m_iCacheState != STATE_SAVING)
        return;

    CEntity *pEntity = ppListIn[iEntityIndex];
    CEntity *pLod = pEntity->GetLod();

    add.m_iIndex = iEntityIndex;
    add.m_iActions = 0;
    add.m_iModelIndex = pEntity->GetModelIndex();
    add.m_iLodModelIndex = pLod->GetModelIndex();

    if (pEntity->GetNumLodChildren() > 0 ||
        CModelInfo::GetModelInfo(pEntity->GetModelIndex())->GetLodDistance() > IPL_LOD_MIN_DRAW_DISTANCE)
        add.m_iActions = IPLACTION_IS_LOD;

    add.m_iLodIndex = -1;
    for (int32 i = 0; i < iListSize; i++)
    {
        if (ppListIn[i] == pLod)
        {
            add.m_iLodIndex = i;
            break;
        }
    }

    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(add.m_iModelIndex);
    CBaseModelInfo *pLodModelInfo = CModelInfo::GetModelInfo(add.m_iLodModelIndex);

    if (pLod->GetNumLodChildren() == 1)
    {
        if (pEntity->m_nFlags.bUnderwater)
            add.m_iActions |= IPLACTION_UNDERWATER;

        // RV (#3296): libGTASA inlines CBaseModelInfo::HasColModel twice in this test (441, Android's
        // `pModelInfo->HasColModel() && (!pLodModelInfo->HasColModel() || ...)`), but PC doesn't test the LOD's col
        // model: Android's form gives other bytes (5b3040 differs) (inl, 2026-11-21)
        if (&pLodModelInfo->GetColModel() != &pModelInfo->GetColModel() && pModelInfo->HasColModel())
            add.m_iActions |= IPLACTION_SHARE_LOD_COL;
    }
#ifdef PLATFORM_3DS
    // Check pending IPLACTION_IS_LOD because the normal path sets the flag beforehand.
    else if (pModelInfo->GetIsLod() || (add.m_iActions & IPLACTION_IS_LOD))
#else
    else if (pModelInfo->GetIsLod())
#endif
    {
        add.m_iActions |= IPLACTION_LOD_DISTANCE;
    }

#ifdef PLATFORM_3DS
    // Abort cache save if expanding the IPL action array fails.
    if (add.m_iActions && m_iNumIPLItems == m_iCachingIPLSize && !growIPLItems(m_iCachingIPLSize * 2))
    {
        ms_saveFailed = true;
        return;
    }
#endif
    if (add.m_iActions)
    {
        mp_caccIPLItems[m_iNumIPLItems] = add;
        m_iNumIPLItems++;
    }
}
