// Host unit tests verifying geometry cache container writes, reads, and rejections
// - entries written, reopened and read back
// - every rejection: its reason, and no entry

#include "geocache.h"
#include "../include/geocache_3ds.h"
#include "texcache.h"

#include <deque>
#include <stdio.h>
#include <string.h>
#include <vector>

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

#define CHECK_REASON(actual, expected)                                                                                 \
    do {                                                                                                               \
        int got = (actual);                                                                                            \
        if (got != (expected)) {                                                                                       \
            fprintf(stderr, "%s:%d: %s gave \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #actual,                   \
                    GeoCache::ReasonText(got), GeoCache::ReasonText(expected));                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

const char CACHE_PATH[] = "geocache_test.cache";
const char ARCHIVE[] = "models/gta3.img";
const char OTHER_ARCHIVE[] = "models/gta_int.img";

// An IMG VER2 directory
struct Directory {
    uint8_t bytes[8 + 32 * 8];
    uint32_t size;
};

void AddEntry(Directory *directory, const char *name, uint32_t sector, uint16_t sectors)
{
    uint32_t count = TexCache::Read32(directory->bytes + 4);
    uint8_t *entry = directory->bytes + 8 + count * 32;
    memset(entry, 0, 32);
    TexCache::Write32(entry, sector);
    TexCache::Write16(entry + 4, sectors);
    strncpy((char *)entry + 8, name, 23);
    TexCache::Write32(directory->bytes + 4, count + 1);
    directory->size = 8 + (count + 1) * 32;
}

void MakeDirectory(Directory *directory)
{
    memset(directory, 0, sizeof(*directory));
    memcpy(directory->bytes, "VER2", 4);
    directory->size = 8;
    AddEntry(directory, "lae_road01.dff", 100, 12);
    AddEntry(directory, "lae_road01.txd", 112, 40);
    AddEntry(directory, "LAEbuild2.dff", 152, 30);
    AddEntry(directory, "lae_tree.dff", 182, 5);
}

// A small model: 4 vertices, 2 groups, effects
struct Model {
    GeoCache::EntryInfo info;
    GeoCache::Group groups[2];
    uint8_t vertices[4 * GeoCache::VERTEX_STRIDE_PACKED_NORMAL];
    uint16_t indices[9];
    uint8_t effects[20];
};

void MakeModel(Model *model, int seed)
{
    memset(model, 0, sizeof(*model));
    model->info.flags = GeoCache::ENTRY_NORMALS | GeoCache::ENTRY_NIGHT_COLOURS | GeoCache::ENTRY_PACKED;
    model->info.geometryFlags = 0x0000006b;
    model->info.pipeline = 0x53f2009a;
    model->info.vertexCount = 4;
    model->info.vertexStride = GeoCache::VERTEX_STRIDE_PACKED_NORMAL;
    model->info.indexCount = 9;
    model->info.sphere[0] = 1.5f;
    model->info.sphere[3] = 12.25f + seed;
    model->info.boxMin[2] = -3.0f;
    model->info.boxMax[0] = 8.0f;
    model->info.posOffset[0] = 300.0f;
    model->info.posScale[0] = 0.005f;
    model->info.uvOffset[1] = -40.0f;
    model->info.uvScale[1] = 0.002f;
    for (unsigned i = 0; i < sizeof(model->vertices); i++)
        model->vertices[i] = (uint8_t)(i * 7 + seed);
    const uint16_t indices[9] = {0, 1, 2, 2, 1, 3, 0, 2, 3};
    memcpy(model->indices, indices, sizeof(indices));
    GeoCache::Group &road = model->groups[0];
    road.firstIndex = 0;
    road.indexCount = 6;
    road.primitive = 0;
    road.color[0] = road.color[1] = road.color[2] = road.color[3] = 255;
    road.ambient = 1.0f;
    road.diffuse = 1.0f;
    strcpy(road.texture, "sjmlaeroad1");
    GeoCache::Group &kerb = model->groups[1];
    kerb.firstIndex = 6;
    kerb.indexCount = 3;
    kerb.primitive = 1;
    kerb.vertexAlpha = 1;
    kerb.color[0] = 200;
    kerb.color[3] = 128;
    kerb.specular = 0.5f;
    strcpy(kerb.texture, "kerb_grey");
    strcpy(kerb.mask, "kerb_greym");
    for (unsigned i = 0; i < sizeof(model->effects); i++)
        model->effects[i] = (uint8_t)(0xa0 + i);
}

bool Build(const Model &model, TexCache::Buffer *entry)
{
    return GeoCache::BuildEntry(model.info, model.groups, 2, model.effects, sizeof(model.effects), 1,
                                model.vertices, model.indices, entry) == GeoCache::REASON_OK;
}

// The file's bytes, to damage and write back
size_t ReadFile(uint8_t *data, size_t size)
{
    FILE *file = fopen(CACHE_PATH, "rb");
    if (!file)
        return 0;
    size_t got = fread(data, 1, size, file);
    fclose(file);
    return got;
}

void WriteFile(const uint8_t *data, size_t bytes)
{
    FILE *file = fopen(CACHE_PATH, "wb");
    CHECK(file != NULL);
    if (file) {
        CHECK(fwrite(data, 1, bytes, file) == bytes);
        fclose(file);
    }
}

// Header bytes 8-21 changed, checksum renewed
void SetVersion(uint8_t *data, int offset, uint16_t value)
{
    TexCache::Write16(data + offset, value);
    TexCache::Write32(data + 124, TexCache::Crc32(0, data, 124));
}

int OpenReason()
{
    FILE *file = fopen(CACHE_PATH, "rb");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    int reason = GeoCache::Open(file, &cache);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
    return reason;
}

// Lookup of one entry on a reopened file
int LookupReason(uint32_t index, const char *name, uint32_t sector, uint32_t sectors, TexCache::Buffer *entry)
{
    FILE *file = fopen(CACHE_PATH, "rb");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    int reason = GeoCache::Open(file, &cache);
    if (reason == GeoCache::REASON_OK)
        reason = GeoCache::Lookup(file, cache, ARCHIVE, index, name, sector, sectors, entry);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
    // Any reason: nothing to load from
    if (reason != GeoCache::REASON_OK)
        CHECK(entry->Size() == 0);
    return reason;
}

// Fresh file: two archives, entries 0 and 2 written
size_t MakeCache(uint8_t *image, size_t size)
{
    Directory gta3, interior;
    MakeDirectory(&gta3);
    MakeDirectory(&interior);
    // The second directory is cut short
    GeoCache::Archive archives[2] = {
        {ARCHIVE, gta3.bytes, gta3.size},
        {OTHER_ARCHIVE, interior.bytes, interior.size - 64},
    };
    FILE *file = fopen(CACHE_PATH, "w+b");
    CHECK(file != NULL);
    if (!file)
        return 0;
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::Create(file, archives, 2, TexCache::GENERATOR_CONSOLE, &cache), GeoCache::REASON_OK);
    CHECK(cache.sections[0].slotCount == 4);
    CHECK(cache.sections[1].slotCount == 0);
    CHECK(cache.sections[0].sourceDirectoryHash == GeoCache::DirectoryHash(gta3.bytes, gta3.size));
    Model road, building;
    MakeModel(&road, 1);
    MakeModel(&building, 2);
    TexCache::Buffer entry;
    CHECK(Build(road, &entry));
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 0, "lae_road01.dff", 100, 12, entry.Data(),
                                       (uint32_t)entry.Size()),
                 GeoCache::REASON_OK);
    CHECK(Build(building, &entry));
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 2, "LAEbuild2.dff", 152, 30, entry.Data(),
                                       (uint32_t)entry.Size()),
                 GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 4, "none.dff", 1, 1, entry.Data(), (uint32_t)entry.Size()),
                 GeoCache::REASON_NO_SLOT);
    GeoCache::Release(&cache);
    fclose(file);
    return ReadFile(image, size);
}

