#include "bamemory.h"
#include <stdint.h>

#include <stdlib.h>
#include <string.h>

/* The numbers left in this file are the free lists' heap of used-entry bits: one bit an entry, 8 to a byte (`+ 7`,
   `>> 3`), the first entry in the top bit (0x80) (#4452) */

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/plcore/bamemory.c#2 $";

/* The name of _freeListModuleOpen, which Android doesn't have, comes from the SDK's bamemory.obj */
static RwBool FreeListsEnabled = TRUE;

static RwLinkList _freeListList;
static RwFreeList _masterFreeList;
/* Set to 0: the original's .bss has the two after the lists, in this order (c9a630, c9a634), which VC6 gives only to
   statics with an initialiser (symptom 2026-11-19-2241) */
static RwBool _freeListModuleOpen = FALSE;
static RwFreeList *_masterFreeListPtr = NULL;

/* the master free list (of the free lists themselves): entries per block */
#define rwMASTERFREELISTBLOCKSIZE 16  /* real name unknown */

void _rwFreeListEnable(RwBool enabled)
{
    FreeListsEnabled = enabled;
}

#ifdef PLATFORM_3DS
/* Store active slot count in each slab header for constant-time full and empty checks. */
typedef struct FreeListBlockHeader
{
    RwLLLink link;
    RwUInt32 usedCount;
} FreeListBlockHeader;

#define FREELIST_BLOCK_HEADER_SIZE sizeof(FreeListBlockHeader)

static RwUInt8 *FreeListBlockData(RwLLLink *link, RwUInt32 heapEntries, RwUInt32 alignment)
{
    return (RwUInt8 *)(((uintptr_t)link + FREELIST_BLOCK_HEADER_SIZE + heapEntries + alignment - 1) &
                       ~((uintptr_t)alignment - 1));
}

/* Append new slabs to the tail so older low-address slabs fill first. */
static void FreeListAppendBlock(RwLinkList *list, RwLLLink *link)
{
    RwLLLink *term = rwLinkListGetTerminator(list);

    link->next = term;
    link->prev = term->prev;
    term->prev->next = link;
    term->prev = link;
}
#endif

static RwFreeList *FreeListCreate(RwUInt32 entrySize, RwUInt32 entriesPerBlock, RwUInt32 alignment, RwUInt32 blocks,
                                  RwFreeList *freeList, RwUInt32 hint);

RwFreeList *RwFreeListCreate(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment, RwUInt32 hint)
{
    return FreeListCreate(entrySize, entriesPerBlock, alignment, 1, NULL, hint);
}

static void _RwFreeListFree(RwFreeList *freeList)
{
    RwLLLink *link;
    RwLLLink *lastLink;

    lastLink = rwLinkListGetTerminator(&freeList->blockList);
    link = rwLinkListGetFirstLLLink(&freeList->blockList);

    while (link != lastLink)
    {
        rwLinkListRemoveLLLink(link);
        RwFree(link);
        link = rwLinkListGetFirstLLLink(&freeList->blockList);
    }

    if (!(freeList->flags & rwFREELISTFLAG_STATIC))
    {
        if (_masterFreeListPtr == freeList || !_masterFreeListPtr)
        {
            RwFree(freeList);
        }
        else
        {
            RwFreeListFree(_masterFreeListPtr, freeList);
        }
    }
}

