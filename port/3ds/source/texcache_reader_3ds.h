#ifndef GTASA_3DS_TEXCACHE_READER_H
#define GTASA_3DS_TEXCACHE_READER_H

#include <stddef.h>

struct RwRaster;
struct RwStream;
struct RwTexture;

// Reads one native texture after its 88-byte head
// - returns -1 when the head is not a cache texture
// - otherwise 1 on success, 0 on failure
int PortTexCacheReadTexture(RwStream *stream, unsigned int length, const void *head, unsigned int headBytes,
                            RwTexture **texture);

// Logs the cache totals under a stage name
// Periodic: batched; otherwise written at once
void PortTexCacheReport(const char *stage, bool periodic);

// Renderer side, in render_3ds.cpp
// - storage is NULL when the raster degraded
RwRaster *Port3dsCreateEtcRaster(const char *name, int width, int height, int levels, bool declaredAlpha,
                                 bool storedAlpha, void **storage, size_t *bytes);
void Port3dsEtcRasterLoaded(RwRaster *raster);

#endif
