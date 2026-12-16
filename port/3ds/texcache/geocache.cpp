#include "geocache.h"

#include <stdlib.h>
#include <string.h>

namespace GeoCache {

namespace {

const char MAGIC[8] = {'S', 'A', '3', 'D', 'S', 'G', 'E', 'O'};
const char ENTRY_MAGIC[4] = {'G', 'E', 'O', '1'};
const uint32_t IMG_HEADER_BYTES = 8;
const uint32_t IMG_ENTRY_BYTES = 32;
// Stack fallback chunk size when bulk heap allocation is unavailable.
const uint32_t SLOT_CHUNK = 64;
// Heap chunk size for sequential slot table reads and writes.
const uint32_t BULK_SLOT_CHUNK = 2048;

const char *const REASON_TEXT[REASON_COUNT] = {
    "valid",
    "missing",
    "not a geometry cache",
    "header checksum",
    "other container version",
    "other converter version",
    "other layout",
    "table out of range",
    "truncated",
    "section checksum",
    "archive without section",
    "entry without slot",
    "slot checksum",
    "not written yet",
    "other archive entry",
    "model file moved",
    "model file resized",
    "entry out of range",
    "entry truncated",
    "entry checksum",
    "entry format",
    "read or write failed",
    "out of memory",
};

uint64_t SectorsFor(uint64_t bytes)
{
    return (bytes + TexCache::SECTOR_BYTES - 1) / TexCache::SECTOR_BYTES;
}

uint32_t Align(uint32_t value, uint32_t alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

char Lower(char value)
{
    return value >= 'A' && value <= 'Z' ? (char)(value - 'A' + 'a') : value;
}

// Archive names: 24 bytes, case-insensitive
bool SameName(const char *left, const char *right)
{
    for (size_t i = 0; i < 24; i++) {
        if (Lower(left[i]) != Lower(right[i]))
            return false;
        if (!left[i])
            return true;
    }
    return true;
}

void CopyName(char *target, size_t size, const char *source)
{
    memset(target, 0, size);
    for (size_t i = 0; i + 1 < size && source[i]; i++)
        target[i] = source[i];
}

void WriteFloat(uint8_t *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, 4);
    TexCache::Write32(data, bits);
}

float ReadFloat(const uint8_t *data)
{
    uint32_t bits = TexCache::Read32(data);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

bool Seek(FILE *file, uint64_t offset)
{
    return offset <= 0x7fffffffu && fseek(file, (long)offset, SEEK_SET) == 0;
}

bool WriteAt(FILE *file, uint64_t offset, const void *data, size_t bytes)
{
    return Seek(file, offset) && fwrite(data, 1, bytes, file) == bytes;
}

// Read result: OK, TRUNCATED or IO
int ReadAt(FILE *file, uint64_t offset, void *data, size_t bytes)
{
    clearerr(file);
    if (!Seek(file, offset))
        return REASON_IO;
    size_t got = fread(data, 1, bytes, file);
    if (got == bytes)
        return REASON_OK;
    return ferror(file) ? REASON_IO : REASON_TRUNCATED;
}

bool FileBytes(FILE *file, uint64_t *bytes)
{
    clearerr(file);
    if (fseek(file, 0, SEEK_END) != 0)
        return false;
    long end = ftell(file);
    if (end < 0)
        return false;
    *bytes = (uint64_t)end;
    return true;
}

bool WriteZeros(FILE *file, uint64_t offset, uint64_t bytes)
{
    static const uint8_t zeros[TexCache::SECTOR_BYTES] = {0};
    if (!Seek(file, offset))
        return false;
    if (bytes == 0)
        return true;
    uint8_t *bulkZeros = NULL;
    size_t bufBytes = sizeof(zeros);
    if (bytes > sizeof(zeros)) {
        size_t want = (size_t)BULK_SLOT_CHUNK * TexCache::SLOT_BYTES;
        if (bytes < want)
            want = (size_t)bytes;
        bulkZeros = (uint8_t *)calloc(1, want);
        if (bulkZeros)
            bufBytes = want;
    }
    const uint8_t *src = bulkZeros ? bulkZeros : zeros;
    bool ok = true;
    while (bytes) {
        size_t chunk = bytes < bufBytes ? (size_t)bytes : bufBytes;
        if (fwrite(src, 1, chunk, file) != chunk) {
            ok = false;
            break;
        }
        bytes -= chunk;
    }
    free(bulkZeros);
    return ok;
}

void WriteFileHeader(const TexCache::PackHeader &header, uint8_t *output)
{
    memset(output, 0, TexCache::HEADER_BYTES);
    memcpy(output, MAGIC, sizeof(MAGIC));
    TexCache::Write16(output + 8, header.formatMajor);
    TexCache::Write16(output + 10, header.formatMinor);
    TexCache::Write16(output + 12, header.formatPatch);
    TexCache::Write16(output + 14, (uint16_t)TexCache::HEADER_BYTES);
    TexCache::Write16(output + 16, header.conversionMajor);
    TexCache::Write16(output + 18, header.conversionMinor);
    TexCache::Write16(output + 20, header.conversionPatch);
    TexCache::Write16(output + 22, header.generator);
    TexCache::Write32(output + 24, TexCache::SECTOR_BYTES);
    TexCache::Write32(output + 28, header.sectionCount);
    TexCache::Write32(output + 32, header.sectionTableSector);
    TexCache::Write32(output + 36, header.slotCount);
    TexCache::Write32(output + 40, header.slotTableSector);
    TexCache::Write32(output + 44, header.dataSector);
    TexCache::Write32(output + 48, TexCache::SECTION_BYTES);
    TexCache::Write32(output + 52, TexCache::SLOT_BYTES);
    TexCache::Write32(output + 56, header.flags);
    TexCache::Write32(output + 60, ENTRY_HEADER_BYTES);
    TexCache::Write32(output + 64, GROUP_BYTES);
    TexCache::Write32(output + 124, TexCache::Crc32(0, output, 124));
}

int ReadFileHeader(const uint8_t *data, TexCache::PackHeader *header)
{
    memset(header, 0, sizeof(*header));
    if (memcmp(data, MAGIC, sizeof(MAGIC)) != 0)
        return REASON_MAGIC;
    if (TexCache::Read32(data + 124) != TexCache::Crc32(0, data, 124))
        return REASON_HEADER_CHECKSUM;
    header->formatMajor = TexCache::Read16(data + 8);
    header->formatMinor = TexCache::Read16(data + 10);
    header->formatPatch = TexCache::Read16(data + 12);
    header->conversionMajor = TexCache::Read16(data + 16);
    header->conversionMinor = TexCache::Read16(data + 18);
    header->conversionPatch = TexCache::Read16(data + 20);
    header->generator = TexCache::Read16(data + 22);
    header->sectionCount = TexCache::Read32(data + 28);
    header->sectionTableSector = TexCache::Read32(data + 32);
    header->slotCount = TexCache::Read32(data + 36);
    header->slotTableSector = TexCache::Read32(data + 40);
    header->dataSector = TexCache::Read32(data + 44);
    header->flags = TexCache::Read32(data + 56);
    if (header->formatMajor != CONTAINER_MAJOR)
        return REASON_CONTAINER_VERSION;
    if (header->conversionMajor != CONVERTER_MAJOR || header->conversionMinor != CONVERTER_MINOR ||
        header->conversionPatch != CONVERTER_PATCH)
        return REASON_CONVERTER_VERSION;
    if (TexCache::Read16(data + 14) != TexCache::HEADER_BYTES || TexCache::Read32(data + 24) != TexCache::SECTOR_BYTES ||
        TexCache::Read32(data + 48) != TexCache::SECTION_BYTES || TexCache::Read32(data + 52) != TexCache::SLOT_BYTES ||
        TexCache::Read32(data + 60) != ENTRY_HEADER_BYTES || TexCache::Read32(data + 64) != GROUP_BYTES)
        return REASON_LAYOUT;
    uint64_t slotStart =
        (uint64_t)header->sectionTableSector + SectorsFor((uint64_t)header->sectionCount * TexCache::SECTION_BYTES);
    uint64_t dataStart =
        (uint64_t)header->slotTableSector + SectorsFor((uint64_t)header->slotCount * TexCache::SLOT_BYTES);
    if (header->sectionCount > MAX_SECTIONS || header->sectionTableSector < 1 || header->slotTableSector < slotStart ||
        header->dataSector < dataStart)
        return REASON_RANGE;
    return REASON_OK;
}

uint64_t SlotOffset(const Cache &cache, int section, uint32_t index)
{
    return (uint64_t)cache.header.slotTableSector * TexCache::SECTOR_BYTES +
           (uint64_t)(cache.sections[section].firstSlot + index) * TexCache::SLOT_BYTES;
}

}  // namespace

const char *ReasonText(int reason)
{
    return reason >= 0 && reason < REASON_COUNT ? REASON_TEXT[reason] : "unknown";
}

void Init(Cache *cache)
{
    memset(cache, 0, sizeof(*cache));
}

void Release(Cache *cache)
{
    free(cache->sections);
    Init(cache);
}

uint64_t DirectoryHash(const uint8_t *directory, uint32_t directoryBytes)
{
    return TexCache::Fnv1a64(TexCache::FNV_OFFSET, directory, directoryBytes);
}

int Create(FILE *file, const Archive *archives, uint32_t count, uint16_t generator, Cache *cache)
{
    Release(cache);
    if (!file)
        return REASON_IO;
    if (count > MAX_SECTIONS)
        return REASON_RANGE;
    TexCache::PackSection *sections =
        (TexCache::PackSection *)calloc(count ? count : 1, sizeof(TexCache::PackSection));
    if (!sections)
        return REASON_MEMORY;
    uint32_t slots = 0;
    for (uint32_t i = 0; i < count; i++) {
        // An unreadable directory gets no slots
        uint32_t entries = 0;
        if (TexCache::ReadImgCount(archives[i].directory, archives[i].directoryBytes, &entries) != TexCache::OK ||
            TexCache::ImgDirectoryBytes(entries) > archives[i].directoryBytes)
            entries = 0;
        TexCache::PackSection &section = sections[i];
        CopyName(section.path, sizeof(section.path), archives[i].path);
        section.kind = TexCache::SECTION_IMG;
        section.firstSlot = slots;
        section.slotCount = entries;
        section.sourceEntries = entries;
        section.sourceBytes = archives[i].directoryBytes;
        section.sourceDirectoryHash = DirectoryHash(archives[i].directory, archives[i].directoryBytes);
        slots += entries;
    }
    TexCache::PackHeader &header = cache->header;
    memset(&header, 0, sizeof(header));
    header.formatMajor = CONTAINER_MAJOR;
    header.formatMinor = CONTAINER_MINOR;
    header.formatPatch = CONTAINER_PATCH;
    header.conversionMajor = CONVERTER_MAJOR;
    header.conversionMinor = CONVERTER_MINOR;
    header.conversionPatch = CONVERTER_PATCH;
    header.generator = generator;
    header.sectionCount = count;
    header.sectionTableSector = 1;
    header.slotCount = slots;
    header.slotTableSector = header.sectionTableSector + (uint32_t)SectorsFor((uint64_t)count * TexCache::SECTION_BYTES);
    header.dataSector = header.slotTableSector + (uint32_t)SectorsFor((uint64_t)slots * TexCache::SLOT_BYTES);
    cache->sections = sections;
    cache->sectionCount = count;
    cache->appendSector = header.dataSector;

    uint8_t record[TexCache::HEADER_BYTES];
    bool ok = WriteZeros(file, 0, (uint64_t)header.dataSector * TexCache::SECTOR_BYTES);
    for (uint32_t i = 0; ok && i < count; i++) {
        TexCache::WriteSection(sections[i], record);
        ok = WriteAt(file, (uint64_t)TexCache::SECTOR_BYTES + (uint64_t)i * TexCache::SECTION_BYTES, record,
                     TexCache::SECTION_BYTES);
    }
    // Slots in chunks: name, position, size
    uint32_t maxSectionSlots = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (sections[i].slotCount > maxSectionSlots)
            maxSectionSlots = sections[i].slotCount;
    }
    uint32_t wantSlots = maxSectionSlots < BULK_SLOT_CHUNK ? maxSectionSlots : BULK_SLOT_CHUNK;
    uint8_t *heapChunk = wantSlots > SLOT_CHUNK ? (uint8_t *)malloc((size_t)wantSlots * TexCache::SLOT_BYTES) : NULL;
    uint8_t fallbackChunk[SLOT_CHUNK * TexCache::SLOT_BYTES];
    uint8_t *chunk = heapChunk ? heapChunk : fallbackChunk;
    uint32_t chunkSlots = heapChunk ? wantSlots : SLOT_CHUNK;
    for (uint32_t i = 0; ok && i < count; i++) {
        for (uint32_t first = 0; ok && first < sections[i].slotCount; first += chunkSlots) {
            uint32_t n = sections[i].slotCount - first < chunkSlots ? sections[i].slotCount - first : chunkSlots;
            for (uint32_t k = 0; k < n; k++) {
                const uint8_t *source = archives[i].directory + IMG_HEADER_BYTES + (first + k) * IMG_ENTRY_BYTES;
                TexCache::PackSlot slot;
                memset(&slot, 0, sizeof(slot));
                memcpy(slot.name, source + 8, sizeof(slot.name));
                uint16_t streaming = TexCache::Read16(source + 4);
                uint16_t archive = TexCache::Read16(source + 6);
                slot.sourceSector = TexCache::Read32(source);
                slot.sourceSectors = archive ? archive : streaming;
                slot.state = TexCache::SLOT_EMPTY;
                TexCache::WriteSlot(slot, chunk + k * TexCache::SLOT_BYTES);
            }
            ok = WriteAt(file, SlotOffset(*cache, (int)i, first), chunk, (size_t)n * TexCache::SLOT_BYTES);
        }
    }
    free(heapChunk);
    // Commit header last so any crash before table completion fails Open.
    WriteFileHeader(header, record);
    ok = ok && fflush(file) == 0 && WriteAt(file, 0, record, sizeof(record)) && fflush(file) == 0;
    if (!ok) {
        Release(cache);
        return REASON_IO;
    }
    return REASON_OK;
}

int Open(FILE *file, Cache *cache)
{
    Release(cache);
    if (!file)
        return REASON_MISSING;
    uint8_t record[TexCache::HEADER_BYTES];
    int status = ReadAt(file, 0, record, sizeof(record));
    if (status != REASON_OK)
        return status;
    status = ReadFileHeader(record, &cache->header);
    if (status != REASON_OK)
        return status;
    uint64_t bytes;
    if (!FileBytes(file, &bytes))
        return REASON_IO;
    if (bytes < (uint64_t)cache->header.dataSector * TexCache::SECTOR_BYTES)
        return REASON_TRUNCATED;
    uint32_t count = cache->header.sectionCount;
    TexCache::PackSection *sections =
        (TexCache::PackSection *)calloc(count ? count : 1, sizeof(TexCache::PackSection));
    if (!sections)
        return REASON_MEMORY;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t data[TexCache::SECTION_BYTES];
        status = ReadAt(file, (uint64_t)cache->header.sectionTableSector * TexCache::SECTOR_BYTES +
                                  (uint64_t)i * TexCache::SECTION_BYTES,
                        data, sizeof(data));
        if (status == REASON_OK && TexCache::ReadSection(data, &sections[i]) != TexCache::OK)
            status = REASON_SECTION_CHECKSUM;
        if (status == REASON_OK && ((uint64_t)sections[i].firstSlot + sections[i].slotCount > cache->header.slotCount ||
                                    sections[i].kind != TexCache::SECTION_IMG))
            status = REASON_RANGE;
        if (status != REASON_OK) {
            free(sections);
            return status;
        }
    }
    cache->sections = sections;
    cache->sectionCount = count;
    cache->appendSector = SectorsFor(bytes);
    return REASON_OK;
}

