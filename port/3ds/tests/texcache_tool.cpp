#include "texcache.h"
#include "texcache_host.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <string>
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

typedef std::vector<uint8_t> Bytes;

std::string work;
FILE *quiet;

void Put16(Bytes &bytes, uint16_t value)
{
    bytes.push_back((uint8_t)value);
    bytes.push_back((uint8_t)(value >> 8));
}

void Put32(Bytes &bytes, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        bytes.push_back((uint8_t)(value >> (8 * i)));
}

void PutChunk(Bytes &bytes, uint32_t type, const Bytes &payload)
{
    Put32(bytes, type);
    Put32(bytes, (uint32_t)payload.size());
    Put32(bytes, 0x1803ffff);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
}

// One D3D9 X8R8G8B8 or A8R8G8B8 texture
Bytes Texture(const char *name, unsigned width, unsigned height, uint8_t seed, bool alpha)
{
    Bytes data;
    Put32(data, 9);
    Put32(data, 0x1102);
    char text[64] = {0};
    strncpy(text, name, 31);
    data.insert(data.end(), text, text + 64);
    Put32(data, alpha ? 0x0500 : 0x0600);
    Put32(data, alpha ? 21 : 22);
    Put16(data, (uint16_t)width);
    Put16(data, (uint16_t)height);
    data.push_back(32);
    data.push_back(1);
    data.push_back(4);
    data.push_back(alpha ? 1 : 0);
    Put32(data, width * height * 4);
    for (unsigned i = 0; i < width * height; i++) {
        data.push_back((uint8_t)(seed + i));
        data.push_back((uint8_t)(seed * 3 + i / width * 9));
        data.push_back((uint8_t)(255 - seed - i % width * 7));
        data.push_back(alpha ? (uint8_t)(i * 5) : 255);
    }
    return data;
}

Bytes Txd(const std::vector<Bytes> &textures)
{
    Bytes inner, info;
    Put16(info, (uint16_t)textures.size());
    Put16(info, 2);
    PutChunk(inner, TexCache::RW_STRUCT, info);
    for (const Bytes &texture : textures) {
        Bytes native;
        PutChunk(native, TexCache::RW_STRUCT, texture);
        PutChunk(native, TexCache::RW_EXTENSION, Bytes());
        PutChunk(inner, TexCache::RW_TEXTURENATIVE, native);
    }
    PutChunk(inner, TexCache::RW_EXTENSION, Bytes());
    Bytes txd;
    PutChunk(txd, TexCache::RW_TEXDICTIONARY, inner);
    return txd;
}

struct Entry {
    std::string name;
    Bytes data;
    uint32_t forceSector = 0;
};

Bytes Img(const std::vector<Entry> &entries)
{
    uint32_t sector = 1;
    Bytes directory;
    const char magic[] = "VER2";
    directory.insert(directory.end(), magic, magic + 4);
    Put32(directory, (uint32_t)entries.size());
    std::vector<uint32_t> sectors;
    for (const Entry &entry : entries) {
        uint32_t count = (uint32_t)((entry.data.size() + 2047) / 2048);
        Put32(directory, entry.forceSector ? entry.forceSector : sector);
        Put16(directory, (uint16_t)count);
        Put16(directory, 0);
        char name[24] = {0};
        strncpy(name, entry.name.c_str(), 23);
        directory.insert(directory.end(), name, name + 24);
        sectors.push_back(sector);
        sector += count;
    }
    Bytes image((size_t)sector * 2048, 0);
    memcpy(image.data(), directory.data(), directory.size());
    for (size_t i = 0; i < entries.size(); i++)
        memcpy(image.data() + (size_t)sectors[i] * 2048, entries[i].data.data(), entries[i].data.size());
    return image;
}

bool WriteFile(const std::string &path, const Bytes &data)
{
    FILE *file = fopen(path.c_str(), "wb");
    if (!file)
        return false;
    bool ok = fwrite(data.data(), 1, data.size(), file) == data.size();
    return fclose(file) == 0 && ok;
}

Bytes ReadFile(const std::string &path)
{
    Bytes data;
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return data;
    int c;
    while ((c = fgetc(file)) != EOF)
        data.push_back((uint8_t)c);
    fclose(file);
    return data;
}

