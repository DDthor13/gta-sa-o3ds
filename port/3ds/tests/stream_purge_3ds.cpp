#include "stream_purge_3ds.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckDeferPredicateAndStorage()
{
    PortStreamPurgeState state;
    PortStreamPurgeReset(&state);
    CHECK(sizeof(state.bits) == 4096u);
    CHECK(PortStreamPurgeShouldDefer(true) == true);
    CHECK(PortStreamPurgeShouldDefer(false) == false);
    CHECK(PortStreamPurgeDeferredCount(&state) == 0u);
}

static void CheckBitsetBoundsAndReset()
{
    PortStreamPurgeState state;
    PortStreamPurgeReset(&state);

    // Verify null state pointers and out-of-range indices are handled safely.
    PortStreamPurgeReset(NULL);
    PortStreamPurgeMarkDeferred(NULL, 5);
    PortStreamPurgeClear(NULL, 5);
    CHECK(!PortStreamPurgeIsDeferred(NULL, 5));
    CHECK(PortStreamPurgeDeferredCount(NULL) == 0u);
    CHECK(!PortStreamPurgeShouldSkipRead(NULL, 5, true));
    CHECK(!PortStreamPurgeShouldPrune(NULL, 5, false));

    PortStreamPurgeMarkDeferred(&state, -1);
    PortStreamPurgeMarkDeferred(&state, -1000);
    PortStreamPurgeMarkDeferred(&state, PORT_STREAM_PURGE_MAX_MODELS);
    PortStreamPurgeMarkDeferred(&state, PORT_STREAM_PURGE_MAX_MODELS + 500);
    CHECK(!PortStreamPurgeIsDeferred(&state, -1));
    CHECK(!PortStreamPurgeIsDeferred(&state, PORT_STREAM_PURGE_MAX_MODELS));
    CHECK(!PortStreamPurgeShouldSkipRead(&state, -1, true));
    CHECK(!PortStreamPurgeShouldPrune(&state, PORT_STREAM_PURGE_MAX_MODELS, false));
    CHECK(PortStreamPurgeDeferredCount(&state) == 0u);

    // Check boundary bits across byte and word edges plus idempotent count tracking.
    const int boundaryIndices[] = {0, 1, 7, 8, 31, 32, 19999, 20000, 26315, PORT_STREAM_PURGE_MAX_MODELS - 1};
    const int numBoundary = (int)(sizeof(boundaryIndices) / sizeof(boundaryIndices[0]));
    for (int i = 0; i < numBoundary; i++) {
        int idx = boundaryIndices[i];
        PortStreamPurgeMarkDeferred(&state, idx);
        PortStreamPurgeMarkDeferred(&state, idx);
        CHECK(PortStreamPurgeIsDeferred(&state, idx));
    }
    CHECK(PortStreamPurgeDeferredCount(&state) == (unsigned int)numBoundary);
    CHECK(!PortStreamPurgeIsDeferred(&state, 2));
    CHECK(!PortStreamPurgeIsDeferred(&state, 6));
    CHECK(!PortStreamPurgeIsDeferred(&state, 9));

    // Clearing an unmarked index never corrupts neighbors or underflows the count.
    PortStreamPurgeClear(&state, 2);
    CHECK(PortStreamPurgeDeferredCount(&state) == (unsigned int)numBoundary);
    PortStreamPurgeClear(&state, 7);
    PortStreamPurgeClear(&state, 7);
    CHECK(!PortStreamPurgeIsDeferred(&state, 7));
    CHECK(PortStreamPurgeIsDeferred(&state, 8));
    CHECK(PortStreamPurgeDeferredCount(&state) == (unsigned int)(numBoundary - 1));

    // Resetting clears all marked bits and returns to an all-zero state.
    PortStreamPurgeState zero;
    memset(&zero, 0, sizeof(zero));
    PortStreamPurgeReset(&state);
    CHECK(PortStreamPurgeDeferredCount(&state) == 0u);
    CHECK(memcmp(&state, &zero, sizeof(state)) == 0);
}

