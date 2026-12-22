#include "render_internal_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#include "platform/platform.h"
#include "bottom_ui_3ds.h"
#include "command_parts_3ds.h"
#include "ctru_abi_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "frame_limit_3ds.h"
#include "fx_fill_3ds.h"
#include "gamma_3ds.h"
#include "gpu_release_3ds.h"
#include "gyro_3ds.h"
#include "radar_tiles_3ds.h"
#include "render_stage_3ds.h"
#include "skin_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_palette_3ds.h"
#include "startup_3ds.h"
#include "stream_counters_3ds.h"
#include "suspend_3ds.h"
#include "texcache_reader_3ds.h"
#include "vehicle_lod_3ds.h"
#include "vfx_settings_3ds.h"
#include "skeleton/skeleton.h"

void PortGrassReachSetStereo(bool active);
void PortVfxSetStereoActive(bool active);

extern "C" {
#include "shaders_shbin.h"
#include "skin_shaders_shbin.h"
RwDevice *_rwDeviceGetHandle(void);
Result __real_GX_ProcessCommandList(u32 *buffer, u32 size, u8 flags);
bool PortC3dGrowGxQueue(unsigned int newMaxEntries);
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
}

using namespace Render3ds;

namespace {

const RwUInt32 TOP_TARGET_BYTES = 240 * 400 * 8;
// Right-eye target allocates RGBA8 colour only because it shares left-eye depth
const RwUInt32 TOP_TARGET_RIGHT_BYTES = 240 * 400 * 4;
// Bottom LCD RGB565 render target without depth buffer (150 KiB VRAM)
const RwUInt32 BOTTOM_TARGET_BYTES = 240 * 320 * 2;
const unsigned GX_REPORT_INTERVAL = 512;
// Shader binary entries, in assembly order
const int DVLE_IM2D = 0;
const int DVLE_WORLD = 1;
// Grass shader keeps world outputs and adds vertex wind bend
const int DVLE_GRASS = 2;
// Earlier world shader using separate per-draw matrices without wheel sets
const int DVLE_WORLD_APART = 3;
// Minimal world shader variant used when isolating GPU vertex cost
const int DVLE_WORLD_SHORT = 4;
// Vertex shader entry driving PICA200 per-fragment ped lighting
const int DVLE_PED = 5;
// Dedicated skin_shaders.shbin shader entries
const int DVLE_SKIN_WORLD = 0;
const int DVLE_SKIN_PED = 1;
const size_t MAX_LOCKED_TEXTURE_BYTES = GTASA_3DS_LOCKED_TEXTURE_BUDGET;
// Blank waits for a latched present, at most
const int MAX_PRESENT_WAITS = 3;
const RwUInt32 DISPLAY_TRANSFER_FLAGS =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
const RwUInt32 DISPLAY_TRANSFER_FLAGS_BOTTOM =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
// The frame-begin clear colour, RGBA
const u32 BEGIN_CLEAR_COLOUR = 0x000000ff;

// Frame end skips the blanket flush by default unless flush-blanket is set.
bool explicitFlush = true;

void FlushLinearHeap()
{
    GSPGPU_FlushDataCache((const void *)__ctru_linear_heap, __ctru_linear_heap_size);
}

// Selected gameplay frame cap in FPS and active 60 Hz title-fade override.
int gameplayFrameLimit = 30;
bool titleFramePacing = false;
// Active vertical-blank interval driven by gameplay frame limit or title fades.
u32 frameVBlanks = 2;

int suppressedTop2DMode = -1;
RwUInt32 topTargetBytes = TOP_TARGET_BYTES;
bool wideOutputSupported = true;
bool wideSuspended;

C3D_RenderTarget *bottomTarget;
bool bottomDesired;
bool bottomDiagDesired;
bool bottomOutputActive;
bool bottomDiagActive;
bool bottomWasBoundThisFrame;
RenderState savedBottomRenderState;
int savedBottomScreenWidth;
int savedBottomScreenHeight;
bool savedBottomStereo3dActive;
bool savedBottomStereo2dActive;

PortStereoState stereoState;
bool stereoHostEnabled;
bool frameStereoActive;
#ifdef GTASA_3DS_TEST_HARNESS
bool stereoOverrideActive;
bool stereoOverrideEnabled;
float stereoOverrideSlider;
#endif
float stereoConvergenceZ = PORT_STEREO_CONVERGENCE_Z;
unsigned long stereoOverflowCount;
unsigned stereoFrameOverflows;
RwUInt32 frameClearColor;
unsigned long long stereoReplayTicks;
unsigned stereoLastReplayUs;
unsigned stereoLastSliceCount;

bool topNeedsBeginClear;
struct PendingRenderTargetDelete {
    C3D_RenderTarget *target;
    void *colorVram;
    size_t rtBytes;
};
const int MAX_PENDING_RT_DELETES = 32;
PendingRenderTargetDelete pendingRtDeletes[MAX_PENDING_RT_DELETES];
int pendingRtDeleteCount;

// Rolling frame-rate state sampled across 250 ms elapsed windows
u64 fpsWindowStart;
unsigned fpsWindowFrames;
float currentFps;
u32 nextFrameVBlank;
bool framePaced;
// Top-screen vertical-blank period in ARM11 ticks and last blank anchor:
// - waking from a blank wait anchors future scheduled deadline ticks
const u64 BLANK_TICKS = 4481136;
u64 paceEnteredTick;
u64 blankAnchorTick;
u32 blankAnchorCount;
bool blankAnchored;
Port3dsStereoPacingState stereoPacingState = {0, 0, 2u};
u64 paceExitTick;
u32 paceExitVBlank;
u64 prevPaceExitTick;
float prevFrameActiveCpuMs;
float prevFrameGpuStartMs;
float prevFrameEndMs;
bool hasPrevFrameEndMs;
float lastCompletedFrameMs;
bool hasCompletedFrameTiming;
float commandPeak;

void SyncStereoSubsystems(bool active)
{
    PortVehicleLodSetStereo(active);
    PortGrassReachSetStereo(active);
    PortVfxSetStereoActive(active);
    PortFxFillSetStereoActive(active);
}

void InvalidateStereo2DState()
{
    InvalidateNativeState(mainContext);
    mainContext.direct.stageValid = 0;
    mainContext.direct.bufferValid = false;
    mainContext.direct.componentsValid = false;
    mainContext.direct.boolsPending = true;
    mainContext.direct.cachePending = true;
    mainContext.direct.farDirty = true;
    mainContext.direct.units = 0xff;
    mainContext.objectValid = false;
    mainContext.passUniforms = true;
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
    C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] = true;
}

void DrainPendingRenderTargetDeletes()
{
    if (frameActive)
        return;
    for (int i = 0; i < pendingRtDeleteCount; i++)
        FreeRenderTargetNow(pendingRtDeletes[i].target, pendingRtDeletes[i].colorVram, pendingRtDeletes[i].rtBytes);
    pendingRtDeleteCount = 0;
}

bool DetectWideOutputSupport()
{
    bool supported = true;
    if (R_SUCCEEDED(cfguInit())) {
        u8 model = 0;
        if (R_SUCCEEDED(CFGU_GetSystemModel(&model)) && model == CFG_MODEL_2DS)
            supported = false;
        cfguExit();
    }
    return supported;
}

void ReleaseTopTargets()
{
    if (topTarget)
        C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_LEFT, 0);
    if (stereoOutputActive) {
        C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_RIGHT, 0);
        gfxSet3D(false);
        stereoOutputActive = false;
        SyncStereoSubsystems(false);
    }
    // Delete shared-depth right-eye render target before freeing primary topTarget
    if (topTargetRight) {
        C3D_RenderTargetDelete(topTargetRight);
        PortMemoryRenderTargetFree(TOP_TARGET_RIGHT_BYTES);
        topTargetRight = NULL;
    }
    if (topTarget) {
        C3D_RenderTargetDelete(topTarget);
        PortMemoryRenderTargetFree(topTargetBytes);
        topTarget = NULL;
        topTargetBytes = 0;
    }
}

