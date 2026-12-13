#ifndef GTASA_3DS_WATERCANNON_BATCH_H
#define GTASA_3DS_WATERCANNON_BATCH_H

#include <stddef.h>

const int PORT_3DS_WATERCANNON_VERTS_PER_SEG = 12;
const int PORT_3DS_WATERCANNON_INDICES_PER_SEG = 18;
const int PORT_3DS_WATERCANNON_MAX_SEGMENTS = 93;

// Appends segment indices offset by baseVertex into the batch buffer within capacity.
inline bool Port3dsWaterCannonAppendIndices(unsigned short *indices, int *indexCount, int maxIndices, int baseVertex,
                                            const unsigned short *segIndices, int segIndexCount)
{
    if (!indices || !indexCount || !segIndices)
        return false;
    if (segIndexCount < 0 || *indexCount < 0 || maxIndices < 0 || baseVertex < 0)
        return false;
    if (segIndexCount > maxIndices - *indexCount)
        return false;

    int out = *indexCount;
    for (int i = 0; i < segIndexCount; i++)
        indices[out + i] = (unsigned short)(baseVertex + (int)segIndices[i]);
    *indexCount = out + segIndexCount;
    return true;
}

// Tests tip segments every frame and alternates interior segments by frame parity.
inline bool Port3dsWaterCannonShouldTestLos(unsigned int frameCounter, int segmentOrdinal, bool isLastActive)
{
    return isLastActive || (((frameCounter + (unsigned int)segmentOrdinal) & 1u) == 0u);
}

#endif