static void CheckDeferSkipAndReRequestTransitions()
{
    PortStreamPurgeState state;
    PortStreamPurgeReset(&state);

    // Normal non-deferred request never skips reading and is never pruned automatically.
    const int modelId = 1234;
    CHECK(!PortStreamPurgeIsDeferred(&state, modelId));
    CHECK(!PortStreamPurgeShouldSkipRead(&state, modelId, true));
    CHECK(!PortStreamPurgeShouldSkipRead(&state, modelId, false));
    CHECK(!PortStreamPurgeShouldPrune(&state, modelId, true));
    CHECK(!PortStreamPurgeShouldPrune(&state, modelId, false));

    // Deferring while dependency loads blocks reads while protecting the dependency.
    CHECK(PortStreamPurgeShouldDefer(true));
    PortStreamPurgeMarkDeferred(&state, modelId);
    CHECK(PortStreamPurgeIsDeferred(&state, modelId));
    CHECK(PortStreamPurgeShouldSkipRead(&state, modelId, true));
    CHECK(!PortStreamPurgeShouldPrune(&state, modelId, true));

    // Re-requesting while dependency loads clears deferral so reading can proceed later.
    PortStreamPurgeClear(&state, modelId);
    CHECK(!PortStreamPurgeIsDeferred(&state, modelId));
    CHECK(!PortStreamPurgeShouldSkipRead(&state, modelId, true));
    CHECK(!PortStreamPurgeShouldSkipRead(&state, modelId, false));
    CHECK(!PortStreamPurgeShouldPrune(&state, modelId, false));

    // Un-re-requested deferred entry never reads and prunes once dependency finishes.
    PortStreamPurgeMarkDeferred(&state, modelId);
    CHECK(PortStreamPurgeShouldSkipRead(&state, modelId, false));
    CHECK(PortStreamPurgeShouldPrune(&state, modelId, false));
    PortStreamPurgeClear(&state, modelId);
    CHECK(!PortStreamPurgeIsDeferred(&state, modelId));
    CHECK(PortStreamPurgeDeferredCount(&state) == 0u);
}

namespace {

enum SimStatus {
    SIM_NOTLOADED = 0,
    SIM_LOADED,
    SIM_LOADREQUESTED,
    SIM_LOADING,
    SIM_LOADING_LARGEFILE
};

enum SimKind {
    SIM_MODEL = 0,
    SIM_TXD = 1,
    SIM_IFP = 2
};

struct SimSlot {
    SimKind kind;
    SimStatus status;
    bool inRequestList;
    bool keepFlag;
    int txdSlot;
    int parentTxdSlot;
    int animSlot;
    int readsLaunched;
    int unusedDrops;
    int loadsCompleted;
};

struct SimStreaming {
    enum {
        MAX_SLOTS = 16,
        TXD_BASE = 8,
        IFP_BASE = 14
    };
    SimSlot slots[MAX_SLOTS];
    PortStreamPurgeState purge;

    void Init()
    {
        memset(slots, 0, sizeof(slots));
        for (int i = 0; i < MAX_SLOTS; i++) {
            slots[i].txdSlot = -1;
            slots[i].parentTxdSlot = -1;
            slots[i].animSlot = -1;
            if (i >= IFP_BASE)
                slots[i].kind = SIM_IFP;
            else if (i >= TXD_BASE)
                slots[i].kind = SIM_TXD;
            else
                slots[i].kind = SIM_MODEL;
        }
        PortStreamPurgeReset(&purge);
    }

    bool IsStatusLoading(SimStatus s) const
    {
        return s == SIM_LOADING || s == SIM_LOADING_LARGEFILE;
    }