void Remove(const std::string &path)
{
    struct stat info;
    if (lstat(path.c_str(), &info) != 0)
        return;
    if (S_ISDIR(info.st_mode)) {
        chmod(path.c_str(), 0755);
        DIR *directory = opendir(path.c_str());
        while (directory) {
            struct dirent *entry = readdir(directory);
            if (!entry)
                break;
            if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
                Remove(path + "/" + entry->d_name);
        }
        if (directory)
            closedir(directory);
        rmdir(path.c_str());
    } else {
        unlink(path.c_str());
    }
}

// Every file under a tree with its contents
void Snapshot(const std::string &root, const std::string &relative, std::map<std::string, Bytes> *files)
{
    DIR *directory = opendir((root + relative).c_str());
    while (directory) {
        struct dirent *entry = readdir(directory);
        if (!entry)
            break;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        std::string child = relative + "/" + entry->d_name;
        struct stat info;
        stat((root + child).c_str(), &info);
        if (S_ISDIR(info.st_mode))
            Snapshot(root, child, files);
        else
            (*files)[child] = ReadFile(root + child);
    }
    if (directory)
        closedir(directory);
}

std::string game;

void BuildGame()
{
    game = work + "/game";
    mkdir(game.c_str(), 0755);
    mkdir((game + "/models").c_str(), 0755);
    mkdir((game + "/models/txd").c_str(), 0755);
    mkdir((game + "/data").c_str(), 0755);
    std::vector<Entry> entries(6);
    entries[0].name = "first.dff";
    entries[0].data = Bytes(3000, 7);
    entries[1].name = "one.txd";
    entries[1].data = Txd({Texture("alpha", 16, 16, 1, false), Texture("beta", 32, 8, 2, true)});
    entries[2].name = "Two.TXD";
    entries[2].data = Txd({Texture("gamma", 64, 64, 3, false)});
    Bytes bad = Txd({Texture("odd", 16, 16, 4, false)});
    bad[12 + 16 + 12 + 12 + 80] = 12;  // width 12
    entries[3].name = "bad.txd";
    entries[3].data = bad;
    entries[4].name = "away.txd";
    entries[4].data = Txd({Texture("delta", 8, 8, 5, false)});
    entries[4].forceSector = 100000;
    entries[5].name = "three.txd";
    entries[5].data = Txd({Texture("epsilon", 8, 8, 6, true), Texture("zeta", 4, 4, 7, false)});
    CHECK(WriteFile(game + "/models/gta3.img", Img(entries)));
    std::vector<Entry> extra(1);
    extra[0].name = "extra.txd";
    extra[0].data = Txd({Texture("eta", 16, 32, 8, false)});
    CHECK(WriteFile(game + "/models/EXTRA.IMG", Img(extra)));
    const char dat[] = "# data\r\nIMG MODELS\\EXTRA.IMG\r\nIDE x\r\n";
    CHECK(WriteFile(game + "/data/gta.dat", Bytes(dat, dat + sizeof(dat) - 1)));
    CHECK(WriteFile(game + "/models/fonts.txd", Txd({Texture("font", 32, 32, 9, true)})));
    CHECK(WriteFile(game + "/models/txd/LOADSCS.txd", Txd({Texture("load", 16, 16, 10, false)})));
    CHECK(WriteFile(game + "/models/txd/empty.txd", Txd({})));
    // CPU-locked sources get no section
    CHECK(WriteFile(game + "/models/PARTICLE.TXD", Txd({Texture("roadsignfont", 16, 16, 10, false)})));
}

bool Run(const std::string &output, unsigned jobs, bool rebuild, TexCacheHost::Summary *summary,
         std::vector<std::string> only = std::vector<std::string>())
{
    TexCacheHost::Options options;
    options.gameDirectory = game;
    options.outputDirectory = output;
    options.jobs = jobs;
    options.rebuild = rebuild;
    options.only = only;
    options.log = quiet;
    return TexCacheHost::Convert(options, summary) == 0;
}

std::string Cache(const std::string &output)
{
    return output + "/" + TexCacheHost::CACHE_FILE;
}

