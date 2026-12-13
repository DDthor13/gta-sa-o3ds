#ifndef GTASA_3DS_SKIN_PALETTE_H
#define GTASA_3DS_SKIN_PALETTE_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// task-64: portable 4-weight GPU skinning vertex layout and bone-palette splitter
// - pure C++98 with zero 3DS or RenderWare dependencies
// - 22 bones/batch fits c28..c93 with zero CJ splits

enum {
    PORT_SKIN_MAX_PALETTE_BONES = 22,
    PORT_SKIN_MAX_BONES = 256,
    PORT_SKIN_PRIM_TRIANGLES = 0,
    PORT_SKIN_PRIM_TRISTRIP = 1,
    PORT_SKIN_PRIM_TRIFAN = 2,
};

// Static GPU-skinning vertex (32 bytes, 5 components)
// - boneIdx values are pre-multiplied by 3 for mova a0.xy
// - weight values are largest-remainder quantized (0..255, sum == 255)
struct PortSkinGpuVertex {
    float position[3];
    uint8_t boneIdx[4];
    float texCoord[2];
    int8_t normal[4];
    uint8_t weight[4];
};

typedef char PortSkinCheckVertexSize[sizeof(PortSkinGpuVertex) == 32 ? 1 : -1];

struct PortSkinBatch {
    uint32_t meshIndex;
    uint32_t firstIndex;
    uint32_t numIndices;
    uint8_t boneCount;
    uint8_t boneMap[PORT_SKIN_MAX_PALETTE_BONES];
};

struct PortSkinMeshInput {
    const uint16_t *indices;
    uint32_t numIndices;
    int primitive;
};

struct PortSkinSource {
    uint32_t numVertices;
    uint32_t numBones;
    const float *positions;
    const float *normals;
    const float *texCoords;
    const float *weights;
    const uint32_t *indices;
    const PortSkinMeshInput *meshes;
    uint32_t numMeshes;
    bool prelit;
};

struct PortSkinPaletteOutput {
    PortSkinGpuVertex *vertices;
    uint32_t numVertices;
    uint16_t *indices;
    uint32_t numIndices;
    PortSkinBatch *batches;
    uint32_t numBatches;
    bool singlePalette;
};

inline int8_t PortSkinPackNormal(float value)
{
    float scaled = value * 127.0f;
    if (scaled > 127.0f)
        scaled = 127.0f;
    if (scaled < -127.0f)
        scaled = -127.0f;
    return (int8_t)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
}

// Largest-remainder quantization of 4 weights to sum 255
inline void PortSkinQuantizeWeights(const float w[4], uint8_t out[4])
{
    if (w[0] >= 1.0f) {
        out[0] = 255;
        out[1] = out[2] = out[3] = 0;
        return;
    }
    float cw[4];
    float sum = 0.0f;
    for (int k = 0; k < 4; k++) {
        cw[k] = w[k] > 0.0f ? w[k] : 0.0f;
        sum += cw[k];
    }
    if (sum <= 0.0f) {
        out[0] = 255;
        out[1] = out[2] = out[3] = 0;
        return;
    }
    int q[4];
    float rem[4];
    int total = 0;
    for (int k = 0; k < 4; k++) {
        float scaled = (cw[k] / sum) * 255.0f;
        int base = (int)scaled;
        if (base > 255)
            base = 255;
        q[k] = base;
        rem[k] = cw[k] > 0.0f ? scaled - (float)base : -1.0f;
        total += base;
    }
    while (total < 255) {
        int best = 0;
        float bestRem = -2.0f;
        for (int k = 0; k < 4; k++) {
            if (rem[k] > bestRem) {
                bestRem = rem[k];
                best = k;
            }
        }
        q[best]++;
        rem[best] = -2.0f;
        total++;
    }
    while (total > 255) {
        int best = 0;
        for (int k = 0; k < 4; k++) {
            if (q[k] > q[best])
                best = k;
        }
        q[best]--;
        total--;
    }
    for (int k = 0; k < 4; k++)
        out[k] = (uint8_t)q[k];
}

