#ifndef GTASA_3DS_COUNTERS_H
#define GTASA_3DS_COUNTERS_H

#include <stddef.h>
#include <stdint.h>

// Frame cost counters for the bottom screen and log
// - times are system ticks (svcGetSystemTick)
// - averaged per frame over about one second
// - main thread only, except Stream and Log
enum PortCost {
    PORT_COST_SKIN,
    PORT_COST_TEXTURE,
    PORT_COST_FLUSH,
    PORT_COST_BLANKET,
    PORT_COST_DIAGNOSTICS,
    // task-6.53: grass batch index building and draws
    PORT_COST_GRASS,
    PORT_COSTS
};

// task-6.33: world draw stages, timed on sampled nodes
// - node: one whole pipeline node call
// - lights, matrix: per node
// - lookup to submit: per draw
enum PortDrawStage {
    PORT_STAGE_NODE,
    PORT_STAGE_LIGHTS,
    PORT_STAGE_MATRIX,
    PORT_STAGE_LOOKUP,
    PORT_STAGE_STATE,
    PORT_STAGE_UNIFORMS,
    // task-6.70: car env map and specular terms
    PORT_STAGE_PASS,
    PORT_STAGE_SUBMIT,
    PORT_STAGES
};

// task-6.33: native state changes sent to citro3d
enum PortStateChange {
    PORT_CHANGE_TEXTURE,
    PORT_CHANGE_COMBINER,
    PORT_CHANGE_CULL,
    PORT_CHANGE_BLEND,
    PORT_CHANGE_ALPHA,
    PORT_CHANGE_DEPTH,
    PORT_CHANGE_STENCIL,
    PORT_CHANGE_BUFFER,
    PORT_CHANGE_PROGRAM,
    // task-6.46: citro3d state flushed, direct path entered
    PORT_CHANGE_HANDOVER,
    PORT_CHANGES
};

// Flush CPU writes the GPU will read, timed
void PortGpuFlush(const void *data, size_t bytes);
// Before C3D_FrameEnd(GX_CMDLIST_FLUSH)
// - blanket: whole linear heap, as C3D_FrameEnd(0)
// - explicit: nothing; explicit flushes cover buffers
void PortGpuFrameFlush();
void PortGpuSetExplicitFlush(bool explicitOnly);

#ifdef GTASA_3DS_COUNTERS
unsigned long long PortCountersNow();
// Adds the ticks since start to cost
void PortCountersAdd(PortCost cost, unsigned long long start);
// Main loop: top and bottom of one iteration
void PortCountersFrameStart();
void PortCountersFrameEnd();
// Frame begin: before sync, after sync, after begin
void PortCountersFrameBegin(unsigned long long start, unsigned long long synced, unsigned long long begun,
                            float gpuDrawMs);
// Frame end: before and after C3D_FrameEnd
// - latchWait: blank wait inside, counted as vsync
void PortCountersFramePresent(unsigned long long ending, unsigned long long ended, size_t commandBytes,
                              unsigned long long latchWait);
// task-6.99: command list parts this frame
// - lead: first part to the frame end, ticks
void PortCountersParts(unsigned parts, unsigned long long lead);
// task-6.106: of them, those sent at tail points
// - points: bit i for PortPartTail i
void PortCountersPartTail(unsigned points);
void PortCountersDraw(int primitive, unsigned indices, unsigned vertices, bool im2d);
// task-6.33: node entry; true times this node
// - one node in 16; Timing() holds until NodeEnd
bool PortCountersNodeBegin();
void PortCountersNodeEnd(unsigned long long start);
bool PortCountersTiming();
// task-6.70: every other node timed whole, by class
// - draw-cost-whole; a tick read pair a node
void PortCountersSetWholeNodes(bool enabled);
// Adds now - start to stage; returns now
unsigned long long PortCountersStage(PortDrawStage stage, unsigned long long start);
void PortCountersChange(PortStateChange change);
// Uniform registers written: float, int, bool
void PortCountersUniforms(unsigned registers);
// task-6.46: GX words of one timed world draw
// - counts commands and registers they write
void PortCountersDrawCommands(const uint32_t *commands, unsigned words);
// task-6.46: world draws by the direct path
void PortCountersDirectDraw();
void PortCountersSkin(unsigned vertices);
// task-6.53: one CPlantMgr::Render's grass
// - plants batched and drawn alone, batch draws
// - ticks of timed transforms, scaled to all of them
void PortCountersGrass(unsigned batched, unsigned alone, unsigned draws, unsigned long long ticks, unsigned timed,
                       unsigned transforms);
