#include <rwcore.h>

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@(#)$Id: //RenderWare/RW36Active/rwsdk/src/basync.c#1 $";

#ifdef PLATFORM_3DS
#include "frame_split_3ds.h"

/* Unrolled affine 3x4 matrix multiply preserving identity short-circuits and exact flag propagation. */
static inline void PortMatrixMultiplyAffine(RwMatrix *dst, const RwMatrix *src1, const RwMatrix *src2)
{
    const RwInt32 f1 = rwMatrixGetFlags(src1);
    const RwInt32 f2 = rwMatrixGetFlags(src2);

    if (f1 & rwMATRIXINTERNALIDENTITY)
    {
        RwMatrixCopy(dst, src2);
        return;
    }
    if (f2 & rwMATRIXINTERNALIDENTITY)
    {
        RwMatrixCopy(dst, src1);
        return;
    }

    {
        const RwReal b00 = src2->right.x, b01 = src2->right.y, b02 = src2->right.z;
        const RwReal b10 = src2->up.x, b11 = src2->up.y, b12 = src2->up.z;
        const RwReal b20 = src2->at.x, b21 = src2->at.y, b22 = src2->at.z;
        RwReal x, y, z;

        x = src1->right.x;
        y = src1->right.y;
        z = src1->right.z;
        dst->right.x = x * b00 + y * b10 + z * b20;
        dst->right.y = x * b01 + y * b11 + z * b21;
        dst->right.z = x * b02 + y * b12 + z * b22;

        x = src1->up.x;
        y = src1->up.y;
        z = src1->up.z;
        dst->up.x = x * b00 + y * b10 + z * b20;
        dst->up.y = x * b01 + y * b11 + z * b21;
        dst->up.z = x * b02 + y * b12 + z * b22;

        x = src1->at.x;
        y = src1->at.y;
        z = src1->at.z;
        dst->at.x = x * b00 + y * b10 + z * b20;
        dst->at.y = x * b01 + y * b11 + z * b21;
        dst->at.z = x * b02 + y * b12 + z * b22;

        {
            const RwReal b30 = src2->pos.x, b31 = src2->pos.y, b32 = src2->pos.z;

            x = src1->pos.x;
            y = src1->pos.y;
            z = src1->pos.z;
            dst->pos.x = x * b00 + y * b10 + z * b20 + b30;
            dst->pos.y = x * b01 + y * b11 + z * b21 + b31;
            dst->pos.z = x * b02 + y * b12 + z * b22 + b32;
        }
    }

    rwMatrixSetFlags(dst, f1 & f2);
}
#endif

/* Updates a dirty root's descendants: a frame's LTM is rebuilt from its parent's when it or an ancestor is marked
 * (the flags accumulate down the hierarchy), and its objects are synced */
static void FrameSyncHierarchyRecurse(RwFrame *frame, RwInt32 flags)
{
    while (frame)
    {
        RwInt32 accumflags = flags | rwObjectGetPrivateFlags(frame);

        if (accumflags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
#ifdef PLATFORM_3DS
            PORT_FRAME_SPLIT_MATRIX(frame);
            PORT_PED_ROOT_CHECK_REBUILT(frame);
            PortMatrixMultiplyAffine(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
#else
            RwMatrixMultiply(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
#endif
        }

        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) &
                                           ~(rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ));

#ifdef PLATFORM_3DS
        if (frame->child)
            FrameSyncHierarchyRecurse(frame->child, accumflags);
#else
        FrameSyncHierarchyRecurse(frame->child, accumflags);
#endif

        frame = frame->next;
    }
}

/* (rwline, 2026-11-14) Matches. libGTASA's line table (the same SDK code built as C++, with DWARF) settled it:
   the first link's load and its compare sit on one row at the column of a macro inside an `if (` (two lines above the
   locals' declarations), the object loop's body is one level deeper than the `while` that holds it, and the callback's
   load and call share one column (a macro: rwObjectHasFrameSync). With the list tested by rwLinkListEmpty round the
   loop, VC6 gives rwcore.lib's basync.obj byte for byte (frame in ebp, the end in edi): the extra test is the weight
   the notes below were missing. The Android rows were reproduced exactly by compiling this form with Android's own
   clang (r15c). */
static void FrameSyncHierarchyRecurseNoLTM(RwFrame *frame)
{
    while (frame)
    {
        if (!rwLinkListEmpty(&frame->objectList))
        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object;

                object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);
                rwObjectHasFrameSync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) & ~rwFRAMEPRIVATESUBTREESYNCOBJ);

#ifdef PLATFORM_3DS
        if (frame->child)
            FrameSyncHierarchyRecurseNoLTM(frame->child);
#else
        FrameSyncHierarchyRecurseNoLTM(frame->child);
#endif

        frame = frame->next;
    }
}

