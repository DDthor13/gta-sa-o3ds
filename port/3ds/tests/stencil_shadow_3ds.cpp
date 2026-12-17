#include "stencil_shadow_3ds.h"

#include <math.h>
#include <stdio.h>

namespace {

int failures;

void Check(bool ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

void CheckShadowAlphaAndEarlyOut()
{
    // Negative and zero timecycle strengths yield zero alpha and skip both passes.
    CHECK(PortStencilShadowAlpha(-10) == 0u);
    CHECK(PortStencilShadowAlpha(-1) == 0u);
    CHECK(PortStencilShadowAlpha(0) == 0u);
    CHECK(!PortStencilShadowShouldProcess(-1));
    CHECK(!PortStencilShadowShouldProcess(0));
    CHECK(!PortStencilShadowShouldRender(0u, true));
    CHECK(!PortStencilShadowShouldRender(0u, false));

    // Sub-threshold strengths below 6 quantize to zero darkening alpha.
    CHECK(PortStencilShadowAlpha(1) == 0u);
    CHECK(PortStencilShadowAlpha(5) == 0u);
    CHECK(!PortStencilShadowShouldProcess(5));

    // Strength 6 is the smallest value producing nonzero darkening alpha.
    CHECK(PortStencilShadowAlpha(6) == 1u);
    CHECK(PortStencilShadowShouldProcess(6));
    CHECK(PortStencilShadowShouldRender(1u, true));
    CHECK(!PortStencilShadowShouldRender(1u, false));

    // Daytime strengths scale linearly and clamp safely to byte range.
    CHECK(PortStencilShadowAlpha(128) == 25u);
    CHECK(PortStencilShadowAlpha(160) == 31u);
    CHECK(PortStencilShadowAlpha(255) == 49u);
    CHECK(PortStencilShadowAlpha(256) == 50u);
    CHECK(PortStencilShadowAlpha(2000) == 255u);
    CHECK(PortStencilShadowShouldRender(PortStencilShadowAlpha(160), true));
    CHECK(!PortStencilShadowShouldRender(PortStencilShadowAlpha(160), false));
}

void CheckTransformAndLightCacheValidity()
{
    const float light[3] = {0.408248f, 0.408248f, -0.816497f};
    const float pos[3] = {2495.0f, -1668.0f, 13.3f};
    const float right[3] = {1.0f, 0.0f, 0.0f};
    const float forward[3] = {0.0f, 1.0f, 0.0f};

    // Unbuilt volumes always require a build regardless of matching inputs.
    CHECK(!PortStencilShadowCacheValid(false, light, light, pos, pos, right, right, forward, forward));

    // Stationary vehicles and buildings reuse cached volumes when transform and light match.
    CHECK(PortStencilShadowCacheValid(true, light, light, pos, pos, right, right, forward, forward));

    // Tiny light direction jitter below the squared threshold keeps the cache valid.
    const float nearLight[3] = {light[0] + 0.0005f, light[1] - 0.0005f, light[2]};
    CHECK(PortStencilShadowCacheValid(true, nearLight, light, pos, pos, right, right, forward, forward));

    // Significant sun movement invalidates the cached volume along each axis.
    const float movedLightX[3] = {light[0] + 0.002f, light[1], light[2]};
    const float movedLightY[3] = {light[0], light[1] - 0.002f, light[2]};
    const float movedLightZ[3] = {light[0], light[1], light[2] + 0.002f};
    CHECK(!PortStencilShadowCacheValid(true, movedLightX, light, pos, pos, right, right, forward, forward));
    CHECK(!PortStencilShadowCacheValid(true, movedLightY, light, pos, pos, right, right, forward, forward));
    CHECK(!PortStencilShadowCacheValid(true, movedLightZ, light, pos, pos, right, right, forward, forward));

    // Any translation change invalidates the cached vehicle volume.
    const float movedPosX[3] = {pos[0] + 0.01f, pos[1], pos[2]};
    const float movedPosY[3] = {pos[0], pos[1] - 0.01f, pos[2]};
    const float movedPosZ[3] = {pos[0], pos[1], pos[2] + 0.01f};
    CHECK(!PortStencilShadowCacheValid(true, light, light, movedPosX, pos, right, right, forward, forward));
    CHECK(!PortStencilShadowCacheValid(true, light, light, movedPosY, pos, right, right, forward, forward));
    CHECK(!PortStencilShadowCacheValid(true, light, light, movedPosZ, pos, right, right, forward, forward));

    // Steering or bike lean changes right or forward basis vectors and invalidates cache.
    const float leanedRight[3] = {0.98f, 0.0f, 0.199f};
    const float turnedForward[3] = {0.1f, 0.995f, 0.0f};
    CHECK(!PortStencilShadowCacheValid(true, light, light, pos, pos, leanedRight, right, forward, forward));
    CHECK(!PortStencilShadowCacheValid(true, light, light, pos, pos, right, right, turnedForward, forward));
}

void CheckExtrudedBoundingSphere()
{
    const float baseCentre[3] = {10.0f, -20.0f, 5.0f};
    const float zeroExtrude[3] = {0.0f, 0.0f, 0.0f};
    float outCentre[3] = {0.0f, 0.0f, 0.0f};
    float radius = PortStencilShadowExtrudedSphere(baseCentre, 2.5f, zeroExtrude, outCentre);
    CHECK(Near(outCentre[0], 10.0f, 1e-5f));
    CHECK(Near(outCentre[1], -20.0f, 1e-5f));
    CHECK(Near(outCentre[2], 5.0f, 1e-5f));
    CHECK(Near(radius, 3.0f, 1e-5f));

    // Ground vehicle extrusion shifts center by half the vector and expands radius conservatively.
    const float carExtrude[3] = {3.0f, 4.0f, 0.0f};
    radius = PortStencilShadowExtrudedSphere(baseCentre, 2.0f, carExtrude, outCentre);
    CHECK(Near(outCentre[0], 11.5f, 1e-5f));
    CHECK(Near(outCentre[1], -18.0f, 1e-5f));
    CHECK(Near(outCentre[2], 5.0f, 1e-5f));
    CHECK(Near(radius, 5.0f, 1e-5f));

    // Flying vehicle extrusion of length 40 encloses both base and extruded extremes.
    const float heliExtrude[3] = {24.0f, 32.0f, 0.0f};
    const float heliRadius = 6.0f;
    radius = PortStencilShadowExtrudedSphere(baseCentre, heliRadius, heliExtrude, outCentre);
    CHECK(Near(outCentre[0], 22.0f, 1e-5f));
    CHECK(Near(outCentre[1], -4.0f, 1e-5f));
    CHECK(Near(outCentre[2], 5.0f, 1e-5f));
    CHECK(Near(radius, 26.5f, 1e-5f));

    // Farthest base and extruded points along the extrusion axis remain strictly enclosed.
    const float dirX = 24.0f / 40.0f;
    const float dirY = 32.0f / 40.0f;
    const float farBaseX = baseCentre[0] - dirX * heliRadius;
    const float farBaseY = baseCentre[1] - dirY * heliRadius;
    const float farExtX = baseCentre[0] + heliExtrude[0] + dirX * heliRadius;
    const float farExtY = baseCentre[1] + heliExtrude[1] + dirY * heliRadius;
    const float distBase = sqrtf((farBaseX - outCentre[0]) * (farBaseX - outCentre[0]) +
                                 (farBaseY - outCentre[1]) * (farBaseY - outCentre[1]));
    const float distExt = sqrtf((farExtX - outCentre[0]) * (farExtX - outCentre[0]) +
                                (farExtY - outCentre[1]) * (farExtY - outCentre[1]));
    CHECK(distBase < radius);
    CHECK(distExt < radius);
}

void CheckCpuOnlyTextureExclusion()
{
    CHECK(PortIsCpuOnlySourceTexture("platecharset"));
    CHECK(PortIsCpuOnlySourceTexture("PLATECHARSET"));
    CHECK(PortIsCpuOnlySourceTexture("PlateCharSet"));
    CHECK(PortIsCpuOnlySourceTexture("roadsignfont"));
    CHECK(PortIsCpuOnlySourceTexture("ROADSIGNFONT"));
    CHECK(PortIsCpuOnlySourceTexture("RoadSignFont"));
    CHECK(PortIsCpuOnlySourceTexture("vehiclegrunge256"));
    CHECK(PortIsCpuOnlySourceTexture("VEHICLEGRUNGE256"));
    CHECK(PortIsCpuOnlySourceTexture("VehicleGrunge256"));

    CHECK(!PortIsCpuOnlySourceTexture(NULL));
    CHECK(!PortIsCpuOnlySourceTexture(""));
    CHECK(!PortIsCpuOnlySourceTexture("platecharset2"));
    CHECK(!PortIsCpuOnlySourceTexture("platecharse"));
    CHECK(!PortIsCpuOnlySourceTexture("roadsignfont_extra"));
    CHECK(!PortIsCpuOnlySourceTexture("vehiclegrunge"));
    CHECK(!PortIsCpuOnlySourceTexture("vehiclelights128"));
    CHECK(!PortIsCpuOnlySourceTexture("vehiclepoldecals128"));
    CHECK(!PortIsCpuOnlySourceTexture("coronastar"));
    CHECK(!PortIsCpuOnlySourceTexture("shad_car"));
}

void CheckDecodedTextureFormatSelection()
{
    // Standard scope selects RGB565 for opaque textures and RGBA4 for alpha textures.
    CHECK(PortSelectDecodedTextureFormat(false, 0, 0, "vehiclelights128") == PORT_DECODED_TEX_RGB565);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 0, "coronastar") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(false, 0, 0, NULL) == PORT_DECODED_TEX_RGB565);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 0, NULL) == PORT_DECODED_TEX_RGBA4);

    // Full RGBA8 scope preserves unconditional RGBA8 upgrades for clothes textures.
    CHECK(PortSelectDecodedTextureFormat(false, 1, 0, "cj_ped_torso") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 1, 0, "cj_ped_head") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(false, 2, 0, NULL) == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 1, 1, "platecharset") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(false, 1, 1, "vehiclegrunge256") == PORT_DECODED_TEX_RGBA8);

    // Alpha-only HQ scope upgrades alpha textures while keeping opaque textures in RGB565.
    CHECK(PortSelectDecodedTextureFormat(false, 0, 1, "vehiclelights128") == PORT_DECODED_TEX_RGB565);
    CHECK(PortSelectDecodedTextureFormat(false, 0, 1, "vehicletyres128") == PORT_DECODED_TEX_RGB565);
    CHECK(PortSelectDecodedTextureFormat(false, 0, 1, NULL) == PORT_DECODED_TEX_RGB565);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "coronastar") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "smoke") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "vehiclepoldecals128") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 2, "vehicleshatter128") == PORT_DECODED_TEX_RGBA8);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, NULL) == PORT_DECODED_TEX_RGBA8);

    // CPU-only source textures stay compact even when alpha-bearing inside HQ alpha scope.
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "platecharset") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "PLATECHARSET") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "roadsignfont") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "RoadSignFont") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "vehiclegrunge256") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(true, 0, 1, "VEHICLEGRUNGE256") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(false, 0, 1, "vehiclegrunge256") == PORT_DECODED_TEX_RGB565);

    // Negative nesting counts never trigger upgrades defensively.
    CHECK(PortSelectDecodedTextureFormat(true, -1, -1, "coronastar") == PORT_DECODED_TEX_RGBA4);
    CHECK(PortSelectDecodedTextureFormat(false, -1, -1, "vehiclelights128") == PORT_DECODED_TEX_RGB565);
}

}  // namespace

int main()
{
    CheckShadowAlphaAndEarlyOut();
    CheckTransformAndLightCacheValidity();
    CheckExtrudedBoundingSphere();
    CheckCpuOnlyTextureExclusion();
    CheckDecodedTextureFormatSelection();
    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