bool MatchesArchives(const Cache &cache, const Archive *archives, uint32_t count)
{
    if (cache.sectionCount != count)
        return false;
    if (count > 0 && !archives)
        return false;
    for (uint32_t i = 0; i < count; i++) {
        const TexCache::PackSection &sec = cache.sections[i];
        char expected[64];
        CopyName(expected, sizeof(expected), archives[i].path ? archives[i].path : "");
        if (sec.kind != TexCache::SECTION_IMG || strncmp(sec.path, expected, sizeof(sec.path)) != 0)
            return false;
        uint32_t entries = 0;
        if (TexCache::ReadImgCount(archives[i].directory, archives[i].directoryBytes, &entries) != TexCache::OK ||
            TexCache::ImgDirectoryBytes(entries) > archives[i].directoryBytes)
            entries = 0;
        if (sec.sourceEntries != entries || sec.slotCount != entries ||
            sec.sourceBytes != archives[i].directoryBytes ||
            sec.sourceDirectoryHash != DirectoryHash(archives[i].directory, archives[i].directoryBytes))
            return false;
    }
    return true;
}

int OpenOrCreate(const char *path, const Archive *archives, uint32_t count, uint16_t generator, Cache *cache,
                 FILE **outFile, bool *rebuilt)
{
    if (outFile)
        *outFile = NULL;
    if (rebuilt)
        *rebuilt = false;
    Release(cache);
    if (!path || !outFile || (count > 0 && !archives))
        return REASON_MISSING;
    FILE *file = fopen(path, "r+b");
    if (file) {
        // Disable stdio buffering so each seek and read issues one raw transfer.
        setvbuf(file, NULL, _IONBF, 0);
        int status = Open(file, cache);
        if (status == REASON_OK && MatchesArchives(*cache, archives, count)) {
            *outFile = file;
            return REASON_OK;
        }
        Release(cache);
        fclose(file);
    }
    file = fopen(path, "w+b");
    if (!file)
        return REASON_IO;
    setvbuf(file, NULL, _IONBF, 0);
    int status = Create(file, archives, count, generator, cache);
    if (status != REASON_OK) {
        Release(cache);
        fclose(file);
        remove(path);
        return status;
    }
    *outFile = file;
    if (rebuilt)
        *rebuilt = true;
    return REASON_OK;
}

