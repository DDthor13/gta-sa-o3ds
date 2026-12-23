#include "frame_split_3ds.h"

#include "counters_3ds.h"
#include "diagnostics_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#ifdef GTASA_3DS_UPDATE_STAGES

unsigned portFrameSplitSeen[2];

namespace {

const char *const KIND_NAMES[PORT_FRAME_KINDS] = {"vehDrawn", "vehUndrawn", "ped",    "obj",
                                                  "camera",   "light",      "atomic", "bare"};

// RenderWare's object types a root may hold
const int TYPE_ATOMIC = 1;
const int TYPE_LIGHT = 3;
const int TYPE_CAMERA = 4;

// One hierarchy's syncs in the frame
struct Record {
    const void *root;
    unsigned ticks;
    unsigned short matrices;
    unsigned short holders;
    unsigned char roots;
    signed char type;
    unsigned char owner;
    bool drawn;
};

const int MAX_RECORDS = 192;
const unsigned HASH_SIZE = 512;

PortFrameSplitTotals sample;
Record records[MAX_RECORDS];
int recordCount;
// Record index plus one, by the root's address; 0 is free
unsigned char hashed[HASH_SIZE];
unsigned splitRandom = 0x6C078965u;
bool active;
bool frameTimed;
bool insideSync;
int syncPlace;
unsigned long long since;
unsigned startSeen[2];
unsigned long long earlySince;
unsigned earlySeen;
// Ticks one timed and one untimed hierarchy add, worked out once
unsigned long long markCost;
unsigned long long countCost;

unsigned long long Less(unsigned long long ticks, unsigned long long cost)
{
    return ticks > cost ? ticks - cost : 0;
}

// Slot of the root, or the free slot where it belongs
unsigned Slot(const void *root)
{
    unsigned slot = ((unsigned)(size_t)root >> 4) * 2654435761u >> 23;
    while (hashed[slot] && records[hashed[slot] - 1].root != root)
        slot = (slot + 1) % HASH_SIZE;
    return slot;
}

Record *Find(const void *root)
{
    unsigned char index = hashed[Slot(root)];
    return index ? &records[index - 1] : NULL;
}

void Note(const void *root, int type, unsigned long long ticks)
{
    unsigned slot = Slot(root);
    if (!hashed[slot]) {
        if (recordCount == MAX_RECORDS) {
            sample.lost++;
            return;
        }
        Record &added = records[recordCount++];
        memset(&added, 0, sizeof(added));
        added.root = root;
        added.type = (signed char)type;
        hashed[slot] = (unsigned char)recordCount;
    }
    Record &record = records[hashed[slot] - 1];
    record.ticks += (unsigned)ticks;
    record.matrices += (unsigned short)(portFrameSplitSeen[0] - startSeen[0]);
    record.holders += (unsigned short)(portFrameSplitSeen[1] - startSeen[1]);
    record.roots++;
}

void Clear()
{
    memset(&sample, 0, sizeof(sample));
    memset(hashed, 0, sizeof(hashed));
    recordCount = 0;
}

// Time of empty hierarchies on the live path, timed and not
unsigned long long Measure(bool timed)
{
    const int roots = 64;
    frameTimed = timed;
    unsigned long long start = PortCountersNow();
    PortFrameSplitSyncBegin();
    for (int i = 0; i < roots; i++)
        PortFrameSplitRoot(&records[i], -1);
    PortFrameSplitSyncEnd();
    unsigned long long cost = (PortCountersNow() - start) / roots;
    Clear();
    return cost;
}

PortFrameKind Kind(const Record &record)
{
    switch (record.owner) {
    case PORT_FRAME_OWNER_VEHICLE:
        return record.drawn ? PORT_FRAME_KIND_VEHICLE_DRAWN : PORT_FRAME_KIND_VEHICLE_UNDRAWN;
    case PORT_FRAME_OWNER_PED:
        return PORT_FRAME_KIND_PED;
    case PORT_FRAME_OWNER_OBJECT:
        return PORT_FRAME_KIND_OBJECT;
    }
    switch (record.type) {
    case TYPE_CAMERA:
        return PORT_FRAME_KIND_CAMERA;
    case TYPE_LIGHT:
        return PORT_FRAME_KIND_LIGHT;
    case TYPE_ATOMIC:
        return PORT_FRAME_KIND_ATOMIC;
    }
    return PORT_FRAME_KIND_BARE;
}

unsigned long Us(unsigned long long ticks, unsigned frames)
{
    return frames ? (unsigned long)(ticks * 1000000ULL / SYSCLOCK_ARM11 / frames) : 0;
}

int Append(char *text, size_t size, int used, const char *name, const unsigned *counts, int number, unsigned frames)
{
    for (int i = 0; i < number && used > 0 && (size_t)used < size; i++) {
        unsigned long tenths = frames ? (unsigned long)((unsigned long long)counts[i] * 10 / frames) : 0;
        used += snprintf(text + used, size - used, "%s%lu.%lu", i ? "/" : name, tenths / 10, tenths % 10);
    }
    return used;
}

}  // namespace