void TestRoundTrip()
{
    static uint8_t image[64 * 1024];
    size_t bytes = MakeCache(image, sizeof(image));
    CHECK(bytes > 0 && bytes % TexCache::SECTOR_BYTES == 0);
    CHECK_REASON(OpenReason(), GeoCache::REASON_OK);
    TexCache::Buffer entry;
    CHECK_REASON(LookupReason(2, "laebuild2.dff", 152, 30, &entry), GeoCache::REASON_OK);
    GeoCache::EntryView view;
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_OK);
    Model building;
    MakeModel(&building, 2);
    CHECK(view.info.vertexCount == 4 && view.info.indexCount == 9 &&
          view.info.vertexStride == GeoCache::VERTEX_STRIDE_PACKED_NORMAL);
    CHECK(view.info.flags == building.info.flags && view.info.pipeline == building.info.pipeline);
    CHECK(view.info.geometryFlags == building.info.geometryFlags);
    CHECK(view.info.sphere[3] == 14.25f && view.info.boxMin[2] == -3.0f && view.info.boxMax[0] == 8.0f);
    CHECK(view.info.posOffset[0] == 300.0f && view.info.posScale[0] == 0.005f &&
          view.info.uvOffset[1] == -40.0f && view.info.uvScale[1] == 0.002f);
    CHECK(view.groupCount == 2 && view.effectCount == 1 && view.effectBytes == sizeof(building.effects));
    CHECK(!memcmp(view.effects, building.effects, sizeof(building.effects)));
    // Block: vertices then indices, 128-aligned
    CHECK((view.block - entry.Data()) % GeoCache::BLOCK_ALIGNMENT == 0);
    CHECK(view.blockBytes == sizeof(building.vertices) + sizeof(building.indices));
    CHECK(!memcmp(view.block, building.vertices, sizeof(building.vertices)));
    CHECK(!memcmp(view.block + sizeof(building.vertices), building.indices, sizeof(building.indices)));
    GeoCache::Group group;
    GeoCache::ReadGroup(view, 1, &group);
    CHECK(group.firstIndex == 6 && group.indexCount == 3 && group.primitive == 1 && group.vertexAlpha == 1);
    CHECK(group.color[0] == 200 && group.color[3] == 128 && group.specular == 0.5f);
    CHECK(!strcmp(group.texture, "kerb_grey") && !strcmp(group.mask, "kerb_greym"));
    GeoCache::ReadGroup(view, 0, &group);
    CHECK(!strcmp(group.texture, "sjmlaeroad1") && group.mask[0] == '\0' && group.diffuse == 1.0f);
    // The other written entry, and an unwritten one
    CHECK_REASON(LookupReason(0, "LAE_ROAD01.DFF", 100, 12, &entry), GeoCache::REASON_OK);
    CHECK_REASON(LookupReason(3, "lae_tree.dff", 182, 5, &entry), GeoCache::REASON_EMPTY);
    CHECK_REASON(LookupReason(4, "lae_tree.dff", 182, 5, &entry), GeoCache::REASON_NO_SLOT);
}

void TestMissing()
{
    remove(CACHE_PATH);
    CHECK_REASON(OpenReason(), GeoCache::REASON_MISSING);
    TexCache::Buffer entry;
    CHECK_REASON(LookupReason(0, "lae_road01.dff", 100, 12, &entry), GeoCache::REASON_MISSING);
    FILE *file = fopen(CACHE_PATH, "rb");
    CHECK(file == NULL);
    // No such archive in an existing file
    static uint8_t image[64 * 1024];
    MakeCache(image, sizeof(image));
    file = fopen(CACHE_PATH, "rb");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::Lookup(file, cache, "models/cutscene.img", 0, "x.dff", 1, 1, &entry),
                 GeoCache::REASON_NO_SECTION);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
}

void TestVersions()
{
    static uint8_t image[64 * 1024];
    size_t bytes = MakeCache(image, sizeof(image));
    static uint8_t damaged[64 * 1024];
    TexCache::Buffer entry;
    struct Case {
        int offset;
        uint16_t value;
        int reason;
    } cases[] = {
        {8, GeoCache::CONTAINER_MAJOR + 1, GeoCache::REASON_CONTAINER_VERSION},
        {16, GeoCache::CONVERTER_MAJOR - 1, GeoCache::REASON_CONVERTER_VERSION},
        {18, GeoCache::CONVERTER_MINOR + 1, GeoCache::REASON_CONVERTER_VERSION},
        {20, GeoCache::CONVERTER_PATCH + 1, GeoCache::REASON_CONVERTER_VERSION},
        {14, 64, GeoCache::REASON_LAYOUT},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memcpy(damaged, image, bytes);
        SetVersion(damaged, cases[i].offset, cases[i].value);
        WriteFile(damaged, bytes);
        CHECK_REASON(OpenReason(), cases[i].reason);
        CHECK_REASON(LookupReason(0, "lae_road01.dff", 100, 12, &entry), cases[i].reason);
    }
    // A container minor version still reads
    memcpy(damaged, image, bytes);
    SetVersion(damaged, 10, GeoCache::CONTAINER_MINOR + 1);
    WriteFile(damaged, bytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_OK);
    // Damage without a renewed checksum, and magic
    memcpy(damaged, image, bytes);
    damaged[30] ^= 1;
    WriteFile(damaged, bytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_HEADER_CHECKSUM);
    memcpy(damaged, image, bytes);
    memcpy(damaged, "SA3DSTXC", 8);
    WriteFile(damaged, bytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_MAGIC);
    // Shorter than its tables, or than its header
    WriteFile(image, TexCache::SECTOR_BYTES);
    CHECK_REASON(OpenReason(), GeoCache::REASON_TRUNCATED);
    WriteFile(image, 100);
    CHECK_REASON(OpenReason(), GeoCache::REASON_TRUNCATED);
    // A damaged section record
    memcpy(damaged, image, bytes);
    damaged[TexCache::SECTOR_BYTES + 3] ^= 0x20;
    WriteFile(damaged, bytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_SECTION_CHECKSUM);
}

void TestArchiveEntries()
{
    static uint8_t image[64 * 1024];
    MakeCache(image, sizeof(image));
    TexCache::Buffer entry;
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 160, 30, &entry), GeoCache::REASON_MOVED);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 31, &entry), GeoCache::REASON_RESIZED);
    CHECK_REASON(LookupReason(2, "LAEbuild3.dff", 152, 30, &entry), GeoCache::REASON_RENAMED);
    // Rebuilt at the new size, then found again
    FILE *file = fopen(CACHE_PATH, "r+b");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
    uint64_t end = cache.appendSector;
    Model building;
    MakeModel(&building, 3);
    CHECK(Build(building, &entry));
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 2, "LAEbuild2.dff", 152, 31, entry.Data(),
                                       (uint32_t)entry.Size()),
                 GeoCache::REASON_OK);
    CHECK(cache.appendSector == end + 1);
    GeoCache::Release(&cache);
    fclose(file);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 31, &entry), GeoCache::REASON_OK);
    GeoCache::EntryView view;
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_OK);
    CHECK(view.info.sphere[3] == 15.25f);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &entry), GeoCache::REASON_RESIZED);
}