bool AllocateTopTargetsForMode(int targetMode)
{
    int mode = PortTop2DSanitizeMode(targetMode);
    bool wantWide = PortTop2DUsesWideOutput(mode);
    gfxSet3D(false);
    gfxSetWide(wantWide);
    if (wantWide && !gfxIsWide()) {
        wideOutputSupported = false;
        mode = PORT_TOP_2D_NORMAL;
        wantWide = false;
        gfxSetWide(false);
        PortDiagEvent("top2d", "wide unsupported, fallback 400x240");
    }

    int nextW = PortTop2DTargetWidth(mode);
    int nextH = PortTop2DTargetHeight(mode);
    C3D_RenderTarget *nextTarget = C3D_RenderTargetCreate(nextW, nextH, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    while (!nextTarget && DemoteOneVramForTargetAlloc())
        nextTarget = C3D_RenderTargetCreate(nextW, nextH, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!nextTarget && mode != PORT_TOP_2D_NORMAL) {
        PortDiagFailure("top2d target", NULL, (int)PortTop2DTargetBytes(mode));
        suppressedTop2DMode = PortVfxGetTop2DMode();
        if (wantWide)
            gfxSetWide(false);
        mode = PORT_TOP_2D_NORMAL;
        nextW = PortTop2DTargetWidth(mode);
        nextH = PortTop2DTargetHeight(mode);
        nextTarget = C3D_RenderTargetCreate(nextW, nextH, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
        while (!nextTarget && DemoteOneVramForTargetAlloc())
            nextTarget = C3D_RenderTargetCreate(nextW, nextH, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    }
    if (!nextTarget)
        return false;

    topTarget = nextTarget;
    activeTop2DMode = mode;
    topTargetWidth = nextW;
    topTargetHeight = nextH;
    topTargetBytes = PortTop2DTargetBytes(mode);
    PortMemoryRenderTargetAlloc(topTargetBytes);

    if (mode == PORT_TOP_2D_NORMAL) {
        // Pre-allocate right-eye colour buffer sharing depth and stencil with topTarget
        topTargetRight = PortRenderTargetCreateSharedDepth(topTarget);
        while (!topTargetRight && DemoteOneVramForTargetAlloc())
            topTargetRight = PortRenderTargetCreateSharedDepth(topTarget);
        if (topTargetRight)
            PortMemoryRenderTargetAlloc(TOP_TARGET_RIGHT_BYTES);
    }
    C3D_RenderTargetSetOutput(topTarget, GFX_TOP, GFX_LEFT, PortTop2DTransferFlags(mode));
    return true;
}

void UpdateStereoDesiredState()
{
#ifdef GTASA_3DS_TEST_HARNESS
    bool effectiveEnabled = stereoOverrideActive ? stereoOverrideEnabled : stereoHostEnabled;
    float rawSlider = stereoOverrideActive ? stereoOverrideSlider : osGet3DSliderState();
#else
    bool effectiveEnabled = stereoHostEnabled;
    float rawSlider = osGet3DSliderState();
#endif
    if (stereoState.enabled != effectiveEnabled)
        PortStereoSetEnabled(stereoState, effectiveEnabled);
    bool wasStereoActive = stereoState.active;
    PortStereoUpdate(stereoState, rawSlider);
    if (stereoState.active != wasStereoActive) {
        char stereoDetail[96];
        snprintf(stereoDetail, sizeof(stereoDetail), "state: enabled=%d slider=%.3f active=%d",
                 stereoState.enabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
        PortDiagEvent("stereo", stereoDetail);
    }
}

bool InitializeGraphics()
{
    if (graphicsOpen)
        return true;
    // Clear pending promotion candidates and resident VRAM links on renderer init.
    vramPendingRing.Clear();
    vramPromoteBackoff.Clear();
    vramCameraCopyBytes.Forget();
    vramListHead = NULL;
    vramListTail = NULL;
    vramGameTexBytes = 0;
    vramGameTexCount = 0;
    vramPromotedCount = 0;
    vramDemotedCount = 0;
    vramEvictedCount = 0;
    // Skip gfxInitDefault if diagnostics already initialized screens, preserving lower-screen format
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();
    gfxSet3D(false);
    // Register gamma APT hook before C3D_Init so GX stops first on suspend.
    PortGammaRegisterHook();
    if (!C3D_Init(GX_COMMAND_BUFFER_BYTES)) {
        PortGammaStop();
        gfxExit();
        return false;
    }
    PortC3dGrowGxQueue(128);
    if (!CreateWhiteTexture()) {
        PortGammaStop();
        C3D_Fini();
        gfxExit();
        return false;
    }
    wideOutputSupported = DetectWideOutputSupport();
    wideSuspended = false;
    suppressedTop2DMode = -1;
#ifdef GTASA_3DS_TEST_HARNESS
    stereoOverrideActive = false;
    stereoOverrideEnabled = false;
    stereoOverrideSlider = 0.0f;
#endif
    UpdateStereoDesiredState();
    int initialTop2D = PortTop2DResolveEffectiveMode(PortVfxGetTop2DMode(), stereoState.active, wideOutputSupported);
    if (!AllocateTopTargetsForMode(initialTop2D)) {
        gfxSetWide(false);
        PortGammaStop();
        DeleteWhiteTexture();
        C3D_Fini();
        gfxExit();
        return false;
    }
    bottomTarget = C3D_RenderTargetCreate(240, 320, GPU_RB_RGB565, -1);
    if (bottomTarget)
        PortMemoryRenderTargetAlloc(BOTTOM_TARGET_BYTES);
    else
        PortDiagFailure("renderer init", "bottom render target", 0);
    bottomOutputActive = false;
    bottomPassActive = false;
    bottomWasBoundThisFrame = false;
    bottomScissorActive = false;
#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
    bottomDiagDesired = true;
    bottomDiagActive = true;
#else
    bottomDiagDesired = false;
    bottomDiagActive = false;
#endif

    im2dDvlb = DVLB_ParseFile((u32 *)shaders_shbin, shaders_shbin_size);
    transientBuffer = (RwUInt8 *)linearAlloc(transientBytes);
    const char *failed = NULL;
    bool worldApart = worldApartRequested && im2dDvlb && im2dDvlb->numDVLE > DVLE_WORLD_APART;
    int worldEntry = worldApart ? DVLE_WORLD_APART : DVLE_WORLD;
    if (!im2dDvlb || im2dDvlb->numDVLE <= DVLE_WORLD)
        failed = "shader binary";
    else if (shaderProgramInit(&im2dProgram) != 0 ||
             shaderProgramSetVsh(&im2dProgram, PortShaderEntry(im2dDvlb, DVLE_IM2D)) != 0)
        failed = "im2d shader";
    else if (shaderProgramInit(&worldProgram) != 0 ||
             shaderProgramSetVsh(&worldProgram, PortShaderEntry(im2dDvlb, worldEntry)) != 0)
        failed = "world shader";
    else if (!transientBuffer)
        failed = "transient buffer";
    else if (!CreateFogRamp())
        failed = "fog ramp";
    if (failed) {
        PortDiagFailure("renderer init", failed, 0);
        if (transientBuffer)
            linearFree(transientBuffer);
        transientBuffer = NULL;
        if (bottomTarget) {
            C3D_RenderTargetDelete(bottomTarget);
            bottomTarget = NULL;
            PortMemoryRenderTargetFree(BOTTOM_TARGET_BYTES);
        }
        ReleaseTopTargets();
        gfxSetWide(false);
        PortGammaStop();
        DeleteWhiteTexture();
        C3D_Fini();
        gfxExit();
        return false;
    }
    // Grass shader is optional; grass falls back to world shader if missing
    grassProgramReady = im2dDvlb->numDVLE > DVLE_GRASS && shaderProgramInit(&grassProgram) == 0 &&
                        shaderProgramSetVsh(&grassProgram, PortShaderEntry(im2dDvlb, DVLE_GRASS)) == 0;
    if (grassProgramReady)
        grassBendUniform = shaderInstanceGetUniformLocation(grassProgram.vertexShader, "bend");
    grassProgramReady = grassProgramReady && grassBendUniform >= 0;
    if (!grassProgramReady)
        PortDiagFailure("renderer init", "grass shader", 0);
#ifdef GTASA_3DS_TEST_HARNESS
    worldVariantReady[WORLD_START] = true;
    worldVariantReady[WORLD_APART] =
        im2dDvlb->numDVLE > DVLE_WORLD_APART && shaderProgramInit(&worldApartProgram) == 0 &&
        shaderProgramSetVsh(&worldApartProgram, PortShaderEntry(im2dDvlb, DVLE_WORLD_APART)) == 0;
    worldVariantReady[WORLD_SHORT] =
        im2dDvlb->numDVLE > DVLE_WORLD_SHORT && shaderProgramInit(&worldShortProgram) == 0 &&
        shaderProgramSetVsh(&worldShortProgram, PortShaderEntry(im2dDvlb, DVLE_WORLD_SHORT)) == 0;
#endif
    pedProgramReady = im2dDvlb->numDVLE > DVLE_PED && shaderProgramInit(&pedProgram) == 0 &&
                      shaderProgramSetVsh(&pedProgram, PortShaderEntry(im2dDvlb, DVLE_PED)) == 0;
    if (!pedProgramReady)
        PortDiagFailure("renderer init", "ped shader", 0);
    InitPedLightEnv();
    C3D_BindProgram(&im2dProgram);
    mainContext.activeProgram = PROGRAM_IM2D;
    mainContext.projectionProgram = PROGRAM_IM2D;
    FindWorldUniforms();
    im2dDepthParamsUniform = shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "im2dDepthParams");
    if (shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "stereoParams") != worldUniforms.stereoParams ||
        shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "stereoInfinity") != worldUniforms.stereoInfinity ||
        im2dDepthParamsUniform < 0)
        PortDiagFailure("renderer init", "im2d shader uniform mismatch", 0);
#ifdef GTASA_3DS_TEST_HARNESS
    if (worldVariantReady[WORLD_APART]) {
        shaderInstance_s *avsh = worldApartProgram.vertexShader;
        bool match = shaderInstanceGetUniformLocation(avsh, "projection") == worldUniforms.projection &&
                     shaderInstanceGetUniformLocation(avsh, "modelview") == worldUniforms.modelview &&
                     shaderInstanceGetUniformLocation(avsh, "materialColor") == worldUniforms.materialColor &&
                     shaderInstanceGetUniformLocation(avsh, "uvTransform") == worldUniforms.uvTransform &&
                     shaderInstanceGetUniformLocation(avsh, "stereoParams") == worldUniforms.stereoParams &&
                     shaderInstanceGetUniformLocation(avsh, "stereoInfinity") == worldUniforms.stereoInfinity;
        if (!match) {
            worldVariantReady[WORLD_APART] = false;
            PortDiagFailure("renderer init", "world apart uniform mismatch", 0);
        }
    }
    if (worldVariantReady[WORLD_SHORT]) {
        shaderInstance_s *svsh = worldShortProgram.vertexShader;
        bool match = shaderInstanceGetUniformLocation(svsh, "projection") == worldUniforms.projection &&
                     shaderInstanceGetUniformLocation(svsh, "modelview") == worldUniforms.modelview &&
                     shaderInstanceGetUniformLocation(svsh, "materialColor") == worldUniforms.materialColor &&
                     shaderInstanceGetUniformLocation(svsh, "uvTransform") == worldUniforms.uvTransform &&
                     shaderInstanceGetUniformLocation(svsh, "stereoParams") == worldUniforms.stereoParams &&
                     shaderInstanceGetUniformLocation(svsh, "stereoInfinity") == worldUniforms.stereoInfinity;
        if (!match) {
            worldVariantReady[WORLD_SHORT] = false;
            PortDiagFailure("renderer init", "world short uniform mismatch", 0);
        }
    }
#endif
    if (pedProgramReady) {
        bool match =
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "projection") == worldUniforms.projection &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "modelview") == worldUniforms.modelview &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "cameraNormalMatrix") ==
                worldUniforms.cameraNormalMatrix &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "materialColor") == worldUniforms.materialColor &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "shading") == worldUniforms.shading &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "uvTransform") == worldUniforms.uvTransform &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "stereoParams") == worldUniforms.stereoParams &&
            shaderInstanceGetUniformLocation(pedProgram.vertexShader, "fog") == worldUniforms.fog;
        if (!match) {
            pedProgramReady = false;
            PortDiagFailure("renderer init", "ped shader uniform mismatch", 0);
        }
    }
    // Mark world uniforms dirty so citro3d uploads defaults on first bind
    MarkWorldUniforms();
    BindTexture(mainContext, 1, &fogRamp);
    mainContext.view.eyes = 1;
    mainContext.view.target[0] = topTarget;
    mainContext.view.target[1] = topTargetRight ? topTargetRight : topTarget;
    mainContext.native.texture = NULL;
    InvalidateNativeState(mainContext);
    projectionUniform = shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "projection");
    // Load optional GPU skinning shaders; falls back to CPU skinning when unavailable
    skinDvlb = DVLB_ParseFile((u32 *)skin_shaders_shbin, skin_shaders_shbin_size);
    skinWorldProgramReady = skinDvlb && skinDvlb->numDVLE > DVLE_SKIN_WORLD &&
                            shaderProgramInit(&skinWorldProgram) == 0 &&
                            shaderProgramSetVsh(&skinWorldProgram, PortShaderEntry(skinDvlb, DVLE_SKIN_WORLD)) == 0;
    skinPedProgramReady = skinDvlb && skinDvlb->numDVLE > DVLE_SKIN_PED &&
                          shaderProgramInit(&skinPedProgram) == 0 &&
                          shaderProgramSetVsh(&skinPedProgram, PortShaderEntry(skinDvlb, DVLE_SKIN_PED)) == 0;
    if (skinWorldProgramReady) {
        shaderInstance_s *vsh = skinWorldProgram.vertexShader;
        skinUniforms.projection = shaderInstanceGetUniformLocation(vsh, "projection");
        skinUniforms.stereoParams = shaderInstanceGetUniformLocation(vsh, "stereoParams");
        skinUniforms.materialColor = shaderInstanceGetUniformLocation(vsh, "materialColor");
        skinUniforms.shading = shaderInstanceGetUniformLocation(vsh, "shading");
        skinUniforms.ambient = shaderInstanceGetUniformLocation(vsh, "ambient");
        skinUniforms.surface = shaderInstanceGetUniformLocation(vsh, "surface");
        skinUniforms.lightDirection = shaderInstanceGetUniformLocation(vsh, "lightDirection");
        skinUniforms.lightColor = shaderInstanceGetUniformLocation(vsh, "lightColor");
        skinUniforms.localPosition = shaderInstanceGetUniformLocation(vsh, "localPosition");
        skinUniforms.localDirection = shaderInstanceGetUniformLocation(vsh, "localDirection");
        skinUniforms.localColor = shaderInstanceGetUniformLocation(vsh, "localColor");
        skinUniforms.boneMatrices = shaderInstanceGetUniformLocation(vsh, "boneMatrices");
        skinUniforms.lightLoop = shaderInstanceGetUniformLocation(vsh, "lightLoop");
        skinUniforms.localLoop = shaderInstanceGetUniformLocation(vsh, "localLoop");
        skinUniforms.lit = shaderInstanceGetUniformLocation(vsh, "lit");
        skinUniforms.directionals = shaderInstanceGetUniformLocation(vsh, "directionals");
        skinUniforms.locals = shaderInstanceGetUniformLocation(vsh, "locals");
        skinUniforms.fog = shaderInstanceGetUniformLocation(vsh, "fog");
        bool ok = skinUniforms.projection == projectionUniform &&
                  skinUniforms.stereoParams == worldUniforms.stereoParams && skinUniforms.materialColor >= 0 &&
                  skinUniforms.shading >= 0 && skinUniforms.ambient >= 0 && skinUniforms.surface >= 0 &&
                  skinUniforms.lightDirection >= 0 && skinUniforms.lightColor >= 0 &&
                  skinUniforms.localPosition >= 0 && skinUniforms.localDirection >= 0 &&
                  skinUniforms.localColor >= 0 && skinUniforms.boneMatrices >= 0 &&
                  skinUniforms.boneMatrices + PORT_SKIN_MAX_PALETTE_BONES * 3 <= C3D_FVUNIF_COUNT &&
                  skinUniforms.lightLoop >= 0x60 && skinUniforms.localLoop >= 0x60 && skinUniforms.lit >= 0x68 &&
                  skinUniforms.directionals >= 0x68 && skinUniforms.locals >= 0x68 && skinUniforms.fog >= 0x68;
        if (!ok) {
            skinWorldProgramReady = false;
            skinPedProgramReady = false;
            PortDiagFailure("renderer init", "skin world shader uniform mismatch", 0);
        }
    } else {
        PortDiagFailure("renderer init", "skin world shader", 0);
    }
    if (skinWorldProgramReady && skinPedProgramReady) {
        shaderInstance_s *pvsh = skinPedProgram.vertexShader;
        bool match = shaderInstanceGetUniformLocation(pvsh, "projection") == skinUniforms.projection &&
                     shaderInstanceGetUniformLocation(pvsh, "stereoParams") == skinUniforms.stereoParams &&
                     shaderInstanceGetUniformLocation(pvsh, "materialColor") == skinUniforms.materialColor &&
                     shaderInstanceGetUniformLocation(pvsh, "shading") == skinUniforms.shading &&
                     shaderInstanceGetUniformLocation(pvsh, "boneMatrices") == skinUniforms.boneMatrices &&
                     shaderInstanceGetUniformLocation(pvsh, "fog") == skinUniforms.fog;
        if (!match) {
            skinPedProgramReady = false;
            PortDiagFailure("renderer init", "skin ped shader uniform mismatch", 0);
        }
    }
    // Zero stereoscopic shift uniform and gate 2D depth recovery at startup
    if (worldUniforms.stereoParams >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
    if (im2dDepthParamsUniform >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, im2dDepthParamsUniform, 0.0f, 0.0f, 2.0f, 0.0f);
    // RenderWare screen space: y grows downward
    Mtx_OrthoTilt(&im2dProjection, 0.0f, 400.0f, 240.0f, 0.0f, 0.0f, 1.0f, true);
    im2dProjectionLeft = 0.0f;
    im2dProjectionRight = DISPLAY_WIDTH;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &im2dProjection);

    SetIm2DAttributes();
    mainContext.native.vertexLayout = VERTEX_LAYOUT_IM2D;

    C3D_CullFace(GPU_CULL_NONE);
    C3D_SetViewport(0, 0, topTargetWidth, topTargetHeight);
    // Record that C3D_SetViewport cleared the hardware scissor register
    RecordHardwareScissorReset(mainContext);
    fpsWindowStart = 0;
    fpsWindowFrames = 0;
    currentFps = 0.0f;
    stereoOutputActive = false;
    SyncStereoSubsystems(false);
    frameStereoActive = false;
    framePaced = false;
    paceExitTick = 0;
    paceExitVBlank = 0;
    prevPaceExitTick = 0;
    firstGpuSubmitTick = 0;
    prevFrameActiveCpuMs = 0.0f;
    prevFrameGpuStartMs = 0.0f;
    prevFrameEndMs = 0.0f;
    hasPrevFrameEndMs = false;
    lastCompletedFrameMs = 0.0f;
    hasCompletedFrameTiming = false;
    Port3dsStereoPacingReset(stereoPacingState, frameVBlanks);
    stereoPhase = STEREO_PHASE_NONE;
    stereo3dReplayedThisFrame = false;
    stereoFarBufferUsedThisFrame = false;
    stereoReplaying = false;
    stereoLastReplayUs = 0;
    stereoLastSliceCount = 0;
    stereoOverflowCount = 0;
    stereoFrameOverflows = 0;
    stereoConvergenceZ = PORT_STEREO_CONVERGENCE_Z;
    postActiveTarget = topTarget;
    postActiveEye = -1;
    postStereoWas2dRecording = false;
    PortStereoRecorderReset(stereo3dSlices);
    PortStereoRecorderReset(stereo2dSlices);
    graphicsOpen = true;
    PortDiagEvent("renderer", "citro3d 400x240");
    char top2dDetail[128];
    snprintf(top2dDetail, sizeof(top2dDetail), "mode=%s target=%dx%d wide=%d wideSupported=%d vramFree=%luKiB",
             PortTop2DModeName(activeTop2DMode), topTargetWidth, topTargetHeight,
             PortTop2DUsesWideOutput(activeTop2DMode) ? 1 : 0, wideOutputSupported ? 1 : 0,
             (unsigned long)(vramSpaceFree() / 1024u));
    PortDiagEvent("top2d", top2dDetail);
    char skinDetail[96];
    snprintf(skinDetail, sizeof(skinDetail), "world=%d ped=%d bones=c%d..c%d enabled=%d",
             skinWorldProgramReady ? 1 : 0, skinPedProgramReady ? 1 : 0, skinUniforms.boneMatrices,
             skinUniforms.boneMatrices + PORT_SKIN_MAX_PALETTE_BONES * 3 - 1, PortVfxGetGpuSkinning() ? 1 : 0);
    PortDiagEvent("gpu skin", skinDetail);
    UpdateStereoDesiredState();
    char stereoDetail[160];
    snprintf(stereoDetail, sizeof(stereoDetail),
             "target=%s vramFree=%luKiB unif=%d enabled=%d slider=%.3f active=%d",
             topTargetRight ? "375KiB(shared-depth)" : "none",
             (unsigned long)(vramSpaceFree() / 1024u), worldUniforms.stereoParams,
             stereoState.enabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
    PortDiagEvent("stereo", stereoDetail);
    // Log whether world uses per-draw matrices or per-vertex wheel-set indexing
    if (worldApartRequested && !worldApart)
        PortDiagFailure("renderer init", "world apart shader", 0);
    PortDiagEvent("world program", worldApart ? "apart, rows per draw" : "sets, rows per vertex");
    PortDiagScreenText(PORT_TEXT_WORLD, worldApart ? "apart shader" : "sets shader");
    PortGammaStart();
    // Register central suspend coordinator after C3D_Init so LIFO order quiesces workers first.
    PortSuspendInit();
    StartFarVerify();
    return true;
}