void PortFrameSplitFrameStart()
{
    active = true;
    insideSync = false;
    syncPlace = 1;
    if (!markCost) {
        markCost = Measure(true);
        countCost = Measure(false);
    }
    Clear();
    // xorshift32, so that work done every few frames is met evenly
    splitRandom ^= splitRandom << 13;
    splitRandom ^= splitRandom >> 17;
    splitRandom ^= splitRandom << 5;
    frameTimed = splitRandom % PORT_FRAME_SPLIT_EVERY == 0;
    sample.frames = 1;
    sample.timedFrames = frameTimed;
}

void PortFrameSplitFrameEnd(PortFrameSplitTotals *into)
{
    unsigned hierarchies = 0;
    for (int i = 0; i < recordCount; i++) {
        const Record &record = records[i];
        int kind = Kind(record);
        sample.kindTicks[kind] += record.ticks;
        sample.roots[kind] += record.roots;
        sample.matrices[kind] += record.matrices;
        sample.holders[kind] += record.holders;
        hierarchies += record.roots;
    }
    sample.ownTicks += hierarchies * (frameTimed ? markCost : countCost);
    active = false;
    *into = sample;
}

void PortFrameSplitAdd(PortFrameSplitTotals *into, const PortFrameSplitTotals *from)
{
    into->frames += from->frames;
    into->timedFrames += from->timedFrames;
    into->ownTicks += from->ownTicks;
    into->syncTicks[0] += from->syncTicks[0];
    into->syncTicks[1] += from->syncTicks[1];
    into->earlyTicks += from->earlyTicks;
    for (int i = 0; i < PORT_FRAME_KINDS; i++) {
        into->kindTicks[i] += from->kindTicks[i];
        into->roots[i] += from->roots[i];
        into->matrices[i] += from->matrices[i];
        into->holders[i] += from->holders[i];
    }
    into->early += from->early;
    into->earlyMatrices += from->earlyMatrices;
    into->pedRoots += from->pedRoots;
    into->lost += from->lost;
}

void PortFrameSplitMain(bool inside)
{
    syncPlace = inside ? 0 : 1;
}

void PortFrameSplitSyncBegin()
{
    insideSync = true;
    startSeen[0] = portFrameSplitSeen[0];
    startSeen[1] = portFrameSplitSeen[1];
    if (active && frameTimed)
        since = PortCountersNow();
}

void PortFrameSplitRoot(const void *root, int type)
{
    if (!active)
        return;
    unsigned long long ticks = 0;
    if (frameTimed) {
        unsigned long long now = PortCountersNow();
        ticks = Less(now - since, markCost);
        sample.syncTicks[syncPlace] += ticks;
        since = now;
    }
    Note(root, type, ticks);
    startSeen[0] = portFrameSplitSeen[0];
    startSeen[1] = portFrameSplitSeen[1];
}

void PortFrameSplitSyncEnd()
{
    insideSync = false;
}

void PortFrameSplitEarlyBegin()
{
    if (!active || insideSync)
        return;
    earlySeen = portFrameSplitSeen[0];
    if (frameTimed)
        earlySince = PortCountersNow();
}

void PortFrameSplitEarlyEnd()
{
    if (!active || insideSync)
        return;
    if (frameTimed)
        sample.earlyTicks += Less(PortCountersNow() - earlySince, markCost);
    sample.early++;
    sample.earlyMatrices += portFrameSplitSeen[0] - earlySeen;
}