void TestDamagedEntries()
{
    static uint8_t image[64 * 1024];
    static uint8_t damaged[64 * 1024];
    size_t bytes = MakeCache(image, sizeof(image));
    TexCache::Buffer entry;
    // Entry 2 is last: cut inside it
    WriteFile(image, bytes - TexCache::SECTOR_BYTES + 200);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &entry), GeoCache::REASON_ENTRY_TRUNCATED);
    CHECK_REASON(LookupReason(0, "lae_road01.dff", 100, 12, &entry), GeoCache::REASON_OK);
    // One flipped byte in the block
    memcpy(damaged, image, bytes);
    damaged[bytes - TexCache::SECTOR_BYTES + 300] ^= 0x40;
    WriteFile(damaged, bytes);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &entry), GeoCache::REASON_ENTRY_CHECKSUM);
    // A damaged slot record: header sector, sections sector, slots
    memcpy(damaged, image, bytes);
    damaged[2 * TexCache::SECTOR_BYTES + 2 * TexCache::SLOT_BYTES + 26] ^= 1;
    WriteFile(damaged, bytes);
    CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &entry), GeoCache::REASON_SLOT_CHECKSUM);
    // An append whose slot was never written
    WriteFile(image, bytes);
    FILE *file = fopen(CACHE_PATH, "r+b");
    CHECK(file != NULL);
    if (file) {
        fseek(file, 0, SEEK_END);
        for (int i = 0; i < 700; i++)
            fputc(0x5a, file);
        fclose(file);
    }
    CHECK_REASON(LookupReason(3, "lae_tree.dff", 182, 5, &entry), GeoCache::REASON_EMPTY);
    file = fopen(CACHE_PATH, "r+b");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
    // The next append starts past the torn bytes
    CHECK(cache.appendSector == bytes / TexCache::SECTOR_BYTES + 1);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
}

void TestEntryFormat()
{
    Model model;
    MakeModel(&model, 4);
    TexCache::Buffer entry;
    CHECK(Build(model, &entry));
    GeoCache::EntryView view;
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_OK);
    // Short, wrong magic, a group past the indices
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size() - 2, &view), GeoCache::REASON_ENTRY_FORMAT);
    entry.Data()[0] = 'X';
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_ENTRY_FORMAT);
    entry.Data()[0] = 'G';
    TexCache::Write32(entry.Data() + GeoCache::ENTRY_HEADER_BYTES + GeoCache::GROUP_BYTES + 4, 4);
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_ENTRY_FORMAT);
    model.groups[1].indexCount = 4;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, NULL, 0, 0, model.vertices, model.indices, &entry),
                 GeoCache::REASON_ENTRY_FORMAT);
    for (int reason = 0; reason < GeoCache::REASON_COUNT; reason++)
        CHECK(strcmp(GeoCache::ReasonText(reason), "unknown") != 0);
}

void TestInterruptedCreateAndOpenOrCreate()
{
    Directory gta3;
    MakeDirectory(&gta3);
    GeoCache::Archive archives[1] = {
        {ARCHIVE, gta3.bytes, gta3.size},
    };
    remove(CACHE_PATH);

    FILE *file = NULL;
    bool rebuilt = false;
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(rebuilt);
    CHECK(file != NULL);
    Model road;
    MakeModel(&road, 5);
    TexCache::Buffer entry;
    CHECK(Build(road, &entry));
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 0, "lae_road01.dff", 100, 12, entry.Data(),
                                       (uint32_t)entry.Size()),
                 GeoCache::REASON_OK);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    // Matching cache reopens without rebuilding and keeps committed entries.
    rebuilt = true;
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(!rebuilt);
    CHECK_REASON(GeoCache::Lookup(file, cache, ARCHIVE, 0, "lae_road01.dff", 100, 12, &entry), GeoCache::REASON_OK);
    uint64_t tableBytes = (uint64_t)cache.header.dataSector * TexCache::SECTOR_BYTES;
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    static uint8_t full[64 * 1024];
    size_t fullBytes = ReadFile(full, sizeof(full));
    CHECK(fullBytes >= tableBytes && tableBytes > 0);

    // Simulated interrupted Create(): valid table size without committed header at offset 0.
    static uint8_t partial[64 * 1024];
    memcpy(partial, full, fullBytes);
    memset(partial, 0, TexCache::HEADER_BYTES);
    WriteFile(partial, (size_t)tableBytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_MAGIC);
    // Partial header bytes committed before crash.
    for (size_t prefix = 1; prefix < TexCache::HEADER_BYTES; prefix++) {
        memcpy(partial, full, prefix);
        memset(partial + prefix, 0, TexCache::HEADER_BYTES - prefix);
        WriteFile(partial, (size_t)tableBytes);
        int openStatus = OpenReason();
        CHECK(openStatus == GeoCache::REASON_MAGIC || openStatus == GeoCache::REASON_HEADER_CHECKSUM);
    }

    // Truncated at any byte before end of slot table fails Open and triggers rebuild.
    for (size_t cut = 0; cut < tableBytes; cut += (cut < 160 ? 1 : 67)) {
        WriteFile(full, cut);
        int openStatus = OpenReason();
        CHECK(openStatus != GeoCache::REASON_OK);
    }
    WriteFile(full, tableBytes - 1);
    CHECK_REASON(OpenReason(), GeoCache::REASON_TRUNCATED);
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(rebuilt);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    // Corrupt section table triggers rebuild cleanly.
    memcpy(partial, full, fullBytes);
    partial[TexCache::SECTOR_BYTES + 12] ^= 0x80;
    WriteFile(partial, fullBytes);
    CHECK_REASON(OpenReason(), GeoCache::REASON_SECTION_CHECKSUM);
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(rebuilt);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    // Changed archive directory triggers rebuild; ReadSlots detects one bad slot cleanly.
    WriteFile(full, fullBytes);
    Directory changed;
    MakeDirectory(&changed);
    AddEntry(&changed, "lae_extra.dff", 200, 4);
    GeoCache::Archive nextArchives[1] = {
        {ARCHIVE, changed.bytes, changed.size},
    };
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, nextArchives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(rebuilt);
    CHECK(cache.sections[0].slotCount == 5);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    // Batch ReadSlots reports per-slot checksum status alongside valid slots.
    memcpy(partial, full, fullBytes);
    partial[2 * TexCache::SECTOR_BYTES + 2 * TexCache::SLOT_BYTES + 10] ^= 0x20;
    WriteFile(partial, fullBytes);
    file = fopen(CACHE_PATH, "rb");
    CHECK(file != NULL);
    CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
    TexCache::PackSlot slots[4];
    int statuses[4];
    CHECK_REASON(GeoCache::ReadSlots(file, cache, 0, 0, 4, slots, statuses), GeoCache::REASON_OK);
    CHECK(statuses[0] == GeoCache::REASON_OK && slots[0].state == TexCache::SLOT_CONVERTED);
    CHECK(statuses[1] == GeoCache::REASON_OK && slots[1].state == TexCache::SLOT_EMPTY);
    CHECK(statuses[2] == GeoCache::REASON_SLOT_CHECKSUM);
    CHECK(statuses[3] == GeoCache::REASON_OK && slots[3].state == TexCache::SLOT_EMPTY);
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
}