void ShutdownGraphics()
{
    if (!graphicsOpen)
        return;
    const bool hasGpu = gspHasGpuRight();
    // Join any active far-list job without submitting GPU commands when rights are absent.
    if (hasGpu) {
        CollectFarList();
    } else {
        if (farVerify.listPending) {
            unsigned long long waited = 0;
            PortSkinJobsFarJoin(&waited);
            farVerify.listPending = false;
        }
        farVerify.recording = false;
        farVerify.listActive = false;
    }
    PortSkinJobsEnd();
    // Synchronize direct state back into citro3d before freeing targets and shaders
    ExitDirect(mainContext);
    PortTexCacheReport("shutdown", false);
#ifdef GTASA_3DS_RUN_REPORTS
    char vramDetail[128];
    FormatVramTexReport(vramDetail, sizeof(vramDetail));
    PortDiagEvent("renderer", vramDetail);
#endif
    ClearVramPendingQueue();
    if (decodedMipSkipped || decodedMipDropped) {
        char detail[96];
        snprintf(detail, sizeof(detail), "skipped=%u dropped=%u", decodedMipSkipped, decodedMipDropped);
        PortDiagEvent("decoded mip", detail);
    }
    if (frameActive) {
        if (hasGpu)
            C3D_FrameEnd(0);
        frameActive = false;
    }
    frameStereoActive = false;
    framePaced = false;
    hasPrevFrameEndMs = false;
    hasCompletedFrameTiming = false;
    Port3dsStereoPacingReset(stereoPacingState, frameVBlanks);
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    ReleaseBloomTargets();
    PortTexCacheShutdown();
    while (rasterDataHead) {
        RasterData *data = rasterDataHead;
        RwRaster *owner = data->ownerRaster;
        UnlinkRasterData(owner, data);
        ReleaseRaster(*data);
    }
    vramPendingRing.Clear();
    vramPromoteBackoff.Clear();
    vramCameraCopyBytes.Forget();
    vramListHead = NULL;
    vramListTail = NULL;
    vramGameTexCount = 0;
    vramGameTexBytes = 0;
    if (substitutedNow) {
        PortMemoryTextureSubstituted(-(int)substitutedNow);
        substitutedNow = 0;
    }
    DrainPendingRenderTargetDeletes();
    CloseCopies();
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    mainContext.state.texture = NULL;
    mainContext.native.texture = NULL;
    InvalidateNativeState(mainContext);
    shaderProgramFree(&im2dProgram);
    shaderProgramFree(&worldProgram);
    shaderProgramFree(&grassProgram);
    // shaderProgramFree safely ignores zero-initialized optional shader programs that failed to load
#ifdef GTASA_3DS_TEST_HARNESS
    shaderProgramFree(&worldApartProgram);
    shaderProgramFree(&worldShortProgram);
#endif
    UnbindPedLightEnv(mainContext);
    shaderProgramFree(&pedProgram);
    pedProgramReady = false;
    pedLightReady = false;
    shaderProgramFree(&skinWorldProgram);
    shaderProgramFree(&skinPedProgram);
    skinWorldProgramReady = false;
    skinPedProgramReady = false;
    if (skinDvlb) {
        DVLB_Free(skinDvlb);
        skinDvlb = NULL;
    }
#ifdef GTASA_3DS_TEST_HARNESS
    worldVariantReady[WORLD_APART] = worldVariantReady[WORLD_SHORT] = false;
    gpuCost.world = gpuCost.worldWanted = WORLD_START;
#endif
    grassProgramReady = false;
    DVLB_Free(im2dDvlb);
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
    // Restore hardware display gamma ramp and power off gyroscope before releasing render targets.
    PortGammaStop();
    PortGyroShutdown();
    PortSuspendShutdown();
    PortSkinShutdown();
    PortRadarTilesShutdown();
    // Detach and free bottom render target before closing citro3d
    if (bottomOutputActive) {
        C3D_RenderTargetSetOutput(NULL, GFX_BOTTOM, GFX_LEFT, 0);
        bottomOutputActive = false;
    }
    bottomDesired = false;
    bottomDiagDesired = false;
    bottomDiagActive = false;
    bottomPassActive = false;
    bottomWasBoundThisFrame = false;
    bottomScissorActive = false;
    if (bottomTarget) {
        C3D_RenderTargetDelete(bottomTarget);
        PortMemoryRenderTargetFree(BOTTOM_TARGET_BYTES);
        bottomTarget = NULL;
    }
    // Detach top output, restore normal display mode, and free top render targets.
    ReleaseTopTargets();
    gfxSetWide(false);
    wideSuspended = false;
    activeTop2DMode = PORT_TOP_2D_NORMAL;
    suppressedTop2DMode = -1;
    topTargetWidth = DISPLAY_HEIGHT;
    topTargetHeight = DISPLAY_WIDTH;
    stereoPhase = STEREO_PHASE_NONE;
    stereo3dReplayedThisFrame = false;
    stereoFarBufferUsedThisFrame = false;
    stereoReplaying = false;
#ifdef GTASA_3DS_TEST_HARNESS
    stereoOverrideActive = false;
    stereoOverrideEnabled = false;
    stereoOverrideSlider = 0.0f;
#endif
    postActiveTarget = NULL;
    postActiveEye = -1;
    postStereoWas2dRecording = false;
    mainContext.infinityDepth = false;
    im2dDepthParamsUniform = -1;
    PortStereoRecorderReset(stereo3dSlices);
    PortStereoRecorderReset(stereo2dSlices);
    DeleteFogRamp();
    DeleteWhiteTexture();
    // Drop queued GX entries when GPU rights are absent so C3D_Fini never blocks.
    if (!hasGpu) {
        gxCmdQueueStop(&__C3D_Context.gxQueue);
        gxCmdQueueClear(&__C3D_Context.gxQueue);
    }
    C3D_Fini();
    StopFarVerify();
    linearFree(transientBuffer);
    transientBuffer = NULL;
    // C3D_Fini waited for the GPU
    PortGpuReleaseFrameBegin();
    gfxExit();
    graphicsOpen = false;
    frameActive = false;
    topBound = false;
    topNeedsBeginClear = false;
    im2dProjectionOffscreen = false;
}

RwBool Im2DLine(RwIm2DVertex *vertices, RwInt32 numVertices, RwInt32 first, RwInt32 second)
{
    if (!vertices || numVertices <= 0 || first < 0 || second < 0 || first >= numVertices || second >= numVertices)
        return FALSE;
    RwImVertexIndex indices[2];
    indices[0] = (RwImVertexIndex)first;
    indices[1] = (RwImVertexIndex)second;
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D,
                result = SubmitIndexed(mainContext, rwPRIMTYPELINELIST, vertices, numVertices, indices, 2));
    return result;
}

RwBool Im2DTriangle(RwIm2DVertex *vertices, RwInt32 numVertices, RwInt32 first, RwInt32 second, RwInt32 third)
{
    RwImVertexIndex indices[3];
    indices[0] = (RwImVertexIndex)first;
    indices[1] = (RwImVertexIndex)second;
    indices[2] = (RwImVertexIndex)third;
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D,
                result = SubmitIndexed(mainContext, rwPRIMTYPETRILIST, vertices, numVertices, indices, 3));
    return result;
}

RwBool Im2DPrimitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices)
{
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D, result = SubmitPrimitive(mainContext, type, vertices, numVertices));
    return result;
}

RwBool Im2DIndexedPrimitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices,
                            RwImVertexIndex *indices, RwInt32 numIndices)
{
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D,
                result = SubmitIndexed(mainContext, type, vertices, numVertices, indices, numIndices));
    return result;
}