    bool IsTxdChainLoading(int txdSlot) const
    {
        int cur = txdSlot;
        for (int depth = 0; depth < 8 && cur >= TXD_BASE && cur < IFP_BASE; depth++) {
            if (IsStatusLoading(slots[cur].status))
                return true;
            cur = slots[cur].parentTxdSlot;
        }
        return false;
    }

    bool HasLoadingDependency(int index) const
    {
        if (slots[index].kind == SIM_MODEL) {
            if (IsTxdChainLoading(slots[index].txdSlot))
                return true;
            int anim = slots[index].animSlot;
            if (anim >= IFP_BASE && anim < MAX_SLOTS && IsStatusLoading(slots[anim].status))
                return true;
            return false;
        }
        if (slots[index].kind == SIM_TXD)
            return IsTxdChainLoading(slots[index].parentTxdSlot);
        return false;
    }

    void ClearDeferredWithDeps(int index)
    {
        PortStreamPurgeClear(&purge, index);
        if (slots[index].kind == SIM_MODEL) {
            int cur = slots[index].txdSlot;
            for (int depth = 0; depth < 8 && cur >= TXD_BASE && cur < IFP_BASE; depth++) {
                PortStreamPurgeClear(&purge, cur);
                cur = slots[cur].parentTxdSlot;
            }
            if (slots[index].animSlot >= IFP_BASE && slots[index].animSlot < MAX_SLOTS)
                PortStreamPurgeClear(&purge, slots[index].animSlot);
        } else if (slots[index].kind == SIM_TXD) {
            int cur = slots[index].parentTxdSlot;
            for (int depth = 0; depth < 8 && cur >= TXD_BASE && cur < IFP_BASE; depth++) {
                PortStreamPurgeClear(&purge, cur);
                cur = slots[cur].parentTxdSlot;
            }
        }
    }

    void Request(int index, bool keepFlag)
    {
        if (PortStreamPurgeDeferredCount(&purge) > 0u)
            ClearDeferredWithDeps(index);
        if (keepFlag)
            slots[index].keepFlag = true;
        if (slots[index].status == SIM_NOTLOADED) {
            if (slots[index].kind == SIM_MODEL) {
                if (slots[index].txdSlot != -1)
                    Request(slots[index].txdSlot, keepFlag);
                if (slots[index].animSlot != -1)
                    Request(slots[index].animSlot, true);
            } else if (slots[index].kind == SIM_TXD && slots[index].parentTxdSlot != -1) {
                Request(slots[index].parentTxdSlot, keepFlag);
            }
            slots[index].inRequestList = true;
            slots[index].status = SIM_LOADREQUESTED;
        }
    }

    void Remove(int index)
    {
        PortStreamPurgeClear(&purge, index);
        slots[index].inRequestList = false;
        slots[index].keepFlag = false;
        slots[index].status = SIM_NOTLOADED;
    }

    bool IsTxdUsedByRequested(int txdSlot) const
    {
        for (int i = 0; i < MAX_SLOTS; i++) {
            if (!slots[i].inRequestList)
                continue;
            if (slots[i].kind == SIM_MODEL && slots[i].txdSlot == txdSlot)
                return true;
            if (slots[i].kind == SIM_TXD && slots[i].parentTxdSlot == txdSlot)
                return true;
        }
        return false;
    }

    void PurgeRequestList()
    {
        for (int i = 0; i < MAX_SLOTS; i++) {
            if (!slots[i].inRequestList || slots[i].keepFlag)
                continue;
            if (PortStreamPurgeShouldDefer(HasLoadingDependency(i)))
                PortStreamPurgeMarkDeferred(&purge, i);
            else
                Remove(i);
        }
    }

    void PruneDeferred()
    {
        if (PortStreamPurgeDeferredCount(&purge) == 0u)
            return;
        for (int i = 0; i < MAX_SLOTS; i++) {
            if (slots[i].inRequestList && PortStreamPurgeShouldPrune(&purge, i, HasLoadingDependency(i)))
                Remove(i);
        }
    }