// task-6.78: kept plants drawn, built, near cut; pool pages
void PortCountersGrassKept(unsigned kept, unsigned built, unsigned nearCut, unsigned pages,
                           unsigned long long buildTicks);
// Any thread: one stream read finished
void PortCountersStream(size_t bytes, unsigned long long start);
// Any thread: one log line written
void PortCountersLog(unsigned long long start);
// task-8.66: airborne pedestrian update and snap age
void PortThrownPedsUpdate();
int PortTestSnapFrames();
// task-8.66: one new airborne pedestrian episode
void PortCountersThrown();
// task-6.31: player position, per frame
void PortCountersPlace(float x, float y, float z);
// Distances count from the last place
void PortCountersOrigin();
// task-7.13: log counters since the last snap
// - label "-" only restarts the snap
void PortCountersSnap(const char *label);
// task-8.21: line families this build writes, as KEY=0|1 pairs
const char *PortCountersFamilies();
#else
static inline unsigned long long PortCountersNow()
{
    return 0;
}
static inline void PortCountersAdd(PortCost, unsigned long long) {}
static inline void PortCountersFrameStart() {}
static inline void PortCountersFrameEnd() {}
static inline void PortCountersFrameBegin(unsigned long long, unsigned long long, unsigned long long, float) {}
static inline void PortCountersFramePresent(unsigned long long, unsigned long long, size_t, unsigned long long) {}
static inline void PortCountersParts(unsigned, unsigned long long) {}
static inline void PortCountersPartTail(unsigned) {}
static inline void PortCountersDraw(int, unsigned, unsigned, bool) {}
static inline bool PortCountersNodeBegin()
{
    return false;
}
static inline void PortCountersNodeEnd(unsigned long long) {}
static inline bool PortCountersTiming()
{
    return false;
}
static inline void PortCountersSetWholeNodes(bool) {}
static inline unsigned long long PortCountersStage(PortDrawStage, unsigned long long)
{
    return 0;
}
static inline void PortCountersChange(PortStateChange) {}
static inline void PortCountersUniforms(unsigned) {}
static inline void PortCountersDrawCommands(const uint32_t *, unsigned) {}
static inline void PortCountersDirectDraw() {}
static inline void PortCountersSkin(unsigned) {}
static inline void PortCountersGrass(unsigned, unsigned, unsigned, unsigned long long, unsigned, unsigned) {}
static inline void PortCountersGrassKept(unsigned, unsigned, unsigned, unsigned, unsigned long long) {}
static inline void PortCountersStream(size_t, unsigned long long) {}
static inline void PortCountersLog(unsigned long long) {}
static inline void PortCountersThrown() {}
static inline void PortCountersPlace(float, float, float) {}
static inline void PortCountersOrigin() {}
static inline void PortCountersSnap(const char *) {}
static inline const char *PortCountersFamilies()
{
    return "counters=0 visibility=0 visrest=0 bands=0 update=0 render=0 visparts=0";
}
#endif

// task-6.34: first-draw geometry instancing
#ifdef GTASA_3DS_COUNTERS
void PortCountersInstance(unsigned long long start, unsigned vertices);
#else
static inline void PortCountersInstance(unsigned long long, unsigned) {}
#endif

// task-6.50: one paced frame start, late ticks or 0
#ifdef GTASA_3DS_COUNTERS
void PortCountersSlot(bool late, unsigned long long lateTicks);
#else
static inline void PortCountersSlot(bool, unsigned long long) {}
#endif

#endif