int FindSection(const Cache &cache, const char *path)
{
    for (uint32_t i = 0; i < cache.sectionCount; i++)
        if (!strncmp(cache.sections[i].path, path, sizeof(cache.sections[i].path) - 1))
            return (int)i;
    return -1;
}

int ReadSlot(FILE *file, const Cache &cache, int section, uint32_t index, TexCache::PackSlot *slot)
{
    memset(slot, 0, sizeof(*slot));
    if (section < 0 || (uint32_t)section >= cache.sectionCount || index >= cache.sections[section].slotCount)
        return REASON_NO_SLOT;
    uint8_t data[TexCache::SLOT_BYTES];
    int status = ReadAt(file, SlotOffset(cache, section, index), data, sizeof(data));
    if (status != REASON_OK)
        return status;
    return TexCache::ReadSlot(data, slot) == TexCache::OK ? REASON_OK : REASON_SLOT_CHECKSUM;
}

int ReadSlots(FILE *file, const Cache &cache, int section, uint32_t first, uint32_t count, TexCache::PackSlot *slots,
              int *statuses)
{
    if (!file || (!slots && count > 0) || (!statuses && count > 0))
        return REASON_IO;
    if (section < 0 || (uint32_t)section >= cache.sectionCount)
        return REASON_NO_SECTION;
    uint32_t slotCount = cache.sections[section].slotCount;
    if (first > slotCount || count > slotCount - first)
        return REASON_NO_SLOT;
    if (count == 0)
        return REASON_OK;
    if (sizeof(TexCache::PackSlot) >= TexCache::SLOT_BYTES) {
        // Reuse caller slot storage for raw reads, decoding backwards to avoid overlap.
        uint32_t offset = 0;
        while (offset < count) {
            uint32_t n = count - offset < BULK_SLOT_CHUNK ? count - offset : BULK_SLOT_CHUNK;
            uint8_t *raw = (uint8_t *)&slots[offset];
            int status =
                ReadAt(file, SlotOffset(cache, section, first + offset), raw, (size_t)n * TexCache::SLOT_BYTES);
            if (status != REASON_OK)
                return status;
            for (uint32_t k = n; k > 0; k--) {
                uint32_t idx = k - 1;
                TexCache::PackSlot decoded;
                memset(&decoded, 0, sizeof(decoded));
                statuses[offset + idx] =
                    TexCache::ReadSlot(raw + idx * TexCache::SLOT_BYTES, &decoded) == TexCache::OK
                        ? REASON_OK
                        : REASON_SLOT_CHECKSUM;
                slots[offset + idx] = decoded;
            }
            offset += n;
        }
        return REASON_OK;
    }
    uint32_t wantSlots = count < BULK_SLOT_CHUNK ? count : BULK_SLOT_CHUNK;
    uint8_t *heapChunk = wantSlots > SLOT_CHUNK ? (uint8_t *)malloc((size_t)wantSlots * TexCache::SLOT_BYTES) : NULL;
    uint8_t fallbackChunk[SLOT_CHUNK * TexCache::SLOT_BYTES];
    uint8_t *chunk = heapChunk ? heapChunk : fallbackChunk;
    uint32_t chunkSlots = heapChunk ? wantSlots : SLOT_CHUNK;
    uint32_t offset = 0;
    while (offset < count) {
        uint32_t n = count - offset < chunkSlots ? count - offset : chunkSlots;
        int status = ReadAt(file, SlotOffset(cache, section, first + offset), chunk, (size_t)n * TexCache::SLOT_BYTES);
        if (status != REASON_OK) {
            free(heapChunk);
            return status;
        }
        for (uint32_t k = 0; k < n; k++) {
            TexCache::PackSlot *out = &slots[offset + k];
            memset(out, 0, sizeof(*out));
            statuses[offset + k] =
                TexCache::ReadSlot(chunk + k * TexCache::SLOT_BYTES, out) == TexCache::OK ? REASON_OK
                                                                                           : REASON_SLOT_CHECKSUM;
        }
        offset += n;
    }
    free(heapChunk);
    return REASON_OK;
}

