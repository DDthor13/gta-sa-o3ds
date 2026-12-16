// ETC1 encoder benchmark running on the console before game startup:
// - started by user/etc1-bench, before the game
// - sample: level-0 blocks of every 32nd dictionary
//   in gta3.img, 768 each, at most 65,536
// - host: etc1-bench --stride 32 --per-dictionary 768
//   --blocks 65536
// - rg_etc1 low on every 4th block, medium every 64th
// - logs read time, then per encoder megapixels,
//   milliseconds, Mpx/s, checksum and PSNR
// - reads gta3.img only; writes only the log

#include <3ds.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "etc1_fast.h"
#include "rg_etc1.h"
#include "test_harness_3ds.h"
#include "texcache.h"

namespace {

const char IMG_PATH[] = "sdmc:/3ds/gtasa/models/gta3.img";
const unsigned STRIDE = 32;
const unsigned DICTIONARY_BLOCKS = 768;
const unsigned SAMPLE_BLOCKS = 65536;
const uint32_t CHUNK_HEADER_BYTES = 12;
const uint32_t IMG_HEADER_BYTES = 8;
const uint32_t IMG_ENTRY_BYTES = 32;
const unsigned CALIBRATION_LOOPS = 10000000;

struct Encoder {
    const char *name;
    // Lower-screen name, at most 6 characters
    const char *shortName;
    // -1 fast, else rg_etc1 quality
    int quality;
    unsigned refineAbove;
    bool grey;
    unsigned every;
};

const Encoder ENCODERS[] = {
    {"fast none", "none", -1, TexCache::ETC1_FAST_REFINE_NONE, true, 1},
    {"fast worst", "worst", -1, TexCache::ETC1_FAST_REFINE_WORST, true, 1},
    {"fast all", "all", -1, TexCache::ETC1_FAST_REFINE_ALL, true, 1},
    {"fast worst near", "near", -1, TexCache::ETC1_FAST_REFINE_WORST, false, 1},
    {"rg_etc1 low", "low", rg_etc1::cLowQuality, 0, false, 4},
    {"rg_etc1 medium", "medium", rg_etc1::cMediumQuality, 0, false, 64},
};
const int ENCODER_COUNT = 6;

struct Sample {
    // 16 RGBA words per block, row by row
    unsigned int *blocks;
    unsigned count;
    unsigned textures;
    unsigned dictionaries;
    unsigned long long readTicks, readBytes, decodeTicks;
};

double Milliseconds(unsigned long long ticks)
{
    return (double)ticks * 1000.0 / SYSCLOCK_ARM11;
}

// Log line, and a short line on the lower screen
void Report(const char *detail, const char *screen)
{
    PortDiagEvent("etc1 bench", detail);
    PortDiagScreenNote(screen);
}

// Two instructions a turn: ticks per instruction
unsigned long long Calibrate()
{
    unsigned turns = CALIBRATION_LOOPS;
    u64 start = svcGetSystemTick();
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(turns) : : "cc");
    return svcGetSystemTick() - start;
}

bool ReadChunk(const uint8_t *data, size_t end, size_t offset, uint32_t *type, uint32_t *length)
{
    if (offset > end || end - offset < CHUNK_HEADER_BYTES)
        return false;
    *type = TexCache::Read32(data + offset);
    *length = TexCache::Read32(data + offset + 4);
    return *length <= end - offset - CHUNK_HEADER_BYTES;
}

void EncodeBlock(const Encoder &encoder, const unsigned int *pixels, uint8_t *packed)
{
    if (encoder.quality < 0) {
        TexCache::PackEtc1Fast(packed, pixels, encoder.refineAbove, encoder.grey);
        return;
    }
    rg_etc1::etc1_pack_params params;
    params.clear();
    params.m_quality = (rg_etc1::etc1_quality)encoder.quality;
    params.m_dithering = false;
    rg_etc1::pack_etc1_block(packed, pixels, params);
}