void TestInterruptedAppendByteByByte()
{
    static uint8_t baseImage[64 * 1024];
    static uint8_t sectorBuf[TexCache::SECTOR_BYTES];
    static uint8_t workImage[64 * 1024];
    size_t baseBytes = MakeCache(baseImage, sizeof(baseImage));
    CHECK(baseBytes > 0 && baseBytes + TexCache::SECTOR_BYTES <= sizeof(workImage));

    Model tree;
    MakeModel(&tree, 9);
    TexCache::Buffer entry;
    CHECK(Build(tree, &entry));
    uint32_t entryBytes = (uint32_t)entry.Size();
    CHECK(entryBytes > 0 && entryBytes < TexCache::SECTOR_BYTES);
    memset(sectorBuf, 0, sizeof(sectorBuf));
    memcpy(sectorBuf, entry.Data(), entryBytes);

    // Phase 1 interrupted at every byte offset of entry payload + padding before slot commit.
    for (size_t cut = 1; cut <= TexCache::SECTOR_BYTES; cut++) {
        if (cut > entryBytes + 4 && cut < TexCache::SECTOR_BYTES - 4)
            continue;
        memcpy(workImage, baseImage, baseBytes);
        memcpy(workImage + baseBytes, sectorBuf, cut);
        WriteFile(workImage, baseBytes + cut);

        CHECK_REASON(OpenReason(), GeoCache::REASON_OK);
        TexCache::Buffer check;
        CHECK_REASON(LookupReason(0, "lae_road01.dff", 100, 12, &check), GeoCache::REASON_OK);
        CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &check), GeoCache::REASON_OK);
        CHECK_REASON(LookupReason(3, "lae_tree.dff", 182, 5, &check), GeoCache::REASON_EMPTY);

        // Next append must skip torn trailing bytes and commit cleanly.
        FILE *file = fopen(CACHE_PATH, "r+b");
        GeoCache::Cache cache;
        GeoCache::Init(&cache);
        CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
        CHECK(cache.appendSector == baseBytes / TexCache::SECTOR_BYTES + 1);
        CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 3, "lae_tree.dff", 182, 5, entry.Data(), entryBytes),
                     GeoCache::REASON_OK);
        GeoCache::Release(&cache);
        if (file)
            fclose(file);
        CHECK_REASON(LookupReason(3, "lae_tree.dff", 182, 5, &check), GeoCache::REASON_OK);
    }

    // Produce committed image with entry 3 present to capture completed slot 3 bytes.
    static uint8_t committedImage[64 * 1024];
    WriteFile(baseImage, baseBytes);
    FILE *file = fopen(CACHE_PATH, "r+b");
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 3, "lae_tree.dff", 182, 5, entry.Data(), entryBytes),
                 GeoCache::REASON_OK);
    uint64_t slot3Offset = (uint64_t)cache.header.slotTableSector * TexCache::SECTOR_BYTES + 3 * TexCache::SLOT_BYTES;
    GeoCache::Release(&cache);
    if (file)
        fclose(file);
    size_t committedBytes = ReadFile(committedImage, sizeof(committedImage));
    CHECK(committedBytes == baseBytes + TexCache::SECTOR_BYTES);

    // Phase 2 interrupted mid-64-byte slot record overwrite at every prefix length 1..63.
    for (size_t prefix = 1; prefix < TexCache::SLOT_BYTES; prefix++) {
        memcpy(workImage, baseImage, baseBytes);
        memcpy(workImage + baseBytes, sectorBuf, TexCache::SECTOR_BYTES);
        memcpy(workImage + slot3Offset, committedImage + slot3Offset, prefix);
        WriteFile(workImage, baseBytes + TexCache::SECTOR_BYTES);

        CHECK_REASON(OpenReason(), GeoCache::REASON_OK);
        TexCache::Buffer check;
        CHECK_REASON(LookupReason(0, "lae_road01.dff", 100, 12, &check), GeoCache::REASON_OK);
        CHECK_REASON(LookupReason(2, "LAEbuild2.dff", 152, 30, &check), GeoCache::REASON_OK);
        int slotReason = LookupReason(3, "lae_tree.dff", 182, 5, &check);
        CHECK(slotReason == GeoCache::REASON_SLOT_CHECKSUM || slotReason == GeoCache::REASON_EMPTY);
        if (slotReason == GeoCache::REASON_SLOT_CHECKSUM) {
            // Re-appending repairs torn slot cleanly without touching prior entries.
            file = fopen(CACHE_PATH, "r+b");
            GeoCache::Init(&cache);
            CHECK_REASON(GeoCache::Open(file, &cache), GeoCache::REASON_OK);
            CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, 3, "lae_tree.dff", 182, 5, entry.Data(), entryBytes),
                         GeoCache::REASON_OK);
            GeoCache::Release(&cache);
            if (file)
                fclose(file);
            CHECK_REASON(LookupReason(3, "lae_tree.dff", 182, 5, &check), GeoCache::REASON_OK);
        }
    }
}

