#ifndef GTASA_3DS_RENDER_HOOKS_H
#define GTASA_3DS_RENDER_HOOKS_H

#include <rwplcore.h>

struct RpAtomic;
struct RwRaster;

// Register inline RwRaster plugin storage before the RenderWare engine starts.
RwBool PortRenderRegisterPlugins(void);

// Run hardware bloom pass and manage offscreen shadow render targets.
bool PortRenderBloomPass(RwRaster *frontBuffer, int intensityLimit, int intensity);
void PortRenderMarkOffscreenTarget(RwRaster *raster, bool withDepth);
void PortRenderReleaseOffscreenTarget(RwRaster *raster);

// Control stereoscopic rendering and query live top-screen frame rate telemetry.
void PortRenderSetStereoEnabled(bool enabled);
bool PortRenderStereoActive();
float PortRenderGetFps();

// Configure bottom-screen scissor bounds for isolated radar and touch drawing.
void PortRenderSetBottomScissor(int x0, int y0, int x1, int y1);
void PortRenderClearBottomScissor();

// Submit and drain compact far-LOD atomic records for background core replay.
bool PortRenderFarCanSubmitAtomic();
void PortRenderFarPauseRecording(bool paused);
void PortRenderCollectFarList(void);
bool PortPipeCanQueueFarAtomic(RpAtomic *atomic);
int PortPipeTryQueueFarLodAtomic(RpAtomic *atomic, bool cullBackface);
#ifdef GTASA_3DS_COUNTERS
void PortPipeAccountFarLodAtomic(RpAtomic *atomic, bool cullBackface);
#endif

#ifdef GTASA_3DS_TEST_HARNESS
// Test harness callbacks invoked from game render passes during scripted runs.
void PortPostEffectsNoteFilter(RwRGBA col1, RwRGBA col2);
void PortTestDrawIm2DLines();
#endif

#endif
