#include "decoded_tex_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckInitialSkip()
{
    // Single-level textures never skip regardless of dimensions.
    CHECK(PortDecodedTexInitialSkip(64u, 64u, 1u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(128u, 128u, 1u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(256u, 256u, 1u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(512u, 512u, 1u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(1024u, 1024u, 1u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(256u, 256u, 0u, false) == 0u);

    // Radar map tiles retain full resolution even when mipmapped.
    CHECK(PortDecodedTexInitialSkip(256u, 256u, 9u, true) == 0u);
    CHECK(PortDecodedTexInitialSkip(512u, 512u, 10u, true) == 0u);
    CHECK(PortDecodedTexInitialSkip(1024u, 1024u, 11u, true) == 0u);

    // Small and invalid textures never skip top mip levels.
    CHECK(PortDecodedTexInitialSkip(64u, 64u, 7u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(128u, 128u, 8u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(128u, 64u, 8u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(0u, 256u, 9u, false) == 0u);
    CHECK(PortDecodedTexInitialSkip(256u, 0u, 9u, false) == 0u);

    // Mipmapped world textures >= 256 skip top mip level.
    CHECK(PortDecodedTexInitialSkip(256u, 256u, 9u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(256u, 128u, 9u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(128u, 256u, 9u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(512u, 512u, 10u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(512u, 256u, 10u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(512u, 16u, 10u, false) == 1u);

    // Mipmapped >= 1024 textures skip two levels while keeping >= 8x8.
    CHECK(PortDecodedTexInitialSkip(1024u, 1024u, 11u, false) == 2u);
    CHECK(PortDecodedTexInitialSkip(1024u, 512u, 11u, false) == 2u);
    CHECK(PortDecodedTexInitialSkip(1024u, 256u, 11u, false) == 2u);
    CHECK(PortDecodedTexInitialSkip(1024u, 16u, 11u, false) == 1u);
    CHECK(PortDecodedTexInitialSkip(1024u, 512u, 2u, false) == 1u);

    // Narrow textures stop skipping when halving would fall below 8 pixels.
    CHECK(PortDecodedTexInitialSkip(256u, 8u, 9u, false) == 0u);
}

static void CheckNextSkip()
{
    // Progressive drop steps down to 8x8 and then stops.
    uint32_t skip = PortDecodedTexInitialSkip(512u, 512u, 10u, false);
    CHECK(skip == 1u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 512u, 10u, skip)) == 2u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 512u, 10u, skip)) == 3u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 512u, 10u, skip)) == 4u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 512u, 10u, skip)) == 5u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 512u, 10u, skip)) == 6u);
    CHECK(PortDecodedTexNextSkip(512u, 512u, 10u, skip) == 0u);

    // Non-square textures stop when the narrow edge reaches 8 pixels.
    skip = PortDecodedTexInitialSkip(512u, 256u, 10u, false);
    CHECK(skip == 1u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 256u, 10u, skip)) == 2u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 256u, 10u, skip)) == 3u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 256u, 10u, skip)) == 4u);
    CHECK((skip = PortDecodedTexNextSkip(512u, 256u, 10u, skip)) == 5u);
    CHECK(PortDecodedTexNextSkip(512u, 256u, 10u, skip) == 0u);

    // Short mip chains stop before exceeding numMipLevels - 1.
    CHECK(PortDecodedTexNextSkip(256u, 256u, 4u, 1u) == 2u);
    CHECK(PortDecodedTexNextSkip(256u, 256u, 4u, 2u) == 3u);
    CHECK(PortDecodedTexNextSkip(256u, 256u, 4u, 3u) == 0u);

    // Single-level, zero, and oversized skip inputs return zero.
    CHECK(PortDecodedTexNextSkip(256u, 256u, 1u, 0u) == 0u);
    CHECK(PortDecodedTexNextSkip(0u, 256u, 9u, 0u) == 0u);
    CHECK(PortDecodedTexNextSkip(256u, 256u, 9u, 31u) == 0u);
}

static void CheckShiftedDimsAndLevelCount()
{
    uint32_t w = 0u;
    uint32_t h = 0u;

    PortDecodedTexShiftedDims(512u, 256u, 0u, &w, &h);
    CHECK(w == 512u && h == 256u);
    PortDecodedTexShiftedDims(512u, 256u, 1u, &w, &h);
    CHECK(w == 256u && h == 128u);
    PortDecodedTexShiftedDims(512u, 256u, 2u, &w, &h);
    CHECK(w == 128u && h == 64u);
    PortDecodedTexShiftedDims(512u, 256u, 12u, &w, &h);
    CHECK(w == 1u && h == 1u);
    PortDecodedTexShiftedDims(0u, 256u, 1u, &w, &h);
    CHECK(w == 0u && h == 128u);

    CHECK(PortDecodedTexLevelCount(10u, 0u) == 10u);
    CHECK(PortDecodedTexLevelCount(10u, 1u) == 9u);
    CHECK(PortDecodedTexLevelCount(10u, 2u) == 8u);
    CHECK(PortDecodedTexLevelCount(2u, 1u) == 1u);
    CHECK(PortDecodedTexLevelCount(1u, 3u) == 1u);
    CHECK(PortDecodedTexLevelCount(0u, 0u) == 1u);
}

static void CheckPoolDemand()
{
    // Cached mode leaves dictionary streaming byte demand unchanged.
    CHECK(PortDecodedTexPoolDemand(0u, true) == 0u);
    CHECK(PortDecodedTexPoolDemand(128u * 1024u, true) == 128u * 1024u);
    CHECK(PortDecodedTexPoolDemand(1892u * 1024u, true) == 1892u * 1024u);
    CHECK(PortDecodedTexPoolDemand(10u * 1024u * 1024u, true) == 10u * 1024u * 1024u);

    // Uncached mode scales demand to the decoded bound up to the cap.
    CHECK(PortDecodedTexPoolDemand(0u, false) == 0u);
    CHECK(PortDecodedTexPoolDemand(200u * 1024u, false) == 500u * 1024u);
    CHECK(PortDecodedTexPoolDemand(1892u * 1024u, false) == 4730u * 1024u);
    CHECK(PortDecodedTexPoolDemand(3u * 1024u * 1024u, false) == GTASA_3DS_DECODED_DEMAND_CAP);
    CHECK(PortDecodedTexPoolDemand(8u * 1024u * 1024u, false) == 8u * 1024u * 1024u);
}

int main()
{
    CheckInitialSkip();
    CheckNextSkip();
    CheckShiftedDimsAndLevelCount();
    CheckPoolDemand();
    if (failures)
        return 1;
    printf("decoded tex 3ds ok\n");
    return 0;
}