void TestEffectRecords()
{
    GeoCache::EffectRecord records[11];
    memset(records, 0, sizeof(records));

    records[0].pos[0] = 1.0f;
    records[0].pos[1] = -2.5f;
    records[0].pos[2] = 4.25f;
    records[0].type = GeoCache::EFFECT_LIGHT;
    records[0].attr.light.color[0] = 255;
    records[0].attr.light.color[1] = 200;
    records[0].attr.light.color[2] = 100;
    records[0].attr.light.color[3] = 255;
    records[0].attr.light.lodDistance = 120.0f;
    records[0].attr.light.size = 1.5f;
    records[0].attr.light.coronaSize = 0.8f;
    records[0].attr.light.shadowSize = 3.0f;
    records[0].attr.light.flags = 0x1041;
    records[0].attr.light.flashiness = 2;
    records[0].attr.light.reflectionType = 1;
    records[0].attr.light.lensFlareType = 3;
    records[0].attr.light.shadowAlpha = 180;
    records[0].attr.light.shadowDepth = 40;
    records[0].attr.light.lightDirX = -120;
    records[0].attr.light.lightDirY = 64;
    records[0].attr.light.lightDirZ = 100;
    strcpy(records[0].attr.light.coronaTex, "coronastar");
    strcpy(records[0].attr.light.shadowTex, "shad_exp");

    records[1].pos[0] = 3.0f;
    records[1].type = GeoCache::EFFECT_PARTICLE;
    strcpy(records[1].attr.particle.name, "fire_large");

    records[2].pos[1] = 2.0f;
    records[2].type = GeoCache::EFFECT_PEDQUEUE;
    records[2].attr.pedQueue.queueDir[0] = 1.0f;
    records[2].attr.pedQueue.useDir[1] = -1.0f;
    records[2].attr.pedQueue.forwardDir[2] = 0.5f;
    records[2].attr.pedQueue.queueType = 2;
    records[2].attr.pedQueue.interest = 75;
    records[2].attr.pedQueue.lookAt = 1;
    records[2].attr.pedQueue.flags = 0x0a;
    memcpy(records[2].attr.pedQueue.scriptName, "SHOPKEEP", 8);

    records[3].pos[2] = 9.0f;
    records[3].type = GeoCache::EFFECT_SUNGLARE;

    records[4].type = GeoCache::EFFECT_INTERIOR;
    records[4].attr.interior.interiorType = 3;
    records[4].attr.interior.group = -2;
    records[4].attr.interior.width = 12;
    records[4].attr.interior.depth = 16;
    records[4].attr.interior.height = 4;
    records[4].attr.interior.door = -1;
    records[4].attr.interior.noGoLeft[0] = -4;
    records[4].attr.interior.noGoBottom[1] = 5;
    records[4].attr.interior.noGoWidth[2] = 6;
    records[4].attr.interior.noGoDepth[0] = 7;
    records[4].attr.interior.seed = 42;
    records[4].attr.interior.status = 1;
    records[4].attr.interior.rot = 1.5f;

    records[5].type = GeoCache::EFFECT_ENTRYEXIT;
    records[5].attr.entryExit.prot = 90.0f;
    records[5].attr.entryExit.wx = 4.0f;
    records[5].attr.entryExit.wy = 5.0f;
    records[5].attr.entryExit.spawnx = 1.0f;
    records[5].attr.entryExit.spawny = 2.0f;
    records[5].attr.entryExit.spawnz = 3.0f;
    records[5].attr.entryExit.spawnrot = 180.0f;
    records[5].attr.entryExit.areacode = -3;
    records[5].attr.entryExit.flags = 0x15;
    records[5].attr.entryExit.extracol = 8;
    memcpy(records[5].attr.entryExit.title, "LASTRIP1", 8);
    records[5].attr.entryExit.openTime = 6;
    records[5].attr.entryExit.shutTime = 22;
    records[5].attr.entryExit.extraFlags = 3;

    records[6].type = GeoCache::EFFECT_ROADSIGN;
    records[6].attr.roadsign.width = 2.5f;
    records[6].attr.roadsign.height = 1.25f;
    records[6].attr.roadsign.rotZ = 0.75f;
    records[6].attr.roadsign.flags = 0x15;
    records[6].attr.roadsign.hasText = 1;
    memset(records[6].attr.roadsign.text, 'A', 64);

    records[7].type = GeoCache::EFFECT_ROADSIGN;
    records[7].attr.roadsign.width = 1.0f;
    records[7].attr.roadsign.hasText = 0;

    records[8].type = GeoCache::EFFECT_TRIGGERPOINT;
    records[8].attr.triggerPoint.index = -42;

    records[9].type = GeoCache::EFFECT_COVERPOINT;
    records[9].attr.coverPoint.dirX = -0.6f;
    records[9].attr.coverPoint.dirY = 0.8f;
    records[9].attr.coverPoint.usage = -1;

    records[10].type = GeoCache::EFFECT_ESCALATOR;
    records[10].attr.escalator.coors1[0] = 10.0f;
    records[10].attr.escalator.coors2[1] = 20.0f;
    records[10].attr.escalator.coors3[2] = 30.0f;
    records[10].attr.escalator.goingUp = 1;

    static uint8_t blob[11 * GeoCache::EFFECT_RECORD_BYTES];
    for (uint32_t i = 0; i < 11; i++)
        CHECK(GeoCache::WriteEffect(records[i], blob + i * GeoCache::EFFECT_RECORD_BYTES));

    GeoCache::EffectRecord bad;
    memset(&bad, 0, sizeof(bad));
    bad.type = 2;
    uint8_t dummy[GeoCache::EFFECT_RECORD_BYTES];
    CHECK(!GeoCache::WriteEffect(bad, dummy));
    CHECK(!GeoCache::WriteEffect(records[0], NULL));

    Model model;
    MakeModel(&model, 7);
    TexCache::Buffer entry;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, blob, sizeof(blob), 11, model.vertices, model.indices,
                                      &entry),
                 GeoCache::REASON_OK);
    GeoCache::EntryView view;
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_OK);
    CHECK(view.effectCount == 11 && view.effectBytes == sizeof(blob));

    for (uint32_t i = 0; i < 11; i++) {
        GeoCache::EffectRecord out;
        CHECK_REASON(GeoCache::ReadEffect(view, i, &out), GeoCache::REASON_OK);
        CHECK(memcmp(&out, &records[i], sizeof(out.pos) + sizeof(out.type)) == 0);
        if (records[i].type == GeoCache::EFFECT_LIGHT) {
            CHECK(memcmp(out.attr.light.color, records[i].attr.light.color, 4) == 0);
            CHECK(out.attr.light.lodDistance == records[i].attr.light.lodDistance);
            CHECK(out.attr.light.flags == records[i].attr.light.flags);
            CHECK(out.attr.light.lightDirX == records[i].attr.light.lightDirX);
            CHECK(out.attr.light.lightDirZ == records[i].attr.light.lightDirZ);
            CHECK(strcmp(out.attr.light.coronaTex, "coronastar") == 0);
            CHECK(strcmp(out.attr.light.shadowTex, "shad_exp") == 0);
        } else if (records[i].type == GeoCache::EFFECT_PARTICLE) {
            CHECK(strcmp(out.attr.particle.name, "fire_large") == 0);
        } else if (records[i].type == GeoCache::EFFECT_PEDQUEUE) {
            CHECK(memcmp(out.attr.pedQueue.scriptName, "SHOPKEEP", 8) == 0);
            CHECK(out.attr.pedQueue.interest == 75);
        } else if (records[i].type == GeoCache::EFFECT_INTERIOR) {
            CHECK(out.attr.interior.group == -2 && out.attr.interior.noGoLeft[0] == -4);
        } else if (records[i].type == GeoCache::EFFECT_ENTRYEXIT) {
            CHECK(out.attr.entryExit.areacode == -3);
            CHECK(memcmp(out.attr.entryExit.title, "LASTRIP1", 8) == 0);
        } else if (records[i].type == GeoCache::EFFECT_ROADSIGN) {
            CHECK(out.attr.roadsign.hasText == records[i].attr.roadsign.hasText);
            if (out.attr.roadsign.hasText)
                CHECK(memcmp(out.attr.roadsign.text, records[i].attr.roadsign.text, 64) == 0);
        } else if (records[i].type == GeoCache::EFFECT_TRIGGERPOINT) {
            CHECK(out.attr.triggerPoint.index == -42);
        } else if (records[i].type == GeoCache::EFFECT_COVERPOINT) {
            CHECK(out.attr.coverPoint.usage == -1);
        } else if (records[i].type == GeoCache::EFFECT_ESCALATOR) {
            CHECK(out.attr.escalator.goingUp == 1 && out.attr.escalator.coors3[2] == 30.0f);
        }
    }

    GeoCache::EffectRecord extra;
    CHECK_REASON(GeoCache::ReadEffect(view, 11, &extra), GeoCache::REASON_RANGE);
    TexCache::Buffer shortEntry;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, blob, 20, 1, model.vertices, model.indices,
                                      &shortEntry),
                 GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::ParseEntry(shortEntry.Data(), (uint32_t)shortEntry.Size(), &view), GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::ReadEffect(view, 0, &extra), GeoCache::REASON_ENTRY_FORMAT);
}

