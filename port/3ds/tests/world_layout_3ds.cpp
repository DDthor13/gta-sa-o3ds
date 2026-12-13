#include "world_layout_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

static void TestPackedLayouts()
{
    uint32_t perm, config, stride, fetched;
    PortWorldLayoutBuffer(PORT_WORLD_LAYOUT_FLOAT_5, &perm, &config, &stride, &fetched);
    CHECK(perm == 0x43210u && stride == 32u && fetched == 32u && config == ((32u << 16) | (5u << 28)));
    CHECK(!PortWorldLayoutPacked(PORT_WORLD_LAYOUT_FLOAT_5) && !PortWorldLayoutFour(PORT_WORLD_LAYOUT_FLOAT_5));

    PortWorldLayoutBuffer(PORT_WORLD_LAYOUT_FLOAT_4, &perm, &config, &stride, &fetched);
    CHECK(perm == 0x4320u && stride == 32u && fetched == 32u && config == ((32u << 16) | (4u << 28)));
    CHECK(!PortWorldLayoutPacked(PORT_WORLD_LAYOUT_FLOAT_4) && PortWorldLayoutFour(PORT_WORLD_LAYOUT_FLOAT_4));

    PortWorldLayoutBuffer(PORT_WORLD_LAYOUT_PACKED_20, &perm, &config, &stride, &fetched);
    CHECK(perm == 0x4320u && stride == 20u && fetched == 20u && config == ((20u << 16) | (4u << 28)));
    CHECK(PortWorldLayoutPacked(PORT_WORLD_LAYOUT_PACKED_20) && PortWorldLayoutFour(PORT_WORLD_LAYOUT_PACKED_20));

    PortWorldLayoutBuffer(PORT_WORLD_LAYOUT_PACKED_24, &perm, &config, &stride, &fetched);
    CHECK(perm == 0x43210u && stride == 24u && fetched == 24u && config == ((24u << 16) | (5u << 28)));
    CHECK(PortWorldLayoutPacked(PORT_WORLD_LAYOUT_PACKED_24) && !PortWorldLayoutFour(PORT_WORLD_LAYOUT_PACKED_24));
}

// Verify packed vertex bounds preserve precision at far origins and large UVs
static void TestPackPrecision()
{
    const float positions[4 * 3] = {
        300.0f, -410.0f, 12.5f,
        320.0f, -380.0f, 12.5f,
        305.5f, -395.25f, 42.5f,
        312.75f, -390.125f, 27.5f,
    };
    const float uvs[4 * 2] = {
        -120.0f, 40.0f,
        60.0f, 180.0f,
        -15.25f, 95.5f,
        33.75f, 128.125f,
    };
    PortWorldPackTransform pack;
    CHECK(PortWorldPackBounds(positions, 3, uvs, 2, 4, &pack));
    CHECK(pack.packed);

    // Check CPU matrix fold + 16-bit dequantization round-trip
    const float model[3][3] = {
        {0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
    };
    const float translation[3] = {100.0f, -50.0f, 20.0f};
    float composedModel[3][3], composedTranslation[3];
    PortWorldComposeModel(model, translation, pack.posOffset, pack.posScale, composedModel, composedTranslation);

    for (int i = 0; i < 4; i++) {
        int16_t qx = PortWorldPackShort(positions[i * 3 + 0], pack.posOffset[0], pack.posScale[0]);
        int16_t qy = PortWorldPackShort(positions[i * 3 + 1], pack.posOffset[1], pack.posScale[1]);
        int16_t qz = PortWorldPackShort(positions[i * 3 + 2], pack.posOffset[2], pack.posScale[2]);
        for (int k = 0; k < 3; k++) {
            float expected = translation[k] + model[0][k] * positions[i * 3 + 0] +
                             model[1][k] * positions[i * 3 + 1] + model[2][k] * positions[i * 3 + 2];
            float actual = composedTranslation[k] + composedModel[0][k] * qx +
                           composedModel[1][k] * qy + composedModel[2][k] * qz;
            CHECK(Near(actual, expected, 0.001f));
        }
        int16_t qu = PortWorldPackShort(uvs[i * 2 + 0], pack.uvOffset[0], pack.uvScale[0]);
        int16_t qv = PortWorldPackShort(uvs[i * 2 + 1], pack.uvOffset[1], pack.uvScale[1]);
        float actualU = (float)qu * pack.uvScale[0] + pack.uvOffset[0];
        float actualV = (float)qv * pack.uvScale[1] + pack.uvOffset[1];
        CHECK(Near(actualU, uvs[i * 2 + 0], 0.003f));
        CHECK(Near(actualV, uvs[i * 2 + 1], 0.003f));
    }

    // Flat model (zero extent on Z) and untextured model
    const float flatPos[2 * 3] = {10.0f, 20.0f, 5.0f, 14.0f, 26.0f, 5.0f};
    CHECK(PortWorldPackBounds(flatPos, 3, NULL, 0, 2, &pack));
    CHECK(pack.packed && pack.posScale[2] == 0.0f && Near(pack.posOffset[2], 5.0f, 1e-6f));
    CHECK(pack.uvScale[0] == 0.0f && pack.uvOffset[0] == 0.0f);
    CHECK(PortWorldPackShort(5.0f, pack.posOffset[2], pack.posScale[2]) == 0);

    // Reject corrupted UV outliers (e.g. roads14_lan.dff 27M UV) and huge spans
    const float badUv[2 * 2] = {0.0f, 0.0f, 27062702.0f, 1.0f};
    CHECK(!PortWorldPackBounds(flatPos, 3, badUv, 2, 2, &pack));
    CHECK(!pack.packed && pack.posScale[0] == 1.0f && pack.uvScale[0] == 1.0f);

    const float hugePos[2 * 3] = {0.0f, 0.0f, 0.0f, 2000.0f, 0.0f, 0.0f};
    CHECK(!PortWorldPackBounds(hugePos, 3, NULL, 0, 2, &pack));
    CHECK(!pack.packed);
}

int main()
{
    uint32_t permutation, config;
    PortWorldComponentLayout(true, &permutation, &config);
    CHECK(permutation == 0x4320u);
    CHECK(config == ((32u << 16) | (4u << 28)));
    PortWorldComponentLayout(false, &permutation, &config);
    CHECK(permutation == 0x43210u);
    CHECK(config == ((32u << 16) | (5u << 28)));

    // Pack constant normal (0, 0, 127) where f32tof24(127) equals 0x45fc00
    const uint32_t normal[4] = {0, 0, 0x45fc00u, 0};
    uint32_t packed[3];
    PortWorldPackFixed(normal, packed);
    CHECK(packed[0] == 0x00000045u);
    CHECK(packed[1] == 0xfc000000u);
    CHECK(packed[2] == 0x00000000u);

    TestPackedLayouts();
    TestPackPrecision();

    printf("world_layout_3ds: ok\n");
    return 0;
}
