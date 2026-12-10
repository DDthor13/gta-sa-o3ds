// ETC1 encoder benchmark on the 3DS (task-6.86)
// - started by user/etc1-bench, before the game
// - level 0 of every 256th dictionary in gta3.img
// - the sample of etc1-bench --stride 256 on the host
// - ticks per block, checksum and PSNR per encoder
// - rg_etc1 medium on every 16th block only

#include <3ds.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "etc1_fast.h"
#include "rg_etc1.h"
#include "texcache.h"

namespace {

const char IMG_PATH[] = "sdmc:/3ds/gtasa/models/gta3.img";
const unsigned STRIDE = 256;
const unsigned MEDIUM_EVERY = 16;
const uint32_t CHUNK_HEADER_BYTES = 12;
const uint32_t IMG_HEADER_BYTES = 8;
const uint32_t IMG_ENTRY_BYTES = 32;
const unsigned CALIBRATION_LOOPS = 10000000;

struct Encoder {
    const char *name;
    // -1 fast, else rg_etc1 quality
    int quality;
    unsigned refineAbove;
    bool grey;
    unsigned every;
};

const Encoder ENCODERS[] = {
    {"fast none", -1, TexCache::ETC1_FAST_REFINE_NONE, true, 1},
    {"fast worst", -1, TexCache::ETC1_FAST_REFINE_WORST, true, 1},
    {"fast all", -1, TexCache::ETC1_FAST_REFINE_ALL, true, 1},
    {"fast worst near", -1, TexCache::ETC1_FAST_REFINE_WORST, false, 1},
    {"rg_etc1 low", rg_etc1::cLowQuality, 0, false, 1},
    {"rg_etc1 medium", rg_etc1::cMediumQuality, 0, false, MEDIUM_EVERY},
};
const int ENCODER_COUNT = 6;

struct Totals {
    unsigned long long ticks;
    unsigned long long blocks;
    double squared[3];
    uint32_t crc;
};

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

// Every encoder over one texture's blocks
void Measure(const unsigned int *blocks, unsigned count, uint8_t *packed, Totals *totals)
{
    for (int e = 0; e < ENCODER_COUNT; e++) {
        const Encoder &encoder = ENCODERS[e];
        u64 start = svcGetSystemTick();
        unsigned encoded = 0;
        for (unsigned i = 0; i < count; i += encoder.every, encoded++)
            EncodeBlock(encoder, blocks + i * 16, packed + encoded * 8);
        totals[e].ticks += svcGetSystemTick() - start;
        totals[e].blocks += encoded;
        totals[e].crc = TexCache::Crc32(totals[e].crc, packed, encoded * 8);
        for (unsigned n = 0; n < encoded; n++) {
            unsigned int decoded[16];
            rg_etc1::unpack_etc1_block(packed + n * 8, decoded, false);
            const uint8_t *source = (const uint8_t *)(blocks + n * encoder.every * 16);
            const uint8_t *result = (const uint8_t *)decoded;
            for (int p = 0; p < 16; p++)
                for (int c = 0; c < 3; c++) {
                    int d = source[p * 4 + c] - result[p * 4 + c];
                    totals[e].squared[c] += d * d;
                }
        }
    }
}

// Level 0 of each texture, as 4x4 blocks
void AddDictionary(const uint8_t *data, size_t bytes, Totals *totals, unsigned *textures)
{
    uint32_t type, length;
    if (!ReadChunk(data, bytes, 0, &type, &length) || type != TexCache::RW_TEXDICTIONARY)
        return;
    size_t end = CHUNK_HEADER_BYTES + length;
    size_t offset = CHUNK_HEADER_BYTES;
    while (ReadChunk(data, end, offset, &type, &length)) {
        size_t next = offset + CHUNK_HEADER_BYTES + length;
        uint32_t structType, structLength;
        TexCache::SourceTexture texture;
        if (type == TexCache::RW_TEXTURENATIVE &&
            ReadChunk(data, next, offset + CHUNK_HEADER_BYTES, &structType, &structLength) &&
            structType == TexCache::RW_STRUCT &&
            TexCache::ParseTexture(data + offset + 2 * CHUNK_HEADER_BYTES, structLength, &texture) ==
                TexCache::OK &&
            texture.width >= 4 && texture.height >= 4 && !(texture.width & 3) && !(texture.height & 3)) {
            size_t pixels = (size_t)texture.width * texture.height;
            uint8_t *rgba = (uint8_t *)malloc(pixels * 4);
            unsigned int *blocks = (unsigned int *)malloc(pixels * 4);
            uint8_t *packed = (uint8_t *)malloc(pixels / 2);
            if (rgba && blocks && packed && TexCache::DecodeLevel(texture, 0, rgba) == TexCache::OK) {
                unsigned int *out = blocks;
                for (unsigned by = 0; by < texture.height; by += 4)
                    for (unsigned bx = 0; bx < texture.width; bx += 4)
                        for (unsigned y = 0; y < 4; y++)
                            for (unsigned x = 0; x < 4; x++)
                                memcpy(out++, rgba + ((by + y) * texture.width + bx + x) * 4, 4);
                Measure(blocks, (unsigned)(pixels / 16), packed, totals);
                (*textures)++;
            }
            free(rgba);
            free(blocks);
            free(packed);
        }
        offset = next;
    }
}

double Psnr(double squared, unsigned long long samples)
{
    return squared > 0 ? 10.0 * log10(255.0 * 255.0 * (double)samples / squared) : 99.0;
}

}  // namespace