void TestPayloadCorruptionAndValidation()
{
    Model model;
    MakeModel(&model, 9);
    TexCache::Buffer entry;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, NULL, 0, 0, model.vertices, model.indices, &entry),
                 GeoCache::REASON_OK);
    uint32_t size = (uint32_t)entry.Size();
    uint32_t expectedCrc = TexCache::Crc32(0, entry.Data(), size);

    // Flipping a single payload byte must fail CRC verification before parsing.
    std::vector<uint8_t> tampered(entry.Data(), entry.Data() + size);
    tampered[size - 1] ^= 0x01u;
    CHECK(TexCache::Crc32(0, &tampered[0], size) != expectedCrc);

    // Corrupting the GEO1 magic tag must fail ParseEntry cleanly.
    memcpy(&tampered[0], entry.Data(), size);
    tampered[0] = 'X';
    GeoCache::EntryView view;
    CHECK(GeoCache::ParseEntry(&tampered[0], size, &view) != GeoCache::REASON_OK);

    // Truncated entry buffers must fail without reading past buffer bounds.
    CHECK(GeoCache::ParseEntry(entry.Data(), size - 1, &view) != GeoCache::REASON_OK);
    CHECK(GeoCache::ParseEntry(entry.Data(), GeoCache::ENTRY_HEADER_BYTES - 1, &view) != GeoCache::REASON_OK);

    // Corrupt effect record blob smaller than effectCount * EFFECT_RECORD_BYTES must fail.
    uint8_t shortEffect[8] = {0};
    TexCache::Buffer badEffects;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, shortEffect, sizeof(shortEffect), 1, model.vertices,
                                      model.indices, &badEffects),
                 GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::ParseEntry(badEffects.Data(), (uint32_t)badEffects.Size(), &view), GeoCache::REASON_OK);
    GeoCache::EffectRecord rec;
    CHECK_REASON(GeoCache::ReadEffect(view, 0, &rec), GeoCache::REASON_ENTRY_FORMAT);

    // Triangle fan encodes cleanly while unknown primitive bytes are rejected on build and parse.
    model.groups[0].primitive = GeoCache::PRIMITIVE_TRIANGLE_FAN;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, NULL, 0, 0, model.vertices, model.indices, &entry),
                 GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::ParseEntry(entry.Data(), (uint32_t)entry.Size(), &view), GeoCache::REASON_OK);
    memcpy(&tampered[0], entry.Data(), (uint32_t)entry.Size());
    tampered[GeoCache::ENTRY_HEADER_BYTES + 8] = GeoCache::PRIMITIVE_TRIANGLE_FAN + 1;
    CHECK_REASON(GeoCache::ParseEntry(&tampered[0], (uint32_t)entry.Size(), &view), GeoCache::REASON_ENTRY_FORMAT);
    model.groups[0].primitive = GeoCache::PRIMITIVE_TRIANGLE_FAN + 1;
    CHECK_REASON(GeoCache::BuildEntry(model.info, model.groups, 2, NULL, 0, 0, model.vertices, model.indices, &entry),
                 GeoCache::REASON_ENTRY_FORMAT);
}

struct MockStreamingInfo {
    int32_t image;
    int16_t next;
    int32_t GetCdImage() const { return image; }
    int16_t GetNextModelOnCd() const { return next; }
    void SetNextModelOnCd(int16_t n) { next = n; }
};

void TestUnlinkCrossArchiveChains()
{
    MockStreamingInfo infos[6] = {
        {0, 1},   // 0 -> 1 crosses 0 -> 6 (must unlink)
        {6, 2},   // 1 -> 2 crosses 6 -> 0 (must unlink)
        {0, 3},   // 2 -> 3 stays in archive 0 (keep)
        {0, -1},  // terminal
        {6, 5},   // 4 -> 5 stays in archive 6 (keep)
        {6, 99},  // out of range successor stays untouched safely
    };

    PortGeoCacheUnlinkCrossArchiveChains(infos, 6);
    CHECK(infos[0].GetNextModelOnCd() == -1);
    CHECK(infos[1].GetNextModelOnCd() == -1);
    CHECK(infos[2].GetNextModelOnCd() == 3);
    CHECK(infos[3].GetNextModelOnCd() == -1);
    CHECK(infos[4].GetNextModelOnCd() == 5);
    CHECK(infos[5].GetNextModelOnCd() == 99);
}

PortGeoCacheWriteEntry MakeRingMeta(int modelIndex, uint32_t dirEntryIndex, uint32_t sector, uint32_t sectors)
{
    PortGeoCacheWriteEntry meta;
    memset(&meta, 0, sizeof(meta));
    meta.modelIndex = modelIndex;
    meta.section = 0;
    meta.dirEntryIndex = dirEntryIndex;
    snprintf(meta.name, sizeof(meta.name), "m_%d.dff", modelIndex);
    meta.sector = sector;
    meta.sectors = sectors;
    return meta;
}

void FillPattern(std::vector<uint8_t> *out, uint32_t length, uint32_t seed)
{
    out->resize(length);
    for (uint32_t i = 0; i < length; i++)
        (*out)[i] = (uint8_t)((seed * 37u + i * 13u + 5u) & 0xffu);
}

struct RingRefItem {
    int modelIndex;
    std::vector<uint8_t> bytes;
};