/* inlined into _rwFrameSyncDirty, with no address of its own */
static void FrameSyncHierarchy(RwFrame *frame)
{
    RwInt32 oldFlags = rwObjectGetPrivateFlags(frame);

    if (oldFlags & rwFRAMEPRIVATEHIERARCHYSYNCLTM)
    {
        if (oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
#ifdef PLATFORM_3DS
            PORT_FRAME_SPLIT_MATRIX(frame);
#endif
            RwMatrixCopy(&frame->ltm, &frame->modelling);
        }

        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        FrameSyncHierarchyRecurse(frame->child, oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM);
    }
    else
    {
        {
            RwLLLink *current, *end;

            current = rwLinkListGetFirstLLLink(&frame->objectList);
            end = rwLinkListGetTerminator(&frame->objectList);
            while (current != end)
            {
                RwObjectHasFrame *object = rwLLLinkGetData(current, RwObjectHasFrame, lFrame);

                object->sync(object);
                current = rwLLLinkGetNext(current);
            }
        }

        FrameSyncHierarchyRecurseNoLTM(frame->child);
    }

    rwObjectSetPrivateFlags(frame, oldFlags & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATEHIERARCHYSYNCOBJ |
                                                rwFRAMEPRIVATESUBTREESYNCLTM | rwFRAMEPRIVATESUBTREESYNCOBJ));
}

RwBool _rwFrameSyncDirty(void)
{
    RwLLLink *lpFrameCur, *lpFrameEnd;

#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_SYNC_BEGIN();
#endif
    lpFrameCur = rwLinkListGetFirstLLLink(&RWSRCGLOBAL(dirtyFrameList));
    lpFrameEnd = rwLinkListGetTerminator(&RWSRCGLOBAL(dirtyFrameList));
    while (lpFrameCur != lpFrameEnd)
    {
        RwFrame *rootFrame = rwLLLinkGetData(lpFrameCur, RwFrame, inDirtyListLink);

        FrameSyncHierarchy(rootFrame);
#ifdef PLATFORM_3DS
        PORT_FRAME_SPLIT_ROOT(rootFrame);
#endif

        lpFrameCur = rwLLLinkGetNext(lpFrameCur);
    }

    rwLinkListInitialize(&RWSRCGLOBAL(dirtyFrameList));
#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_SYNC_END();
#endif

    return TRUE;
}

static void FrameSyncHierarchyLTMRecurse(RwFrame *frame, RwInt32 flags)
{
    while (frame)
    {
        RwInt32 accumflags = flags | rwObjectGetPrivateFlags(frame);

        if (accumflags & rwFRAMEPRIVATESUBTREESYNCLTM)
        {
#ifdef PLATFORM_3DS
            PORT_FRAME_SPLIT_MATRIX(frame);
            PORT_PED_ROOT_CHECK_REBUILT(frame);
            PortMatrixMultiplyAffine(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
#else
            RwMatrixMultiply(&frame->ltm, &frame->modelling, &RwFrameGetParent(frame)->ltm);
#endif
            rwObjectSetPrivateFlags(frame, rwObjectGetPrivateFlags(frame) & ~rwFRAMEPRIVATESUBTREESYNCLTM);
        }

#ifdef PLATFORM_3DS
        if (frame->child)
            FrameSyncHierarchyLTMRecurse(frame->child, accumflags);
#else
        FrameSyncHierarchyLTMRecurse(frame->child, accumflags);
#endif

        frame = frame->next;
    }
}

#ifdef PLATFORM_3DS
/* Rebuild only the LTMs from below the root down to one frame, as the full walk would:
 * - rootFlags are the root's subtree flags, and the result adds those of the frames passed
 * - frame flags stay set, so that paths sharing a frame see the same ones */
RwInt32 _rwFramePortSyncPathLTM(RwFrame *frame, RwInt32 rootFlags)
{
    RwFrame *parent = RwFrameGetParent(frame);
    RwInt32 accumflags;

    if (!parent)
        return rootFlags;

    accumflags = _rwFramePortSyncPathLTM(parent, rootFlags) | rwObjectGetPrivateFlags(frame);
    if (accumflags & rwFRAMEPRIVATESUBTREESYNCLTM)
    {
        PORT_PED_ROOT_CHECK_REBUILT(frame);
        PortMatrixMultiplyAffine(&frame->ltm, &frame->modelling, &parent->ltm);
    }
    return accumflags;
}
#endif

void _rwFrameSyncHierarchyLTM(RwFrame *frame)
{
    RwInt32 oldFlags = rwObjectGetPrivateFlags(frame);

#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_EARLY_BEGIN();
#endif
    if (oldFlags & rwFRAMEPRIVATESUBTREESYNCLTM)
    {
#ifdef PLATFORM_3DS
        PORT_FRAME_SPLIT_MATRIX(frame);
#endif
        RwMatrixCopy(&frame->ltm, &frame->modelling);
    }

    FrameSyncHierarchyLTMRecurse(frame->child, oldFlags);

    rwObjectSetPrivateFlags(frame, oldFlags & ~(rwFRAMEPRIVATEHIERARCHYSYNCLTM | rwFRAMEPRIVATESUBTREESYNCLTM));
#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_EARLY_END();
#endif
}
