// task-64: host unit tests for 4-weight GPU skinning bone-palette splitter
#include "skin_palette_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void CheckWeightQuantization()
{
    // 1-weight exact
    const float w1[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    uint8_t q[4];
    PortSkinQuantizeWeights(w1, q);
    CHECK(q[0] == 255 && q[1] == 0 && q[2] == 0 && q[3] == 0);

    // 1-weight >= 1.0 ignores trailing weights (matches skin_3ds.cpp)
    const float w1Over[4] = {1.0f, 0.25f, 0.1f, 0.05f};
    PortSkinQuantizeWeights(w1Over, q);
    CHECK(q[0] == 255 && q[1] == 0 && q[2] == 0 && q[3] == 0);

    // 2-weight equal split (127.5 + 127.5 -> 128 + 127 = 255)
    const float w2[4] = {0.5f, 0.5f, 0.0f, 0.0f};
    PortSkinQuantizeWeights(w2, q);
    CHECK(q[0] + q[1] + q[2] + q[3] == 255);
    CHECK(q[0] == 128 && q[1] == 127 && q[2] == 0 && q[3] == 0);

    // 3-weight equal split (85 + 85 + 85 = 255)
    const float w3[4] = {1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f, 0.0f};
    PortSkinQuantizeWeights(w3, q);
    CHECK(q[0] + q[1] + q[2] + q[3] == 255);
    CHECK(q[0] == 85 && q[1] == 85 && q[2] == 85 && q[3] == 0);

    // 4-weight equal split: 64, 64, 64, 63
    const float w4[4] = {0.25f, 0.25f, 0.25f, 0.25f};
    PortSkinQuantizeWeights(w4, q);
    CHECK(q[0] + q[1] + q[2] + q[3] == 255);
    CHECK(q[0] == 64 && q[1] == 64 && q[2] == 64 && q[3] == 63);

    // 4-weight uneven largest-remainder distribution (102.0, 76.5, 51.0, 25.5)
    const float w4Odd[4] = {0.4f, 0.3f, 0.2f, 0.1f};
    PortSkinQuantizeWeights(w4Odd, q);
    CHECK(q[0] + q[1] + q[2] + q[3] == 255);
    CHECK(q[0] == 102 && q[1] == 77 && q[2] == 51 && q[3] == 25);

    // All-zero fallback to bone 0
    const float wZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    PortSkinQuantizeWeights(wZero, q);
    CHECK(q[0] == 255 && q[1] == 0 && q[2] == 0 && q[3] == 0);
}

static uint32_t PackBones(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3)
{
    return (uint32_t)b0 | ((uint32_t)b1 << 8) | ((uint32_t)b2 << 16) | ((uint32_t)b3 << 24);
}

static void CheckUnsplitMesh()
{
    // 21-bone CJ-style multi-mesh geometry -> 0 duplicates, single shared palette
    const uint32_t numVerts = 21;
    float pos[numVerts * 3];
    float norm[numVerts * 3];
    float uv[numVerts * 2];
    float w[numVerts * 4];
    uint32_t bidx[numVerts];
    for (uint32_t i = 0; i < numVerts; i++) {
        pos[i * 3 + 0] = (float)i;
        pos[i * 3 + 1] = (float)i * 0.5f;
        pos[i * 3 + 2] = -1.0f;
        norm[i * 3 + 0] = 0.0f;
        norm[i * 3 + 1] = 0.0f;
        norm[i * 3 + 2] = 1.0f;
        uv[i * 2 + 0] = (float)i / 21.0f;
        uv[i * 2 + 1] = 0.25f;
        w[i * 4 + 0] = 0.7f;
        w[i * 4 + 1] = 0.3f;
        w[i * 4 + 2] = 0.0f;
        w[i * 4 + 3] = 0.0f;
        bidx[i] = PackBones((uint8_t)i, (uint8_t)((i + 1) % 21), 255, 255);
    }
    // Two meshes sharing vertices, second mesh is a tristrip
    const uint16_t mesh0Idx[] = {0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7, 8, 8, 9, 10};
    const uint16_t mesh1Idx[] = {10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 0};
    PortSkinMeshInput meshes[2] = {
        {mesh0Idx, (uint32_t)(sizeof(mesh0Idx) / sizeof(mesh0Idx[0])), PORT_SKIN_PRIM_TRIANGLES},
        {mesh1Idx, (uint32_t)(sizeof(mesh1Idx) / sizeof(mesh1Idx[0])), PORT_SKIN_PRIM_TRISTRIP},
    };
    PortSkinSource src;
    memset(&src, 0, sizeof(src));
    src.numVertices = numVerts;
    src.numBones = 21;
    src.positions = pos;
    src.normals = norm;
    src.texCoords = uv;
    src.weights = w;
    src.indices = bidx;
    src.meshes = meshes;
    src.numMeshes = 2;
    src.prelit = false;

    PortSkinPaletteOutput out;
    CHECK(PortSkinPaletteBuild(src, &out));
    CHECK(out.singlePalette);
    CHECK(out.numBatches == 2);
    CHECK(out.numVertices == numVerts);
    CHECK(out.batches[0].meshIndex == 0 && out.batches[0].numIndices == 15);
    CHECK(out.batches[1].meshIndex == 1 && out.batches[1].numIndices == 30);
    CHECK(out.batches[0].boneCount == 21 && out.batches[1].boneCount == 21);
    for (uint32_t v = 0; v < out.numVertices; v++) {
        CHECK(out.vertices[v].weight[0] + out.vertices[v].weight[1] + out.vertices[v].weight[2] +
                  out.vertices[v].weight[3] ==
              255);
        CHECK(out.vertices[v].boneIdx[2] == 0 && out.vertices[v].boneIdx[3] == 0);
        CHECK(out.vertices[v].boneIdx[0] % 3 == 0 && out.vertices[v].boneIdx[0] < 21 * 3);
        CHECK(out.vertices[v].boneIdx[1] % 3 == 0 && out.vertices[v].boneIdx[1] < 21 * 3);
    }
    PortSkinPaletteFree(&out);
}

static void CheckMultiBatchSplitAndEquivalence()
{
    // 32-bone mesh with 1..4 weights splits into <=22-bone batches
    const uint32_t numBones = 32;
    const uint32_t numVerts = 64;
    float pos[numVerts * 3];
    float norm[numVerts * 3];
    float uv[numVerts * 2];
    float w[numVerts * 4];
    uint32_t bidx[numVerts];

    for (uint32_t i = 0; i < numVerts; i++) {
        pos[i * 3 + 0] = cosf((float)i * 0.3f) * 1.5f;
        pos[i * 3 + 1] = sinf((float)i * 0.4f) * 1.2f;
        pos[i * 3 + 2] = (float)i * 0.05f;
        float nx = cosf((float)i * 0.7f);
        float ny = sinf((float)i * 0.7f);
        float nz = 0.5f;
        float nlen = sqrtf(nx * nx + ny * ny + nz * nz);
        norm[i * 3 + 0] = nx / nlen;
        norm[i * 3 + 1] = ny / nlen;
        norm[i * 3 + 2] = nz / nlen;
        uv[i * 2 + 0] = (float)(i & 7) / 8.0f;
        uv[i * 2 + 1] = (float)(i >> 3) / 8.0f;

        uint8_t b0 = (uint8_t)(i / 2);
        uint8_t b1 = (uint8_t)(b0 + 1 < numBones ? b0 + 1 : numBones - 1);
        uint8_t b2 = (uint8_t)(b0 + 2 < numBones ? b0 + 2 : numBones - 1);
        uint8_t b3 = (uint8_t)(b0 + 3 < numBones ? b0 + 3 : numBones - 1);
        bidx[i] = PackBones(b0, b1, b2, b3);
        switch (i & 3) {
        case 0:
            w[i * 4 + 0] = 1.0f;
            w[i * 4 + 1] = 0.0f;
            w[i * 4 + 2] = 0.0f;
            w[i * 4 + 3] = 0.0f;
            break;
        case 1:
            w[i * 4 + 0] = 0.6f;
            w[i * 4 + 1] = 0.4f;
            w[i * 4 + 2] = 0.0f;
            w[i * 4 + 3] = 0.0f;
            break;
        case 2:
            w[i * 4 + 0] = 0.5f;
            w[i * 4 + 1] = 0.3f;
            w[i * 4 + 2] = 0.2f;
            w[i * 4 + 3] = 0.0f;
            break;
        default:
            w[i * 4 + 0] = 0.4f;
            w[i * 4 + 1] = 0.3f;
            w[i * 4 + 2] = 0.2f;
            w[i * 4 + 3] = 0.1f;
            break;
        }
    }

    // 62 triangles spanning bones 0..31 in chain order
    const uint32_t numTris = 62;
    uint16_t srcIdx[numTris * 3];
    for (uint32_t t = 0; t < numTris; t++) {
        srcIdx[t * 3 + 0] = (uint16_t)t;
        srcIdx[t * 3 + 1] = (uint16_t)(t + 1);
        srcIdx[t * 3 + 2] = (uint16_t)(t + 2);
    }

    PortSkinMeshInput mesh = {srcIdx, numTris * 3, PORT_SKIN_PRIM_TRIANGLES};
    PortSkinSource src;
    memset(&src, 0, sizeof(src));
    src.numVertices = numVerts;
    src.numBones = numBones;
    src.positions = pos;
    src.normals = norm;
    src.texCoords = uv;
    src.weights = w;
    src.indices = bidx;
    src.meshes = &mesh;
    src.numMeshes = 1;
    src.prelit = false;

    PortSkinPaletteOutput out;
    CHECK(PortSkinPaletteBuild(src, &out));
    CHECK(!out.singlePalette);
    CHECK(out.numBatches >= 2 && out.numBatches <= 3);
    CHECK(out.numIndices == numTris * 3);

    // Synthetic 3x4 camera-space bone matrices for equivalence check
    float boneMtx[numBones][3][4];
    for (uint32_t b = 0; b < numBones; b++) {
        float ang = (float)b * 0.11f;
        float ca = cosf(ang), sa = sinf(ang);
        boneMtx[b][0][0] = ca;
        boneMtx[b][0][1] = -sa;
        boneMtx[b][0][2] = 0.0f;
        boneMtx[b][0][3] = (float)b * 0.1f;
        boneMtx[b][1][0] = sa;
        boneMtx[b][1][1] = ca;
        boneMtx[b][1][2] = 0.0f;
        boneMtx[b][1][3] = -0.2f * (float)b;
        boneMtx[b][2][0] = 0.0f;
        boneMtx[b][2][1] = 0.0f;
        boneMtx[b][2][2] = 1.0f;
        boneMtx[b][2][3] = 5.0f + 0.05f * (float)b;
    }

    uint32_t totalBatchIndices = 0;
    float maxPosErr = 0.0f;
    float maxNormErr = 0.0f;
    for (uint32_t bi = 0; bi < out.numBatches; bi++) {
        const PortSkinBatch &batch = out.batches[bi];
        CHECK(batch.boneCount > 0 && batch.boneCount <= PORT_SKIN_MAX_PALETTE_BONES);
        CHECK(batch.firstIndex == totalBatchIndices);
        totalBatchIndices += batch.numIndices;

        // Check every emitted vertex matches CPU reference skinning
        for (uint32_t ii = 0; ii < batch.numIndices; ii++) {
            uint16_t gvIdx = out.indices[batch.firstIndex + ii];
            CHECK(gvIdx < out.numVertices);
            const PortSkinGpuVertex &gv = out.vertices[gvIdx];

            // Find matching source vertex by position
            uint32_t sv = numVerts;
            for (uint32_t v = 0; v < numVerts; v++) {
                if (pos[v * 3 + 0] == gv.position[0] && pos[v * 3 + 1] == gv.position[1] &&
                    pos[v * 3 + 2] == gv.position[2]) {
                    sv = v;
                    break;
                }
            }
            CHECK(sv < numVerts);
            if (sv >= numVerts)
                continue;

            // GPU shader 4-bone blend arithmetic
            float gpuM[3][4];
            memset(gpuM, 0, sizeof(gpuM));
            for (int k = 0; k < 4; k++) {
                CHECK(gv.boneIdx[k] % 3 == 0);
                uint8_t slot = (uint8_t)(gv.boneIdx[k] / 3);
                CHECK(slot < batch.boneCount);
                uint8_t globalBone = batch.boneMap[slot];
                float wk = (float)gv.weight[k] / 255.0f;
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 4; c++)
                        gpuM[r][c] += boneMtx[globalBone][r][c] * wk;
            }
            float gpuPos[3], gpuN[3];
            for (int r = 0; r < 3; r++) {
                gpuPos[r] = gpuM[r][0] * gv.position[0] + gpuM[r][1] * gv.position[1] +
                            gpuM[r][2] * gv.position[2] + gpuM[r][3];
                gpuN[r] = gpuM[r][0] * (float)gv.normal[0] + gpuM[r][1] * (float)gv.normal[1] +
                          gpuM[r][2] * (float)gv.normal[2];
            }
            float gpuNLen = sqrtf(gpuN[0] * gpuN[0] + gpuN[1] * gpuN[1] + gpuN[2] * gpuN[2]);
            CHECK(gpuNLen > 1e-3f);
            for (int r = 0; r < 3; r++)
                gpuN[r] /= gpuNLen;

            // CPU reference skinning
            float cpuM[3][4];
            memset(cpuM, 0, sizeof(cpuM));
            const float *sw = w + sv * 4;
            uint32_t packed = bidx[sv];
            if (sw[0] >= 1.0f) {
                memcpy(cpuM, boneMtx[packed & 0xffu], sizeof(cpuM));
            } else {
                for (int k = 0; k < 4; k++) {
                    if (sw[k] <= 0.0f)
                        continue;
                    uint8_t gb = (uint8_t)((packed >> (8 * k)) & 0xffu);
                    for (int r = 0; r < 3; r++)
                        for (int c = 0; c < 4; c++)
                            cpuM[r][c] += boneMtx[gb][r][c] * sw[k];
                }
            }
            float cpuPos[3], cpuN[3];
            for (int r = 0; r < 3; r++) {
                cpuPos[r] = cpuM[r][0] * pos[sv * 3 + 0] + cpuM[r][1] * pos[sv * 3 + 1] +
                            cpuM[r][2] * pos[sv * 3 + 2] + cpuM[r][3];
                cpuN[r] = cpuM[r][0] * norm[sv * 3 + 0] + cpuM[r][1] * norm[sv * 3 + 1] +
                          cpuM[r][2] * norm[sv * 3 + 2];
            }
            float cpuNLen = sqrtf(cpuN[0] * cpuN[0] + cpuN[1] * cpuN[1] + cpuN[2] * cpuN[2]);
            for (int r = 0; r < 3; r++)
                cpuN[r] /= cpuNLen;

            for (int r = 0; r < 3; r++) {
                float pe = fabsf(gpuPos[r] - cpuPos[r]);
                float ne = fabsf(gpuN[r] - cpuN[r]);
                if (pe > maxPosErr)
                    maxPosErr = pe;
                if (ne > maxNormErr)
                    maxNormErr = ne;
            }
        }
    }
    CHECK(totalBatchIndices == out.numIndices);
    // 8-bit weight quantization + 8-bit normal quantization error bounds
    CHECK(maxPosErr < 0.01f);
    CHECK(maxNormErr < 0.02f);
    PortSkinPaletteFree(&out);
}