inline void PortSkinPaletteFree(PortSkinPaletteOutput *out)
{
    if (!out)
        return;
    free(out->vertices);
    free(out->indices);
    free(out->batches);
    memset(out, 0, sizeof(*out));
}

namespace port_skin_detail {

struct VertSkin {
    uint8_t bone[4];
    uint8_t weight[4];
};

struct Tri {
    uint16_t v[3];
};

struct TriBones {
    uint8_t bones[12];
    uint8_t count;
};

struct Builder {
    PortSkinGpuVertex *verts;
    uint32_t numVerts;
    uint32_t capVerts;
    uint16_t *indices;
    uint32_t numIndices;
    uint32_t capIndices;
    PortSkinBatch *batches;
    uint32_t numBatches;
    uint32_t capBatches;

    Builder()
        : verts(NULL),
          numVerts(0),
          capVerts(0),
          indices(NULL),
          numIndices(0),
          capIndices(0),
          batches(NULL),
          numBatches(0),
          capBatches(0)
    {
    }

    void FreeAll()
    {
        free(verts);
        free(indices);
        free(batches);
        verts = NULL;
        indices = NULL;
        batches = NULL;
    }

    bool ReserveVerts(uint32_t need)
    {
        if (need <= capVerts)
            return true;
        uint32_t next = capVerts ? capVerts * 2 : 256;
        while (next < need)
            next *= 2;
        if (next > 65536)
            next = 65536;
        if (need > next)
            return false;
        PortSkinGpuVertex *mem = (PortSkinGpuVertex *)realloc(verts, (size_t)next * sizeof(PortSkinGpuVertex));
        if (!mem)
            return false;
        verts = mem;
        capVerts = next;
        return true;
    }

    bool ReserveIndices(uint32_t need)
    {
        if (need <= capIndices)
            return true;
        uint32_t next = capIndices ? capIndices * 2 : 512;
        while (next < need)
            next *= 2;
        uint16_t *mem = (uint16_t *)realloc(indices, (size_t)next * sizeof(uint16_t));
        if (!mem)
            return false;
        indices = mem;
        capIndices = next;
        return true;
    }