RwBool SetRenderState(RwRenderState item, void *value)
{
    switch (item) {
    case rwRENDERSTATETEXTURERASTER:
        mainContext.state.texture = (RwRaster *)value;
        break;
    case rwRENDERSTATETEXTUREADDRESS:
        mainContext.state.addressU = mainContext.state.addressV = (RwTextureAddressMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATETEXTUREADDRESSU:
        mainContext.state.addressU = (RwTextureAddressMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATETEXTUREADDRESSV:
        mainContext.state.addressV = (RwTextureAddressMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATETEXTUREFILTER:
        mainContext.state.filter = (RwTextureFilterMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATESRCBLEND:
        mainContext.state.sourceBlend = (RwBlendFunction)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_BLEND;
        break;
    case rwRENDERSTATEDESTBLEND:
        mainContext.state.destBlend = (RwBlendFunction)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_BLEND;
        break;
    case rwRENDERSTATEVERTEXALPHAENABLE:
        mainContext.state.vertexAlpha = value != NULL;
        break;
    case rwRENDERSTATEZTESTENABLE:
        mainContext.state.depthTest = value != NULL;
        mainContext.stateDirty |= STATE_DIRTY_DEPTH;
        break;
    case rwRENDERSTATEZWRITEENABLE:
        mainContext.state.depthWrite = value != NULL;
        mainContext.stateDirty |= STATE_DIRTY_DEPTH;
        break;
    case rwRENDERSTATESHADEMODE:
        mainContext.state.shadeMode = (RwShadeMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATECULLMODE:
        mainContext.state.cullMode = (RwCullMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATEALPHATESTFUNCTION:
        mainContext.state.alphaFunction = (RwAlphaTestFunction)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_ALPHA;
        break;
    case rwRENDERSTATEALPHATESTFUNCTIONREF:
        mainContext.state.alphaReference = (RwUInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_ALPHA;
        break;
    case rwRENDERSTATEFOGENABLE:
        mainContext.state.fog = value != NULL;
        break;
    case rwRENDERSTATEFOGCOLOR:
        mainContext.state.fogColor = (RwUInt32)(u_native)value;
        break;
    case rwRENDERSTATEFOGTYPE:
        mainContext.state.fogType = (RwFogType)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATEFOGDENSITY:
        mainContext.state.fogDensity = *(float *)&value;
        break;
    case rwRENDERSTATESTENCILENABLE:
        mainContext.state.stencil = value != NULL;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILFUNCTION:
        mainContext.state.stencilFunction = (RwStencilFunction)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILFUNCTIONREF:
        mainContext.state.stencilReference = (RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILFUNCTIONMASK:
        mainContext.state.stencilMask = (RwUInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILFUNCTIONWRITEMASK:
        mainContext.state.stencilWriteMask = (RwUInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILFAIL:
        mainContext.state.stencilFail = (RwStencilOperation)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILZFAIL:
        mainContext.state.stencilZFail = (RwStencilOperation)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATESTENCILPASS:
        mainContext.state.stencilPass = (RwStencilOperation)(RwInt32)(u_native)value;
        mainContext.stateDirty |= STATE_DIRTY_STENCIL;
        break;
    case rwRENDERSTATETEXTUREPERSPECTIVE:
        return value != NULL;
    case rwRENDERSTATEBORDERCOLOR:
        break;
    default:
        return FALSE;
    }
    return TRUE;
}

RwBool GetRenderState(RwRenderState item, void *value)
{
    switch (item) {
    case rwRENDERSTATETEXTURERASTER: *(RwRaster **)value = mainContext.state.texture; break;
    case rwRENDERSTATETEXTUREADDRESS:
        *(RwTextureAddressMode *)value = mainContext.state.addressU == mainContext.state.addressV
                                             ? mainContext.state.addressU
                                             : rwTEXTUREADDRESSNATEXTUREADDRESS;
        break;
    case rwRENDERSTATETEXTUREADDRESSU: *(RwTextureAddressMode *)value = mainContext.state.addressU; break;
    case rwRENDERSTATETEXTUREADDRESSV: *(RwTextureAddressMode *)value = mainContext.state.addressV; break;
    case rwRENDERSTATETEXTUREFILTER: *(RwTextureFilterMode *)value = mainContext.state.filter; break;
    case rwRENDERSTATESRCBLEND: *(RwBlendFunction *)value = mainContext.state.sourceBlend; break;
    case rwRENDERSTATEDESTBLEND: *(RwBlendFunction *)value = mainContext.state.destBlend; break;
    case rwRENDERSTATEVERTEXALPHAENABLE: *(RwBool *)value = mainContext.state.vertexAlpha; break;
    case rwRENDERSTATEZTESTENABLE: *(RwBool *)value = mainContext.state.depthTest; break;
    case rwRENDERSTATEZWRITEENABLE: *(RwBool *)value = mainContext.state.depthWrite; break;
    case rwRENDERSTATESHADEMODE: *(RwShadeMode *)value = mainContext.state.shadeMode; break;
    case rwRENDERSTATECULLMODE: *(RwCullMode *)value = mainContext.state.cullMode; break;
    case rwRENDERSTATEALPHATESTFUNCTION: *(RwAlphaTestFunction *)value = mainContext.state.alphaFunction; break;
    case rwRENDERSTATEALPHATESTFUNCTIONREF: *(RwUInt32 *)value = mainContext.state.alphaReference; break;
    case rwRENDERSTATEFOGENABLE: *(RwBool *)value = mainContext.state.fog; break;
    case rwRENDERSTATEFOGCOLOR: *(RwUInt32 *)value = mainContext.state.fogColor; break;
    case rwRENDERSTATEFOGTYPE: *(RwFogType *)value = mainContext.state.fogType; break;
    case rwRENDERSTATEFOGDENSITY: *(float *)value = mainContext.state.fogDensity; break;
    case rwRENDERSTATESTENCILENABLE: *(RwBool *)value = mainContext.state.stencil; break;
    case rwRENDERSTATESTENCILFUNCTION: *(RwStencilFunction *)value = mainContext.state.stencilFunction; break;
    case rwRENDERSTATESTENCILFUNCTIONREF: *(RwInt32 *)value = mainContext.state.stencilReference; break;
    case rwRENDERSTATESTENCILFUNCTIONMASK: *(RwUInt32 *)value = mainContext.state.stencilMask; break;
    case rwRENDERSTATESTENCILFUNCTIONWRITEMASK: *(RwUInt32 *)value = mainContext.state.stencilWriteMask; break;
    case rwRENDERSTATESTENCILFAIL: *(RwStencilOperation *)value = mainContext.state.stencilFail; break;
    case rwRENDERSTATESTENCILZFAIL: *(RwStencilOperation *)value = mainContext.state.stencilZFail; break;
    case rwRENDERSTATESTENCILPASS: *(RwStencilOperation *)value = mainContext.state.stencilPass; break;
    case rwRENDERSTATETEXTUREPERSPECTIVE: *(RwBool *)value = TRUE; break;
    case rwRENDERSTATEBORDERCOLOR: *(RwUInt32 *)value = 0; break;
    default: return FALSE;
    }
    return TRUE;
}

RwBool NullTrue(void *, void *, RwInt32)
{
    return TRUE;
}

// Create camera textures without eager storage; backing allocates lazily on copy or render
void CreateCameraTexture(RwRaster *raster, RasterData *data, bool alpha)
{
    static bool reported;
    if (!reported)
        PortDiagEvent("renderer", "camera textures are placeholders without storage");
    reported = true;
    data->alpha = alpha;
    LinkRasterData(raster, data);
}

// Log a refused non-texture raster
void ReportRefusedRaster(const RwRaster *raster, RwInt32 flags)
{
    char detail[96];
    snprintf(detail, sizeof(detail), "raster refused type=%d %dx%d format=%03lx", raster->cType, raster->width,
             raster->height, (unsigned long)((flags & rwRASTERFORMATMASK) >> 8));
    PortDiagEvent("renderer", detail);
}

RwBool RasterCreate(void *, void *rasterIn, RwInt32 flags)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    // Invalidate cached environment-map raster lookup in case a freed pointer is reused
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    raster->cType = (RwUInt8)(flags & rwRASTERTYPEMASK);
    raster->cFormat = (RwUInt8)((flags & rwRASTERFORMATMASK) >> 8);
    raster->cFlags = (RwUInt8)(flags & ~(rwRASTERTYPEMASK | rwRASTERFORMATMASK));
    if (raster->cType == rwRASTERTYPECAMERA || raster->cType == rwRASTERTYPEZBUFFER) {
        raster->width = DISPLAY_WIDTH;
        raster->height = DISPLAY_HEIGHT;
        // Report 32-bit depth on camera and zbuffer rasters so stencil shadow checks pass
        raster->depth = 32;
        raster->stride = 0;
        return TRUE;
    }
    if (rasterPluginOffset < 0)
        return FALSE;
    if (raster->depth == 0)
        raster->depth = 32;
    raster->depth = 32;
    raster->stride = raster->width * 4;

    RwRasterFormat format = (RwRasterFormat)(flags & rwRASTERFORMATMASK);
    bool alpha = (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT8888 ||
                 (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT4444 ||
                 (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT1555;
    RwUInt32 levels = pendingDecodedLevels ? pendingDecodedLevels : ((format & rwRASTERFORMATMIPMAP) ? 16 : 1);
    RasterData *data = RWPLUGINOFFSET(RasterData, raster, rasterPluginOffset);
    InitRasterData(data, raster);
    if (raster->cType == rwRASTERTYPECAMERATEXTURE && raster->width > 0 && raster->height > 0) {
        CreateCameraTexture(raster, data, alpha);
        return TRUE;
    }
    // Only plain textures may degrade when pool space runs out
    bool allowDegrade = raster->cType == rwRASTERTYPETEXTURE && !suppressTextureDegrade;
    if (!CreateGpuTexture(raster, data, levels, alpha, allowDegrade)) {
        if (raster->cType != rwRASTERTYPETEXTURE)
            ReportRefusedRaster(raster, flags);
        return FALSE;
    }
    if (!(flags & rwRASTERDONTALLOCATE)) {
        FillGpuTexture(data);
    }
    LinkRasterData(raster, data);
    return TRUE;
}

RwBool RasterDestroy(void *, void *rasterIn, RwInt32)
{
    if (farVerify.recording)
        FarBreak(FAR_BREAK_PART);
    if (farVerify.listPending)
        CollectFarList();
    RwRaster *raster = (RwRaster *)rasterIn;
    RasterData *data = FindRasterData(raster);
    ForgetBoundRaster(mainContext, raster, data);
    // Clear cached environment-map raster pointer before releasing raster storage
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    if (data) {
        if (data->refillSlot >= 0) {
            PortTexCacheForgetSubstituted(raster, data->refillSlot);
            data->refillSlot = -1;
        }
        if (data->substituted) {
            data->substituted = false;
            substitutedNow--;
            PortMemoryTextureSubstituted(-1);
        }
        ReleaseRaster(*data);
        UnlinkRasterData(raster, data);
    }
    return TRUE;
}

RwBool RasterLock(void *pixelsOut, void *rasterIn, RwInt32 access)
{
    if (farVerify.listPending)
        CollectFarList();
    RwRaster *raster = (RwRaster *)rasterIn;
    RasterData *data = GetRasterData(raster);
    if (!data || raster->cpPixels)
        return FALSE;
    RwUInt32 level = (RwUInt32)(access >> 8);
    if (level >= data->levels)
        return FALSE;
    // Reject locks on ETC1/ETC1A4 textures because compressed GPU storage has no CPU view
    if (data->allocated && (data->texture.fmt == GPU_ETC1 || data->texture.fmt == GPU_ETC1A4)) {
        static bool reported;
        if (!reported)
            PortDiagFailure("texture lock etc", NULL, 0);
        reported = true;
        return FALSE;
    }
    if (data->allocated && data->vram && data->vramGameTex) {
        if (DemoteVramGameTexture(data, false, false) && (access & rwRASTERLOCKWRITE) && data->vramUseHits > 0)
            data->vramNoPromote = true;
    }
    RwUInt32 width = (RwUInt32)raster->width >> level;
    RwUInt32 height = (RwUInt32)raster->height >> level;
    if (!width)
        width = 1;
    if (!height)
        height = 1;
    if (!data->pixels) {
        size_t bytes = (size_t)width * height * 4;
        if (bytes > MAX_LOCKED_TEXTURE_BYTES - lockedTextureBytes) {
            PortDiagFailure("texture lock cap", NULL, 0);
            return FALSE;
        }
        data->pixels = (RwUInt8 *)malloc(bytes);
        if (!data->pixels)
            return FALSE;
        data->pixelBytes = bytes;
        lockedTextureBytes += bytes;
        PortMemoryRasterAlloc(bytes);
        // Zero-fill lock buffer for degraded, VRAM, or camera-copy textures without linear readback
        if ((access & rwRASTERLOCKNOFETCH) || !data->allocated || data->vram || data->cameraCopy)
            memset(data->pixels, 0, bytes);
        else
            ReadbackRGBA(data, level, data->pixels, width, height);
    }
    data->lockAccess = (RwUInt32)access;
    raster->originalWidth = raster->width;
    raster->originalHeight = raster->height;
    raster->originalStride = raster->stride;
    raster->width = (RwInt32)width;
    raster->height = (RwInt32)height;
    raster->stride = (RwInt32)width * 4;
    raster->cpPixels = data->pixels;
    data->lockedLevel = level;
    *(RwUInt8 **)pixelsOut = data->pixels;
    return TRUE;
}

RwBool RasterUnlock(void *, void *rasterIn, RwInt32)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    RasterData *data = GetRasterData(raster);
    if (!data || !raster->cpPixels)
        return FALSE;
    if ((data->lockAccess & rwRASTERLOCKWRITE) && !data->vram && !data->cameraCopy) {
        if (farVerify.recording || farVerify.recordingPaused || farVerify.listPending)
            PortRenderCollectFarList();
        UploadRGBA(mainContext, data, data->lockedLevel, data->pixels, raster->width, raster->height);
    }
    raster->width = raster->originalWidth;
    raster->height = raster->originalHeight;
    raster->stride = raster->originalStride;
    raster->cpPixels = NULL;
    ReleasePixels(*data);
    return TRUE;
}

RwBool RasterLockPalette(void *paletteOut, void *rasterIn, RwInt32)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    RasterData *data = GetRasterData(raster);
    if (!data)
        return FALSE;
    if (!data->palette) {
        data->palette = (RwUInt8 *)calloc(256, 4);
        if (!data->palette)
            return FALSE;
        PortMemoryRasterAlloc(256 * 4);
    }
    raster->palette = data->palette;
    *(RwUInt8 **)paletteOut = data->palette;
    return TRUE;
}

RwBool RasterUnlockPalette(void *, void *rasterIn, RwInt32)
{
    ((RwRaster *)rasterIn)->palette = NULL;
    return TRUE;
}

#ifdef GTASA_3DS_RUN_REPORTS
void FormatLinear(char *detail, size_t size)
{
    snprintf(detail, size,
             "largestMesh=%lu largestTexture=%lu frameMeshes=%lu room=%lu texLinear=%u rejected=%lu im2dRefused=%lu",
             (unsigned long)largestMesh, (unsigned long)largestTexture, (unsigned long)frameMeshPeak,
             (unsigned long)PortMemoryLinearRoom(), textureLinearFails, rejectedTotal, im2dRingRefused);
}

void ReportCommandBuffer(RenderContext &c)
{
    float usage = C3D_GetCmdBufUsage();
    if (usage > commandPeak)
        commandPeak = usage;
    if (presentedFrames != 1 && presentedFrames % GX_REPORT_INTERVAL)
        return;
    char detail[192];
    snprintf(detail, sizeof(detail), "gx frames=%u last=%lu peak=%lu/%lu dropped=%u", presentedFrames,
             (unsigned long)(usage * GX_COMMAND_BUFFER_BYTES), (unsigned long)(commandPeak * GX_COMMAND_BUFFER_BYTES),
             (unsigned long)GX_COMMAND_BUFFER_BYTES, c.droppedDraws);
    PortDiagReport("renderer", detail);
    PortGpuReleaseStats release;
    PortGpuReleaseStatsGet(&release);
    snprintf(detail, sizeof(detail), "release pending=%lu bytes=%lu peak=%lu peakBytes=%lu released=%lu waits=%u",
             (unsigned long)release.pending, (unsigned long)release.pendingBytes, (unsigned long)release.peak,
             (unsigned long)release.peakBytes, release.released, releaseWaits);
    PortDiagReport("renderer", detail);
    size_t used = (size_t)snprintf(detail, sizeof(detail), "linear ");
    FormatLinear(detail + used, sizeof(detail) - used);
    PortDiagReport("renderer", detail);
    PortTexCacheReport("frames", true);
    FormatVramTexReport(detail, sizeof(detail));
    PortDiagReport("renderer", detail);
}
#endif

// Return system ARM11 tick timestamp for the next scheduled vertical blank
s64 SlotDeadlineTick()
{
    return (s64)blankAnchorTick + (s64)(s32)(nextFrameVBlank - blankAnchorCount) * (s64)BLANK_TICKS;
}

// Pace each frame to the top-screen vertical-blank schedule:
// - re-anchors immediately on missed targets and steps stereo 2<->3 VBlank hysteresis
void PaceFrame()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    u64 entered = svcGetSystemTick();
    paceEnteredTick = entered;
    u32 now = C3D_FrameCounter(0);
    if (framePaced) {
        bool late = (s32)(now - nextFrameVBlank) >= 0;
        s64 lateTicks = late && blankAnchored ? (s64)entered - SlotDeadlineTick() : 0;
        PortCountersSlot(late, lateTicks > 0 ? (unsigned long long)lateTicks : 0);
    }
    bool frameOverran2VBlanks = false;
    bool frameUnderHeadroomMs = false;
    if (framePaced) {
        u64 elapsedTicks = entered > paceExitTick ? entered - paceExitTick : 0;
        float lastFrameMs = (float)((double)elapsedTicks * 1000.0 / (double)SYSCLOCK_ARM11);
        s32 vblanksElapsed = (s32)(now - paceExitVBlank);
        prevFrameActiveCpuMs = lastFrameMs;
        frameOverran2VBlanks = Port3dsStereoFrameOverran(lastFrameMs, vblanksElapsed);
        frameUnderHeadroomMs = hasCompletedFrameTiming &&
                               Port3dsStereoFrameHasHeadroom(lastCompletedFrameMs) &&
                               Port3dsStereoFrameHasHeadroom(lastFrameMs);
    }
    u32 activeVBlanks = (u32)Port3dsStereoPacingStep(stereoPacingState, frameVBlanks, stereoState.active,
                                                     frameOverran2VBlanks, frameUnderHeadroomMs);
    nextFrameVBlank = Port3dsReanchorTargetVBlank(now, nextFrameVBlank, framePaced);
    // As C3D_FrameSync: vblank callback runs before the wake
    bool waited = false;
    while ((s32)(C3D_FrameCounter(0) - nextFrameVBlank) < 0) {
        if (!gspHasGpuRight() || PortSuspendExiting())
            return;
        gspWaitForAnyEvent();
        waited = true;
    }
    u32 exitVBlank = C3D_FrameCounter(0);
    u64 exited = svcGetSystemTick();
    if (waited) {
        blankAnchorTick = exited;
        blankAnchorCount = exitVBlank;
        blankAnchored = true;
    }
    paceExitTick = exited;
    paceExitVBlank = exitVBlank;
    nextFrameVBlank += activeVBlanks;
    framePaced = true;
}

// Wait until any pending top-screen present latches before submitting a display transfer:
// - prevents overwriting the front buffer or dropping a queued gspPresentBuffer swap
void WaitPresentLatched()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    for (int i = 0; i < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_TOP); i++)
        gspWaitForVBlank0();
    if (bottomOutputActive) {
        for (int i = 0; i < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_BOTTOM); i++)
            gspWaitForVBlank1();
    }
}

// Immediately free allocated camera-copy raster storage after GX drain on mode switch.
void ReleaseCameraCopyRastersNow()
{
    for (RasterData *data = rasterDataHead; data; data = data->allNext) {
        if (!data->allocated || data->offscreenTarget)
            continue;
        if (!data->cameraCopy &&
            !(data->ownerRaster && RwRasterGetType(data->ownerRaster) == rwRASTERTYPECAMERATEXTURE))
            continue;
        ForgetBoundRaster(mainContext, data->ownerRaster, data);
        NoteVramCameraCopyChange(data);
        if (data->vram)
            FreeVramTextureStorage(data->texture.data, data->gpuBytes);
        else
            FreeTextureStorage(data->texture.data, data->gpuBytes);
        memset(&data->texture, 0, sizeof(data->texture));
        data->allocated = false;
        data->vram = false;
        data->cameraCopy = false;
        data->cameraCleared = false;
        data->gpuBytes = 0;
        data->physAddress = 0;
        data->baseParam = 0;
    }
}

void ApplyTop2DModeBeforeFrame()
{
    int requested = PortVfxGetTop2DMode();
    if (requested != suppressedTop2DMode)
        suppressedTop2DMode = -1;
    int effectiveRequest = (requested == suppressedTop2DMode) ? PORT_TOP_2D_NORMAL : requested;
    int desired = PortTop2DResolveEffectiveMode(effectiveRequest, stereoState.active, wideOutputSupported);
    if (desired == activeTop2DMode && topTarget != NULL && (!PortTop2DUsesWideOutput(desired) || gfxIsWide()))
        return;

    // Wait for pending frame queue work and GSP present latches before resizing top targets.
    DrainGxQueueNow();
    WaitPresentLatched();
    PortGpuReleaseFrameBegin();
    ReleaseBloomTargets();
    ReleaseCameraCopyRastersNow();
    DrainPendingRenderTargetDeletes();
    ReleaseTopTargets();
    size_t topNeeded = PortTop2DTargetBytes(desired) + (desired == PORT_TOP_2D_NORMAL ? TOP_TARGET_RIGHT_BYTES : 0u) +
                       (cameraCopyEnabled ? ModeCameraCopyBytes(desired) : 0u) +
                       (PortVfxGetBloom() ? 2u * BLOOM_TARGET_BYTES : 0u);
    DemoteVramGameTexturesUntilFree(topNeeded + PORT_VRAM_TEX_RESERVE_BYTES, true);
    if (!AllocateTopTargetsForMode(desired)) {
        PortDiagFailure("top2d target", NULL, (int)PortTop2DTargetBytes(desired));
        return;
    }

    mainContext.view.target[0] = topTarget;
    mainContext.view.target[1] = topTargetRight ? topTargetRight : topTarget;
    postActiveTarget = topTarget;
    topBound = false;
    InvalidateNativeState(mainContext);
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
    im2dProjectionOffscreen = false;
    im2dProjectionLeft = -1.0f;
    im2dProjectionRight = -1.0f;
    C3D_SetViewport(0, 0, topTargetWidth, topTargetHeight);
    RecordHardwareScissorReset(mainContext);

    char detail[128];
    snprintf(detail, sizeof(detail), "mode=%s target=%dx%d wide=%d right=%d vramFree=%luKiB",
             PortTop2DModeName(activeTop2DMode), topTargetWidth, topTargetHeight,
             PortTop2DUsesWideOutput(activeTop2DMode) ? 1 : 0, topTargetRight ? 1 : 0,
             (unsigned long)(vramSpaceFree() / 1024u));
    PortDiagEvent("top2d", detail);
}

void ApplyStereoModeBeforeFrame()
{
    UpdateStereoDesiredState();
    ApplyTop2DModeBeforeFrame();
    bool wantStereo = stereoState.active && topTargetRight != NULL;
    if (wantStereo != stereoOutputActive) {
        WaitGxQueueIdle();
        if (wantStereo) {
            gfxSet3D(true);
            C3D_RenderTargetSetOutput(topTargetRight, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
        } else {
            C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_RIGHT, 0);
            gfxSet3D(false);
        }
        stereoOutputActive = wantStereo;
        SyncStereoSubsystems(stereoOutputActive);
    }
}

void ClearBottomCpuBackbuffers()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    for (int w = 0; w < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_BOTTOM); w++)
        gspWaitForVBlank1();
    for (int i = 0; i < 2; i++) {
        u16 width = 0;
        u16 height = 0;
        u8 *frame = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
        if (frame && width > 0 && height > 0) {
            u32 bytes = (u32)width * (u32)height * gspGetBytesPerPixel(gfxGetScreenFormat(GFX_BOTTOM));
            memset(frame, 0, bytes);
            GSPGPU_FlushDataCache(frame, bytes);
        }
        gfxScreenSwapBuffers(GFX_BOTTOM, false);
        if (i == 0)
            gspWaitForVBlank1();
    }
    for (int w = 0; w < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_BOTTOM); w++)
        gspWaitForVBlank1();
}

void ApplyBottomModeBeforeFrame()
{
    bool wantBottom = bottomDesired && bottomTarget != NULL;
    bool wantDiag = !wantBottom && bottomDiagDesired;
    if (wantBottom == bottomOutputActive && wantDiag == bottomDiagActive)
        return;

    WaitGxQueueIdle();

    if (wantBottom) {
        PortDiagScreenSetPaused(true);
        ClearBottomCpuBackbuffers();
        C3D_RenderTargetSetOutput(bottomTarget, GFX_BOTTOM, GFX_LEFT, DISPLAY_TRANSFER_FLAGS_BOTTOM);
        bottomOutputActive = true;
        bottomDiagActive = false;
        return;
    }

    if (bottomOutputActive) {
        C3D_RenderTargetSetOutput(NULL, GFX_BOTTOM, GFX_LEFT, 0);
        bottomOutputActive = false;
    }
    if (wantDiag) {
        ClearBottomCpuBackbuffers();
        PortDiagScreenSetPaused(false);
        PortDiagScreenReset();
        bottomDiagActive = true;
    } else {
        PortDiagScreenSetPaused(true);
        ClearBottomCpuBackbuffers();
        bottomDiagActive = false;
    }
}

void ReplayRecordedSlices(const PortStereoRecorder &rec, C3D_RenderTarget *target, float stereoX, float stereoY,
                          bool clearAll, RwUInt32 clearColor)
{
    if (!target)
        return;
    static bool overflowLogged;
    if (rec.overflow && !overflowLogged) {
        PortDiagEvent("stereo", "slice recorder overflow");
        overflowLogged = true;
    }
    stereoReplaying = true;
    EnsureGxQueueRoom((int)rec.count + 4);
    if (clearAll)
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clearColor, 0);
    if (rec.count > 0) {
        BindStereoTargetPrefix(target, stereoX, stereoY, true);
        for (unsigned i = 0; i < rec.count; i++) {
            EnsureGxQueueRoom(2);
            GX_ProcessCommandList((u32 *)rec.slices[i].cmdPtr, (u32)(rec.slices[i].words * sizeof(u32)), 0);
        }
        __C3D_Context.flags |= BIT(1);
        if (!PortSuspendExiting() && gspHasGpuRight()) {
            if (!firstGpuSubmitTick)
                firstGpuSubmitTick = svcGetSystemTick();
            gxCmdQueueRun(&__C3D_Context.gxQueue);
        }
    } else {
        C3D_FrameDrawOn(target);
        ApplyViewSide();
    }
    stereoReplaying = false;
}

RwBool RasterShow(void *, void *, RwInt32)
{
    if (frameActive) {
        if (!gspHasGpuRight()) {
            if (farVerify.listPending) {
                unsigned long long waited = 0;
                PortSkinJobsFarJoin(&waited);
                farVerify.listPending = false;
            }
            farVerify.recording = false;
            farVerify.listActive = false;
            farVerify.projectionDirty = false;
            PortSkinJobsEnd();
            ExitDirect(mainContext);
            UnbindPedLightEnv(mainContext);
            gxCmdQueueStop(&__C3D_Context.gxQueue);
            gxCmdQueueClear(&__C3D_Context.gxQueue);
            frameActive = false;
            topBound = false;
            topNeedsBeginClear = false;
            return FALSE;
        }
        CollectFarList();
        PortSkinJobsEnd();
        FlushColourFilter(mainContext);
#ifdef GTASA_3DS_TEST_HARNESS
        DrawFillScreens(mainContext);
#endif
        ExitDirect(mainContext);
        UnbindPedLightEnv(mainContext);
        // Flush only transient ring bytes written since the last mid-frame command part
        FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
        parts.flushed = transientUsed;
        ReportScene(mainContext);
        PortGpuFrameFlush();
        if (stereoOutputActive && topTargetRight) {
            unsigned long long replayStart = PortCountersNow();
            if (stereoPhase == STEREO_PHASE_3D && !stereo3dReplayedThisFrame) {
                if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0) {
                    EnsureGxQueueRoom(4);
                    C3D_FrameSplit(GX_CMDLIST_FLUSH);
                }
                stereo3dSlices.active = false;
                ReplayRecordedSlices(stereo3dSlices, topTargetRight, stereoRightX, stereoRightY, true,
                                     frameClearColor);
                BindStereoTargetPrefix(topTarget, 0.0f, 0.0f, false);
                InvalidateStereoDrawState();
                topBound = true;
            } else if (stereoPhase == STEREO_PHASE_2D) {
                if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0) {
                    EnsureGxQueueRoom(4);
                    C3D_FrameSplit(GX_CMDLIST_FLUSH);
                }
                stereo2dSlices.active = false;
                if (stereo2dSlices.count > 0) {
                    ReplayRecordedSlices(stereo2dSlices, topTargetRight, 0.0f, 0.0f, false, frameClearColor);
                    BindStereoTargetPrefix(topTarget, 0.0f, 0.0f, false);
                    InvalidateStereoDrawState();
                    topBound = true;
                }
            } else {
                // Keep empty stereo frames valid by clearing and marking both top targets used
                EnsureGxQueueRoom(4);
                C3D_RenderTargetClear(topTargetRight, C3D_CLEAR_COLOR, frameClearColor, 0);
                C3D_FrameDrawOn(topTargetRight);
                ApplyViewSide();
                C3D_FrameDrawOn(topTarget);
                ApplyViewSide();
                topBound = true;
            }
            stereoReplayTicks += PortCountersNow() - replayStart;
        }
        stereoLastReplayUs = stereoOutputActive ? (unsigned)(stereoReplayTicks * 1000000ULL / SYSCLOCK_ARM11) : 0u;
        stereoLastSliceCount = stereoOutputActive ? (stereo3dSlices.count + stereo2dSlices.count) : 0u;
        PortCountersStereo(stereoOutputActive, stereoReplayTicks, stereo3dSlices.count, stereo2dSlices.count,
                           stereoFrameOverflows);
        size_t commandBytes = (size_t)(C3D_GetCmdBufUsage() * GX_COMMAND_BUFFER_BYTES);
        unsigned long long ending = PortCountersNow();
        unsigned long long latch = PortCountersNow();
        WaitPresentLatched();
        unsigned long long latched = PortCountersNow();
        PortCountersParts((unsigned)parts.count, parts.count ? latched - parts.firstTick : 0);
        PortCountersPartTail(parts.tailSent);
        // Stop an empty GX queue before C3D_FrameEnd so final additions wait for swap order:
        // - running queues append normally; drained queues must stop so adds do not race ahead
        bool hadSlices = parts.count || bottomWasBoundThisFrame ||
                         (stereoOutputActive && (stereo3dSlices.count > 0 || stereo2dSlices.count > 0));
        if (hadSlices && gxCmdQueueWait(&__C3D_Context.gxQueue, 0))
            gxCmdQueueStop(&__C3D_Context.gxQueue);
        // GSP flushes the command list itself
        static bool openLogged;
        if (mainContext.writer.open && !openLogged) {
            PortDiagEvent("gpu writer", "still open at frame end");
            openLogged = true;
        }
        u64 frameEndTick = svcGetSystemTick();
        if (!firstGpuSubmitTick)
            firstGpuSubmitTick = frameEndTick;
        u64 frameEndTicks = frameEndTick > prevPaceExitTick ? frameEndTick - prevPaceExitTick : 0;
        u64 gpuStartTicks = firstGpuSubmitTick > prevPaceExitTick ? firstGpuSubmitTick - prevPaceExitTick : 0;
        prevFrameEndMs = (float)((double)frameEndTicks * 1000.0 / (double)SYSCLOCK_ARM11);
        prevFrameGpuStartMs = (float)((double)gpuStartTicks * 1000.0 / (double)SYSCLOCK_ARM11);
        hasPrevFrameEndMs = true;
        EnsureGxQueueRoom(6);
        C3D_FrameEnd(GX_CMDLIST_FLUSH);
        if (commandChecksum.enabled) {
            char listParts[96] = {0};
            size_t used = 0;
            unsigned count = commandChecksum.lists < 8 ? commandChecksum.lists : 8;
            for (unsigned i = 0; i < count; i++)
                used += snprintf(listParts + used, sizeof(listParts) - used, "%s%lu", i ? "/" : "",
                                 (unsigned long)commandChecksum.parts[i]);
            char detail[192];
            snprintf(detail, sizeof(detail), "frame=%u lists=%u words=%lu sum=%08lx parts=%s", commandChecksum.frame,
                     commandChecksum.lists, (unsigned long)commandChecksum.words, (unsigned long)commandChecksum.sum,
                     listParts);
            PortDiagEvent("cmdsum", detail);
            commandChecksum.frame++;
            commandChecksum.lists = 0;
            commandChecksum.words = 0;
            commandChecksum.sum = 2166136261u;
            memset(commandChecksum.parts, 0, sizeof(commandChecksum.parts));
        }
        PortCountersFramePresent(ending, PortCountersNow(), commandBytes, latched - latch);
        frameActive = false;
        topBound = false;
        topNeedsBeginClear = false;
        bottomWasBoundThisFrame = false;
        bottomPassActive = false;
        bottomScissorActive = false;
        stereoPhase = STEREO_PHASE_NONE;
        stereo3dReplayedThisFrame = false;
        stereoFarBufferUsedThisFrame = false;
        stereoReplaying = false;
        stereoFrameOverflows = 0;
        postActiveEye = -1;
        postActiveTarget = topTarget;
        postStereoWas2dRecording = false;
        mainContext.infinityDepth = false;
        PortStereoRecorderReset(stereo3dSlices);
        PortStereoRecorderReset(stereo2dSlices);
        mainContext.view.offscreenTarget = NULL;
        mainContext.view.offscreenWidth = 0;
        mainContext.view.offscreenHeight = 0;
        presentedFrames++;
        // Update rolling FPS estimate over each 250 ms elapsed window
        u64 fpsNow = svcGetSystemTick();
        if (!fpsWindowStart) {
            fpsWindowStart = fpsNow;
            fpsWindowFrames = 0;
        } else {
            fpsWindowFrames++;
            u64 elapsed = fpsNow - fpsWindowStart;
            if (elapsed >= SYSCLOCK_ARM11 / 4) {
                currentFps = (float)((double)fpsWindowFrames * (double)SYSCLOCK_ARM11 / (double)elapsed);
                fpsWindowStart = fpsNow;
                fpsWindowFrames = 0;
            }
        }
        if (presentedFrames == 1)
            PortDiagEvent("renderer", "frame presented");
#ifdef GTASA_3DS_RUN_REPORTS
        ReportCommandBuffer(mainContext);
#endif
    }
    return TRUE;
}