int CheckSlot(const TexCache::PackSlot &slot, const char *name, uint32_t sector, uint32_t sectors)
{
    if (!SameName(slot.name, name))
        return REASON_RENAMED;
    if (slot.sourceSector != sector)
        return REASON_MOVED;
    if (slot.sourceSectors != sectors)
        return REASON_RESIZED;
    if (slot.state != TexCache::SLOT_CONVERTED)
        return REASON_EMPTY;
    if (slot.nativeSector == 0 || slot.nativeBytes < ENTRY_HEADER_BYTES ||
        slot.nativeSectors != SectorsFor(slot.nativeBytes))
        return REASON_ENTRY_RANGE;
    return REASON_OK;
}

int ReadEntry(FILE *file, const Cache &cache, const TexCache::PackSlot &slot, TexCache::Buffer *entry)
{
    entry->Clear();
    if (slot.nativeSector < cache.header.dataSector)
        return REASON_ENTRY_RANGE;
    if ((uint64_t)slot.nativeSector + slot.nativeSectors > cache.appendSector)
        return REASON_ENTRY_TRUNCATED;
    uint8_t *data = entry->Grow(slot.nativeBytes);
    if (!data)
        return REASON_MEMORY;
    int status = ReadAt(file, (uint64_t)slot.nativeSector * TexCache::SECTOR_BYTES, data, slot.nativeBytes);
    if (status == REASON_TRUNCATED)
        status = REASON_ENTRY_TRUNCATED;
    if (status == REASON_OK && TexCache::Crc32(0, data, slot.nativeBytes) != slot.nativeCrc)
        status = REASON_ENTRY_CHECKSUM;
    if (status != REASON_OK)
        entry->Clear();
    return status;
}

