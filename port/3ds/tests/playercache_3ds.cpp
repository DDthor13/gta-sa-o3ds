#include "playercache_3ds.h"

#include "colcache_3ds.h"

#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include <string>
#include <vector>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static std::string workDir;

struct SampleKey {
    uint32_t words[6];
};

static std::string Dir(const char *name)
{
    return workDir + "/" + name;
}

static std::vector<unsigned char> ReadAll(const std::string &path)
{
    std::vector<unsigned char> bytes;
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return bytes;
    int c;
    while ((c = fgetc(file)) != EOF)
        bytes.push_back((unsigned char)c);
    fclose(file);
    return bytes;
}

static void WriteAll(const std::string &path, const std::vector<unsigned char> &bytes)
{
    FILE *file = fopen(path.c_str(), "wb");
    if (!bytes.empty())
        fwrite(&bytes[0], 1, bytes.size(), file);
    fclose(file);
}

// Removes the directory's files, then it
static void Clear(const std::string &dir)
{
    DIR *listing = opendir(dir.c_str());
    if (listing) {
        struct dirent *entry;
        while ((entry = readdir(listing)) != NULL) {
            if (entry->d_name[0] != '.')
                remove((dir + "/" + entry->d_name).c_str());
        }
        closedir(listing);
    }
    rmdir(dir.c_str());
}

static int CountCaches(const std::string &dir)
{
    int count = 0;
    DIR *listing = opendir(dir.c_str());
    if (!listing)
        return 0;
    struct dirent *entry;
    while ((entry = readdir(listing)) != NULL) {
        size_t length = strlen(entry->d_name);
        if (length > 6 && strcmp(entry->d_name + length - 6, ".cache") == 0)
            count++;
    }
    closedir(listing);
    return count;
}

static std::string CachePath(const std::string &dir, const SampleKey &key)
{
    char path[256];
    PortPlayerCachePath(path, sizeof(path), dir.c_str(), &key, sizeof(key));
    return path;
}

static SampleKey MakeKey(uint32_t seed)
{
    SampleKey key;
    for (int i = 0; i < 6; i++)
        key.words[i] = seed * 7919u + (uint32_t)i;
    return key;
}

// A geometry blob and two textures
struct Sample {
    std::vector<uint8_t> geometry;
    std::vector<uint8_t> texels[2];
    PortPlayerModel model;
};

static void MakeSample(Sample &sample)
{
    sample.geometry.resize(1001);
    for (size_t i = 0; i < sample.geometry.size(); i++)
        sample.geometry[i] = (uint8_t)(i * 31 + 7);
    memset(&sample.model, 0, sizeof(sample.model));
    sample.model.geometryBytes = (uint32_t)sample.geometry.size();
    sample.model.geometry = &sample.geometry[0];
    sample.model.textureCount = 2;
    const int sides[2][2] = {{8, 4}, {4, 2}};
    const PortPlayerTexels forms[2] = {PORT_PLAYER_TEXELS_RGBA4, PORT_PLAYER_TEXELS_RGBA8};
    for (int t = 0; t < 2; t++) {
        PortPlayerTexture &texture = sample.model.textures[t];
        snprintf(texture.name, sizeof(texture.name), "%s", t ? "legs" : "torso");
        texture.width = sides[t][0];
        texture.height = sides[t][1];
        texture.depth = 32;
        texture.format = 5 + t;
        texture.filterAddressing = 0x1102u + (uint32_t)t;
        texture.texels = forms[t];
        size_t count = (size_t)texture.width * texture.height;
        texture.packedBytes = (uint32_t)PortPlayerTexelsBytes(forms[t], count);
        sample.texels[t].resize(texture.packedBytes);
        for (size_t i = 0; i < sample.texels[t].size(); i++)
            sample.texels[t][i] = (uint8_t)(i * 13 + t);
        texture.packed = &sample.texels[t][0];
    }
}

