#ifndef GTASA_3DS_COLL_SPLIT_H
#define GTASA_3DS_COLL_SPLIT_H

// Split of the world's collision passes by pass, part, mover and kind of pair:
// - counts are kept in every frame
// - parts are timed in one frame of PORT_COLL_SPLIT_EVERY, picked at random
// - collision tests outside the passes, as by tasks, are left out

enum PortCollPass {
    PORT_COLL_PASS_FIRST,
    // Movers still touching something, without torque
    PORT_COLL_PASS_REPEAT,
    PORT_COLL_PASS_STUCK,
    // Both shift passes
    PORT_COLL_PASS_SHIFT,
    PORT_COLL_PASSES
};

enum PortCollPart {
    // Pass loops, with the matrix and frame updates after each mover
    PORT_COLL_PART_LOOP,
    // ProcessCollision's own code: steps, speeds, matrices
    PORT_COLL_PART_MOVE,
    // Broad phase: sector lists and bound spheres
    PORT_COLL_PART_WALK,
    // Narrow phase: entity code and the model bound test
    PORT_COLL_PART_NARROW,
    // Narrow phase: spheres and triangles picked near the other model
    PORT_COLL_PART_SELECT,
    // Narrow phase: spheres, boxes, triangles and lines tested
    PORT_COLL_PART_PRIMS,
    // Impulses and friction
    PORT_COLL_PART_RESPONSE,
    // Sector list entries of a moved entity
    PORT_COLL_PART_RELINK,
    PORT_COLL_PART_COUNT
};

enum PortCollMover { PORT_COLL_MOVER_PED, PORT_COLL_MOVER_VEHICLE, PORT_COLL_MOVER_OBJECT, PORT_COLL_MOVERS };

// Kinds of pair, whichever of the two moves; map dummies count as buildings
enum PortCollPairKind {
    PORT_COLL_PAIR_VEH_VEH,
    PORT_COLL_PAIR_VEH_MAP,
    PORT_COLL_PAIR_VEH_PED,
    PORT_COLL_PAIR_PED_PED,
    PORT_COLL_PAIR_PED_MAP,
    PORT_COLL_PAIR_VEH_OBJ,
    PORT_COLL_PAIR_PED_OBJ,
    PORT_COLL_PAIR_OBJ_MAP,
    PORT_COLL_PAIR_OBJ_OBJ,
    PORT_COLL_PAIR_KINDS
};

const unsigned PORT_COLL_SPLIT_EVERY = 4;

struct PortCollSplitTotals {
    unsigned frames;
    unsigned timedFrames;
    unsigned long long ownTicks;
    // Ticks of timed frames, less the cost of taking them
    unsigned long long passTicks[PORT_COLL_PASSES];
    unsigned long long partTicks[PORT_COLL_PART_COUNT];
    unsigned long long moverTicks[PORT_COLL_MOVERS];
    unsigned long long pairTicks[PORT_COLL_PAIR_KINDS];
    unsigned long long pairResponseTicks[PORT_COLL_PAIR_KINDS];
    // Counts of every frame
    unsigned movers[PORT_COLL_MOVERS];
    unsigned walks[PORT_COLL_MOVERS];
    unsigned simpleWalks;
    // List nodes walked: map lists, then lists of moving entities
    unsigned nodes[2];
    unsigned responses;
    unsigned relinks;
    unsigned pairs[PORT_COLL_PAIR_KINDS];
    // Pairs tested after the first pass
    unsigned pairsAgain[PORT_COLL_PAIR_KINDS];
    // Pairs past the model bound test, and pairs that touch
    unsigned pairsNear[PORT_COLL_PAIR_KINDS];
    unsigned pairsHit[PORT_COLL_PAIR_KINDS];
    // Triangles picked for the primitive tests, and those looked at for it
    unsigned triangles[PORT_COLL_PAIR_KINDS];
    unsigned scanned[PORT_COLL_PAIR_KINDS];
};

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)

// Inside the passes; and inside those of a timed frame
extern bool portCollSplitActive;
extern bool portCollSplitTimed;
extern unsigned portCollSplitNodes[2];

void PortCollSplitFrameStart();
void PortCollSplitFrameEnd(PortCollSplitTotals *into);
void PortCollSplitAdd(PortCollSplitTotals *into, const PortCollSplitTotals *from);
// stageTicks: the whole collision stage, shift passes included
void PortCollSplitWrite(const PortCollSplitTotals *totals, unsigned long long stageTicks, const char *label);