    bool PushBatch(const PortSkinBatch &batch)
    {
        if (numBatches >= capBatches) {
            uint32_t next = capBatches ? capBatches * 2 : 8;
            PortSkinBatch *mem = (PortSkinBatch *)realloc(batches, (size_t)next * sizeof(PortSkinBatch));
            if (!mem)
                return false;
            batches = mem;
            capBatches = next;
        }
        batches[numBatches++] = batch;
        return true;
    }
};

inline void SortBytes(uint8_t *arr, int count)
{
    for (int i = 1; i < count; i++) {
        uint8_t key = arr[i];
        int j = i;
        while (j > 0 && arr[j - 1] > key) {
            arr[j] = arr[j - 1];
            j--;
        }
        arr[j] = key;
    }
}

inline void BuildGlobalToLocal(const uint8_t *boneMap, int boneCount, uint8_t globalToLocal[PORT_SKIN_MAX_BONES])
{
    memset(globalToLocal, 0xff, PORT_SKIN_MAX_BONES);
    for (int i = 0; i < boneCount; i++)
        globalToLocal[boneMap[i]] = (uint8_t)i;
}

// Expand list, strip, or fan into triangles; NULL counts
inline bool ExpandTriangles(const PortSkinMeshInput &mesh, uint32_t numVertices, Tri *out, uint32_t *outCount)
{
    if (mesh.numIndices > 0 && !mesh.indices)
        return false;
    uint32_t used = 0;
    if (mesh.primitive == PORT_SKIN_PRIM_TRIANGLES) {
        uint32_t tris = mesh.numIndices / 3;
        for (uint32_t t = 0; t < tris; t++) {
            uint16_t a = mesh.indices[t * 3 + 0];
            uint16_t b = mesh.indices[t * 3 + 1];
            uint16_t c = mesh.indices[t * 3 + 2];
            if (a >= numVertices || b >= numVertices || c >= numVertices)
                return false;
            if (a == b || b == c || a == c)
                continue;
            if (out) {
                out[used].v[0] = a;
                out[used].v[1] = b;
                out[used].v[2] = c;
            }
            used++;
        }
        *outCount = used;
        return true;
    }
    if (mesh.primitive != PORT_SKIN_PRIM_TRISTRIP && mesh.primitive != PORT_SKIN_PRIM_TRIFAN)
        return false;
    for (uint32_t i = 0; i + 2 < mesh.numIndices; i++) {
        uint16_t a = mesh.primitive == PORT_SKIN_PRIM_TRIFAN ? mesh.indices[0] : mesh.indices[i];
        uint16_t b = mesh.indices[i + 1];
        uint16_t c = mesh.indices[i + 2];
        if (a >= numVertices || b >= numVertices || c >= numVertices)
            return false;
        if (a == b || b == c || a == c)
            continue;
        if (mesh.primitive == PORT_SKIN_PRIM_TRISTRIP && (i & 1u)) {
            uint16_t swap = a;
            a = b;
            b = swap;
        }
        if (out) {
            out[used].v[0] = a;
            out[used].v[1] = b;
            out[used].v[2] = c;
        }
        used++;
    }
    *outCount = used;
    return true;
}

inline void GatherTriBones(const Tri &tri, const VertSkin *vskin, TriBones *out)
{
    uint8_t count = 0;
    for (int corner = 0; corner < 3; corner++) {
        const VertSkin &vs = vskin[tri.v[corner]];
        for (int k = 0; k < 4; k++) {
            if (vs.weight[k] == 0)
                continue;
            uint8_t bone = vs.bone[k];
            bool seen = false;
            for (uint8_t j = 0; j < count; j++) {
                if (out->bones[j] == bone) {
                    seen = true;
                    break;
                }
            }
            if (!seen)
                out->bones[count++] = bone;
        }
    }
    out->count = count;
}

inline bool EmitVertex(Builder &b, const PortSkinSource &src, const VertSkin *vskin, uint16_t srcIdx,
                       const uint8_t globalToLocal[PORT_SKIN_MAX_BONES], uint16_t *remap, uint32_t *touched,
                       uint32_t *numTouched, uint16_t *outIdx)
{
    if (remap[srcIdx] != 0xffffu) {
        *outIdx = remap[srcIdx];
        return true;
    }
    if (b.numVerts >= 65536u || !b.ReserveVerts(b.numVerts + 1))
        return false;
    uint16_t dstIdx = (uint16_t)b.numVerts++;
    PortSkinGpuVertex &dst = b.verts[dstIdx];
    const float *p = src.positions + (size_t)srcIdx * 3;
    const float *n = src.normals + (size_t)srcIdx * 3;
    dst.position[0] = p[0];
    dst.position[1] = p[1];
    dst.position[2] = p[2];
    dst.texCoord[0] = src.texCoords ? src.texCoords[(size_t)srcIdx * 2 + 0] : 0.0f;
    dst.texCoord[1] = src.texCoords ? src.texCoords[(size_t)srcIdx * 2 + 1] : 0.0f;
    dst.normal[0] = PortSkinPackNormal(n[0]);
    dst.normal[1] = PortSkinPackNormal(n[1]);
    dst.normal[2] = PortSkinPackNormal(n[2]);
    dst.normal[3] = 0;
    const VertSkin &vs = vskin[srcIdx];
    for (int k = 0; k < 4; k++) {
        dst.weight[k] = vs.weight[k];
        if (vs.weight[k] > 0) {
            uint8_t local = globalToLocal[vs.bone[k]];
            if (local >= PORT_SKIN_MAX_PALETTE_BONES)
                return false;
            dst.boneIdx[k] = (uint8_t)(local * 3u);
        } else {
            dst.boneIdx[k] = 0;
        }
    }
    remap[srcIdx] = dstIdx;
    if (touched && numTouched)
        touched[(*numTouched)++] = srcIdx;
    *outIdx = dstIdx;
    return true;
}

inline bool EmitBatchTris(Builder &b, const PortSkinSource &src, const VertSkin *vskin, const Tri *tris,
                          const uint32_t *triList, uint32_t triCount, uint32_t meshIndex, const uint8_t *boneMap,
                          int boneCount, uint16_t *remap, uint32_t *touched, bool resetRemap)
{
    if (triCount == 0)
        return true;
    uint8_t globalToLocal[PORT_SKIN_MAX_BONES];
    BuildGlobalToLocal(boneMap, boneCount, globalToLocal);
    uint32_t firstIndex = b.numIndices;
    if (!b.ReserveIndices(b.numIndices + triCount * 3))
        return false;
    uint32_t numTouched = 0;
    for (uint32_t i = 0; i < triCount; i++) {
        const Tri &t = tris[triList ? triList[i] : i];
        for (int corner = 0; corner < 3; corner++) {
            uint16_t outIdx = 0;
            if (!EmitVertex(b, src, vskin, t.v[corner], globalToLocal, remap, resetRemap ? touched : NULL,
                            resetRemap ? &numTouched : NULL, &outIdx)) {
                if (resetRemap)
                    for (uint32_t r = 0; r < numTouched; r++)
                        remap[touched[r]] = 0xffffu;
                return false;
            }
            b.indices[b.numIndices++] = outIdx;
        }
    }
    if (resetRemap) {
        for (uint32_t r = 0; r < numTouched; r++)
            remap[touched[r]] = 0xffffu;
    }
    PortSkinBatch batch;
    memset(&batch, 0, sizeof(batch));
    batch.meshIndex = meshIndex;
    batch.firstIndex = firstIndex;
    batch.numIndices = triCount * 3;
    batch.boneCount = (uint8_t)boneCount;
    memcpy(batch.boneMap, boneMap, (size_t)boneCount);
    return b.PushBatch(batch);
}

}  // namespace port_skin_detail

