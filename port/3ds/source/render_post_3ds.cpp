#include "render_internal_3ds.h"

#include <stdio.h>

#include "ctru_abi_3ds.h"
#include "diagnostics_3ds.h"
#include "render_post_3ds.h"
#include "screen_grab_3ds.h"
#include "skin_jobs_3ds.h"
#include "suspend_3ds.h"

using namespace Render3ds;

namespace {

C3D_Tex bloomTex[2];

// Lazily allocate VRAM or linear fallback storage for camera-raster GPU copies
bool EnsureCameraCopyStorage(RasterData *data, const PortCameraCopyLayout &layout)
{
    if (data->allocated && data->texture.width == (u16)layout.texWidth &&
        data->texture.height == (u16)layout.texHeight && data->texture.fmt == GPU_RGBA8)
        return true;
    if (farVerify.listPending)
        CollectFarList();
    if (data->allocated)
        ReleaseRaster(*data);
    bool inVram = C3D_TexInitVRAM(&data->texture, (u16)layout.texWidth, (u16)layout.texHeight, GPU_RGBA8);
    while (!inVram && DemoteOneVramForTargetAlloc())
        inVram = C3D_TexInitVRAM(&data->texture, (u16)layout.texWidth, (u16)layout.texHeight, GPU_RGBA8);
    if (!inVram) {
        if (layout.totalBytes > PortMemoryTexturePoolFree() ||
            !C3D_TexInit(&data->texture, (u16)layout.texWidth, (u16)layout.texHeight, GPU_RGBA8))
            return false;
        memset(data->texture.data, 0, layout.totalBytes);
        FlushForGpu(data->texture.data, layout.totalBytes);
        gpuTextureBytes += layout.totalBytes;
    }
    C3D_TexSetWrap(&data->texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&data->texture, GPU_NEAREST, GPU_NEAREST);
    SyncRasterTexCache(data);
    data->levels = 1;
    data->gpuBytes = (RwUInt32)layout.totalBytes;
    data->allocated = true;
    data->alpha = false;
    data->vram = inVram;
    data->cameraCleared = !inVram;
    NoteVramCameraCopyChange(data);
    PortMemoryTextureAlloc(layout.totalBytes, inVram ? 1 : 0);
    static bool reported;
    if (!reported) {
        char detail[96];
        snprintf(detail, sizeof(detail), "camera copy texture %dx%d RGBA8 %s", layout.texWidth, layout.texHeight,
                 inVram ? "vram" : "linear");
        PortDiagEvent("renderer", detail);
        reported = true;
    }
    return true;
}

// Lazily allocate two 64x128 RGBA8 VRAM render targets for ping-pong bloom
bool EnsureBloomTargets()
{
    if (bloomTargets[0] && bloomTargets[1])
        return true;
    for (;;) {
        if (C3D_TexInitVRAM(&bloomTex[0], BLOOM_WIDTH, BLOOM_HEIGHT, GPU_RGBA8) &&
            C3D_TexInitVRAM(&bloomTex[1], BLOOM_WIDTH, BLOOM_HEIGHT, GPU_RGBA8)) {
            bool ok = true;
            for (int i = 0; i < 2; i++) {
                C3D_TexSetFilter(&bloomTex[i], GPU_LINEAR, GPU_LINEAR);
                C3D_TexSetWrap(&bloomTex[i], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
                bloomTargets[i] = PortRenderTargetCreateFromTex(&bloomTex[i], 0);
                if (!bloomTargets[i]) {
                    ok = false;
                    break;
                }
                PortMemoryRenderTargetAlloc(BLOOM_TARGET_BYTES);
            }
            if (ok)
                break;
            for (int i = 0; i < 2; i++) {
                if (bloomTargets[i]) {
                    FreeRenderTargetNow(bloomTargets[i], bloomTex[i].data, BLOOM_TARGET_BYTES);
                    bloomTargets[i] = NULL;
                    memset(&bloomTex[i], 0, sizeof(bloomTex[i]));
                } else if (bloomTex[i].data) {
                    C3D_TexDelete(&bloomTex[i]);
                    memset(&bloomTex[i], 0, sizeof(bloomTex[i]));
                }
            }
        } else {
            for (int i = 0; i < 2; i++) {
                if (bloomTex[i].data) {
                    C3D_TexDelete(&bloomTex[i]);
                    memset(&bloomTex[i], 0, sizeof(bloomTex[i]));
                }
            }
        }
        if (!DemoteOneVramForTargetAlloc())
            return false;
    }
    static bool reported;
    if (!reported) {
        PortDiagEvent("renderer", "bloom targets 2x 64x128 RGBA8 vram (64KiB)");
        reported = true;
    }
    return true;
}

void DrawBloomQuad(float u00, float v00, float u10, float v10, float u01, float v01, float u11, float v11, float r,
                   float g, float b, float a)
{
    struct BloomVert {
        float x, y, u, v;
    };
    const BloomVert verts[6] = {
        {0.0f, 0.0f, u00, v00},
        {(float)DISPLAY_WIDTH, 0.0f, u10, v10},
        {0.0f, (float)DISPLAY_HEIGHT, u01, v01},
        {(float)DISPLAY_WIDTH, 0.0f, u10, v10},
        {(float)DISPLAY_WIDTH, (float)DISPLAY_HEIGHT, u11, v11},
        {0.0f, (float)DISPLAY_HEIGHT, u01, v01},
    };
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (int i = 0; i < 6; i++) {
        C3D_ImmSendAttrib(verts[i].x, verts[i].y, 0.5f, 0.0f);
        C3D_ImmSendAttrib(r, g, b, a);
        C3D_ImmSendAttrib(verts[i].u, verts[i].v, 0.0f, 1.0f);
    }
    C3D_ImmDrawEnd();
}

}  // namespace

namespace Render3ds {

bool cameraCopyEnabled = true;
C3D_RenderTarget *postActiveTarget;
int postActiveEye = -1;
bool postStereoWas2dRecording;
C3D_RenderTarget *bloomTargets[2];
bool bloomUsedThisFrame;

void ReleaseBloomTargets()
{
    for (int i = 0; i < 2; i++) {
        if (mainContext.native.texture == &bloomTex[i]) {
            mainContext.native.texture = &whiteTexture;
            mainContext.native.textureValid = false;
        }
        if (bloomTargets[i] || bloomTex[i].data) {
            QueueRenderTargetDelete(bloomTargets[i], bloomTex[i].data, BLOOM_TARGET_BYTES);
            bloomTargets[i] = NULL;
            memset(&bloomTex[i], 0, sizeof(bloomTex[i]));
        }
    }
    bloomUsedThisFrame = false;
}

// Copy active top target colour buffer into a camera-texture raster via GX_TextureCopy
RwBool RasterRenderFast(void *srcIn, void *rectIn, RwInt32)
{
    RwRaster *src = (RwRaster *)srcIn;
    RwRaster *dest = RwRasterGetCurrentContext();
    C3D_RenderTarget *copyTarget = ActiveTopTarget();
    if (!graphicsOpen || !frameActive || !copyTarget || !src || !dest)
        return FALSE;
    while (src->parent && src->parent != src)
        src = src->parent;
    while (dest->parent && dest->parent != dest)
        dest = dest->parent;
    if (RwRasterGetType(src) != rwRASTERTYPECAMERA || RwRasterGetType(dest) != rwRASTERTYPECAMERATEXTURE)
        return FALSE;
    const RwRect *rect = (const RwRect *)rectIn;
    if (rect && (rect->x != 0 || rect->y != 0))
        return FALSE;
    RasterData *data = GetRasterData(dest);
    if (!data)
        return FALSE;
    if (!cameraCopyEnabled) {
        data->cameraCopy = false;
        return TRUE;
    }
    int srcWidth = topTargetHeight;
    int srcHeight = topTargetWidth;
    PortCameraCopyLayout layout;
    if (!PortCameraCopyBuildScaledLayout(srcWidth, srcHeight, DISPLAY_WIDTH, DISPLAY_HEIGHT, dest->width, dest->height,
                                         &layout))
        return FALSE;
    u64 startTick = svcGetSystemTick();
    if (!EnsureCameraCopyStorage(data, layout))
        return FALSE;
    // Finish and order all queued draws before copying topTarget
    FlushColourFilter(mainContext);
    CollectFarList();
    FarBreak(FAR_BREAK_PART);
    ExitDirect(mainContext);
    UnbindPedLightEnv(mainContext);
    mainContext.direct.drawn = false;
    PortSkinJobsJoinDrawn();
    FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
    parts.flushed = transientUsed;
    PortGpuFrameFlush();
    EnsureGxQueueRoom(4);
    if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0)
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if (!data->cameraCleared) {
        GX_MemoryFill((u32 *)data->texture.data, 0, (u32 *)((u8 *)data->texture.data + layout.totalBytes),
                      GX_FILL_TRIGGER | GX_FILL_32BIT_DEPTH, NULL, 0, NULL, 0);
        data->cameraCleared = true;
    }
    u32 inDim = GX_BUFFER_DIM(layout.inLineUnits, layout.inGapUnits);
    u32 outDim = GX_BUFFER_DIM(layout.outLineUnits, layout.outGapUnits);
    u32 *outAddr = (u32 *)((u8 *)data->texture.data + layout.outByteOffset);
    GX_TextureCopy((u32 *)copyTarget->frameBuf.colorBuf, inDim, outAddr, outDim, (u32)layout.copyBytes,
                   GX_TRANSFER_RAW_COPY(1));
    data->cameraCopy = true;
    data->copyLayout = layout;
    if (stereoOutputActive && stereo2dSlices.active) {
        if (copyTarget == topTarget && topBound && !mainContext.view.offscreenTarget && stereo2dSlices.count == 0) {
            mainContext.native.textureValid = false;
        } else {
            // Rebind topTarget outside 2D slice capture so right-eye replay never retargets left eye.
            stereo2dSlices.active = false;
            BindStereoTargetPrefix(copyTarget, 0.0f, 0.0f, true);
            InvalidateStereoDrawState();
            topBound = true;
            stereo2dSlices.active = true;
        }
    } else {
        // Force texture cache clear and rebind target on next draw
        mainContext.native.textureValid = false;
        topBound = false;
    }
    u64 elapsed = svcGetSystemTick() - startTick;
    mainContext.frameStats.cameraCopies++;
    mainContext.frameStats.cameraCopyUs += (unsigned)(elapsed / (SYSCLOCK_ARM11 / 1000000));
    return TRUE;
}

}  // namespace Render3ds