void PortFrameSplitPedRoots(unsigned roots)
{
    sample.pedRoots += roots;
}

void PortFrameSplitDrawn(const void *root)
{
    Record *record = Find(root);
    if (record)
        record->drawn = true;
}

void PortFrameSplitOwner(const void *root, PortFrameOwner owner)
{
    Record *record = Find(root);
    if (record)
        record->owner = (unsigned char)owner;
}

void PortFrameSplitResolve()
{
    if (!active || !recordCount)
        return;
    unsigned long long start = PortCountersNow();
    PortFrameSplitWalkPools();
    sample.ownTicks += PortCountersNow() - start;
}

// One line; times are microseconds over the timed frames, counts per frame:
// - main: syncs at the main camera's begin
// - else: all other syncs, as at the player's shadow camera on foot
// - early: queries that recomputed a hierarchy before its sync, as
//   time/hierarchies/matrices, in no kind and outside main and else
// - pedRoots: pedestrians synced on their own path, in no kind
// - kinds as time/hierarchies/matrices recomputed/of frames with an object
void PortFrameSplitWrite(const PortFrameSplitTotals *totals, const char *label)
{
    const PortFrameSplitTotals &t = *totals;
    if (!t.frames)
        return;
    char detail[560];
    size_t size = sizeof(detail);
    int used = label ? snprintf(detail, size, "label=%s ", label) : 0;
    used += snprintf(detail + used, size - used, "n=%u timed=%u main=%lu else=%lu early=%lu", t.frames, t.timedFrames,
                     Us(t.syncTicks[0], t.timedFrames), Us(t.syncTicks[1], t.timedFrames),
                     Us(t.earlyTicks, t.timedFrames));
    const unsigned early[] = {t.early, t.earlyMatrices};
    used = Append(detail, size, used, "/", early, 2, t.frames);
    used = Append(detail, size, used, " pedRoots=", &t.pedRoots, 1, t.frames);
    for (int i = 0; i < PORT_FRAME_KINDS && used > 0 && (size_t)used < size; i++) {
        const unsigned counts[] = {t.roots[i], t.matrices[i], t.holders[i]};
        used += snprintf(detail + used, size - used, " %s=%lu", KIND_NAMES[i], Us(t.kindTicks[i], t.timedFrames));
        used = Append(detail, size, used, "/", counts, 3, t.frames);
    }
    if (used > 0 && (size_t)used < size)
        snprintf(detail + used, size - used, " lost=%u mark=%luns ovh=%lu", t.lost,
                 (unsigned long)(markCost * 1000000000ULL / SYSCLOCK_ARM11), Us(t.ownTicks, t.frames));
    PortDiagReport(label ? "counters frames snap" : "counters frames", detail);
#ifdef GTASA_3DS_PED_ROOT_CHECK
    PortPedRootCheckWrite(label);
#endif
}

#ifdef GTASA_3DS_PED_ROOT_CHECK
PortPedRootCheck portPedRootCheck;

void PortPedRootCheckWrite(const char *label)
{
    const PortPedRootCheck &c = portPedRootCheck;
    char detail[240];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + used, sizeof(detail) - used,
             "peds=%u inVehicle=%u left=%u matrices=%u different=%u objects=%u stale=%u staleReads=%u staleParents=%u "
             "skipped=%u",
             c.peds, c.inVehicle, c.left, c.matrices, c.different, c.objects, c.stale, c.staleReads, c.staleParents,
             c.skipped);
    PortDiagReport(label ? "counters ped roots check snap" : "counters ped roots check", detail);
}

void PortPedRootCheckLayout(const char *detail)
{
    PortDiagReport("counters ped roots layout", detail);
}

void PortPedRootCheckDifferent(int model, const char *frame, const float *got, const float *full)
{
    static int logged;
    portPedRootCheck.different++;
    if (logged >= 8)
        return;
    logged++;
    char detail[400];
    int used = snprintf(detail, sizeof(detail), "n=%d model=%d frame=%s", logged, model, frame);
    for (int i = 0; i < 12 && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %.9g/%.9g", (double)got[i], (double)full[i]);
    PortDiagReport("counters ped roots mismatch", detail);
}
#endif

#endif
