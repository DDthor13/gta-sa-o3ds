#include "texcache.h"
#include "texcache_generate.h"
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
         std::vector<std::string> only = std::vector<std::string>(), int encoder = TexCache::ENCODER_MEDIUM)
{
    TexCacheHost::Options options;
    options.gameDirectory = game;
    options.outputDirectory = output;
    options.jobs = jobs;
    options.rebuild = rebuild;
    options.only = only;
    options.encoder = encoder;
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
    CHECK(header.formatMinor == TexCache::FORMAT_MINOR && header.encoders == 1u << TexCache::ENCODER_MEDIUM);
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

// task-6.12: the console generator, driven as the console does
struct Generated {
    int open = -1;
    int target = -1;
    uint32_t pending = 0;
    uint32_t committed = 0;
    int finish = -1;
};

// stopAfter: commits before an abrupt stop
Generated Generate(const std::string &output, uint32_t stopAfter = 0xffffffffu, int encoder = TexCache::ENCODER_LOW,
                   const char *only = NULL)
{
    Generated result;
    mkdir(output.c_str(), 0755);
    std::string cache = Cache(output), temporary = cache + ".tmp";
    TexCache::CacheGenerator generator(encoder, TexCache::GENERATOR_CONSOLE);
    if (only)
        CHECK(generator.Only(only));
    CHECK(generator.Plan(game.c_str()));
    result.open = generator.Open(cache.c_str(), temporary.c_str());
    result.target = generator.Target();
    result.pending = generator.PendingCount();
    if (result.open != TexCache::OK)
        return result;
    TexCache::GenerateWork work;
    uint32_t index;
    while (result.committed < stopAfter && generator.Next(&index)) {
        work.index = index;
        CHECK(generator.Read(&work) == TexCache::OK);
        generator.Convert(&work);
        CHECK(generator.Commit(&work) == TexCache::OK);
        result.committed++;
    }
    if (result.committed < stopAfter)
        result.finish = generator.Finish();
    return result;
}

struct Entry2 {
    TexCache::PackSlot slot;
    Bytes native;
};

// Sections and entries, independent of file order
bool Logical(const Bytes &cache, std::vector<TexCache::PackSection> *sections, std::vector<Entry2> *entries)
{
    TexCache::PackHeader header;
    if (TexCache::ReadHeader(cache.data(), cache.size(), &header) != TexCache::OK)
        return false;
    for (uint32_t i = 0; i < header.sectionCount; i++) {
        TexCache::PackSection section;
        if (TexCache::ReadSection(cache.data() + header.sectionTableSector * 2048 + i * 128, &section) != TexCache::OK)
            return false;
        sections->push_back(section);
    }
    for (uint32_t i = 0; i < header.slotCount; i++) {
        Entry2 entry;
        if (TexCache::ReadSlot(cache.data() + header.slotTableSector * 2048 + i * 64, &entry.slot) != TexCache::OK)
            return false;
        if (entry.slot.state == TexCache::SLOT_CONVERTED) {
            if (!TexCache::SlotUsable(entry.slot) ||
                (size_t)entry.slot.nativeSector * 2048 + entry.slot.nativeBytes > cache.size())
                return false;
            const uint8_t *native = cache.data() + (size_t)entry.slot.nativeSector * 2048;
            entry.native.assign(native, native + entry.slot.nativeBytes);
            if (TexCache::Crc32(0, native, entry.slot.nativeBytes) != entry.slot.nativeCrc)
                return false;
        }
        entry.slot.nativeSector = 0;
        entries->push_back(entry);
    }
    return true;
}

bool SameSection(const TexCache::PackSection &a, const TexCache::PackSection &b)
{
    return !strcmp(a.path, b.path) && a.kind == b.kind && a.firstSlot == b.firstSlot && a.slotCount == b.slotCount &&
           a.sourceEntries == b.sourceEntries && a.sourceBytes == b.sourceBytes &&
           a.sourceDirectoryHash == b.sourceDirectoryHash;
}

bool SameSlot(const TexCache::PackSlot &a, const TexCache::PackSlot &b)
{
    return !memcmp(a.name, b.name, sizeof(a.name)) && a.sourceSector == b.sourceSector &&
           a.sourceSectors == b.sourceSectors && a.sourceHash == b.sourceHash && a.nativeSectors == b.nativeSectors &&
           a.nativeBytes == b.nativeBytes && a.nativeCrc == b.nativeCrc && a.textureCount == b.textureCount &&
           a.state == b.state && a.status == b.status;
}

// Same sections and entries as the host converter
bool SameContent(const Bytes &generated, const Bytes &host)
{
    std::vector<TexCache::PackSection> a, b;
    std::vector<Entry2> x, y;
    if (!Logical(generated, &a, &x) || !Logical(host, &b, &y) || a.size() != b.size() || x.size() != y.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (!SameSection(a[i], b[i]))
            return false;
    for (size_t i = 0; i < x.size(); i++)
        if (!SameSlot(x[i].slot, y[i].slot) || x[i].native != y[i].native)
            return false;
    return true;
}

void TestGenerator()
{
    std::map<std::string, Bytes> before, after;
    Snapshot(game, "", &before);
    TexCacheHost::Summary summary;
    std::string hostLow = work + "/host-low", hostMedium = work + "/host-medium";
    CHECK(Run(hostLow, 2, false, &summary, std::vector<std::string>(), TexCache::ENCODER_LOW));
    CHECK(summary.encoder == TexCache::ENCODER_LOW && summary.converted == 9);
    CHECK(Run(hostMedium, 2, false, &summary));
    Bytes low = ReadFile(Cache(hostLow)), medium = ReadFile(Cache(hostMedium));
    CHECK(low != medium);

    // The host's low entries are not reused for medium
    std::string switched = work + "/host-switch";
    CHECK(Run(switched, 2, false, &summary, std::vector<std::string>(), TexCache::ENCODER_LOW));
    CHECK(Run(switched, 2, false, &summary));
    // Unsupported entries do not depend on it
    CHECK(summary.converted == 7 && summary.reused == 2 && ReadFile(Cache(switched)) == medium);

    // No cache: a new file, the host's low entries
    std::string fresh = work + "/gen-fresh";
    Generated result = Generate(fresh);
    CHECK(result.open == TexCache::OK && result.target == TexCache::TARGET_NEW && result.pending == 9);
    CHECK(result.committed == 9 && result.finish == TexCache::OK);
    Bytes generated = ReadFile(Cache(fresh));
    struct stat info;
    CHECK(stat((Cache(fresh) + ".tmp").c_str(), &info) != 0);
    CHECK(SameContent(generated, low));
    TexCache::PackHeader header;
    CHECK(TexCache::ReadHeader(generated.data(), generated.size(), &header) == TexCache::OK);
    CHECK(header.generator == TexCache::GENERATOR_CONSOLE && !(header.flags & TexCache::HEADER_CANONICAL));
    CHECK(header.encoders == 1u << TexCache::ENCODER_LOW);
    CHECK(header.formatMinor == TexCache::FORMAT_MINOR);

    // Each entry equals a fresh conversion at its setting
    CHECK(TexCacheHost::Verify(game, Cache(fresh), 2, quiet) == 0);
    CHECK(TexCacheHost::Verify(game, Cache(hostMedium), 2, quiet) == 0);
    Bytes damaged = generated;
    TexCache::PackSlot first;
    CHECK(TexCache::ReadSlot(damaged.data() + header.slotTableSector * 2048, &first) == TexCache::OK);
    damaged[(size_t)first.nativeSector * 2048 + 300] ^= 1;
    std::string damagedPath = work + "/damaged.cache";
    CHECK(WriteFile(damagedPath, damaged));
    CHECK(TexCacheHost::Verify(game, damagedPath, 2, quiet) == 1);

    // Console generator with medium matches host medium byte-for-byte (task-66)
    std::string genMedium = work + "/gen-medium";
    result = Generate(genMedium, 0xffffffffu, TexCache::ENCODER_MEDIUM);
    CHECK(result.open == TexCache::OK && result.target == TexCache::TARGET_NEW && result.pending == 9);
    CHECK(result.committed == 9 && result.finish == TexCache::OK);
    Bytes mediumGen = ReadFile(Cache(genMedium));
    CHECK(SameContent(mediumGen, medium));
    CHECK(TexCache::ReadHeader(mediumGen.data(), mediumGen.size(), &header) == TexCache::OK);
    CHECK(header.generator == TexCache::GENERATOR_CONSOLE && !(header.flags & TexCache::HEADER_CANONICAL));
    CHECK(header.encoders == (1u << TexCache::ENCODER_MEDIUM));
    {
        std::vector<TexCache::PackSection> medSections;
        std::vector<Entry2> medEntries;
        CHECK(Logical(mediumGen, &medSections, &medEntries));
        CHECK(medEntries.size() == 9);
        unsigned medConverted = 0;
        for (size_t i = 0; i < medEntries.size(); i++)
            if (medEntries[i].slot.state == TexCache::SLOT_CONVERTED) {
                CHECK(medEntries[i].slot.status == TexCache::ENCODER_MEDIUM);
                medConverted++;
            }
        CHECK(medConverted == 7);
    }
    CHECK(TexCacheHost::Verify(game, Cache(genMedium), 2, quiet) == 0);

    // Fast-worst setting, and one source only
    std::string hostFast = work + "/host-fast", genFast = work + "/gen-fast";
    CHECK(Run(hostFast, 2, false, &summary, std::vector<std::string>(1, "MODELS\\GTA3.IMG"),
              TexCache::ENCODER_FAST_WORST));
    result = Generate(genFast, 0xffffffffu, TexCache::ENCODER_FAST_WORST, "MODELS\\GTA3.IMG");
    CHECK(result.target == TexCache::TARGET_NEW && result.finish == TexCache::OK);
    Bytes fast = ReadFile(Cache(genFast));
    CHECK(SameContent(fast, ReadFile(Cache(hostFast))) && fast != generated);
    CHECK(TexCacheHost::Verify(game, Cache(genFast), 2, quiet) == 0);

    // Second launch: nothing to do, nothing written
    result = Generate(fresh);
    CHECK(result.open == TexCache::OK && result.target == TexCache::TARGET_COMPLETE && result.pending == 0);
    CHECK(ReadFile(Cache(fresh)) == generated);

    // Interrupted after 4 entries, a torn slot and garbage
    std::string stopped = work + "/gen-stopped";
    result = Generate(stopped, 4);
    CHECK(result.committed == 4 && stat(Cache(stopped).c_str(), &info) != 0);
    std::string temporary = Cache(stopped) + ".tmp";
    Bytes partial = ReadFile(temporary);
    CHECK(TexCache::ReadHeader(partial.data(), partial.size(), &header) == TexCache::OK);
    unsigned committed = 0;
    for (uint32_t i = 0; i < header.slotCount; i++) {
        TexCache::PackSlot slot;
        bool valid = TexCache::ReadSlot(partial.data() + header.slotTableSector * 2048 + i * 64, &slot) == TexCache::OK;
        committed += valid && slot.state != TexCache::SLOT_EMPTY;
    }
    CHECK(committed == 4);
    partial.insert(partial.end(), 3000, 0x5a);
    // The fifth slot torn mid-write
    memset(partial.data() + header.slotTableSector * 2048 + 4 * 64 + 20, 0x77, 10);
    CHECK(WriteFile(temporary, partial));
    result = Generate(stopped);
    CHECK(result.target == TexCache::TARGET_NEW && result.pending == 5 && result.committed == 5);
    CHECK(result.finish == TexCache::OK && SameContent(ReadFile(Cache(stopped)), low));

    // Unpacked beside a stopped run: the complete file wins
    std::string unpacked = work + "/gen-unpacked";
    result = Generate(unpacked, 3);
    CHECK(result.committed == 3 && stat((Cache(unpacked) + ".tmp").c_str(), &info) == 0);
    Bytes archive(5000, 0x37);
    CHECK(WriteFile(Cache(unpacked), medium) && WriteFile(unpacked + "/textures.7z", archive));
    result = Generate(unpacked);
    CHECK(result.target == TexCache::TARGET_COMPLETE && result.pending == 0 && result.finish == TexCache::OK);
    CHECK(stat((Cache(unpacked) + ".tmp").c_str(), &info) != 0 && ReadFile(Cache(unpacked)) == medium);
    CHECK(ReadFile(unpacked + "/textures.7z") == archive);

    // Files of another maker are never written or removed
    std::string truncated = work + "/gen-truncated";
    mkdir(truncated.c_str(), 0755);
    Bytes part(medium.begin(), medium.begin() + 4096);
    CHECK(WriteFile(Cache(truncated), part));
    result = Generate(truncated);
    CHECK(result.target == TexCache::TARGET_FOREIGN && result.pending == 0 && result.finish == TexCache::OK);
    CHECK(ReadFile(Cache(truncated)) == part && stat((Cache(truncated) + ".tmp").c_str(), &info) != 0);
    std::string foreignTemporary = work + "/gen-foreign-tmp";
    mkdir(foreignTemporary.c_str(), 0755);
    CHECK(WriteFile(Cache(foreignTemporary) + ".tmp", medium));
    result = Generate(foreignTemporary);
    CHECK(result.target == TexCache::TARGET_FOREIGN && result.finish == TexCache::OK);
    CHECK(ReadFile(Cache(foreignTemporary) + ".tmp") == medium && stat(Cache(foreignTemporary).c_str(), &info) != 0);
    // A complete cache leaves another maker's temporary file
    CHECK(WriteFile(Cache(foreignTemporary), generated));
    result = Generate(foreignTemporary);
    CHECK(result.target == TexCache::TARGET_COMPLETE && ReadFile(Cache(foreignTemporary) + ".tmp") == medium);

    // task-6.12: superseded, a host cache filled in place
    // A host medium cache stays, and stays as is when stale
    std::string mixed = work + "/gen-mixed", own = work + "/gen-own";
    mkdir(mixed.c_str(), 0755);
    mkdir(own.c_str(), 0755);
    CHECK(WriteFile(Cache(mixed), medium) && WriteFile(Cache(own), generated));
    result = Generate(mixed);
    CHECK(result.target == TexCache::TARGET_COMPLETE && ReadFile(Cache(mixed)) == medium);
    Bytes fonts = ReadFile(game + "/models/fonts.txd");
    CHECK(WriteFile(game + "/models/fonts.txd", Txd({Texture("font", 64, 32, 9, true)})));
    result = Generate(mixed);
    CHECK(result.target == TexCache::TARGET_FOREIGN && result.pending == 0 && result.finish == TexCache::OK);
    CHECK(ReadFile(Cache(mixed)) == medium && stat((Cache(mixed) + ".tmp").c_str(), &info) != 0);
    // A console-made file: the stale entry filled in place
    result = Generate(own, 0xffffffffu, TexCache::ENCODER_FAST_WORST);
    CHECK(result.target == TexCache::TARGET_IN_PLACE && result.pending == 1 && result.finish == TexCache::OK);
    Bytes filled = ReadFile(Cache(own));
    std::vector<TexCache::PackSection> sections, oldSections;
    std::vector<Entry2> entries, oldEntries;
    CHECK(Logical(filled, &sections, &entries) && Logical(generated, &oldSections, &oldEntries));
    CHECK(entries.size() == 9 && oldEntries.size() == 9);
    unsigned same = 0, fastEntries = 0;
    for (size_t i = 0; i < entries.size() && i < oldEntries.size(); i++) {
        same += SameSlot(entries[i].slot, oldEntries[i].slot) && entries[i].native == oldEntries[i].native;
        fastEntries += entries[i].slot.state == TexCache::SLOT_CONVERTED &&
                       entries[i].slot.status == TexCache::ENCODER_FAST_WORST;
    }
    CHECK(same == 8 && fastEntries == 1);
    CHECK(TexCache::ReadHeader(filled.data(), filled.size(), &header) == TexCache::OK);
    CHECK(header.generator == TexCache::GENERATOR_CONSOLE && !(header.flags & TexCache::HEADER_CANONICAL));
    // Low entries kept, a fast one added
    CHECK(header.encoders == ((1u << TexCache::ENCODER_LOW) | (1u << TexCache::ENCODER_FAST_WORST)));
    CHECK(sections.size() == 5 && sections[2].sourceBytes == ReadFile(game + "/models/fonts.txd").size());
    result = Generate(own);
    CHECK(result.target == TexCache::TARGET_COMPLETE);

    // A new source: other entries copied, not converted
    CHECK(WriteFile(game + "/models/fonts.txd", fonts));
    CHECK(WriteFile(game + "/models/added.txd", Txd({Texture("added", 16, 16, 11, false)})));
    std::string grown = work + "/gen-grown";
    mkdir(grown.c_str(), 0755);
    // task-6.12: superseded, grown from the host's file
    // CHECK(WriteFile(Cache(grown), medium));
    CHECK(WriteFile(Cache(grown), generated));
    result = Generate(grown);
    CHECK(result.target == TexCache::TARGET_NEW && result.pending == 10 && result.finish == TexCache::OK);
    sections.clear();
    entries.clear();
    CHECK(Logical(ReadFile(Cache(grown)), &sections, &entries));
    CHECK(sections.size() == 6 && entries.size() == 10 && !strcmp(sections[2].path, "models/added.txd"));
    unsigned copied = 0;
    for (size_t i = 0; i < entries.size(); i++)
        for (size_t j = 0; j < oldEntries.size(); j++)
            copied += SameSlot(entries[i].slot, oldEntries[j].slot) && entries[i].native == oldEntries[j].native;
    CHECK(copied == 9 && entries[sections[2].firstSlot].slot.status == TexCache::ENCODER_LOW);
    // The host's file with other sources stays as is
    result = Generate(mixed);
    CHECK(result.target == TexCache::TARGET_FOREIGN && ReadFile(Cache(mixed)) == medium);
    unlink((game + "/models/added.txd").c_str());

    // Another conversion version: a new file, no copies
    std::string version = work + "/gen-version";
    mkdir(version.c_str(), 0755);
    // task-6.12: superseded, the host's file replaced
    // Bytes bumped = medium;
    Bytes bumped = generated;
    CHECK(TexCache::ReadHeader(bumped.data(), bumped.size(), &header) == TexCache::OK);
    header.conversionMinor++;
    TexCache::WriteHeader(header, bumped.data());
    CHECK(WriteFile(Cache(version), bumped));
    result = Generate(version);
    CHECK(result.target == TexCache::TARGET_NEW && result.finish == TexCache::OK);
    CHECK(SameContent(ReadFile(Cache(version)), low));
    // The host's file of another version stays as is
    std::string hostVersion = work + "/gen-host-version";
    mkdir(hostVersion.c_str(), 0755);
    bumped = medium;
    CHECK(TexCache::ReadHeader(bumped.data(), bumped.size(), &header) == TexCache::OK);
    header.conversionMinor++;
    TexCache::WriteHeader(header, bumped.data());
    CHECK(WriteFile(Cache(hostVersion), bumped));
    result = Generate(hostVersion);
    CHECK(result.target == TexCache::TARGET_FOREIGN && ReadFile(Cache(hostVersion)) == bumped);

    Snapshot(game, "", &after);
    CHECK(before == after);
}

// task-6.94: listed sizes, as the console lists
int listings = 0;

bool HostList(const char *path, TexCache::ListAdd add, void *context)
{
    DIR *directory = opendir(path);
    if (!directory)
        return false;
    listings++;
    bool ok = true;
    while (ok) {
        struct dirent *entry = readdir(directory);
        if (!entry)
            break;
        struct stat info;
        std::string full = std::string(path) + "/" + entry->d_name;
        ok = stat(full.c_str(), &info) == 0 &&
             add(context, entry->d_name, S_ISDIR(info.st_mode), (uint64_t)info.st_size);
    }
    closedir(directory);
    return ok;
}

// A listing that fails after one entry
bool FailingList(const char *path, TexCache::ListAdd add, void *context)
{
    (void)path;
    add(context, "ghost.txd", false, 1);
    return false;
}

bool SamePlan(const TexCache::CacheGenerator &a, const TexCache::CacheGenerator &b)
{
    if (a.SourceCount() != b.SourceCount() || a.ItemCount() != b.ItemCount())
        return false;
    for (uint32_t i = 0; i < a.SourceCount(); i++) {
        const TexCache::GenerateSource &x = a.Source(i), &y = b.Source(i);
        if (strcmp(x.path, y.path) || strcmp(x.fullPath, y.fullPath) || x.kind != y.kind || x.bytes != y.bytes ||
            x.entries != y.entries || x.directoryHash != y.directoryHash || x.firstItem != y.firstItem ||
            x.itemCount != y.itemCount)
            return false;
    }
    for (uint32_t i = 0; i < a.ItemCount(); i++) {
        const TexCache::GenerateItem &x = a.Item(i), &y = b.Item(i);
        if (memcmp(x.slot.name, y.slot.name, sizeof(x.slot.name)) || x.slot.sourceSector != y.slot.sourceSector ||
            x.slot.sourceSectors != y.slot.sourceSectors || x.source != y.source)
            return false;
    }
    return true;
}

// The same sources and decision with a lister
void TestPlanLister()
{
    std::string cache = Cache(work + "/host-medium");
    TexCache::CacheGenerator plain(TexCache::ENCODER_MEDIUM, TexCache::GENERATOR_CONSOLE);
    CHECK(plain.Plan(game.c_str()));
    CHECK(plain.Open(cache.c_str(), (cache + ".tmp").c_str(), true) == TexCache::OK);
    // gta3.img, EXTRA.IMG, fonts, LOADSCS, empty
    CHECK(plain.Target() == TexCache::TARGET_COMPLETE && plain.SourceCount() == 5);
    TexCache::ListDirectory listers[] = {HostList, FailingList};
    for (size_t i = 0; i < sizeof(listers) / sizeof(listers[0]); i++) {
        TexCache::CacheGenerator listed(TexCache::ENCODER_MEDIUM, TexCache::GENERATOR_CONSOLE);
        listed.SetLister(listers[i]);
        CHECK(listed.Plan(game.c_str()));
        CHECK(SamePlan(plain, listed));
        CHECK(listed.Open(cache.c_str(), (cache + ".tmp").c_str(), true) == TexCache::OK);
        CHECK(listed.Target() == plain.Target() && listed.PendingCount() == plain.PendingCount());
    }
    CHECK(listings == 2);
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
    TestGenerator();
    TestPlanLister();
    fclose(quiet);
    if (failures) {
        fprintf(stderr, "%d texcache tool check(s) failed\n", failures);
        return 1;
    }
    Remove(work);
    printf("texcache tool: all checks passed\n");
    return 0;
}