static RwFreeList *FreeListCreate(RwUInt32 entrySize, RwUInt32 entriesPerBlock, RwUInt32 alignment, RwUInt32 blocks,
                                  RwFreeList *freeList, RwUInt32 hint)
{
    RwUInt32 alignedBlockSize;
    RwUInt32 heapSize;

    if (!FreeListsEnabled)
    {
        blocks = 0;
    }

    if (!alignment)
    {
        alignment = sizeof(RwUInt32);
    }

    if (!freeList)
    {
        freeList = _masterFreeListPtr ? (RwFreeList *)RwFreeListAlloc(_masterFreeListPtr, RwMemoryHintGetDuration(hint))
                                      : (RwFreeList *)RwMalloc(sizeof(RwFreeList), RwMemoryHintGetDuration(hint));

        if (!freeList)
        {
            return NULL;
        }

        freeList->flags = rwFREELISTFLAG_FREEBLOCKS;
    }
    else
    {
        freeList->flags = rwFREELISTFLAG_STATIC | rwFREELISTFLAG_FREEBLOCKS;
    }

    alignedBlockSize = (entrySize + alignment - 1) & ~(alignment - 1);
    heapSize = (entriesPerBlock + 7) >> 3;

    freeList->entrySize = alignedBlockSize;
    freeList->entriesPerBlock = entriesPerBlock;
    freeList->alignment = alignment;
    freeList->heapSize = heapSize;
    rwLinkListInitialize(&freeList->blockList);

    while (blocks > 0)
    {
#ifdef PLATFORM_3DS
        FreeListBlockHeader *header = (FreeListBlockHeader *)RwMalloc(
            FREELIST_BLOCK_HEADER_SIZE + heapSize + alignment + (alignedBlockSize * entriesPerBlock) - 1, hint);
        RwLLLink *link = header ? &header->link : NULL;
#else
        RwLLLink *link =
            (RwLLLink *)RwMalloc(sizeof(RwLLLink) + heapSize + alignment + (alignedBlockSize * entriesPerBlock) - 1, hint);
#endif

        if (!link)
        {
            _RwFreeListFree(freeList);
            return NULL;
        }

        rwLLLinkInitialize(link);
#ifdef PLATFORM_3DS
        header->usedCount = 0;
        FreeListAppendBlock(&freeList->blockList, link);
        memset(((RwUInt8 *)link) + FREELIST_BLOCK_HEADER_SIZE, 0, heapSize);
#else
        rwLinkListAddLLLink(&freeList->blockList, link);
        memset(((RwUInt8 *)link) + sizeof(RwLLLink), 0, heapSize);
#endif

        blocks--;
    }

    rwLinkListAddLLLink(&_freeListList, &freeList->link);

    return freeList;
}

RwFreeList *RwFreeListCreateAndPreallocateSpace(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment,
                                                RwInt32 numBlocksToPreallocate,
                                                RwFreeList *inPlaceSpaceForFreeListStruct, RwUInt32 hint)
{
    return FreeListCreate(entrySize, entriesPerBlock, alignment, numBlocksToPreallocate, inPlaceSpaceForFreeListStruct,
                          hint);
}

RwBool RwFreeListDestroy(RwFreeList *freeList)
{
    rwLinkListRemoveLLLink(&freeList->link);
    _RwFreeListFree(freeList);

    return TRUE;
}

void RwFreeListSetFlags(RwFreeList *freeList, RwUInt32 flags)
{
    freeList->flags |= flags & ~rwFREELISTFLAG_STATIC;
}

RwUInt32 RwFreeListGetFlags(RwFreeList *freeList)
{
    return freeList->flags;
}

