#include <stdio.h>
#include <string.h>

#include "vfx_settings_3ds.h"
#include "wide_aa_3ds.h"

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

void CheckModeResolution()
{
    CHECK(PORT_TOP_2D_NORMAL == 0);
    CHECK(PORT_TOP_2D_SSAA_2X == 1);
    CHECK(PORT_TOP_2D_WIDE_800 == 2);
    CHECK(PORT_TOP_2D_COUNT == 3);

    CHECK(PortTop2DSanitizeMode(PORT_TOP_2D_NORMAL) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DSanitizeMode(PORT_TOP_2D_SSAA_2X) == PORT_TOP_2D_SSAA_2X);
    CHECK(PortTop2DSanitizeMode(PORT_TOP_2D_WIDE_800) == PORT_TOP_2D_WIDE_800);
    CHECK(PortTop2DSanitizeMode(-1) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DSanitizeMode(3) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DSanitizeMode(99) == PORT_TOP_2D_NORMAL);

    // Stereo 3D always forces 400x240 per-eye output.
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_NORMAL, true, true) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_SSAA_2X, true, true) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_WIDE_800, true, true) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_WIDE_800, true, false) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(99, true, true) == PORT_TOP_2D_NORMAL);

    // Non-stereo output allows SSAA everywhere and wide output only when supported.
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_NORMAL, false, true) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_SSAA_2X, false, true) == PORT_TOP_2D_SSAA_2X);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_WIDE_800, false, true) == PORT_TOP_2D_WIDE_800);
    CHECK(PortTop2DResolveEffectiveMode(-1, false, true) == PORT_TOP_2D_NORMAL);
    CHECK(PortTop2DResolveEffectiveMode(3, false, true) == PORT_TOP_2D_NORMAL);

    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_SSAA_2X, false, false) == PORT_TOP_2D_SSAA_2X);
    CHECK(PortTop2DResolveEffectiveMode(PORT_TOP_2D_WIDE_800, false, false) == PORT_TOP_2D_NORMAL);
}

void CheckDimensionsAndTransfer()
{
    CHECK(PortTop2DTargetWidth(PORT_TOP_2D_NORMAL) == 240);
    CHECK(PortTop2DTargetHeight(PORT_TOP_2D_NORMAL) == 400);
    CHECK(PortTop2DTargetBytes(PORT_TOP_2D_NORMAL) == 240u * 400u * 8u);
    CHECK(!PortTop2DUsesWideOutput(PORT_TOP_2D_NORMAL));
    CHECK(PortTop2DTransferScale(PORT_TOP_2D_NORMAL) == 0u);
    CHECK(PortTop2DTransferFlags(PORT_TOP_2D_NORMAL) == (1u << 12));

    CHECK(PortTop2DTargetWidth(PORT_TOP_2D_SSAA_2X) == 480);
    CHECK(PortTop2DTargetHeight(PORT_TOP_2D_SSAA_2X) == 400);
    CHECK(PortTop2DTargetBytes(PORT_TOP_2D_SSAA_2X) == 480u * 400u * 8u);
    CHECK(!PortTop2DUsesWideOutput(PORT_TOP_2D_SSAA_2X));
    CHECK(PortTop2DTransferScale(PORT_TOP_2D_SSAA_2X) == 1u);
    CHECK(PortTop2DTransferFlags(PORT_TOP_2D_SSAA_2X) == ((1u << 12) | (1u << 24)));

    CHECK(PortTop2DTargetWidth(PORT_TOP_2D_WIDE_800) == 240);
    CHECK(PortTop2DTargetHeight(PORT_TOP_2D_WIDE_800) == 800);
    CHECK(PortTop2DTargetBytes(PORT_TOP_2D_WIDE_800) == 240u * 800u * 8u);
    CHECK(PortTop2DUsesWideOutput(PORT_TOP_2D_WIDE_800));
    CHECK(PortTop2DTransferScale(PORT_TOP_2D_WIDE_800) == 0u);
    CHECK(PortTop2DTransferFlags(PORT_TOP_2D_WIDE_800) == (1u << 12));

    CHECK(PortTop2DTargetWidth(99) == 240);
    CHECK(PortTop2DTargetHeight(99) == 400);
    CHECK(strcmp(PortTop2DModeName(PORT_TOP_2D_NORMAL), "400x240") == 0);
    CHECK(strcmp(PortTop2DModeName(PORT_TOP_2D_SSAA_2X), "2xAA") == 0);
    CHECK(strcmp(PortTop2DModeName(PORT_TOP_2D_WIDE_800), "800x240") == 0);
    CHECK(strcmp(PortTop2DModeName(-1), "400x240") == 0);
}

void CheckScissorBounds()
{
    uint32_t left = 0, top = 0, right = 0, bottom = 0;

    PortTop2DScissorSqueezedBounds(PORT_TOP_2D_NORMAL, &left, &top, &right, &bottom);
    CHECK(left == 0u && top == 40u && right == 240u && bottom == 360u);

    PortTop2DScissorSqueezedBounds(PORT_TOP_2D_SSAA_2X, &left, &top, &right, &bottom);
    CHECK(left == 0u && top == 40u && right == 480u && bottom == 360u);

    PortTop2DScissorSqueezedBounds(PORT_TOP_2D_WIDE_800, &left, &top, &right, &bottom);
    CHECK(left == 0u && top == 80u && right == 240u && bottom == 720u);

    PortTop2DScissorSqueezedBounds(PORT_TOP_2D_WIDE_800, NULL, &top, NULL, &bottom);
    CHECK(top == 80u && bottom == 720u);
}

void CheckVfxSettingState()
{
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_NORMAL);
    PortVfxSetTop2DMode(PORT_TOP_2D_SSAA_2X);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_SSAA_2X);
    PortVfxSetTop2DMode(PORT_TOP_2D_WIDE_800);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_WIDE_800);
    PortVfxSetTop2DMode(-5);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_NORMAL);
    PortVfxSetTop2DMode(PORT_TOP_2D_WIDE_800);
    PortVfxSetTop2DMode(3);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_NORMAL);

    // Master shadows toggle gates real-time and stencil shadows while preserving saved sub-toggles.
    CHECK(PortVfxGetShadows());
    CHECK(strcmp(PortVfxName(PORT_VFX_SHADOWS), "shadows") == 0);
    CHECK(PortVfxGetRealTimeShadow());
    CHECK(!PortVfxGetStencilShadows());

    PortVfxSetStencilShadows(true);
    CHECK(PortVfxGetStencilShadows());
    PortVfxSetShadows(false);
    CHECK(!PortVfxGetShadows());
    CHECK(!PortVfxGetRealTimeShadow());
    CHECK(!PortVfxGetStencilShadows());
    CHECK(PortVfxGetById(PORT_VFX_REALTIME_SHADOW));
    CHECK(PortVfxGetById(PORT_VFX_STENCIL_SHADOWS));

    PortVfxSetShadows(true);
    CHECK(PortVfxGetShadows());
    CHECK(PortVfxGetRealTimeShadow());
    CHECK(PortVfxGetStencilShadows());

    PortVfxSetStencilShadows(false);
    CHECK(!PortVfxGetStencilShadows());
}

}  // namespace

int main()
{
    CheckModeResolution();
    CheckDimensionsAndTransfer();
    CheckScissorBounds();
    CheckVfxSettingState();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
