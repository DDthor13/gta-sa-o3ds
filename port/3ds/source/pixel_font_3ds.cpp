#include "pixel_font_3ds.h"
#include "pixel_font_data_3ds.h"

#include <stdlib.h>
#include <string.h>

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
#include <rwcore.h>
#include "render_hooks_3ds.h"

namespace {
RwTexture *g_pixelFontTexture = NULL;
}
#endif

const PortPixelFontTier *PortPixelFontGetTier(int tier)
{
    if (tier < 0 || tier >= PORT_PIXEL_FONT_TIER_COUNT)
        return NULL;
    return &kPixelFontTiers[tier];
}

void PortPixelFontExpandAtlas(uint8_t *outAlpha, size_t outBytes)
{
    const size_t expected = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    if (!outAlpha || outBytes < expected)
        return;
    for (size_t i = 0; i < expected; i++) {
        uint8_t bit = (uint8_t)((kPixelFontAtlasBits[i >> 3] >> (i & 7u)) & 1u);
        outAlpha[i] = bit ? 255u : 0u;
    }
}

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
void PortPixelFontInit()
{
    if (g_pixelFontTexture)
        return;
    const size_t atlasBytes = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    uint8_t *alpha = (uint8_t *)malloc(atlasBytes);
    if (!alpha)
        return;
    PortPixelFontExpandAtlas(alpha, atlasBytes);
    RwRaster *raster =
        PortRenderCreateAlphaFontRaster(PORT_PIXEL_FONT_ATLAS_WIDTH, PORT_PIXEL_FONT_ATLAS_HEIGHT, alpha, true);
    free(alpha);
    if (!raster)
        return;
    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        return;
    }
    RwTextureSetName(texture, "font1_px");
    RwTextureSetFilterMode(texture, rwFILTERNEAREST);
    RwTextureSetAddressingU(texture, rwTEXTUREADDRESSCLAMP);
    RwTextureSetAddressingV(texture, rwTEXTUREADDRESSCLAMP);
    g_pixelFontTexture = texture;
}

void PortPixelFontShutdown()
{
    if (!g_pixelFontTexture)
        return;
    RwTextureDestroy(g_pixelFontTexture);
    g_pixelFontTexture = NULL;
}

bool PortPixelFontReady()
{
    return g_pixelFontTexture != NULL;
}

void PortPixelFontSetRenderState()
{
    if (!g_pixelFontTexture)
        return;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)RwTextureGetRaster(g_pixelFontTexture));
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERNEAREST);
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSU, (void *)rwTEXTUREADDRESSCLAMP);
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESSV, (void *)rwTEXTUREADDRESSCLAMP);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
}
#endif