void *_rwFreeListAllocReal(RwFreeList *freeList, RwUInt32 hint)
{
    RwUInt8 heapElement, mask;
    void *freeEntry = NULL;
    RwUInt32 i, j;
    RwUInt32 heapEntries;
    RwLLLink *link;
    RwUInt32 checkEntries;

    heapEntries = freeList->heapSize;
    link = rwLinkListGetFirstLLLink(&freeList->blockList);

    while (link != rwLinkListGetTerminator(&freeList->blockList) && !freeEntry)
    {
#ifdef PLATFORM_3DS
        FreeListBlockHeader *header = (FreeListBlockHeader *)link;
        RwUInt8 *heap;

        if (header->usedCount >= freeList->entriesPerBlock)
        {
            link = rwLLLinkGetNext(link);
            continue;
        }

        heap = ((RwUInt8 *)link) + FREELIST_BLOCK_HEADER_SIZE;
#else
        RwUInt8 *heap = ((RwUInt8 *)link) + sizeof(RwLLLink);
#endif

        checkEntries = freeList->entriesPerBlock;

        for (i = 0; i < heapEntries; i++)
        {
            heapElement = heap[i];

            if (heapElement != 0xff)
            {
                for (j = 0; (j < 8) && (checkEntries > 0); j++, checkEntries--)
                {
                    mask = (RwUInt8)(0x80 >> j);

                    if (!(heapElement & mask))
                    {
                        heap[i] |= mask;
#ifdef PLATFORM_3DS
                        header->usedCount++;
                        freeEntry = FreeListBlockData(link, heapEntries, freeList->alignment) +
                                    ((i << 3) + j) * freeList->entrySize;
#else
                        /* the ports' (#4421): the address in a pointer-sized integer */
                        freeEntry = (RwUInt8 *)(((uintptr_t)link + sizeof(RwLLLink) + heapEntries + freeList->alignment - 1) &
                                                ~((uintptr_t)freeList->alignment - 1)) +
                                    ((i << 3) + j) * freeList->entrySize;
#endif
                        break;
                    }
                }
            }
            else
            {
                checkEntries -= 8;
            }

            if (freeEntry)
            {
                break;
            }
        }

        link = rwLLLinkGetNext(link);
    }

    if (!freeEntry)
    {
#ifdef PLATFORM_3DS
        FreeListBlockHeader *header = (FreeListBlockHeader *)RwMalloc(
            FREELIST_BLOCK_HEADER_SIZE + heapEntries + (freeList->entriesPerBlock * freeList->entrySize) +
                freeList->alignment - 1,
            hint);
        link = header ? &header->link : NULL;
        if (!link)
        {
            return NULL;
        }

        header->usedCount = 1;
        memset(((RwUInt8 *)link) + FREELIST_BLOCK_HEADER_SIZE, 0, heapEntries);
        FreeListAppendBlock(&freeList->blockList, link);
        ((RwUInt8 *)link)[FREELIST_BLOCK_HEADER_SIZE] = 0x80;

        freeEntry = FreeListBlockData(link, heapEntries, freeList->alignment);
#else
        link = (RwLLLink *)RwMalloc(sizeof(RwLLLink) + heapEntries + (freeList->entriesPerBlock * freeList->entrySize) +
                                        freeList->alignment - 1,
                                    hint);
        if (!link)
        {
            return NULL;
        }

        memset(((RwUInt8 *)link) + sizeof(RwLLLink), 0, heapEntries);
        rwLinkListAddLLLink(&freeList->blockList, link);
        ((RwUInt8 *)link)[sizeof(RwLLLink)] = 0x80;

        /* the ports' (#4421): the address in a pointer-sized integer */
        freeEntry = (void *)(((uintptr_t)link + sizeof(RwLLLink) + heapEntries + freeList->alignment - 1) &
                             ~((uintptr_t)freeList->alignment - 1));
#endif
    }

    return freeEntry;
}

#ifdef PLATFORM_3DS
static RwBool FreeListBlockIsEmpty(const FreeListBlockHeader *header)
{
    return header->usedCount == 0;
}
#else
static RwBool FreeListBlockIsEmpty(RwUInt8 *heap, RwUInt32 heapEntries)
{
    RwUInt32 i;
    RwUInt32 sum;

    sum = 0;
    for (i = 0; i < heapEntries; i++)
    {
        sum += heap[i];
    }

    return sum == 0;
}
#endif

RwFreeList *_rwFreeListFreeReal(RwFreeList *freeList, void *entry)
{
    RwUInt32 heapEntries;
    RwUInt8 *dataBlock;
    RwLLLink *link, *lastLink;

    link = rwLinkListGetFirstLLLink(&freeList->blockList);
    heapEntries = freeList->heapSize;
    lastLink = rwLinkListGetTerminator(&freeList->blockList);

    while (link != lastLink)
    {
#ifdef PLATFORM_3DS
        dataBlock = FreeListBlockData(link, heapEntries, freeList->alignment);

        if ((RwUInt8 *)entry >= dataBlock &&
            (RwUInt8 *)entry < dataBlock + (freeList->entriesPerBlock * freeList->entrySize))
        {
            FreeListBlockHeader *header = (FreeListBlockHeader *)link;
            RwUInt32 entryIndex = (RwUInt32)(((RwUInt8 *)entry - dataBlock) / freeList->entrySize);
            RwUInt32 heapElement = entryIndex >> 3;
            RwUInt8 *heap = ((RwUInt8 *)link) + FREELIST_BLOCK_HEADER_SIZE;
            RwUInt8 mask = (RwUInt8)(0x80 >> (entryIndex - (heapElement << 3)));

            if (heap[heapElement] & mask)
            {
                heap[heapElement] &= ~mask;
                if (header->usedCount > 0)
                {
                    header->usedCount--;
                }
            }

            if (freeList->flags & rwFREELISTFLAG_FREEBLOCKS)
            {
                if (FreeListBlockIsEmpty(header))
                {
                    rwLinkListRemoveLLLink(link);
                    RwFree(link);
                }
            }

            return freeList;
        }
#else
        dataBlock = ((RwUInt8 *)link) + sizeof(RwLLLink) + heapEntries;

        if ((RwUInt8 *)entry >= dataBlock &&
            (RwUInt8 *)entry <= dataBlock + (freeList->entriesPerBlock * freeList->entrySize))
        {
            RwUInt32 entryIndex = (RwUInt32)(((RwUInt8 *)entry - dataBlock) / freeList->entrySize);
            RwUInt32 heapElement = entryIndex >> 3;
            /* after heapElement, which is what makes it [link + index + 8] and not [index + link + 8] */
            RwUInt8 *heap = ((RwUInt8 *)link) + sizeof(RwLLLink);
            RwUInt8 mask = (RwUInt8)(0x80 >> (entryIndex - (heapElement << 3)));

            heap[heapElement] &= ~mask;

            if (freeList->flags & rwFREELISTFLAG_FREEBLOCKS)
            {
                if (FreeListBlockIsEmpty(heap, heapEntries))
                {
                    rwLinkListRemoveLLLink(link);
                    RwFree(link);
                }
            }

            return freeList;
        }
#endif

        link = rwLLLinkGetNext(link);
    }

    return NULL;
}