// Starts a pass, ending the one before; PORT_COLL_PASSES ends the last
void PortCollSplitPass(int pass);
// Returns what to give PortCollSplitLeave, or -1 when nothing is timed
int PortCollSplitEnter(int part);
void PortCollSplitLeave(int previous);
void PortCollSplitMoverBegin(int mover);
void PortCollSplitMoverEnd();
void PortCollSplitWalk(bool simple);
void PortCollSplitPairBegin(int kind);
void PortCollSplitPairNear();
void PortCollSplitPairScan(int count);
void PortCollSplitPairTriangles(int count);
void PortCollSplitPairEnd(int hits);
void PortCollSplitCountResponse();
void PortCollSplitCountRelink();

class PortCollSplitScope {
public:
    explicit PortCollSplitScope(int part) : previous(portCollSplitTimed ? PortCollSplitEnter(part) : -1) {}
    ~PortCollSplitScope() { PortCollSplitLeave(previous); }
    // Goes on in another part, up to the end of the block
    void Go(int part)
    {
        if (previous >= 0)
            PortCollSplitEnter(part);
    }

private:
    int previous;
    PortCollSplitScope(const PortCollSplitScope &);
    PortCollSplitScope &operator=(const PortCollSplitScope &);
};

class PortCollMoverScope {
public:
    explicit PortCollMoverScope(int mover) : active(portCollSplitActive)
    {
        if (active)
            PortCollSplitMoverBegin(mover);
    }
    ~PortCollMoverScope()
    {
        if (active)
            PortCollSplitMoverEnd();
    }

private:
    bool active;
    PortCollMoverScope(const PortCollMoverScope &);
    PortCollMoverScope &operator=(const PortCollMoverScope &);
};

#define PORT_COLL_SPLIT_PASS(pass) PortCollSplitPass(pass)
#define PORT_COLL_SPLIT_MOVER(mover) PortCollMoverScope portCollMover(mover)
#define PORT_COLL_SPLIT_WALK(simple)                                                                                   \
    PortCollSplitScope portCollSplit(PORT_COLL_PART_WALK);                                                             \
    if (portCollSplitActive)                                                                                           \
    PortCollSplitWalk(simple)
#define PORT_COLL_SPLIT_RESPONSE()                                                                                     \
    PortCollSplitScope portCollSplit(PORT_COLL_PART_RESPONSE);                                                         \
    if (portCollSplitActive)                                                                                           \
    PortCollSplitCountResponse()
#define PORT_COLL_SPLIT_RELINK()                                                                                       \
    PortCollSplitScope portCollSplit(PORT_COLL_PART_RELINK);                                                           \
    if (portCollSplitActive)                                                                                           \
    PortCollSplitCountRelink()
#define PORT_COLL_SPLIT_NODE(moving) (portCollSplitNodes[(moving) ? 1 : 0]++)
// One pair's narrow phase; statement sets hits
#define PORT_COLL_SPLIT_PAIR(kind, hits, statement)                                                                    \
    do {                                                                                                               \
        if (portCollSplitActive)                                                                                       \
            PortCollSplitPairBegin(kind);                                                                              \
        statement;                                                                                                     \
        if (portCollSplitActive)                                                                                       \
            PortCollSplitPairEnd(hits);                                                                                \
    } while (0)
#define PORT_COLL_SPLIT_NEAR()                                                                                         \
    PortCollSplitScope portCollSplit(PORT_COLL_PART_SELECT);                                                           \
    if (portCollSplitActive)                                                                                           \
    PortCollSplitPairNear()
#define PORT_COLL_SPLIT_SCAN(count)                                                                                    \
    do {                                                                                                               \
        if (portCollSplitActive)                                                                                       \
            PortCollSplitPairScan(count);                                                                              \
    } while (0)
#define PORT_COLL_SPLIT_PRIMS(triangles)                                                                               \
    do {                                                                                                               \
        portCollSplit.Go(PORT_COLL_PART_PRIMS);                                                                        \
        if (portCollSplitActive)                                                                                       \
            PortCollSplitPairTriangles(triangles);                                                                     \
    } while (0)

#else

#define PORT_COLL_SPLIT_PASS(pass)
#define PORT_COLL_SPLIT_MOVER(mover)
#define PORT_COLL_SPLIT_WALK(simple)
#define PORT_COLL_SPLIT_RESPONSE()
#define PORT_COLL_SPLIT_RELINK()
#define PORT_COLL_SPLIT_NODE(moving)
#define PORT_COLL_SPLIT_PAIR(kind, hits, statement) statement
#define PORT_COLL_SPLIT_NEAR()
#define PORT_COLL_SPLIT_SCAN(count)
#define PORT_COLL_SPLIT_PRIMS(triangles)

#endif

#endif
