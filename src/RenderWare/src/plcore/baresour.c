#include <rwcore.h>

#include "baerr.h"
#include "resmem.h"
#ifdef PLATFORM_3DS
#include "rw_resources_3ds.h"
#endif

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/plcore/baresour.c#1 $";

/* PC's resources arena is a heap of its own (resmem), made at the arena's size, where Android's entries come from
   RwMalloc. The SDK's baresour.obj (rwcore.lib, stamped 48 build 9044) has the same bytes as the game, so the
   differences in the drafts below are that compiler's against cl 13.00.9466 */

RwModuleInfo resourcesModule;

#ifdef PLATFORM_3DS
#define RW_RES_PINNED_MAGIC_ARENA 0x52575041u
#define RW_RES_PINNED_MAGIC_HEAP 0x52575048u

/* Prefix header keeps pinned entries off LRU lists while remaining O(1) freeable. */
typedef struct PortRwPinnedEntry
{
    RwLLLink pinnedLink;
    RwUInt32 magic;
    RwUInt32 pad;
    RwResEntry entry;
} PortRwPinnedEntry;

static RwLinkList pinnedEntries;
static RwLinkList pinnedHeapEntries;
static RwUInt32 pinnedBytes = 0;
static RwUInt32 evictionCount = 0;
#endif

/* PC's makes the arena's heap here, at the size it's given, where Android's only sets the lists up */
static rwResources *ResourcesInit(rwResources *res, RwUInt32 size)
{
    if (size > 0)
    {
        res->memHeap = RwMalloc(size, rwID_RESOURCESMODULE | rwMEMHINTDUR_GLOBAL);
        if (!res->memHeap)
        {
            RWERRORCORE((E_RW_NOMEM, size));
            return NULL;
        }

        if (!_rwResHeapInit(res->memHeap, size))
        {
            RwFree(res->memHeap);
            RWERRORCORE((E_RW_INSUFFICIENTRESOURCES, 0));
            return NULL;
        }
    }
    else
    {
        res->memHeap = NULL;
    }

    rwLinkListInitialize(&res->entriesA);
    rwLinkListInitialize(&res->entriesB);
    res->usedEntries = &res->entriesA;
    res->freeEntries = &res->entriesB;
    res->maxSize = size;
    res->currentSize = 0;
    res->reusageSize = 0;
#ifdef PLATFORM_3DS
    rwLinkListInitialize(&pinnedEntries);
    rwLinkListInitialize(&pinnedHeapEntries);
    pinnedBytes = 0;
    evictionCount = 0;
#endif

    return res;
}

/* _rwResourcesOpen (807c90), _rwResourcesClose (807d80) and RwResourcesFreeResEntry, from Android's baresour.cpp, are
   filed under #374's chunk (babinfrm.cpp). RwResourcesFreeResEntry is here as the functions below inline it */

void *_rwResourcesOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RwUInt32 arenaSize;

    resourcesModule.globalsOffset = offset;

    arenaSize = RWSRCGLOBAL(resArenaInitSize);

    if (!ResourcesInit(&RWRESOURCESGLOBAL(res), arenaSize))
    {
        return NULL;
    }

    resourcesModule.numInstances++;

    return instance;
}

void *_rwResourcesClose(void *instance, RwInt32 offset, RwInt32 size)
{
    RwResourcesEmptyArena();

    _rwResHeapClose(RWRESOURCESGLOBAL(res.memHeap));
    RwFree(RWRESOURCESGLOBAL(res.memHeap));
    RWRESOURCESGLOBAL(res.memHeap) = NULL;

    resourcesModule.numInstances--;

    return instance;
}