void Rewrite(const std::string &path, size_t offset, const Bytes &bytes)
{
    Bytes data = ReadFile(path);
    memcpy(data.data() + offset, bytes.data(), bytes.size());
    WriteFile(path, data);
}

void TestStructure(const Bytes &cache)
{
    TexCache::PackHeader header;
    CHECK(TexCache::ReadHeader(cache.data(), cache.size(), &header) == TexCache::OK);
    CHECK(header.sectionCount == 5 && header.slotCount == 9);
    CHECK(header.generator == TexCache::GENERATOR_HOST && (header.flags & TexCache::HEADER_CANONICAL));
    const char *paths[5] = {"models/gta3.img", "models/extra.img", "models/fonts.txd", "models/txd/empty.txd",
                            "models/txd/loadscs.txd"};
    unsigned converted = 0, unsupported = 0;
    uint32_t lastSector = 0;
    for (uint32_t i = 0; i < header.sectionCount; i++) {
        TexCache::PackSection section;
        CHECK(TexCache::ReadSection(cache.data() + header.sectionTableSector * 2048 + i * 128, &section) == TexCache::OK);
        CHECK(!strcmp(section.path, paths[i]));
        uint32_t previous = 0;
        for (uint32_t s = 0; s < section.slotCount; s++) {
            TexCache::PackSlot slot;
            CHECK(TexCache::ReadSlot(cache.data() + header.slotTableSector * 2048 + (section.firstSlot + s) * 64, &slot) ==
                  TexCache::OK);
            CHECK(slot.sourceSector >= previous);
            previous = slot.sourceSector;
            if (slot.state == TexCache::SLOT_UNSUPPORTED) {
                unsupported++;
                CHECK(slot.status == TexCache::ERR_DIMENSIONS || slot.status == TexCache::ERR_RANGE);
                continue;
            }
            CHECK(TexCache::SlotUsable(slot));
            CHECK(slot.nativeSector >= header.dataSector && slot.nativeSector >= lastSector);
            lastSector = slot.nativeSector + slot.nativeSectors;
            const uint8_t *native = cache.data() + (size_t)slot.nativeSector * 2048;
            CHECK(TexCache::Crc32(0, native, slot.nativeBytes) == slot.nativeCrc);
            CHECK(TexCache::Read32(native) == TexCache::RW_TEXDICTIONARY);
            CHECK(TexCache::Read16(native + 24) == slot.textureCount);
            converted++;
        }
    }
    CHECK(converted == 7 && unsupported == 2);
    CHECK(cache.size() == (size_t)lastSector * 2048);
}