// Build static GPU-skinning vertex/index buffers and bone-palette batches
// - returns false on prelit, no normals, bad bones, OOM
inline bool PortSkinPaletteBuild(const PortSkinSource &src, PortSkinPaletteOutput *out)
{
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (src.prelit || src.numVertices == 0 || src.numVertices > 65536u || src.numBones == 0 ||
        src.numBones > PORT_SKIN_MAX_BONES || !src.positions || !src.normals || !src.weights || !src.indices ||
        !src.meshes || src.numMeshes == 0)
        return false;

    using namespace port_skin_detail;
    VertSkin *vskin = (VertSkin *)malloc((size_t)src.numVertices * sizeof(VertSkin));
    if (!vskin)
        return false;

    // Validate bone ranges and quantize weights per vertex
    for (uint32_t v = 0; v < src.numVertices; v++) {
        const float *w = src.weights + (size_t)v * 4;
        uint32_t packed = src.indices[v];
        uint8_t rawBone[4];
        for (int k = 0; k < 4; k++)
            rawBone[k] = (uint8_t)((packed >> (8 * k)) & 0xffu);
        if (rawBone[0] >= src.numBones) {
            free(vskin);
            return false;
        }
        if (w[0] < 1.0f) {
            for (int k = 1; k < 4; k++) {
                if (w[k] > 0.0f && rawBone[k] >= src.numBones) {
                    free(vskin);
                    return false;
                }
            }
        }
        PortSkinQuantizeWeights(w, vskin[v].weight);
        for (int k = 0; k < 4; k++)
            vskin[v].bone[k] = vskin[v].weight[k] > 0 ? rawBone[k] : 0;
    }

    uint32_t *meshTriOffset = (uint32_t *)malloc((size_t)(src.numMeshes + 1) * sizeof(uint32_t));
    if (!meshTriOffset) {
        free(vskin);
        return false;
    }
    uint32_t totalTris = 0;
    for (uint32_t m = 0; m < src.numMeshes; m++) {
        meshTriOffset[m] = totalTris;
        uint32_t count = 0;
        if (!ExpandTriangles(src.meshes[m], src.numVertices, NULL, &count)) {
            free(meshTriOffset);
            free(vskin);
            return false;
        }
        totalTris += count;
    }
    meshTriOffset[src.numMeshes] = totalTris;
    if (totalTris == 0) {
        free(meshTriOffset);
        free(vskin);
        return false;
    }

    Tri *allTris = (Tri *)malloc((size_t)totalTris * sizeof(Tri));
    uint16_t *remap = (uint16_t *)malloc((size_t)src.numVertices * sizeof(uint16_t));
    uint32_t *touched = (uint32_t *)malloc((size_t)src.numVertices * sizeof(uint32_t));
    if (!allTris || !remap || !touched) {
        free(touched);
        free(remap);
        free(allTris);
        free(meshTriOffset);
        free(vskin);
        return false;
    }
    memset(remap, 0xff, (size_t)src.numVertices * sizeof(uint16_t));

    for (uint32_t m = 0; m < src.numMeshes; m++) {
        uint32_t count = 0;
        ExpandTriangles(src.meshes[m], src.numVertices, allTris + meshTriOffset[m], &count);
    }

    // Count unique active bones across the entire geometry
    uint8_t globalUsed[PORT_SKIN_MAX_BONES];
    memset(globalUsed, 0, sizeof(globalUsed));
    int globalBoneCount = 0;
    uint8_t globalBones[PORT_SKIN_MAX_BONES];
    for (uint32_t t = 0; t < totalTris; t++) {
        for (int c = 0; c < 3; c++) {
            const VertSkin &vs = vskin[allTris[t].v[c]];
            for (int k = 0; k < 4; k++) {
                if (vs.weight[k] > 0 && !globalUsed[vs.bone[k]]) {
                    globalUsed[vs.bone[k]] = 1;
                    globalBones[globalBoneCount++] = vs.bone[k];
                }
            }
        }
    }

    Builder builder;
    bool ok = true;
    bool singlePalette = globalBoneCount <= PORT_SKIN_MAX_PALETTE_BONES;

    if (singlePalette) {
        // Whole-geometry fast path: 0 duplicated vertices, 1 shared bone palette
        SortBytes(globalBones, globalBoneCount);
        for (uint32_t m = 0; ok && m < src.numMeshes; m++) {
            uint32_t start = meshTriOffset[m];
            uint32_t count = meshTriOffset[m + 1] - start;
            ok = EmitBatchTris(builder, src, vskin, allTris + start, NULL, count, m, globalBones, globalBoneCount,
                               remap, touched, false);
        }
    } else {
        // Greedy per-mesh triangle palette splitting (B = 22)
        TriBones *triBones = NULL;
        uint8_t *done = NULL;
        uint32_t *batchTris = NULL;
        uint32_t scratchCap = 0;

        for (uint32_t m = 0; ok && m < src.numMeshes; m++) {
            uint32_t start = meshTriOffset[m];
            uint32_t count = meshTriOffset[m + 1] - start;
            if (count == 0)
                continue;
            const Tri *tris = allTris + start;

            // Fast check if this single mesh fits in one palette
            uint8_t meshUsed[PORT_SKIN_MAX_BONES];
            memset(meshUsed, 0, sizeof(meshUsed));
            int meshBoneCount = 0;
            uint8_t meshBones[PORT_SKIN_MAX_BONES];
            for (uint32_t t = 0; t < count; t++) {
                for (int c = 0; c < 3; c++) {
                    const VertSkin &vs = vskin[tris[t].v[c]];
                    for (int k = 0; k < 4; k++) {
                        if (vs.weight[k] > 0 && !meshUsed[vs.bone[k]]) {
                            meshUsed[vs.bone[k]] = 1;
                            meshBones[meshBoneCount++] = vs.bone[k];
                        }
                    }
                }
            }
            if (meshBoneCount <= PORT_SKIN_MAX_PALETTE_BONES) {
                SortBytes(meshBones, meshBoneCount);
                ok = EmitBatchTris(builder, src, vskin, tris, NULL, count, m, meshBones, meshBoneCount, remap, touched,
                                   true);
                continue;
            }

            if (count > scratchCap) {
                free(triBones);
                free(done);
                free(batchTris);
                triBones = (TriBones *)malloc((size_t)count * sizeof(TriBones));
                done = (uint8_t *)malloc((size_t)count);
                batchTris = (uint32_t *)malloc((size_t)count * sizeof(uint32_t));
                if (!triBones || !done || !batchTris) {
                    ok = false;
                    break;
                }
                scratchCap = count;
            }
            for (uint32_t t = 0; t < count; t++)
                GatherTriBones(tris[t], vskin, &triBones[t]);
            memset(done, 0, (size_t)count);

            uint32_t remaining = count;
            uint32_t firstUndone = 0;
            while (ok && remaining > 0) {
                while (firstUndone < count && done[firstUndone])
                    firstUndone++;
                if (firstUndone >= count)
                    break;

                uint8_t inBatch[PORT_SKIN_MAX_BONES];
                memset(inBatch, 0, sizeof(inBatch));
                uint8_t batchBones[PORT_SKIN_MAX_PALETTE_BONES];
                int batchBoneCount = 0;
                uint32_t batchTriCount = 0;

                // Seed batch with first remaining triangle
                done[firstUndone] = 1;
                remaining--;
                batchTris[batchTriCount++] = firstUndone;
                for (uint8_t b = 0; b < triBones[firstUndone].count; b++) {
                    uint8_t bone = triBones[firstUndone].bones[b];
                    if (!inBatch[bone]) {
                        inBatch[bone] = 1;
                        batchBones[batchBoneCount++] = bone;
                    }
                }

                // Greedily sweep 0-cost triangles, then add min-new-bone triangle
                while (remaining > 0) {
                    int bestAdded = PORT_SKIN_MAX_PALETTE_BONES + 1;
                    int bestShared = -1;
                    uint32_t bestTri = count;
                    for (uint32_t t = firstUndone + 1; t < count; t++) {
                        if (done[t])
                            continue;
                        const TriBones &tb = triBones[t];
                        int added = 0;
                        for (uint8_t b = 0; b < tb.count; b++) {
                            if (!inBatch[tb.bones[b]])
                                added++;
                        }
                        if (added == 0) {
                            done[t] = 1;
                            remaining--;
                            batchTris[batchTriCount++] = t;
                        } else if (batchBoneCount + added <= PORT_SKIN_MAX_PALETTE_BONES) {
                            int shared = (int)tb.count - added;
                            if (added < bestAdded || (added == bestAdded && shared > bestShared)) {
                                bestAdded = added;
                                bestShared = shared;
                                bestTri = t;
                            }
                        }
                    }
                    if (bestTri == count)
                        break;
                    done[bestTri] = 1;
                    remaining--;
                    batchTris[batchTriCount++] = bestTri;
                    const TriBones &tb = triBones[bestTri];
                    for (uint8_t b = 0; b < tb.count; b++) {
                        uint8_t bone = tb.bones[b];
                        if (!inBatch[bone]) {
                            inBatch[bone] = 1;
                            batchBones[batchBoneCount++] = bone;
                        }
                    }
                }

                SortBytes(batchBones, batchBoneCount);
                ok = EmitBatchTris(builder, src, vskin, tris, batchTris, batchTriCount, m, batchBones, batchBoneCount,
                                   remap, touched, true);
            }
        }

        free(triBones);
        free(done);
        free(batchTris);
    }

    free(touched);
    free(remap);
    free(allTris);
    free(meshTriOffset);
    free(vskin);

    if (!ok || builder.numBatches == 0 || builder.numIndices == 0) {
        builder.FreeAll();
        return false;
    }

    out->vertices = builder.verts;
    out->numVertices = builder.numVerts;
    out->indices = builder.indices;
    out->numIndices = builder.numIndices;
    out->batches = builder.batches;
    out->numBatches = builder.numBatches;
    out->singlePalette = singlePalette;
    return true;
}

#endif