RwBool RwResourcesFreeResEntry(RwResEntry *entry)
{
    if (entry->destroyNotify)
    {
        entry->destroyNotify(entry);
    }

    if (entry->ownerRef)
    {
        *entry->ownerRef = NULL;
    }

#ifdef PLATFORM_3DS
    if (!entry->link.next && entry->link.prev)
    {
        PortRwPinnedEntry *pinned = rwLLLinkGetData(entry, PortRwPinnedEntry, entry);

        if (entry->link.prev == &pinned->pinnedLink &&
            (pinned->magic == RW_RES_PINNED_MAGIC_ARENA || pinned->magic == RW_RES_PINNED_MAGIC_HEAP))
        {
            RwUInt32 magic = pinned->magic;
            RwInt32 entrySize = entry->size;

            rwLinkListRemoveLLLink(&pinned->pinnedLink);
            pinned->magic = 0;
            entry->link.prev = NULL;
            if (pinnedBytes >= (RwUInt32)entrySize)
            {
                pinnedBytes -= (RwUInt32)entrySize;
            }
            else
            {
                pinnedBytes = 0;
            }

            if (magic == RW_RES_PINNED_MAGIC_ARENA)
            {
                RWRESOURCESGLOBAL(res.currentSize) -= entrySize;
                _rwResHeapFree(pinned);
            }
            else
            {
                RwFree(pinned);
            }

            return TRUE;
        }
    }
#endif

    /* an entry in a list is in the arena's heap */
    if (entry->link.next)
    {
        rwLinkListRemoveLLLink(&entry->link);
        RWRESOURCESGLOBAL(res.currentSize) -= entry->size;
        _rwResHeapFree(entry);
    }
    else
    {
        RwFree(entry);
    }

    return TRUE;
}

/* The free list is initialised again at the end of each arm, and the used list read first: VC6 then reloads
   RwEngineInstance and the offset where the paths join, as the original does */
void _rwResourcesPurge(void)
{
    RwLinkList *freeEntries, *usedEntries;

    usedEntries = RWRESOURCESGLOBAL(res.usedEntries);
    freeEntries = RWRESOURCESGLOBAL(res.freeEntries);

    /* move the free entries to the end of the used list, then swap the lists: everything ends up free again */
    if (!rwLinkListEmpty(freeEntries))
    {
        if (rwLinkListEmpty(usedEntries))
        {
            usedEntries->link.next = freeEntries->link.next;
            usedEntries->link.next->prev = &usedEntries->link;
            usedEntries->link.prev = freeEntries->link.prev;
            usedEntries->link.prev->next = &usedEntries->link;

            rwLinkListInitialize(freeEntries);
        }
        else
        {
            RwLLLink *first, *last;

            last = usedEntries->link.prev;
            first = freeEntries->link.next;

            last->next = first;
            first->prev = last;

            last = freeEntries->link.prev;

            last->next = &usedEntries->link;
            usedEntries->link.prev = last;

            rwLinkListInitialize(freeEntries);
        }
    }

    RWRESOURCESGLOBAL(res.usedEntries) = freeEntries;
    RWRESOURCESGLOBAL(res.freeEntries) = usedEntries;
    RWRESOURCESGLOBAL(res.reusageSize) = 0;
}

RwResEntry *RwResourcesAllocateResEntry(void *owner, RwResEntry **ownerRef, RwInt32 size,
                                        RwResEntryDestroyNotify destroyNotify)
{
    RwResEntry *entry;
    RwBool exhaustedOptions = FALSE;

    while (!exhaustedOptions)
    {
        RwLLLink *end, *cur;

        entry = (RwResEntry *)_rwResHeapAlloc(RWRESOURCESGLOBAL(res.memHeap), sizeof(RwResEntry) + size);

        if (entry)
        {
            rwLinkListAddLLLink(RWRESOURCESGLOBAL(res.usedEntries), &entry->link);
            entry->owner = owner;
            entry->size = size;
            entry->ownerRef = ownerRef;
            entry->destroyNotify = destroyNotify;
            RWRESOURCESGLOBAL(res.currentSize) += size;

            if (ownerRef)
            {
                *ownerRef = entry;
            }

            return entry;
        }

        cur = rwLinkListGetLastLLLink(RWRESOURCESGLOBAL(res.freeEntries));
        end = rwLinkListGetTerminator(RWRESOURCESGLOBAL(res.freeEntries));
        if (cur != end)
        {
            entry = rwLLLinkGetData(cur, RwResEntry, link);
#ifdef PLATFORM_3DS
            evictionCount++;
#endif
            RwResourcesFreeResEntry(entry);
        }
        else
        {
            cur = rwLinkListGetLastLLLink(RWRESOURCESGLOBAL(res.usedEntries));
            end = rwLinkListGetTerminator(RWRESOURCESGLOBAL(res.usedEntries));
            if (cur != end)
            {
                entry = rwLLLinkGetData(cur, RwResEntry, link);
                RWRESOURCESGLOBAL(res.reusageSize) += entry->size;
#ifdef PLATFORM_3DS
                evictionCount++;
#endif
                RwResourcesFreeResEntry(entry);
            }
            else
            {
                exhaustedOptions = TRUE;
            }
        }
    }

    if (ownerRef)
    {
        *ownerRef = NULL;
    }

    RWERRORCORE((E_RW_INSUFFICIENTRESOURCES, size));
    return NULL;
}