    int GetNextFileToRead()
    {
        for (int i = 0; i < MAX_SLOTS; i++) {
            if (!slots[i].inRequestList)
                continue;
            if (PortStreamPurgeIsDeferred(&purge, i)) {
                bool hasDep = HasLoadingDependency(i);
                bool skipRead = PortStreamPurgeShouldSkipRead(&purge, i, hasDep);
                if (PortStreamPurgeShouldPrune(&purge, i, hasDep))
                    Remove(i);
                if (skipRead)
                    continue;
            }
            if (slots[i].kind == SIM_MODEL) {
                int txd = slots[i].txdSlot;
                if (txd != -1 && slots[txd].status != SIM_LOADED && slots[txd].status != SIM_LOADING)
                    continue;
                int anim = slots[i].animSlot;
                if (anim != -1 && slots[anim].status != SIM_LOADED && slots[anim].status != SIM_LOADING)
                    continue;
            } else if (slots[i].kind == SIM_TXD) {
                int parent = slots[i].parentTxdSlot;
                if (parent != -1 && slots[parent].status != SIM_LOADED && slots[parent].status != SIM_LOADING)
                    continue;
            }
            return i;
        }
        return -1;
    }

    int LaunchRead()
    {
        int next = GetNextFileToRead();
        if (next == -1)
            return -1;
        slots[next].inRequestList = false;
        slots[next].status = SIM_LOADING;
        slots[next].readsLaunched++;
        return next;
    }

    void Convert(int index, bool enterLargeFile)
    {
        if (slots[index].kind == SIM_TXD && !slots[index].keepFlag && !IsTxdUsedByRequested(index)) {
            slots[index].unusedDrops++;
            Remove(index);
            return;
        }
        if (enterLargeFile) {
            slots[index].status = SIM_LOADING_LARGEFILE;
        } else {
            slots[index].status = SIM_LOADED;
            slots[index].loadsCompleted++;
        }
        PruneDeferred();
    }

    void FinishLargeFile(int index)
    {
        slots[index].status = SIM_LOADED;
        slots[index].loadsCompleted++;
        PruneDeferred();
    }
};

} // namespace

