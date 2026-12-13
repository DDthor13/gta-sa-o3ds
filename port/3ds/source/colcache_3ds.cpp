// Binary container for collision bounds cache populated by CColAccel:
// - stores raw payload chunks with layout and CRC-32 validation
// - running hash tracks source data read during initial load

#include "colcache_3ds.h"

#include "texcache.h"

#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#include <3ds.h>

#include "diagnostics_3ds.h"
#endif

// libc's own calls for absolute paths
#undef fopen
#undef mkdir

namespace {

const char MAGIC[4] = {'G', 'C', 'O', 'L'};

bool hashActive;
uint32_t dataHash = GTASA_3DS_COLCACHE_HASH_SEED;
uint32_t hashedBytes;

PortColCacheStatus Fail(PortColCacheReader *reader, PortColCacheStatus status)
{
    if (reader->file)
        fclose(reader->file);
    reader->file = NULL;
    reader->status = status;
    return status;
}

}  // namespace

const char *PortColCacheStatusName(PortColCacheStatus status)
{
    switch (status) {
    case PORT_COLCACHE_OK:
        return "valid";
    case PORT_COLCACHE_MISSING:
        return "missing";
    case PORT_COLCACHE_MAGIC:
        return "not a cache file";
    case PORT_COLCACHE_VERSION:
        return "other version";
    case PORT_COLCACHE_LAYOUT:
        return "other layout";
    case PORT_COLCACHE_TRUNCATED:
        return "truncated";
    case PORT_COLCACHE_EXCESS:
        return "longer than its header";
    case PORT_COLCACHE_CRC:
        return "checksum mismatch";
    case PORT_COLCACHE_WRITE:
        return "write failed";
    }
    return "unknown";
}

uint32_t PortColCacheHash(uint32_t hash, const void *data, size_t bytes)
{
    const uint8_t *in = (const uint8_t *)data;
    for (size_t i = 0; i < bytes; i++) {
        hash ^= in[i];
        hash *= 16777619u;
    }
    return hash;
}

void PortColCacheHashBegin()
{
    dataHash = GTASA_3DS_COLCACHE_HASH_SEED;
    hashedBytes = 0;
    hashActive = true;
}

void PortColCacheHashEnd()
{
    hashActive = false;
}

void PortColCacheHashRead(const void *data, size_t bytes)
{
    if (!hashActive || !data)
        return;
    dataHash = PortColCacheHash(dataHash, data, bytes);
    hashedBytes += (uint32_t)bytes;
}

uint32_t PortColCacheDataHash()
{
    return dataHash;
}

uint32_t PortColCacheHashedBytes()
{
    return hashedBytes;
}

PortColCacheStatus PortColCacheOpen(PortColCacheReader *reader, const char *path, uint32_t layout)
{
    memset(reader, 0, sizeof(*reader));
    reader->file = fopen(path, "rb");
    if (!reader->file)
        return Fail(reader, PORT_COLCACHE_MISSING);
    if (fread(&reader->header, sizeof(reader->header), 1, reader->file) != 1)
        return Fail(reader, PORT_COLCACHE_TRUNCATED);
    const PortColCacheHeader &header = reader->header;
    if (memcmp(header.magic, MAGIC, sizeof(MAGIC)) != 0)
        return Fail(reader, PORT_COLCACHE_MAGIC);
    if (header.major != GTASA_3DS_COLCACHE_MAJOR || header.minor != GTASA_3DS_COLCACHE_MINOR)
        return Fail(reader, PORT_COLCACHE_VERSION);
    if (header.layout != layout)
        return Fail(reader, PORT_COLCACHE_LAYOUT);
    reader->remaining = header.payloadBytes;
    reader->status = PORT_COLCACHE_OK;
    return PORT_COLCACHE_OK;
}

bool PortColCacheRead(PortColCacheReader *reader, void *data, size_t bytes)
{
    if (reader->status != PORT_COLCACHE_OK)
        return false;
    if (bytes > reader->remaining) {
        Fail(reader, PORT_COLCACHE_TRUNCATED);
        return false;
    }
    if (bytes && fread(data, 1, bytes, reader->file) != bytes) {
        Fail(reader, PORT_COLCACHE_TRUNCATED);
        return false;
    }
    reader->crc = TexCache::Crc32(reader->crc, data, bytes);
    reader->remaining -= (uint32_t)bytes;
    return true;
}

PortColCacheStatus PortColCacheClose(PortColCacheReader *reader)
{
    if (reader->status != PORT_COLCACHE_OK)
        return Fail(reader, reader->status);
    if (reader->remaining != 0)
        return Fail(reader, PORT_COLCACHE_EXCESS);
    // the file ends with the payload
    char extra;
    if (fread(&extra, 1, 1, reader->file) == 1)
        return Fail(reader, PORT_COLCACHE_EXCESS);
    if (reader->crc != reader->header.payloadCrc)
        return Fail(reader, PORT_COLCACHE_CRC);
    fclose(reader->file);
    reader->file = NULL;
    return PORT_COLCACHE_OK;
}

void PortColCacheAbandon(PortColCacheReader *reader)
{
    Fail(reader, PORT_COLCACHE_LAYOUT);
}

PortColCacheStatus PortColCacheWrite(const char *dir, const char *path, uint32_t layout,
                                     const PortColCacheChunk *chunks, unsigned count, uint32_t *fileBytes)
{
    PortColCacheHeader header;
    memset(&header, 0, sizeof(header));
    memcpy(header.magic, MAGIC, sizeof(MAGIC));
    header.major = GTASA_3DS_COLCACHE_MAJOR;
    header.minor = GTASA_3DS_COLCACHE_MINOR;
    header.patch = GTASA_3DS_COLCACHE_PATCH;
    header.layout = layout;
    for (unsigned i = 0; i < count; i++) {
        header.payloadBytes += (uint32_t)chunks[i].bytes;
        header.payloadCrc = TexCache::Crc32(header.payloadCrc, chunks[i].data, chunks[i].bytes);
    }

    mkdir(dir, 0755);
    FILE *file = fopen(path, "wb");
    if (!file)
        return PORT_COLCACHE_WRITE;
    bool written = fwrite(&header, sizeof(header), 1, file) == 1;
    for (unsigned i = 0; written && i < count; i++)
        written = !chunks[i].bytes || fwrite(chunks[i].data, 1, chunks[i].bytes, file) == chunks[i].bytes;
    if (fclose(file) != 0)
        written = false;
    if (!written) {
        // a partial file would only be read and rejected
        remove(path);
        return PORT_COLCACHE_WRITE;
    }
    if (fileBytes)
        *fileBytes = (uint32_t)sizeof(header) + header.payloadBytes;
    return PORT_COLCACHE_OK;
}

void PortColCacheReport(const char *detail)
{
#ifdef __3DS__
    PortDiagEvent("collision cache", detail);
#else
    (void)detail;
#endif
}

uint32_t PortColCacheMilliseconds()
{
#ifdef __3DS__
    return (uint32_t)osGetTime();
#else
    return 0;
#endif
}
