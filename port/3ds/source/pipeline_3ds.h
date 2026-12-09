#ifndef GTASA_3DS_PIPELINE_H
#define GTASA_3DS_PIPELINE_H

#include <rwcore.h>
#include <rpworld.h>

// How an atomic pipeline renders its meshes
enum PortAtomicRender {
    // RenderWare's default render callback
    PORT_ATOMIC_RENDER_DEFAULT,
    // Building pipeline: material textures, prelit
    PORT_ATOMIC_RENDER_BUILDING,
    // Building pipeline with day and night colours
    PORT_ATOMIC_RENDER_BUILDING_DN,
};

// An atomic pipeline with the native all-in-one node
RxPipeline *PortPipeCreateAtomicPipe(RwUInt32 pluginId, PortAtomicRender render);

// Night colour table of a geometry, or NULL
const RwRGBA *PortPipeNightColours(const RpGeometry *geometry);
// Day and night balance, 0 day to 1 night
RwReal PortPipeDayNightBalance();
// Debug builds: clock, weather and time-cycle values
void PortPipeDescribeFrame(char *out, size_t size);
// task-6.24: logs MatFX passes drawn base-only
void PortMatFXSkipped(RpAtomic *atomic);

#endif
