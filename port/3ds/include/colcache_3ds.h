#ifndef GTASA_3DS_COLCACHE_H
#define GTASA_3DS_COLCACHE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Cache file storing precomputed collision and IPL bounds across launches:
// - written on first load and read back on later launches
// - header validates magic, version, struct layout hash, payload size, and CRC-32
#define GTASA_3DS_COLCACHE_DIR "sdmc:/3ds/gtasa/cache"
#define GTASA_3DS_COLCACHE_PATH "sdmc:/3ds/gtasa/cache/collision.cache"

#define GTASA_3DS_COLCACHE_MAJOR 1
#define GTASA_3DS_COLCACHE_MINOR 0
#define GTASA_3DS_COLCACHE_PATCH 0

// FNV-1a, 32 bits
#define GTASA_3DS_COLCACHE_HASH_SEED 2166136261u

enum PortColCacheStatus {
    PORT_COLCACHE_OK,
    // no file
    PORT_COLCACHE_MISSING,
    PORT_COLCACHE_MAGIC,
    // another major or minor version
    PORT_COLCACHE_VERSION,
    // record sizes or pool sizes differ
    PORT_COLCACHE_LAYOUT,
    // shorter than its header says
    PORT_COLCACHE_TRUNCATED,
    // longer than its header says
    PORT_COLCACHE_EXCESS,
    PORT_COLCACHE_CRC,
    PORT_COLCACHE_WRITE
};

struct PortColCacheHeader {
    char magic[4];
    uint16_t major, minor, patch, reserved;
    uint32_t layout;
    uint32_t payloadBytes;
    uint32_t payloadCrc;
};

struct PortColCacheReader {
    FILE *file;
    uint32_t remaining;
    uint32_t crc;
    PortColCacheHeader header;
    PortColCacheStatus status;
};

struct PortColCacheChunk {
    const void *data;
    size_t bytes;
};

const char *PortColCacheStatusName(PortColCacheStatus status);
uint32_t PortColCacheHash(uint32_t hash, const void *data, size_t bytes);

// Data the game reads during the load
// - hashed between begin and end only
void PortColCacheHashBegin();
void PortColCacheHashEnd();
void PortColCacheHashRead(const void *data, size_t bytes);
uint32_t PortColCacheDataHash();
uint32_t PortColCacheHashedBytes();

// Header checked on open, CRC on close
PortColCacheStatus PortColCacheOpen(PortColCacheReader *reader, const char *path, uint32_t layout);
// false once the payload runs out
bool PortColCacheRead(PortColCacheReader *reader, void *data, size_t bytes);
PortColCacheStatus PortColCacheClose(PortColCacheReader *reader);
// Closes without checks, for a rejected payload
void PortColCacheAbandon(PortColCacheReader *reader);

// Creates dir, then writes header and chunks
PortColCacheStatus PortColCacheWrite(const char *dir, const char *path, uint32_t layout,
                                     const PortColCacheChunk *chunks, unsigned count, uint32_t *fileBytes);

// Native log line, "collision cache: <detail>"
void PortColCacheReport(const char *detail);
// Milliseconds for the log, 0 on the host
uint32_t PortColCacheMilliseconds();

#endif