void TestWriteRingWraparoundFullAndInFlight()
{
    uint8_t storage[1024];
    PortGeoCacheWriteRing ring;
    ring.Init(NULL, sizeof(storage));
    CHECK(ring.Capacity() == 0u && ring.Count() == 0u);

    std::vector<uint8_t> buf;
    FillPattern(&buf, 300u, 1u);
    CHECK(!ring.Push(MakeRingMeta(1, 10u, 100u, 2u), &buf[0], 300u));

    ring.Init(storage, sizeof(storage));
    CHECK(ring.Capacity() == sizeof(storage) && ring.Count() == 0u && ring.UsedBytes() == 0u);
    CHECK(!ring.Push(MakeRingMeta(1, 10u, 100u, 2u), NULL, 32u));
    CHECK(!ring.Push(MakeRingMeta(1, 10u, 100u, 2u), &buf[0], 0u));
    std::vector<uint8_t> oversized;
    FillPattern(&oversized, 1025u, 99u);
    CHECK(!ring.Push(MakeRingMeta(99, 10u, 100u, 2u), &oversized[0], 1025u));
    CHECK(!ring.BeginConsume(NULL, NULL));
    CHECK(!ring.FinishConsume());

    // Push three contiguous 300-byte entries leaving 124 bytes at the tail.
    std::vector<uint8_t> p1, p2, p3, p4, p5, p6, p7;
    FillPattern(&p1, 300u, 1u);
    FillPattern(&p2, 300u, 2u);
    FillPattern(&p3, 300u, 3u);
    CHECK(ring.Push(MakeRingMeta(1, 1u, 10u, 1u), &p1[0], 300u));
    CHECK(ring.Push(MakeRingMeta(2, 2u, 20u, 2u), &p2[0], 300u));
    CHECK(ring.Push(MakeRingMeta(3, 3u, 30u, 3u), &p3[0], 300u));
    CHECK(ring.Count() == 3u && ring.UsedBytes() == 900u);

    // Reject a 200-byte entry when neither tail nor front has space.
    FillPattern(&p4, 250u, 4u);
    CHECK(!ring.Push(MakeRingMeta(4, 4u, 40u, 4u), &p4[0], 200u));

    // BeginConsume must keep the in-flight span reserved until FinishConsume runs.
    PortGeoCacheWriteEntry got;
    const uint8_t *gotPtr = NULL;
    CHECK(ring.BeginConsume(&got, &gotPtr));
    CHECK(ring.InFlight() && got.modelIndex == 1 && got.offset == 0u && got.length == 300u);
    CHECK(!ring.BeginConsume(&got, &gotPtr));
    CHECK(!ring.Push(MakeRingMeta(4, 4u, 40u, 4u), &p4[0], 200u));
    CHECK(memcmp(gotPtr, &p1[0], 300u) == 0);
    CHECK(ring.FinishConsume());
    CHECK(!ring.InFlight() && ring.Count() == 2u && ring.UsedBytes() == 600u);

    // With [0, 300) free and 124 bytes at tail, a 250-byte entry wraps to offset 0.
    CHECK(ring.Push(MakeRingMeta(4, 4u, 40u, 4u), &p4[0], 250u));
    CHECK(ring.Count() == 3u && ring.UsedBytes() == 850u);

    // Fill the remaining 50 bytes before oldest offset 300, then confirm full rejection.
    FillPattern(&p5, 50u, 5u);
    CHECK(ring.Push(MakeRingMeta(5, 5u, 50u, 5u), &p5[0], 50u));
    CHECK(ring.Count() == 4u && ring.UsedBytes() == 900u);
    CHECK(!ring.Push(MakeRingMeta(6, 6u, 60u, 6u), &p5[0], 1u));

    // Consume entry 2 at [300, 600) and verify a 300-byte entry reuses that exact span.
    CHECK(ring.BeginConsume(&got, &gotPtr));
    CHECK(got.modelIndex == 2 && got.offset == 300u && got.length == 300u);
    CHECK(memcmp(gotPtr, &p2[0], 300u) == 0);
    CHECK(!ring.Push(MakeRingMeta(6, 6u, 60u, 6u), &p5[0], 1u));
    CHECK(ring.FinishConsume());
    FillPattern(&p6, 300u, 6u);
    CHECK(ring.Push(MakeRingMeta(6, 6u, 60u, 6u), &p6[0], 300u));
    CHECK(!ring.Push(MakeRingMeta(7, 7u, 70u, 7u), &p5[0], 1u));

    // Consuming entry 3 crosses the wrap boundary back to offset 0 and reopens tail space.
    CHECK(ring.BeginConsume(&got, &gotPtr));
    CHECK(got.modelIndex == 3 && got.offset == 600u && got.length == 300u);
    CHECK(memcmp(gotPtr, &p3[0], 300u) == 0);
    CHECK(ring.FinishConsume());
    FillPattern(&p7, 424u, 7u);
    CHECK(ring.Push(MakeRingMeta(7, 7u, 70u, 7u), &p7[0], 424u));
    CHECK(ring.UsedBytes() == 1024u);

    // Drain entries 4..7 in FIFO order and verify every byte and metadata field.
    const std::vector<uint8_t> *expectedPayloads[4] = {&p4, &p5, &p6, &p7};
    const int expectedModels[4] = {4, 5, 6, 7};
    const uint32_t expectedOffsets[4] = {0u, 250u, 300u, 600u};
    for (int i = 0; i < 4; i++) {
        CHECK(ring.BeginConsume(&got, &gotPtr));
        CHECK(got.modelIndex == expectedModels[i] && got.offset == expectedOffsets[i] &&
              got.length == (uint32_t)expectedPayloads[i]->size());
        CHECK(memcmp(gotPtr, &(*expectedPayloads[i])[0], expectedPayloads[i]->size()) == 0);
        CHECK(ring.FinishConsume());
    }
    CHECK(ring.Count() == 0u && ring.UsedBytes() == 0u);

    // Empty ring resets write cursor to 0 so a full-capacity payload fits cleanly.
    std::vector<uint8_t> full;
    FillPattern(&full, 1024u, 11u);
    CHECK(ring.Push(MakeRingMeta(11, 11u, 110u, 11u), &full[0], 1024u));
    CHECK(ring.BeginConsume(&got, &gotPtr));
    CHECK(got.offset == 0u && got.length == 1024u && memcmp(gotPtr, &full[0], 1024u) == 0);
    CHECK(ring.FinishConsume());

    // Enforcing the 256-slot limit drops extra tiny entries even with free byte space.
    uint8_t tiny[2] = {0xaa, 0x55};
    for (uint32_t i = 0; i < PORT_GEOCACHE_QUEUE_CAPACITY; i++)
        CHECK(ring.Push(MakeRingMeta((int)i, i, i, 1u), tiny, sizeof(tiny)));
    CHECK(!ring.Push(MakeRingMeta(999, 999u, 999u, 1u), tiny, sizeof(tiny)));
    CHECK(ring.BeginConsume(&got, &gotPtr) && ring.FinishConsume());
    CHECK(ring.Push(MakeRingMeta(999, 999u, 999u, 1u), tiny, sizeof(tiny)));
    ring.Reset();
    CHECK(ring.Count() == 0u && ring.UsedBytes() == 0u);

    // Stress repeated wraparounds against a reference FIFO to confirm byte-for-byte integrity.
    std::deque<RingRefItem> ref;
    uint32_t rng = 0x12345678u;
    for (int step = 0; step < 2000; step++) {
        rng = rng * 1664525u + 1013904223u;
        bool tryPush = ref.empty() || ((rng >> 24) & 3u) != 0u;
        if (tryPush) {
            uint32_t len = 1u + ((rng >> 8) % 380u);
            RingRefItem item;
            item.modelIndex = step;
            FillPattern(&item.bytes, len, (uint32_t)step);
            if (ring.Push(MakeRingMeta(step, (uint32_t)step, (uint32_t)step, 1u), &item.bytes[0], len))
                ref.push_back(item);
        }
        if (!ref.empty() && (((rng >> 28) & 1u) != 0u || ring.Count() > 4u)) {
            CHECK(ring.BeginConsume(&got, &gotPtr));
            CHECK(got.modelIndex == ref.front().modelIndex);
            CHECK(got.length == (uint32_t)ref.front().bytes.size());
            CHECK(memcmp(gotPtr, &ref.front().bytes[0], ref.front().bytes.size()) == 0);
            CHECK(ring.FinishConsume());
            ref.pop_front();
        }
    }
    while (!ref.empty()) {
        CHECK(ring.BeginConsume(&got, &gotPtr));
        CHECK(got.modelIndex == ref.front().modelIndex);
        CHECK(got.length == (uint32_t)ref.front().bytes.size());
        CHECK(memcmp(gotPtr, &ref.front().bytes[0], ref.front().bytes.size()) == 0);
        CHECK(ring.FinishConsume());
        ref.pop_front();
    }
    CHECK(ring.Count() == 0u && ring.UsedBytes() == 0u);
}

void TestCapturePauseGating()
{
    CHECK(PortGeoCacheCaptureAllowed(true, true, false, false, false));
    CHECK(!PortGeoCacheCaptureAllowed(true, true, true, false, false));
    CHECK(!PortGeoCacheCaptureAllowed(false, true, false, false, false));
    CHECK(!PortGeoCacheCaptureAllowed(true, false, false, false, false));
    CHECK(!PortGeoCacheCaptureAllowed(true, true, false, true, false));
    CHECK(!PortGeoCacheCaptureAllowed(true, true, false, false, true));
}

