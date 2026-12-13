// Host unit tests verifying geometry cache container writes, reads, and rejections
// - entries written, reopened and read back
// - every rejection: its reason, and no entry

#include "geocache.h"

#include <stdio.h>
#include <string.h>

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
    remove(CACHE_PATH);
    if (failures) {
        fprintf(stderr, "%d geocache check(s) failed\n", failures);
        return 1;
    }
    printf("geocache: all checks passed\n");
    return 0;
}
