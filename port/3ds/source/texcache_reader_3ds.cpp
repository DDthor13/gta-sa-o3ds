// Native texture cache reader (task-6.8)
// - IMG dictionaries stream from the cache image
// - loose dictionaries open the cache file
// - textures load into ETC rasters unchanged

#include "texcache.h"

#include <3ds.h>

#include <rwcore.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <set>
#include <string>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "texcache_3ds.h"
#include "texcache_generate_3ds.h"
#include "texcache_reader_3ds.h"
#include "Renderer/Streaming.h"

// task-6.103: paths_3ds.cpp's
bool PortStatPath(const char *path, struct stat *info);

// task-6.84: the texcache-off switch file
bool PortTestTexCacheOffRequested();

namespace {

// task-6.12: superseded, the path follows the test switch
// const char CACHE_PATH[] = "sdmc:/3ds/gtasa/texcache/textures.cache";
const char CACHE_PATH_LONGEST[] = "sdmc:/3ds/gtasa/texcache/textures.cache";
const char DATA_PREFIX[] = "sdmc:/3ds/gtasa/";
const unsigned MAX_REPORTS = 64;
// task-6.29: superseded 5 s progress
// const u64 PROGRESS_INTERVAL_MS = 5000;
const u64 PROGRESS_INTERVAL_MS = 10000;
const uint32_t MAX_SECTIONS = 4096;

// ms_files keeps the image name
typedef char CachePathFits[sizeof(CACHE_PATH_LONGEST) <= sizeof(((CStreamingFile *)0)->m_name) ? 1 : -1]
    __attribute__((unused));

bool tablesSuspended;
bool tablesTried;
bool imageTried;
int32_t cacheImage = -1;
TexCache::PackHeader header;
TexCache::PackSection *sections;
TexCache::PackSlot *firstSlots;
uint32_t sectionCount;

FILE *tableFile;
int currentSection = -1;
bool sectionLoaded;
TexCache::PackSlot *slots;
uint32_t slotCount;
uint32_t largestNative;

unsigned imgHits, imgFallbacks, looseHits, looseFallbacks;
unsigned cacheTextures, cacheDegraded, decodedTextures, failedTextures;
unsigned long long cacheBytes;
unsigned reports;
u64 lastProgress;
std::set<std::string> reportedLoose;
// task-51: loose dictionary mipmap flag
RwStream *looseStream;
bool looseMipmaps;

void Report(const char *event, const char *source, const char *entry, const char *reason)
{
    if (reports > MAX_REPORTS)
        return;
    char detail[192];
    if (reports++ == MAX_REPORTS)
        snprintf(detail, sizeof(detail), "further reports are counted only");
    else
        snprintf(detail, sizeof(detail), "%s %s: %s", source, entry, reason);
    PortDiagEvent(event, detail);
}

void LogTotals(const char *stage, bool periodic)
{
    char detail[240];
    snprintf(detail, sizeof(detail),
             "%simg hit=%u fallback=%u; loose hit=%u fallback=%u; textures cache=%u (%lu KiB, %u degraded) "
             "decoded=%u failed=%u",
             stage, imgHits, imgFallbacks, looseHits, looseFallbacks, cacheTextures,
             (unsigned long)(cacheBytes / 1024), cacheDegraded, decodedTextures, failedTextures);
    // task-6.29: periodic totals are batched
    if (periodic)
        PortDiagReport("texcache", detail);
    else
        PortDiagEvent("texcache", detail);
}

void Progress(bool force)
{
    u64 now = osGetTime();
    if (!force && lastProgress && now - lastProgress < PROGRESS_INTERVAL_MS)
        return;
    lastProgress = now;
    // task-6.29: superseded immediate progress
    // LogTotals("");
    // PortMemorySnapshot("texcache");
    LogTotals("", true);
    PortMemoryReport("texcache");
}

bool ReadAt(FILE *file, uint64_t offset, void *data, size_t bytes)
{
    if (offset > 0x7fffffffu - bytes || fseek(file, (long)offset, SEEK_SET) != 0)
        return false;
    return fread(data, 1, bytes, file) == bytes;
}

void FreeSlots()
{
    free(slots);
    slots = NULL;
    slotCount = 0;
}

void FreeTables()
{
    FreeSlots();
    free(sections);
    free(firstSlots);
    sections = NULL;
    firstSlots = NULL;
    sectionCount = 0;
}

// Reads count slot records from index
int ReadSlots(FILE *file, uint32_t first, uint32_t count, TexCache::PackSlot *output)
{
    if (first > header.slotCount || count > header.slotCount - first)
        return TexCache::ERR_RANGE;
    uint8_t *raw = (uint8_t *)malloc((size_t)count * TexCache::SLOT_BYTES + 1);
    if (!raw)
        return TexCache::ERR_MEMORY;
    uint64_t offset = (uint64_t)header.slotTableSector * TexCache::SECTOR_BYTES + (uint64_t)first * TexCache::SLOT_BYTES;
    int status = ReadAt(file, offset, raw, (size_t)count * TexCache::SLOT_BYTES) ? TexCache::OK : TexCache::ERR_TRUNCATED;
    for (uint32_t i = 0; i < count && status == TexCache::OK; i++)
        status = TexCache::ReadSlot(raw + i * TexCache::SLOT_BYTES, &output[i]);
    free(raw);
    return status;
}

int LoadSections(FILE *file)
{
    if (!header.sectionCount || header.sectionCount > MAX_SECTIONS)
        return TexCache::ERR_RANGE;
    size_t bytes = (size_t)header.sectionCount * TexCache::SECTION_BYTES;
    uint8_t *raw = (uint8_t *)malloc(bytes);
    sections = (TexCache::PackSection *)calloc(header.sectionCount, sizeof(TexCache::PackSection));
    firstSlots = (TexCache::PackSlot *)calloc(header.sectionCount, sizeof(TexCache::PackSlot));
    if (!raw || !sections || !firstSlots) {
        free(raw);
        return TexCache::ERR_MEMORY;
    }
    sectionCount = header.sectionCount;
    int status = ReadAt(file, (uint64_t)header.sectionTableSector * TexCache::SECTOR_BYTES, raw, bytes)
                     ? TexCache::OK
                     : TexCache::ERR_TRUNCATED;
    for (uint32_t i = 0; i < sectionCount && status == TexCache::OK; i++)
        status = TexCache::ReadSection(raw + i * TexCache::SECTION_BYTES, &sections[i]);
    free(raw);
    // A loose section holds one slot
    for (uint32_t i = 0; i < sectionCount && status == TexCache::OK; i++)
        if (sections[i].kind == TexCache::SECTION_LOOSE && sections[i].slotCount == 1)
            status = ReadSlots(file, sections[i].firstSlot, 1, &firstSlots[i]);
    return status;
}

// Data-file lines end in spaces (CR)
void NormalizeSource(const char *path, char *output, size_t bytes)
{
    TexCache::NormalizePath(path, output, bytes);
    size_t length = strlen(output);
    while (length && (output[length - 1] == ' ' || output[length - 1] == '\t'))
        output[--length] = '\0';
}

int FindSection(const char *path, uint32_t kind)
{
    for (uint32_t i = 0; i < sectionCount; i++)
        if (sections[i].kind == kind && !strcmp(sections[i].path, path))
            return (int)i;
    return -1;
}

// Loads one archive's slots for its directory
bool SelectSection(const char *path)
{
    int index = FindSection(path, TexCache::SECTION_IMG);
    if (sectionLoaded && index == currentSection)
        return slots != NULL;
    FreeSlots();
    currentSection = index;
    sectionLoaded = true;
    if (index < 0) {
        Report("texcache fallback", path, "*", "archive not in the cache");
        return false;
    }
    uint32_t count = sections[index].slotCount;
    TexCache::PackSlot *loaded = (TexCache::PackSlot *)calloc(count ? count : 1, sizeof(TexCache::PackSlot));
    int status = loaded ? ReadSlots(tableFile, sections[index].firstSlot, count, loaded) : TexCache::ERR_MEMORY;
    if (status != TexCache::OK) {
        free(loaded);
        Report("texcache fallback", path, "*", TexCache::StatusText(status));
        return false;
    }
    slots = loaded;
    slotCount = count;
    return true;
}

std::string JoinCurrentDirectory(const char *path)
{
    if (strchr(path, ':'))
        return path;
    char cwd[256];
    if (!getcwd(cwd, sizeof(cwd)))
        return path;
    std::string joined(cwd);
    if (!joined.empty() && joined[joined.size() - 1] != '/' && joined[joined.size() - 1] != '\\')
        joined += '/';
    return joined + path;
}

bool LooseFallback(const char *relative, const char *reason)
{
    looseFallbacks++;
    if (reportedLoose.insert(relative).second)
        Report("texcache fallback", relative, "", reason);
    return false;
}

// Tables load on first use
// - the frontend opens loose dictionaries early
// - a missing cache is reported once
bool LoadTables()
{
    // task-56: stay unloaded without latching while conversion runs
    if (tablesSuspended)
        return false;
    if (tablesTried)
        return sections != NULL;
    tablesTried = true;
    // task-6.84: switch file: as with no cache
    if (PortTestTexCacheOffRequested()) {
        PortDiagEvent("texcache unavailable", "texcache-off switch; textures decode");
        return false;
    }
    FILE *file = fopen(PortTexCachePath(), "rb");
    if (!file) {
        char detail[96];
        snprintf(detail, sizeof(detail), "%s errno=%d", PortTexCachePath(), errno);
        PortDiagEvent("texcache unavailable", detail);
        return false;
    }
    uint8_t raw[TexCache::HEADER_BYTES];
    int status = ReadAt(file, 0, raw, sizeof(raw)) ? TexCache::ReadHeader(raw, sizeof(raw), &header)
                                                   : TexCache::ERR_TRUNCATED;
    if (status == TexCache::OK)
        status = LoadSections(file);
    if (status != TexCache::OK) {
        fclose(file);
        FreeTables();
        char detail[96];
        snprintf(detail, sizeof(detail), "%s: %s", PortTexCachePath(), TexCache::StatusText(status));
        PortDiagEvent("texcache unavailable", detail);
        return false;
    }
    tableFile = file;
    char detail[160];
    snprintf(detail, sizeof(detail), "sections=%u slots=%u format=%u.%u.%u conversion=%u.%u.%u",
             (unsigned)header.sectionCount, (unsigned)header.slotCount, header.formatMajor, header.formatMinor,
             header.formatPatch, header.conversionMajor, header.conversionMinor, header.conversionPatch);
    PortDiagEvent("texcache open", detail);
    return true;
}

RwStream *OpenCachedTxd(const char *path)
{
    if (!LoadTables())
        return NULL;
    std::string full = JoinCurrentDirectory(path);
    char normalized[256];
    NormalizeSource(full.c_str(), normalized, sizeof(normalized));
    size_t prefix = sizeof(DATA_PREFIX) - 1;
    if (strncmp(normalized, DATA_PREFIX, prefix) != 0) {
        LooseFallback(normalized, "outside the data directory");
        return NULL;
    }
    const char *relative = normalized + prefix;
    if (TexCache::IsExcludedSource(relative))
        return NULL;
    int index = FindSection(relative, TexCache::SECTION_LOOSE);
    if (index < 0) {
        LooseFallback(relative, "dictionary not in the cache");
        return NULL;
    }
    struct stat info;
    // task-6.103: superseded, the file checked twice
    // if (stat(ResolvePath(full.c_str()).c_str(), &info) != 0 ||
    //     (uint64_t)info.st_size != sections[index].sourceBytes) {
    if (!PortStatPath(full.c_str(), &info) || (uint64_t)info.st_size != sections[index].sourceBytes) {
        LooseFallback(relative, "stale entry");
        return NULL;
    }
    const TexCache::PackSlot &slot = firstSlots[index];
    if (!TexCache::SlotUsable(slot)) {
        LooseFallback(relative, "unusable entry");
        return NULL;
    }
    RwStream *stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, PortTexCachePath());
    if (!stream) {
        LooseFallback(relative, "cache open failed");
        return NULL;
    }
    if (!RwStreamSkip(stream, slot.nativeSector * TexCache::SECTOR_BYTES)) {
        RwStreamClose(stream, NULL);
        LooseFallback(relative, "cache seek failed");
        return NULL;
    }
    looseHits++;
    looseStream = stream;
    looseMipmaps = TexCache::LooseUsesMipmaps(relative);
    return stream;
}