#ifdef PLATFORM_3DS
RwResEntry *PortRwResourcesAllocatePinnedResEntry(void *owner, RwResEntry **ownerRef, RwInt32 size,
                                                  RwResEntryDestroyNotify destroyNotify)
{
    PortRwPinnedEntry *pinned = NULL;
    RwResEntry *entry;
    RwUInt32 totalSize;
    RwBool exhaustedOptions = FALSE;

    if (size < 0 || (RwUInt32)size > 0x7fffffffu - (RwUInt32)sizeof(PortRwPinnedEntry))
    {
        if (ownerRef)
        {
            *ownerRef = NULL;
        }
        RWERRORCORE((E_RW_INSUFFICIENTRESOURCES, size));
        return NULL;
    }

    totalSize = (RwUInt32)sizeof(PortRwPinnedEntry) + (RwUInt32)size;

    if (RWRESOURCESGLOBAL(res.memHeap))
    {
        while (!exhaustedOptions)
        {
            RwLLLink *end, *cur;

            pinned = (PortRwPinnedEntry *)_rwResHeapAlloc(RWRESOURCESGLOBAL(res.memHeap), totalSize);
            if (pinned)
            {
                pinned->magic = RW_RES_PINNED_MAGIC_ARENA;
                pinned->pad = 0;
                rwLinkListAddLLLink(&pinnedEntries, &pinned->pinnedLink);

                entry = &pinned->entry;
                /* Keep link.next NULL so RwResourcesUseResEntry never moves pinned entries to LRU lists. */
                entry->link.next = NULL;
                entry->link.prev = &pinned->pinnedLink;
                entry->owner = owner;
                entry->size = size;
                entry->ownerRef = ownerRef;
                entry->destroyNotify = destroyNotify;

                RWRESOURCESGLOBAL(res.currentSize) += size;
                pinnedBytes += (RwUInt32)size;

                if (ownerRef)
                {
                    *ownerRef = entry;
                }

                return entry;
            }

            /* Evict only non-pinned arena entries so pinned geometry stays resident. */
            cur = rwLinkListGetLastLLLink(RWRESOURCESGLOBAL(res.freeEntries));
            end = rwLinkListGetTerminator(RWRESOURCESGLOBAL(res.freeEntries));
            if (cur != end)
            {
                entry = rwLLLinkGetData(cur, RwResEntry, link);
                evictionCount++;
                RwResourcesFreeResEntry(entry);
            }
            else
            {
                cur = rwLinkListGetLastLLLink(RWRESOURCESGLOBAL(res.usedEntries));
                end = rwLinkListGetTerminator(RWRESOURCESGLOBAL(res.usedEntries));
                if (cur != end)
                {
                    entry = rwLLLinkGetData(cur, RwResEntry, link);
                    RWRESOURCESGLOBAL(res.reusageSize) += entry->size;
                    evictionCount++;
                    RwResourcesFreeResEntry(entry);
                }
                else
                {
                    exhaustedOptions = TRUE;
                }
            }
        }
    }

    /* Fall back to general heap once pinned entries saturate the resource arena. */
    pinned = (PortRwPinnedEntry *)RwMalloc(totalSize, rwID_RESOURCESMODULE | rwMEMHINTDUR_EVENT);
    if (pinned)
    {
        pinned->magic = RW_RES_PINNED_MAGIC_HEAP;
        pinned->pad = 0;
        rwLinkListAddLLLink(&pinnedHeapEntries, &pinned->pinnedLink);

        entry = &pinned->entry;
        entry->link.next = NULL;
        entry->link.prev = &pinned->pinnedLink;
        entry->owner = owner;
        entry->size = size;
        entry->ownerRef = ownerRef;
        entry->destroyNotify = destroyNotify;

        pinnedBytes += (RwUInt32)size;

        if (ownerRef)
        {
            *ownerRef = entry;
        }

        return entry;
    }

    if (ownerRef)
    {
        *ownerRef = NULL;
    }

    RWERRORCORE((E_RW_INSUFFICIENTRESOURCES, size));
    return NULL;
}

