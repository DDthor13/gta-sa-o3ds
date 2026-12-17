#ifndef GTASA_3DS_STENCIL_SHADOW_H
#define GTASA_3DS_STENCIL_SHADOW_H

#include <math.h>
#include <stdint.h>

// Compute fullscreen darkening quad alpha from the current timecycle shadow strength.
static inline uint8_t PortStencilShadowAlpha(int shadowStrength)
{
    if (shadowStrength <= 0)
        return 0u;
    int alpha = (50 * shadowStrength) >> 8;
    if (alpha > 255)
        alpha = 255;
    return (uint8_t)alpha;
}

// Skip volume rebuilds whenever timecycle shadow strength produces zero visible darkening alpha.
static inline bool PortStencilShadowShouldProcess(int shadowStrength)
{
    return PortStencilShadowAlpha(shadowStrength) != 0u;
}

// Render stencil shadow volumes only when darkening alpha is nonzero and volumes exist.
static inline bool PortStencilShadowShouldRender(uint8_t shadowAlpha, bool hasShadowObjects)
{
    return shadowAlpha != 0u && hasShadowObjects;
}

// Test whether a cached shadow volume still matches the current light direction and transform.
static inline bool PortStencilShadowCacheValid(bool volumeValid, const float lightDir[3], const float builtLightDir[3],
                                               const float pos[3], const float builtPos[3], const float right[3],
                                               const float builtRight[3], const float forward[3],
                                               const float builtForward[3])
{
    if (!volumeValid)
        return false;
    float dlx = lightDir[0] - builtLightDir[0];
    float dly = lightDir[1] - builtLightDir[1];
    float dlz = lightDir[2] - builtLightDir[2];
    if (dlx * dlx + dly * dly + dlz * dlz >= 1e-6f)
        return false;
    return pos[0] == builtPos[0] && pos[1] == builtPos[1] && pos[2] == builtPos[2] && right[0] == builtRight[0] &&
           right[1] == builtRight[1] && right[2] == builtRight[2] && forward[0] == builtForward[0] &&
           forward[1] == builtForward[1] && forward[2] == builtForward[2];
}

// Compute a conservative world bounding sphere enclosing an entity sphere and its extruded shadow.
static inline float PortStencilShadowExtrudedSphere(const float baseCentre[3], float baseRadius, const float extrude[3],
                                                    float outCentre[3])
{
    outCentre[0] = baseCentre[0] + extrude[0] * 0.5f;
    outCentre[1] = baseCentre[1] + extrude[1] * 0.5f;
    outCentre[2] = baseCentre[2] + extrude[2] * 0.5f;
    float extrudeLength = sqrtf(extrude[0] * extrude[0] + extrude[1] * extrude[1] + extrude[2] * extrude[2]);
    return baseRadius + extrudeLength * 0.5f + 0.5f;
}

// Compare ASCII texture names case-insensitively without depending on process locale settings.
static inline bool PortTextureNameEqualsIgnoreCase(const char *a, const char *b)
{
    if (!a || !b)
        return false;
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return false;
    }
    return *a == '\0' && *b == '\0';
}

// Identify CPU-only source textures that stay compact instead of upgrading to RGBA8 storage.
static inline bool PortIsCpuOnlySourceTexture(const char *textureName)
{
    if (!textureName || !textureName[0])
        return false;
    return PortTextureNameEqualsIgnoreCase(textureName, "platecharset") ||
           PortTextureNameEqualsIgnoreCase(textureName, "roadsignfont") ||
           PortTextureNameEqualsIgnoreCase(textureName, "vehiclegrunge256");
}

// Target GPU storage format selected for runtime-decoded textures.
enum PortDecodedTextureFormat {
    PORT_DECODED_TEX_RGB565 = 0,
    PORT_DECODED_TEX_RGBA4 = 1,
    PORT_DECODED_TEX_RGBA8 = 2
};

// Choose decoded GPU texture format for standard, full-RGBA8, and alpha-only high-quality scopes.
static inline PortDecodedTextureFormat PortSelectDecodedTextureFormat(bool hasAlpha, int rgba8Depth, int hqAlphaDepth,
                                                                      const char *textureName)
{
    if (rgba8Depth > 0)
        return PORT_DECODED_TEX_RGBA8;
    if (hqAlphaDepth > 0 && hasAlpha && !PortIsCpuOnlySourceTexture(textureName))
        return PORT_DECODED_TEX_RGBA8;
    return hasAlpha ? PORT_DECODED_TEX_RGBA4 : PORT_DECODED_TEX_RGB565;
}

#ifdef PLATFORM_3DS
// Renderer hooks declared for game translation units compiled outside the port source tree.
void PortRenderSetColorWriteMask(unsigned int mask);
void Port3dsPushHqAlphaTextures(bool enabled);
#endif

#endif