// Lazily allocate a square power-of-two RGBA8 VRAM render target for eligible shadow cameras
bool EnsureOffscreenTarget(RasterData *data, int width, int height)
{
    if (!data || !data->offscreenEligible)
        return false;
    if (data->offscreenTarget)
        return true;
    if (width < 8 || height < 8 || width != height || width > 256 || (width & (width - 1)) != 0)
        return false;
    if (farVerify.listPending)
        CollectFarList();
    NoteVramCameraCopyChange(data);
    C3D_RenderTarget *target = NULL;
    for (;;) {
        if (C3D_TexInitVRAM(&data->texture, (u16)width, (u16)height, GPU_RGBA8)) {
            C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(&data->texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            target = PortRenderTargetCreateFromTex(&data->texture, data->offscreenDepth ? 1 : 0);
            if (target)
                break;
            C3D_TexDelete(&data->texture);
            memset(&data->texture, 0, sizeof(data->texture));
            data->physAddress = 0;
            data->baseParam = 0;
        }
        if (!DemoteOneVramForTargetAlloc())
            return false;
    }
    SyncRasterTexCache(data);
    RwUInt32 colorBytes = (RwUInt32)width * (RwUInt32)height * 4u;
    RwUInt32 depthBytes = data->offscreenDepth ? (RwUInt32)width * (RwUInt32)height * 2u : 0u;
    data->offscreenTarget = target;
    data->offscreenBytes = colorBytes + depthBytes;
    data->levels = 1;
    data->gpuBytes = colorBytes;
    data->allocated = true;
    data->alpha = false;
    data->vram = true;
    data->cameraCopy = false;
    data->cameraCleared = false;
    PortMemoryRenderTargetAlloc(data->offscreenBytes);
    return true;
}

// Begin a citro3d frame once, clearing topTarget immediately unless starting an offscreen pass
bool EnsureFrameBegun(bool forTopTarget)
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return false;
    if (frameActive)
        return true;
    unsigned long long start = PortCountersNow();
    PaceFrame();
    unsigned long long synced = PortCountersNow();
    // Free retired offscreen and bloom targets before C3D_FrameBegin
    if (!PortVfxGetBloom() && !bloomUsedThisFrame && (bloomTargets[0] || bloomTargets[1]))
        ReleaseBloomTargets();
    DrainPendingRenderTargetDeletes();
    // Switch hardware 3D mode, top 2D output mode, and bottom-screen target ownership between frames
    ApplyStereoModeBeforeFrame();
    frameStereoActive = stereoState.active;
    ApplyBottomModeBeforeFrame();
    if (!topTarget)
        return false;
    u64 frameBeginStart = svcGetSystemTick();
    C3Di_RenderQueueWaitDone();
    u64 frameBeginDone = svcGetSystemTick();
    float lastGpuDrawMs = C3D_GetDrawingTime();
    if (hasPrevFrameEndMs) {
        u64 gpuWaitTicks = frameBeginDone > frameBeginStart ? frameBeginDone - frameBeginStart : 0;
        float gpuWaitMs = (float)((double)gpuWaitTicks * 1000.0 / (double)SYSCLOCK_ARM11);
        lastCompletedFrameMs = Port3dsStereoCompletedFrameMs(prevFrameActiveCpuMs, gpuWaitMs, prevFrameGpuStartMs,
                                                             prevFrameEndMs, lastGpuDrawMs);
        hasCompletedFrameTiming = true;
    }
    prevPaceExitTick = paceExitTick;
    firstGpuSubmitTick = 0;
    PortCountersFrameBegin(start, synced, PortCountersNow(), lastGpuDrawMs);
    PORT_RENDER_BEGIN(frameBegin, PORT_RENDER_FRAME_BEGIN);
    PortGpuReleaseFrameBegin();
    frameSerial++;
    unsigned long long queueWait = PortCountersNow();
    bool begun = C3D_FrameBegin(0);
    PortCountersRenderWait(queueWait);
    if (!begun) {
        PORT_RENDER_END(frameBegin);
        return false;
    }
    // Queue VRAM texture promotions right after C3D_FrameBegin so DMA copies run before draws.
    PORT_RENDER(PORT_RENDER_VRAM_TEXTURES, PromoteVramGameTextures());
    frameActive = true;
    bloomUsedThisFrame = false;
    bottomWasBoundThisFrame = false;
    PortStereoRecorderReset(stereo3dSlices);
    PortStereoRecorderReset(stereo2dSlices);
    stereoPhase = STEREO_PHASE_NONE;
    stereo3dReplayedThisFrame = false;
    stereoFarBufferUsedThisFrame = false;
    stereoReplaying = false;
    stereoReplayTicks = 0;
    stereoFrameOverflows = 0;
    postActiveEye = -1;
    postActiveTarget = topTarget;
    postStereoWas2dRecording = false;
    mainContext.infinityDepth = false;
    frameClearColor = BEGIN_CLEAR_COLOUR;
    PortStereoEyeParams(stereoState.slider, -1, PORT_STEREO_MAX_NDC_SHIFT, stereoConvergenceZ, &stereoLeftX,
                        &stereoLeftY);
    PortStereoEyeParams(stereoState.slider, 1, PORT_STEREO_MAX_NDC_SHIFT, stereoConvergenceZ, &stereoRightX,
                        &stereoRightY);
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    mainContext.objectValid = false;
    InvalidateNativeState(mainContext);
    BeginDirectFrame(mainContext);
    if (forTopTarget) {
        C3D_RenderTargetClear(topTarget, C3D_CLEAR_ALL, BEGIN_CLEAR_COLOUR, 0);
        topNeedsBeginClear = false;
    } else {
        topNeedsBeginClear = true;
    }
    UpdateIm2DProjection(mainContext);
    transientUsed = 0;
    frameMeshBytes = 0;
    memset(&mainContext.frameStats, 0, sizeof(mainContext.frameStats));
    memset(&mainContext.components, 0, sizeof(mainContext.components));
    debugDrawCount = 0;
    mainContext.colourFilter.pending = false;
    memset(&debugFilter, 0, sizeof(debugFilter));
    PORT_RENDER_END(frameBegin);
    return true;
}

