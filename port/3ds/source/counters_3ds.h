#ifndef GTASA_3DS_COUNTERS_H
#define GTASA_3DS_COUNTERS_H

#include <stddef.h>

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
    PORT_COSTS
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
void PortCountersFramePresent(unsigned long long ending, unsigned long long ended, size_t commandBytes);
void PortCountersDraw(int primitive, unsigned indices, unsigned vertices, bool im2d);
void PortCountersSkin(unsigned vertices);
// Any thread: one stream read finished
void PortCountersStream(size_t bytes, unsigned long long start);
// Any thread: one log line written
void PortCountersLog(unsigned long long start);
// task-6.31: player position, per frame
void PortCountersPlace(float x, float y, float z);
// Distances count from the last place
void PortCountersOrigin();
// task-7.13: log counters since the last snap
// - label "-" only restarts the snap
void PortCountersSnap(const char *label);
#else
static inline unsigned long long PortCountersNow()
{
    return 0;
}
static inline void PortCountersAdd(PortCost, unsigned long long) {}
static inline void PortCountersFrameStart() {}
static inline void PortCountersFrameEnd() {}
static inline void PortCountersFrameBegin(unsigned long long, unsigned long long, unsigned long long, float) {}
static inline void PortCountersFramePresent(unsigned long long, unsigned long long, size_t) {}
static inline void PortCountersDraw(int, unsigned, unsigned, bool) {}
static inline void PortCountersSkin(unsigned) {}
static inline void PortCountersStream(size_t, unsigned long long) {}
static inline void PortCountersLog(unsigned long long) {}
static inline void PortCountersPlace(float, float, float) {}
static inline void PortCountersOrigin() {}
static inline void PortCountersSnap(const char *) {}
#endif

#endif
