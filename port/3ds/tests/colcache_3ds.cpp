#include "colcache_3ds.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static const uint32_t LAYOUT = 0x12345678u;
static std::string workDir;

static std::string Path(const char *name)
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

// Two chunks: a count, then that many values
static PortColCacheStatus WriteSample(const std::string &path, uint32_t layout)
{
    static const int32_t values[5] = {3, -1, 7, 11, 13};
    static const int32_t count = 5;
    PortColCacheChunk chunks[] = {{&count, sizeof(count)}, {values, sizeof(values)}};
    uint32_t bytes = 0;
    PortColCacheStatus status = PortColCacheWrite(workDir.c_str(), path.c_str(), layout, chunks, 2, &bytes);
    if (status == PORT_COLCACHE_OK)
        CHECK(bytes == sizeof(PortColCacheHeader) + sizeof(count) + sizeof(values));
    return status;
}

// Reads the sample back as the game does
static PortColCacheStatus ReadSample(const std::string &path, uint32_t layout)
{
    PortColCacheReader reader;
    PortColCacheStatus status = PortColCacheOpen(&reader, path.c_str(), layout);
    if (status != PORT_COLCACHE_OK)
        return status;
    int32_t count = 0;
    int32_t values[5] = {0, 0, 0, 0, 0};
    if (PortColCacheRead(&reader, &count, sizeof(count)) && count == 5)
        PortColCacheRead(&reader, values, sizeof(values));
    status = PortColCacheClose(&reader);
    if (status == PORT_COLCACHE_OK) {
        CHECK(values[0] == 3 && values[1] == -1 && values[4] == 13);
        CHECK(reader.file == NULL);
    }
    return status;
}

static void CheckHash()
{
    // FNV-1a 32-bit reference values
    CHECK(PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, "", 0) == 0x811c9dc5u);
    CHECK(PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, "a", 1) == 0xe40c292cu);
    CHECK(PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, "foobar", 6) == 0xbf9cf968u);
    // split input hashes like whole input
    uint32_t split = PortColCacheHash(PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, "foo", 3), "bar", 3);
    CHECK(split == 0xbf9cf968u);
}

static void CheckDataHash()
{
    // reads outside the window are ignored
    PortColCacheHashRead("ignored", 7);
    PortColCacheHashBegin();
    CHECK(PortColCacheDataHash() == GTASA_3DS_COLCACHE_HASH_SEED);
    PortColCacheHashRead("foo", 3);
    PortColCacheHashRead(NULL, 4);
    PortColCacheHashRead("bar", 3);
    CHECK(PortColCacheDataHash() == 0xbf9cf968u);
    CHECK(PortColCacheHashedBytes() == 6);
    PortColCacheHashEnd();
    PortColCacheHashRead("more", 4);
    CHECK(PortColCacheDataHash() == 0xbf9cf968u);
    // a new window starts from the seed
    PortColCacheHashBegin();
    CHECK(PortColCacheDataHash() == GTASA_3DS_COLCACHE_HASH_SEED);
    CHECK(PortColCacheHashedBytes() == 0);
    PortColCacheHashEnd();
}

static void CheckRoundTrip()
{
    std::string path = Path("sample.cache");
    CHECK(WriteSample(path, LAYOUT) == PORT_COLCACHE_OK);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_OK);
    // a rewrite replaces the file
    CHECK(WriteSample(path, LAYOUT) == PORT_COLCACHE_OK);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_OK);
}

