#ifndef GTASA_3DS_RENDER_HOOKS_H
#define GTASA_3DS_RENDER_HOOKS_H

#include <rwplcore.h>
#include <stdint.h>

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

// Configure bottom-screen scissor bounds and query active 2D render target dimensions.
void PortRenderSetBottomScissor(int x0, int y0, int x1, int y1);
void PortRenderClearBottomScissor();
int PortRenderPhysical2DWidth();
bool PortRenderIsBottomPass();

// Create a lossless GPU_A8 font atlas raster from row-major alpha texels.
RwRaster *PortRenderCreateAlphaFontRaster(int width, int height, const uint8_t *alphaPixels, bool nearestOnly);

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
// True while a script hides the top screen HUD for a shot.
bool PortTestHudHidden();
// True while a text about to be printed on the top screen is left out of a shot.
bool PortTestTextsHidden();
// True while the help box and a script's own drawing are left out of a shot too.
bool PortTestOverlaysHidden();
// Draw the script's cue and its countdown over the finished top screen picture.
void PortTestDrawCue();
#endif

#endif
