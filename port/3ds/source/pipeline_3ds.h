#ifndef GTASA_3DS_PIPELINE_H
#define GTASA_3DS_PIPELINE_H

#include <3ds.h>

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
// Track geometries carrying GPU-baked geometry-cache night colour data.
bool PortPipeHasGeoCacheNightColours(const RpGeometry *geometry);
void PortPipeMarkGeoCacheNightColours(RpGeometry *geometry);
// Day and night balance, 0 day to 1 night
RwReal PortPipeDayNightBalance();
// Debug builds: clock, weather and time-cycle values
void PortPipeDescribeFrame(char *out, size_t size);
struct PortRenderPass;

// Log once when an atomic MatFX pass is drawn base-only.
void PortMatFXSkipped(RpAtomic *atomic);
// Query and configure MatFX environment-map passes for world atomics.
bool PortMatFXHasEnvMap(const RpGeometry *geometry);
bool PortMatFXSetupPass(PortAtomicRender render, bool matfxAtomic, RpMaterial *material, PortRenderPass *out);
// Convert triangle strip or fan into list indices; NULL counts:
// - degenerates dropped
RwUInt32 PortPipeListIndices(GPU_Primitive_t primitive, const RwUInt16 *in, RwUInt32 count, RwUInt16 *out);
// Return true if static GPU skin buffer construction previously failed.
bool PortPipeGpuSkinFailed(const RpGeometry *geometry);

#endif