int AppendEntry(FILE *file, Cache *cache, int section, uint32_t index, const char *name, uint32_t sector,
                uint32_t sectors, const uint8_t *entry, uint32_t bytes)
{
    if (section < 0 || (uint32_t)section >= cache->sectionCount || index >= cache->sections[section].slotCount)
        return REASON_NO_SLOT;
    if (bytes < ENTRY_HEADER_BYTES)
        return REASON_ENTRY_FORMAT;
    uint64_t start = cache->appendSector;
    uint32_t used = (uint32_t)SectorsFor(bytes);
    if (start + used > 0x7fffffffu / TexCache::SECTOR_BYTES)
        return REASON_RANGE;
    uint64_t offset = start * TexCache::SECTOR_BYTES;
    bool ok = WriteAt(file, offset, entry, bytes) &&
              WriteZeros(file, offset + bytes, (uint64_t)used * TexCache::SECTOR_BYTES - bytes) && fflush(file) == 0;
    if (!ok)
        return REASON_IO;
    TexCache::PackSlot slot;
    memset(&slot, 0, sizeof(slot));
    CopyName(slot.name, sizeof(slot.name), name);
    slot.sourceSector = sector;
    slot.sourceSectors = sectors;
    slot.nativeSector = (uint32_t)start;
    slot.nativeSectors = used;
    slot.nativeBytes = bytes;
    slot.nativeCrc = TexCache::Crc32(0, entry, bytes);
    slot.textureCount = (uint16_t)TexCache::Read32(entry + 32);
    slot.state = TexCache::SLOT_CONVERTED;
    uint8_t record[TexCache::SLOT_BYTES];
    TexCache::WriteSlot(slot, record);
    ok = WriteAt(file, SlotOffset(*cache, section, index), record, sizeof(record)) && fflush(file) == 0;
    if (!ok)
        return REASON_IO;
    cache->appendSector = start + used;
    return REASON_OK;
}

int Lookup(FILE *file, const Cache &cache, const char *path, uint32_t index, const char *name, uint32_t sector,
           uint32_t sectors, TexCache::Buffer *entry)
{
    entry->Clear();
    int section = FindSection(cache, path);
    if (section < 0)
        return REASON_NO_SECTION;
    TexCache::PackSlot slot;
    int status = ReadSlot(file, cache, section, index, &slot);
    if (status == REASON_OK)
        status = CheckSlot(slot, name, sector, sectors);
    if (status == REASON_OK)
        status = ReadEntry(file, cache, slot, entry);
    EntryView view;
    if (status == REASON_OK && ParseEntry(entry->Data(), (uint32_t)entry->Size(), &view) != REASON_OK)
        status = REASON_ENTRY_FORMAT;
    if (status != REASON_OK)
        entry->Clear();
    return status;
}

int BuildEntry(const EntryInfo &info, const Group *groups, uint32_t groupCount, const void *effects,
               uint32_t effectBytes, uint32_t effectCount, const void *vertices, const uint16_t *indices,
               TexCache::Buffer *entry)
{
    entry->Clear();
    if (info.vertexCount > MAX_VERTICES || groupCount > MAX_GROUPS || info.vertexStride < 12 || info.vertexStride > 64)
        return REASON_ENTRY_FORMAT;
    for (uint32_t i = 0; i < groupCount; i++) {
        if ((uint64_t)groups[i].firstIndex + groups[i].indexCount > info.indexCount ||
            groups[i].primitive > PRIMITIVE_TRIANGLE_FAN)
            return REASON_ENTRY_FORMAT;
    }
    uint32_t effectOffset = ENTRY_HEADER_BYTES + groupCount * GROUP_BYTES;
    uint32_t blockOffset = Align(effectOffset + effectBytes, BLOCK_ALIGNMENT);
    uint32_t vertexBytes = info.vertexCount * info.vertexStride;
    uint32_t blockBytes = vertexBytes + info.indexCount * 2;
    uint8_t *data = entry->Grow(blockOffset + blockBytes);
    if (!data)
        return REASON_MEMORY;
    memset(data, 0, blockOffset);
    memcpy(data, ENTRY_MAGIC, sizeof(ENTRY_MAGIC));
    TexCache::Write16(data + 4, (uint16_t)ENTRY_HEADER_BYTES);
    TexCache::Write16(data + 6, (uint16_t)GROUP_BYTES);
    TexCache::Write32(data + 8, info.flags);
    TexCache::Write32(data + 12, info.geometryFlags);
    TexCache::Write32(data + 16, info.pipeline);
    TexCache::Write32(data + 20, info.vertexCount);
    TexCache::Write32(data + 24, info.vertexStride);
    TexCache::Write32(data + 28, info.indexCount);
    TexCache::Write32(data + 32, groupCount);
    TexCache::Write32(data + 36, effectCount);
    TexCache::Write32(data + 40, effectBytes);
    TexCache::Write32(data + 44, effectOffset);
    TexCache::Write32(data + 48, blockOffset);
    TexCache::Write32(data + 52, blockBytes);
    for (int i = 0; i < 4; i++)
        WriteFloat(data + 56 + i * 4, info.sphere[i]);
    for (int i = 0; i < 3; i++) {
        WriteFloat(data + 72 + i * 4, info.boxMin[i]);
        WriteFloat(data + 84 + i * 4, info.boxMax[i]);
        WriteFloat(data + 96 + i * 4, info.posOffset[i]);
        WriteFloat(data + 108 + i * 4, info.posScale[i]);
    }
    for (int i = 0; i < 2; i++) {
        WriteFloat(data + 120 + i * 4, info.uvOffset[i]);
        WriteFloat(data + 128 + i * 4, info.uvScale[i]);
    }
    for (uint32_t g = 0; g < groupCount; g++) {
        uint8_t *out = data + ENTRY_HEADER_BYTES + g * GROUP_BYTES;
        const Group &group = groups[g];
        TexCache::Write32(out, group.firstIndex);
        TexCache::Write32(out + 4, group.indexCount);
        out[8] = group.primitive;
        out[9] = group.vertexAlpha;
        memcpy(out + 12, group.color, 4);
        WriteFloat(out + 16, group.ambient);
        WriteFloat(out + 20, group.specular);
        WriteFloat(out + 24, group.diffuse);
        TexCache::Write32(out + 28, group.materialFlags);
        CopyName((char *)out + 32, 32, group.texture);
        CopyName((char *)out + 64, 32, group.mask);
    }
    if (effectBytes)
        memcpy(data + effectOffset, effects, effectBytes);
    if (vertexBytes)
        memcpy(data + blockOffset, vertices, vertexBytes);
    for (uint32_t i = 0; i < info.indexCount; i++)
        TexCache::Write16(data + blockOffset + vertexBytes + i * 2, indices[i]);
    return REASON_OK;
}

