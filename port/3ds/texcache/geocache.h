#ifndef GTASA_3DS_GEOCACHE_H
#define GTASA_3DS_GEOCACHE_H

// Binary cache of converted static world map geometries:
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
const uint16_t CONVERTER_MAJOR = 5;
const uint16_t CONVERTER_MINOR = 0;
const uint16_t CONVERTER_PATCH = 0;

const uint32_t ENTRY_HEADER_BYTES = 144;
const uint32_t GROUP_BYTES = 96;
// Block start within an entry
const uint32_t BLOCK_ALIGNMENT = 128;
const uint32_t MAX_SECTIONS = 256;
const uint32_t MAX_GROUPS = 4096;
const uint32_t MAX_VERTICES = 65536;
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
// True when cache sections match all live IMG archives in order
bool MatchesArchives(const Cache &cache, const Archive *archives, uint32_t count);
// Open a matching cache file or rebuild a fresh one when invalid or stale
int OpenOrCreate(const char *path, const Archive *archives, uint32_t count, uint16_t generator, Cache *cache,
                 FILE **outFile, bool *rebuilt);

// Section of an archive, or -1
int FindSection(const Cache &cache, const char *path);
// The live directory's hash, as sections store it
uint64_t DirectoryHash(const uint8_t *directory, uint32_t directoryBytes);

// Slot of an archive entry, by directory index
int ReadSlot(FILE *file, const Cache &cache, int section, uint32_t index, TexCache::PackSlot *slot);
// Batch of consecutive slots in a section
int ReadSlots(FILE *file, const Cache &cache, int section, uint32_t first, uint32_t count, TexCache::PackSlot *slots,
              int *statuses);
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
    // Per-model quantization offset and scale for 16-bit packed vertices.
    float posOffset[3];
    float posScale[3];
    float uvOffset[2];
    float uvScale[2];
};

enum Primitive {
    PRIMITIVE_TRIANGLES = 0,
    PRIMITIVE_TRIANGLE_STRIP = 1,
    PRIMITIVE_TRIANGLE_FAN = 2,
};

// One material group: an index range and its material
struct Group {
    uint32_t firstIndex;
    uint32_t indexCount;
    // GeoCache::Primitive value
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

// Pointer-free fixed-size record stored in an entry's effects block
const uint32_t EFFECT_RECORD_BYTES = 128;

enum EffectType {
    EFFECT_LIGHT = 0,
    EFFECT_PARTICLE = 1,
    EFFECT_PEDQUEUE = 3,
    EFFECT_SUNGLARE = 4,
    EFFECT_INTERIOR = 5,
    EFFECT_ENTRYEXIT = 6,
    EFFECT_ROADSIGN = 7,
    EFFECT_TRIGGERPOINT = 8,
    EFFECT_COVERPOINT = 9,
    EFFECT_ESCALATOR = 10,
};

struct EffectLight {
    uint8_t color[4];
    float lodDistance;
    float size;
    float coronaSize;
    float shadowSize;
    uint16_t flags;
    uint8_t flashiness;
    uint8_t reflectionType;
    uint8_t lensFlareType;
    uint8_t shadowAlpha;
    uint8_t shadowDepth;
    int8_t lightDirX;
    int8_t lightDirY;
    int8_t lightDirZ;
    char coronaTex[32];
    char shadowTex[32];
};

struct EffectParticle {
    char name[24];
};

struct EffectPedQueue {
    float queueDir[3];
    float useDir[3];
    float forwardDir[3];
    uint8_t queueType;
    uint8_t interest;
    uint8_t lookAt;
    uint8_t flags;
    char scriptName[8];
};

struct EffectInterior {
    uint8_t interiorType;
    int8_t group;
    uint8_t width;
    uint8_t depth;
    uint8_t height;
    int8_t door;
    int8_t lDoorStart;
    int8_t lDoorEnd;
    int8_t rDoorStart;
    int8_t rDoorEnd;
    int8_t tDoorStart;
    int8_t tDoorEnd;
    int8_t lWindowStart;
    int8_t lWindowEnd;
    int8_t rWindowStart;
    int8_t rWindowEnd;
    int8_t tWindowStart;
    int8_t tWindowEnd;
    int8_t noGoLeft[3];
    int8_t noGoBottom[3];
    int8_t noGoWidth[3];
    int8_t noGoDepth[3];
    uint8_t seed;
    uint8_t status;
    float rot;
};

struct EffectEntryExit {
    float prot;
    float wx;
    float wy;
    float spawnx;
    float spawny;
    float spawnz;
    float spawnrot;
    int16_t areacode;
    uint8_t flags;
    uint8_t extracol;
    char title[8];
    uint8_t openTime;
    uint8_t shutTime;
    uint8_t extraFlags;
};

struct EffectRoadsign {
    float width;
    float height;
    float rotX;
    float rotY;
    float rotZ;
    uint16_t flags;
    uint8_t hasText;
    char text[64];
};

struct EffectTriggerPoint {
    int32_t index;
};

struct EffectCoverPoint {
    float dirX;
    float dirY;
    int8_t usage;
};

struct EffectEscalator {
    float coors1[3];
    float coors2[3];
    float coors3[3];
    uint8_t goingUp;
};

struct EffectRecord {
    float pos[3];
    uint8_t type;
    union {
        EffectLight light;
        EffectParticle particle;
        EffectPedQueue pedQueue;
        EffectInterior interior;
        EffectEntryExit entryExit;
        EffectRoadsign roadsign;
        EffectTriggerPoint triggerPoint;
        EffectCoverPoint coverPoint;
        EffectEscalator escalator;
    } attr;
};

bool WriteEffect(const EffectRecord &record, uint8_t *out);
int ReadEffect(const EntryView &view, uint32_t index, EffectRecord *out);

}  // namespace GeoCache

#endif