int FailTexture(const char *name, const char *reason)
{
    failedTextures++;
    Report("texcache texture failed", name, "", reason);
    return 0;
}

}  // namespace

void PortTexCacheSetSuspended(bool suspended)
{
    tablesSuspended = suspended;
}

void PortTexCacheOpen()
{
    if (imageTried || !LoadTables())
        return;
    imageTried = true;
    int32_t image = CStreaming::AddImageToList(PortTexCachePath(), false);
    // Slot 0 is gta3.img, so 0 means full
    if (image <= 0) {
        PortDiagEvent("texcache image unavailable", "no free streaming image; IMG dictionaries decode");
        return;
    }
    cacheImage = image;
    char detail[32];
    snprintf(detail, sizeof(detail), "image=%d", (int)image);
    PortDiagEvent("texcache image", detail);
}

bool PortTexCacheRemap(const char *imagePath, const char *stem, unsigned int posn, unsigned int size, int *image,
                       unsigned int *nativePosn, unsigned int *nativeSize)
{
    if (cacheImage < 0 || !tableFile)
        return false;
    char path[64];
    NormalizeSource(imagePath, path, sizeof(path));
    if (TexCache::IsExcludedSource(path))
        return false;
    if (!SelectSection(path)) {
        imgFallbacks++;
        return false;
    }
    char name[32];
    snprintf(name, sizeof(name), "%s.txd", stem);
    const TexCache::PackSlot *slot = NULL;
    for (int i = TexCache::FindSlot(slots, slotCount, posn); i >= 0 && (uint32_t)i < slotCount; i++) {
        if (slots[i].sourceSector != posn)
            break;
        if (TexCache::SlotMatches(slots[i], name, posn, size)) {
            slot = &slots[i];
            break;
        }
    }
    if (!slot || !TexCache::SlotUsable(*slot)) {
        imgFallbacks++;
        Report("texcache fallback", path, name, !slot ? "missing or stale entry" : "unusable entry");
        return false;
    }
    *image = cacheImage;
    *nativePosn = slot->nativeSector;
    *nativeSize = slot->nativeSectors;
    if (slot->nativeSectors > largestNative)
        largestNative = slot->nativeSectors;
    imgHits++;
    return true;
}