void PortEtc1Bench()
{
    char detail[192];
    unsigned long long calibration = Calibrate();
    snprintf(detail, sizeof(detail), "calibration instructions=%u ticks=%llu", 2 * CALIBRATION_LOOPS, calibration);
    PortDiagEvent("etc1 bench", detail);
    TexCache::Initialise();
    FILE *file = fopen(IMG_PATH, "rb");
    uint8_t header[IMG_HEADER_BYTES];
    uint32_t count = 0;
    if (!file || fread(header, 1, sizeof(header), file) != sizeof(header) ||
        TexCache::ReadImgCount(header, sizeof(header), &count) != TexCache::OK) {
        PortDiagEvent("etc1 bench", "no gta3.img");
        if (file)
            fclose(file);
        return;
    }
    size_t directoryBytes = IMG_HEADER_BYTES + (size_t)count * IMG_ENTRY_BYTES;
    uint8_t *directory = (uint8_t *)malloc(directoryBytes);
    TexCache::ImgEntry *entries = (TexCache::ImgEntry *)malloc(count * sizeof(TexCache::ImgEntry));
    bool ok = directory && entries && fseek(file, 0, SEEK_SET) == 0 &&
              fread(directory, 1, directoryBytes, file) == directoryBytes &&
              TexCache::ParseImgDirectory(directory, directoryBytes, entries, count) == TexCache::OK;
    Totals totals[ENCODER_COUNT];
    memset(totals, 0, sizeof(totals));
    unsigned dictionaries = 0, textures = 0;
    for (uint32_t i = 0; ok && i < count; i++) {
        if (!TexCache::IsTxdName(entries[i].name) || dictionaries++ % STRIDE)
            continue;
        size_t bytes = (size_t)entries[i].sectors * TexCache::SECTOR_BYTES;
        uint8_t *data = (uint8_t *)malloc(bytes);
        if (data && fseek(file, (long)entries[i].sector * TexCache::SECTOR_BYTES, SEEK_SET) == 0 &&
            fread(data, 1, bytes, file) == bytes)
            AddDictionary(data, bytes, totals, &textures);
        free(data);
    }
    fclose(file);
    free(directory);
    free(entries);
    snprintf(detail, sizeof(detail), "sample stride=%u textures=%u blocks=%llu", STRIDE, textures,
             totals[0].blocks);
    PortDiagEvent("etc1 bench", detail);
    for (int e = 0; e < ENCODER_COUNT; e++) {
        const Totals &t = totals[e];
        unsigned long long samples = t.blocks * 16;
        snprintf(detail, sizeof(detail), "%s blocks=%llu ticks=%llu perBlock=%llu crc=%08lx psnr=%.2f/%.2f/%.2f",
                 ENCODERS[e].name, t.blocks, t.ticks, t.blocks ? t.ticks / t.blocks : 0, (unsigned long)t.crc,
                 Psnr(t.squared[0], samples), Psnr(t.squared[1], samples), Psnr(t.squared[2], samples));
        PortDiagEvent("etc1 bench", detail);
    }
    PortDiagEvent("etc1 bench", "done");
}