namespace {

// Return the CPU-readable top framebuffer, or NULL for an unexpected size or format.
u8 *PresentedTopFrame(u16 *fbW, u16 *fbH)
{
    // Drain queued GX transfers before reading the framebuffer directly.
    DrainGxQueueNow();
    u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, fbW, fbH);
    if (!fb || *fbW != DISPLAY_HEIGHT || (*fbH != DISPLAY_WIDTH && *fbH != DISPLAY_WIDTH * 2) ||
        gfxGetScreenFormat(GFX_TOP) != GSP_BGR8_OES)
        return NULL;
    GSPGPU_InvalidateDataCache(fb, (size_t)*fbW * *fbH * 3);
    return fb;
}

}  // namespace

void PortRenderSetCameraCopy(bool enabled)
{
    cameraCopyEnabled = enabled;
}

// Capture top screen into 400x240 RGBX8, using display transfer when frame is active
bool PortRenderGrabTopScreen(RwUInt8 *rgbxOut, int width, int height)
{
    if (!rgbxOut || !graphicsOpen || !gspHasGpuRight() || PortSuspendExiting() ||
        width != DISPLAY_WIDTH || height != DISPLAY_HEIGHT)
        return false;
    if (frameActive && topTarget) {
        int outW = DISPLAY_HEIGHT;
        int outH = PortTop2DUsesWideOutput(activeTop2DMode) ? DISPLAY_WIDTH * 2 : DISPLAY_WIDTH;
        const size_t transferBytes = (size_t)outW * (size_t)outH * 3;
        u8 *linear = (u8 *)linearAlloc(transferBytes);
        if (linear) {
            GSPGPU_FlushDataCache(linear, transferBytes);
            FlushColourFilter(mainContext);
            CollectFarList();
            FarBreak(FAR_BREAK_PART);
            ExitDirect(mainContext);
            UnbindPedLightEnv(mainContext);
            mainContext.direct.drawn = false;
            PortSkinJobsJoinDrawn();
            FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
            parts.flushed = transientUsed;
            PortGpuFrameFlush();
            EnsureGxQueueRoom(3);
            if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0)
                C3D_FrameSplit(GX_CMDLIST_FLUSH);
            u32 inDim = GX_BUFFER_DIM(topTargetWidth, topTargetHeight);
            // Match C3D_FrameBufTransfer: GX_DisplayTransfer takes source dimensions in both inDim and outDim.
            GX_DisplayTransfer((u32 *)topTarget->frameBuf.colorBuf, inDim, (u32 *)linear, inDim,
                               PortTop2DTransferFlags(activeTop2DMode));
            DrainGxQueueNow();
            GSPGPU_InvalidateDataCache(linear, transferBytes);
            PortScreenGrabUnrotateBgr8ToRgbx(linear, outW, outH, rgbxOut, width, height);
            linearFree(linear);
            if (stereoOutputActive && stereo2dSlices.active) {
                stereo2dSlices.active = false;
                BindStereoTargetPrefix(topTarget, 0.0f, 0.0f, true);
                InvalidateStereoDrawState();
                topBound = true;
                stereo2dSlices.active = true;
            } else {
                mainContext.native.textureValid = false;
                topBound = false;
            }
            return true;
        }
        PortDiagEvent("screen grab", "linearAlloc failed; using framebuffer fallback");
    }
    u16 fbW = 0, fbH = 0;
    u8 *fb = PresentedTopFrame(&fbW, &fbH);
    if (!fb)
        return false;
    PortScreenGrabUnrotateBgr8ToRgbx(fb, fbW, fbH, rgbxOut, width, height);
    return true;
}

