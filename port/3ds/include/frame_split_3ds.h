#ifndef GTASA_3DS_FRAME_SPLIT_H
#define GTASA_3DS_FRAME_SPLIT_H

// Split of RenderWare's frame matrix syncs by what each hierarchy belongs to:
// - hierarchies and recomputed matrices are counted in every frame
// - syncs are timed in one frame of PORT_FRAME_SPLIT_EVERY, picked at random
// - owners are named after the scene is drawn, outside the update time

enum PortFrameOwner {
    PORT_FRAME_OWNER_NONE,
    PORT_FRAME_OWNER_VEHICLE,
    // Pedestrians and their weapon models
    PORT_FRAME_OWNER_PED,
    PORT_FRAME_OWNER_OBJECT
};

enum PortFrameKind {
    // CRenderer::RenderOneNonRoad ran for the vehicle in this frame, or did not
    PORT_FRAME_KIND_VEHICLE_DRAWN,
    PORT_FRAME_KIND_VEHICLE_UNDRAWN,
    PORT_FRAME_KIND_PED,
    PORT_FRAME_KIND_OBJECT,
    // No pool entity owns the root; told apart by the root's first object
    PORT_FRAME_KIND_CAMERA,
    PORT_FRAME_KIND_LIGHT,
    PORT_FRAME_KIND_ATOMIC,
    // Root without objects, as of a clump outside the pools
    PORT_FRAME_KIND_BARE,
    PORT_FRAME_KINDS
};

#define PORT_FRAME_SPLIT_EVERY 4

typedef struct PortFrameSplitTotals {
    unsigned frames;
    unsigned timedFrames;
    unsigned long long ownTicks;
    // Ticks of timed frames, less the cost of taking them:
    // syncs at the main camera's begin, then all others
    unsigned long long syncTicks[2];
    unsigned long long kindTicks[PORT_FRAME_KINDS];
    unsigned long long earlyTicks;
    // Counts of every frame
    unsigned roots[PORT_FRAME_KINDS];
    // Matrices recomputed, and those of frames that hold an object
    unsigned matrices[PORT_FRAME_KINDS];
    unsigned holders[PORT_FRAME_KINDS];
    // Matrix queries that recomputed a hierarchy before its sync
    unsigned early;
    unsigned earlyMatrices;
    unsigned pedRoots;
    // Hierarchies past the table's room, in no kind
    unsigned lost;
} PortFrameSplitTotals;

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)

#ifdef __cplusplus
extern "C" {
#endif

// Matrices recomputed so far, and those of frames holding an object
extern unsigned portFrameSplitSeen[2];

void PortFrameSplitSyncBegin(void);
// After each hierarchy; type is its root's first object's, or -1
void PortFrameSplitRoot(const void *root, int type);
void PortFrameSplitSyncEnd(void);
void PortFrameSplitEarlyBegin(void);
void PortFrameSplitEarlyEnd(void);

#ifdef __cplusplus
}

void PortFrameSplitFrameStart();
void PortFrameSplitFrameEnd(PortFrameSplitTotals *into);
void PortFrameSplitAdd(PortFrameSplitTotals *into, const PortFrameSplitTotals *from);
void PortFrameSplitWrite(const PortFrameSplitTotals *totals, const char *label);

// The main camera's begin starts or ends
void PortFrameSplitMain(bool inside);
void PortFrameSplitPedRoots(unsigned roots);
void PortFrameSplitDrawn(const void *root);
void PortFrameSplitOwner(const void *root, PortFrameOwner owner);
// Names the owners of the hierarchies synced so far
void PortFrameSplitResolve();
// Game side: passes every pool entity's frame to PortFrameSplitOwner
void PortFrameSplitWalkPools();

#define PORT_FRAME_SPLIT_MAIN(inside) PortFrameSplitMain(inside)
#define PORT_FRAME_SPLIT_PED_ROOTS(roots) PortFrameSplitPedRoots(roots)
#define PORT_FRAME_SPLIT_DRAWN(root) PortFrameSplitDrawn(root)
#define PORT_FRAME_SPLIT_RESOLVE() PortFrameSplitResolve()
#endif