int ParseEntry(const uint8_t *data, uint32_t bytes, EntryView *view)
{
    memset(view, 0, sizeof(*view));
    if (bytes < ENTRY_HEADER_BYTES || memcmp(data, ENTRY_MAGIC, sizeof(ENTRY_MAGIC)) != 0 ||
        TexCache::Read16(data + 4) != ENTRY_HEADER_BYTES || TexCache::Read16(data + 6) != GROUP_BYTES)
        return REASON_ENTRY_FORMAT;
    EntryInfo &info = view->info;
    info.flags = TexCache::Read32(data + 8);
    info.geometryFlags = TexCache::Read32(data + 12);
    info.pipeline = TexCache::Read32(data + 16);
    info.vertexCount = TexCache::Read32(data + 20);
    info.vertexStride = TexCache::Read32(data + 24);
    info.indexCount = TexCache::Read32(data + 28);
    for (int i = 0; i < 4; i++)
        info.sphere[i] = ReadFloat(data + 56 + i * 4);
    for (int i = 0; i < 3; i++) {
        info.boxMin[i] = ReadFloat(data + 72 + i * 4);
        info.boxMax[i] = ReadFloat(data + 84 + i * 4);
        info.posOffset[i] = ReadFloat(data + 96 + i * 4);
        info.posScale[i] = ReadFloat(data + 108 + i * 4);
    }
    for (int i = 0; i < 2; i++) {
        info.uvOffset[i] = ReadFloat(data + 120 + i * 4);
        info.uvScale[i] = ReadFloat(data + 128 + i * 4);
    }
    uint32_t groupCount = TexCache::Read32(data + 32);
    uint32_t effectBytes = TexCache::Read32(data + 40);
    uint32_t effectOffset = TexCache::Read32(data + 44);
    uint32_t blockOffset = TexCache::Read32(data + 48);
    uint32_t blockBytes = TexCache::Read32(data + 52);
    if (info.vertexCount > MAX_VERTICES || groupCount > MAX_GROUPS || info.vertexStride < 12 ||
        info.vertexStride > 64 || info.indexCount > bytes / 2)
        return REASON_ENTRY_FORMAT;
    if (effectOffset != ENTRY_HEADER_BYTES + groupCount * GROUP_BYTES || effectBytes > bytes ||
        blockOffset != Align(effectOffset + effectBytes, BLOCK_ALIGNMENT) ||
        blockBytes != info.vertexCount * info.vertexStride + info.indexCount * 2 ||
        (uint64_t)blockOffset + blockBytes != bytes)
        return REASON_ENTRY_FORMAT;
    for (uint32_t g = 0; g < groupCount; g++) {
        const uint8_t *group = data + ENTRY_HEADER_BYTES + g * GROUP_BYTES;
        if ((uint64_t)TexCache::Read32(group) + TexCache::Read32(group + 4) > info.indexCount ||
            group[8] > PRIMITIVE_TRIANGLE_FAN)
            return REASON_ENTRY_FORMAT;
    }
    view->groupCount = groupCount;
    view->groups = data + ENTRY_HEADER_BYTES;
    view->effects = data + effectOffset;
    view->effectBytes = effectBytes;
    view->effectCount = TexCache::Read32(data + 36);
    view->block = data + blockOffset;
    view->blockBytes = blockBytes;
    return REASON_OK;
}

void ReadGroup(const EntryView &view, uint32_t index, Group *group)
{
    memset(group, 0, sizeof(*group));
    if (index >= view.groupCount)
        return;
    const uint8_t *in = view.groups + index * GROUP_BYTES;
    group->firstIndex = TexCache::Read32(in);
    group->indexCount = TexCache::Read32(in + 4);
    group->primitive = in[8];
    group->vertexAlpha = in[9];
    memcpy(group->color, in + 12, 4);
    group->ambient = ReadFloat(in + 16);
    group->specular = ReadFloat(in + 20);
    group->diffuse = ReadFloat(in + 24);
    group->materialFlags = TexCache::Read32(in + 28);
    memcpy(group->texture, in + 32, 31);
    memcpy(group->mask, in + 64, 31);
}