static void CheckTexels()
{
    // 4-bit values times 17 store as RGBA4
    uint8_t rgba4[4 * 4] = {0, 17, 34, 255, 255, 0, 136, 51, 68, 85, 102, 119, 238, 221, 204, 187};
    CHECK(PortPlayerTexelsChoose(rgba4, 4) == PORT_PLAYER_TEXELS_RGBA4);
    uint8_t packed[16];
    uint8_t back[16];
    PortPlayerTexelsPack(PORT_PLAYER_TEXELS_RGBA4, rgba4, 4, packed);
    PortPlayerTexelsUnpack(PORT_PLAYER_TEXELS_RGBA4, packed, 4, back);
    CHECK(memcmp(back, rgba4, sizeof(rgba4)) == 0);

    // Opaque 5-6-5 expansions store as RGB565
    uint8_t rgb565[4 * 3] = {8, 4, 8, 255, 247, 130, 255, 0, 66, 0, 255, 255};
    for (int i = 0; i < 3; i++)
        rgb565[i * 4 + 3] = 255;
    CHECK(PortPlayerTexelsChoose(rgb565, 3) == PORT_PLAYER_TEXELS_RGB565);
    PortPlayerTexelsPack(PORT_PLAYER_TEXELS_RGB565, rgb565, 3, packed);
    PortPlayerTexelsUnpack(PORT_PLAYER_TEXELS_RGB565, packed, 3, back);
    CHECK(memcmp(back, rgb565, sizeof(rgb565)) == 0);

    // Translucent 5-6-5 values keep all bytes
    uint8_t translucent[4] = {8, 4, 8, 128};
    CHECK(PortPlayerTexelsChoose(translucent, 1) == PORT_PLAYER_TEXELS_RGBA8);
    uint8_t other[8] = {1, 2, 3, 4, 200, 100, 50, 25};
    CHECK(PortPlayerTexelsChoose(other, 2) == PORT_PLAYER_TEXELS_RGBA8);
    PortPlayerTexelsPack(PORT_PLAYER_TEXELS_RGBA8, other, 2, packed);
    PortPlayerTexelsUnpack(PORT_PLAYER_TEXELS_RGBA8, packed, 2, back);
    CHECK(memcmp(back, other, sizeof(other)) == 0);

    CHECK(PortPlayerTexelsBytes(PORT_PLAYER_TEXELS_RGBA8, 10) == 40);
    CHECK(PortPlayerTexelsBytes(PORT_PLAYER_TEXELS_RGBA4, 10) == 20);
    CHECK(PortPlayerTexelsBytes(PORT_PLAYER_TEXELS_RGB565, 10) == 20);
}

static void CheckPath()
{
    // FNV-1a 64 of "a"
    CHECK(PortPlayerCacheKeyHash("a", 1) == 0xaf63dc4c8601ec8cull);
    char path[256];
    PortPlayerCachePath(path, sizeof(path), "dir", "a", 1);
    CHECK(strcmp(path, "dir/af63dc4c8601ec8c.cache") == 0);
    SampleKey a = MakeKey(1), b = MakeKey(1);
    b.words[5] ^= 1;
    CHECK(CachePath("d", a) != CachePath("d", b));
}

static void CheckRoundTrip()
{
    std::string dir = Dir("round");
    Clear(dir);
    Sample sample;
    MakeSample(sample);
    SampleKey key = MakeKey(2);
    uint32_t fileBytes = 0;
    // the writer creates its directory
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &sample.model, 8, &fileBytes));
    CHECK(fileBytes == ReadAll(CachePath(dir, key)).size());
    PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
    CHECK(loaded != NULL);
    if (!loaded)
        return;
    CHECK(loaded->geometryBytes == sample.model.geometryBytes);
    CHECK(memcmp(loaded->geometry, sample.model.geometry, loaded->geometryBytes) == 0);
    CHECK(loaded->textureCount == 2);
    for (int t = 0; t < 2; t++) {
        const PortPlayerTexture &want = sample.model.textures[t];
        const PortPlayerTexture &got = loaded->textures[t];
        CHECK(strcmp(got.name, want.name) == 0);
        CHECK(got.width == want.width && got.height == want.height && got.depth == want.depth);
        CHECK(got.format == want.format && got.filterAddressing == want.filterAddressing);
        CHECK(got.texels == want.texels && got.packedBytes == want.packedBytes);
        CHECK(memcmp(got.packed, want.packed, want.packedBytes) == 0);
    }
    PortPlayerCacheFree(loaded);

    // No textures: the build kept the dictionary's
    sample.model.textureCount = 0;
    SampleKey bare = MakeKey(3);
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &bare, sizeof(bare), &sample.model, 8, NULL));
    loaded = PortPlayerCacheLoad(dir.c_str(), &bare, sizeof(bare));
    CHECK(loaded != NULL && loaded->textureCount == 0 && loaded->geometryBytes == sample.model.geometryBytes);
    PortPlayerCacheFree(loaded);
}

static void CheckRejected()
{
    std::string dir = Dir("rejected");
    Clear(dir);
    Sample sample;
    MakeSample(sample);
    SampleKey key = MakeKey(4);
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &sample.model, 8, NULL));
    std::string path = CachePath(dir, key);
    std::vector<unsigned char> good = ReadAll(path);

    // Another key's file name: the full key decides
    SampleKey other = MakeKey(5);
    WriteAll(CachePath(dir, other), good);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &other, sizeof(other)) == NULL);
    // A key of another length
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key) - 4) == NULL);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, 4096) == NULL);

    // A changed payload byte fails the CRC
    std::vector<unsigned char> damaged = good;
    damaged[damaged.size() - 3] ^= 0x40;
    WriteAll(path, damaged);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key)) == NULL);
    // Truncated, and longer than its header says
    std::vector<unsigned char> truncated(good.begin(), good.end() - 10);
    WriteAll(path, truncated);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key)) == NULL);
    std::vector<unsigned char> longer = good;
    longer.push_back(0);
    WriteAll(path, longer);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key)) == NULL);
    // Another container version
    std::vector<unsigned char> version = good;
    version[offsetof(PortColCacheHeader, minor)] ^= 1;
    WriteAll(path, version);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key)) == NULL);
    // Another layout: format or record sizes
    std::vector<unsigned char> layout = good;
    layout[offsetof(PortColCacheHeader, layout)] ^= 1;
    WriteAll(path, layout);
    CHECK(PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key)) == NULL);
    WriteAll(path, good);
    PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
    CHECK(loaded != NULL);
    PortPlayerCacheFree(loaded);

    // Entries the writer refuses
    Sample bad;
    MakeSample(bad);
    bad.model.textures[1].packedBytes--;
    CHECK(!PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &bad.model, 8, NULL));
    MakeSample(bad);
    bad.model.textures[0].packed = NULL;
    CHECK(!PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &bad.model, 8, NULL));
    MakeSample(bad);
    bad.model.geometryBytes = 0;
    CHECK(!PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &bad.model, 8, NULL));
    MakeSample(bad);
    bad.model.textureCount = GTASA_3DS_PLAYERCACHE_TEXTURES + 1;
    CHECK(!PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &bad.model, 8, NULL));
    // the good entry is untouched
    CHECK(ReadAll(path) == good);
}