void TestConverter()
{
    TexCacheHost::Summary summary;
    std::map<std::string, Bytes> before, after;
    Snapshot(game, "", &before);

    std::string one = work + "/out-one", many = work + "/out-many";
    CHECK(Run(one, 1, false, &summary));
    CHECK(summary.dictionaries == 9 && summary.converted == 9 && summary.unsupported == 2 && !summary.upToDate);
    CHECK(Run(many, 7, false, &summary));
    Bytes first = ReadFile(Cache(one)), second = ReadFile(Cache(many));
    CHECK(!first.empty() && first == second);
    TestStructure(first);

    // A current cache is left alone
    struct stat statBefore, statAfter;
    stat(Cache(many).c_str(), &statBefore);
    CHECK(Run(many, 3, false, &summary));
    stat(Cache(many).c_str(), &statAfter);
    CHECK(summary.upToDate && summary.reused == 9 && summary.converted == 0);
    CHECK(statBefore.st_ino == statAfter.st_ino && ReadFile(Cache(many)) == first);

    // Stale source: same size, new bytes
    Bytes image = ReadFile(game + "/models/gta3.img");
    Bytes original = image;
    size_t pixel = 3 * 2048 + 24 + 12 + 12 + 12 + 88 + 4 + 40;
    image[pixel] ^= 0xff;
    CHECK(WriteFile(game + "/models/gta3.img", image));
    CHECK(Run(many, 4, false, &summary));
    CHECK(!summary.upToDate && summary.converted == 1 && summary.reused == 8);
    std::string fresh = work + "/out-fresh";
    CHECK(Run(fresh, 2, true, &summary));
    CHECK(summary.converted == 9);
    Bytes changed = ReadFile(Cache(many));
    CHECK(changed == ReadFile(Cache(fresh)) && changed != first);
    CHECK(WriteFile(game + "/models/gta3.img", original));
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 1 && ReadFile(Cache(many)) == first);

    // Wrong conversion version: everything converts again
    TexCache::PackHeader header;
    CHECK(TexCache::ReadHeader(first.data(), first.size(), &header) == TexCache::OK);
    header.conversionPatch++;
    Bytes headerBytes(TexCache::HEADER_BYTES);
    TexCache::WriteHeader(header, headerBytes.data());
    Rewrite(Cache(many), 0, headerBytes);
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 9 && summary.reused == 0 && ReadFile(Cache(many)) == first);

    // Wrong format version
    header.conversionPatch--;
    header.formatMajor++;
    TexCache::WriteHeader(header, headerBytes.data());
    Rewrite(Cache(many), 0, headerBytes);
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 9 && ReadFile(Cache(many)) == first);

    // Torn slot: that entry alone converts again
    Rewrite(Cache(many), (size_t)header.slotTableSector * 2048 + 2 * 64 + 40, Bytes(8, 0xee));
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 1 && summary.reused == 8 && ReadFile(Cache(many)) == first);

    // Damaged native bytes fail their checksum
    TexCache::PackSlot slot;
    CHECK(TexCache::ReadSlot(first.data() + header.slotTableSector * 2048 + 64, &slot) == TexCache::OK);
    Rewrite(Cache(many), (size_t)slot.nativeSector * 2048 + 200, Bytes(4, 0x11));
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 1 && ReadFile(Cache(many)) == first);

    // Truncated cache file
    Bytes truncated = first;
    truncated.resize(3000);
    WriteFile(Cache(many), truncated);
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 9 && ReadFile(Cache(many)) == first);

    // Garbage in place of a cache
    WriteFile(Cache(many), Bytes(5000, 0x42));
    CHECK(Run(many, 4, false, &summary));
    CHECK(summary.converted == 9 && ReadFile(Cache(many)) == first);

    // One source alone
    std::string only = work + "/out-only";
    CHECK(Run(only, 2, false, &summary, std::vector<std::string>(1, "MODELS\\FONTS.TXD")));
    CHECK(summary.dictionaries == 1 && summary.sections.size() == 1 && summary.sections[0].path == "models/fonts.txd");

    // Output inside the game directory is refused
    CHECK(!Run(game + "/models/cache", 2, false, &summary));
    CHECK(!Run(game, 2, false, &summary));
    CHECK(!Run(work + "/game/../game/x", 2, false, &summary));

    Snapshot(game, "", &after);
    CHECK(before == after);

    // Dump decodes native and source levels
    std::string png = work + "/png";
    CHECK(TexCacheHost::Dump(game, one, "models/gta3.img", "ONE.TXD", png) == 0);
    struct stat info;
    CHECK(stat((png + "/ONE-beta-native-L0.png").c_str(), &info) == 0);
    CHECK(stat((png + "/ONE-alpha-source-L0.png").c_str(), &info) == 0);
}

void TestMissingGame()
{
    TexCacheHost::Options options;
    options.gameDirectory = work + "/no-such-game";
    options.outputDirectory = work + "/out-missing";
    options.log = quiet;
    TexCacheHost::Summary summary;
    CHECK(TexCacheHost::Convert(options, &summary) != 0);
    struct stat info;
    CHECK(stat(options.outputDirectory.c_str(), &info) != 0);
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: texcache_tool_test WORK_DIR\n");
        return 2;
    }
    work = argv[1];
    Remove(work);
    mkdir(work.c_str(), 0755);
    quiet = fopen("/dev/null", "w");
    BuildGame();
    TestMissingGame();
    TestConverter();
    fclose(quiet);
    if (failures) {
        fprintf(stderr, "%d texcache tool check(s) failed\n", failures);
        return 1;
    }
    Remove(work);
    printf("texcache tool: all checks passed\n");
    return 0;
}
