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
    // Grass batch index building and draw submission time.
    PORT_COST_GRASS,
    PORT_COSTS
};

// World draw stages timed on sampled pipeline nodes.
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
    // Vehicle environment map and specular pass setup.
    PORT_STAGE_PASS,
    PORT_STAGE_SUBMIT,
    PORT_STAGES
};

// Native graphics state changes forwarded to citro3d.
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
    // Citro3d state flush when entering the direct draw path.
    PORT_CHANGE_HANDOVER,
    PORT_CHANGES
};

// Vehicle mesh draws left out or shortened without changing the picture.
enum PortVehicleSaved {
    // Part of the previous mesh's draw
    PORT_VEHICLE_SAVED_JOINED,
    // Drawn with the previous mesh's state
    PORT_VEHICLE_SAVED_REPEATED,
    // Fully transparent, not drawn
    PORT_VEHICLE_SAVED_HIDDEN,
    PORT_VEHICLE_SAVINGS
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
// Record timed explicit and blanket GPU cache flushes from the renderer.
void PortCountersGpuFlush(unsigned long long start);
void PortCountersGpuBlanket(unsigned long long start);
void PortCountersSetExplicitFlush(bool explicitOnly);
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
// Records command list parts flushed this frame and the first part's lead ticks.
void PortCountersParts(unsigned parts, unsigned long long lead);
// Records bitmask bits indicating which pass boundaries flushed a command list part.
void PortCountersPartTail(unsigned points);
// Records stereoscopic replay CPU ticks, 3D/2D command slice counts, and slice overflows.
void PortCountersStereo(bool active, unsigned long long ticks, unsigned slices3d, unsigned slices2d,
                        unsigned overflows = 0);
// Records a GX queue wait that began at start, inside the active render stage.
void PortCountersRenderWait(unsigned long long start);
// Records one VRAM promotion pass: candidates inspected, textures promoted and evicted.
void PortCountersVramPromote(unsigned inspected, unsigned promoted, unsigned evicted);
// Records one walk of the whole raster list and the rasters it visited.
void PortCountersRasterWalk(unsigned rasters);
// Records one bottom screen pass begun inside the current frame.
void PortCountersBottomDrawn();
void PortCountersDraw(int primitive, unsigned indices, unsigned vertices, bool im2d);
// Samples one pipeline node in sixteen; returns true while Timing() is active.
bool PortCountersNodeBegin();
void PortCountersNodeEnd(unsigned long long start);
bool PortCountersTiming();
// Enables whole-node timing by entity class for unsampled pipeline nodes.
void PortCountersSetWholeNodes(bool enabled);
// Adds now - start to stage; returns now
unsigned long long PortCountersStage(PortDrawStage stage, unsigned long long start);
void PortCountersChange(PortStateChange change);
// Uniform registers written: float, int, bool
void PortCountersUniforms(unsigned registers);
// Walks a timed draw's GX command words to count commands and register writes.
void PortCountersDrawCommands(const uint32_t *commands, unsigned words);
// Increments the count of world draws submitted through the direct path.
void PortCountersDirectDraw();
void PortCountersVehicleSaved(PortVehicleSaved kind);
void PortCountersSkin(unsigned vertices);
// Records a grass render pass with batched, solo, draw, and scaled transform costs.
void PortCountersGrass(unsigned batched, unsigned alone, unsigned draws, unsigned long long ticks, unsigned timed,
                       unsigned transforms);
// Records kept and newly built grass plants, near cuts, and pool page usage.
void PortCountersGrassKept(unsigned kept, unsigned built, unsigned nearCut, unsigned pages,
                           unsigned long long buildTicks);
// Any thread: one stream read finished
void PortCountersStream(size_t bytes, unsigned long long start);
// Any thread: one log line written
void PortCountersLog(unsigned long long start);
// Updates airborne pedestrian tracking and logs snaps at configured frame intervals.
void PortThrownPedsUpdate();
// Records one airborne pedestrian episode started during the current frame.
void PortCountersThrown();
// Updates the player world position each frame to track distance traveled.
void PortCountersPlace(float x, float y, float z);
// Distances count from the last place
void PortCountersOrigin();
// Logs accumulated counters since the last snap; "-" resets without logging.
void PortCountersSnap(const char *label);
// Returns KEY=0|1 pairs describing the diagnostic line families enabled in this build.
const char *PortCountersFamilies();
#else
static inline unsigned long long PortCountersNow()
{
    return 0;
}
static inline void PortCountersAdd(PortCost, unsigned long long) {}
static inline void PortCountersGpuFlush(unsigned long long) {}
static inline void PortCountersGpuBlanket(unsigned long long) {}
static inline void PortCountersSetExplicitFlush(bool) {}
static inline void PortCountersFrameStart() {}
static inline void PortCountersFrameEnd() {}
static inline void PortCountersFrameBegin(unsigned long long, unsigned long long, unsigned long long, float) {}
static inline void PortCountersFramePresent(unsigned long long, unsigned long long, size_t, unsigned long long) {}
static inline void PortCountersParts(unsigned, unsigned long long) {}
static inline void PortCountersPartTail(unsigned) {}
static inline void PortCountersStereo(bool, unsigned long long, unsigned, unsigned, unsigned = 0) {}
static inline void PortCountersRenderWait(unsigned long long) {}
static inline void PortCountersVramPromote(unsigned, unsigned, unsigned) {}
static inline void PortCountersRasterWalk(unsigned) {}
static inline void PortCountersBottomDrawn() {}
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
static inline void PortCountersVehicleSaved(PortVehicleSaved) {}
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

#ifdef GTASA_3DS_COUNTERS
void PortCountersInstance(unsigned long long start, unsigned vertices);
#else
static inline void PortCountersInstance(unsigned long long, unsigned) {}
#endif

// Records a paced frame start and any late ticks past the slot deadline.
#ifdef GTASA_3DS_COUNTERS
void PortCountersSlot(bool late, unsigned long long lateTicks);
#else
static inline void PortCountersSlot(bool, unsigned long long) {}
#endif

#endif
