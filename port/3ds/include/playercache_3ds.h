#ifndef GTASA_3DS_PLAYERCACHE_H
#define GTASA_3DS_PLAYERCACHE_H

#include <stddef.h>
#include <stdint.h>

// task-6.48: assembled player models, one file per outfit
// - written by a fresh build, read by later ones
// - the key holds every input, compared in full
// - container and CRC as the collision cache's
#define GTASA_3DS_PLAYERCACHE_PARENT "sdmc:/3ds/gtasa/cache"
#define GTASA_3DS_PLAYERCACHE_DIR "sdmc:/3ds/gtasa/cache/player"
// Files kept; a write past it drops the oldest
#define GTASA_3DS_PLAYERCACHE_FILES 8
// Raised whenever the builder's output changes
// task-52: superseded
// #define GTASA_3DS_PLAYERCACHE_FORMAT 1
#define GTASA_3DS_PLAYERCACHE_FORMAT 2
#define GTASA_3DS_PLAYERCACHE_TEXTURES 16
// Fat and muscle ratio steps the build keeps
#define GTASA_3DS_PLAYERCACHE_RATIO_STEPS 64.0f

// Stored texel form, chosen when lossless
enum PortPlayerTexels {
    PORT_PLAYER_TEXELS_RGBA8,
    // each byte a 4-bit value times 17
    PORT_PLAYER_TEXELS_RGBA4,
    // opaque; bytes 0 and 2 5-bit, byte 1 6-bit
    PORT_PLAYER_TEXELS_RGB565
};

// One texture as RwTexture and RwRaster hold it
struct PortPlayerTexture {
    char name[32];
    char mask[32];
    int32_t width, height, depth;
    // raster cFormat
    int32_t format;
    uint32_t filterAddressing;
    // PortPlayerTexels of packed
    uint32_t texels;
    uint32_t packedBytes;
    uint8_t *packed;
};

// The merged, skinned geometry and the textures
// - geometry: RpGeometryStreamWrite's bytes
// - no textures: the build kept the dictionary's
struct PortPlayerModel {
    uint32_t geometryBytes;
    uint8_t *geometry;
    uint32_t textureCount;
    PortPlayerTexture textures[GTASA_3DS_PLAYERCACHE_TEXTURES];
};

// Texel form that stores RGBA8 pixels without loss
PortPlayerTexels PortPlayerTexelsChoose(const uint8_t *pixels, size_t count);
size_t PortPlayerTexelsBytes(PortPlayerTexels texels, size_t count);
void PortPlayerTexelsPack(PortPlayerTexels texels, const uint8_t *pixels, size_t count, uint8_t *out);
void PortPlayerTexelsUnpack(PortPlayerTexels texels, const uint8_t *packed, size_t count, uint8_t *pixels);

// FNV-1a, 64 bits, of the key: the file name
uint64_t PortPlayerCacheKeyHash(const void *key, size_t bytes);
// dir/<16 hex digits>.cache
void PortPlayerCachePath(char *path, size_t size, const char *dir, const void *key, size_t bytes);

// NULL when absent, stale or damaged
// - one allocation; free with PortPlayerCacheFree
PortPlayerModel *PortPlayerCacheLoad(const char *dir, const void *key, size_t keyBytes);
void PortPlayerCacheFree(PortPlayerModel *model);
// Writes the entry, then keeps at most limit files
bool PortPlayerCacheSave(const char *parent, const char *dir, const void *key, size_t keyBytes,
                         const PortPlayerModel *model, unsigned limit, uint32_t *fileBytes);

// File size, 0 when absent; game paths resolve
uint32_t PortPlayerCacheSourceBytes(const char *path);
// Native log line, "player cache: <detail>"
void PortPlayerCacheReport(const char *detail);
// Microseconds for the log, 0 on the host
uint32_t PortPlayerCacheMicroseconds();

#endif
