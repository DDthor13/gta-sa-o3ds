#ifndef GTASA_3DS_TEXCACHE_READER_H
#define GTASA_3DS_TEXCACHE_READER_H

#include <stddef.h>
#include <stdint.h>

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

// Remove a destroyed substituted raster from the refill queue in O(1).
void PortTexCacheForgetSubstituted(RwRaster *raster, int32_t slot);
// Record memory pressure so refill waits through its cooldown window.
void PortTexCacheNotePressure();
// Count a degraded texture that cannot be refilled from an IMG dictionary.
void PortTexCacheNoteUnrefillable();
// Stop any active refill read and clear queued entries at shutdown.
void PortTexCacheShutdown();
// Return true when the pre-converted texture cache is open and active.
bool PortTexCacheIsActive();

// Renderer side, in render_3ds.cpp
// - storage is NULL when the raster degraded
RwRaster *Port3dsCreateEtcRaster(const char *name, int width, int height, int levels, bool declaredAlpha,
                                 bool storedAlpha, void **storage, size_t *bytes);
void Port3dsEtcRasterLoaded(RwRaster *raster);
bool Port3dsRefillEtcRaster(RwRaster *raster, int width, int height, int levels, bool alpha, bool etc1a4,
                            const void *payload, size_t payloadBytes);
void PortRenderSetRasterRefillSlot(RwRaster *raster, int32_t slot);
uint32_t PortRenderSubstitutedNow();
void PortRenderRefuseEtcForMs(uint32_t durationMs);
void PortRenderSetRefuseEtcAfterWarpMs(uint32_t durationMs);
void PortRenderNotifyWarp();
bool PortRenderRefusingEtc();

#endif