void PortRwResourcesGetStats(RwUInt32 *outCurrentBytes, RwUInt32 *outArenaSize, RwUInt32 *outEvictions,
                             RwUInt32 *outPinnedBytes)
{
    RwUInt32 currentBytes = 0;
    RwUInt32 arenaSize = 0;

    if (RwEngineInstance && resourcesModule.numInstances > 0)
    {
        RwInt32 cur = RWRESOURCESGLOBAL(res.currentSize);
        RwInt32 max = RWRESOURCESGLOBAL(res.maxSize);

        currentBytes = cur > 0 ? (RwUInt32)cur : 0;
        arenaSize = max > 0 ? (RwUInt32)max : 0;
    }

    if (outCurrentBytes)
    {
        *outCurrentBytes = currentBytes;
    }
    if (outArenaSize)
    {
        *outArenaSize = arenaSize;
    }
    if (outEvictions)
    {
        *outEvictions = evictionCount;
    }
    if (outPinnedBytes)
    {
        *outPinnedBytes = pinnedBytes;
    }
}
#endif

RwBool RwResourcesSetArenaSize(RwUInt32 size)
{
    rwResources *res;

    if (!resourcesModule.numInstances)
    {
        RWSRCGLOBAL(resArenaInitSize) = size;
        return TRUE;
    }

    res = &RWRESOURCESGLOBAL(res);

    res->maxSize = size;

    /* empty the arena and make its heap again at the new size */
    RwResourcesEmptyArena();
    _rwResHeapClose(res->memHeap);
    RwFree(res->memHeap);

    res->memHeap = RwMalloc(size, rwID_RESOURCESMODULE | rwMEMHINTDUR_EVENT);
    if (!res->memHeap)
    {
        res->maxSize = 0;
        RWERRORCORE((E_RW_NOMEM, size));
        return FALSE;
    }

    if (!_rwResHeapInit(res->memHeap, size))
    {
        RwFree(res->memHeap);
        RWERRORCORE((E_RW_INSUFFICIENTRESOURCES, 0));
        return FALSE;
    }

    return TRUE;
}

RwInt32 RwResourcesGetArenaSize(void)
{
    return RWRESOURCESGLOBAL(res.maxSize);
}

RwInt32 RwResourcesGetArenaUsage(void)
{
    RwLLLink *cur, *end;
    RwInt32 usage = RWRESOURCESGLOBAL(res.reusageSize);

    cur = rwLinkListGetFirstLLLink(RWRESOURCESGLOBAL(res.usedEntries));
    end = rwLinkListGetTerminator(RWRESOURCESGLOBAL(res.usedEntries));
    while (cur != end)
    {
        RwResEntry *entry = rwLLLinkGetData(cur, RwResEntry, link);

        usage += entry->size;
        cur = rwLLLinkGetNext(cur);
    }

    return usage;
}

RwBool RwResourcesEmptyArena(void)
{
    RwLLLink *cur, *end;

    rwLinkListGetLastLLLink(&RWRESOURCESGLOBAL(res.entriesA))->next =
        rwLinkListGetFirstLLLink(&RWRESOURCESGLOBAL(res.entriesB));

    cur = rwLinkListGetFirstLLLink(&RWRESOURCESGLOBAL(res.entriesA));
    end = rwLinkListGetTerminator(&RWRESOURCESGLOBAL(res.entriesB));

    while (cur != end)
    {
        RwResEntry *entry = rwLLLinkGetData(cur, RwResEntry, link);

        cur = rwLLLinkGetNext(cur);
        RwResourcesFreeResEntry(entry);
    }

    rwLinkListInitialize(&RWRESOURCESGLOBAL(res.entriesA));
    rwLinkListInitialize(&RWRESOURCESGLOBAL(res.entriesB));
    RWRESOURCESGLOBAL(res.reusageSize) = 0;

#ifdef PLATFORM_3DS
    while (!rwLinkListEmpty(&pinnedEntries))
    {
        PortRwPinnedEntry *pinned =
            rwLLLinkGetData(rwLinkListGetFirstLLLink(&pinnedEntries), PortRwPinnedEntry, pinnedLink);

        RwResourcesFreeResEntry(&pinned->entry);
    }
    rwLinkListInitialize(&pinnedEntries);

    while (!rwLinkListEmpty(&pinnedHeapEntries))
    {
        PortRwPinnedEntry *pinned =
            rwLLLinkGetData(rwLinkListGetFirstLLLink(&pinnedHeapEntries), PortRwPinnedEntry, pinnedLink);

        RwResourcesFreeResEntry(&pinned->entry);
    }
    rwLinkListInitialize(&pinnedHeapEntries);
    pinnedBytes = 0;
#endif

    return TRUE;
}