RwBool CameraBegin(void *, void *cameraIn, RwInt32)
{
    if (!graphicsOpen || !gspHasGpuRight() || PortSuspendExiting())
        return FALSE;
    // Bind eligible backed offscreen shadow targets; unbacked camera textures skip rendering
    RwCamera *cam = (RwCamera *)cameraIn;
    RwRaster *camRaster = cam ? RwCameraGetRaster(cam) : NULL;
    if (camRaster && RwRasterGetType(camRaster) == rwRASTERTYPECAMERATEXTURE) {
        RasterData *data = GetRasterData(camRaster);
        if (!data || !data->offscreenEligible)
            return FALSE;
        if (!EnsureOffscreenTarget(data, camRaster->width, camRaster->height))
            return FALSE;
        if (!EnsureFrameBegun(false))
            return FALSE;
        CollectFarList();
        ExitDirect(mainContext);
        UnbindPedLightEnv(mainContext);
        if (stereoOutputActive && (stereo3dSlices.active || stereo2dSlices.active)) {
            if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0)
                FlushAndSplitFrame(4);
            stereo3dSlices.active = false;
            stereo2dSlices.active = false;
        }
        if (worldUniforms.stereoParams >= 0) {
            C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
            C3D_UpdateUniforms(GPU_VERTEX_SHADER);
        }
        C3D_FrameDrawOn(data->offscreenTarget);
        RecordHardwareScissorReset(mainContext);
        topBound = false;
        mainContext.view.offscreenTarget = data->offscreenTarget;
        mainContext.view.offscreenWidth = camRaster->width;
        mainContext.view.offscreenHeight = camRaster->height;
        mainContext.view.eyes = 1;
        SetupView(mainContext, cam);
        UpdateIm2DProjection(mainContext);
        return TRUE;
    }
    // Reuse bound topTarget without re-emitting framebuffer target commands mid-scene
    if (frameActive && topBound && !mainContext.view.offscreenTarget) {
        UpdateIm2DProjection(mainContext);
        if (cameraIn)
            SetupView(mainContext, (RwCamera *)cameraIn);
        return TRUE;
    }
    CollectFarList();
    // Return control to citro3d before switching active render target
    ExitDirect(mainContext);
    if (!EnsureFrameBegun(true))
        return FALSE;
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    if (topNeedsBeginClear) {
        EnsureGxQueueRoom(4);
        C3D_RenderTargetClear(topTarget, C3D_CLEAR_ALL, BEGIN_CLEAR_COLOUR, 0);
        frameClearColor = BEGIN_CLEAR_COLOUR;
        topNeedsBeginClear = false;
    }
    if (stereoOutputActive) {
        C3D_RenderTarget *target = ActiveTopTarget();
        float sx = 0.0f;
        float sy = 0.0f;
        if (postActiveEye == 1) {
            sx = stereoRightX;
            sy = stereoRightY;
        } else if (postActiveEye == 0 || stereoPhase != STEREO_PHASE_2D) {
            sx = stereoLeftX;
            sy = stereoLeftY;
        }
        // Pause stereo slice recording so target rebinding never replays onto right eye.
        bool saved3dActive = stereo3dSlices.active;
        bool saved2dActive = stereo2dSlices.active;
        stereo3dSlices.active = false;
        stereo2dSlices.active = false;
        BindStereoTargetPrefix(target, sx, sy, true);
        stereo3dSlices.active = saved3dActive;
        stereo2dSlices.active = saved2dActive;
        InvalidateStereoDrawState();
        topBound = true;
        UpdateIm2DProjection(mainContext);
        if (cameraIn)
            SetupView(mainContext, (RwCamera *)cameraIn);
        if (postActiveEye < 0) {
            if (stereoPhase == STEREO_PHASE_NONE)
                stereoPhase = STEREO_PHASE_3D;
            if (stereoPhase == STEREO_PHASE_3D)
                stereo3dSlices.active = true;
            else
                stereo2dSlices.active = true;
        }
        return TRUE;
    }
    C3D_FrameDrawOn(ActiveTopTarget());
    // Record that C3D_FrameDrawOn cleared the hardware scissor register
    RecordHardwareScissorReset(mainContext);
    // Apply diagnostic viewSide viewport scale after C3D_FrameDrawOn resets the full viewport
    ApplyViewSide();
    topBound = true;
    UpdateIm2DProjection(mainContext);
    if (cameraIn)
        SetupView(mainContext, (RwCamera *)cameraIn);
    return TRUE;
}

// Flush and split after an offscreen camera pass so subsequent passes sample updated texels
RwBool CameraEnd(void *, void *, RwInt32)
{
    if (!frameActive || !mainContext.view.offscreenTarget)
        return TRUE;
    FlushAndSplitFrame(4);
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    mainContext.view.valid = false;
    topBound = false;
    InvalidateNativeState(mainContext);
    mainContext.projectionProgram = PROGRAM_NONE;
    BindTexture(mainContext, 0, &whiteTexture);
    mainContext.native.texture = &whiteTexture;
    return TRUE;
}

RwBool CameraClear(void *cameraOut, void *colorIn, RwInt32 mode)
{
    if (RENDER_DEBUG && colorIn) {
        debugClearColor = *(RwRGBA *)colorIn;
        debugClearMode = mode;
    }
    if (!graphicsOpen || !gspHasGpuRight() || PortSuspendExiting())
        return FALSE;
    // Clear backed offscreen shadow targets while skipping unbacked camera-texture clears
    RwCamera *cam = (RwCamera *)cameraOut;
    RwRaster *camRaster = cam ? RwCameraGetRaster(cam) : NULL;
    if (camRaster && RwRasterGetType(camRaster) == rwRASTERTYPECAMERATEXTURE) {
        RasterData *data = GetRasterData(camRaster);
        if (!data || !data->offscreenEligible)
            return TRUE;
        if (!EnsureOffscreenTarget(data, camRaster->width, camRaster->height) || !EnsureFrameBegun(false))
            return FALSE;
        RwRGBA *color = (RwRGBA *)colorIn;
        RwUInt32 clearColor = color ? (((RwUInt32)color->red << 24) | ((RwUInt32)color->green << 16) |
                                       ((RwUInt32)color->blue << 8) | color->alpha)
                                    : 0;
        C3D_ClearBits bits = C3D_CLEAR_ALL;
        if (!(mode & rwCAMERACLEARIMAGE))
            bits = C3D_CLEAR_DEPTH;
        else if (!(mode & (rwCAMERACLEARZ | rwCAMERACLEARSTENCIL)))
            bits = C3D_CLEAR_COLOR;
        if (!data->offscreenDepth) {
            if (!(bits & C3D_CLEAR_COLOR))
                return TRUE;
            bits = C3D_CLEAR_COLOR;
        }
        bool hasPending = mainContext.direct.drawn || farVerify.recording || farVerify.listPending ||
                          mainContext.writer.open || PortGpuWords(mainContext.writer) > 0 ||
                          transientUsed != parts.flushed || (__C3D_Context.flags & BIT(1)) != 0;
        if (hasPending)
            FlushAndSplitFrame(4);
        else
            EnsureGxQueueRoom(4);
        C3D_RenderTargetClear(data->offscreenTarget, bits, clearColor, 0);
        topBound = false;
        return TRUE;
    }
    if (!frameActive)
        return FALSE;
    topNeedsBeginClear = false;
    FlushColourFilter(mainContext);
    bool hasPending = parts.count > 0 || mainContext.frameStats.draws > 0 || mainContext.direct.drawn ||
                      farVerify.recording || farVerify.listPending || mainContext.writer.open ||
                      PortGpuWords(mainContext.writer) > 0 || transientUsed != parts.flushed ||
                      (__C3D_Context.flags & BIT(1)) != 0;
    CollectFarList();
    FarBreak(FAR_BREAK_PART);
    ExitDirect(mainContext);
    // Detach ped light environment before splitting the frame for a mid-frame clear
    UnbindPedLightEnv(mainContext);
    mainContext.direct.drawn = false;
    // Require next CameraBegin to rebind topTarget after the frame split
    topBound = false;
    RwRGBA *color = (RwRGBA *)colorIn;
    RwUInt32 clearColor = color ? (((RwUInt32)color->red << 24) | ((RwUInt32)color->green << 16) |
                                   ((RwUInt32)color->blue << 8) | color->alpha)
                                : 0;
    C3D_ClearBits bits = C3D_CLEAR_ALL;
    if (!(mode & rwCAMERACLEARIMAGE))
        bits = C3D_CLEAR_DEPTH;
    else if (!(mode & (rwCAMERACLEARZ | rwCAMERACLEARSTENCIL)))
        bits = C3D_CLEAR_COLOR;
    if (hasPending) {
        PortSkinJobsJoinDrawn();
        FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
        parts.flushed = transientUsed;
        PortGpuFrameFlush();
        EnsureGxQueueRoom(4);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
    } else {
        EnsureGxQueueRoom(4);
    }
    C3D_RenderTargetClear(topTarget, bits, clearColor, 0);
    if (bits & C3D_CLEAR_COLOR) {
        frameClearColor = clearColor;
        if (stereoOutputActive && topTargetRight && stereoPhase == STEREO_PHASE_2D)
            C3D_RenderTargetClear(topTargetRight, C3D_CLEAR_COLOR, clearColor, 0);
    }
    return TRUE;
}

RwBool RGBToPixel(void *pixelOut, void *colourIn, RwInt32)
{
    const RwRGBA *colour = (const RwRGBA *)colourIn;
    *(RwUInt32 *)pixelOut = ((RwUInt32)colour->alpha << 24) | ((RwUInt32)colour->red << 16) |
                            ((RwUInt32)colour->green << 8) | colour->blue;
    return TRUE;
}

RwBool PixelToRGB(void *colourOut, void *pixelIn, RwInt32)
{
    RwUInt32 pixel = *(const RwUInt32 *)pixelIn;
    RwRGBA *colour = (RwRGBA *)colourOut;
    colour->alpha = (RwUInt8)(pixel >> 24);
    colour->red = (RwUInt8)(pixel >> 16);
    colour->green = (RwUInt8)(pixel >> 8);
    colour->blue = (RwUInt8)pixel;
    return TRUE;
}

RwBool ImageFindRasterFormat(void *rasterOut, void *imageIn, RwInt32 flags)
{
    RwRaster *raster = (RwRaster *)rasterOut;
    RwImage *image = (RwImage *)imageIn;
    raster->width = image->width;
    raster->height = image->height;
    raster->depth = 32;
    raster->cType = (RwUInt8)(flags & rwRASTERTYPEMASK);
    raster->cFormat = (RwUInt8)(rwRASTERFORMAT8888 >> 8);
    return TRUE;
}

RwBool RasterSetImage(void *rasterIn, void *imageIn, RwInt32)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    RwImage *image = (RwImage *)imageIn;
    if (!image || !image->cpPixels || image->width != raster->width || image->height != raster->height)
        return FALSE;
    RwUInt8 *locked = RwRasterLock(raster, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
    if (!locked)
        return FALSE;
    for (RwInt32 y = 0; y < image->height; y++) {
        for (RwInt32 x = 0; x < image->width; x++) {
            const RwUInt8 *source = image->cpPixels + y * image->stride;
            RwUInt8 *dest = locked + (y * image->width + x) * 4;
            if (image->depth == 32) {
                memcpy(dest, source + x * 4, 4);
            } else if (image->depth == 24) {
                dest[0] = source[x * 3];
                dest[1] = source[x * 3 + 1];
                dest[2] = source[x * 3 + 2];
                dest[3] = 255;
            } else if ((image->depth == 8 || image->depth == 4) && image->palette) {
                RwUInt8 index = image->depth == 8 ? source[x] : (source[x / 2] >> ((x & 1) * 4)) & 15;
                const RwRGBA *color = &image->palette[index];
                dest[0] = color->blue;
                dest[1] = color->green;
                dest[2] = color->red;
                dest[3] = color->alpha;
            } else {
                RwRasterUnlock(raster);
                return FALSE;
            }
        }
    }
    RwRasterUnlock(raster);
    return TRUE;
}

RwBool TextureSetRaster(void *textureIn, void *rasterIn, RwInt32)
{
    if (farVerify.recording || farVerify.recordingPaused || farVerify.listPending)
        PortRenderCollectFarList();
    ((RwTexture *)textureIn)->raster = (RwRaster *)rasterIn;
    return TRUE;
}

RwBool GetMipLevels(void *countOut, void *rasterIn, RwInt32)
{
    RasterData *data = GetRasterData((RwRaster *)rasterIn);
    *(RwInt32 *)countOut = data ? (RwInt32)data->levels : 1;
    return TRUE;
}

