#ifndef GTASA_3DS_WORLD_LAYOUT_H
#define GTASA_3DS_WORLD_LAYOUT_H

#include <stdint.h>

// Compute PICA vertex buffer permutation and config without 3DS headers.
inline void PortWorldComponentLayout(bool four, uint32_t *permutation, uint32_t *config)
{
    *permutation = four ? 0x4320u : 0x43210u;
    *config = (32u << 16) | ((four ? 4u : 5u) << 28);
}

// World vertex buffer layouts preserving attribute slot order v0,v3,v2,v1,v4.
enum PortWorldVertexLayout {
    PORT_WORLD_LAYOUT_FLOAT_5 = 0,
    PORT_WORLD_LAYOUT_FLOAT_4 = 1,
    PORT_WORLD_LAYOUT_PACKED_20 = 2,
    PORT_WORLD_LAYOUT_PACKED_24 = 3,
    PORT_WORLD_LAYOUT_COUNT = 4,
};

inline bool PortWorldLayoutPacked(int layout)
{
    return layout == PORT_WORLD_LAYOUT_PACKED_20 || layout == PORT_WORLD_LAYOUT_PACKED_24;
}

inline bool PortWorldLayoutFour(int layout)
{
    return layout == PORT_WORLD_LAYOUT_FLOAT_4 || layout == PORT_WORLD_LAYOUT_PACKED_20;
}

inline void PortWorldLayoutBuffer(int layout, uint32_t *permutation, uint32_t *config, uint32_t *stride,
                                  uint32_t *fetchedBytes)
{
    uint32_t perm = 0x43210u;
    uint32_t components = 5u;
    uint32_t bytes = 32u;
    switch (layout) {
    case PORT_WORLD_LAYOUT_FLOAT_4:
        perm = 0x4320u;
        components = 4u;
        bytes = 32u;
        break;
    case PORT_WORLD_LAYOUT_PACKED_20:
        perm = 0x4320u;
        components = 4u;
        bytes = 20u;
        break;
    case PORT_WORLD_LAYOUT_PACKED_24:
        perm = 0x43210u;
        components = 5u;
        bytes = 24u;
        break;
    default:
        break;
    }
    if (permutation)
        *permutation = perm;
    if (config)
        *config = (bytes << 16) | (components << 28);
    if (stride)
        *stride = bytes;
    if (fetchedBytes)
        *fetchedBytes = bytes;
}

// Per-model quantization offset and scale for 16-bit packed vertices.
struct PortWorldPackTransform {
    float posOffset[3];
    float posScale[3];
    float uvOffset[2];
    float uvScale[2];
    bool packed;
};

inline void PortWorldPackIdentity(PortWorldPackTransform *out)
{
    out->posOffset[0] = out->posOffset[1] = out->posOffset[2] = 0.0f;
    out->posScale[0] = out->posScale[1] = out->posScale[2] = 1.0f;
    out->uvOffset[0] = out->uvOffset[1] = 0.0f;
    out->uvScale[0] = out->uvScale[1] = 1.0f;
    out->packed = false;
}

inline bool PortWorldPackFinite(float v)
{
    return v >= -1e30f && v <= 1e30f;
}

// Bounds for 16-bit position and UV; rejects outliers to keep precision
inline bool PortWorldPackBounds(const float *positions, unsigned posStrideFloats, const float *texCoords,
                                unsigned uvStrideFloats, uint32_t count, PortWorldPackTransform *out)
{
    PortWorldPackIdentity(out);
    if (!positions || count == 0 || posStrideFloats < 3)
        return false;
    const float MAX_POS_HALF = 512.0f;
    const float MAX_UV_HALF = 256.0f;
    const float INV_SHORT = 1.0f / 32767.0f;
    float minP[3], maxP[3];
    for (int a = 0; a < 3; a++) {
        float v = positions[a];
        if (!PortWorldPackFinite(v))
            return false;
        minP[a] = maxP[a] = v;
    }
    for (uint32_t i = 1; i < count; i++) {
        const float *p = positions + i * posStrideFloats;
        for (int a = 0; a < 3; a++) {
            float v = p[a];
            if (!PortWorldPackFinite(v))
                return false;
            if (v < minP[a])
                minP[a] = v;
            if (v > maxP[a])
                maxP[a] = v;
        }
    }
    for (int a = 0; a < 3; a++) {
        float half = 0.5f * (maxP[a] - minP[a]);
        if (!PortWorldPackFinite(half) || half > MAX_POS_HALF)
            return false;
        out->posOffset[a] = 0.5f * (minP[a] + maxP[a]);
        out->posScale[a] = half > 0.0f ? half * INV_SHORT : 0.0f;
    }
    if (texCoords && uvStrideFloats >= 2) {
        float minU[2], maxU[2];
        for (int a = 0; a < 2; a++) {
            float v = texCoords[a];
            if (!PortWorldPackFinite(v))
                return false;
            minU[a] = maxU[a] = v;
        }
        for (uint32_t i = 1; i < count; i++) {
            const float *t = texCoords + i * uvStrideFloats;
            for (int a = 0; a < 2; a++) {
                float v = t[a];
                if (!PortWorldPackFinite(v))
                    return false;
                if (v < minU[a])
                    minU[a] = v;
                if (v > maxU[a])
                    maxU[a] = v;
            }
        }
        for (int a = 0; a < 2; a++) {
            float half = 0.5f * (maxU[a] - minU[a]);
            if (!PortWorldPackFinite(half) || half > MAX_UV_HALF) {
                PortWorldPackIdentity(out);
                return false;
            }
            out->uvOffset[a] = 0.5f * (minU[a] + maxU[a]);
            out->uvScale[a] = half > 0.0f ? half * INV_SHORT : 0.0f;
        }
    } else {
        out->uvOffset[0] = out->uvOffset[1] = 0.0f;
        out->uvScale[0] = out->uvScale[1] = 0.0f;
    }
    out->packed = true;
    return true;
}

inline int16_t PortWorldPackShort(float value, float offset, float scale)
{
    if (scale <= 0.0f)
        return 0;
    float q = (value - offset) / scale;
    if (q > 32767.0f)
        q = 32767.0f;
    else if (q < -32767.0f)
        q = -32767.0f;
    return (int16_t)(q >= 0.0f ? q + 0.5f : q - 0.5f);
}

// Fold per-model offset and scale into model matrix on CPU
inline void PortWorldComposeModel(const float model[3][3], const float translation[3], const float posOffset[3],
                                  const float posScale[3], float outModel[3][3], float outTranslation[3])
{
    for (int k = 0; k < 3; k++)
        outTranslation[k] = translation[k] + model[0][k] * posOffset[0] + model[1][k] * posOffset[1] +
                            model[2][k] * posOffset[2];
    for (int j = 0; j < 3; j++)
        for (int k = 0; k < 3; k++)
            outModel[j][k] = model[j][k] * posScale[j];
}

// Pack four 24-bit PICA float values into three 32-bit words.
inline void PortWorldPackFixed(const uint32_t values[4], uint32_t packed[3])
{
    for (int word = 0; word < 3; word++) {
        packed[word] = 0;
        for (int byte = 0; byte < 4; byte++) {
            int source = word * 4 + byte;
            packed[word] |= ((values[source / 3] >> (8 * (source % 3))) & 0xffu) << (8 * byte);
        }
    }
    uint32_t swap = packed[0];
    packed[0] = packed[2];
    packed[2] = swap;
}

#endif
