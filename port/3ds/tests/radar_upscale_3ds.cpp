#include "radar_upscale_3ds.h"

#include <stdio.h>
#include <string.h>
#include <vector>

namespace {

int failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL line %d: %s\n", __LINE__, #cond);                                                             \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

const int SRC = (int)PORT_RADAR_TILE_DIM;
const int DST = (int)PORT_RADAR_UPSCALE_DIM;

// Independent PICA200 layout: 8x8 Morton tiles in rows, image bottom row first.
size_t Offset(int x, int imageY, int dim)
{
    const int y = dim - 1 - imageY;
    size_t morton = 0;
    for (int bit = 0; bit < 3; bit++) {
        morton |= (size_t)((x >> bit) & 1) << (bit * 2);
        morton |= (size_t)((y >> bit) & 1) << (bit * 2 + 1);
    }
    return (size_t)((y / 8) * (dim / 8) + x / 8) * 64 + morton;
}

uint16_t Grey(int level)
{
    return (uint16_t)((level << 11) | ((level * 2) << 5) | level);
}

int Red(uint16_t texel)
{
    return texel >> 11;
}

struct Tile {
    std::vector<uint16_t> source;
    std::vector<uint16_t> output;
    std::vector<PortRadarUpscaleWork> work;
    Tile() : source(PORT_RADAR_TILE_TEXELS, 0), output(PORT_RADAR_UPSCALE_TEXELS + 1, 0xbeef), work(1) {}
    void Set(int x, int y, uint16_t texel) { source[Offset(x, y, SRC)] = texel; }
    uint16_t Get(int x, int y) const { return output[Offset(x, y, DST)]; }
    void Run()
    {
        PortRadarUpscaleTile(&source[0], &output[0], &work[0]);
        CHECK(output[PORT_RADAR_UPSCALE_TEXELS] == 0xbeef);
    }
};

void CheckRadarTileNames()
{
    CHECK(PortIsRadarTileName("radar00"));
    CHECK(PortIsRadarTileName("radar09"));
    CHECK(PortIsRadarTileName("radar99"));
    CHECK(PortIsRadarTileName("radar143"));
    CHECK(PortIsRadarTileName("RADAR42"));

    CHECK(!PortIsRadarTileName(NULL));
    CHECK(!PortIsRadarTileName(""));
    CHECK(!PortIsRadarTileName("radar"));
    CHECK(!PortIsRadarTileName("radar0"));
    CHECK(!PortIsRadarTileName("radar144"));
    CHECK(!PortIsRadarTileName("radar0000"));
    CHECK(!PortIsRadarTileName("radardisc"));
    CHECK(!PortIsRadarTileName("radar_north"));
    CHECK(!PortIsRadarTileName("radar00.txd"));
    CHECK(!PortIsRadarTileName("laradarmast"));
}

void CheckBudgetPolicy()
{
    const size_t reserve = 1024u * 1024u;
    const size_t spare = 8u * 1024u * 1024u;
    const size_t pool = reserve + PORT_RADAR_UPSCALE_BYTES;
    const size_t linear = spare + PORT_RADAR_UPSCALE_BYTES;

    CHECK(PORT_RADAR_TILE_BYTES == 32768u);
    CHECK(PORT_RADAR_UPSCALE_BYTES == 163840u);
    CHECK(PORT_RADAR_UPSCALE_MAX_TILES * PORT_RADAR_UPSCALE_BYTES == 2621440u);

    CHECK(PortRadarCanUpscaleTile(0u, pool, reserve, linear, spare));
    CHECK(PortRadarCanUpscaleTile(PORT_RADAR_UPSCALE_MAX_TILES - 1u, pool, reserve, linear, spare));
    CHECK(!PortRadarCanUpscaleTile(PORT_RADAR_UPSCALE_MAX_TILES, pool, reserve, linear, spare));
    CHECK(!PortRadarCanUpscaleTile(0u, pool - 1u, reserve, linear, spare));
    CHECK(!PortRadarCanUpscaleTile(0u, reserve - 1u, reserve, linear, spare));
    CHECK(!PortRadarCanUpscaleTile(0u, pool, reserve, linear - 1u, spare));
    CHECK(!PortRadarCanUpscaleTile(0u, pool, reserve, spare - 1u, spare));

    CHECK(PortRadarRangeWantsUpscale(120.0f));
    CHECK(PortRadarRangeWantsUpscale(380.0f));
    CHECK(!PortRadarRangeWantsUpscale(560.0f));
}

void CheckDxt1Decode()
{
    std::vector<uint8_t> blocks(PORT_RADAR_TILE_DXT1_BYTES, 0);
    // Block (1, 0): white and black ends, four-colour mode, first row holds indices 0 1 2 3.
    uint8_t *block = &blocks[8];
    block[0] = 0xff;
    block[1] = 0xff;
    block[4] = 0xe4;
    // Block (0, 31): ascending ends select the three-colour mode with opaque black.
    block = &blocks[31 * 32 * 8];
    block[2] = 0xff;
    block[3] = 0xff;
    block[7] = 0xe4;

    std::vector<uint16_t> tiled(PORT_RADAR_TILE_TEXELS + 1, 0xbeef);
    PortRadarDecodeDxt1(&blocks[0], &tiled[0]);
    CHECK(tiled[PORT_RADAR_TILE_TEXELS] == 0xbeef);
    CHECK(tiled[Offset(4, 0, SRC)] == 0xffff);
    CHECK(tiled[Offset(5, 0, SRC)] == 0x0000);
    CHECK(Red(tiled[Offset(6, 0, SRC)]) == 21);
    CHECK(Red(tiled[Offset(7, 0, SRC)]) == 10);
    CHECK(tiled[Offset(4, 1, SRC)] == 0xffff);
    CHECK(tiled[Offset(8, 0, SRC)] == 0x0000);
    CHECK(tiled[Offset(0, 127, SRC)] == 0x0000);
    CHECK(tiled[Offset(1, 127, SRC)] == 0xffff);
    CHECK(Red(tiled[Offset(2, 127, SRC)]) == 15);
    CHECK(tiled[Offset(3, 127, SRC)] == 0x0000);
}

void CheckFlatAndStepEdge()
{
    Tile tile;
    const uint16_t flats[] = {0x0000, 0xffff, 0x9492, 0x3345};
    for (size_t i = 0; i < sizeof(flats) / sizeof(flats[0]); i++) {
        tile.source.assign(PORT_RADAR_TILE_TEXELS, flats[i]);
        tile.Run();
        size_t changed = 0;
        for (size_t t = 0; t < PORT_RADAR_UPSCALE_TEXELS; t++)
            if (tile.output[t] != flats[i])
                changed++;
        CHECK(changed == 0);
    }

    // A black road edge against white blocks stays bounded and one source texel sharp.
    for (int y = 0; y < SRC; y++)
        for (int x = 0; x < SRC; x++)
            tile.Set(x, y, x < 64 ? 0x0000 : 0xffff);
    tile.Run();
    for (int y = 0; y < DST; y++) {
        CHECK(tile.Get(0, y) == 0x0000 && tile.Get(DST - 1, y) == 0xffff);
        CHECK(Red(tile.Get(127, y)) < 6);
        CHECK(Red(tile.Get(128, y)) > 25);
        for (int x = 1; x < DST; x++)
            CHECK(Red(tile.Get(x, y)) >= Red(tile.Get(x - 1, y)));
    }
}

void CheckDiagonalAndOrientation()
{
    Tile tile;
    for (int y = 0; y < SRC; y++)
        for (int x = 0; x < SRC; x++)
            tile.Set(x, y, x == y ? Grey(3) : Grey(25));
    tile.Run();
    for (int k = 2; k < DST - 2; k++)
        CHECK(Red(tile.Get(k, k)) < 9);

    // One bright texel lands on the matching 2x2 output block only.
    tile.source.assign(PORT_RADAR_TILE_TEXELS, 0x0000);
    tile.Set(37, 90, 0xffff);
    tile.Run();
    CHECK(Red(tile.Get(74, 180)) > 15 && Red(tile.Get(75, 181)) > 15);
    CHECK(tile.Get(72, 180) == 0x0000 && tile.Get(74, 178) == 0x0000);
    CHECK(tile.Get(77, 181) == 0x0000 && tile.Get(75, 183) == 0x0000);
}

}  // namespace

int main()
{
    // Upscaling ships switched off, so tiles stay in the compressed cache.
    CHECK(!PORT_RADAR_UPSCALE_DEFAULT);
    CheckRadarTileNames();
    CheckBudgetPolicy();
    CheckDxt1Decode();
    CheckFlatAndStepEdge();
    CheckDiagonalAndOrientation();
    if (failures) {
        fprintf(stderr, "%d radar_upscale_3ds check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