RwInt32 RwFreeListPurge(RwFreeList *freeList)
{
#ifndef PLATFORM_3DS
    RwUInt32 heapEntries;
#endif
    RwLLLink *link, *lastLink, *nextLink;
    RwInt32 blocksFreed = 0;

#ifndef PLATFORM_3DS
    heapEntries = freeList->heapSize;
#endif
    link = rwLinkListGetFirstLLLink(&freeList->blockList);
    lastLink = rwLinkListGetTerminator(&freeList->blockList);

    while (link != lastLink)
    {
#ifdef PLATFORM_3DS
        FreeListBlockHeader *header = (FreeListBlockHeader *)link;

        nextLink = rwLLLinkGetNext(link);

        if (FreeListBlockIsEmpty(header))
        {
            rwLinkListRemoveLLLink(link);
            RwFree(link);
            blocksFreed++;
        }
#else
        RwUInt8 *heap = ((RwUInt8 *)link) + sizeof(RwLLLink);

        rwLinkListRemoveLLLink(link);
        nextLink = rwLLLinkGetNext(link);

        if (FreeListBlockIsEmpty(heap, heapEntries))
        {
            RwFree(link);
            blocksFreed++;
        }
        else
        {
            rwLinkListAddLLLink(&freeList->blockList, link);
        }
#endif

        link = nextLink;
    }

    return freeList->entrySize * blocksFreed;
}


/* heapEntries is set before link, where Android sets link first: VC6 sorts the aligned entry's sum by C2's symbol
   numbers, which follow the order the locals are first used, and the original adds link first, so its link has the
   higher number (VC6's commute log: alignment, link, heapEntries, 7; the SDK's bamemory.obj has the game's bytes) */