RwBool SubRaster(void *subIn, void *parentIn, RwInt32)
{
    RwRaster *sub = (RwRaster *)subIn;
    sub->parent = ((RwRaster *)parentIn)->parent;
    return TRUE;
}

void InitialRenderState()
{
    memset(&mainContext.state, 0, sizeof(mainContext.state));
    mainContext.state.addressU = mainContext.state.addressV = rwTEXTUREADDRESSWRAP;
    mainContext.state.filter = rwFILTERLINEAR;
    mainContext.state.sourceBlend = rwBLENDSRCALPHA;
    mainContext.state.destBlend = rwBLENDINVSRCALPHA;
    mainContext.state.shadeMode = rwSHADEMODEGOURAUD;
    mainContext.state.cullMode = rwCULLMODECULLBACK;
    mainContext.state.alphaFunction = rwALPHATESTFUNCTIONGREATER;
    mainContext.state.fogType = rwFOGTYPELINEAR;
    mainContext.state.stencilFunction = rwSTENCILFUNCTIONALWAYS;
    mainContext.state.stencilFail = mainContext.state.stencilZFail = mainContext.state.stencilPass =
        rwSTENCILOPERATIONKEEP;
    mainContext.state.stencilMask = mainContext.state.stencilWriteMask = 0xffffffff;
    mainContext.state.colorWriteMask = GPU_WRITE_COLOR;
    mainContext.state.depthTest = true;
    mainContext.state.depthWrite = true;
    mainContext.stateDirty = STATE_DIRTY_ALL;
}

RwBool Standards(void *out, RwInt32 count)
{
    RwStandardFunc *functions = (RwStandardFunc *)out;
    for (RwInt32 i = 0; i < count; i++)
        functions[i] = NullTrue;
    struct {
        int id;
        RwStandardFunc function;
    } table[] = {
        {rwSTANDARDCAMERABEGINUPDATE, CameraBegin},
        {rwSTANDARDCAMERAENDUPDATE, CameraEnd},
        {rwSTANDARDCAMERACLEAR, CameraClear},
        {rwSTANDARDRASTERCREATE, RasterCreate},
        {rwSTANDARDRASTERDESTROY, RasterDestroy},
        {rwSTANDARDRASTERLOCK, RasterLock},
        {rwSTANDARDRASTERUNLOCK, RasterUnlock},
        {rwSTANDARDRASTERLOCKPALETTE, RasterLockPalette},
        {rwSTANDARDRASTERUNLOCKPALETTE, RasterUnlockPalette},
        {rwSTANDARDRASTERRENDERFAST, RasterRenderFast},
        {rwSTANDARDRASTERSHOWRASTER, RasterShow},
        {rwSTANDARDRGBTOPIXEL, RGBToPixel},
        {rwSTANDARDPIXELTORGB, PixelToRGB},
        {rwSTANDARDIMAGEFINDRASTERFORMAT, ImageFindRasterFormat},
        {rwSTANDARDRASTERSETIMAGE, RasterSetImage},
        {rwSTANDARDTEXTURESETRASTER, TextureSetRaster},
        {rwSTANDARDRASTERGETMIPLEVELS, GetMipLevels},
        {rwSTANDARDRASTERSUBRASTER, SubRaster},
        {rwSTANDARDNATIVETEXTUREREAD, NativeTextureRead},
        {rwSTANDARDNATIVETEXTUREGETSIZE, NativeTextureGetSize},
    };
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++)
        if (table[i].id < count)
            functions[table[i].id] = table[i].function;
    return TRUE;
}

RwBool System(RwInt32 request, void *out, void *, RwInt32 in)
{
    switch (request) {
    case rwDEVICESYSTEMREGISTER:
        *(RwDevice *)out = *_rwDeviceGetHandle();
        return TRUE;
    case rwDEVICESYSTEMOPEN:
        InitialRenderState();
        return InitializeGraphics();
    case rwDEVICESYSTEMCLOSE:
        ShutdownGraphics();
        return TRUE;
    case rwDEVICESYSTEMGETNUMMODES:
        *(RwInt32 *)out = 1;
        return TRUE;
    case rwDEVICESYSTEMGETMODEINFO:
        if (in != 0)
            return FALSE;
        ((RwVideoMode *)out)->width = DISPLAY_WIDTH;
        ((RwVideoMode *)out)->height = DISPLAY_HEIGHT;
        ((RwVideoMode *)out)->depth = 32;
        ((RwVideoMode *)out)->flags = rwVIDEOMODEEXCLUSIVE;
        ((RwVideoMode *)out)->refRate = 60;
        ((RwVideoMode *)out)->format = rwRASTERFORMAT8888;
        return TRUE;
    case rwDEVICESYSTEMUSEMODE:
        return in == 0;
    case rwDEVICESYSTEMGETMODE:
        *(RwInt32 *)out = 0;
        return TRUE;
    case rwDEVICESYSTEMSTANDARDS:
        return Standards(out, in);
    case rwDEVICESYSTEMGETNUMSUBSYSTEMS:
        *(RwInt32 *)out = 1;
        return TRUE;
    case rwDEVICESYSTEMGETSUBSYSTEMINFO:
        if (in != 0)
            return FALSE;
        strcpy(((RwSubSystemInfo *)out)->name, "citro3d PICA200");
        return TRUE;
    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM:
        *(RwInt32 *)out = 0;
        return TRUE;
    case rwDEVICESYSTEMSETSUBSYSTEM:
        return in == 0;
    case rwDEVICESYSTEMGETTEXMEMSIZE:
        *(RwInt32 *)out = 16 << 20;
        return TRUE;
    case rwDEVICESYSTEMGETMAXTEXTURESIZE:
        *(RwInt32 *)out = MAX_TEXTURE_SIZE;
        return TRUE;
    case rwDEVICESYSTEMGETID:
        *(RwUInt16 *)out = rwDEVICE_NULL;
        return TRUE;
    case rwDEVICESYSTEMSTART:
    case rwDEVICESYSTEMSTOP:
    case rwDEVICESYSTEMFINALIZESTART:
    case rwDEVICESYSTEMINITIATESTOP:
    case rwDEVICESYSTEMFOCUS:
        return TRUE;
    default:
        return FALSE;
    }
}

}  // namespace

namespace Render3ds {

RwInt32 rasterPluginOffset = -1;
RasterData *rasterDataHead;
C3D_RenderTarget *topTarget;
// Right-eye render target sharing depth and stencil with topTarget
C3D_RenderTarget *topTargetRight;
int activeTop2DMode = PORT_TOP_2D_NORMAL;
int topTargetWidth = DISPLAY_HEIGHT;
int topTargetHeight = DISPLAY_WIDTH;
bool bottomPassActive;
bool bottomScissorActive;
u32 bottomScissorLeft;
u32 bottomScissorTop;
u32 bottomScissorRight;
u32 bottomScissorBottom;
bool stereoOutputActive;
StereoPhase stereoPhase = STEREO_PHASE_NONE;
PortStereoRecorder stereo3dSlices;
PortStereoRecorder stereo2dSlices;
bool stereo3dReplayedThisFrame;
bool stereoFarBufferUsedThisFrame;
bool stereoReplaying;
float stereoLeftX;
float stereoLeftY;
float stereoRightX;
float stereoRightY;
bool graphicsOpen;
bool frameActive;
// Tracks whether topTarget is currently bound in the active citro3d frame
bool topBound;
unsigned presentedFrames;
u64 firstGpuSubmitTick;

// Render targets must only be deleted outside an active citro3d frame
void FreeRenderTargetNow(C3D_RenderTarget *target, void *colorVram, size_t rtBytes)
{
    if (target)
        C3D_RenderTargetDelete(target);
    if (colorVram)
        vramFree(colorVram);
    if (rtBytes)
        PortMemoryRenderTargetFree(rtBytes);
}

void QueueRenderTargetDelete(C3D_RenderTarget *target, void *colorVram, size_t rtBytes)
{
    if (!target && !colorVram)
        return;
    if (!frameActive && graphicsOpen) {
        FreeRenderTargetNow(target, colorVram, rtBytes);
        return;
    }
    if (pendingRtDeleteCount < MAX_PENDING_RT_DELETES) {
        PendingRenderTargetDelete &entry = pendingRtDeletes[pendingRtDeleteCount++];
        entry.target = target;
        entry.colorVram = colorVram;
        entry.rtBytes = rtBytes;
        return;
    }
    PortDiagFailure("rt release queue", NULL, 0);
}

void WaitGxQueueIdle()
{
    DrainGxQueueNow();
}

// Detach a raster before freeing its storage so no unit holds dangling pointers:
// - clears RW state texture references and rebinds texture units 0 and 2 to white
void ForgetBoundRaster(RenderContext &c, RwRaster *raster, RasterData *data)
{
    RwRaster *bound = c.state.texture;
    while (bound) {
        if (bound == raster) {
            c.state.texture = NULL;
            break;
        }
        if (!bound->parent || bound->parent == bound)
            break;
        bound = bound->parent;
    }
    if (data && (c.native.texture == &data->texture || c.direct.unitTexture[0] == &data->texture)) {
        C3D_TexBind(0, &whiteTexture);
        if (c.direct.active)
            EmitTexture(c, 0, &whiteTexture);
        c.native.texture = &whiteTexture;
        c.native.textureValid = false;
        c.direct.unitTexture[0] = &whiteTexture;
    }
    if (data && (c.passTexture == &data->texture || c.direct.unitTexture[2] == &data->texture)) {
        C3D_TexBind(2, &whiteTexture);
        if (c.direct.active)
            EmitTexture(c, 2, &whiteTexture);
        c.passTexture = NULL;
        c.passTextureValid = false;
        c.direct.unitTexture[2] = &whiteTexture;
    }
}

void EnsureGxQueueRoom(int margin)
{
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + margin > queue->maxEntries)
        DrainGxQueueNow();
}

void BindStereoTargetPrefix(C3D_RenderTarget *target, float stereoX, float stereoY, bool splitPrefix)
{
    C3D_FrameDrawOn(target);
    RecordHardwareScissorReset(mainContext);
    ApplyViewSide();
    if (worldUniforms.stereoParams >= 0) {
        float packed[4];
        PortStereoPackUniform(stereoX, stereoY, packed);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, packed[0], packed[1], packed[2], packed[3]);
    }
    C3D_TexBind(1, &fogRamp);
    // Flush target framebuffer, viewport, scissor, and stereo uniform before recording or replaying
    C3Di_UpdateContext();
    if (splitPrefix) {
        if (!stereoReplaying) {
            PortSkinJobsJoinDrawn();
            if (transientUsed > parts.flushed) {
                FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
                parts.flushed = transientUsed;
            }
        }
        EnsureGxQueueRoom(4);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
    }
}

void InvalidateStereoDrawState()
{
    InvalidateFarState(mainContext);
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
}

void FlushAndSplitFrame(int queueMargin)
{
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
    EnsureGxQueueRoom(queueMargin);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
}

}  // namespace Render3ds

void PortGpuSetExplicitFlush(bool explicitOnly)
{
    explicitFlush = explicitOnly;
    PortCountersSetExplicitFlush(explicitOnly);
}

void PortGpuFlush(const void *data, size_t bytes)
{
    if (!data || !bytes)
        return;
    unsigned long long start = PortCountersNow();
    GSPGPU_FlushDataCache(data, bytes);
    PortCountersGpuFlush(start);
}

void PortGpuFrameFlush()
{
    if (explicitFlush)
        return;
    unsigned long long start = PortCountersNow();
    FlushLinearHeap();
    PortCountersGpuBlanket(start);
}

RwBool PortRenderRegisterPlugins(void)
{
    rasterPluginOffset = RwRasterRegisterPlugin(sizeof(RasterData), rwID_DEVICEMODULE, NULL, NULL, NULL);
    return rasterPluginOffset >= 0;
}

#ifdef GTASA_3DS_RUN_REPORTS
void PortRenderLinearSnap(const char *label)
{
    char detail[192];
    size_t used = (size_t)snprintf(detail, sizeof(detail), "label=%s ", label);
    if (used < sizeof(detail))
        FormatLinear(detail + used, sizeof(detail) - used);
    PortDiagReport("renderer linear snap", detail);
}
#endif

extern "C" RwDevice *_rwDeviceGetHandle(void)
{
    static RwDevice device = {
        1.0f, System, 0.0f, 1.0f, SetRenderState, GetRenderState, Im2DLine, Im2DTriangle,
        Im2DPrimitive, Im2DIndexedPrimitive, NULL, NULL, NULL, NULL,
    };
    return &device;
}

// Return scheduled vertical-blank deadline in microseconds matching the PortStreamUs clock domain
unsigned int PortStreamSlotDeadlineUs()
{
    if (!framePaced || !blankAnchored)
        return 0;
    return (unsigned int)((u64)SlotDeadlineTick() / (SYSCLOCK_ARM11 / 1000000)) | 1;
}

unsigned int PortStreamPaceUs()
{
    return (unsigned int)(paceEnteredTick / (SYSCLOCK_ARM11 / 1000000));
}

// Apply vertical-blank pacing for 60 Hz fades, scripted 60 FPS, or 20/30 FPS limits.
static void ApplyFrameLimitPacing()
{
    u32 nextVBlanks = (gameplayFrameLimit == 60 || titleFramePacing)
                          ? 1u
                          : (u32)Port3dsFrameLimitVBlanks(gameplayFrameLimit, titleFramePacing);
    if (nextVBlanks != frameVBlanks)
        Port3dsStereoPacingReset(stereoPacingState, nextVBlanks);
    frameVBlanks = nextVBlanks;
}

// Switch between 60 Hz title pacing and the selected gameplay vertical-blank cadence.
void PortTitleFramePacing(bool title)
{
    titleFramePacing = title;
    ApplyFrameLimitPacing();
}

// Set the gameplay frame cap in FPS and refresh the active VBlank interval.
void PortRenderSetFrameLimit(int limit)
{
    gameplayFrameLimit = limit == 60 ? 60 : Port3dsSanitizeFrameLimit(limit);
    ApplyFrameLimitPacing();
}

float PortRenderGetFps()
{
    return currentFps;
}