#define PORT_FRAME_SPLIT_MATRIX(frame)                                                                                 \
    (portFrameSplitSeen[0]++, portFrameSplitSeen[1] += !rwLinkListEmpty(&(frame)->objectList))
#define PORT_FRAME_SPLIT_SYNC_BEGIN() PortFrameSplitSyncBegin()
#define PORT_FRAME_SPLIT_ROOT(root)                                                                                    \
    PortFrameSplitRoot(root, rwLinkListEmpty(&(root)->objectList)                                                      \
                                 ? -1                                                                                  \
                                 : (int)RwObjectGetType(rwLLLinkGetData(rwLinkListGetFirstLLLink(&(root)->objectList), \
                                                                        RwObjectHasFrame, lFrame)))
#define PORT_FRAME_SPLIT_SYNC_END() PortFrameSplitSyncEnd()
#define PORT_FRAME_SPLIT_EARLY_BEGIN() PortFrameSplitEarlyBegin()
#define PORT_FRAME_SPLIT_EARLY_END() PortFrameSplitEarlyEnd()

#else

#define PORT_FRAME_SPLIT_MAIN(inside)
#define PORT_FRAME_SPLIT_PED_ROOTS(roots)
#define PORT_FRAME_SPLIT_DRAWN(root)
#define PORT_FRAME_SPLIT_RESOLVE()
#define PORT_FRAME_SPLIT_MATRIX(frame)
#define PORT_FRAME_SPLIT_SYNC_BEGIN()
#define PORT_FRAME_SPLIT_ROOT(root)
#define PORT_FRAME_SPLIT_SYNC_END()
#define PORT_FRAME_SPLIT_EARLY_BEGIN()
#define PORT_FRAME_SPLIT_EARLY_END()

#endif

#ifdef GTASA_3DS_PED_ROOT_CHECK

// Private flag of a pedestrian's frame whose LTM the root shortcut left old
#define PORT_PED_ROOT_CHECK_STALE 0x80

// Totals since the start of the run
typedef struct PortPedRootCheck {
    // Pedestrians the shortcut took, those of them in vehicles, and dirty ones left to the full sync
    unsigned peds;
    unsigned inVehicle;
    unsigned left;
    // Matrices compared with the full sync's, and the differing ones
    unsigned matrices;
    unsigned different;
    // Objects on frames whose sync the shortcut does not call
    unsigned objects;
    // Frames left old, reads of such a frame, and frames rebuilt on top of one, which stay marked
    unsigned stale;
    unsigned staleReads;
    unsigned staleParents;
    // Hierarchies too large to compare
    unsigned skipped;
} PortPedRootCheck;

#ifdef __cplusplus
extern "C" {
#endif
extern PortPedRootCheck portPedRootCheck;
#ifdef __cplusplus
}
void PortPedRootCheckWrite(const char *label);
void PortPedRootCheckLayout(const char *detail);
// Logs the first few differing matrices
void PortPedRootCheckDifferent(int model, const char *frame, const float *got, const float *full);
#endif

// Used where a child's LTM is rebuilt from its parent's
#define PORT_PED_ROOT_CHECK_REBUILT(frame)                                                                             \
    do {                                                                                                               \
        const RwInt32 stale = rwObjectGetPrivateFlags(RwFrameGetParent(frame)) & PORT_PED_ROOT_CHECK_STALE;            \
        portPedRootCheck.staleParents += stale != 0;                                                                   \
        rwObjectSetPrivateFlags(frame, (rwObjectGetPrivateFlags(frame) & ~PORT_PED_ROOT_CHECK_STALE) | stale);         \
    } while (0)
#else
#define PORT_PED_ROOT_CHECK_REBUILT(frame)
#endif

#endif
