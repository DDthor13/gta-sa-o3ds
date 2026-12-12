#ifndef GTASA_3DS_GEOCACHE_H
#define GTASA_3DS_GEOCACHE_H

// Geometry cache of converted map models (task-6.57)
// - decision-18; specification in platform-inventory.md
// - texture cache sections, slots, checksums reused
// - portable C++98 over stdio, host and console

#include <stdio.h>

#include "texcache.h"

namespace GeoCache {

// Container: header, tables, entry framing
const uint16_t CONTAINER_MAJOR = 1;
const uint16_t CONTAINER_MINOR = 0;
const uint16_t CONTAINER_PATCH = 0;
// Converter: vertex layout, shader inputs, groups, code
// - another version discards the whole file
// task-6.60: superseded
// const uint16_t CONVERTER_MAJOR = 2;
const uint16_t CONVERTER_MAJOR = 3;
const uint16_t CONVERTER_MINOR = 0;
const uint16_t CONVERTER_PATCH = 0;

// task-6.60: superseded
// const uint32_t ENTRY_HEADER_BYTES = 96;
const uint32_t ENTRY_HEADER_BYTES = 144;
const uint32_t GROUP_BYTES = 96;
// Block start within an entry
const uint32_t BLOCK_ALIGNMENT = 128;
// Unpacked world.v.pica vertex and packed map layouts
const uint32_t VERTEX_STRIDE = 32;
const uint32_t VERTEX_STRIDE_PACKED = 20;
const uint32_t VERTEX_STRIDE_PACKED_NORMAL = 24;

// Why a file, slot or entry was not used
enum Reason {
    REASON_OK = 0,
    REASON_MISSING,
    REASON_MAGIC,
    REASON_HEADER_CHECKSUM,
    REASON_CONTAINER_VERSION,
    REASON_CONVERTER_VERSION,
    REASON_LAYOUT,
    REASON_RANGE,
    REASON_TRUNCATED,
    REASON_SECTION_CHECKSUM,
    REASON_NO_SECTION,
    REASON_NO_SLOT,
    REASON_SLOT_CHECKSUM,
    REASON_EMPTY,
    REASON_RENAMED,
    REASON_MOVED,
    REASON_RESIZED,
    REASON_ENTRY_RANGE,
    REASON_ENTRY_TRUNCATED,
    REASON_ENTRY_CHECKSUM,
    REASON_ENTRY_FORMAT,
    REASON_IO,
    REASON_MEMORY,
    REASON_COUNT,
};

const char *ReasonText(int reason);

// One model archive as the game sees it
struct Archive {
    // Normalized, as TexCache::NormalizePath gives
    const char *path;
    // IMG VER2 directory bytes
    const uint8_t *directory;
    uint32_t directoryBytes;
};

// An open file: header and section table
struct Cache {
    TexCache::PackHeader header;
    TexCache::PackSection *sections;
    uint32_t sectionCount;
    // Next entry position, a sector boundary
    uint64_t appendSector;
};

void Init(Cache *cache);
void Release(Cache *cache);

// New file: every archive entry an empty slot
int Create(FILE *file, const Archive *archives, uint32_t count, uint16_t generator, Cache *cache);
// Header and sections; a reason when unusable
int Open(FILE *file, Cache *cache);

// Section of an archive, or -1
int FindSection(const Cache &cache, const char *path);
// The live directory's hash, as sections store it
uint64_t DirectoryHash(const uint8_t *directory, uint32_t directoryBytes);

// Slot of an archive entry, by directory index
int ReadSlot(FILE *file, const Cache &cache, int section, uint32_t index, TexCache::PackSlot *slot);
// Slot against the live entry: OK or the reason
int CheckSlot(const TexCache::PackSlot &slot, const char *name, uint32_t sector, uint32_t sectors);
// Entry bytes, checksum verified
int ReadEntry(FILE *file, const Cache &cache, const TexCache::PackSlot &slot, TexCache::Buffer *entry);
// Entry appended, then its slot written
// - the slot is the commit record
int AppendEntry(FILE *file, Cache *cache, int section, uint32_t index, const char *name, uint32_t sector,
                uint32_t sectors, const uint8_t *entry, uint32_t bytes);

// Lookup for a model load: entry bytes or the reason
// - any reason: the model loads from its model file
int Lookup(FILE *file, const Cache &cache, const char *path, uint32_t index, const char *name, uint32_t sector,
           uint32_t sectors, TexCache::Buffer *entry);

enum EntryFlags {
    ENTRY_NORMALS = 1,
    ENTRY_NIGHT_COLOURS = 2,
    ENTRY_SECOND_UV = 4,
    ENTRY_PACKED = 8,
};

// Per model: what RenderWare objects need
struct EntryInfo {
    uint32_t flags;
    uint32_t geometryFlags;
    // Atomic pipeline or render plugin id
    uint32_t pipeline;
    uint32_t vertexCount;
    uint32_t vertexStride;
    uint32_t indexCount;
    // Bounding sphere centre and radius
    float sphere[4];
    float boxMin[3];
    float boxMax[3];
    // task-6.60: packed vertex offset and scale
    float posOffset[3];
    float posScale[3];
    float uvOffset[2];
    float uvScale[2];
};

// One material group: an index range and its material
struct Group {
    uint32_t firstIndex;
    uint32_t indexCount;
    // GPU_Primitive_t value
    uint8_t primitive;
    uint8_t vertexAlpha;
    uint8_t color[4];
    float ambient, specular, diffuse;
    uint32_t materialFlags;
    char texture[32];
    char mask[32];
};

// A parsed entry; pointers into its bytes
struct EntryView {
    EntryInfo info;
    uint32_t groupCount;
    const uint8_t *groups;
    const uint8_t *effects;
    uint32_t effectBytes;
    uint32_t effectCount;
    // Vertices, then 16-bit indices
    const uint8_t *block;
    uint32_t blockBytes;
};

int BuildEntry(const EntryInfo &info, const Group *groups, uint32_t groupCount, const void *effects,
               uint32_t effectBytes, uint32_t effectCount, const void *vertices, const uint16_t *indices,
               TexCache::Buffer *entry);
int ParseEntry(const uint8_t *data, uint32_t bytes, EntryView *view);
void ReadGroup(const EntryView &view, uint32_t index, Group *group);

}  // namespace GeoCache

#endif