#ifdef GTASA_3DS_TEST_HARNESS
bool PortRenderCopyTopFrame(void *out, size_t outBytes, int *fbWidth, int *fbHeight)
{
    if (!out || !graphicsOpen || frameActive || !gspHasGpuRight() || PortSuspendExiting())
        return false;
    u16 fbW = 0, fbH = 0;
    u8 *fb = PresentedTopFrame(&fbW, &fbH);
    const size_t bytes = (size_t)fbW * fbH * 3;
    if (!fb || bytes > outBytes)
        return false;
    memcpy(out, fb, bytes);
    *fbWidth = fbW;
    *fbHeight = fbH;
    return true;
}
#endif

bool PortRenderPostBeginEye(int eye)
{
    if (!frameActive || !stereoOutputActive || !topTargetRight || (eye != 0 && eye != 1))
        return false;
    if (eye == 0)
        postStereoWas2dRecording = stereo2dSlices.active;
    stereo2dSlices.active = false;
    FlushColourFilter(mainContext);
    CollectFarList();
    ExitDirect(mainContext);
    UnbindPedLightEnv(mainContext);
    if (mainContext.direct.drawn || farVerify.recording || mainContext.writer.open ||
        PortGpuWords(mainContext.writer) > 0 || transientUsed != parts.flushed ||
        (__C3D_Context.flags & BIT(1)) != 0)
        FlushAndSplitFrame(4);
    C3D_RenderTarget *target = eye == 0 ? topTarget : topTargetRight;
    float sx = eye == 0 ? stereoLeftX : stereoRightX;
    float sy = eye == 0 ? stereoLeftY : stereoRightY;
    postActiveEye = eye;
    postActiveTarget = target;
    BindStereoTargetPrefix(target, sx, sy, true);
    InvalidateStereoDrawState();
    topBound = true;
    return true;
}