void TestBulkSlotScanAndUnbufferedOpen()
{
    const uint32_t TOTAL_SLOTS = 2600;
    std::vector<uint8_t> dir(8 + TOTAL_SLOTS * 32, 0);
    memcpy(&dir[0], "VER2", 4);
    TexCache::Write32(&dir[0] + 4, TOTAL_SLOTS);
    for (uint32_t i = 0; i < TOTAL_SLOTS; i++) {
        uint8_t *entry = &dir[0] + 8 + i * 32;
        TexCache::Write32(entry, 100u + i * 4u);
        TexCache::Write16(entry + 4, (uint16_t)(1u + (i % 7u)));
        char name[24];
        snprintf(name, sizeof(name), "bulk_%04u.dff", (unsigned)i);
        strncpy((char *)entry + 8, name, 23);
    }

    GeoCache::Archive archives[1] = {
        {ARCHIVE, &dir[0], (uint32_t)dir.size()},
    };
    remove(CACHE_PATH);

    FILE *file = NULL;
    bool rebuilt = false;
    GeoCache::Cache cache;
    GeoCache::Init(&cache);
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(rebuilt);
    CHECK(file != NULL);
    CHECK(cache.header.slotCount == TOTAL_SLOTS);

    const uint32_t writtenIndices[] = {0u, 63u, 64u, 2047u, 2048u, 2599u};
    const uint32_t writtenCount = (uint32_t)(sizeof(writtenIndices) / sizeof(writtenIndices[0]));
    for (uint32_t w = 0; w < writtenCount; w++) {
        uint32_t idx = writtenIndices[w];
        Model model;
        MakeModel(&model, (int)(w + 1));
        TexCache::Buffer entry;
        CHECK(Build(model, &entry));
        char name[24];
        snprintf(name, sizeof(name), "bulk_%04u.dff", (unsigned)idx);
        CHECK_REASON(GeoCache::AppendEntry(file, &cache, 0, idx, name, 100u + idx * 4u, 1u + (idx % 7u),
                                           entry.Data(), (uint32_t)entry.Size()),
                     GeoCache::REASON_OK);
    }
    GeoCache::Release(&cache);
    if (file)
        fclose(file);

    // Reopen through OpenOrCreate (unbuffered) and scan all 2600 slots across chunk boundaries.
    rebuilt = true;
    CHECK_REASON(GeoCache::OpenOrCreate(CACHE_PATH, archives, 1, TexCache::GENERATOR_CONSOLE, &cache, &file, &rebuilt),
                 GeoCache::REASON_OK);
    CHECK(!rebuilt);
    CHECK(file != NULL);

    std::vector<TexCache::PackSlot> slots(TOTAL_SLOTS);
    std::vector<int> statuses(TOTAL_SLOTS, -1);
    CHECK_REASON(GeoCache::ReadSlots(file, cache, 0, 0, 0, NULL, NULL), GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::ReadSlots(file, cache, 0, 0, TOTAL_SLOTS, &slots[0], &statuses[0]), GeoCache::REASON_OK);

    for (uint32_t i = 0; i < TOTAL_SLOTS; i++) {
        CHECK(statuses[i] == GeoCache::REASON_OK);
        bool expectWritten = false;
        for (uint32_t w = 0; w < writtenCount; w++) {
            if (writtenIndices[w] == i)
                expectWritten = true;
        }
        char expectedName[24];
        snprintf(expectedName, sizeof(expectedName), "bulk_%04u.dff", (unsigned)i);
        int checkReason = GeoCache::CheckSlot(slots[i], expectedName, 100u + i * 4u, 1u + (i % 7u));
        if (expectWritten) {
            CHECK(slots[i].state == TexCache::SLOT_CONVERTED);
            CHECK_REASON(checkReason, GeoCache::REASON_OK);
        } else {
            CHECK(slots[i].state == TexCache::SLOT_EMPTY);
            CHECK_REASON(checkReason, GeoCache::REASON_EMPTY);
        }
    }

    // Read a slice straddling the 2048-slot bulk boundary and confirm lookup integrity.
    TexCache::PackSlot sliceSlots[20];
    int sliceStatuses[20];
    CHECK_REASON(GeoCache::ReadSlots(file, cache, 0, 2040, 20, sliceSlots, sliceStatuses), GeoCache::REASON_OK);
    CHECK(sliceStatuses[7] == GeoCache::REASON_OK && sliceSlots[7].state == TexCache::SLOT_CONVERTED);
    CHECK(sliceStatuses[8] == GeoCache::REASON_OK && sliceSlots[8].state == TexCache::SLOT_CONVERTED);
    CHECK(sliceStatuses[9] == GeoCache::REASON_OK && sliceSlots[9].state == TexCache::SLOT_EMPTY);

    TexCache::Buffer lookedUp;
    CHECK_REASON(GeoCache::Lookup(file, cache, ARCHIVE, 2047u, "bulk_2047.dff", 100u + 2047u * 4u, 1u + (2047u % 7u),
                                  &lookedUp),
                 GeoCache::REASON_OK);
    CHECK_REASON(GeoCache::Lookup(file, cache, ARCHIVE, 2599u, "bulk_2599.dff", 100u + 2599u * 4u, 1u + (2599u % 7u),
                                  &lookedUp),
                 GeoCache::REASON_OK);

    // Flip one byte inside slot 2048 and confirm bulk ReadSlots isolates that checksum error.
    uint64_t badSlotOffset = (uint64_t)cache.header.slotTableSector * TexCache::SECTOR_BYTES +
                             (uint64_t)2048u * TexCache::SLOT_BYTES + 12u;
    CHECK(fseek(file, (long)badSlotOffset, SEEK_SET) == 0);
    uint8_t byte = 0;
    CHECK(fread(&byte, 1, 1, file) == 1);
    byte ^= 0x40u;
    CHECK(fseek(file, (long)badSlotOffset, SEEK_SET) == 0);
    CHECK(fwrite(&byte, 1, 1, file) == 1);
    CHECK(fflush(file) == 0);

    CHECK_REASON(GeoCache::ReadSlots(file, cache, 0, 0, TOTAL_SLOTS, &slots[0], &statuses[0]), GeoCache::REASON_OK);
    CHECK(statuses[2047] == GeoCache::REASON_OK && slots[2047].state == TexCache::SLOT_CONVERTED);
    CHECK(statuses[2048] == GeoCache::REASON_SLOT_CHECKSUM);
    CHECK(statuses[2599] == GeoCache::REASON_OK && slots[2599].state == TexCache::SLOT_CONVERTED);

    GeoCache::Release(&cache);
    if (file)
        fclose(file);
}

}  // namespace

int main()
{
    TexCache::Initialise();
    TestRoundTrip();
    TestMissing();
    TestVersions();
    TestArchiveEntries();
    TestDamagedEntries();
    TestEntryFormat();
    TestInterruptedCreateAndOpenOrCreate();
    TestInterruptedAppendByteByByte();
    TestEffectRecords();
    TestPayloadCorruptionAndValidation();
    TestUnlinkCrossArchiveChains();
    TestWriteRingWraparoundFullAndInFlight();
    TestCapturePauseGating();
    TestBulkSlotScanAndUnbufferedOpen();
    remove(CACHE_PATH);
    if (failures) {
        fprintf(stderr, "%d geocache check(s) failed\n", failures);
        return 1;
    }
    printf("geocache: all checks passed\n");
    return 0;
}
