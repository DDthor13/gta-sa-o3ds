#ifndef GTASA_3DS_PLAYERCACHE_H
#define GTASA_3DS_PLAYERCACHE_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Per-outfit cache of assembled player models reusing the collision cache container and CRC-32:
// - written after a fresh build and reused when the full key matches
#define GTASA_3DS_PLAYERCACHE_PARENT "sdmc:/3ds/gtasa/cache"
#define GTASA_3DS_PLAYERCACHE_DIR "sdmc:/3ds/gtasa/cache/player"
// Files kept; a write past it drops the oldest
#define GTASA_3DS_PLAYERCACHE_FILES 8
// Raised whenever the builder's output changes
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

// Quantize fat and muscle stats onto discrete blend steps before normalizing their sum.
inline void PortPlayerCacheQuantizeRatios(float fatStat, float muscleStat, float *normal, float *fatness,
                                          float *strength)
{
    float fat = fatStat - 200.0f;
    if (fat < 0.0f)
        fat = 0.0f;
    if (muscleStat < 0.0f)
        muscleStat = 0.0f;

    float f = fat / 800.0f;
    float s = muscleStat / 1000.0f;
    if (f > 1.0f)
        f = 1.0f;
    if (s > 1.0f)
        s = 1.0f;

    f = floorf(f * GTASA_3DS_PLAYERCACHE_RATIO_STEPS + 0.5f) / GTASA_3DS_PLAYERCACHE_RATIO_STEPS;
    s = floorf(s * GTASA_3DS_PLAYERCACHE_RATIO_STEPS + 0.5f) / GTASA_3DS_PLAYERCACHE_RATIO_STEPS;

    float total = f + s;
    float n = 1.0f - total;
    if (total > 1.0f) {
        f /= total;
        s /= total;
        n = 0.0f;
    }

    if (normal)
        *normal = n;
    if (fatness)
        *fatness = f;
    if (strength)
        *strength = s;
}

// Compare two fat and muscle stat pairs after quantizing to cache steps.
inline bool PortPlayerCacheRatiosEqual(float oldFatStat, float oldMuscleStat, float newFatStat, float newMuscleStat)
{
    float oldNormal, oldFatness, oldStrength;
    float newNormal, newFatness, newStrength;
    PortPlayerCacheQuantizeRatios(oldFatStat, oldMuscleStat, &oldNormal, &oldFatness, &oldStrength);
    PortPlayerCacheQuantizeRatios(newFatStat, newMuscleStat, &newNormal, &newFatness, &newStrength);
    return oldNormal == newNormal && oldFatness == newFatness && oldStrength == newStrength;
}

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
// - waits for a pending write of this entry only
// - one allocation; free with PortPlayerCacheFree
PortPlayerModel *PortPlayerCacheLoad(const char *dir, const void *key, size_t keyBytes);
void PortPlayerCacheFree(PortPlayerModel *model);
// Writes the entry, then keeps at most limit files
bool PortPlayerCacheSave(const char *parent, const char *dir, const void *key, size_t keyBytes,
                         const PortPlayerModel *model, unsigned limit, uint32_t *fileBytes);
// Takes ownership of model buffers and writes asynchronously when supported.
// - during another write the entry is queued, replacing one queued earlier
bool PortPlayerCacheSaveAsync(const char *parent, const char *dir, const void *key, size_t keyBytes,
                              PortPlayerModel *model, unsigned limit, uint32_t buildMs);
// Wait for and finish every pending asynchronous player cache write.
void PortPlayerCacheFlush();
// Return true while an asynchronous player cache write remains incomplete.
bool PortPlayerCacheHasPendingSave();

// File size, 0 when absent; game paths resolve
uint32_t PortPlayerCacheSourceBytes(const char *path);
// Native log line, "player cache: <detail>"
void PortPlayerCacheReport(const char *detail);
// Microseconds for the log, 0 on the host
uint32_t PortPlayerCacheMicroseconds();

#endif