static void CheckRejected()
{
    std::string path = Path("sample.cache");
    CHECK(ReadSample(Path("absent.cache"), LAYOUT) == PORT_COLCACHE_MISSING);
    CHECK(WriteSample(path, LAYOUT) == PORT_COLCACHE_OK);
    CHECK(ReadSample(path, LAYOUT + 1) == PORT_COLCACHE_LAYOUT);
    std::vector<unsigned char> good = ReadAll(path);
    CHECK(good.size() == sizeof(PortColCacheHeader) + 24);

    std::vector<unsigned char> bad = good;
    bad[0] = 'X';
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_MAGIC);

    // major and minor must match, patch need not
    bad = good;
    bad[offsetof(PortColCacheHeader, major)]++;
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_VERSION);
    bad = good;
    bad[offsetof(PortColCacheHeader, minor)]++;
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_VERSION);
    bad = good;
    bad[offsetof(PortColCacheHeader, patch)]++;
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_OK);

    // every shorter length is truncated
    for (size_t size = 0; size < good.size(); size++) {
        bad.assign(good.begin(), good.begin() + size);
        WriteAll(path, bad);
        CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_TRUNCATED);
    }

    bad = good;
    bad.push_back(0);
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_EXCESS);

    // any payload byte changed fails the checksum
    for (size_t i = sizeof(PortColCacheHeader) + 4; i < good.size(); i++) {
        bad = good;
        bad[i] ^= 0x40;
        WriteAll(path, bad);
        CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_CRC);
    }
    bad = good;
    bad[offsetof(PortColCacheHeader, payloadCrc)] ^= 1;
    WriteAll(path, bad);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_CRC);
}

static void CheckReader()
{
    std::string path = Path("sample.cache");
    CHECK(WriteSample(path, LAYOUT) == PORT_COLCACHE_OK);

    // reading past the payload stops the reader
    PortColCacheReader reader;
    CHECK(PortColCacheOpen(&reader, path.c_str(), LAYOUT) == PORT_COLCACHE_OK);
    char buffer[64];
    CHECK(!PortColCacheRead(&reader, buffer, sizeof(buffer)));
    CHECK(reader.file == NULL);
    CHECK(!PortColCacheRead(&reader, buffer, 4));
    CHECK(PortColCacheClose(&reader) == PORT_COLCACHE_TRUNCATED);

    // a payload left unread is excess
    CHECK(PortColCacheOpen(&reader, path.c_str(), LAYOUT) == PORT_COLCACHE_OK);
    CHECK(PortColCacheRead(&reader, buffer, 4));
    CHECK(PortColCacheClose(&reader) == PORT_COLCACHE_EXCESS);

    // abandoning closes the file
    CHECK(PortColCacheOpen(&reader, path.c_str(), LAYOUT) == PORT_COLCACHE_OK);
    PortColCacheAbandon(&reader);
    CHECK(reader.file == NULL);
    CHECK(PortColCacheClose(&reader) == PORT_COLCACHE_LAYOUT);
}

static void CheckWriteFailure()
{
    // the directory is a file: nothing can be written
    std::string blocker = Path("blocker");
    WriteAll(blocker, std::vector<unsigned char>(1, 0));
    int32_t value = 1;
    PortColCacheChunk chunk = {&value, sizeof(value)};
    std::string path = blocker + "/sample.cache";
    CHECK(PortColCacheWrite(blocker.c_str(), path.c_str(), LAYOUT, &chunk, 1, NULL) == PORT_COLCACHE_WRITE);
    CHECK(ReadSample(path, LAYOUT) == PORT_COLCACHE_MISSING);
}

int main(int argc, char **argv)
{
    workDir = argc > 1 ? argv[1] : "colcache-work";
    mkdir(workDir.c_str(), 0755);
    CheckHash();
    CheckDataHash();
    CheckRoundTrip();
    CheckRejected();
    CheckReader();
    CheckWriteFailure();
    // the writer creates its directory
    std::string nested = Path("nested");
    remove((nested + "/sample.cache").c_str());
    rmdir(nested.c_str());
    int32_t value = 1;
    PortColCacheChunk chunk = {&value, sizeof(value)};
    CHECK(PortColCacheWrite(nested.c_str(), (nested + "/sample.cache").c_str(), LAYOUT, &chunk, 1, NULL) ==
          PORT_COLCACHE_OK);
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