bool WriteEffect(const EffectRecord &record, uint8_t *out)
{
    if (!out)
        return false;
    memset(out, 0, EFFECT_RECORD_BYTES);
    for (int i = 0; i < 3; i++)
        WriteFloat(out + i * 4, record.pos[i]);
    out[12] = record.type;
    switch (record.type) {
    case EFFECT_LIGHT:
        memcpy(out + 16, record.attr.light.color, 4);
        WriteFloat(out + 20, record.attr.light.lodDistance);
        WriteFloat(out + 24, record.attr.light.size);
        WriteFloat(out + 28, record.attr.light.coronaSize);
        WriteFloat(out + 32, record.attr.light.shadowSize);
        TexCache::Write16(out + 36, record.attr.light.flags);
        out[38] = record.attr.light.flashiness;
        out[39] = record.attr.light.reflectionType;
        out[40] = record.attr.light.lensFlareType;
        out[41] = record.attr.light.shadowAlpha;
        out[42] = record.attr.light.shadowDepth;
        memcpy(out + 43, &record.attr.light.lightDirX, 1);
        memcpy(out + 44, &record.attr.light.lightDirY, 1);
        memcpy(out + 45, &record.attr.light.lightDirZ, 1);
        CopyName((char *)out + 48, 32, record.attr.light.coronaTex);
        CopyName((char *)out + 80, 32, record.attr.light.shadowTex);
        return true;
    case EFFECT_PARTICLE:
        CopyName((char *)out + 16, 24, record.attr.particle.name);
        return true;
    case EFFECT_PEDQUEUE:
        for (int i = 0; i < 3; i++) {
            WriteFloat(out + 16 + i * 4, record.attr.pedQueue.queueDir[i]);
            WriteFloat(out + 28 + i * 4, record.attr.pedQueue.useDir[i]);
            WriteFloat(out + 40 + i * 4, record.attr.pedQueue.forwardDir[i]);
        }
        out[52] = record.attr.pedQueue.queueType;
        out[53] = record.attr.pedQueue.interest;
        out[54] = record.attr.pedQueue.lookAt;
        out[55] = record.attr.pedQueue.flags;
        memcpy(out + 56, record.attr.pedQueue.scriptName, 8);
        return true;
    case EFFECT_SUNGLARE:
        return true;
    case EFFECT_INTERIOR:
        out[16] = record.attr.interior.interiorType;
        memcpy(out + 17, &record.attr.interior.group, 1);
        out[18] = record.attr.interior.width;
        out[19] = record.attr.interior.depth;
        out[20] = record.attr.interior.height;
        memcpy(out + 21, &record.attr.interior.door, 1);
        memcpy(out + 22, &record.attr.interior.lDoorStart, 1);
        memcpy(out + 23, &record.attr.interior.lDoorEnd, 1);
        memcpy(out + 24, &record.attr.interior.rDoorStart, 1);
        memcpy(out + 25, &record.attr.interior.rDoorEnd, 1);
        memcpy(out + 26, &record.attr.interior.tDoorStart, 1);
        memcpy(out + 27, &record.attr.interior.tDoorEnd, 1);
        memcpy(out + 28, &record.attr.interior.lWindowStart, 1);
        memcpy(out + 29, &record.attr.interior.lWindowEnd, 1);
        memcpy(out + 30, &record.attr.interior.rWindowStart, 1);
        memcpy(out + 31, &record.attr.interior.rWindowEnd, 1);
        memcpy(out + 32, &record.attr.interior.tWindowStart, 1);
        memcpy(out + 33, &record.attr.interior.tWindowEnd, 1);
        memcpy(out + 34, record.attr.interior.noGoLeft, 3);
        memcpy(out + 37, record.attr.interior.noGoBottom, 3);
        memcpy(out + 40, record.attr.interior.noGoWidth, 3);
        memcpy(out + 43, record.attr.interior.noGoDepth, 3);
        out[46] = record.attr.interior.seed;
        out[47] = record.attr.interior.status;
        WriteFloat(out + 48, record.attr.interior.rot);
        return true;
    case EFFECT_ENTRYEXIT:
        WriteFloat(out + 16, record.attr.entryExit.prot);
        WriteFloat(out + 20, record.attr.entryExit.wx);
        WriteFloat(out + 24, record.attr.entryExit.wy);
        WriteFloat(out + 28, record.attr.entryExit.spawnx);
        WriteFloat(out + 32, record.attr.entryExit.spawny);
        WriteFloat(out + 36, record.attr.entryExit.spawnz);
        WriteFloat(out + 40, record.attr.entryExit.spawnrot);
        {
            uint16_t rawArea = 0;
            memcpy(&rawArea, &record.attr.entryExit.areacode, 2);
            TexCache::Write16(out + 44, rawArea);
        }
        out[46] = record.attr.entryExit.flags;
        out[47] = record.attr.entryExit.extracol;
        memcpy(out + 48, record.attr.entryExit.title, 8);
        out[56] = record.attr.entryExit.openTime;
        out[57] = record.attr.entryExit.shutTime;
        out[58] = record.attr.entryExit.extraFlags;
        return true;
    case EFFECT_ROADSIGN:
        WriteFloat(out + 16, record.attr.roadsign.width);
        WriteFloat(out + 20, record.attr.roadsign.height);
        WriteFloat(out + 24, record.attr.roadsign.rotX);
        WriteFloat(out + 28, record.attr.roadsign.rotY);
        WriteFloat(out + 32, record.attr.roadsign.rotZ);
        TexCache::Write16(out + 36, record.attr.roadsign.flags);
        out[38] = record.attr.roadsign.hasText ? 1 : 0;
        if (record.attr.roadsign.hasText)
            memcpy(out + 40, record.attr.roadsign.text, 64);
        return true;
    case EFFECT_TRIGGERPOINT: {
        uint32_t rawIndex = 0;
        memcpy(&rawIndex, &record.attr.triggerPoint.index, 4);
        TexCache::Write32(out + 16, rawIndex);
        return true;
    }
    case EFFECT_COVERPOINT:
        WriteFloat(out + 16, record.attr.coverPoint.dirX);
        WriteFloat(out + 20, record.attr.coverPoint.dirY);
        memcpy(out + 24, &record.attr.coverPoint.usage, 1);
        return true;
    case EFFECT_ESCALATOR:
        for (int i = 0; i < 3; i++) {
            WriteFloat(out + 16 + i * 4, record.attr.escalator.coors1[i]);
            WriteFloat(out + 28 + i * 4, record.attr.escalator.coors2[i]);
            WriteFloat(out + 40 + i * 4, record.attr.escalator.coors3[i]);
        }
        out[52] = record.attr.escalator.goingUp ? 1 : 0;
        return true;
    default:
        return false;
    }
}