void PortRenderPostEnd()
{
    if (postActiveEye < 0)
        return;
    FlushColourFilter(mainContext);
    CollectFarList();
    ExitDirect(mainContext);
    UnbindPedLightEnv(mainContext);
    if (mainContext.direct.drawn || farVerify.recording || mainContext.writer.open ||
        PortGpuWords(mainContext.writer) > 0 || transientUsed != parts.flushed ||
        (__C3D_Context.flags & BIT(1)) != 0)
        FlushAndSplitFrame(4);
    postActiveEye = -1;
    postActiveTarget = topTarget;
    if (frameActive && stereoOutputActive && topTarget) {
        BindStereoTargetPrefix(topTarget, 0.0f, 0.0f, true);
        InvalidateStereoDrawState();
        topBound = true;
    }
    stereo2dSlices.active =
        frameActive && stereoOutputActive && stereoPhase == STEREO_PHASE_2D && postStereoWas2dRecording;
    postStereoWas2dRecording = false;
}

// Run 4-pass hardware bright-pass, separable blur, and additive bloom composite onto top targets
bool PortRenderBloomPass(RwRaster *frontBuffer, int intensityLimit, int intensity)
{
    C3D_RenderTarget *dstTarget = ActiveTopTarget();
    if (!graphicsOpen || !frameActive || !dstTarget || !frontBuffer || intensity <= 0)
        return false;
    while (frontBuffer->parent && frontBuffer->parent != frontBuffer)
        frontBuffer = frontBuffer->parent;
    RasterData *srcData = GetRasterData(frontBuffer);
    if (!srcData || !srcData->allocated || !srcData->cameraCopy)
        return false;
    if (!EnsureBloomTargets())
        return false;
    if (!ReserveCommands(mainContext, 64))
        return false;
    bloomUsedThisFrame = true;

    bool dualComposite = postActiveEye < 0 && stereoOutputActive && topTargetRight != NULL;
    // Skip entry split when no GPU commands were queued since the last split
    bool hasPending = mainContext.direct.active || mainContext.direct.drawn || farVerify.recording ||
                      farVerify.listPending || mainContext.writer.open || PortGpuWords(mainContext.writer) > 0 ||
                      mainContext.colourFilter.pending || mainContext.pedLightBound ||
                      transientUsed != parts.flushed || (__C3D_Context.flags & BIT(1)) != 0;
    if (hasPending)
        FlushAndSplitFrame(7);
    else
        EnsureGxQueueRoom(6);
    bool was2dRecording = stereo2dSlices.active;
    stereo2dSlices.active = false;

    // Full-screen tilted ortho matching top targets and bloomTargets with stereo depth disabled
    C3D_BindProgram(&im2dProgram);
    SetIm2DAttributes();
    mainContext.native.vertexLayout = VERTEX_LAYOUT_IM2D;
    C3D_Mtx bloomProj;
    Mtx_OrthoTilt(&bloomProj, 0.0f, (float)DISPLAY_WIDTH, (float)DISPLAY_HEIGHT, 0.0f, 0.0f, 1.0f, true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &bloomProj);
    if (im2dDepthParamsUniform >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, im2dDepthParamsUniform, 0.0f, 0.0f, 2.0f, 0.0f);

    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_StencilTest(false, GPU_ALWAYS, 0, 0, 0);
    C3D_CullFace(GPU_CULL_NONE);

    // Threshold and gain for warm daylight/night bloom without washout
    int minThresh = intensity >= 200 ? 45 : 135;
    int maxThresh = intensity >= 200 ? 205 : 175;
    int thresh = intensityLimit < minThresh ? minThresh : (intensityLimit > maxThresh ? maxThresh : intensityLimit);
    int headroom = 255 - thresh;
    if (headroom < 64)
        headroom = 64;
    float gain = 255.0f / (float)headroom;
    if (gain > 4.0f)
        gain = 4.0f;
    u32 gainByte = (u32)(gain * (255.0f / 4.0f) + 0.5f);
    if (gainByte > 255u)
        gainByte = 255u;
    u32 threshColor = 0xff000000u | ((u32)thresh << 16) | ((u32)thresh << 8) | (u32)thresh;
    u32 gainColor = 0xff000000u | (gainByte << 16) | (gainByte << 8) | gainByte;

    // Pass 1: bright-pass downscale frontBuffer -> bloomTargets[0] (64x128)
    C3D_FrameDrawOn(bloomTargets[0]);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    C3D_TexSetFilter(&srcData->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&srcData->texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexBind(0, &srcData->texture);

    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_SUBTRACT);
    C3D_TexEnvSrc(env, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(env, threshColor);

    env = C3D_GetTexEnv(1);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_4);
    C3D_TexEnvColor(env, gainColor);
    for (int u = 2; u < 6; u++)
        C3D_TexEnvInit(C3D_GetTexEnv(u));

    const float rwW = (float)srcData->copyLayout.rwWidth;
    const float rwH = (float)srcData->copyLayout.rwHeight;
    const float uMin = 0.5f / rwW;
    const float uMax = ((float)srcData->copyLayout.logicalWidth - 0.5f) / rwW;
    const float vMin = 0.5f / rwH;
    const float vMax = ((float)srcData->copyLayout.logicalHeight - 0.5f) / rwH;
    float u00, v00, u10, v10, u01, v01, u11, v11;
    PortCameraCopyRemapUV(srcData->copyLayout, uMin, vMin, &u00, &v00);
    PortCameraCopyRemapUV(srcData->copyLayout, uMax, vMin, &u10, &v10);
    PortCameraCopyRemapUV(srcData->copyLayout, uMin, vMax, &u01, &v01);
    PortCameraCopyRemapUV(srcData->copyLayout, uMax, vMax, &u11, &v11);
    DrawBloomQuad(u00, v00, u10, v10, u01, v01, u11, v11, 1.0f, 1.0f, 1.0f, 1.0f);

    EnsureGxQueueRoom(6);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    // Simple TEX0 * PRIMARY_COLOR combiner for blur and composite
    env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    for (int u = 1; u < 6; u++)
        C3D_TexEnvInit(C3D_GetTexEnv(u));

    // Pass 2: 3-tap bilinear horizontal blur along V axis (64x128)
    C3D_FrameDrawOn(bloomTargets[1]);
    C3D_TexBind(0, &bloomTex[0]);
    for (int tap = 0; tap < PORT_BLOOM_BLUR_TAPS; tap++) {
        if (tap == 0)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        else if (tap == 1)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ONE);
        float dv = PortBloomBlurOffset(tap) / (float)BLOOM_HEIGHT;
        float w = PortBloomBlurWeight(tap);
        DrawBloomQuad(1.0f, 1.0f + dv, 1.0f, dv, 0.0f, 1.0f + dv, 0.0f, dv, w, w, w, 1.0f);
    }

    EnsureGxQueueRoom(5);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    // Pass 3: 3-tap bilinear vertical blur along U axis (64x128)
    C3D_FrameDrawOn(bloomTargets[0]);
    C3D_TexBind(0, &bloomTex[1]);
    for (int tap = 0; tap < PORT_BLOOM_BLUR_TAPS; tap++) {
        if (tap == 0)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        else if (tap == 1)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ONE);
        float du = PortBloomBlurOffset(tap) / (float)BLOOM_WIDTH;
        float w = PortBloomBlurWeight(tap);
        DrawBloomQuad(1.0f + du, 1.0f, 1.0f + du, 0.0f, du, 1.0f, du, 0.0f, w, w, w, 1.0f);
    }

    EnsureGxQueueRoom(dualComposite ? 6 : 4);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    // Pass 4: additive composite onto active target (or both eyes outside sequential post mode)
    float scale = (float)intensity * (4.0f / 255.0f);
    if (scale > 0.85f)
        scale = 0.85f;
    C3D_TexBind(0, &bloomTex[0]);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ZERO, GPU_ONE);
    if (dualComposite) {
        C3D_FrameDrawOn(topTargetRight);
        ApplyViewSide();
        DrawBloomQuad(1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, scale, scale, scale, 1.0f);
        EnsureGxQueueRoom(5);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
    }
    C3D_FrameDrawOn(dstTarget);
    ApplyViewSide();
    DrawBloomQuad(1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, scale, scale, scale, 1.0f);

    // Leave topTarget bound and force clean state reload for HUD/post-fx
    C3D_TexBind(0, &whiteTexture);
    mainContext.native.texture = &whiteTexture;
    InvalidateNativeState(mainContext);
    im2dProjectionOffscreen = false;
    im2dProjectionLeft = -1.0f;
    im2dProjectionRight = -1.0f;
    mainContext.projectionProgram = PROGRAM_NONE;
    mainContext.activeProgram = PROGRAM_NONE;
    RecordHardwareScissorReset(mainContext);
    topBound = true;
    if (stereoOutputActive && was2dRecording) {
        EnsureGxQueueRoom(4);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        InvalidateStereoDrawState();
    }
    stereo2dSlices.active = was2dRecording;
    return true;
}