void PortRenderSetStereoEnabled(bool enabled)
{
    bool changed = stereoHostEnabled != enabled;
    stereoHostEnabled = enabled;
#ifdef GTASA_3DS_TEST_HARNESS
    if (!stereoOverrideActive)
#endif
        PortStereoSetEnabled(stereoState, stereoHostEnabled);
    if (changed && graphicsOpen) {
        char stereoDetail[96];
        snprintf(stereoDetail, sizeof(stereoDetail), "toggle: enabled=%d slider=%.3f active=%d",
                 stereoHostEnabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
        PortDiagEvent("stereo", stereoDetail);
    }
}

bool PortRenderStereoActive()
{
    return frameActive ? frameStereoActive : stereoState.active;
}

float PortRenderStereoSlider()
{
    return stereoState.slider;
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderSetStereoOverride(bool active, bool enabled, float slider)
{
    stereoOverrideActive = active;
    stereoOverrideEnabled = enabled;
    stereoOverrideSlider = PortStereoClampSlider(slider);
}
#endif

unsigned PortRenderStereoReplayUs()
{
    return stereoLastReplayUs;
}

unsigned PortRenderStereoSliceCount()
{
    return stereoLastSliceCount;
}

unsigned PortRenderStereoOverflowCount()
{
    return (unsigned)stereoOverflowCount;
}

void PortRenderSetStereoContext(bool inInterior, bool closeAim)
{
    stereoConvergenceZ = PortStereoConvergenceForContext(inInterior, closeAim);
}

void PortRenderSetInfinityDepth(bool enabled)
{
    mainContext.infinityDepth = enabled;
}

bool PortRenderInfinityDepth()
{
    return mainContext.infinityDepth;
}

void PortRenderEnd3D()
{
    if (!frameActive || !stereoOutputActive || stereoPhase != STEREO_PHASE_3D || stereo3dReplayedThisFrame)
        return;
    unsigned long long replayStart = PortCountersNow();
    CollectFarList();
    FarBreak(FAR_BREAK_PART);
    FlushColourFilter(mainContext);
    ExitDirect(mainContext);
    UnbindPedLightEnv(mainContext);
    PortSkinJobsJoinDrawn();
    FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
    parts.flushed = transientUsed;
    PortGpuFrameFlush();
    if (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0) {
        EnsureGxQueueRoom(4);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
    }
    stereo3dSlices.active = false;
    stereo3dReplayedThisFrame = true;
    ReplayRecordedSlices(stereo3dSlices, topTargetRight, stereoRightX, stereoRightY, true, frameClearColor);
    stereoFarBufferUsedThisFrame = false;
    BindStereoTargetPrefix(topTarget, 0.0f, 0.0f, true);
    InvalidateStereo2DState();
    topBound = true;
    stereoPhase = STEREO_PHASE_2D;
    stereo2dSlices.active = true;
    stereoReplayTicks += PortCountersNow() - replayStart;
}

bool PortRenderReleaseDeferred()
{
    if (frameActive)
        return false;
    return ReleaseDeferred();
}

void PortRenderSetBottomMode(bool gpuOutput, bool diagConsole)
{
    bottomDesired = gpuOutput;
#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
    bottomDiagDesired = !gpuOutput && diagConsole;
#else
    (void)diagConsole;
    bottomDiagDesired = false;
#endif
}

bool PortRenderBottomActive()
{
    return bottomOutputActive;
}

bool PortRenderBottomReady()
{
    return graphicsOpen && frameActive && bottomTarget && bottomOutputActive;
}

bool PortRenderBeginBottom()
{
    if (!PortRenderBottomReady() || bottomPassActive)
        return false;
    PortCountersBottomDrawn();

    // Flush queued top-screen 2D draws into their active stereo recorder first
    FlushAndSplitFrame(4);

    savedBottomScreenWidth = RsGlobal.screenWidth;
    savedBottomScreenHeight = RsGlobal.screenHeight;
    savedBottomStereo3dActive = stereo3dSlices.active;
    savedBottomStereo2dActive = stereo2dSlices.active;
    savedBottomRenderState = mainContext.state;

    // Pause stereo recording so lower-screen draws never replay onto top right eye
    stereo3dSlices.active = false;
    stereo2dSlices.active = false;

    bottomPassActive = true;
    bottomWasBoundThisFrame = true;
    bottomScissorActive = false;

    C3D_FrameDrawOn(bottomTarget);
    // Pack RGB565 clear colour (#10100E -> 0x1081) because citro3d forwards it raw to GX_MemoryFill.
    const u32 bottomClear565 = ((0x10u >> 3) << 11) | ((0x10u >> 2) << 5) | (0x0eu >> 3);
    C3D_RenderTargetClear(bottomTarget, C3D_CLEAR_COLOR, (bottomClear565 << 16) | bottomClear565, 0);
    C3D_SetViewport(0, 0, 240, 320);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    topBound = false;

    if (worldUniforms.stereoParams >= 0) {
        C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
        C3D_UpdateUniforms(GPU_VERTEX_SHADER);
    }

    RsGlobal.screenWidth = 320;
    RsGlobal.screenHeight = 240;

    InvalidateNativeState(mainContext);
    im2dProjectionOffscreen = false;
    im2dProjectionLeft = -1.0f;
    im2dProjectionRight = -1.0f;
    mainContext.projectionProgram = PROGRAM_NONE;
    mainContext.activeProgram = PROGRAM_NONE;
    RecordHardwareScissorReset(mainContext);
    mainContext.colourFilter.pending = false;

    mainContext.state.depthTest = false;
    mainContext.state.depthWrite = false;
    mainContext.state.cullMode = rwCULLMODECULLNONE;
    mainContext.state.vertexAlpha = true;
    mainContext.state.sourceBlend = rwBLENDSRCALPHA;
    mainContext.state.destBlend = rwBLENDINVSRCALPHA;
    mainContext.state.texture = NULL;
    mainContext.state.addressU = rwTEXTUREADDRESSCLAMP;
    mainContext.state.addressV = rwTEXTUREADDRESSCLAMP;
    mainContext.state.filter = rwFILTERLINEAR;
    mainContext.state.fog = false;
    mainContext.state.stencil = false;
    mainContext.state.alphaFunction = rwALPHATESTFUNCTIONGREATER;
    mainContext.state.alphaReference = 0;
    mainContext.state.colorWriteMask = GPU_WRITE_COLOR;
    mainContext.stateDirty = STATE_DIRTY_ALL;

    BindTexture(mainContext, 0, &whiteTexture);
    UpdateIm2DProjection(mainContext);
    UpdateIm2DDepthParams(mainContext);
    return true;
}

void PortRenderEndBottom()
{
    if (!bottomPassActive)
        return;

    FlushAndSplitFrame(4);

    RsGlobal.screenWidth = savedBottomScreenWidth;
    RsGlobal.screenHeight = savedBottomScreenHeight;

    bottomPassActive = false;
    bottomScissorActive = false;

    im2dProjectionOffscreen = false;
    im2dProjectionLeft = -1.0f;
    im2dProjectionRight = -1.0f;
    mainContext.projectionProgram = PROGRAM_NONE;
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.state = savedBottomRenderState;
    mainContext.stateDirty = STATE_DIRTY_ALL;
    InvalidateNativeState(mainContext);

    if (topTarget && !mainContext.view.offscreenTarget) {
        if (stereoOutputActive && (savedBottomStereo3dActive || savedBottomStereo2dActive)) {
            float sx = savedBottomStereo3dActive ? stereoLeftX : 0.0f;
            float sy = savedBottomStereo3dActive ? stereoLeftY : 0.0f;
            BindTexture(mainContext, 0, &whiteTexture);
            BindStereoTargetPrefix(topTarget, sx, sy, true);
            InvalidateStereoDrawState();
            mainContext.native.texture = &whiteTexture;
            topBound = true;
        } else {
            C3D_FrameDrawOn(topTarget);
            RecordHardwareScissorReset(mainContext);
            ApplyViewSide();
            BindTexture(mainContext, 0, &whiteTexture);
            mainContext.native.texture = &whiteTexture;
            topBound = false;
        }
    } else {
        topBound = false;
    }

    stereo3dSlices.active = savedBottomStereo3dActive;
    stereo2dSlices.active = savedBottomStereo2dActive;
}

void PortRenderSetBottomScissor(int x0, int y0, int x1, int y1)
{
    if (!bottomPassActive)
        return;

    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > 320)
        x1 = 320;
    if (y1 > 240)
        y1 = 240;
    if (x1 <= x0 || y1 <= y0) {
        bottomScissorLeft = 0;
        bottomScissorTop = 0;
        bottomScissorRight = 0;
        bottomScissorBottom = 0;
    } else {
        // Convert bottom LCD coordinates to rotated PICA framebuffer scissor bounds.
        bottomScissorLeft = (u32)(240 - y1);
        bottomScissorTop = (u32)(320 - x1);
        bottomScissorRight = (u32)(240 - y0);
        bottomScissorBottom = (u32)(320 - x0);
    }
    bottomScissorActive = true;
    mainContext.native.scissorValid = false;
    ApplyScissor(mainContext, true);
}

void PortRenderClearBottomScissor()
{
    if (!bottomPassActive)
        return;
    bottomScissorActive = false;
    mainContext.native.scissorValid = false;
    ApplyScissor(mainContext, false);
}

#ifdef GTASA_3DS_TEST_HARNESS
bool PortRenderCopyBottomFrame(void *out, size_t outBytes, int *fbWidth, int *fbHeight)
{
    if (!out || !graphicsOpen || frameActive || !gspHasGpuRight() || PortSuspendExiting())
        return false;
    // Let the pending transfer and buffer swap finish before reading back.
    DrainGxQueueNow();
    u16 fbW = 0;
    u16 fbH = 0;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &fbW, &fbH);
    const size_t bytes = (size_t)fbW * fbH * 2u;
    if (!fb || gfxGetScreenFormat(GFX_BOTTOM) != GSP_RGB565_OES || bytes > outBytes)
        return false;
    // Only a buffer the GPU wrote can differ from the CPU's cached copy.
    if (bottomOutputActive)
        GSPGPU_InvalidateDataCache(fb, (u32)bytes);
    memcpy(out, fb, bytes);
    *fbWidth = fbW;
    *fbHeight = fbH;
    return true;
}
#endif

int PortRenderPhysical2DWidth()
{
    return bottomPassActive ? 320 : PortTop2DTargetHeight(activeTop2DMode);
}

bool PortRenderIsBottomPass()
{
    return bottomPassActive;
}

// Quiesce GPU frames, GX queue, display latches, and wide mode before suspend.
void PortRenderSuspend(bool isHomeSuspend)
{
    if (!graphicsOpen || !gspHasGpuRight() || PortSuspendExiting())
        return;
    if (frameActive) {
        if (bottomPassActive)
            PortRenderEndBottom();
        if (farVerify.listPending)
            CollectFarList();
        if (farVerify.recording)
            FarBreak(FAR_BREAK_PART);
        if (farVerify.listActive)
            FlushFarList();
        PortSkinJobsEnd();
        mainContext.colourFilter.pending = false;
        ExitDirect(mainContext);
        UnbindPedLightEnv(mainContext);
        if (transientUsed > parts.flushed) {
            FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
            parts.flushed = transientUsed;
        }
        PortGpuFrameFlush();
        bool hadSlices = parts.count || bottomWasBoundThisFrame ||
                         (stereoOutputActive && (stereo3dSlices.count > 0 || stereo2dSlices.count > 0));
        if (hadSlices && gxCmdQueueWait(&__C3D_Context.gxQueue, 0))
            gxCmdQueueStop(&__C3D_Context.gxQueue);
        EnsureGxQueueRoom(6);
        C3D_FrameEnd(GX_CMDLIST_FLUSH);
        frameActive = false;
        topBound = false;
        topNeedsBeginClear = false;
        bottomWasBoundThisFrame = false;
        bottomPassActive = false;
        bottomScissorActive = false;
        stereoPhase = STEREO_PHASE_NONE;
        stereo3dReplayedThisFrame = false;
        stereoFarBufferUsedThisFrame = false;
        stereoReplaying = false;
        stereoFrameOverflows = 0;
        postActiveEye = -1;
        postActiveTarget = topTarget;
        postStereoWas2dRecording = false;
        mainContext.infinityDepth = false;
        PortStereoRecorderReset(stereo3dSlices);
        PortStereoRecorderReset(stereo2dSlices);
        mainContext.view.offscreenTarget = NULL;
        mainContext.view.offscreenWidth = 0;
        mainContext.view.offscreenHeight = 0;
    } else {
        if (farVerify.listPending) {
            unsigned long long waited = 0;
            PortSkinJobsFarJoin(&waited);
            farVerify.listPending = false;
        }
        farVerify.recording = false;
        farVerify.listActive = false;
        farVerify.projectionDirty = false;
        PortSkinJobsEnd();
    }
    DrainGxQueueTimeout(500000000LL);
    WaitPresentLatched();
    for (int i = 0; i < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_BOTTOM); i++)
        gspWaitForVBlank1();
    if (isHomeSuspend && gfxIsWide()) {
        // Switch wide output back to 400x240 before HOME capture imports display info.
        u16 wideW = 0;
        u16 wideH = 0;
        u8 *wideFb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &wideW, &wideH);
        C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_LEFT, 0);
        wideSuspended = true;
        gfxSetWide(false);
        u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
        if (fb) {
            const u32 colBytes = (u32)(DISPLAY_HEIGHT * 3);
            const u32 fbBytes = (u32)(DISPLAY_WIDTH * colBytes);
            if (wideFb && wideW == DISPLAY_HEIGHT && wideH == DISPLAY_WIDTH * 2) {
                GSPGPU_InvalidateDataCache(wideFb, (u32)wideW * (u32)wideH * 3u);
                for (u32 col = 0; col < (u32)DISPLAY_WIDTH; col++)
                    memmove(fb + col * colBytes, wideFb + (col * 2u) * colBytes, colBytes);
            } else {
                memset(fb, 0, fbBytes);
            }
            GSPGPU_FlushDataCache(fb, fbBytes);
        }
        gfxScreenSwapBuffers(GFX_TOP, false);
        WaitPresentLatched();
    }
}

// Restore wide mode, shadow GPU caches, and frame-pacing anchors after suspend.
void PortRenderOnResumeFrame()
{
    if (!graphicsOpen || !gspHasGpuRight())
        return;
    if (wideSuspended) {
        wideSuspended = false;
        if (!frameActive && activeTop2DMode == PORT_TOP_2D_WIDE_800 && !gfxIsWide()) {
            if (topTarget) {
                gfxSetWide(true);
                if (gfxIsWide())
                    C3D_RenderTargetSetOutput(topTarget, GFX_TOP, GFX_LEFT, PortTop2DTransferFlags(activeTop2DMode));
                else
                    ApplyStereoModeBeforeFrame();
            } else {
                ApplyStereoModeBeforeFrame();
            }
        }
    }
    InvalidateFarState(mainContext);
    if (worldUniforms.stereoParams >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
    im2dProjectionOffscreen = false;
    im2dProjectionLeft = -1.0f;
    im2dProjectionRight = -1.0f;
    topBound = false;
    if (fogRamp.data)
        C3D_TexBind(1, &fogRamp);
    framePaced = false;
    blankAnchored = false;
    hasPrevFrameEndMs = false;
    hasCompletedFrameTiming = false;
    fpsWindowStart = 0;
    fpsWindowFrames = 0;
    Port3dsStereoPacingReset(stereoPacingState, frameVBlanks);
    PortBottomUiMarkDirty();
}

extern "C" Result __wrap_GX_ProcessCommandList(u32 *buffer, u32 size, u8 flags)
{
    if (stereoOutputActive && !stereoReplaying && buffer && size >= sizeof(u32)) {
        u32 words = size / sizeof(u32);
        if (stereo3dSlices.active && !PortStereoRecorderAdd(stereo3dSlices, buffer, words)) {
            stereoOverflowCount++;
            stereoFrameOverflows++;
        } else if (stereo2dSlices.active && !PortStereoRecorderAdd(stereo2dSlices, buffer, words)) {
            stereoOverflowCount++;
            stereoFrameOverflows++;
        }
    }
    if (commandChecksum.enabled && !stereoReplaying) {
        u32 words = size / sizeof(u32);
        for (u32 i = 0; i < words; i++)
            commandChecksum.sum = (commandChecksum.sum ^ buffer[i]) * 16777619u;
        commandChecksum.words += words;
        if (commandChecksum.lists < 8)
            commandChecksum.parts[commandChecksum.lists] = words;
        commandChecksum.lists++;
    }
    return __real_GX_ProcessCommandList(buffer, size, flags);
}