RwFreeList *RwFreeListForAllUsed(RwFreeList *freeList, RwFreeListCallBack fpCallBack, void *pData)
{
    RwUInt32 heapEntries;
    RwLLLink *link, *nextLink;

    heapEntries = freeList->heapSize;
    link = rwLinkListGetFirstLLLink(&freeList->blockList);

    while (link != rwLinkListGetTerminator(&freeList->blockList))
    {
        RwUInt8 *heapCopy;
        RwUInt32 heapElement;
        RwUInt8 mask;
        RwUInt32 i, j;
#ifdef PLATFORM_3DS
        RwUInt8 *dataBlock;

        nextLink = rwLLLinkGetNext(link);
        if (FreeListBlockIsEmpty((const FreeListBlockHeader *)link))
        {
            link = nextLink;
            continue;
        }
#endif

        heapCopy = (RwUInt8 *)RwMalloc(heapEntries, rwMEMHINTDUR_FUNCTION);
        if (!heapCopy)
        {
            return NULL;
        }

#ifdef PLATFORM_3DS
        memcpy(heapCopy, ((RwUInt8 *)link) + FREELIST_BLOCK_HEADER_SIZE, heapEntries);
        dataBlock = FreeListBlockData(link, heapEntries, freeList->alignment);
#else
        memcpy(heapCopy, ((RwUInt8 *)link) + sizeof(RwLLLink), heapEntries);
        nextLink = rwLLLinkGetNext(link);
#endif

        for (i = 0; i < heapEntries; i++)
        {
            heapElement = heapCopy[i];

            if (heapElement)
            {
                for (j = 0; j < 8; j++)
                {
                    mask = (RwUInt8)(0x80 >> j);

                    if (heapElement & mask)
                    {
#ifdef PLATFORM_3DS
                        fpCallBack(dataBlock + ((i << 3) + j) * freeList->entrySize, pData);
#else
                        /* the ports' (#4421): the address in a pointer-sized integer */
                        fpCallBack((RwUInt8 *)(((uintptr_t)link + sizeof(RwLLLink) + heapEntries + freeList->alignment - 1) &
                                               ~((uintptr_t)freeList->alignment - 1)) +
                                       ((i << 3) + j) * freeList->entrySize,
                                   pData);
#endif
                    }
                }
            }
        }

        RwFree(heapCopy);
        link = nextLink;
    }

    return freeList;
}


RwInt32 RwFreeListPurgeAllFreeLists(void)
{
    RwInt32 memoryFreed = 0;
    RwLLLink *cur;

    cur = rwLinkListGetFirstLLLink(&_freeListList);

    while (cur != rwLinkListGetTerminator(&_freeListList))
    {
        RwFreeList *freeList = rwLLLinkGetData(cur, RwFreeList, link);
        RwInt32 thisMemoryFreed = RwFreeListPurge(freeList);

        if (thisMemoryFreed > 0)
        {
            memoryFreed += thisMemoryFreed;
        }

        cur = rwLLLinkGetNext(cur);
    }

    return memoryFreed;
}

static RwBool _rwFreeListModuleOpen(void)
{
    rwLinkListInitialize(&_freeListList);
    _freeListModuleOpen = TRUE;

    _masterFreeListPtr =
        FreeListCreate(sizeof(RwFreeList), rwMASTERFREELISTBLOCKSIZE, sizeof(RwUInt32), 0, &_masterFreeList,
                       rwMEMHINTDUR_GLOBAL);
    if (!_masterFreeListPtr)
    {
        _freeListModuleOpen = FALSE;
        return FALSE;
    }

    rwLinkListRemoveLLLink(&_masterFreeListPtr->link);

    return TRUE;
}

static void _rwFreeListModuleClose(void)
{
    while (rwLinkListGetFirstLLLink(&_freeListList) != rwLinkListGetTerminator(&_freeListList))
    {
        RwFreeListDestroy(rwLLLinkGetData(rwLinkListGetFirstLLLink(&_freeListList), RwFreeList, link));
    }

    RwFreeListDestroy(_masterFreeListPtr);
    _masterFreeListPtr = NULL;
    _freeListModuleOpen = FALSE;
}

static void *HMalloc(size_t size, RwUInt32 hint)
{
    return malloc(size);
}

static void *HRealloc(void *mem, size_t newSize, RwUInt32 hint)
{
    return realloc(mem, newSize);
}

static void *HCalloc(size_t numObj, size_t sizeObj, RwUInt32 hint)
{
    return calloc(numObj, sizeObj);
}

RwBool _rwMemoryOpen(const RwMemoryFunctions *memFuncs)
{
    if (!_rwFreeListModuleOpen())
    {
        return FALSE;
    }

    if (memFuncs)
    {
        RWSRCGLOBAL(memoryFuncs) = *memFuncs;
    }
    else
    {
        RWSRCGLOBAL(memoryFuncs).rwmalloc = HMalloc;
        RWSRCGLOBAL(memoryFuncs).rwfree = free;
        RWSRCGLOBAL(memoryFuncs).rwrealloc = HRealloc;
        RWSRCGLOBAL(memoryFuncs).rwcalloc = HCalloc;
    }

    return TRUE;
}

void _rwMemoryClose(void)
{
    _rwFreeListModuleClose();
}

RwMemoryFunctions *RwOsGetMemoryInterface(void)
{
    return &RWSRCGLOBAL(memoryFuncs);
}
