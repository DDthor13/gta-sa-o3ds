// Host unit tests for the water cannon batching helper.
#include "watercannon_batch_3ds.h"

#include <stdio.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckAppendIndices()
{
    CHECK(PORT_3DS_WATERCANNON_VERTS_PER_SEG == 12);
    CHECK(PORT_3DS_WATERCANNON_INDICES_PER_SEG == 18);
    CHECK(PORT_3DS_WATERCANNON_MAX_SEGMENTS == 93);

    const unsigned short segTemplate[PORT_3DS_WATERCANNON_INDICES_PER_SEG] = {
        0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6, 8, 9, 10, 9, 11, 10
    };
    const int maxIndices = PORT_3DS_WATERCANNON_MAX_SEGMENTS * PORT_3DS_WATERCANNON_INDICES_PER_SEG;
    unsigned short batchIndices[PORT_3DS_WATERCANNON_MAX_SEGMENTS * PORT_3DS_WATERCANNON_INDICES_PER_SEG];
    int indexCount = 0;

    // Verify invalid pointers or negative inputs are rejected without mutating indexCount.
    CHECK(!Port3dsWaterCannonAppendIndices(NULL, &indexCount, maxIndices, 0, segTemplate, 18));
    CHECK(!Port3dsWaterCannonAppendIndices(batchIndices, NULL, maxIndices, 0, segTemplate, 18));
    CHECK(!Port3dsWaterCannonAppendIndices(batchIndices, &indexCount, maxIndices, 0, NULL, 18));
    CHECK(!Port3dsWaterCannonAppendIndices(batchIndices, &indexCount, maxIndices, -1, segTemplate, 18));
    CHECK(!Port3dsWaterCannonAppendIndices(batchIndices, &indexCount, maxIndices, 0, segTemplate, -1));
    CHECK(indexCount == 0);

    // Verify index offsets across full 93-segment capacity and reject overflow.
    for (int seg = 0; seg < PORT_3DS_WATERCANNON_MAX_SEGMENTS; seg++) {
        int baseVertex = seg * PORT_3DS_WATERCANNON_VERTS_PER_SEG;
        CHECK(Port3dsWaterCannonAppendIndices(batchIndices, &indexCount, maxIndices, baseVertex, segTemplate,
                                              PORT_3DS_WATERCANNON_INDICES_PER_SEG));
        CHECK(indexCount == (seg + 1) * PORT_3DS_WATERCANNON_INDICES_PER_SEG);
        int start = seg * PORT_3DS_WATERCANNON_INDICES_PER_SEG;
        for (int k = 0; k < PORT_3DS_WATERCANNON_INDICES_PER_SEG; k++) {
            CHECK(batchIndices[start + k] == (unsigned short)(baseVertex + segTemplate[k]));
        }
    }

    CHECK(indexCount == maxIndices);
    CHECK(!Port3dsWaterCannonAppendIndices(batchIndices, &indexCount, maxIndices,
                                          PORT_3DS_WATERCANNON_MAX_SEGMENTS * PORT_3DS_WATERCANNON_VERTS_PER_SEG,
                                          segTemplate, PORT_3DS_WATERCANNON_INDICES_PER_SEG));
    CHECK(indexCount == maxIndices);
}

int main()
{
    CheckAppendIndices();
    return failures != 0 ? 1 : 0;
}