// Level 0 of each texture, as 4x4 blocks
// - stops at the dictionary's quota
void AddDictionary(const uint8_t *data, size_t bytes, Sample *sample)
{
    const unsigned limit =
        sample->count + DICTIONARY_BLOCKS < SAMPLE_BLOCKS ? sample->count + DICTIONARY_BLOCKS : SAMPLE_BLOCKS;
    uint32_t type, length;
    if (!ReadChunk(data, bytes, 0, &type, &length) || type != TexCache::RW_TEXDICTIONARY)
        return;
    size_t end = CHUNK_HEADER_BYTES + length;
    size_t offset = CHUNK_HEADER_BYTES;
    while (sample->count < limit && ReadChunk(data, end, offset, &type, &length)) {
        size_t next = offset + CHUNK_HEADER_BYTES + length;
        uint32_t structType, structLength;
        TexCache::SourceTexture texture;
        if (type == TexCache::RW_TEXTURENATIVE &&
            ReadChunk(data, next, offset + CHUNK_HEADER_BYTES, &structType, &structLength) &&
            structType == TexCache::RW_STRUCT &&
            TexCache::ParseTexture(data + offset + 2 * CHUNK_HEADER_BYTES, structLength, &texture) ==
                TexCache::OK &&
            texture.width >= 4 && texture.height >= 4 && !(texture.width & 3) && !(texture.height & 3)) {
            uint8_t *rgba = (uint8_t *)malloc((size_t)texture.width * texture.height * 4);
            if (rgba && TexCache::DecodeLevel(texture, 0, rgba) == TexCache::OK) {
                for (unsigned by = 0; by < texture.height && sample->count < limit; by += 4)
                    for (unsigned bx = 0; bx < texture.width && sample->count < limit; bx += 4) {
                        unsigned int *out = sample->blocks + (size_t)sample->count++ * 16;
                        for (unsigned y = 0; y < 4; y++)
                            memcpy(out + y * 4, rgba + ((by + y) * texture.width + bx) * 4, 16);
                    }
                sample->textures++;
            }
            free(rgba);
        }
        offset = next;
    }
}

bool LoadSample(Sample *sample)
{
    FILE *file = fopen(IMG_PATH, "rb");
    if (!file)
        return false;
    u64 start = svcGetSystemTick();
    uint8_t header[IMG_HEADER_BYTES];
    uint32_t count = 0;
    bool ok = fread(header, 1, sizeof(header), file) == sizeof(header) &&
              TexCache::ReadImgCount(header, sizeof(header), &count) == TexCache::OK;
    size_t directoryBytes = IMG_HEADER_BYTES + (size_t)count * IMG_ENTRY_BYTES;
    uint8_t *directory = ok ? (uint8_t *)malloc(directoryBytes) : NULL;
    TexCache::ImgEntry *entries = ok ? (TexCache::ImgEntry *)malloc(count * sizeof(TexCache::ImgEntry)) : NULL;
    ok = directory && entries && fseek(file, 0, SEEK_SET) == 0 &&
         fread(directory, 1, directoryBytes, file) == directoryBytes &&
         TexCache::ParseImgDirectory(directory, directoryBytes, entries, count) == TexCache::OK;
    sample->readTicks += svcGetSystemTick() - start;
    sample->readBytes += directoryBytes;
    unsigned seen = 0;
    for (uint32_t i = 0; ok && i < count && sample->count < SAMPLE_BLOCKS; i++) {
        if (!TexCache::IsTxdName(entries[i].name) || seen++ % STRIDE)
            continue;
        size_t bytes = (size_t)entries[i].sectors * TexCache::SECTOR_BYTES;
        uint8_t *data = (uint8_t *)malloc(bytes);
        start = svcGetSystemTick();
        bool read = data && fseek(file, (long)entries[i].sector * TexCache::SECTOR_BYTES, SEEK_SET) == 0 &&
                    fread(data, 1, bytes, file) == bytes;
        u64 decodeStart = svcGetSystemTick();
        sample->readTicks += decodeStart - start;
        if (read) {
            sample->readBytes += bytes;
            sample->dictionaries++;
            AddDictionary(data, bytes, sample);
            sample->decodeTicks += svcGetSystemTick() - decodeStart;
        }
        free(data);
    }
    fclose(file);
    free(directory);
    free(entries);
    return ok && sample->count >= SAMPLE_BLOCKS / 2;
}

double Psnr(double squared, unsigned long long samples)
{
    return squared > 0 ? 10.0 * log10(255.0 * 255.0 * (double)samples / squared) : 99.0;
}