void PortRenderMarkOffscreenTarget(RwRaster *raster, bool withDepth)
{
    if (!raster)
        return;
    while (raster->parent && raster->parent != raster)
        raster = raster->parent;
    RasterData *data = GetRasterData(raster);
    if (!data)
        return;
    data->offscreenEligible = true;
    data->offscreenDepth = withDepth;
}

// Free lazy offscreen render-target VRAM while preserving camera-raster eligibility for later reuse
void PortRenderReleaseOffscreenTarget(RwRaster *raster)
{
    if (!raster)
        return;
    while (raster->parent && raster->parent != raster)
        raster = raster->parent;
    RasterData *data = GetRasterData(raster);
    if (!data || !data->offscreenTarget)
        return;
    if (farVerify.listPending)
        CollectFarList();
    ForgetBoundRaster(mainContext, raster, data);
    QueueRenderTargetDelete(data->offscreenTarget, data->allocated ? data->texture.data : NULL, data->offscreenBytes);
    data->offscreenTarget = NULL;
    data->offscreenBytes = 0;
    data->allocated = false;
    data->vram = false;
    data->cameraCopy = false;
    data->cameraCleared = false;
    data->gpuBytes = 0;
    data->physAddress = 0;
    data->baseParam = 0;
    memset(&data->texture, 0, sizeof(data->texture));
}