static void CheckEviction()
{
    std::string dir = Dir("evict");
    Clear(dir);
    Sample sample;
    MakeSample(sample);
    time_t base = time(NULL) - 1000;
    for (uint32_t i = 0; i < 5; i++) {
        SampleKey key = MakeKey(10 + i);
        CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &sample.model, 3, NULL));
        // distinct times, oldest first
        struct utimbuf times = {base + (time_t)i, base + (time_t)i};
        utime(CachePath(dir, key).c_str(), &times);
        CHECK(CountCaches(dir) == (int)(i < 3 ? i + 1 : 3));
    }
    for (uint32_t i = 0; i < 5; i++) {
        SampleKey key = MakeKey(10 + i);
        PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
        CHECK((loaded != NULL) == (i >= 2));
        PortPlayerCacheFree(loaded);
    }
    // The new entry stays, even when older
    SampleKey latest = MakeKey(20);
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &latest, sizeof(latest), &sample.model, 1, NULL));
    CHECK(CountCaches(dir) == 1);
    PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &latest, sizeof(latest));
    CHECK(loaded != NULL);
    PortPlayerCacheFree(loaded);
}

static void CheckNonEvictingSave()
{
    std::string dir = Dir("nonevict");
    Clear(dir);
    Sample sample;
    MakeSample(sample);
    time_t base = time(NULL) - 1000;
    const unsigned limit = 4;

    for (uint32_t i = 0; i < limit; i++) {
        SampleKey key = MakeKey(100 + i);
        CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &key, sizeof(key), &sample.model, limit, NULL));
        struct utimbuf times = {base + (time_t)i, base + (time_t)i};
        utime(CachePath(dir, key).c_str(), &times);
        CHECK(CountCaches(dir) == (int)(i + 1));
    }
    for (uint32_t i = 0; i < limit; i++) {
        SampleKey key = MakeKey(100 + i);
        PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
        CHECK(loaded != NULL);
        PortPlayerCacheFree(loaded);
    }

    // Re-saving an existing key stays within the limit and preserves all entries
    SampleKey existing = MakeKey(101);
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &existing, sizeof(existing), &sample.model, limit, NULL));
    struct utimbuf existingTimes = {base + 1, base + 1};
    utime(CachePath(dir, existing).c_str(), &existingTimes);
    CHECK(CountCaches(dir) == (int)limit);
    for (uint32_t i = 0; i < limit; i++) {
        SampleKey key = MakeKey(100 + i);
        PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
        CHECK(loaded != NULL);
        PortPlayerCacheFree(loaded);
    }

    // Adding an extra entry beyond the limit evicts only the oldest mtime entry
    SampleKey overflow = MakeKey(100 + limit);
    CHECK(PortPlayerCacheSave(workDir.c_str(), dir.c_str(), &overflow, sizeof(overflow), &sample.model, limit, NULL));
    CHECK(CountCaches(dir) == (int)limit);
    for (uint32_t i = 0; i <= limit; i++) {
        SampleKey key = MakeKey(100 + i);
        PortPlayerModel *loaded = PortPlayerCacheLoad(dir.c_str(), &key, sizeof(key));
        CHECK((loaded != NULL) == (i >= 1));
        PortPlayerCacheFree(loaded);
    }
}

static void CheckSourceBytes()
{
    std::string path = Dir("source.img");
    WriteAll(path, std::vector<unsigned char>(1234, 7));
    CHECK(PortPlayerCacheSourceBytes(path.c_str()) == 1234);
    remove(path.c_str());
    CHECK(PortPlayerCacheSourceBytes(path.c_str()) == 0);
}

int main(int argc, char **argv)
{
    workDir = argc > 1 ? argv[1] : "playercache-work";
    mkdir(workDir.c_str(), 0755);
    CHECK(GTASA_3DS_PLAYERCACHE_FORMAT == 2);
    CheckTexels();
    CheckPath();
    CheckRoundTrip();
    CheckRejected();
    CheckEviction();
    CheckNonEvictingSave();
    CheckSourceBytes();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