// One encoder over its share of the sample
void Measure(const Encoder &encoder, const Sample &sample, uint8_t *packed)
{
    unsigned encoded = 0;
    u64 start = svcGetSystemTick();
    for (unsigned i = 0; i < sample.count; i += encoder.every, encoded++)
        EncodeBlock(encoder, sample.blocks + (size_t)i * 16, packed + (size_t)encoded * 8);
    unsigned long long ticks = svcGetSystemTick() - start;
    uint32_t crc = TexCache::Crc32(0, packed, (size_t)encoded * 8);
    double squared[3] = {0, 0, 0};
    for (unsigned n = 0; n < encoded; n++) {
        unsigned int decoded[16];
        rg_etc1::unpack_etc1_block(packed + (size_t)n * 8, decoded, false);
        const uint8_t *source = (const uint8_t *)(sample.blocks + (size_t)n * encoder.every * 16);
        const uint8_t *result = (const uint8_t *)decoded;
        for (int p = 0; p < 16; p++)
            for (int c = 0; c < 3; c++) {
                int d = source[p * 4 + c] - result[p * 4 + c];
                squared[c] += d * d;
            }
    }
    double megapixels = encoded * 16.0 / 1e6, ms = Milliseconds(ticks);
    double rate = ms > 0 ? megapixels * 1000.0 / ms : 0;
    char detail[200], screen[40];
    snprintf(detail, sizeof(detail),
             "%s Mpx=%.3f ms=%.0f Mpx/s=%.3f blocks=%u perBlock=%llu crc=%08lx psnr=%.2f/%.2f/%.2f", encoder.name,
             megapixels, ms, rate, encoded, encoded ? ticks / encoded : 0, (unsigned long)crc,
             Psnr(squared[0], encoded * 16ull), Psnr(squared[1], encoded * 16ull), Psnr(squared[2], encoded * 16ull));
    snprintf(screen, sizeof(screen), "%-6s %6.0fms %6.3fMpx/s", encoder.shortName, ms, rate);
    Report(detail, screen);
}

}  // namespace

void PortEtc1Bench()
{
    char detail[200], screen[40];
    u64 begin = svcGetSystemTick();
    unsigned long long calibration = Calibrate();
    snprintf(detail, sizeof(detail), "calibration instructions=%u ticks=%llu", 2 * CALIBRATION_LOOPS, calibration);
    Report(detail, "etc1 bench: reading sample");
    TexCache::Initialise();
    Sample sample;
    memset(&sample, 0, sizeof(sample));
    sample.blocks = (unsigned int *)malloc((size_t)SAMPLE_BLOCKS * 64);
    uint8_t *packed = (uint8_t *)malloc((size_t)SAMPLE_BLOCKS * 8);
    if (!sample.blocks || !packed || !LoadSample(&sample)) {
        snprintf(detail, sizeof(detail), "no sample: blocks=%u of %u", sample.count, SAMPLE_BLOCKS);
        Report(detail, "etc1 bench: no sample");
        free(sample.blocks);
        free(packed);
        return;
    }
    double readMs = Milliseconds(sample.readTicks);
    snprintf(detail, sizeof(detail),
             "read dictionaries=%u bytes=%llu ms=%.0f MB/s=%.2f decode ms=%.0f textures=%u Mpx=%.3f", sample.dictionaries,
             sample.readBytes, readMs, readMs > 0 ? sample.readBytes / 1000.0 / readMs : 0,
             Milliseconds(sample.decodeTicks), sample.textures, sample.count * 16.0 / 1e6);
    snprintf(screen, sizeof(screen), "read %.1fMB %.0fms %.2fMB/s", sample.readBytes / 1e6, readMs,
             readMs > 0 ? sample.readBytes / 1000.0 / readMs : 0);
    Report(detail, screen);
    for (int e = 0; e < ENCODER_COUNT; e++)
        Measure(ENCODERS[e], sample, packed);
    free(sample.blocks);
    free(packed);
    double total = Milliseconds(svcGetSystemTick() - begin);
    snprintf(detail, sizeof(detail), "done ms=%.0f", total);
    snprintf(screen, sizeof(screen), "etc1 bench done %.1fs", total / 1000.0);
    Report(detail, screen);
}
