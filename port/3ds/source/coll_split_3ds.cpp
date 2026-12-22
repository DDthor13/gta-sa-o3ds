#include "coll_split_3ds.h"

#ifdef GTASA_3DS_COLL_SELECT_CHECK
#include "coll_select_3ds.h"
#endif
#include "counters_3ds.h"
#include "diagnostics_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#ifdef GTASA_3DS_UPDATE_STAGES

bool portCollSplitActive;
bool portCollSplitTimed;
unsigned portCollSplitNodes[2];

namespace {

const char *const PASS_NAMES[PORT_COLL_PASSES] = {"first", "repeat", "stuck", "shift"};
const char *const PART_NAMES[PORT_COLL_PART_COUNT] = {"loop",   "move",  "walk",     "narrow",
                                                      "select", "prims", "response", "relink"};
const char *const MOVER_NAMES[PORT_COLL_MOVERS] = {"ped", "veh", "obj"};
const char *const PAIR_NAMES[PORT_COLL_PAIR_KINDS] = {"vehVeh", "vehMap", "vehPed", "pedPed", "pedMap",
                                                      "vehObj", "pedObj", "objMap", "objObj"};

PortCollSplitTotals sample;
unsigned splitRandom = 0x2545F491u;
bool frameTimed;
int pass = PORT_COLL_PASSES;
int part;
int mover;
int pair;
// Part a pair's narrow phase interrupts
int pairPart;
unsigned long long since;
unsigned long long passSince;
unsigned long long moverSince;
// Ends of timed stretches so far, and their number at each start
unsigned marks;
unsigned passMarks;
unsigned moverMarks;
unsigned startNodes[2];
// Ticks one mark adds, worked out in the first timed frame
unsigned long long markCost;
bool calibrated;

unsigned long long Less(unsigned long long ticks, unsigned long long cost)
{
    return ticks > cost ? ticks - cost : 0;
}

void Mark(int next)
{
    unsigned long long now = PortCountersNow();
    unsigned long long ticks = Less(now - since, markCost);
    marks++;
    sample.partTicks[part] += ticks;
    if (pair >= 0) {
        if (part == PORT_COLL_PART_NARROW || part == PORT_COLL_PART_SELECT || part == PORT_COLL_PART_PRIMS)
            sample.pairTicks[pair] += ticks;
        else if (part == PORT_COLL_PART_RESPONSE)
            sample.pairResponseTicks[pair] += ticks;
    }
    since = now;
    part = next;
}

// Time of scopes with nothing in them, on the live path
void Calibrate()
{
    const int scopes = 32;
    PortCollSplitTotals kept = sample;
    unsigned long long start = PortCountersNow();
    since = start;
    part = PORT_COLL_PART_LOOP;
    portCollSplitTimed = true;
    for (int i = 0; i < scopes; i++)
        PortCollSplitScope scope(PORT_COLL_PART_WALK);
    markCost = (PortCountersNow() - start) / (scopes * 2 + 1);
    portCollSplitTimed = false;
    sample = kept;
    marks = 0;
    calibrated = true;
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

void PortCollSplitFrameStart()
{
    memset(&sample, 0, sizeof(sample));
    // xorshift32, so that work done every few frames is met evenly
    splitRandom ^= splitRandom << 13;
    splitRandom ^= splitRandom >> 17;
    splitRandom ^= splitRandom << 5;
    frameTimed = splitRandom % PORT_COLL_SPLIT_EVERY == 0;
    portCollSplitActive = false;
    portCollSplitTimed = false;
    pass = PORT_COLL_PASSES;
    pair = -1;
    marks = 0;
}

void PortCollSplitFrameEnd(PortCollSplitTotals *into)
{
    PortCollSplitPass(PORT_COLL_PASSES);
    *into = sample;
}

void PortCollSplitAdd(PortCollSplitTotals *into, const PortCollSplitTotals *from)
{
    into->frames += from->frames;
    into->timedFrames += from->timedFrames;
    into->ownTicks += from->ownTicks;
    for (int i = 0; i < PORT_COLL_PASSES; i++)
        into->passTicks[i] += from->passTicks[i];
    for (int i = 0; i < PORT_COLL_PART_COUNT; i++)
        into->partTicks[i] += from->partTicks[i];
    for (int i = 0; i < PORT_COLL_MOVERS; i++) {
        into->moverTicks[i] += from->moverTicks[i];
        into->movers[i] += from->movers[i];
        into->walks[i] += from->walks[i];
    }
    into->simpleWalks += from->simpleWalks;
    into->nodes[0] += from->nodes[0];
    into->nodes[1] += from->nodes[1];
    into->responses += from->responses;
    into->relinks += from->relinks;
    for (int i = 0; i < PORT_COLL_PAIR_KINDS; i++) {
        into->pairTicks[i] += from->pairTicks[i];
        into->pairResponseTicks[i] += from->pairResponseTicks[i];
        into->pairs[i] += from->pairs[i];
        into->pairsAgain[i] += from->pairsAgain[i];
        into->pairsNear[i] += from->pairsNear[i];
        into->pairsHit[i] += from->pairsHit[i];
        into->triangles[i] += from->triangles[i];
        into->scanned[i] += from->scanned[i];
    }
}

void PortCollSplitPass(int next)
{
    if (pass == PORT_COLL_PASSES) {
        if (next == PORT_COLL_PASSES)
            return;
        if (frameTimed && !calibrated)
            Calibrate();
        sample.frames = 1;
        sample.timedFrames = frameTimed;
        startNodes[0] = portCollSplitNodes[0];
        startNodes[1] = portCollSplitNodes[1];
        pair = -1;
        portCollSplitActive = true;
        portCollSplitTimed = frameTimed;
        if (frameTimed) {
            part = PORT_COLL_PART_LOOP;
            since = PortCountersNow();
        }
    } else if (portCollSplitTimed) {
        Mark(PORT_COLL_PART_LOOP);
        sample.passTicks[pass] += Less(since - passSince, (marks - passMarks) * markCost);
    }
    passSince = since;
    passMarks = marks;
    pass = next;
    if (next != PORT_COLL_PASSES)
        return;
    sample.nodes[0] = portCollSplitNodes[0] - startNodes[0];
    sample.nodes[1] = portCollSplitNodes[1] - startNodes[1];
    sample.ownTicks = marks * markCost;
    portCollSplitActive = false;
    portCollSplitTimed = false;
}

int PortCollSplitEnter(int next)
{
    // Friction inside an impulse stays with it
    if (!portCollSplitTimed || part == next)
        return -1;
    int previous = part;
    Mark(next);
    return previous;
}

void PortCollSplitLeave(int previous)
{
    if (previous >= 0 && portCollSplitTimed)
        Mark(previous);
}

void PortCollSplitMoverBegin(int type)
{
    mover = type;
    pair = -1;
    sample.movers[type]++;
    if (!portCollSplitTimed)
        return;
    Mark(PORT_COLL_PART_MOVE);
    moverSince = since;
    moverMarks = marks;
}

void PortCollSplitMoverEnd()
{
    if (portCollSplitTimed) {
        Mark(PORT_COLL_PART_LOOP);
        sample.moverTicks[mover] += Less(since - moverSince, (marks - moverMarks) * markCost);
    }
    pair = -1;
}

void PortCollSplitWalk(bool simple)
{
    sample.walks[mover]++;
    if (simple)
        sample.simpleWalks++;
}

void PortCollSplitPairBegin(int kind)
{
    pairPart = part;
    if (portCollSplitTimed)
        Mark(PORT_COLL_PART_NARROW);
    pair = kind;
    sample.pairs[kind]++;
    if (pass != PORT_COLL_PASS_FIRST)
        sample.pairsAgain[kind]++;
}

void PortCollSplitPairNear()
{
    if (pair >= 0)
        sample.pairsNear[pair]++;
}

void PortCollSplitPairScan(int count)
{
    if (pair >= 0)
        sample.scanned[pair] += count;
}

void PortCollSplitPairTriangles(int count)
{
    if (pair >= 0)
        sample.triangles[pair] += count;
}

void PortCollSplitPairEnd(int hits)
{
    if (portCollSplitTimed)
        Mark(pairPart);
    if (hits > 0)
        sample.pairsHit[pair]++;
}

void PortCollSplitCountResponse()
{
    sample.responses++;
}

void PortCollSplitCountRelink()
{
    sample.relinks++;
}

// Two lines per frame of collision, times in microseconds over the timed frames:
// - passes, then parts, then movers as time/movers/walks
// - pairs as narrow time/response time/tested/again/near/touching/
//   triangles picked/triangles looked at
void PortCollSplitWrite(const PortCollSplitTotals *totals, unsigned long long stageTicks, const char *label)
{
    const PortCollSplitTotals &t = *totals;
    if (!t.frames)
        return;
    char detail[720];
    size_t size = sizeof(detail);
    int used = label ? snprintf(detail, size, "label=%s ", label) : 0;
    used += snprintf(detail + used, size - used, "n=%u timed=%u stage=%lu", t.frames, t.timedFrames,
                     Us(stageTicks, t.frames));
    for (int i = 0; i < PORT_COLL_PASSES; i++)
        used += snprintf(detail + used, size - used, " %s=%lu", PASS_NAMES[i], Us(t.passTicks[i], t.timedFrames));
    for (int i = 0; i < PORT_COLL_PART_COUNT; i++)
        used += snprintf(detail + used, size - used, " %s=%lu", PART_NAMES[i], Us(t.partTicks[i], t.timedFrames));
    for (int i = 0; i < PORT_COLL_MOVERS; i++) {
        const unsigned counts[] = {t.movers[i], t.walks[i]};
        used += snprintf(detail + used, size - used, " %s=%lu", MOVER_NAMES[i], Us(t.moverTicks[i], t.timedFrames));
        used = Append(detail, size, used, "/", counts, 2, t.frames);
    }
    const unsigned rest[] = {t.simpleWalks, t.responses, t.relinks};
    used = Append(detail, size, used, " nodes=", t.nodes, 2, t.frames);
    used = Append(detail, size, used, " simpleWalks=", &rest[0], 1, t.frames);
    used = Append(detail, size, used, " responses=", &rest[1], 1, t.frames);
    used = Append(detail, size, used, " relinks=", &rest[2], 1, t.frames);
    if (used > 0 && (size_t)used < size)
        snprintf(detail + used, size - used, " mark=%luns ovh=%lu",
                 (unsigned long)(markCost * 1000000000ULL / SYSCLOCK_ARM11), Us(t.ownTicks, t.frames));
    PortDiagReport(label ? "counters passes snap" : "counters passes", detail);

    used = label ? snprintf(detail, size, "label=%s ", label) : 0;
    used += snprintf(detail + used, size - used, "n=%u timed=%u", t.frames, t.timedFrames);
    for (int i = 0; i < PORT_COLL_PAIR_KINDS && used > 0 && (size_t)used < size; i++) {
        const unsigned counts[] = {t.pairs[i], t.pairsAgain[i], t.pairsNear[i], t.pairsHit[i], t.triangles[i],
                                   t.scanned[i]};
        used += snprintf(detail + used, size - used, " %s=%lu/%lu", PAIR_NAMES[i], Us(t.pairTicks[i], t.timedFrames),
                         Us(t.pairResponseTicks[i], t.timedFrames));
        used = Append(detail, size, used, "/", counts, 6, t.frames);
    }
    PortDiagReport(label ? "counters pairs snap" : "counters pairs", detail);
}

#ifdef GTASA_3DS_COLL_SELECT_CHECK
namespace {

struct SelectCheck {
    // Selections by what the short list did
    unsigned uses[PORT_COLL_SELECT_REUSE + 1];
    // Triangles looked at by the full scan, by the same use
    unsigned long long scanned[PORT_COLL_SELECT_REUSE + 1];
    // Triangles looked at by the list
    unsigned long long looked[PORT_COLL_SELECT_REUSE + 1];
    unsigned picked;
    unsigned differ;
};

// By kind of pair; the last holds the tests outside the passes
SelectCheck selectCheck[PORT_COLL_PAIR_KINDS + 1];

void SelectCheckLine(const char *label, const char *name, const SelectCheck &c)
{
    char detail[240];
    snprintf(detail, sizeof(detail),
             "label=%s %s compared=%u reused=%u/%llu/%llu filled=%u/%llu/%llu full=%u/%llu picked=%u different=%u",
             label, name, c.uses[PORT_COLL_SELECT_REUSE] + c.uses[PORT_COLL_SELECT_FILL],
             c.uses[PORT_COLL_SELECT_REUSE], c.scanned[PORT_COLL_SELECT_REUSE], c.looked[PORT_COLL_SELECT_REUSE],
             c.uses[PORT_COLL_SELECT_FILL], c.scanned[PORT_COLL_SELECT_FILL], c.looked[PORT_COLL_SELECT_FILL],
             c.uses[PORT_COLL_SELECT_SCAN], c.scanned[PORT_COLL_SELECT_SCAN], c.picked, c.differ);
    PortDiagReport("coll select snap", detail);
}

}  // namespace

void PortCollSelectCheckCount(PortCollSelectUse use, int scanned, int looked, int picked, bool differ)
{
    SelectCheck &c = selectCheck[portCollSplitActive && pair >= 0 ? pair : PORT_COLL_PAIR_KINDS];
    c.uses[use]++;
    c.scanned[use] += scanned;
    c.looked[use] += looked;
    // Of the compared selections only
    if (use != PORT_COLL_SELECT_SCAN)
        c.picked += picked;
    c.differ += differ;
}

// One line in total and one per kind of pair, counted since the start of the run:
// - reused and filled as selections/triangles of the full scan/triangles looked at
// - full as selections and triangles without a list
void PortCollSelectCheckWrite(const char *label)
{
    SelectCheck total;
    memset(&total, 0, sizeof(total));
    for (int i = 0; i <= PORT_COLL_PAIR_KINDS; i++) {
        const SelectCheck &c = selectCheck[i];
        for (int use = 0; use <= PORT_COLL_SELECT_REUSE; use++) {
            total.uses[use] += c.uses[use];
            total.scanned[use] += c.scanned[use];
            total.looked[use] += c.looked[use];
        }
        total.picked += c.picked;
        total.differ += c.differ;
        if (c.uses[PORT_COLL_SELECT_REUSE] + c.uses[PORT_COLL_SELECT_FILL])
            SelectCheckLine(label, i < PORT_COLL_PAIR_KINDS ? PAIR_NAMES[i] : "outside", c);
    }
    SelectCheckLine(label, "all", total);
}
#endif

#endif