void PortTexCacheDirectoriesLoaded()
{
    if (tableFile) {
        fclose(tableFile);
        tableFile = NULL;
    }
    FreeSlots();
    if (cacheImage < 0)
        return;
    char detail[96];
    snprintf(detail, sizeof(detail), "img hit=%u fallback=%u largest=%u sectors", imgHits, imgFallbacks,
             (unsigned)largestNative);
    PortDiagEvent("texcache directories", detail);
}

// Totals survive the 64-line report cap
void PortTexCacheReport(const char *stage, bool periodic)
{
    char prefix[32];
    snprintf(prefix, sizeof(prefix), "%s ", stage);
    LogTotals(prefix, periodic);
}

RwStream *PortTexCacheOpenTxd(const char *path)
{
    RwStream *stream = OpenCachedTxd(path);
    return stream ? stream : RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, path);
}

int PortTexCacheReadTexture(RwStream *stream, unsigned int length, const void *head, unsigned int headBytes,
                            RwTexture **texture)
{
    uint8_t raw[TexCache::NATIVE_HEADER_BYTES];
    if (headBytes < 4 || headBytes > sizeof(raw) || TexCache::Read32((const uint8_t *)head) != TexCache::NATIVE_PLATFORM) {
        decodedTextures++;
        Progress(false);
        return -1;
    }
    memcpy(raw, head, headBytes);
    if (RwStreamRead(stream, raw + headBytes, sizeof(raw) - headBytes) != sizeof(raw) - headBytes)
        return FailTexture("?", TexCache::StatusText(TexCache::ERR_TRUNCATED));
    TexCache::NativeHeader native;
    int status = TexCache::ReadNativeHeader(raw, length, &native);
    if (status != TexCache::OK)
        return FailTexture(native.name, TexCache::StatusText(status));

    // task-51: superseded
    // // Mip levels only where the source had them
    // unsigned levels = native.sourceLevels > 1 ? native.levels : 1;
    bool fromImg = stream->type == rwSTREAMMEMORY;
    bool fromMipLoose = !fromImg && stream == looseStream && looseMipmaps;
    unsigned levels = TexCache::CachedMipLevels(native.levels, native.sourceLevels, native.name, fromImg, fromMipLoose);
    uint32_t used = TexCache::ChainBytes(TexCache::Level0Bytes(native.gpuFormat, native.width, native.height), levels);
    uint32_t rest = length - TexCache::NATIVE_HEADER_BYTES - used;
    void *storage = NULL;
    size_t storageBytes = 0;
    RwRaster *raster = Port3dsCreateEtcRaster(native.name, native.width, native.height, (int)levels,
                                              (native.flags & TexCache::NATIVE_DECLARED_ALPHA) != 0,
                                              native.gpuFormat == TexCache::GPU_FORMAT_ETC1A4, &storage, &storageBytes);
    if (!raster)
        return FailTexture(native.name, "raster creation failed");
    if (storage) {
        unsigned long long start = PortCountersNow();
        if (storageBytes != used || RwStreamRead(stream, storage, used) != used) {
            RwRasterDestroy(raster);
            return FailTexture(native.name, "payload read failed");
        }
        PortCountersAdd(PORT_COST_TEXTURE, start);
        Port3dsEtcRasterLoaded(raster);
        cacheTextures++;
        cacheBytes += used;
    } else {
        // Degraded: the renderer counted it
        cacheDegraded++;
        rest += used;
    }
    if (rest && !RwStreamSkip(stream, rest)) {
        RwRasterDestroy(raster);
        return FailTexture(native.name, "payload skip failed");
    }

    RwTexture *result = RwTextureCreate(raster);
    if (!result) {
        RwRasterDestroy(raster);
        return FailTexture(native.name, "texture creation failed");
    }
    RwTextureSetName(result, native.name);
    RwTextureSetMaskName(result, native.mask);
    // task-51: superseded
    // RwTextureSetFilterMode(result, (RwTextureFilterMode)(native.filterAddressing & 0xff));
    RwTextureFilterMode filter = (RwTextureFilterMode)(native.filterAddressing & 0xff);
    if (levels > 1 && (filter == rwFILTERNEAREST || filter == rwFILTERLINEAR))
        filter = rwFILTERLINEARMIPLINEAR;
    RwTextureSetFilterMode(result, filter);
    RwTextureSetAddressingU(result, (RwTextureAddressMode)((native.filterAddressing >> 8) & 0xf));
    RwTextureSetAddressingV(result, (RwTextureAddressMode)((native.filterAddressing >> 12) & 0xf));
    *texture = result;
    Progress(false);
    return 1;
}