static void CheckMultiFrameStreamingSimulation()
{
    SimStreaming sim;

    // Scenario 1: Un-re-requested model keeps loading TXD alive then prunes without speculative read.
    sim.Init();
    const int modelA = 0;
    const int txdA = SimStreaming::TXD_BASE;
    sim.slots[modelA].txdSlot = txdA;
    sim.Request(modelA, false);
    CHECK(sim.LaunchRead() == txdA);
    CHECK(sim.GetNextFileToRead() == modelA);
    sim.PurgeRequestList();
    CHECK(sim.slots[modelA].inRequestList);
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, modelA));
    CHECK(sim.GetNextFileToRead() == -1);
    sim.Convert(txdA, false);
    CHECK(sim.slots[txdA].unusedDrops == 0);
    CHECK(sim.slots[txdA].loadsCompleted == 1);
    CHECK(!sim.slots[modelA].inRequestList);
    CHECK(sim.slots[modelA].readsLaunched == 0);
    CHECK(PortStreamPurgeDeferredCount(&sim.purge) == 0u);

    // Scenario 2: Re-requested model during large-file TXD load reads after TXD completes.
    sim.Init();
    sim.slots[modelA].txdSlot = txdA;
    sim.Request(modelA, false);
    CHECK(sim.LaunchRead() == txdA);
    sim.PurgeRequestList();
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, modelA));
    sim.Convert(txdA, true);
    CHECK(sim.slots[txdA].status == SIM_LOADING_LARGEFILE);
    CHECK(sim.slots[txdA].unusedDrops == 0);
    CHECK(sim.slots[modelA].inRequestList);
    CHECK(sim.GetNextFileToRead() == -1);
    sim.Request(modelA, false);
    CHECK(!PortStreamPurgeIsDeferred(&sim.purge, modelA));
    CHECK(sim.GetNextFileToRead() == -1);
    sim.FinishLargeFile(txdA);
    CHECK(sim.slots[modelA].inRequestList);
    CHECK(sim.LaunchRead() == modelA);
    CHECK(sim.slots[modelA].readsLaunched == 1);

    // Scenario 3: Child TXD and model stay deferred until parent TXD finishes then prune cleanly.
    sim.Init();
    const int parentTxd = SimStreaming::TXD_BASE + 1;
    const int childTxd = SimStreaming::TXD_BASE + 2;
    sim.slots[childTxd].parentTxdSlot = parentTxd;
    sim.slots[modelA].txdSlot = childTxd;
    sim.Request(modelA, false);
    CHECK(sim.LaunchRead() == parentTxd);
    sim.PurgeRequestList();
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, childTxd));
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, modelA));
    CHECK(sim.GetNextFileToRead() == -1);
    sim.Convert(parentTxd, false);
    CHECK(sim.slots[parentTxd].unusedDrops == 0);
    CHECK(sim.slots[parentTxd].loadsCompleted == 1);
    CHECK(!sim.slots[childTxd].inRequestList);
    CHECK(!sim.slots[modelA].inRequestList);
    CHECK(sim.slots[childTxd].readsLaunched == 0);
    CHECK(sim.slots[modelA].readsLaunched == 0);

    // Scenario 4: Re-requesting model while parent TXD loads un-defers both model and child TXD.
    sim.Init();
    sim.slots[childTxd].parentTxdSlot = parentTxd;
    sim.slots[modelA].txdSlot = childTxd;
    sim.Request(modelA, false);
    CHECK(sim.LaunchRead() == parentTxd);
    sim.PurgeRequestList();
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, childTxd));
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, modelA));
    sim.Request(modelA, false);
    CHECK(!PortStreamPurgeIsDeferred(&sim.purge, childTxd));
    CHECK(!PortStreamPurgeIsDeferred(&sim.purge, modelA));
    sim.Convert(parentTxd, false);
    CHECK(sim.slots[childTxd].inRequestList);
    CHECK(sim.slots[modelA].inRequestList);
    CHECK(sim.LaunchRead() == childTxd);

    // Scenario 5: Model with loading anim block stays deferred until IFP finishes then prunes cleanly.
    sim.Init();
    const int animA = SimStreaming::IFP_BASE;
    sim.slots[modelA].txdSlot = txdA;
    sim.slots[modelA].animSlot = animA;
    sim.slots[txdA].status = SIM_LOADED;
    sim.Request(modelA, false);
    CHECK(sim.LaunchRead() == animA);
    sim.PurgeRequestList();
    CHECK(PortStreamPurgeIsDeferred(&sim.purge, modelA));
    CHECK(sim.GetNextFileToRead() == -1);
    sim.Convert(animA, false);
    CHECK(!sim.slots[modelA].inRequestList);
    CHECK(sim.slots[modelA].readsLaunched == 0);

    // Scenario 6: Model with no active loading dependency purges immediately on purge pass.
    sim.Init();
    sim.slots[modelA].txdSlot = txdA;
    sim.Request(modelA, false);
    sim.PurgeRequestList();
    CHECK(!sim.slots[modelA].inRequestList);
    CHECK(!sim.slots[txdA].inRequestList);
    CHECK(PortStreamPurgeDeferredCount(&sim.purge) == 0u);
}

int main()
{
    CheckDeferPredicateAndStorage();
    CheckBitsetBoundsAndReset();
    CheckDeferSkipAndReRequestTransitions();
    CheckMultiFrameStreamingSimulation();
    if (failures)
        return 1;
    printf("stream purge 3ds ok\n");
    return 0;
}