static void CheckRejectionFallbacks()
{
    const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const float norm[9] = {0, 0, 1, 0, 0, 1, 0, 0, 1};
    const float w[12] = {0.5f, 0.5f, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    const uint32_t validIdx[3] = {PackBones(0, 1, 0, 0), PackBones(0, 0, 0, 0), PackBones(1, 0, 0, 0)};
    const uint32_t badIdx[3] = {PackBones(0, 5, 0, 0), PackBones(0, 0, 0, 0), PackBones(1, 0, 0, 0)};
    const uint16_t tri[3] = {0, 1, 2};
    PortSkinMeshInput mesh = {tri, 3, PORT_SKIN_PRIM_TRIANGLES};

    PortSkinSource src;
    memset(&src, 0, sizeof(src));
    src.numVertices = 3;
    src.numBones = 4;
    src.positions = pos;
    src.normals = norm;
    src.weights = w;
    src.indices = badIdx;
    src.meshes = &mesh;
    src.numMeshes = 1;

    PortSkinPaletteOutput out;
    // Out-of-range bone index -> rejected cleanly
    CHECK(!PortSkinPaletteBuild(src, &out));

    // Prelit geometry -> rejected cleanly
    src.indices = validIdx;
    src.prelit = true;
    CHECK(!PortSkinPaletteBuild(src, &out));

    // Missing normals -> rejected cleanly
    src.prelit = false;
    src.normals = NULL;
    CHECK(!PortSkinPaletteBuild(src, &out));

    // Valid baseline succeeds
    src.normals = norm;
    CHECK(PortSkinPaletteBuild(src, &out));
    CHECK(out.numBatches == 1 && out.numVertices == 3 && out.numIndices == 3);
    PortSkinPaletteFree(&out);
}

int main()
{
    CheckWeightQuantization();
    CheckUnsplitMesh();
    CheckMultiBatchSplitAndEquivalence();
    CheckRejectionFallbacks();
    if (failures) {
        fprintf(stderr, "skin_palette_3ds: %d failure(s)\n", failures);
        return 1;
    }
    return 0;
}
