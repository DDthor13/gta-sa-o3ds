#ifndef GTASA_3DS_RADAR_TILES_H
#define GTASA_3DS_RADAR_TILES_H

struct RwRaster;

// Return true when map tiles bypass the texture cache and get upscaled.
bool PortRadarUpscaleEnabled();
#ifdef GTASA_3DS_TEST_HARNESS
// Switch upscaling for tiles loaded from now on; switching off stops the worker.
void PortRadarSetUpscale(bool enabled);
#endif
// Swap a finished upscaled tile into its raster, returning true when the map picture changed.
bool PortRadarTilesCommit();
// Start upscaling one decoded tile on the worker thread:
// - returns false when the worker is busy or the texture budget is spent
// - tiles already upscaled or not eligible return true
bool PortRadarTilesRequest(RwRaster *raster);
// Stop the worker and free its unfinished tile before the renderer closes.
void PortRadarTilesShutdown();

#endif