int ReadEffect(const EntryView &view, uint32_t index, EffectRecord *out)
{
    if (!out)
        return REASON_ENTRY_FORMAT;
    memset(out, 0, sizeof(*out));
    if (index >= view.effectCount)
        return REASON_RANGE;
    if ((uint64_t)view.effectCount * EFFECT_RECORD_BYTES != view.effectBytes || !view.effects)
        return REASON_ENTRY_FORMAT;
    const uint8_t *in = view.effects + (size_t)index * EFFECT_RECORD_BYTES;
    for (int i = 0; i < 3; i++)
        out->pos[i] = ReadFloat(in + i * 4);
    out->type = in[12];
    switch (out->type) {
    case EFFECT_LIGHT:
        memcpy(out->attr.light.color, in + 16, 4);
        out->attr.light.lodDistance = ReadFloat(in + 20);
        out->attr.light.size = ReadFloat(in + 24);
        out->attr.light.coronaSize = ReadFloat(in + 28);
        out->attr.light.shadowSize = ReadFloat(in + 32);
        out->attr.light.flags = TexCache::Read16(in + 36);
        out->attr.light.flashiness = in[38];
        out->attr.light.reflectionType = in[39];
        out->attr.light.lensFlareType = in[40];
        out->attr.light.shadowAlpha = in[41];
        out->attr.light.shadowDepth = in[42];
        memcpy(&out->attr.light.lightDirX, in + 43, 1);
        memcpy(&out->attr.light.lightDirY, in + 44, 1);
        memcpy(&out->attr.light.lightDirZ, in + 45, 1);
        memcpy(out->attr.light.coronaTex, in + 48, 31);
        memcpy(out->attr.light.shadowTex, in + 80, 31);
        return REASON_OK;
    case EFFECT_PARTICLE:
        memcpy(out->attr.particle.name, in + 16, 23);
        return REASON_OK;
    case EFFECT_PEDQUEUE:
        for (int i = 0; i < 3; i++) {
            out->attr.pedQueue.queueDir[i] = ReadFloat(in + 16 + i * 4);
            out->attr.pedQueue.useDir[i] = ReadFloat(in + 28 + i * 4);
            out->attr.pedQueue.forwardDir[i] = ReadFloat(in + 40 + i * 4);
        }
        out->attr.pedQueue.queueType = in[52];
        out->attr.pedQueue.interest = in[53];
        out->attr.pedQueue.lookAt = in[54];
        out->attr.pedQueue.flags = in[55];
        memcpy(out->attr.pedQueue.scriptName, in + 56, 8);
        return REASON_OK;
    case EFFECT_SUNGLARE:
        return REASON_OK;
    case EFFECT_INTERIOR:
        out->attr.interior.interiorType = in[16];
        memcpy(&out->attr.interior.group, in + 17, 1);
        out->attr.interior.width = in[18];
        out->attr.interior.depth = in[19];
        out->attr.interior.height = in[20];
        memcpy(&out->attr.interior.door, in + 21, 1);
        memcpy(&out->attr.interior.lDoorStart, in + 22, 1);
        memcpy(&out->attr.interior.lDoorEnd, in + 23, 1);
        memcpy(&out->attr.interior.rDoorStart, in + 24, 1);
        memcpy(&out->attr.interior.rDoorEnd, in + 25, 1);
        memcpy(&out->attr.interior.tDoorStart, in + 26, 1);
        memcpy(&out->attr.interior.tDoorEnd, in + 27, 1);
        memcpy(&out->attr.interior.lWindowStart, in + 28, 1);
        memcpy(&out->attr.interior.lWindowEnd, in + 29, 1);
        memcpy(&out->attr.interior.rWindowStart, in + 30, 1);
        memcpy(&out->attr.interior.rWindowEnd, in + 31, 1);
        memcpy(&out->attr.interior.tWindowStart, in + 32, 1);
        memcpy(&out->attr.interior.tWindowEnd, in + 33, 1);
        memcpy(out->attr.interior.noGoLeft, in + 34, 3);
        memcpy(out->attr.interior.noGoBottom, in + 37, 3);
        memcpy(out->attr.interior.noGoWidth, in + 40, 3);
        memcpy(out->attr.interior.noGoDepth, in + 43, 3);
        out->attr.interior.seed = in[46];
        out->attr.interior.status = in[47];
        out->attr.interior.rot = ReadFloat(in + 48);
        return REASON_OK;
    case EFFECT_ENTRYEXIT:
        out->attr.entryExit.prot = ReadFloat(in + 16);
        out->attr.entryExit.wx = ReadFloat(in + 20);
        out->attr.entryExit.wy = ReadFloat(in + 24);
        out->attr.entryExit.spawnx = ReadFloat(in + 28);
        out->attr.entryExit.spawny = ReadFloat(in + 32);
        out->attr.entryExit.spawnz = ReadFloat(in + 36);
        out->attr.entryExit.spawnrot = ReadFloat(in + 40);
        {
            uint16_t rawArea = TexCache::Read16(in + 44);
            memcpy(&out->attr.entryExit.areacode, &rawArea, 2);
        }
        out->attr.entryExit.flags = in[46];
        out->attr.entryExit.extracol = in[47];
        memcpy(out->attr.entryExit.title, in + 48, 8);
        out->attr.entryExit.openTime = in[56];
        out->attr.entryExit.shutTime = in[57];
        out->attr.entryExit.extraFlags = in[58];
        return REASON_OK;
    case EFFECT_ROADSIGN:
        out->attr.roadsign.width = ReadFloat(in + 16);
        out->attr.roadsign.height = ReadFloat(in + 20);
        out->attr.roadsign.rotX = ReadFloat(in + 24);
        out->attr.roadsign.rotY = ReadFloat(in + 28);
        out->attr.roadsign.rotZ = ReadFloat(in + 32);
        out->attr.roadsign.flags = TexCache::Read16(in + 36);
        out->attr.roadsign.hasText = in[38] ? 1 : 0;
        if (out->attr.roadsign.hasText)
            memcpy(out->attr.roadsign.text, in + 40, 64);
        return REASON_OK;
    case EFFECT_TRIGGERPOINT: {
        uint32_t rawIndex = TexCache::Read32(in + 16);
        memcpy(&out->attr.triggerPoint.index, &rawIndex, 4);
        return REASON_OK;
    }
    case EFFECT_COVERPOINT:
        out->attr.coverPoint.dirX = ReadFloat(in + 16);
        out->attr.coverPoint.dirY = ReadFloat(in + 20);
        memcpy(&out->attr.coverPoint.usage, in + 24, 1);
        return REASON_OK;
    case EFFECT_ESCALATOR:
        for (int i = 0; i < 3; i++) {
            out->attr.escalator.coors1[i] = ReadFloat(in + 16 + i * 4);
            out->attr.escalator.coors2[i] = ReadFloat(in + 28 + i * 4);
            out->attr.escalator.coors3[i] = ReadFloat(in + 40 + i * 4);
        }
        out->attr.escalator.goingUp = in[52] ? 1 : 0;
        return REASON_OK;
    default:
        return REASON_ENTRY_FORMAT;
    }
}

}  // namespace GeoCache
