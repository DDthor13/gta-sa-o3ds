// Console rules the emulator does not enforce:
// - shaders write each output once, whole
// - FlushForGpu before the GPU reads a buffer
// - BindTexture never binds NULL on any unit
#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"
#include "bottom_ui_3ds.h"
#include "camera_copy_3ds.h"
#include "command_parts_3ds.h"
#include "counters_3ds.h"
#include "ctru_abi_3ds.h"
#include "decoded_tex_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "draw_passes_3ds.h"
#include "dxt_3ds.h"
#include "far_records_3ds.h"
#include "frame_limit_3ds.h"
#include "fx_fill_3ds.h"
#include "gamma_3ds.h"
#include "gpu_release_3ds.h"
#include "gpu_writer_3ds.h"
#include "im2d_prim_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "pipeline_3ds.h"
#include "raster_texels_3ds.h"
#include "render_3ds.h"
#include "render_stage_3ds.h"
#include "skin_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_palette_3ds.h"
#include "stereo_state_3ds.h"
#include "stream_counters_3ds.h"
#include "suspend_3ds.h"
#include "texcache.h"
#include "texcache_reader_3ds.h"
#include "vertex_path_3ds.h"
#include "vfx_settings_3ds.h"
#include "view_aspect_3ds.h"
#include "vram_tex_cache_3ds.h"
#include "wide_aa_3ds.h"
#include "world_layout_3ds.h"
#include "visibility_3ds.h"
#include "skeleton/skeleton.h"

extern "C" {
#include "shaders_shbin.h"
#include "skin_shaders_shbin.h"
RwDevice *_rwDeviceGetHandle(void);
// citro3d internal: waits for submitted GPU work
void C3Di_RenderQueueWaitDone(void);
// citro3d internal: pending state to commands
void C3Di_UpdateContext(void);
Result __real_GX_ProcessCommandList(u32 *buffer, u32 size, u8 flags);
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
}

// Mirrors the head of citro3d 1.7.1 C3D_Context from source/internal.h:
// - matches the leading fields verified by static_assert on flags
// - C3D_DrawElements sets flags BIT(1) at offset 0x20
struct Citro3dContextHead {
    gxCmdQueue_s gxQueue;
    u32 *cmdBuf;
    size_t cmdBufSize;
    float cmdBufUsage;
    u32 flags;
};
extern "C" Citro3dContextHead __C3D_Context;
static_assert(offsetof(Citro3dContextHead, flags) == 0x20, "citro3d 1.7.1 context layout");

namespace {

// Frame end skips the blanket flush by default unless flush-blanket is set.
bool explicitFlush = true;

void FlushLinearHeap()
{
    GSPGPU_FlushDataCache((const void *)__ctru_linear_heap, __ctru_linear_heap_size);
}

const int DISPLAY_WIDTH = 400;
const int DISPLAY_HEIGHT = 240;
const int MAX_VERTICES = 1536;
const int MAX_INDICES = 4096;
const int MAX_TEXTURE_SIZE = 1024;
const RwUInt32 TOP_TARGET_BYTES = 240 * 400 * 8;
// Right-eye target allocates RGBA8 colour only because it shares left-eye depth
const RwUInt32 TOP_TARGET_RIGHT_BYTES = 240 * 400 * 4;
// Bottom LCD RGB565 render target without depth buffer (150 KiB VRAM)
const RwUInt32 BOTTOM_TARGET_BYTES = 240 * 320 * 2;
// Two ping-pong RGBA8 bloom targets sized in rotated PICA framebuffer coordinates
const int BLOOM_WIDTH = 64;
const int BLOOM_HEIGHT = 128;
const RwUInt32 BLOOM_TARGET_BYTES = BLOOM_WIDTH * BLOOM_HEIGHT * 4;
// Command buffer capacity: 1 MiB (4x citro3d default 256 KiB).
const size_t GX_COMMAND_BUFFER_BYTES = C3D_DEFAULT_CMDBUF_SIZE * 4;
// Three immediate attributes, four words each
const u32 GX_WORDS_PER_VERTEX = 12;
// State updates and frame-end commands
const u32 GX_RESERVED_WORDS = 1024;
const unsigned GX_REPORT_INTERVAL = 512;
// World draw: state, uniforms and DrawElements
const u32 GX_WORDS_PER_WORLD_DRAW = 512;
const u64 SCENE_REPORT_TICKS = 10ULL * SYSCLOCK_ARM11;
// Per-frame Im3D and grass vertices and indices
// - 3.5 MiB: every plant of the woods batched
const size_t TRANSIENT_BYTES = 7 * 512 * 1024;
// Linear fog amount ramp on texture unit 1
const RwUInt32 FOG_RAMP_WIDTH = 128;
const RwUInt32 FOG_RAMP_HEIGHT = 8;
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
// Dedicated skin_shaders.shbin shader entries and GPU skinning limits
const int DVLE_SKIN_WORLD = 0;
const int DVLE_SKIN_PED = 1;
const int PORT_SKIN_MAX_DIRECTIONALS = 5;
const int VERTEX_LAYOUT_SKIN = -1;
const int VERTEX_LAYOUT_IM2D = -2;
const RwUInt32 WHITE_TEXTURE_SIZE = 8;
const size_t MAX_LOCKED_TEXTURE_BYTES = GTASA_3DS_LOCKED_TEXTURE_BUDGET;
const size_t MAX_TEXTURE_SOURCE_BYTES = GTASA_3DS_TEXTURE_CONVERSION_BUDGET;
// Soft byte threshold held between frames before checking linear headroom
const size_t MAX_DEFERRED_RELEASE_BYTES = 4 * 1024 * 1024;
// Selected gameplay frame cap in FPS and active 60 Hz title-fade override.
int gameplayFrameLimit = 30;
bool titleFramePacing = false;
// Active vertical-blank interval driven by gameplay frame limit or title fades.
u32 frameVBlanks = 2;
// Blank waits for a latched present, at most
const int MAX_PRESENT_WAITS = 3;
const RwUInt32 D3DFMT_A8R8G8B8 = 21;
const RwUInt32 D3DFMT_X8R8G8B8 = 22;
const RwUInt32 D3DFMT_R5G6B5 = 23;
const RwUInt32 D3DFMT_A1R5G5B5 = 25;
const RwUInt32 D3DFMT_A4R4G4B4 = 26;
const RwUInt32 D3DFMT_DXT1 = 0x31545844;
const RwUInt32 D3DFMT_DXT3 = 0x33545844;
const RwUInt32 D3DFMT_DXT5 = 0x35545844;
const RwUInt32 DISPLAY_TRANSFER_FLAGS =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
const RwUInt32 DISPLAY_TRANSFER_FLAGS_BOTTOM =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

const RwUInt8 RASTER_HAS_DATA_FLAG = 0x80;
const u32 TEX_PARAM_SAMPLER_MASK = GPU_TEXTURE_MAG_FILTER(GPU_LINEAR) | GPU_TEXTURE_MIN_FILTER(GPU_LINEAR) |
                                   GPU_TEXTURE_MIP_FILTER(GPU_LINEAR) | GPU_TEXTURE_WRAP_S(3) | GPU_TEXTURE_WRAP_T(3);

// Exact lookup table for byte-to-unit-float color conversions without division.
static const float BYTE_TO_FLOAT[256] = {
    0.0f / 255.0f,   1.0f / 255.0f,   2.0f / 255.0f,   3.0f / 255.0f,   4.0f / 255.0f,   5.0f / 255.0f,
    6.0f / 255.0f,   7.0f / 255.0f,   8.0f / 255.0f,   9.0f / 255.0f,   10.0f / 255.0f,  11.0f / 255.0f,
    12.0f / 255.0f,  13.0f / 255.0f,  14.0f / 255.0f,  15.0f / 255.0f,  16.0f / 255.0f,  17.0f / 255.0f,
    18.0f / 255.0f,  19.0f / 255.0f,  20.0f / 255.0f,  21.0f / 255.0f,  22.0f / 255.0f,  23.0f / 255.0f,
    24.0f / 255.0f,  25.0f / 255.0f,  26.0f / 255.0f,  27.0f / 255.0f,  28.0f / 255.0f,  29.0f / 255.0f,
    30.0f / 255.0f,  31.0f / 255.0f,  32.0f / 255.0f,  33.0f / 255.0f,  34.0f / 255.0f,  35.0f / 255.0f,
    36.0f / 255.0f,  37.0f / 255.0f,  38.0f / 255.0f,  39.0f / 255.0f,  40.0f / 255.0f,  41.0f / 255.0f,
    42.0f / 255.0f,  43.0f / 255.0f,  44.0f / 255.0f,  45.0f / 255.0f,  46.0f / 255.0f,  47.0f / 255.0f,
    48.0f / 255.0f,  49.0f / 255.0f,  50.0f / 255.0f,  51.0f / 255.0f,  52.0f / 255.0f,  53.0f / 255.0f,
    54.0f / 255.0f,  55.0f / 255.0f,  56.0f / 255.0f,  57.0f / 255.0f,  58.0f / 255.0f,  59.0f / 255.0f,
    60.0f / 255.0f,  61.0f / 255.0f,  62.0f / 255.0f,  63.0f / 255.0f,  64.0f / 255.0f,  65.0f / 255.0f,
    66.0f / 255.0f,  67.0f / 255.0f,  68.0f / 255.0f,  69.0f / 255.0f,  70.0f / 255.0f,  71.0f / 255.0f,
    72.0f / 255.0f,  73.0f / 255.0f,  74.0f / 255.0f,  75.0f / 255.0f,  76.0f / 255.0f,  77.0f / 255.0f,
    78.0f / 255.0f,  79.0f / 255.0f,  80.0f / 255.0f,  81.0f / 255.0f,  82.0f / 255.0f,  83.0f / 255.0f,
    84.0f / 255.0f,  85.0f / 255.0f,  86.0f / 255.0f,  87.0f / 255.0f,  88.0f / 255.0f,  89.0f / 255.0f,
    90.0f / 255.0f,  91.0f / 255.0f,  92.0f / 255.0f,  93.0f / 255.0f,  94.0f / 255.0f,  95.0f / 255.0f,
    96.0f / 255.0f,  97.0f / 255.0f,  98.0f / 255.0f,  99.0f / 255.0f,  100.0f / 255.0f, 101.0f / 255.0f,
    102.0f / 255.0f, 103.0f / 255.0f, 104.0f / 255.0f, 105.0f / 255.0f, 106.0f / 255.0f, 107.0f / 255.0f,
    108.0f / 255.0f, 109.0f / 255.0f, 110.0f / 255.0f, 111.0f / 255.0f, 112.0f / 255.0f, 113.0f / 255.0f,
    114.0f / 255.0f, 115.0f / 255.0f, 116.0f / 255.0f, 117.0f / 255.0f, 118.0f / 255.0f, 119.0f / 255.0f,
    120.0f / 255.0f, 121.0f / 255.0f, 122.0f / 255.0f, 123.0f / 255.0f, 124.0f / 255.0f, 125.0f / 255.0f,
    126.0f / 255.0f, 127.0f / 255.0f, 128.0f / 255.0f, 129.0f / 255.0f, 130.0f / 255.0f, 131.0f / 255.0f,
    132.0f / 255.0f, 133.0f / 255.0f, 134.0f / 255.0f, 135.0f / 255.0f, 136.0f / 255.0f, 137.0f / 255.0f,
    138.0f / 255.0f, 139.0f / 255.0f, 140.0f / 255.0f, 141.0f / 255.0f, 142.0f / 255.0f, 143.0f / 255.0f,
    144.0f / 255.0f, 145.0f / 255.0f, 146.0f / 255.0f, 147.0f / 255.0f, 148.0f / 255.0f, 149.0f / 255.0f,
    150.0f / 255.0f, 151.0f / 255.0f, 152.0f / 255.0f, 153.0f / 255.0f, 154.0f / 255.0f, 155.0f / 255.0f,
    156.0f / 255.0f, 157.0f / 255.0f, 158.0f / 255.0f, 159.0f / 255.0f, 160.0f / 255.0f, 161.0f / 255.0f,
    162.0f / 255.0f, 163.0f / 255.0f, 164.0f / 255.0f, 165.0f / 255.0f, 166.0f / 255.0f, 167.0f / 255.0f,
    168.0f / 255.0f, 169.0f / 255.0f, 170.0f / 255.0f, 171.0f / 255.0f, 172.0f / 255.0f, 173.0f / 255.0f,
    174.0f / 255.0f, 175.0f / 255.0f, 176.0f / 255.0f, 177.0f / 255.0f, 178.0f / 255.0f, 179.0f / 255.0f,
    180.0f / 255.0f, 181.0f / 255.0f, 182.0f / 255.0f, 183.0f / 255.0f, 184.0f / 255.0f, 185.0f / 255.0f,
    186.0f / 255.0f, 187.0f / 255.0f, 188.0f / 255.0f, 189.0f / 255.0f, 190.0f / 255.0f, 191.0f / 255.0f,
    192.0f / 255.0f, 193.0f / 255.0f, 194.0f / 255.0f, 195.0f / 255.0f, 196.0f / 255.0f, 197.0f / 255.0f,
    198.0f / 255.0f, 199.0f / 255.0f, 200.0f / 255.0f, 201.0f / 255.0f, 202.0f / 255.0f, 203.0f / 255.0f,
    204.0f / 255.0f, 205.0f / 255.0f, 206.0f / 255.0f, 207.0f / 255.0f, 208.0f / 255.0f, 209.0f / 255.0f,
    210.0f / 255.0f, 211.0f / 255.0f, 212.0f / 255.0f, 213.0f / 255.0f, 214.0f / 255.0f, 215.0f / 255.0f,
    216.0f / 255.0f, 217.0f / 255.0f, 218.0f / 255.0f, 219.0f / 255.0f, 220.0f / 255.0f, 221.0f / 255.0f,
    222.0f / 255.0f, 223.0f / 255.0f, 224.0f / 255.0f, 225.0f / 255.0f, 226.0f / 255.0f, 227.0f / 255.0f,
    228.0f / 255.0f, 229.0f / 255.0f, 230.0f / 255.0f, 231.0f / 255.0f, 232.0f / 255.0f, 233.0f / 255.0f,
    234.0f / 255.0f, 235.0f / 255.0f, 236.0f / 255.0f, 237.0f / 255.0f, 238.0f / 255.0f, 239.0f / 255.0f,
    240.0f / 255.0f, 241.0f / 255.0f, 242.0f / 255.0f, 243.0f / 255.0f, 244.0f / 255.0f, 245.0f / 255.0f,
    246.0f / 255.0f, 247.0f / 255.0f, 248.0f / 255.0f, 249.0f / 255.0f, 250.0f / 255.0f, 251.0f / 255.0f,
    252.0f / 255.0f, 253.0f / 255.0f, 254.0f / 255.0f, 255.0f / 255.0f,
};

struct RasterData {
    C3D_Tex texture;
    u32 physAddress;
    u32 baseParam;
    RwUInt8 *pixels;
    RwUInt8 *palette;
    RwUInt32 levels;
    RwUInt32 lockedLevel;
    RwUInt32 gpuBytes;
    RwUInt32 lockAccess;
    size_t pixelBytes;
    bool allocated;
    bool alpha;
    // VRAM backing and layout state for camera-raster GPU copies
    bool vram;
    bool cameraCopy;
    bool cameraCleared;
    PortCameraCopyLayout copyLayout;
    // Lazily allocated VRAM offscreen render target for shadow cameras
    C3D_RenderTarget *offscreenTarget;
    RwUInt32 offscreenBytes;
    RwInt32 refillSlot;
    bool offscreenEligible;
    bool offscreenDepth;
    bool substituted;
    // Hot texture use counters and intrusive LRU links for VRAM residence.
    RwUInt32 vramUseHits;
    RwUInt32 vramLastUsedFrame;
    bool vramGameTex;
    bool vramQueued;
    bool vramNoPromote;
    RasterData *vramPrev;
    RasterData *vramNext;
    // Owner raster pointer and intrusive list links for shutdown cleanup.
    RwRaster *ownerRaster;
    RasterData *allPrev;
    RasterData *allNext;
};

inline u32 ComputeTexParam(u32 baseParam, GPU_TEXTURE_FILTER_PARAM mag, GPU_TEXTURE_FILTER_PARAM min,
                           GPU_TEXTURE_FILTER_PARAM mip, GPU_TEXTURE_WRAP_PARAM wrapS, GPU_TEXTURE_WRAP_PARAM wrapT)
{
    return baseParam | GPU_TEXTURE_MAG_FILTER(mag) | GPU_TEXTURE_MIN_FILTER(min) | GPU_TEXTURE_MIP_FILTER(mip) |
           GPU_TEXTURE_WRAP_S(wrapS) | GPU_TEXTURE_WRAP_T(wrapT);
}

inline void SyncRasterTexCache(RasterData *data)
{
    data->physAddress = data->texture.data ? osConvertVirtToPhys(data->texture.data) : 0;
    data->baseParam = data->texture.param & ~TEX_PARAM_SAMPLER_MASK;
}

struct RenderState {
    RwRaster *texture;
    RwTextureAddressMode addressU;
    RwTextureAddressMode addressV;
    RwTextureFilterMode filter;
    RwBlendFunction sourceBlend;
    RwBlendFunction destBlend;
    RwShadeMode shadeMode;
    RwCullMode cullMode;
    RwAlphaTestFunction alphaFunction;
    RwUInt32 alphaReference;
    RwUInt32 fogColor;
    RwFogType fogType;
    RwStencilFunction stencilFunction;
    RwStencilOperation stencilFail;
    RwStencilOperation stencilZFail;
    RwStencilOperation stencilPass;
    RwInt32 stencilReference;
    RwUInt32 stencilMask;
    RwUInt32 stencilWriteMask;
    float fogDensity;
    // Colour channel write mask using GPU_WRITE_* flags like D3DRS_COLORWRITEENABLE
    RwUInt8 colorWriteMask;
    bool vertexAlpha;
    bool depthTest;
    bool depthWrite;
    bool fog;
    bool stencil;
};

// Last native state sent to citro3d
// - texture always mirrors the unit 0 binding
// - valid flags force a resend when cleared
enum ScissorMode {
    SCISSOR_OFF,
    SCISSOR_SQUEEZED,
    SCISSOR_OFFSCREEN_BORDER,
    SCISSOR_BOTTOM,
};

struct NativeState {
    C3D_Tex *texture;
    u32 textureParam;
    GPU_BLENDFACTOR sourceBlend;
    GPU_BLENDFACTOR destBlend;
    GPU_TESTFUNC alphaFunction;
    GPU_TESTFUNC depthFunction;
    GPU_TESTFUNC stencilFunction;
    GPU_WRITEMASK writeMask;
    GPU_STENCILOP stencilFail;
    GPU_STENCILOP stencilZFail;
    GPU_STENCILOP stencilPass;
    int alphaReference;
    int stencilReference;
    int stencilMask;
    int stencilWriteMask;
    GPU_CULLMODE cullMode;
    const void *vertexBuffer;
    // Active attribute layout ID, either PORT_WORLD_LAYOUT_* or VERTEX_LAYOUT_*
    int vertexLayout;
    RwUInt32 fogColor;
    RwUInt32 pedRimColor;
    RwUInt32 pedCombinerFogColor;
    bool fog;
    bool opaqueTex;
    bool offscreenShadow;
    bool blended;
    bool alphaTest;
    bool depthTest;
    bool stencil;
    bool textureValid;
    bool cullValid;
    bool bufferValid;
    bool fixedValid;
    bool pedCombinerFog;
    bool pedCombinerOpaqueTex;
    bool pedCombinerValid;
    bool blendValid;
    bool alphaValid;
    bool depthValid;
    bool stencilValid;
    // Tracks active hardware scissor mode and offscreen border bounds.
    int scissorMode;
    int scissorWidth;
    int scissorHeight;
    bool scissorValid;
};

enum ShaderProgram {
    PROGRAM_NONE,
    PROGRAM_IM2D,
    PROGRAM_WORLD,
    // World inputs and outputs with vertex wind bend
    PROGRAM_GRASS,
    // Per-fragment ped lighting shader paired with hardware light environment
    PROGRAM_PED,
    // Dedicated four-weight GPU vertex skinning shaders for world and peds
    PROGRAM_SKIN_WORLD,
    PROGRAM_SKIN_PED,
};

inline bool IsSkinProgram(ShaderProgram program)
{
    return program == PROGRAM_SKIN_WORLD || program == PROGRAM_SKIN_PED;
}

// One render view of the camera
// - per eye: target, viewport, projection
// - one eye until stereo output exists
struct RenderView {
    C3D_RenderTarget *target[2];
    C3D_Mtx projection[2];
    // World to view rotation, x flipped as D3D9
    float rotation[3][3];
    RwV3d origin;
    // Cached camera view window and near plane for Im3D quad expansion
    float viewWindowX;
    float viewWindowY;
    float nearPlane;
    float fogScale;
    float fogOffset;
    float fogStart;
    float farPlane;
    int eyes;
    bool valid;
    bool offscreen;
    // Active backed offscreen shadow target, or NULL on top screen
    C3D_RenderTarget *offscreenTarget;
    int offscreenWidth;
    int offscreenHeight;
};

// World shader uniform registers
struct WorldUniforms {
    int projection;
    int modelview;
    int normalMatrix;
    int cameraNormalMatrix;
    int lightDirection;
    int lightColor;
    int ambient;
    int surface;
    int materialColor;
    int shading;
    int lightLoop;
    int localPosition;
    int localDirection;
    int localColor;
    int localLoop;
    int lit;
    int dayNight;
    int fog;
    int directionals;
    int locals;
    int lightOnly;
    // Vehicle environment-map and specular reflection uniform register locations
    int envU;
    int envV;
    int envW;
    int specularDirection;
    int specularHalf;
    int specularColor;
    int envMap;
    int envNormal;
    int cameraNormal;
    int specular;
    // Scale and offset applied to packed 16-bit texture coordinates
    int uvTransform;
    // Off-axis horizontal shift parameters for stereoscopic 3D projection
    int stereoParams;
    // Stereoscopic optical infinity flag forcing skybox vertices onto maximum disparity
    int stereoInfinity;
};

// Uniform register locations shared across programs in skin_shaders.shbin
struct SkinUniforms {
    int projection;
    int stereoParams;
    int materialColor;
    int shading;
    int ambient;
    int surface;
    int lightDirection;
    int lightColor;
    int localPosition;
    int localDirection;
    int localColor;
    int boneMatrices;
    int lightLoop;
    int localLoop;
    int lit;
    int directionals;
    int locals;
    int fog;
};

// Draw counters for one frame
struct SceneStats {
    unsigned draws;
    unsigned vertices;
    unsigned indices;
    unsigned whiteDraws;
    unsigned rejected;
    unsigned offscreen;
    // Draws sampling a camera texture, skipped
    unsigned cameraTextureDraws;
    // Colour filter multiply quads drawn
    unsigned filterQuads;
    // Per-frame camera-raster GPU copy count and elapsed CPU microseconds
    unsigned cameraCopies;
    unsigned cameraCopyUs;
    unsigned locals;
    unsigned localsDropped;
    unsigned directionalsDropped;
};
bool cameraCopyEnabled = true;
// Main-context draw and vertex counts split by four- or five-component layout
struct ComponentStats {
    unsigned fourDraws;
    unsigned fourVertices;
    unsigned fiveDraws;
    unsigned fiveVertices;
};

RwInt32 rasterPluginOffset = -1;
RasterData *rasterDataHead;
size_t gpuTextureBytes;
size_t lockedTextureBytes;
bool vramTexEnabled = true;
RasterData *vramListHead;
RasterData *vramListTail;
PortVramTexPendingRing vramPendingRing;
size_t vramGameTexBytes;
unsigned vramGameTexCount;
unsigned vramPromotedCount;
unsigned vramDemotedCount;
unsigned vramEvictedCount;
C3D_RenderTarget *topTarget;
// Right-eye render target sharing depth and stencil with topTarget
C3D_RenderTarget *topTargetRight;
int activeTop2DMode = PORT_TOP_2D_NORMAL;
int suppressedTop2DMode = -1;
int topTargetWidth = DISPLAY_HEIGHT;
int topTargetHeight = DISPLAY_WIDTH;
RwUInt32 topTargetBytes = TOP_TARGET_BYTES;
bool wideOutputSupported = true;
bool wideSuspended;
C3D_RenderTarget *postActiveTarget;
int postActiveEye = -1;
bool postStereoWas2dRecording;
C3D_RenderTarget *bottomTarget;
bool bottomDesired;
bool bottomDiagDesired;
bool bottomOutputActive;
bool bottomDiagActive;
bool bottomPassActive;
bool bottomWasBoundThisFrame;
bool bottomScissorActive;
u32 bottomScissorLeft;
u32 bottomScissorTop;
u32 bottomScissorRight;
u32 bottomScissorBottom;
RenderState savedBottomRenderState;
int savedBottomScreenWidth;
int savedBottomScreenHeight;
bool savedBottomStereo3dActive;
bool savedBottomStereo2dActive;
PortStereoState stereoState;
bool stereoHostEnabled;
bool stereoOutputActive;
bool frameStereoActive;
#ifdef GTASA_3DS_TEST_HARNESS
bool stereoOverrideActive;
bool stereoOverrideEnabled;
float stereoOverrideSlider;
#endif
enum StereoPhase {
    STEREO_PHASE_NONE,
    STEREO_PHASE_3D,
    STEREO_PHASE_2D,
};
StereoPhase stereoPhase = STEREO_PHASE_NONE;
PortStereoRecorder stereo3dSlices;
PortStereoRecorder stereo2dSlices;
bool stereo3dReplayedThisFrame;
bool stereoFarBufferUsedThisFrame;
bool stereoReplaying;
float stereoConvergenceZ = PORT_STEREO_CONVERGENCE_Z;
float stereoLeftX;
float stereoLeftY;
float stereoRightX;
float stereoRightY;
unsigned long stereoOverflowCount;
unsigned stereoFrameOverflows;
RwUInt32 frameClearColor;
unsigned long long stereoReplayTicks;
unsigned stereoLastReplayUs;
unsigned stereoLastSliceCount;
DVLB_s *im2dDvlb;
shaderProgram_s im2dProgram;
shaderProgram_s worldProgram;
// Optional grass vertex shader, ready only when its entry and uniform load
shaderProgram_s grassProgram;
bool grassProgramReady;
int grassBendUniform = -1;
int im2dDepthParamsUniform = -1;
// Constant register base for wheel-set matrices following normalMatrix:
// - omitted from MarkWorldUniforms because each set draw writes it fresh
// - no other shader program shares these constant register slots
int wheelRowsUniform = -1;
// Selects the per-draw row world shader variant at graphics startup
bool worldApartRequested;
#ifdef GTASA_3DS_TEST_HARNESS
// Optional diagnostic world shader variants indexed by WorldVariant
shaderProgram_s worldApartProgram;
shaderProgram_s worldShortProgram;
bool worldVariantReady[3];
#endif
shaderProgram_s pedProgram;
bool pedProgramReady;
const int PED_MAX_LIGHTS = 4;
const int PED_MAX_LOCAL_LIGHTS = 2;
C3D_LightEnv pedLightEnv;
C3D_Light pedLights[PED_MAX_LIGHTS];
C3D_LightLut pedLutSpec;
C3D_LightLut pedLutFresnel;
C3D_LightLutDA pedLutDistAttn[PED_MAX_LOCAL_LIGHTS];
float pedLocalScale[PED_MAX_LOCAL_LIGHTS];
bool pedLightReady;
struct PedLightCache {
    bool valid;
    unsigned viewSerial;
    unsigned lightsSerial;
    u32 colorRgb;
    float surfaceAmbient;
    float surfaceDiffuse;
    RwUInt32 rimColor;
};
PedLightCache pedLightCache;
DVLB_s *skinDvlb;
shaderProgram_s skinWorldProgram;
shaderProgram_s skinPedProgram;
bool skinWorldProgramReady;
bool skinPedProgramReady;
SkinUniforms skinUniforms;
struct SkinUniformCache {
    u32 materialRgba;
    float fogScale;
    float fogOffset;
    float surfaceAmbient;
    float surfaceDiffuse;
    u8 worldBools;
    bool fog;
    unsigned lightsSerial;
    unsigned viewSerial;
    bool materialValid;
    bool shadingValid;
    bool surfaceValid;
    bool fogValid;
    bool worldBoolsValid;
    bool lightsValid;
    bool bonePaletteValid;
    int boneCount;
    const void *boneRowsPtr;
    uint32_t boneGen;
};
SkinUniformCache skinCache;
WorldUniforms worldUniforms;
C3D_Tex fogRamp;
u32 fogRampPhysAddress;
// Shadow cache of last uploaded world uniform values:
// - equal uploads are skipped because citro3d retains constant register state
// - invalidated on program switches and full native state resets
struct UniformCache {
    C3D_FVec material;
    u32 materialRgba;
    C3D_FVec surface;
    C3D_FVec shading;
    PortWorldLights lights;
    u16 bools;
    // Cached vehicle environment-map and specular pass uniform values
    C3D_FVec envU;
    C3D_FVec envV;
    C3D_FVec envW;
    C3D_FVec specularDirection;
    C3D_FVec specularHalf;
    C3D_FVec specularColor;
    C3D_FVec uvTransform;
    C3D_FVec im2dDepthParams;
    u16 passBools;
    bool materialValid;
    bool surfaceValid;
    bool shadingValid;
    bool lightsValid;
    bool boolsValid;
    bool envUValid;
    bool envVValid;
    bool envWValid;
    bool specularDirectionValid;
    bool specularHalfValid;
    bool specularColorValid;
    bool passBoolsValid;
    bool uvTransformValid;
    bool im2dDepthValid;
};
unsigned sceneFrames;
u64 sceneStartTick;
size_t geometryBytes;
size_t geometryPeak;
RwUInt8 *transientBuffer;
// Transient ring capacity in bytes, overridable at startup before allocation
size_t transientBytes = TRANSIENT_BYTES;
// Monotonic frame counter exposed via PortRenderFrameSerial for per-frame buffer reuse
RwUInt32 frameSerial;
size_t transientUsed;
size_t transientPeak;
C3D_Mtx im2dProjection;
float im2dProjectionLeft = 0.0f;
float im2dProjectionRight = DISPLAY_WIDTH;
bool im2dProjectionOffscreen;
int im2dProjectionOffscreenW;
int im2dProjectionOffscreenH;
C3D_RenderTarget *bloomTargets[2];
C3D_Tex bloomTex[2];
bool bloomUsedThisFrame;
bool topNeedsBeginClear;
struct PendingRenderTargetDelete {
    C3D_RenderTarget *target;
    void *colorVram;
    size_t rtBytes;
};
const int MAX_PENDING_RT_DELETES = 32;
PendingRenderTargetDelete pendingRtDeletes[MAX_PENDING_RT_DELETES];
int pendingRtDeleteCount;
C3D_Tex whiteTexture;
u32 whiteTexturePhysAddress;
bool graphicsOpen;
bool frameActive;
// Tracks whether topTarget is currently bound in the active citro3d frame
bool topBound;
unsigned presentedFrames;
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
u64 firstGpuSubmitTick;
float prevFrameActiveCpuMs;
float prevFrameEndMs;
bool hasPrevFrameEndMs;
float lastCompletedFrameMs;
bool hasCompletedFrameTiming;
unsigned releaseWaits;
unsigned textureLinearFails;
uint32_t substitutedNow;
#ifdef GTASA_3DS_TEST_HARNESS
u64 refuseEtcUntilTick;
uint32_t refuseEtcWarpMs;
#endif
size_t largestMesh;
size_t largestTexture;
size_t frameMeshBytes;
size_t frameMeshPeak;
unsigned long rejectedTotal;
// Count of 2D draws that fell back after transient ring exhaustion
unsigned long im2dRingRefused;
float commandPeak;
int projectionUniform;

// Direct GPU command state bypassing citro3d for world draws:
// - citro3d retains frame lifecycle, render targets, clears, and Im2D
// - entry flushes citro3d pending state via C3Di_UpdateContext
// - float uniforms mirror into citro3d copies; exit syncs changed state back
struct DirectState {
    // Switch: direct unless draw-citro3d exists
    bool enabled;
    // This frame's path, fixed at frame start
    bool frame;
    // GPU state last written directly
    bool active;
    bool drawn;
    // Context layout not as expected: citro3d only
    bool refused;
    // A write found no command space
    bool lost;
    int layout;
    bool componentsValid;
    // Buffer registers hold the world layout
    bool bufferValid;
    const void *vertexBuffer;
    u32 bufferStride;
    // Written at the next draw
    bool boolsPending;
    bool cachePending;
    bool farDirty;
    // Units enabled on the GPU
    u8 units;
    // Handed back to citro3d at exit
    u8 changedUnits;
    u8 changedStages;
    u8 effects;
    C3D_Tex *unitTexture[3];
    // TEV stages the GPU holds
    C3D_TexEnv stage[6];
    u8 stageValid;
};
// Effect registers written directly
enum DirectEffect {
    EFFECT_CULL = 1,
    EFFECT_BLEND = 2,
    EFFECT_ALPHA = 4,
    EFFECT_DEPTH = 8,
    EFFECT_STENCIL = 16,
};
#ifdef GTASA_3DS_TEST_HARNESS
// Alternating frame-comparison state for A/B rendering diagnostics:
// - set configures the upcoming frame path and comparison label
// - pending tracks the in-flight frame hashed at next frame begin
struct CompareState {
    bool set;
    bool direct;
    int label;
    bool pending;
    bool pendingDirect;
    int pendingLabel;
};
CompareState compare;
#endif
// Buffered Im2D toggle and the per-frame latched state used during rendering
bool im2dEnabled = true;
bool im2dBuffer = true;
#ifdef GTASA_3DS_TEST_HARNESS
// The compare alternates Im2D paths, not world ones
bool compareIm2D;
#endif
// Mid-frame command-list splitting state for partial GPU submission:
// - enabled and tail are persistent switches latched into frame and tailFrame
// - flushed tracks transient ring bytes already flushed by earlier parts
// - firstTick records the submission timestamp of the first command part
struct CommandParts {
    bool enabled;
    bool frame;
    int count;
    unsigned nextDraws;
    size_t flushed;
    unsigned long long firstTick;
    bool clashLogged;
    bool tail;
    bool tailFrame;
    unsigned tailSent;
};
CommandParts parts = {false, false, 0, 0, 0, 0, false, true, false, 0};
struct CommandChecksum {
    bool enabled;
    unsigned frame;
    unsigned lists;
    u32 words;
    u32 sum;
    u32 parts[8];
};
CommandChecksum commandChecksum;
#ifdef GTASA_3DS_TEST_HARNESS
// The compare alternates parts, not world paths
bool compareParts;
#endif
// Split first command part after 48 draws, then every 192 up to 6
const unsigned PARTS_FIRST_DRAWS = 48;
const unsigned PARTS_STEP_DRAWS = 192;
const int PARTS_MAX = 6;
// GX queue entries kept free for the frame end
// - final list, display transfer, two spare
const int PARTS_QUEUE_RESERVE = 4;
// Minimum buffered command words (4 KiB) required before emitting a tail split
const u32 PARTS_TAIL_MIN_WORDS = 1024;
// The frame-begin clear colour, RGBA
const u32 BEGIN_CLEAR_COLOUR = 0x000000ff;
// Diagnostic toggles controlling GPU pass cost isolation:
// - passesOff: bitmask of disabled PortDrawPass stages
// - viewSide: scaled 3D viewport side in thousandths
// - fillScreens: extra full-screen blended quads drawn per frame
// - world: active WorldVariant shader program for this frame
// - unitOff: disables texture unit 1 fog sampling in direct draws
struct GpuCostSwitches {
    unsigned passesOff;
#ifdef GTASA_3DS_TEST_HARNESS
    unsigned viewSide;
    int fillScreens;
    int worldWanted;
    int world;
#endif
    bool unitOff;
};
#ifdef GTASA_3DS_TEST_HARNESS
GpuCostSwitches gpuCost = {0, 1000, 0, 0, 0, false};
enum WorldVariant { WORLD_START, WORLD_APART, WORLD_SHORT };
// The fill colour: white at alpha 16
const RwUInt32 FILL_COLOUR = 0x10ffffff;
#else
GpuCostSwitches gpuCost = {0, false};
#endif
// BufInfo_Init's base: buffer offsets count from it
const u32 BUFFER_BASE = 0x18000000;
// World buffer: stride 32, 5 attributes, loaders 0-4
const u32 WORLD_BUFFER_PERMUTATION = 0x43210;
const u32 WORLD_BUFFER_CONFIG = (sizeof(PortWorldVertex) << 16) | (5u << 28);
// Diagnostic overrides controlling world vertex and index submission:
// - attributes: number of world attributes fetched (1 to 5)
// - fields: bitmask of loaded world fields, 0 follows attributes
// - pack: copies vertices tightly packed to the fetched size
// - vram: places geometry copies in VRAM instead of linear memory
// - indexBits: narrows index buffers to 8 bits when indices fit
// - lists: expands triangle strips and fans into triangle lists
// - cull: 0 keeps draw cull mode, 1 forces back, 2 disables
// - clip: moves world vertices outside clip space to skip rasterization
// - percent: percentage of each draw's indices submitted (50, 100, or 200)
// - four: uses four attributes with a fixed normal when lighting is off
struct VertexPathSwitches {
    int attributes;
    int fields;
    bool pack;
    bool vram;
    int indexBits;
    bool lists;
    int cull;
    bool clip;
    int percent;
    bool four;
};
const VertexPathSwitches VERTEX_PATH_START = {5, 0, false, false, 16, false, 0, false, 100, true};
VertexPathSwitches vpath = VERTEX_PATH_START;
VertexPathSwitches vpathWanted = VERTEX_PATH_START;
// Bytes of the first n PortWorldVertex fields
const u32 FIELD_BYTES[6] = {0, 12, 16, 24, 28, 32};
// Position attribute (field 0) is always loaded from the vertex buffer
bool WorldFieldLoaded(int field)
{
    return field == 0 || (vpath.fields ? (vpath.fields & BIT(field)) != 0 : field < vpath.attributes);
}

u32 WorldFetchedBytes()
{
    if (!vpath.fields)
        return FIELD_BYTES[vpath.attributes];
    u32 bytes = 0;
    for (int field = 0; field < 5; field++)
        if (WorldFieldLoaded(field))
            bytes += FIELD_BYTES[field + 1] - FIELD_BYTES[field];
    return bytes;
}
// Cached world geometry copies used when vertex-path overrides transform meshes:
// - entries are keyed by source pointer and index count in a bump arena
// - changing copy overrides logs statistics and frees the active arena
struct IndexCopy {
    const RwUInt16 *source;
    RwUInt32 sourceCount;
    const void *copy;
    RwUInt32 count;
    GPU_Primitive_t primitive;
    bool narrow;
    RwUInt16 maxIndex;
};
struct VertexCopy {
    const PortWorldVertex *source;
    const void *copy;
    RwUInt32 count;
};
const unsigned COPY_SLOT_BITS = 12;
const unsigned COPY_SLOTS = 1u << COPY_SLOT_BITS;
const unsigned COPY_PROBES = 32;
const size_t COPY_LINEAR_BYTES = 8u << 20;
const size_t COPY_VRAM_BYTES = 5u << 20;
const size_t COPY_VRAM_SPARE = 256u << 10;
const size_t COPY_STEP_BYTES = 256u << 10;
const size_t COPY_MIN_BYTES = 1u << 20;
// A freed source's slot: lookups pass it
const RwUInt16 *const COPY_GONE = (const RwUInt16 *)1;
struct GeometryCopies {
    IndexCopy *indices;
    VertexCopy *vertices;
    RwUInt8 *arena;
    size_t size;
    size_t used;
    bool vram;
    u32 stride;
    unsigned frames;
    unsigned draws;
    unsigned copied;
    unsigned fallbacks;
    unsigned narrowed;
    unsigned listed;
    unsigned gone;
};
GeometryCopies copies;
// Bandwidth statistics accumulated for direct draws under the active vertex path:
// - fetched counts active field bytes; footprint counts full buffer-stride bytes
// - logged as per-frame averages whenever a vertex-path setting changes
struct PathFigures {
    unsigned frames;
    unsigned long long draws;
    unsigned long long vertices;
    unsigned long long fetched;
    unsigned long long footprint;
    unsigned long long indices;
    unsigned long long arenaDraws;
};
// Effective primitive, index count, and repeat count submitted by DrawDirect
struct DrawSubmitted {
    GPU_Primitive_t primitive;
    RwUInt32 indices;
    int repeats;
};
// Pre-resolved vertex, index, and attribute layout inputs for WriteDirect
struct DirectGeometry {
    const void *vertices;
    const void *indices;
    u32 vertexAddress;
    u32 indexAddress;
    u32 permutation;
    u32 config;
    u32 fetchedBytes;
    RwUInt32 count;
    RwUInt32 drawn;
    u32 stride;
    GPU_Primitive_t primitive;
    int repeats;
    bool narrow;
    bool unitOff;
    // Uses four attributes with a fixed normal instead of loading normals
    bool four;
    int layout;
};
// Coalesced post-effect colour filter accumulating consecutive additive quads into k:
// - PC adds scaled copies onto frame, equivalent to frame * (1 + k)
// - consecutive filter quads sum their colour*alpha weights into k before flushing
struct PendingFilter {
    bool pending;
    float k[3];
    RwIm2DVertex vertices[4];
    RwImVertexIndex indices[6];
};
// A step multiplies by at most 2
const int MAX_FILTER_QUADS = 3;

// Last frame's filter, for the debug log
struct DebugFilter {
    unsigned sources;
    RwUInt32 source[2];
    float k[3];
    unsigned quads;
    RwUInt32 quad[MAX_FILTER_QUADS];
};

// Last values sent for one draw class
struct DebugClass {
    unsigned draws;
    bool lit;
    bool directionals;
    PortWorldLights lights;
    RwRGBA color;
    float surfaceAmbient;
    float surfaceDiffuse;
    float balance;
    bool fog;
    bool vertexAlpha;
    bool textureAlpha;
    bool textured;
    RwBlendFunction sourceBlend;
    RwBlendFunction destBlend;
    RwAlphaTestFunction alphaFunction;
    RwUInt32 alphaReference;
    bool depthTest;
    bool depthWrite;
    RwCullMode cullMode;
};

// One draw of the reported frame
struct DebugDraw {
    PortDrawClass drawClass;
    RwRGBA vertex;
    RwRGBA material;
    float ambient;
    float surfaceAmbient;
    RwUInt32 indices;
    bool lit;
    bool fog;
    bool vertexAlpha;
    bool textured;
    bool textureAlpha;
    RwBlendFunction sourceBlend;
    RwBlendFunction destBlend;
    bool depthTest;
    bool depthWrite;
};
const int DEBUG_DRAWS = 96;

// Cached camera-space specular vectors, recomputed after SetupView or light changes
struct PassLight {
    bool valid;
    unsigned view;
    RwV3d toLight;
    float direction[3];
    float half[3];
};
// First draw of each term, logged once
enum PassLog { PASS_LOG_NORMAL, PASS_LOG_UV, PASS_LOG_SPECULAR, PASS_LOG_MISSING, PASS_LOGS };

enum StateDirtyBits {
    STATE_DIRTY_BLEND = 1 << 0,
    STATE_DIRTY_ALPHA = 1 << 1,
    STATE_DIRTY_DEPTH = 1 << 2,
    STATE_DIRTY_STENCIL = 1 << 3,
    STATE_DIRTY_ALL = 0x0F,
};

// Cold debug telemetry kept outside RenderContext so hot state fits L1D cache.
DebugFilter debugFilter;
DebugClass debugClasses[PORT_DRAW_CLASSES];
DebugDraw debugDraws[DEBUG_DRAWS];
int debugDrawCount;
PortWorldLights debugLights;

// Isolated per-context state for either main rendering or worker replay
struct RenderContext {
    PortGpuWriter writer;
    float dayNightBalance;
    C3D_FVec *floatUniforms;
    u16 *boolUniforms;
    C3D_IVec *intUniforms;
    bool main;
    RenderState state;
    u8 stateDirty;
    NativeState native;
    DirectState direct;
    ShaderProgram activeProgram;
    ShaderProgram projectionProgram;
    C3D_TexEnv baseStages[4];
    bool passStages;
    C3D_TexEnv passChain[4];
    UniformCache uniformCache;
    bool lightsLit;
    bool lightsDirectional;
    bool lightsLocal;
    int localCount;
    float objectModel[3][3];
    float objectTranslation[3];
    float objectPosOffset[3];
    float objectPosScale[3];
    bool objectValid;
    bool objectNormalsValid;
    bool objectCameraNormalsValid;
    RenderView view;
    unsigned viewSerial;
    u8 boundUnits;
    RwRaster *passRaster;
    RasterData *passRasterData;
    C3D_Tex *passTexture;
    u32 passTextureParam;
    RwUInt32 passTextureFilterAddr;
    bool passTextureValid;
    PendingFilter colourFilter;
    const PortRenderPass *renderPass;
    bool renderPassSet;
    bool passUniforms;
    float passBlend;
    float passCoefficient;
    bool passFog;
    RwUInt32 passFogColor;
    u32 passBlendGrey;
    u32 passCoefficientGrey;
    bool passHasBlend;
    bool passHasCoefficient;
    PassLight passLight;
    RwV3d lastSpecToLight;
    float lastSpecColor[4];
    float lastEnvColor[2];
    bool lastSpecToLightValid;
    bool lastSpecColorValid;
    bool lastEnvColorValid;
    bool passLogged[PASS_LOGS];
    SceneStats frameStats;
    SceneStats sceneTotals;
    unsigned droppedDraws;
#ifdef GTASA_3DS_TEST_HARNESS
    u32 frameDrawOrder;
    unsigned frameDrawCount;
#endif
    PathFigures pathFigures;
    DrawSubmitted submitted;
    ComponentStats components;
    // Retained camera-space lights used by ped fragment lighting and diffuse env
    PortWorldLights currentLights;
    unsigned currentLightsSerial;
    bool currentLightsValid;
    bool worldUniformsCached;
    bool pedLightBound;
    bool passDiffuseEnv;
    bool infinityDepth;
    // Per-unit texture copies avoiding in-place sampler mutation on shared RasterData.
    C3D_Tex boundTexCopy[3];
};
RenderContext mainContext = {
    {&gpuCmdBuf, &gpuCmdBufOffset, &gpuCmdBufSize, GX_RESERVED_WORDS, NULL, NULL, false},
    -1.0f,
    C3D_FVUnif[GPU_VERTEX_SHADER],
    &C3D_BoolUnifs[GPU_VERTEX_SHADER],
    C3D_IVUnif[GPU_VERTEX_SHADER],
    true,
};

enum FarRecordTag {
    FAR_RECORD_OBJECT,
    FAR_RECORD_LIGHTS,
    FAR_RECORD_DAY_NIGHT,
    FAR_RECORD_STATE,
    FAR_RECORD_DRAW,
    FAR_RECORD_ATOMIC,
    FAR_RECORD_PROJECTION,
};
enum FarBreakReason {
    FAR_BREAK_PLAIN,
    FAR_BREAK_PROGRAM,
    FAR_BREAK_DIRECT,
    FAR_BREAK_IM,
    FAR_BREAK_PART,
    FAR_BREAK_FULL,
    FAR_BREAK_REASONS,
};
struct FarObjectRecord {
    float model[3][3];
    float translation[3];
    float posOffset[3];
    float posScale[3];
};
struct FarProjectionRecord {
    C3D_Mtx projection;
    float fogScale;
    float fogOffset;
};
struct FarLightsHeader {
    RwUInt8 present;
    RwUInt8 directionals;
    RwUInt8 locals;
    RwUInt8 pad;
    RwRGBAReal ambient;
};
#ifdef GTASA_3DS_TEST_HARNESS
struct FarVerifyStats {
    unsigned frames;
    unsigned recorded;
    unsigned equal;
    unsigned mismatch;
    unsigned moved;
    unsigned breaks[FAR_BREAK_REASONS];
    unsigned long long records;
    unsigned long long draws;
    unsigned long long atomics;
    unsigned long long words;
    unsigned long long replayTicks;
};
#endif
const size_t FAR_RECORD_CAPACITY = 384 * 1024;
const u32 FAR_BUFFER_WORDS = 128 * 1024;
const u32 FAR_WORDS_PER_OBJECT_RESERVE = 64;
const u32 FAR_WORDS_PER_LIGHTS_RESERVE = 160;
const u32 FAR_WORDS_PER_DRAW_RESERVE = 208;
const u32 FAR_WORDS_PER_PROJECTION_RESERVE = 24;
const u32 FAR_WORDS_INIT_RESERVE = 160;
const u32 FAR_WORDS_PER_ATOMIC_FIRST_MESH = 128;
const u32 FAR_WORDS_PER_ATOMIC_EXTRA_MESH = 88;

struct FarListStats {
    unsigned frames;
    unsigned listed;
    unsigned breaks;
    unsigned breaksByReason[FAR_BREAK_REASONS];
    unsigned long long draws;
    unsigned long long atomics;
    unsigned long long words;
    unsigned long long replayTicks;
    unsigned long long waitTicks;
};
struct FarVerifyState {
#ifdef GTASA_3DS_TEST_HARNESS
    bool enabled;
#endif
    bool recording;
    bool recordingPaused;
    bool broken;
    bool listActive;
    bool listPending;
    bool core2Checked;
    bool core2Available;
    bool listModeExplicit;
    bool lastRecordedStateValid;
    bool recordedLightsSynced;
    bool projectionDirty;
    unsigned long long jobReplayTicks;
    unsigned listMode;
    unsigned wordReserve;
#ifdef GTASA_3DS_TEST_HARNESS
    unsigned frame;
    unsigned totalFrames;
    unsigned mismatchLogs;
#endif
    unsigned recordCount;
    unsigned drawCount;
    unsigned atomicCount;
    PortFarRecords records;
    RenderState lastRecordedState;
    u32 *farBuffer;
    u32 *writerBuffer;
    u32 writerOffset;
    u32 writerSize;
#ifdef GTASA_3DS_TEST_HARNESS
    u32 *mainBuffer;
    u32 mainOffset;
#endif
    RenderContext start;
    RenderContext context;
    C3D_FVec startFloats[C3D_FVUNIF_COUNT];
    C3D_IVec startInts[C3D_IVUNIF_COUNT];
    C3D_FVec floats[C3D_FVUNIF_COUNT];
    C3D_IVec ints[C3D_IVUNIF_COUNT];
    u16 startBools;
    u16 bools;
#ifdef GTASA_3DS_TEST_HARNESS
    FarVerifyStats stats;
#endif
    FarListStats listStats;
};
FarVerifyState farVerify;

void DeferFarList();
void FlushFarList();
void CollectFarList();
void RestoreFarBreakState(bool hadObject);
void FlushDirtyFarProjection();

void FarBreak(FarBreakReason reason)
{
    if (!farVerify.recording)
        return;
    bool hadObject = mainContext.objectValid;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = true;
    farVerify.lastRecordedStateValid = false;
    farVerify.recordedLightsSynced = false;
#ifdef GTASA_3DS_TEST_HARNESS
    farVerify.stats.breaks[reason]++;
#endif
    if (farVerify.listMode) {
        farVerify.listStats.breaks++;
        farVerify.listStats.breaksByReason[reason]++;
        if (farVerify.listMode == PORT_FAR_LIST_WORKER &&
            (reason == FAR_BREAK_PLAIN || reason == FAR_BREAK_FULL))
            DeferFarList();
        else
            FlushFarList();
        if (reason != FAR_BREAK_DIRECT && reason != FAR_BREAK_PART)
            RestoreFarBreakState(hadObject);
        FlushDirtyFarProjection();
    } else {
        farVerify.projectionDirty = false;
    }
}

u32 FarRecordWordReserve(FarRecordTag tag)
{
    if (tag == FAR_RECORD_OBJECT)
        return FAR_WORDS_PER_OBJECT_RESERVE;
    if (tag == FAR_RECORD_LIGHTS)
        return FAR_WORDS_PER_LIGHTS_RESERVE;
    if (tag == FAR_RECORD_DRAW)
        return FAR_WORDS_PER_DRAW_RESERVE;
    if (tag == FAR_RECORD_PROJECTION)
        return FAR_WORDS_PER_PROJECTION_RESERVE;
    return 0;
}

void *FarReserveWithBudget(FarRecordTag tag, uint32_t bytes, u32 reserve, u32 draws)
{
    if (!farVerify.recording)
        return NULL;
    if (!farVerify.listMode)
        reserve = 0;
    if (reserve && (reserve > FAR_BUFFER_WORDS - GX_RESERVED_WORDS ||
                    farVerify.wordReserve > FAR_BUFFER_WORDS - GX_RESERVED_WORDS - reserve)) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    PortFarRecords &records = farVerify.records;
    if (!records.storage || records.used > records.capacity || bytes > records.capacity - records.used) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    size_t size = PortFarRecordSize(bytes);
    if (size < bytes || size > records.capacity - records.used) {
        FarBreak(FAR_BREAK_FULL);
        return NULL;
    }
    uint8_t *out = records.storage + records.used;
    uint32_t rawTag = (uint32_t)tag;
    memcpy(out, &rawTag, sizeof(rawTag));
    memcpy(out + sizeof(rawTag), &bytes, sizeof(bytes));
    if (size > 2 * sizeof(uint32_t) + bytes)
        memset(out + 2 * sizeof(uint32_t) + bytes, 0, size - 2 * sizeof(uint32_t) - bytes);
    records.used += size;
    farVerify.wordReserve += reserve;
    farVerify.recordCount++;
    farVerify.drawCount += draws;
    return out + 2 * sizeof(uint32_t);
}

void *FarReserve(FarRecordTag tag, uint32_t bytes)
{
    return FarReserveWithBudget(tag, bytes, FarRecordWordReserve(tag), tag == FAR_RECORD_DRAW ? 1u : 0u);
}

template <typename T> void FarAppend(FarRecordTag tag, const T &data)
{
    void *slot = FarReserve(tag, (uint32_t)sizeof(data));
    if (slot)
        memcpy(slot, &data, sizeof(data));
}

void FarAppendObject(const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3])
{
    if (!farVerify.recording)
        return;
    FarObjectRecord *record = (FarObjectRecord *)FarReserve(FAR_RECORD_OBJECT, sizeof(FarObjectRecord));
    if (!record)
        return;
    memcpy(record->model, model, sizeof(record->model));
    memcpy(record->translation, translation, sizeof(record->translation));
    memcpy(record->posOffset, posOffset, sizeof(record->posOffset));
    memcpy(record->posScale, posScale, sizeof(record->posScale));
}

void FarAppendLights(const PortWorldLights *lights)
{
    if (!farVerify.recording)
        return;
    if (!lights) {
        uint8_t *slot = (uint8_t *)FarReserve(FAR_RECORD_LIGHTS, 4);
        if (slot)
            memset(slot, 0, 4);
        return;
    }
    int dirCount = lights->directionals < PORT_MAX_DIRECTIONALS ? lights->directionals : PORT_MAX_DIRECTIONALS;
    if (dirCount < 0)
        dirCount = 0;
    int locCount = lights->locals < PORT_MAX_LOCALS ? lights->locals : PORT_MAX_LOCALS;
    if (locCount < 0)
        locCount = 0;
    uint32_t payloadBytes = (uint32_t)(sizeof(FarLightsHeader) +
                                       (size_t)dirCount * (sizeof(RwV3d) + sizeof(RwRGBAReal)) +
                                       (size_t)locCount * sizeof(PortLocalLight));
    uint8_t *slot = (uint8_t *)FarReserve(FAR_RECORD_LIGHTS, payloadBytes);
    if (!slot)
        return;
    FarLightsHeader hdr;
    hdr.present = 1;
    hdr.directionals = (RwUInt8)dirCount;
    hdr.locals = (RwUInt8)locCount;
    hdr.pad = 0;
    hdr.ambient = lights->ambient;
    memcpy(slot, &hdr, sizeof(hdr));
    uint8_t *cursor = slot + sizeof(hdr);
    if (dirCount > 0) {
        memcpy(cursor, lights->direction, (size_t)dirCount * sizeof(RwV3d));
        cursor += (size_t)dirCount * sizeof(RwV3d);
        memcpy(cursor, lights->color, (size_t)dirCount * sizeof(RwRGBAReal));
        cursor += (size_t)dirCount * sizeof(RwRGBAReal);
    }
    if (locCount > 0)
        memcpy(cursor, lights->local, (size_t)locCount * sizeof(PortLocalLight));
}

void EnsureFarCore2Checked()
{
    if (farVerify.core2Checked)
        return;
    bool new3ds = false;
    bool isNew3ds = R_SUCCEEDED(APT_CheckNew3DS(&new3ds)) && new3ds;
    bool core0Only = PortTestCore0Requested();
    bool skinInline = PortTestSkinInlineRequested();
    farVerify.core2Available = isNew3ds && !core0Only && !skinInline;
    farVerify.core2Checked = true;
}

void PrepareDirectComponents();
void StartFarVerify()
{
    PrepareDirectComponents();
    farVerify.records.storage = (uint8_t *)malloc(FAR_RECORD_CAPACITY);
    farVerify.records.capacity = FAR_RECORD_CAPACITY;
    farVerify.farBuffer = (u32 *)linearAlloc(FAR_BUFFER_WORDS * sizeof(u32));
    if (!farVerify.records.storage || !farVerify.farBuffer)
        PortDiagFailure("far verify buffers", NULL, 0);
    EnsureFarCore2Checked();
    if (!farVerify.listModeExplicit)
        farVerify.listMode = PortFarDefaultListMode(farVerify.core2Available, false, false);
    else
        farVerify.listMode = PortFarEffectiveListMode(farVerify.listMode, farVerify.core2Available);
}

void StopFarVerify()
{
    CollectFarList();
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    free(farVerify.records.storage);
    farVerify.records.storage = NULL;
    farVerify.records.capacity = 0;
    farVerify.records.used = 0;
    if (farVerify.farBuffer) {
        linearFree(farVerify.farBuffer);
        farVerify.farBuffer = NULL;
    }
}

// Room for words, keeping the frame-end reserve
bool DirectRoom(RenderContext &c, u32 words)
{
    if (!c.direct.lost && PortGpuRoom(c.writer, words))
        return true;
    c.direct.lost = true;
    return false;
}

// One register write, masked bytes
inline void Emit(RenderContext &c, u32 reg, u32 mask, u32 value)
{
    PortGpuEmit(c.writer, reg, mask, value);
}

// Values to one register, or consecutive ones
// - as GPUCMD_Add: pad when count is even
inline void EmitWrites(RenderContext &c, u32 reg, bool incremental, const u32 *values, u32 count)
{
    PortGpuEmitWrites(c.writer, reg, incremental, values, count);
}

// Float uniforms id onward, w z y x order
// - citro3d's copy holds them either way
void SetFloatUniforms(RenderContext &c, int id, const C3D_FVec *values, int count)
{
    if (!c.direct.active) {
        memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, id, count), values, count * sizeof(C3D_FVec));
        return;
    }
    memcpy(c.floatUniforms + id, values, count * sizeof(C3D_FVec));
    if (!DirectRoom(c, 8 + count * 4))
        return;
    Emit(c, GPUREG_VSH_FLOATUNIFORM_CONFIG, 0xF, 0x80000000u | (u32)id);
    EmitWrites(c, GPUREG_VSH_FLOATUNIFORM_DATA, false, (const u32 *)values, (u32)count * 4);
}

void SetFloatUniform(RenderContext &c, int id, float x, float y, float z, float w)
{
    C3D_FVec value;
    value.x = x;
    value.y = y;
    value.z = z;
    value.w = w;
    SetFloatUniforms(c, id, &value, 1);
}

void SetMatrixUniform(RenderContext &c, int id, const C3D_Mtx *matrix, int rows)
{
    SetFloatUniforms(c, id, matrix->r, rows);
}

// Upload any deferred far-pass projection update using direct or citro3d path safely.
void FlushDirtyFarProjection()
{
    if (!farVerify.projectionDirty)
        return;
    if (mainContext.direct.active && !mainContext.writer.open)
        memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, projectionUniform, 4), mainContext.view.projection[0].r,
               4 * sizeof(C3D_FVec));
    else
        SetMatrixUniform(mainContext, projectionUniform, &mainContext.view.projection[0], 4);
    mainContext.projectionProgram = PROGRAM_WORLD;
    farVerify.projectionDirty = false;
}

// Bool register written at the next draw
void SetBoolUniform(RenderContext &c, int id, bool value)
{
    if (!c.direct.active) {
        C3D_BoolUnifSet(GPU_VERTEX_SHADER, id, value);
        return;
    }
    u16 bit = (u16)BIT(id - 0x68);
    u16 bits = value ? *c.boolUniforms | bit : *c.boolUniforms & ~bit;
    if (bits == *c.boolUniforms)
        return;
    *c.boolUniforms = bits;
    c.direct.boolsPending = true;
}

void SetIntUniform(RenderContext &c, int id, int x, int y, int z, int w)
{
    if (!c.direct.active) {
        C3D_IVUnifSet(GPU_VERTEX_SHADER, id, x, y, z, w);
        return;
    }
    C3D_IVec packed = IVec_Pack(x, y, z, w);
    c.intUniforms[id - 0x60] = packed;
    if (DirectRoom(c, 2))
        Emit(c, GPUREG_VSH_INTUNIFORM_I0 + (id - 0x60), 0xF, packed);
}

void EmitTextureWords(RenderContext &c, int unit, const C3D_Tex *texture, u32 border, u32 dim, u32 param,
                      u32 lodParam, u8 fmt, u32 address)
{
    static const u32 firstRegister[3] = {GPUREG_TEXUNIT0_BORDER_COLOR, GPUREG_TEXUNIT1_BORDER_COLOR,
                                         GPUREG_TEXUNIT2_BORDER_COLOR};
    static const u32 typeRegister[3] = {GPUREG_TEXUNIT0_TYPE, GPUREG_TEXUNIT1_TYPE, GPUREG_TEXUNIT2_TYPE};
    if (!DirectRoom(c, 10))
        return;
    u32 values[5] = {border, dim, param, lodParam, address >> 3};
    EmitWrites(c, firstRegister[unit], true, values, 5);
    Emit(c, typeRegister[unit], 0xF, fmt & 0xF);
    c.direct.unitTexture[unit] = (C3D_Tex *)texture;
    c.direct.changedUnits |= (u8)BIT(unit);
    c.direct.cachePending = true;
}

void EmitTexture(RenderContext &c, int unit, const C3D_Tex *texture)
{
    u32 address = texture == &whiteTexture ? whiteTexturePhysAddress
                  : texture == &fogRamp    ? fogRampPhysAddress
                                           : 0;
    if (!address)
        address = osConvertVirtToPhys(texture->data);
    EmitTextureWords(c, unit, texture, texture->border, texture->dim, texture->param, texture->lodParam,
                     (u8)(texture->fmt & 0xF), address);
}

// Updates one TEV stage when dirty; colour-only changes emit one register
void SetStage(RenderContext &c, int id, const C3D_TexEnv &environment)
{
    if (!c.direct.active) {
        *C3D_GetTexEnv(id) = environment;
    } else if (!(c.direct.stageValid & BIT(id)) || memcmp(&c.direct.stage[id], &environment, sizeof(environment))) {
        // Words: source, operand, combiner, colour, scale
        const u32 *held = (const u32 *)&c.direct.stage[id];
        const u32 *wanted = (const u32 *)&environment;
        bool colour = (c.direct.stageValid & BIT(id)) && held[0] == wanted[0] && held[1] == wanted[1] &&
                      held[2] == wanted[2] && held[4] == wanted[4];
        if (!DirectRoom(c, colour ? 2 : 6))
            return;
        // Stages 4 and 5 follow a gap
        u32 reg = GPUREG_TEXENV0_SOURCE + (id < 4 ? id : id + 2) * 8;
        if (colour)
            Emit(c, reg + 3, 0xF, environment.color);
        else
            EmitWrites(c, reg, true, (const u32 *)&environment, 5);
        c.direct.changedStages |= (u8)BIT(id);
    }
    c.direct.stage[id] = environment;
    c.direct.stageValid |= (u8)BIT(id);
}

// Effect registers, as C3Di_EffectBind writes them
void SetCull(RenderContext &c, GPU_CULLMODE mode)
{
    if (!c.direct.active) {
        C3D_CullFace(mode);
    } else if (DirectRoom(c, 2)) {
        Emit(c, GPUREG_FACECULLING_CONFIG, 0xF, mode & 3);
        c.direct.effects |= EFFECT_CULL;
    }
}

void SetBlend(RenderContext &c, GPU_BLENDFACTOR source, GPU_BLENDFACTOR destination)
{
    if (!c.direct.active) {
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, source, destination, source, destination);
    } else if (DirectRoom(c, 2)) {
        // Colour operation stays blend: unchanged
        Emit(c, GPUREG_BLEND_FUNC, 0xF,
             GPU_BLEND_ADD | (GPU_BLEND_ADD << 8) | (source << 16) | (destination << 20) | (source << 24) |
                 ((u32)destination << 28));
        c.direct.effects |= EFFECT_BLEND;
    }
}

void SetAlphaTest(RenderContext &c, bool enable, GPU_TESTFUNC function, int reference)
{
    if (!c.direct.active) {
        C3D_AlphaTest(enable, function, reference);
    } else if (DirectRoom(c, 2)) {
        Emit(c, GPUREG_FRAGOP_ALPHA_TEST, 0xF, (enable ? 1 : 0) | ((function & 7) << 4) | ((u32)reference << 8));
        c.direct.effects |= EFFECT_ALPHA;
    }
}

void SetDepthTest(RenderContext &c, bool enable, GPU_TESTFUNC function, GPU_WRITEMASK writeMask)
{
    if (!c.direct.active) {
        C3D_DepthTest(enable, function, writeMask);
    } else if (DirectRoom(c, 4)) {
        Emit(c, GPUREG_DEPTH_COLOR_MASK, 0xF, (enable ? 1 : 0) | ((function & 7) << 4) | ((u32)writeMask << 8));
        // As C3Di_EffectBind: gas depth function too
        Emit(c, GPUREG_GAS_DELTAZ_DEPTH, 0x8, (u32)GPU_MAKEGASDEPTHFUNC(function & 7) << 24);
        c.direct.effects |= EFFECT_DEPTH;
    }
}

void SetStencil(RenderContext &c, bool enable, GPU_TESTFUNC function, int reference, int mask, int writeMask,
                GPU_STENCILOP fail, GPU_STENCILOP zFail, GPU_STENCILOP pass)
{
    // Mask stencil parameters to 8 bits so bitfield packing cannot clobber neighbours
    int refByte = reference & 0xff;
    int maskByte = mask & 0xff;
    int writeByte = writeMask & 0xff;
    if (!c.direct.active) {
        C3D_StencilTest(enable, function, refByte, maskByte, writeByte);
        C3D_StencilOp(fail, zFail, pass);
    } else if (DirectRoom(c, 4)) {
        Emit(c, GPUREG_STENCIL_TEST, 0xF,
             (enable ? 1 : 0) | ((function & 7) << 4) | ((u32)writeByte << 8) | ((u32)refByte << 16) |
                 ((u32)maskByte << 24));
        Emit(c, GPUREG_STENCIL_OP, 0xF, fail | (zFail << 4) | (pass << 8));
        c.direct.effects |= EFFECT_STENCIL;
    }
}

void SetWorldAttributes();
void WriteDirectComponents(RenderContext &c, int layout);

// Direct writes from here; citro3d's pending state first
void EnterDirect(RenderContext &c)
{
    if (c.direct.active)
        return;
    static bool openLogged;
    if (c.writer.open && !openLogged) {
        PortDiagEvent("gpu writer", "already open entering direct mode");
        openLogged = true;
    }
    // Sync citro3d to FLOAT_5 when layout or component validity requires refresh
    if (c.native.vertexLayout != PORT_WORLD_LAYOUT_FLOAT_5 || !c.direct.componentsValid) {
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    }
    C3Di_UpdateContext();
    c.direct.layout = PORT_WORLD_LAYOUT_FLOAT_5;
    c.direct.componentsValid = true;
    // Open direct writer only after C3Di_UpdateContext advances citro3d's command offset
    PortGpuOpen(c.writer);
    c.direct.active = true;
    c.direct.drawn = false;
    // citro3d enables each unit holding a texture
    c.direct.units = c.boundUnits;
    if (c.main)
        PortCountersChange(PORT_CHANGE_HANDOVER);
}

// Back to citro3d: its context takes the GPU's state
// - rebinds and stages are sent again: harmless
void ExitDirect(RenderContext &c)
{
    if (!c.direct.active)
        return;
    // Flush any active far recording while the direct command writer is still open.
    if (c.main)
        FarBreak(FAR_BREAK_DIRECT);
    // Restore FLOAT_5 vertex attributes so GPU hardware matches citro3d's expected state
    if ((!c.direct.componentsValid || c.direct.layout != PORT_WORLD_LAYOUT_FLOAT_5) && DirectRoom(c, 14))
        WriteDirectComponents(c, PORT_WORLD_LAYOUT_FLOAT_5);
    // Publish direct commands to citro3d's offset before citro3d emits further commands
    PortGpuCommit(c.writer);
    c.direct.active = false;
    // As C3D_DrawElements: the target needs a flush
    if (c.direct.drawn)
        __C3D_Context.flags |= BIT(1);
    for (int unit = 0; unit < 3; unit++)
        if (c.direct.changedUnits & BIT(unit))
            C3D_TexBind(unit, c.direct.unitTexture[unit] ? c.direct.unitTexture[unit] : &whiteTexture);
    if (c.direct.farDirty) {
        if (!(c.direct.changedUnits & BIT(0)))
            C3D_TexBind(0, c.native.texture ? c.native.texture : &whiteTexture);
        if (!(c.direct.changedUnits & BIT(1)))
            C3D_TexBind(1, &fogRamp);
        if (!(c.direct.changedUnits & BIT(2)))
            C3D_TexBind(2, c.passTexture ? c.passTexture : &whiteTexture);
    } else if (c.direct.cachePending && !(c.direct.changedUnits & BIT(0))) {
        C3D_TexBind(0, c.native.texture ? c.native.texture : &whiteTexture);
    }
    for (int id = 0; id < 6; id++)
        if (c.direct.changedStages & BIT(id))
            C3D_SetTexEnv(id, &c.direct.stage[id]);
    if (c.direct.changedStages)
        c.native.pedCombinerValid = false;
    // The native cache holds what was written
    if (c.direct.effects & EFFECT_CULL)
        C3D_CullFace(c.native.cullMode);
    if (c.direct.effects & EFFECT_BLEND)
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, c.native.sourceBlend, c.native.destBlend, c.native.sourceBlend,
                       c.native.destBlend);
    if (c.direct.effects & EFFECT_ALPHA)
        C3D_AlphaTest(c.native.alphaTest, c.native.alphaFunction, c.native.alphaReference);
    if (c.direct.effects & EFFECT_DEPTH)
        C3D_DepthTest(c.native.depthTest, c.native.depthFunction, c.native.writeMask);
    if (c.direct.effects & EFFECT_STENCIL) {
        C3D_StencilTest(c.native.stencil, c.native.stencilFunction, c.native.stencilReference & 0xff,
                        c.native.stencilMask & 0xff, c.native.stencilWriteMask & 0xff);
        C3D_StencilOp(c.native.stencilFail, c.native.stencilZFail, c.native.stencilPass);
    }
    // Not on the GPU yet: citro3d sends it
    if (c.direct.boolsPending)
        C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] = true;
    // citro3d's buffer info and direct sampler params are not synced with GPU
    if ((c.direct.changedUnits & BIT(0)) || c.direct.farDirty || c.direct.cachePending)
        c.native.textureValid = false;
    if ((c.direct.changedUnits & BIT(2)) || c.direct.farDirty)
        c.passTextureValid = false;
    c.native.bufferValid = false;
    c.objectNormalsValid = false;
    c.objectCameraNormalsValid = false;
    c.lastSpecToLightValid = false;
    c.lastSpecColorValid = false;
    c.lastEnvColorValid = false;
    c.direct.changedUnits = 0;
    c.direct.changedStages = 0;
    c.direct.effects = 0;
    c.direct.boolsPending = false;
    c.direct.cachePending = false;
    c.direct.farDirty = false;
}

// Encode PICA200 vertex buffer padding components in 4-to-16-byte chunks
void WorldBufferPad(u32 rest, u32 *order, u32 *components)
{
    while (rest) {
        u32 pad = rest > 16 ? 16 : rest;
        *order |= (0xBu + pad / 4) << (4 * *components);
        (*components)++;
        rest -= pad;
    }
}

// Build PICA200 attribute permutation and stride config for world vertex buffer 0:
// - skipped vertex fields and trailing stride bytes become padding components
void WorldBufferLayout(u32 stride, u32 *permutation, u32 *config)
{
    u32 order = 0;
    u32 components = 0;
    u32 rest = 0;
    if (!vpath.fields) {
        order = WORLD_BUFFER_PERMUTATION & ((1u << (4 * vpath.attributes)) - 1);
        components = (u32)vpath.attributes;
        rest = stride - FIELD_BYTES[vpath.attributes];
    } else {
        for (int field = 0; field < 5; field++) {
            if (!WorldFieldLoaded(field)) {
                rest += FIELD_BYTES[field + 1] - FIELD_BYTES[field];
                continue;
            }
            WorldBufferPad(rest, &order, &components);
            rest = 0;
            order |= (u32)field << (4 * components);
            components++;
        }
    }
    WorldBufferPad(rest, &order, &components);
    *permutation = order;
    *config = (stride << 16) | (components << 28);
}

void LogPathFigures(RenderContext &c)
{
    unsigned frames = c.pathFigures.frames;
    if (frames) {
        char detail[200];
        snprintf(detail, sizeof(detail),
                 "path attr=%d fields=%d pack=%d vram=%d index=%d list=%d cull=%d clip=%d tris=%d frames=%u draws=%llu "
                 "verts=%llu fetch=%llu footprint=%llu ibytes=%llu arena=%llu",
                 vpath.attributes, vpath.fields, vpath.pack, vpath.vram, vpath.indexBits, vpath.lists, vpath.cull,
                 vpath.clip, vpath.percent, frames, c.pathFigures.draws / frames, c.pathFigures.vertices / frames,
                 c.pathFigures.fetched / frames, c.pathFigures.footprint / frames, c.pathFigures.indices / frames,
                 c.pathFigures.arenaDraws / frames);
        PortDiagEvent("gpu cost", detail);
    }
    memset(&c.pathFigures, 0, sizeof(c.pathFigures));
}

void CloseCopies()
{
    if (!copies.arena)
        return;
    unsigned frames = copies.frames ? copies.frames : 1;
    char detail[200];
    snprintf(detail, sizeof(detail),
             "copies %s frames=%u draws=%u copied=%u fallback=%u narrow=%u lists=%u gone=%u bytes=%lu/%lu stride=%lu",
             copies.vram ? "vram" : "linear", copies.frames, copies.draws / frames, copies.copied,
             copies.fallbacks / frames, copies.narrowed, copies.listed, copies.gone, (unsigned long)copies.used,
             (unsigned long)copies.size, (unsigned long)copies.stride);
    PortDiagEvent("gpu cost", detail);
    if (copies.vram)
        vramFree(copies.arena);
    else
        linearFree(copies.arena);
    free(copies.indices);
    free(copies.vertices);
    memset(&copies, 0, sizeof(copies));
}

void OpenCopies()
{
    if (!vpath.pack && !vpath.vram && vpath.indexBits == 16 && !vpath.lists)
        return;
    copies.indices = (IndexCopy *)calloc(COPY_SLOTS, sizeof(IndexCopy));
    copies.vertices = (VertexCopy *)calloc(COPY_SLOTS, sizeof(VertexCopy));
    size_t size = COPY_LINEAR_BYTES;
    if (vpath.vram) {
        size_t room = vramSpaceFree();
        size = room > COPY_VRAM_SPARE ? room - COPY_VRAM_SPARE : 0;
        if (size > COPY_VRAM_BYTES)
            size = COPY_VRAM_BYTES;
    }
    // - smaller by a step until a block fits
    while (copies.indices && copies.vertices && size >= COPY_MIN_BYTES && !copies.arena) {
        copies.arena = (RwUInt8 *)(vpath.vram ? vramAlloc(size) : linearAlloc(size));
        if (!copies.arena)
            size -= COPY_STEP_BYTES;
    }
    if (!copies.arena) {
        free(copies.indices);
        free(copies.vertices);
        memset(&copies, 0, sizeof(copies));
        PortDiagEvent("gpu cost", vpath.vram ? "copies refused vram" : "copies refused linear");
        return;
    }
    copies.size = size;
    copies.vram = vpath.vram;
    copies.stride = vpath.pack ? FIELD_BYTES[vpath.attributes] : sizeof(PortWorldVertex);
}

void *CopyAlloc(size_t bytes)
{
    size_t aligned = (bytes + 15) & ~(size_t)15;
    if (aligned > copies.size - copies.used)
        return NULL;
    void *memory = copies.arena + copies.used;
    copies.used += aligned;
    return memory;
}

unsigned CopySlot(const void *source, RwUInt32 count)
{
    return (((u32)(uintptr_t)source ^ (count * 40503u)) * 2654435761u) >> (32 - COPY_SLOT_BITS);
}

// Copy and optionally transform draw indices in the copy arena:
// - strips and fans expand to triangle lists while dropping degenerate triangles
// - index elements narrow to 8 bits when every index fits under 256
const IndexCopy *CopyIndices(const PortWorldMesh &mesh)
{
    unsigned slot = CopySlot(mesh.indices, mesh.numIndices);
    IndexCopy *entry = NULL;
    for (unsigned probe = 0; probe < COPY_PROBES && !entry; probe++) {
        IndexCopy &candidate = copies.indices[(slot + probe) & (COPY_SLOTS - 1)];
        if (candidate.source == mesh.indices && candidate.sourceCount == mesh.numIndices)
            return &candidate;
        if (!candidate.source)
            entry = &candidate;
    }
    if (!entry)
        return NULL;
    bool list = vpath.lists && mesh.primitive != GPU_TRIANGLES;
    RwUInt32 count =
        list ? PortPipeListIndices(mesh.primitive, mesh.indices, mesh.numIndices, NULL) : mesh.numIndices;
    RwUInt16 maxIndex = 0;
    for (RwUInt32 i = 0; i < mesh.numIndices; i++)
        if (mesh.indices[i] > maxIndex)
            maxIndex = mesh.indices[i];
    RwUInt16 *copy = count ? (RwUInt16 *)CopyAlloc(count * sizeof(RwUInt16)) : NULL;
    if (!copy)
        return NULL;
    if (list)
        PortPipeListIndices(mesh.primitive, mesh.indices, mesh.numIndices, copy);
    else
        memcpy(copy, mesh.indices, count * sizeof(RwUInt16));
    bool narrow = vpath.indexBits == 8 && maxIndex < 256;
    // In place: byte i after reading short i
    if (narrow)
        for (RwUInt32 i = 0; i < count; i++)
            ((RwUInt8 *)copy)[i] = (RwUInt8)copy[i];
    PortGpuFlush(copy, count * (narrow ? 1 : sizeof(RwUInt16)));
    entry->source = mesh.indices;
    entry->sourceCount = mesh.numIndices;
    entry->copy = copy;
    entry->count = count;
    entry->primitive = list ? GPU_TRIANGLES : mesh.primitive;
    entry->narrow = narrow;
    entry->maxIndex = maxIndex;
    copies.copied++;
    copies.narrowed += narrow;
    copies.listed += list;
    return entry;
}

// Cache packed vertex copies up to maxIndex or numVertices at copies.stride:
// - uncounted sources re-copy if a later draw references a higher index
const VertexCopy *CopyVertices(const PortWorldVertex *source, RwUInt16 maxIndex, RwUInt32 numVertices)
{
    unsigned slot = CopySlot(source, 0);
    VertexCopy *entry = NULL;
    for (unsigned probe = 0; probe < COPY_PROBES && !entry; probe++) {
        VertexCopy &candidate = copies.vertices[(slot + probe) & (COPY_SLOTS - 1)];
        if (candidate.source == source) {
            if (candidate.count > maxIndex)
                return &candidate;
            entry = &candidate;
        } else if (!candidate.source) {
            entry = &candidate;
        }
    }
    if (!entry)
        return NULL;
    RwUInt32 count = (RwUInt32)maxIndex + 1;
    if (numVertices > count)
        count = numVertices;
    RwUInt8 *copy = (RwUInt8 *)CopyAlloc(count * copies.stride);
    if (!copy)
        return NULL;
    if (copies.stride == sizeof(PortWorldVertex))
        memcpy(copy, source, count * sizeof(PortWorldVertex));
    else
        for (RwUInt32 i = 0; i < count; i++)
            memcpy(copy + i * copies.stride, source + i, copies.stride);
    PortGpuFlush(copy, count * copies.stride);
    entry->source = source;
    entry->copy = copy;
    entry->count = count;
    copies.copied++;
    return entry;
}

// Emit direct PICA200 draw registers for resolved indexed world geometry:
// - buffer base stays fixed at BUFFER_BASE so buffer switches update offset 0 only
bool WriteDirect(RenderContext &c, const PortWorldMesh &mesh, const DirectGeometry &geometry)
{
    if (c.direct.lost || !DirectRoom(c, 94 + 32 * (geometry.repeats - 1)))
        return false;
    // As C3D_DrawElements: nothing below the base
    if (geometry.indexAddress < BUFFER_BASE)
        return false;
    if (!c.direct.componentsValid || geometry.layout != c.direct.layout)
        WriteDirectComponents(c, geometry.layout);
    if (!c.direct.bufferValid) {
        u32 buffers[36] = {0};
        buffers[0] = geometry.vertexAddress - BUFFER_BASE;
        buffers[1] = geometry.permutation;
        buffers[2] = geometry.config;
        Emit(c, GPUREG_ATTRIBBUFFERS_LOC, 0xF, BUFFER_BASE >> 3);
        EmitWrites(c, GPUREG_ATTRIBBUFFER0_OFFSET, true, buffers, 36);
        c.direct.bufferValid = true;
        c.direct.vertexBuffer = geometry.vertices;
        c.direct.bufferStride = geometry.stride;
        if (c.main)
            PortCountersChange(PORT_CHANGE_BUFFER);
    } else {
        if (c.direct.vertexBuffer != geometry.vertices) {
            Emit(c, GPUREG_ATTRIBBUFFER0_OFFSET, 0xF, geometry.vertexAddress - BUFFER_BASE);
            c.direct.vertexBuffer = geometry.vertices;
            if (c.main)
                PortCountersChange(PORT_CHANGE_BUFFER);
        }
        if (c.direct.bufferStride != geometry.stride) {
            u32 layout[2] = {geometry.permutation, geometry.config};
            EmitWrites(c, GPUREG_ATTRIBBUFFER0_CONFIG1, true, layout, 2);
            c.direct.bufferStride = geometry.stride;
        }
    }
    // Update enabled texture units (excluding unit 1 when fog is off) and clear cache
    u8 units = geometry.unitOff ? (u8)(c.boundUnits & ~BIT(1)) : c.boundUnits;
    if (c.direct.cachePending || c.direct.units != units) {
        if (c.direct.units != units) {
            Emit(c, GPUREG_TEXUNIT_CONFIG, 0x1, units);
            c.direct.units = units;
        }
        Emit(c, GPUREG_TEXUNIT_CONFIG, 0x4, BIT(16));
        c.direct.cachePending = false;
    }
    if (c.direct.boolsPending) {
        Emit(c, GPUREG_VSH_BOOLUNIFORM, 0xF, 0x7FFF0000u | *c.boolUniforms);
        c.direct.boolsPending = false;
    }
    // Diagnostic tris override may repeat the draw to measure triangle throughput
    bool triangles = geometry.primitive == GPU_TRIANGLES;
    u32 indexType = geometry.narrow ? C3D_UNSIGNED_BYTE : C3D_UNSIGNED_SHORT;
    for (int repeat = 0; repeat < geometry.repeats; repeat++) {
        Emit(c, GPUREG_PRIMITIVE_CONFIG, 0x2, triangles ? GPU_GEOMETRY_PRIM : geometry.primitive);
        Emit(c, GPUREG_RESTART_PRIMITIVE, 0xF, 1);
        Emit(c, GPUREG_INDEXBUFFER_CONFIG, 0xF, (geometry.indexAddress - BUFFER_BASE) | (indexType << 31));
        Emit(c, GPUREG_NUMVERTICES, 0xF, geometry.drawn);
        Emit(c, GPUREG_VERTEX_OFFSET, 0xF, 0);
        if (triangles) {
            Emit(c, GPUREG_GEOSTAGE_CONFIG, 0x2, 0x100);
            Emit(c, GPUREG_GEOSTAGE_CONFIG2, 0x2, 0x100);
        }
        Emit(c, GPUREG_START_DRAW_FUNC0, 0x1, 0);
        Emit(c, GPUREG_DRAWELEMENTS, 0xF, 1);
        Emit(c, GPUREG_START_DRAW_FUNC0, 0x1, 1);
        if (triangles) {
            Emit(c, GPUREG_GEOSTAGE_CONFIG, 0x2, 0);
            Emit(c, GPUREG_GEOSTAGE_CONFIG2, 0x2, 0);
        }
        // Post-vertex cache clear, written twice as citro3d does
        Emit(c, GPUREG_VTX_FUNC, 0xF, 1);
        Emit(c, GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
        Emit(c, GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
    }
    c.submitted.primitive = geometry.primitive;
    c.submitted.indices = geometry.drawn;
    c.submitted.repeats = geometry.repeats;
    c.pathFigures.draws += geometry.repeats;
    c.pathFigures.vertices += mesh.numVertices;
    c.pathFigures.fetched += (unsigned long long)mesh.numVertices * geometry.fetchedBytes;
    c.pathFigures.footprint += (unsigned long long)mesh.numVertices * geometry.stride;
    c.pathFigures.indices += (unsigned long long)geometry.drawn * geometry.repeats * (geometry.narrow ? 1 : 2);
    c.pathFigures.arenaDraws += geometry.indices != mesh.indices;
    c.direct.drawn = true;
    if (c.main) {
        if (geometry.four) {
            c.components.fourDraws++;
            c.components.fourVertices += mesh.numVertices;
        } else {
            c.components.fiveDraws++;
            c.components.fiveVertices += mesh.numVertices;
        }
        PortCountersDirectDraw();
    }
    return true;
}

// Resolve direct geometry with optional diagnostic arena copies, then emit draw commands
bool DrawDirect(RenderContext &c, const PortWorldMesh &mesh)
{
    // Fast path for standard 32-byte float meshes such as vehicle bodies and panels.
    if (!copies.arena && !PortWorldLayoutPacked(mesh.vertexLayout) && vpath.attributes == 5 && vpath.fields == 0 &&
        vpath.percent == 100) {
        DirectGeometry geometry;
        geometry.vertices = mesh.vertices;
        geometry.indices = mesh.indices;
        geometry.vertexAddress = mesh.vertexPhysAddr ? mesh.vertexPhysAddr : osConvertVirtToPhys(mesh.vertices);
        geometry.indexAddress = mesh.indexPhysAddr ? mesh.indexPhysAddr : osConvertVirtToPhys(mesh.indices);
        geometry.permutation = WORLD_BUFFER_PERMUTATION;
        geometry.config = WORLD_BUFFER_CONFIG;
        geometry.fetchedBytes = sizeof(PortWorldVertex);
        geometry.count = mesh.numIndices;
        geometry.drawn = mesh.numIndices;
        geometry.stride = sizeof(PortWorldVertex);
        geometry.primitive = mesh.primitive;
        geometry.repeats = 1;
        geometry.narrow = false;
        geometry.unitOff = gpuCost.unitOff;
        geometry.four = false;
        geometry.layout = PORT_WORLD_LAYOUT_FLOAT_5;
        return WriteDirect(c, mesh, geometry);
    }
    DirectGeometry geometry = {0};
    geometry.vertices = mesh.vertices;
    geometry.indices = mesh.indices;
    geometry.count = mesh.numIndices;
    geometry.primitive = mesh.primitive;
    geometry.layout = PortWorldLayoutPacked(mesh.vertexLayout) ? mesh.vertexLayout : PORT_WORLD_LAYOUT_FLOAT_5;
    geometry.four = PortWorldLayoutFour(geometry.layout);
    geometry.stride = sizeof(PortWorldVertex);
    if (copies.arena && mesh.lastingIndices) {
        bool wantVertices =
            (vpath.pack || vpath.vram) && mesh.lastingVertices && !PortWorldLayoutPacked(geometry.layout);
        const IndexCopy *indexCopy = CopyIndices(mesh);
        const VertexCopy *vertexCopy =
            indexCopy && wantVertices
                ? CopyVertices((const PortWorldVertex *)mesh.vertices, indexCopy->maxIndex, mesh.numVertices)
                : NULL;
        if (indexCopy) {
            geometry.indices = indexCopy->copy;
            geometry.count = indexCopy->count;
            geometry.primitive = indexCopy->primitive;
            geometry.narrow = indexCopy->narrow;
        }
        if (vertexCopy) {
            geometry.vertices = vertexCopy->copy;
            geometry.stride = copies.stride;
        }
        copies.draws++;
        if (!indexCopy || (wantVertices && !vertexCopy))
            copies.fallbacks++;
    }
    geometry.drawn = geometry.count;
    if (vpath.percent == 50) {
        RwUInt32 half = geometry.primitive == GPU_TRIANGLES ? geometry.count / 6 * 3 : geometry.count / 2;
        if (half >= 3)
            geometry.drawn = half;
    }
    geometry.repeats = vpath.percent == 200 ? 2 : 1;
    geometry.vertexAddress =
        (geometry.vertices == mesh.vertices && mesh.vertexPhysAddr) ? mesh.vertexPhysAddr
                                                                    : osConvertVirtToPhys(geometry.vertices);
    geometry.indexAddress =
        (geometry.indices == mesh.indices && mesh.indexPhysAddr) ? mesh.indexPhysAddr
                                                                 : osConvertVirtToPhys(geometry.indices);
    if (PortWorldLayoutPacked(geometry.layout)) {
        PortWorldLayoutBuffer(geometry.layout, &geometry.permutation, &geometry.config, &geometry.stride,
                              &geometry.fetchedBytes);
    } else {
        WorldBufferLayout(geometry.stride, &geometry.permutation, &geometry.config);
        geometry.fetchedBytes = WorldFetchedBytes();
    }
    geometry.unitOff = gpuCost.unitOff;
    return WriteDirect(c, mesh, geometry);
}

#ifdef GTASA_3DS_TEST_HARNESS
// Hash the completed frame's colour buffer across 8 50-column screen strips:
// - safe to read here because C3D_FrameBegin ensures the GPU finished rendering
void LogCompareHash(RenderContext &c)
{
    const int STRIPS = 8;
    const unsigned STRIP_PIXELS = (unsigned)(topTargetWidth * topTargetHeight) / STRIPS;
    const u32 *pixels = (const u32 *)topTarget->frameBuf.colorBuf;
    u32 hash = 2166136261u;
    char strips[STRIPS * 9 + 1];
    for (int strip = 0; strip < STRIPS; strip++) {
        u32 part = 2166136261u;
        for (unsigned i = strip * STRIP_PIXELS; i < (strip + 1) * STRIP_PIXELS; i++) {
            hash = (hash ^ pixels[i]) * 16777619u;
            part = (part ^ pixels[i]) * 16777619u;
        }
        snprintf(strips + strip * 9, 10, "%08lx%s", (unsigned long)part, strip < STRIPS - 1 ? "," : "");
    }
    char detail[224];
    const char *path = compareParts  ? (compare.pendingDirect ? "parts" : "whole")
                       : compareIm2D ? (compare.pendingDirect ? "buffer" : "immediate")
                                     : (compare.pendingDirect ? "direct" : "citro3d");
    snprintf(detail, sizeof(detail), "frame=%d path=%s hash=%08lx strips=%s draws=%u order=%08lx parts=%d",
             compare.pendingLabel, path, (unsigned long)hash, strips, c.frameDrawCount, (unsigned long)c.frameDrawOrder,
             parts.count);
    PortDiagEvent("draw compare", detail);
}
#endif

void BindTexture(RenderContext &c, int unit, C3D_Tex *texture);

// Apply per-frame GPU cost toggles while the GPU is idle:
// - clearing activeProgram forces rebind on use; rebinding unit 1 refreshes citro3d
void BeginCostFrame(RenderContext &c)
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (gpuCost.worldWanted != gpuCost.world) {
        gpuCost.world = gpuCost.worldWanted;
        if (c.activeProgram == PROGRAM_WORLD)
            c.activeProgram = PROGRAM_NONE;
    }
#endif
    bool unitOff = !PortDrawPassOn(PORT_PASS_FOG) && !PortDrawPassOn(PORT_PASS_FOG_UNIT);
    if (unitOff != gpuCost.unitOff) {
        gpuCost.unitOff = unitOff;
        BindTexture(c, 1, &fogRamp);
    }
    // Apply pending vertex-path overrides while idle, rebuilding copy arena when needed
    const VertexPathSwitches &want = vpathWanted;
    bool changed = want.attributes != vpath.attributes || want.fields != vpath.fields || want.pack != vpath.pack ||
                   want.vram != vpath.vram || want.indexBits != vpath.indexBits || want.lists != vpath.lists ||
                   want.cull != vpath.cull || want.clip != vpath.clip || want.percent != vpath.percent ||
                   want.four != vpath.four;
    if (changed)
        LogPathFigures(c);
    bool attributes = want.attributes != vpath.attributes || want.fields != vpath.fields;
    bool copying = want.pack != vpath.pack || want.vram != vpath.vram || want.indexBits != vpath.indexBits ||
                   want.lists != vpath.lists || (want.pack && attributes);
    if (copying)
        CloseCopies();
    vpath = want;
    if (attributes && (c.activeProgram == PROGRAM_WORLD || c.activeProgram == PROGRAM_GRASS))
        c.activeProgram = PROGRAM_NONE;
    if (copying)
        OpenCopies();
    if (copies.arena)
        copies.frames++;
    c.pathFigures.frames++;
}

// Initialize direct rendering mode and clear GPU shadow caches at frame start:
// - shadow caches must reset every frame because APT suspend/restore loses GPU state
void BeginDirectFrame(RenderContext &c)
{
    // Layout check: C3D_FrameBegin set this buffer
    if (!c.direct.refused && (!(__C3D_Context.flags & BIT(0)) || __C3D_Context.cmdBuf != *c.writer.buffer)) {
        c.direct.refused = true;
        PortDiagFailure("direct draws", "citro3d context layout", 0);
    }
#ifdef GTASA_3DS_TEST_HARNESS
    if (compare.pending)
        LogCompareHash(c);
    compare.pending = compare.set && compare.label >= 0;
    compare.pendingDirect = compare.direct;
    compare.pendingLabel = compare.label;
    bool worldCompare = compare.set && !compareIm2D && !compareParts;
    c.direct.frame = (worldCompare ? compare.direct : c.direct.enabled) && !c.direct.refused;
    im2dBuffer = compare.set && compareIm2D ? compare.direct : im2dEnabled;
    parts.frame = compare.set && compareParts ? compare.direct : parts.enabled;
#else
    c.direct.frame = c.direct.enabled && !c.direct.refused;
    im2dBuffer = im2dEnabled;
    parts.frame = parts.enabled;
#endif
    parts.count = 0;
    parts.tailFrame = parts.tail;
    parts.tailSent = 0;
    parts.nextDraws = PARTS_FIRST_DRAWS;
    parts.flushed = 0;
#ifdef GTASA_3DS_TEST_HARNESS
    c.frameDrawOrder = 2166136261u;
    c.frameDrawCount = 0;
#endif
    BeginCostFrame(c);
#ifdef GTASA_3DS_TEST_HARNESS
    compare.set = false;
#endif
    c.direct.stageValid = 0;
    c.direct.bufferValid = false;
    c.direct.lost = false;
}

inline void NoteDraw(RenderContext &c, u32 primitive, u32 count, const void *data)
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (!compare.pending)
        return;
    const u32 words[3] = {primitive, count, (u32)data};
    for (int i = 0; i < 3; i++)
        c.frameDrawOrder = (c.frameDrawOrder ^ words[i]) * 16777619u;
    c.frameDrawCount++;
#else
    (void)c;
    (void)primitive;
    (void)count;
    (void)data;
#endif
}

void BindTexture(RenderContext &c, int unit, C3D_Tex *texture);

#ifndef GTASA_3DS_RENDER_DEBUG
#define GTASA_3DS_RENDER_DEBUG 0
#endif
// Colour debug modes, build-time only (0 off)
// - 1 logs time cycle, uniforms and states
// - 2 texture, 3 vertex colour, 4 lighting only
// - 5 fog amount as grey
// - 6 Im3D, 7 buildings, 8 default atomics only
// - 9 colour filter left of a 16-column strip
const int RENDER_DEBUG = GTASA_3DS_RENDER_DEBUG;
// Mode 9: unfiltered columns from here
const int DEBUG_FILTER_EDGE = DISPLAY_WIDTH - 16;
// Mode 9: colour log interval, keeps game speed
const unsigned DEBUG_REPORT_FRAMES = 64;

RwRGBA debugClearColor;
RwInt32 debugClearMode;

RwUInt16 Read16(const RwUInt8 *data)
{
    return (RwUInt16)data[0] | ((RwUInt16)data[1] << 8);
}

RwUInt32 Read32(const RwUInt8 *data)
{
    return (RwUInt32)data[0] | ((RwUInt32)data[1] << 8) | ((RwUInt32)data[2] << 16) |
           ((RwUInt32)data[3] << 24);
}

RwUInt32 PowerOfTwo(RwUInt32 value)
{
    RwUInt32 result = 8;
    while (result < value && result < MAX_TEXTURE_SIZE)
        result <<= 1;
    return result;
}

inline void InitRasterData(RasterData *data, RwRaster *raster)
{
    memset(data, 0, sizeof(*data));
    data->levels = 1;
    data->refillSlot = -1;
    data->ownerRaster = raster;
}

inline void LinkRasterData(RwRaster *raster, RasterData *data)
{
    data->ownerRaster = raster;
    data->allPrev = NULL;
    data->allNext = rasterDataHead;
    if (rasterDataHead)
        rasterDataHead->allPrev = data;
    rasterDataHead = data;
    raster->privateFlags |= RASTER_HAS_DATA_FLAG;
}

inline void UnlinkRasterData(RwRaster *raster, RasterData *data)
{
    if (data->allPrev)
        data->allPrev->allNext = data->allNext;
    else if (rasterDataHead == data)
        rasterDataHead = data->allNext;
    if (data->allNext)
        data->allNext->allPrev = data->allPrev;
    data->allPrev = NULL;
    data->allNext = NULL;
    data->ownerRaster = NULL;
    if (raster)
        raster->privateFlags &= (RwUInt8)~RASTER_HAS_DATA_FLAG;
}

inline RasterData *FindRasterData(RwRaster *raster)
{
    if (!raster || !(raster->privateFlags & RASTER_HAS_DATA_FLAG))
        return NULL;
    return RWPLUGINOFFSET(RasterData, raster, rasterPluginOffset);
}

inline RasterData *GetRasterData(RwRaster *raster)
{
    if (!raster)
        return NULL;
    if (raster->parent && raster->parent != raster) {
        do {
            raster = raster->parent;
        } while (raster->parent && raster->parent != raster);
    }
    if (!(raster->privateFlags & RASTER_HAS_DATA_FLAG))
        return NULL;
    return RWPLUGINOFFSET(RasterData, raster, rasterPluginOffset);
}

void ReleasePixels(RasterData &data)
{
    if (data.pixels) {
        lockedTextureBytes -= data.pixelBytes;
        PortMemoryRasterFree(data.pixelBytes);
        free(data.pixels);
        data.pixels = NULL;
        data.pixelBytes = 0;
    }
}

// Free texture storage the GPU finished with
// - raster textures are 2D in linear memory
void FreeTextureStorage(void *storage, size_t bytes)
{
    linearFree(storage);
    gpuTextureBytes -= bytes;
    PortMemoryTextureFree(bytes, false);
}

void DrainGxQueueNow();

// Bound deferred storage between frames
// - only submitted frames can read it then
// - wait for them, then release everything
void ReclaimBetweenFrames()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (frameActive ||
        !PortGpuReleaseShouldReclaim(stats.pendingBytes, linearSpaceFree(), GTASA_3DS_LINEAR_SPARE,
                                     MAX_DEFERRED_RELEASE_BYTES))
        return;
    DrainGxQueueNow();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
}

// Account for deferred texture bytes leaving the queue before freeing linear storage
void FreeQueuedTextureStorage(void *storage, size_t bytes)
{
    PortMemoryTextureDequeued(bytes);
    FreeTextureStorage(storage, bytes);
}

// The GPU may read it until next frame
// - accounting drops only at the real free
void ReleaseTextureStorage(void *storage, size_t bytes)
{
    if (graphicsOpen && PortGpuReleaseDefer(FreeQueuedTextureStorage, storage, bytes)) {
        PortMemoryTextureQueued(bytes);
        ReclaimBetweenFrames();
        return;
    }
    if (graphicsOpen) {
        PortDiagFailure("gpu release queue", NULL, 0);
        DrainGxQueueNow();
    }
    FreeTextureStorage(storage, bytes);
}

void FreeVramTextureStorage(void *storage, size_t bytes)
{
    vramFree(storage);
    PortMemoryTextureFree(bytes, 1);
}

void ReleaseVramTextureStorage(void *storage, size_t bytes)
{
    if (graphicsOpen && PortGpuReleaseDefer(FreeVramTextureStorage, storage, bytes)) {
        ReclaimBetweenFrames();
        return;
    }
    if (graphicsOpen) {
        PortDiagFailure("gpu release queue", NULL, 0);
        DrainGxQueueNow();
    }
    FreeVramTextureStorage(storage, bytes);
}

void TextureContentsChanged(RenderContext &c, RasterData *data);
bool ReleaseDeferred();
void WaitGxQueueIdle();
void EnsureGxQueueRoom(int margin);
void FlushAndSplitFrame(int queueMargin);

// Run and wait until every queued GX command and completion callback finishes
void DrainGxQueueNow()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    while (queue->lastEntry < queue->numEntries) {
        gxCmdQueueWait(queue, -1);
        if (queue->lastEntry < queue->numEntries)
            gxCmdQueueRun(queue);
    }
    gxCmdQueueWait(queue, -1);
    gxCmdQueueStop(queue);
    gxCmdQueueClear(queue);
}

void LinkVramGameTextureTail(RasterData *data)
{
    data->vramPrev = vramListTail;
    data->vramNext = NULL;
    if (vramListTail)
        vramListTail->vramNext = data;
    else
        vramListHead = data;
    vramListTail = data;
    vramGameTexCount++;
    vramGameTexBytes += data->gpuBytes;
}

void UnlinkVramGameTexture(RasterData *data)
{
    if (!data || !data->vramGameTex)
        return;
    if (data->vramPrev)
        data->vramPrev->vramNext = data->vramNext;
    else
        vramListHead = data->vramNext;
    if (data->vramNext)
        data->vramNext->vramPrev = data->vramPrev;
    else
        vramListTail = data->vramPrev;
    data->vramPrev = NULL;
    data->vramNext = NULL;
    data->vramGameTex = false;
    if (vramGameTexCount > 0u)
        vramGameTexCount--;
    if (vramGameTexBytes >= data->gpuBytes)
        vramGameTexBytes -= data->gpuBytes;
    else
        vramGameTexBytes = 0u;
}

void TouchVramGameTextureLru(RasterData *data)
{
    if (!data || !data->vramGameTex || data == vramListTail)
        return;
    if (data->vramPrev)
        data->vramPrev->vramNext = data->vramNext;
    else
        vramListHead = data->vramNext;
    if (data->vramNext)
        data->vramNext->vramPrev = data->vramPrev;
    data->vramPrev = vramListTail;
    data->vramNext = NULL;
    if (vramListTail)
        vramListTail->vramNext = data;
    else
        vramListHead = data;
    vramListTail = data;
}

void ClearVramPendingQueue()
{
    while (vramPendingRing.count > 0u) {
        RasterData *entry = (RasterData *)vramPendingRing.Pop();
        if (entry)
            entry->vramQueued = false;
    }
}

inline void NoteVramTextureUse(RasterData *data)
{
    if (!data || data->vramLastUsedFrame == frameSerial)
        return;
    if (!data->allocated || data->cameraCopy || data->offscreenTarget)
        return;
    if (data->vramGameTex) {
        data->vramLastUsedFrame = frameSerial;
        TouchVramGameTextureLru(data);
        return;
    }
    if (!vramTexEnabled || data->vram || data->vramNoPromote || data->substituted || data->pixels)
        return;
    if (!PortVramTexCandidateEligible(data->gpuBytes))
        return;
    data->vramUseHits = PortVramTexNextFrameHits(data->vramLastUsedFrame, data->vramUseHits, frameSerial);
    data->vramLastUsedFrame = frameSerial;
    if (data->vramUseHits >= PORT_VRAM_TEX_PROMOTE_HITS && !data->vramQueued) {
        if (vramPendingRing.Push(data))
            data->vramQueued = true;
    }
}

bool DemoteVramGameTexture(RasterData *data, bool gpuAlreadyIdle, bool immediateVramFree)
{
    if (!data || !data->allocated || !data->vram || !data->vramGameTex)
        return false;
    if (!gspHasGpuRight() || PortSuspendExiting())
        return false;
    // Stop recording or drain any in-flight far-list job before relocating VRAM storage.
    if (farVerify.recording)
        FarBreak(FAR_BREAK_PART);
    if (farVerify.listPending)
        CollectFarList();
    size_t bytes = data->gpuBytes;
    void *oldVram = data->texture.data;
    if (!oldVram || bytes < 16u || (bytes & 15u) != 0u || ((uintptr_t)oldVram & 15u) != 0u)
        return false;
    void *linearDst = linearAlloc(bytes);
    if (!linearDst && !frameActive && ReleaseDeferred())
        linearDst = linearAlloc(bytes);
    if (!linearDst) {
        PortMemoryLinearShortfall(bytes);
        return false;
    }
    if (((uintptr_t)linearDst & 15u) != 0u) {
        linearFree(linearDst);
        return false;
    }
    if (!gpuAlreadyIdle) {
        if (frameActive && (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0))
            FlushAndSplitFrame(4);
        DrainGxQueueNow();
    }
    // Clean dirty D-cache lines before DMA write so eviction cannot overwrite texels.
    GSPGPU_FlushDataCache(linearDst, bytes);
    EnsureGxQueueRoom(2);
    GX_TextureCopy((u32 *)oldVram, 0, (u32 *)linearDst, 0, (u32)bytes, GX_TRANSFER_RAW_COPY(1));
    DrainGxQueueNow();
    GSPGPU_InvalidateDataCache(linearDst, bytes);

    data->texture.data = linearDst;
    data->physAddress = osConvertVirtToPhys(linearDst);
    data->vram = false;
    UnlinkVramGameTexture(data);
    vramDemotedCount++;
    TextureContentsChanged(mainContext, data);
    gpuTextureBytes += bytes;
    PortMemoryTextureAlloc(bytes, 0);

    if (!frameActive || immediateVramFree) {
        vramFree(oldVram);
        PortMemoryTextureFree(bytes, 1);
    } else {
        ReleaseVramTextureStorage(oldVram, bytes);
    }
    return true;
}

bool DemoteOneVramForTargetAlloc()
{
    // Prefer entries unused in the active frame so VRAM frees immediately.
    for (RasterData *cur = vramListHead; cur; cur = cur->vramNext) {
        if (!frameActive || cur->vramLastUsedFrame != frameSerial)
            return DemoteVramGameTexture(cur, false, true);
    }
    if (!vramListHead)
        return false;
    if (frameActive && stereoOutputActive &&
        ((stereoPhase == STEREO_PHASE_3D && !stereo3dReplayedThisFrame) ||
         (stereoPhase == STEREO_PHASE_2D && (stereo2dSlices.count > 0 || stereo2dSlices.active))))
        return false;
    if (frameActive) {
        FlushAndSplitFrame(4);
        WaitGxQueueIdle();
    }
    return DemoteVramGameTexture(vramListHead, true, true);
}

void DemoteVramGameTexturesUntilFree(size_t requiredFreeBytes, bool gpuAlreadyIdle)
{
    bool idle = gpuAlreadyIdle;
    while (vramListHead && PortVramTexNeedDemoteBytes(vramSpaceFree(), requiredFreeBytes) > 0u) {
        RasterData *victim = vramListHead;
        if (!DemoteVramGameTexture(victim, idle, !frameActive))
            break;
        idle = true;
    }
}

void DemoteAllVramGameTextures(bool gpuAlreadyIdle)
{
    bool idle = gpuAlreadyIdle;
    while (vramListHead) {
        RasterData *victim = vramListHead;
        if (!DemoteVramGameTexture(victim, idle, !frameActive))
            break;
        idle = true;
    }
}

struct PendingPromoteFree {
    void *storage;
    size_t bytes;
};

void FlushPendingPromoteFrees(PendingPromoteFree *pendingFrees, uint32_t *pendingFreeCount)
{
    if (*pendingFreeCount == 0u)
        return;
    bool drained = false;
    for (uint32_t i = 0u; i < *pendingFreeCount; i++) {
        if (graphicsOpen &&
            PortGpuReleaseDefer(FreeQueuedTextureStorage, pendingFrees[i].storage, pendingFrees[i].bytes)) {
            PortMemoryTextureQueued(pendingFrees[i].bytes);
            continue;
        }
        if (graphicsOpen && !drained) {
            PortDiagFailure("gpu release queue", NULL, 0);
            DrainGxQueueNow();
            drained = true;
        }
        FreeTextureStorage(pendingFrees[i].storage, pendingFrees[i].bytes);
    }
    *pendingFreeCount = 0u;
    if (!drained)
        ReclaimBetweenFrames();
}

bool PromoteVramGameTexture(RasterData *data, PendingPromoteFree *outFree)
{
    size_t bytes = data->gpuBytes;
    void *oldLinear = data->texture.data;
    if (!oldLinear || ((uintptr_t)oldLinear & 15u) != 0u)
        return false;
    void *vramDst = vramAlloc(bytes);
    if (!vramDst)
        return false;
    if (((uintptr_t)vramDst & 15u) != 0u) {
        vramFree(vramDst);
        return false;
    }
    GSPGPU_FlushDataCache(oldLinear, bytes);
    EnsureGxQueueRoom(2);
    GX_TextureCopy((u32 *)oldLinear, 0, (u32 *)vramDst, 0, (u32)bytes, GX_TRANSFER_RAW_COPY(1));
    data->texture.data = vramDst;
    data->physAddress = osConvertVirtToPhys(vramDst);
    data->vram = true;
    data->vramGameTex = true;
    data->vramLastUsedFrame = frameSerial;
    LinkVramGameTextureTail(data);
    vramPromotedCount++;
    TextureContentsChanged(mainContext, data);
    PortMemoryTextureAlloc(bytes, 1);
    outFree->storage = oldLinear;
    outFree->bytes = bytes;
    return true;
}

size_t ModeCameraCopyBytes(int mode)
{
    int srcW = PortTop2DTargetHeight(mode);
    int srcH = PortTop2DTargetWidth(mode);
    int texW = PortCameraCopyNextPow2(srcH);
    int texH = PortCameraCopyNextPow2(srcW);
    return (size_t)texW * (size_t)texH * 4u;
}

// Compute unallocated VRAM bytes still needed for mode-dependent camera copy and bloom targets.
size_t PendingLazyVramTargetBytes()
{
    size_t pending = 0u;
    if (cameraCopyEnabled) {
        size_t needCopy = ModeCameraCopyBytes(activeTop2DMode);
        size_t haveCopy = 0u;
        for (RasterData *data = rasterDataHead; data; data = data->allNext) {
            if (data->allocated && data->vram && !data->offscreenTarget &&
                (data->cameraCopy ||
                 (data->ownerRaster && RwRasterGetType(data->ownerRaster) == rwRASTERTYPECAMERATEXTURE))) {
                haveCopy += data->gpuBytes;
            }
        }
        if (haveCopy < needCopy)
            pending += needCopy - haveCopy;
    }
    if (PortVfxGetBloom()) {
        for (int i = 0; i < 2; i++) {
            if (!bloomTargets[i])
                pending += BLOOM_TARGET_BYTES;
        }
    }
    return pending;
}

size_t EffectiveVramFreeForPromote()
{
    size_t freeBytes = vramSpaceFree();
    size_t pending = PendingLazyVramTargetBytes();
    return freeBytes > pending ? freeBytes - pending : 0u;
}

void PromoteVramGameTextures()
{
    if (!vramTexEnabled || vramPendingRing.count == 0u || !gspHasGpuRight() || PortSuspendExiting())
        return;
    PendingPromoteFree pendingFrees[PORT_VRAM_TEX_PROMOTE_PER_FRAME];
    uint32_t pendingFreeCount = 0u;
    uint32_t evictedThisFrame = 0u;
    uint32_t promotedThisFrame = 0u;
    size_t inspectCount = vramPendingRing.count;
    for (size_t i = 0u; i < inspectCount && promotedThisFrame < PORT_VRAM_TEX_PROMOTE_PER_FRAME; i++) {
        RasterData *data = (RasterData *)vramPendingRing.Pop();
        if (!data)
            break;
        data->vramQueued = false;
        if (!data->allocated || data->vram || data->cameraCopy || data->offscreenTarget ||
            data->substituted || data->pixels || data->vramNoPromote)
            continue;
        if (PortVramTexIsStale(frameSerial, data->vramLastUsedFrame, PORT_VRAM_TEX_STALE_FRAMES))
            continue;
        // Evict stale VRAM textures only when budget or reserve blocks a promotion.
        while (evictedThisFrame < PORT_VRAM_TEX_EVICT_PER_FRAME &&
               !PortVramTexShouldPromote(vramTexEnabled, true, false, false, false, false, false,
                                         data->gpuBytes, data->vramUseHits, EffectiveVramFreeForPromote(),
                                         vramGameTexBytes) &&
               vramListHead &&
               PortVramTexIsStale(frameSerial, vramListHead->vramLastUsedFrame, PORT_VRAM_TEX_STALE_FRAMES)) {
            // Defer displaced promotion buffers before demoting stale VRAM entries.
            FlushPendingPromoteFrees(pendingFrees, &pendingFreeCount);
            RasterData *victim = vramListHead;
            if (!DemoteVramGameTexture(victim, true, true))
                break;
            victim->vramUseHits = 0u;
            vramEvictedCount++;
            evictedThisFrame++;
        }
        if (!PortVramTexShouldPromote(vramTexEnabled, true, false, false, false, false, false,
                                      data->gpuBytes, data->vramUseHits, EffectiveVramFreeForPromote(),
                                      vramGameTexBytes))
            continue;
        PendingPromoteFree displaced;
        if (!PromoteVramGameTexture(data, &displaced))
            break;
        pendingFrees[pendingFreeCount++] = displaced;
        promotedThisFrame++;
    }
    FlushPendingPromoteFrees(pendingFrees, &pendingFreeCount);
}

void FormatVramTexReport(char *detail, size_t size)
{
    snprintf(detail, size, "vramtex enabled=%d count=%u bytes=%lu promoted=%u demoted=%u evicted=%u",
             vramTexEnabled ? 1 : 0, vramGameTexCount, (unsigned long)vramGameTexBytes, vramPromotedCount,
             vramDemotedCount, vramEvictedCount);
}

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

void DrainPendingRenderTargetDeletes()
{
    if (frameActive)
        return;
    for (int i = 0; i < pendingRtDeleteCount; i++)
        FreeRenderTargetNow(pendingRtDeletes[i].target, pendingRtDeletes[i].colorVram, pendingRtDeletes[i].rtBytes);
    pendingRtDeleteCount = 0;
}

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

void ReleaseRaster(RasterData &data)
{
    if (data.vramQueued) {
        vramPendingRing.Remove(&data);
        data.vramQueued = false;
    }
    if (data.vramGameTex)
        UnlinkVramGameTexture(&data);
    data.vramUseHits = 0;
    data.vramLastUsedFrame = 0;
    data.vramNoPromote = false;
    if (data.offscreenTarget) {
        QueueRenderTargetDelete(data.offscreenTarget, data.allocated ? data.texture.data : NULL, data.offscreenBytes);
        data.offscreenTarget = NULL;
        data.offscreenBytes = 0;
        data.allocated = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
        data.physAddress = 0;
        data.baseParam = 0;
        memset(&data.texture, 0, sizeof(data.texture));
    } else if (data.allocated) {
        if (data.vram)
            ReleaseVramTextureStorage(data.texture.data, data.gpuBytes);
        else
            ReleaseTextureStorage(data.texture.data, data.gpuBytes);
        data.allocated = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
        data.physAddress = 0;
        data.baseParam = 0;
    }
    ReleasePixels(data);
    if (data.palette)
        PortMemoryRasterFree(256 * 4);
    free(data.palette);
    data.palette = NULL;
}

RwUInt32 TiledOffset(RwUInt32 x, RwUInt32 y, RwUInt32 width)
{
    const RwUInt32 morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
                            ((x & 4) << 2) | ((y & 4) << 3);
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64 + morton;
}

// PICA rows run bottom to top
// - v = 0 samples the last stored row
// - each mip level has its own width
RwUInt32 TexelOffset(const C3D_Tex &texture, RwUInt32 level, RwUInt32 x, RwUInt32 y)
{
    RwUInt32 width = (RwUInt32)texture.width >> level;
    RwUInt32 height = (RwUInt32)texture.height >> level;
    return TiledOffset(x, height - 1 - y, width);
}

// Make CPU writes visible to the GPU
// - every linear buffer the GPU reads goes through here
// - call it before the draw that reads the buffer
void FlushForGpu(const void *data, size_t bytes)
{
    PortGpuFlush(data, bytes);
}

void WriteTexel(RasterData *data, RwUInt32 level, RwUInt32 x, RwUInt32 y, RwUInt32 width,
                RwUInt8 red, RwUInt8 green, RwUInt8 blue, RwUInt8 alpha)
{
    u32 size;
    RwUInt8 *pixels = (RwUInt8 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    RwUInt32 offset = TexelOffset(data->texture, level, x, y);
    if (data->texture.fmt == GPU_RGBA8) {
        ((RwUInt32 *)pixels)[offset] = PortPackRgba8(red, green, blue, alpha);
    } else if (data->texture.fmt == GPU_RGB565) {
        ((RwUInt16 *)pixels)[offset] = PortPackRgb565Dither(red, green, blue, x, y);
    } else {
        ((RwUInt16 *)pixels)[offset] = PortPackRgba4Dither(red, green, blue, alpha, x, y);
    }
}

// Rebinding clears the GPU texture cache while keeping bound pointers visible to ForgetBoundRaster
void TextureContentsChanged(RenderContext &c, RasterData *data)
{
    if (c.native.texture == &data->texture) {
        c.native.textureValid = false;
        if (graphicsOpen && !c.direct.active)
            C3D_TexBind(0, &data->texture);
    }
    if (c.passTexture == &data->texture) {
        c.passTextureValid = false;
        if (graphicsOpen && !c.direct.active)
            C3D_TexBind(2, &data->texture);
    }
}

// Morton X and Y bit masks from TiledOffset never overlap, so parts add
RwUInt32 TiledXBits(RwUInt32 x)
{
    return (x & 1) | ((x & 2) << 1) | ((x & 4) << 2);
}

RwUInt32 TiledYBits(RwUInt32 y)
{
    return ((y & 1) << 1) | ((y & 2) << 2) | ((y & 4) << 3);
}

// TexelOffset of a row's first texel, without x
RwUInt32 TiledRowBase(RwUInt32 y, RwUInt32 levelWidth, RwUInt32 levelHeight)
{
    RwUInt32 tiledY = levelHeight - 1 - y;
    return (tiledY >> 3) * (levelWidth >> 3) * 64 + TiledYBits(tiledY);
}

// Tile and convert one BGRA mip level without flushing the CPU data cache
void UploadLevelNoFlush(RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width, RwUInt32 height)
{
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    u32 size;
    void *storage = C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    if (data->texture.fmt == GPU_RGBA8) {
        RwUInt32 *pixels = (RwUInt32 *)storage;
        for (RwUInt32 y = 0; y < levelHeight; y++) {
            RwUInt32 sy = y < height ? y : height - 1;
            const RwUInt8 *row = source + sy * width * 4;
            RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
            for (RwUInt32 x = 0; x < levelWidth; x++) {
                RwUInt32 sx = x < width ? x : width - 1;
                const RwUInt8 *pixel = row + sx * 4;
                RwUInt32 offset = rowBase + (x >> 3) * 64 + TiledXBits(x);
                RwUInt8 alpha = data->alpha ? pixel[3] : 255;
                pixels[offset] = PortPackRgba8(pixel[2], pixel[1], pixel[0], alpha);
            }
        }
        return;
    }
    RwUInt16 *pixels = (RwUInt16 *)storage;
    bool rgb565 = data->texture.fmt == GPU_RGB565;
    for (RwUInt32 y = 0; y < levelHeight; y++) {
        RwUInt32 sy = y < height ? y : height - 1;
        const RwUInt8 *row = source + sy * width * 4;
        RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
        for (RwUInt32 x = 0; x < levelWidth; x++) {
            RwUInt32 sx = x < width ? x : width - 1;
            const RwUInt8 *pixel = row + sx * 4;
            RwUInt32 offset = rowBase + (x >> 3) * 64 + TiledXBits(x);
            RwUInt8 red = pixel[2], green = pixel[1], blue = pixel[0];
            if (rgb565) {
                pixels[offset] = PortPackRgb565Dither(red, green, blue, x, y);
            } else {
                RwUInt8 alpha = data->alpha ? pixel[3] : 255;
                pixels[offset] = PortPackRgba4Dither(red, green, blue, alpha, x, y);
            }
        }
    }
}

void UploadRGBA(RenderContext &c, RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width,
                RwUInt32 height)
{
    // Skip texel upload silently for degraded textures that hold no GPU storage
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    unsigned long long start = PortCountersNow();
    UploadLevelNoFlush(data, level, source, width, height);
    PortCountersAdd(PORT_COST_TEXTURE, start);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(c, data);
}

void Expand565(RwUInt16 pixel, RwUInt8 *rgba)
{
    RwUInt32 red = (pixel >> 11) & 31;
    RwUInt32 green = (pixel >> 5) & 63;
    RwUInt32 blue = pixel & 31;
    rgba[0] = (RwUInt8)((red << 3) | (red >> 2));
    rgba[1] = (RwUInt8)((green << 2) | (green >> 4));
    rgba[2] = (RwUInt8)((blue << 3) | (blue >> 2));
    rgba[3] = 255;
}

void DecodeColorBlock(const RwUInt8 *block, RwUInt8 rgba[16][4], bool fourColor, bool punchThrough)
{
    RwUInt8 colors[4][4];
    RwUInt16 first = Read16(block);
    RwUInt16 second = Read16(block + 2);
    Expand565(first, colors[0]);
    Expand565(second, colors[1]);
    PortDxtInterpolate(first, second, fourColor, punchThrough, colors);
    RwUInt32 indices = Read32(block + 4);
    for (int pixel = 0; pixel < 16; pixel++) {
        int index = (indices >> (pixel * 2)) & 3;
        memcpy(rgba[pixel], colors[index], 4);
    }
}

void DecodeAlphaBlock(const RwUInt8 *block, RwUInt32 format, RwUInt8 rgba[16][4])
{
    if (format == D3DFMT_DXT3) {
        for (int pixel = 0; pixel < 16; pixel++) {
            RwUInt8 alpha = (block[pixel / 2] >> ((pixel & 1) * 4)) & 15;
            rgba[pixel][3] = alpha | (alpha << 4);
        }
        return;
    }

    RwUInt8 alpha[8];
    alpha[0] = block[0];
    alpha[1] = block[1];
    if (alpha[0] > alpha[1]) {
        for (int i = 1; i < 7; i++)
            alpha[i + 1] = (RwUInt8)(((7 - i) * alpha[0] + i * alpha[1] + 3) / 7);
    } else {
        for (int i = 1; i < 5; i++)
            alpha[i + 1] = (RwUInt8)(((5 - i) * alpha[0] + i * alpha[1] + 2) / 5);
        alpha[6] = 0;
        alpha[7] = 255;
    }
    for (int pixel = 0; pixel < 16; pixel++) {
        RwUInt32 bit = pixel * 3;
        RwUInt32 packed = (RwUInt32)block[2 + bit / 8] | ((RwUInt32)block[3 + bit / 8] << 8) |
                          ((RwUInt32)block[4 + bit / 8] << 16);
        rgba[pixel][3] = alpha[(packed >> (bit & 7)) & 7];
    }
}

void UploadDXT(RenderContext &c, RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width,
               RwUInt32 height, RwUInt32 format)
{
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    unsigned long long start = PortCountersNow();
    RwUInt32 blockSize = format == D3DFMT_DXT1 ? 8 : 16;
    for (RwUInt32 by = 0; by < (height + 3) / 4; by++) {
        for (RwUInt32 bx = 0; bx < (width + 3) / 4; bx++) {
            const RwUInt8 *block = source + (by * ((width + 3) / 4) + bx) * blockSize;
            RwUInt8 rgba[16][4];
            if (format == D3DFMT_DXT1) {
                DecodeColorBlock(block, rgba, false, data->alpha);
            } else {
                DecodeColorBlock(block + 8, rgba, true, false);
                DecodeAlphaBlock(block, format, rgba);
            }
            for (RwUInt32 py = 0; py < 4; py++) {
                for (RwUInt32 px = 0; px < 4; px++) {
                    RwUInt32 x = bx * 4 + px;
                    RwUInt32 y = by * 4 + py;
                    if (x < data->texture.width >> level && y < data->texture.height >> level) {
                        RwUInt8 *color = rgba[py * 4 + px];
                        WriteTexel(data, level, x, y, width, color[0], color[1], color[2],
                                   data->alpha ? color[3] : 255);
                    }
                }
            }
        }
    }
    PortCountersAdd(PORT_COST_TEXTURE, start);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(c, data);
}

void FillGpuTexture(RasterData *data)
{
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    for (RwUInt32 level = 0; level < data->levels; level++)
        for (RwUInt32 y = 0; y < data->texture.height >> level; y++)
            for (RwUInt32 x = 0; x < data->texture.width >> level; x++)
                WriteTexel(data, level, x, y, data->texture.width, 255, 255, 255, 255);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
}

void ReadbackRGBA(RasterData *data, RwUInt32 level, RwUInt8 *destination, RwUInt32 width, RwUInt32 height)
{
    if (!data || !data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    if (data->vram || data->cameraCopy)
        return;
    u32 size;
    // Compute row-major Morton base once per scanline before stepping across x
    RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    if (data->texture.fmt == GPU_RGBA8) {
        RwUInt32 *source = (RwUInt32 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
        for (RwUInt32 y = 0; y < height; y++) {
            RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
            for (RwUInt32 x = 0; x < width; x++) {
                RwUInt32 pixel = source[rowBase + (x >> 3) * 64 + TiledXBits(x)];
                PortUnpackRgba8Bgra(pixel, data->alpha, destination + (y * width + x) * 4);
            }
        }
        return;
    }
    RwUInt16 *source = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    for (RwUInt32 y = 0; y < height; y++) {
        RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
        for (RwUInt32 x = 0; x < width; x++) {
            RwUInt16 pixel = source[rowBase + (x >> 3) * 64 + TiledXBits(x)];
            RwUInt8 rgba[4];
            if (data->texture.fmt == GPU_RGB565) {
                Expand565(pixel, rgba);
            } else {
                rgba[0] = (RwUInt8)(((pixel >> 12) & 15) * 17);
                rgba[1] = (RwUInt8)(((pixel >> 8) & 15) * 17);
                rgba[2] = (RwUInt8)(((pixel >> 4) & 15) * 17);
                rgba[3] = (RwUInt8)((pixel & 15) * 17);
            }
            RwUInt8 *output = destination + (y * width + x) * 4;
            output[0] = rgba[2];
            output[1] = rgba[1];
            output[2] = rgba[0];
            output[3] = data->alpha ? rgba[3] : 255;
        }
    }
}

// Leave an over-budget texture unallocated so it consumes zero GPU memory:
// - binds white texture, returns zeroes on lock, and skips uploads on unlock
bool DegradeTexture(RasterData *data, int maxLevel, bool alpha, size_t bytes)
{
    data->allocated = false;
    data->alpha = alpha;
    data->levels = (RwUInt32)maxLevel + 1;
    data->gpuBytes = 0;
    data->physAddress = 0;
    data->baseParam = 0;
    if (!data->substituted) {
        data->substituted = true;
        substitutedNow++;
        PortMemoryTextureSubstituted(1);
    }
    PortMemoryTextureDegraded(bytes);
    PortTexCacheNotePressure();
    return true;
}

// Temporarily overrides texture format during cached ETC1/ETC1A4 raster creation
int pendingEtcFormat = -1;
// Re-entrant nesting depth forcing RGBA8 format for new textures
int rgba8TextureDepth = 0;
// Overrides mip count and suppresses degradation while testing smaller mip fallbacks
RwUInt32 pendingDecodedLevels = 0;
bool suppressTextureDegrade = false;
unsigned decodedMipSkipped = 0;
unsigned decodedMipDropped = 0;

// Ensure texture pool budget and linear spare fit bytes, reclaiming deferred frees when safe:
// - between frames, wait for GPU completion so pending deletions free pool and linear room
// - inside an active frame, deferred storage stays live for in-flight draw commands
bool TexturePoolFits(size_t bytes)
{
    size_t budget = PortMemoryTextureBudget();
    size_t liveLinear = linearSpaceFree();
    bool poolOk = gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes;
    bool linearOk = liveLinear >= GTASA_3DS_LINEAR_SPARE && bytes <= liveLinear - GTASA_3DS_LINEAR_SPARE;
    if (poolOk && linearOk)
        return true;
    if (bytes > PortMemoryTexturePoolFree() || PortMemoryLinearRoom() < bytes)
        return false;
    if (frameActive)
        return poolOk && PortMemoryLinearRoom() >= bytes;
    if (!ReleaseDeferred())
        return false;
    liveLinear = linearSpaceFree();
    poolOk = gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes;
    linearOk = liveLinear >= GTASA_3DS_LINEAR_SPARE && bytes <= liveLinear - GTASA_3DS_LINEAR_SPARE;
    return poolOk && linearOk;
}

// Wait for GPU and free pending deferred storage; returns false if none pending
bool ReleaseDeferred()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return false;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (!stats.pending)
        return false;
    DrainGxQueueNow();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
    return true;
}

bool CreateGpuTexture(RwRaster *raster, RasterData *data, RwUInt32 levels, bool alpha, bool degrade)
{
    RwUInt32 width = PowerOfTwo(raster->width);
    RwUInt32 height = PowerOfTwo(raster->height);
    if (raster->width <= 0 || raster->height <= 0 || width > MAX_TEXTURE_SIZE || height > MAX_TEXTURE_SIZE ||
        (width != (RwUInt32)raster->width && raster->width > 8) ||
        (height != (RwUInt32)raster->height && raster->height > 8))
        return false;

    int maxLevel = C3D_TexCalcMaxLevel(width, height);
    if (maxLevel < 0)
        maxLevel = 0;
    if (levels > 0 && (int)(levels - 1) < maxLevel)
        maxLevel = (int)levels - 1;
    GPU_TEXCOLOR gpuFormat = alpha ? GPU_RGBA4 : GPU_RGB565;
    size_t level0 = width * height * 2;
    if (pendingEtcFormat >= 0) {
        gpuFormat = (GPU_TEXCOLOR)pendingEtcFormat;
        level0 = gpuFormat == GPU_ETC1A4 ? width * height : width * height / 2;
    } else if (rgba8TextureDepth > 0) {
        gpuFormat = GPU_RGBA8;
        level0 = width * height * 4;
    }
    size_t bytes = C3D_TexCalcTotalSize(level0, maxLevel);
    bool refusingEtc = pendingEtcFormat >= 0 && PortRenderRefusingEtc();
    if (refusingEtc || !TexturePoolFits(bytes)) {
        if (!refusingEtc && PortMemoryLinearRoom() < bytes)
            PortMemoryLinearShortfall(bytes);
        if (degrade)
            return DegradeTexture(data, maxLevel, alpha, bytes);
        if (!suppressTextureDegrade)
            PortDiagFailure("texture gpu cap", NULL, 0);
        return false;
    }
    C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel, gpuFormat, GPU_TEX_2D, false};
    bool created = C3D_TexInitWithParams(&data->texture, NULL, params);
    // Retry allocation between frames after flushing deferred frees to relieve linear fragmentation
    if (!created && !frameActive && ReleaseDeferred())
        created = C3D_TexInitWithParams(&data->texture, NULL, params);
    if (!created) {
        PortMemoryLinearShortfall(bytes);
        if (suppressTextureDegrade)
            return false;
        // Pool budget allowed allocation, but linear heap fragmentation prevented C3D_TexInitWithParams
        if (!textureLinearFails++)
            PortDiagFailure("texture linear memory", NULL, 0);
        PortTexCacheNotePressure();
        return degrade && DegradeTexture(data, maxLevel, alpha, bytes);
    }
    data->allocated = true;
    data->alpha = alpha;
    data->levels = (RwUInt32)maxLevel + 1;
    data->gpuBytes = bytes;
    if (bytes > largestTexture)
        largestTexture = bytes;
    gpuTextureBytes += bytes;
    PortMemoryTextureAlloc(bytes, false);
    C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&data->texture, GPU_LINEAR);
    // Apply negative LOD bias to keep oblique mipmapped textures crisp
    if (maxLevel > 0)
        C3D_TexSetLodBias(&data->texture, -0.5f);
    SyncRasterTexCache(data);
    return true;
}

void InvalidateSkinCache()
{
    skinCache.materialValid = false;
    skinCache.shadingValid = false;
    skinCache.surfaceValid = false;
    skinCache.fogValid = false;
    skinCache.worldBoolsValid = false;
    skinCache.lightsValid = false;
    skinCache.bonePaletteValid = false;
    skinCache.boneRowsPtr = NULL;
    skinCache.boneGen = 0u;
}

// Invalidate cached world uniform state without clearing active skin shader caches
void InvalidateWorldUniformCache(RenderContext &c)
{
    c.uniformCache.materialValid = false;
    c.uniformCache.surfaceValid = false;
    c.uniformCache.shadingValid = false;
    c.uniformCache.lightsValid = false;
    c.uniformCache.boolsValid = false;
    c.uniformCache.envUValid = false;
    c.uniformCache.envVValid = false;
    c.uniformCache.envWValid = false;
    c.uniformCache.specularDirectionValid = false;
    c.uniformCache.specularHalfValid = false;
    c.uniformCache.specularColorValid = false;
    c.uniformCache.passBoolsValid = false;
    c.uniformCache.uvTransformValid = false;
    c.uniformCache.im2dDepthValid = false;
    c.objectNormalsValid = false;
    c.objectCameraNormalsValid = false;
    c.lastSpecToLightValid = false;
    c.lastSpecColorValid = false;
    c.lastEnvColorValid = false;
    c.worldUniformsCached = false;
}

// Invalidate cached uniform state so the next draw re-uploads values to citro3d
void InvalidateUniformCache(RenderContext &c)
{
    InvalidateWorldUniformCache(c);
    if (c.main)
        InvalidateSkinCache();
}

// Helper LUT and light-environment functions for PICA200 per-fragment ped lighting
float Clamp01(float value)
{
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

float PedFresnelLut(float nv, float strength)
{
    float oneMinus = 1.0f - nv;
    if (oneMinus < 0.0f)
        oneMinus = 0.0f;
    return oneMinus * oneMinus * oneMinus * strength;
}

float PedLinearDistAttn(float dist, float, float)
{
    float attn = 1.0f - dist;
    return attn > 0.0f ? attn : 0.0f;
}

void InitPedLightEnv()
{
    C3D_LightEnvInit(&pedLightEnv);
    C3D_LightEnvClampHighlights(&pedLightEnv, true);
    // Broaden cloth specular lobe so fabric folds catch gentle highlights.
    LightLut_Phong(&pedLutSpec, 12.0f);
    C3D_LightEnvLut(&pedLightEnv, GPU_LUT_D0, GPU_LUTINPUT_NH, false, &pedLutSpec);
    LightLut_FromFunc(&pedLutFresnel, PedFresnelLut, 0.35f, false);
    C3D_LightEnvLut(&pedLightEnv, GPU_LUT_FR, GPU_LUTINPUT_NV, false, &pedLutFresnel);
    C3D_LightEnvFresnel(&pedLightEnv, GPU_SEC_ALPHA_FRESNEL);
    for (int i = 0; i < PED_MAX_LOCAL_LIGHTS; i++) {
        LightLutDA_Create(&pedLutDistAttn[i], PedLinearDistAttn, 0.0f, 1.0f, 0.0f, 0.0f);
        pedLocalScale[i] = -1.0f;
    }
    for (int i = 0; i < PED_MAX_LIGHTS; i++) {
        C3D_LightInit(&pedLights[i], &pedLightEnv);
        C3D_LightEnable(&pedLights[i], false);
    }
    pedLightCache.valid = false;
    pedLightReady = true;
}

void UnbindPedLightEnv(RenderContext &c)
{
    if (!c.pedLightBound)
        return;
    C3D_LightEnvBind(NULL);
    c.pedLightBound = false;
    c.native.fixedValid = false;
    c.native.pedCombinerValid = false;
    c.passStages = false;
}

// Configure shared ped light environment in Z-negated PICA200 camera lighting space
void UpdatePedLightEnv(const RenderContext &c, RwRGBA color, RwReal surfaceAmbient, RwReal surfaceDiffuse,
                       RwUInt32 &rimColorOut)
{
    const PortWorldLights &lights = c.currentLights;
    float matR = BYTE_TO_FLOAT[color.red];
    float matG = BYTE_TO_FLOAT[color.green];
    float matB = BYTE_TO_FLOAT[color.blue];
    float specMatR = matR > 0.22f ? matR : 0.22f;
    float specMatG = matG > 0.22f ? matG : 0.22f;
    float specMatB = matB > 0.22f ? matB : 0.22f;

    C3D_Material mat;
    memset(&mat, 0, sizeof(mat));
    // Restrain emission slightly so shaded cloth folds retain depth.
    // citro3d C3D_Material arrays store BGR ([0]=B, [1]=G, [2]=R)
    mat.emission[0] = Clamp01(lights.ambient.blue * surfaceAmbient * matB * 0.85f);
    mat.emission[1] = Clamp01(lights.ambient.green * surfaceAmbient * matG * 0.85f);
    mat.emission[2] = Clamp01(lights.ambient.red * surfaceAmbient * matR * 0.85f);
    mat.diffuse[0] = matB;
    mat.diffuse[1] = matG;
    mat.diffuse[2] = matR;
    mat.specular0[0] = 0.16f * specMatB;
    mat.specular0[1] = 0.16f * specMatG;
    mat.specular0[2] = 0.16f * specMatR;
    C3D_LightEnvMaterial(&pedLightEnv, &mat);
    C3D_LightEnvAmbient(&pedLightEnv, 0.0f, 0.0f, 0.0f);

    const int maxDirs = PED_MAX_LIGHTS - PED_MAX_LOCAL_LIGHTS;
    int dirCount = lights.directionals < maxDirs ? lights.directionals : maxDirs;
    for (int i = 0; i < maxDirs; i++) {
        if (i >= dirCount) {
            C3D_LightEnable(&pedLights[i], false);
            continue;
        }
        const RwV3d &d = lights.direction[i];
        float lx = c.view.rotation[0][0] * d.x + c.view.rotation[0][1] * d.y + c.view.rotation[0][2] * d.z;
        float ly = c.view.rotation[1][0] * d.x + c.view.rotation[1][1] * d.y + c.view.rotation[1][2] * d.z;
        float lz = c.view.rotation[2][0] * d.x + c.view.rotation[2][1] * d.y + c.view.rotation[2][2] * d.z;
        float len = sqrtf(lx * lx + ly * ly + lz * lz);
        if (len > 1e-6f) {
            lx /= len;
            ly /= len;
            lz /= len;
        }
        C3D_FVec pos = FVec4_New(lx, ly, -lz, 0.0f);
        C3D_LightEnable(&pedLights[i], true);
        C3D_LightPosition(&pedLights[i], &pos);
        float dr = Clamp01(lights.color[i].red * surfaceDiffuse);
        float dg = Clamp01(lights.color[i].green * surfaceDiffuse);
        float db = Clamp01(lights.color[i].blue * surfaceDiffuse);
        C3D_LightAmbient(&pedLights[i], 0.0f, 0.0f, 0.0f);
        C3D_LightDiffuse(&pedLights[i], dr, dg, db);
        C3D_LightSpecular0(&pedLights[i], dr, dg, db);
    }

    int localCount = lights.locals < PED_MAX_LOCAL_LIGHTS ? lights.locals : PED_MAX_LOCAL_LIGHTS;
    for (int i = 0; i < PED_MAX_LOCAL_LIGHTS; i++) {
        int slot = maxDirs + i;
        if (i >= localCount) {
            C3D_LightEnable(&pedLights[slot], false);
            continue;
        }
        const PortLocalLight &loc = lights.local[i];
        C3D_FVec pos = FVec4_New(loc.position[0], loc.position[1], -loc.position[2], 1.0f);
        C3D_LightEnable(&pedLights[slot], true);
        C3D_LightPosition(&pedLights[slot], &pos);
        float scale = loc.position[3] > 0.0f ? loc.position[3] : 0.0f;
        if (scale > 0.0f) {
            if (scale != pedLocalScale[i] || pedLights[slot].lut_DA != &pedLutDistAttn[i].lut) {
                pedLutDistAttn[i].bias = 0.0f;
                pedLutDistAttn[i].scale = scale;
                pedLocalScale[i] = scale;
                C3D_LightDistAttn(&pedLights[slot], &pedLutDistAttn[i]);
            }
        } else {
            C3D_LightDistAttn(&pedLights[slot], NULL);
        }
        float lr = Clamp01(loc.color[0] * surfaceDiffuse);
        float lg = Clamp01(loc.color[1] * surfaceDiffuse);
        float lb = Clamp01(loc.color[2] * surfaceDiffuse);
        C3D_LightAmbient(&pedLights[slot], 0.0f, 0.0f, 0.0f);
        C3D_LightDiffuse(&pedLights[slot], lr, lg, lb);
        C3D_LightSpecular0(&pedLights[slot], lr * 0.5f, lg * 0.5f, lb * 0.5f);
    }

    float sunR = dirCount > 0 ? lights.color[0].red : 0.0f;
    float sunG = dirCount > 0 ? lights.color[0].green : 0.0f;
    float sunB = dirCount > 0 ? lights.color[0].blue : 0.0f;
    float skyR = lights.ambient.red * 0.65f + sunR * 0.35f;
    float skyG = lights.ambient.green * 0.65f + sunG * 0.35f;
    float skyB = lights.ambient.blue * 0.65f + sunB * 0.35f;
    // Keep subtle sky-tinted rim legible on dark suits without washing out highlights.
    float rimR = Clamp01((skyR > 0.18f ? skyR : 0.18f) * specMatR);
    float rimG = Clamp01((skyG > 0.20f ? skyG : 0.20f) * specMatG);
    float rimB = Clamp01((skyB > 0.24f ? skyB : 0.24f) * specMatB);
    u32 rByte = (u32)(rimR * 255.0f + 0.5f);
    u32 gByte = (u32)(rimG * 255.0f + 0.5f);
    u32 bByte = (u32)(rimB * 255.0f + 0.5f);
    rimColorOut = 0xff000000u | rByte | (gByte << 8) | (bByte << 16);
}

// Update and bind ped light environment only when lighting or material inputs changed
void BindPedLightEnv(RenderContext &c, RwRGBA color, RwReal surfaceAmbient, RwReal surfaceDiffuse,
                     RwUInt32 &rimColorOut)
{
    u32 colorRgb = (u32)color.red | ((u32)color.green << 8) | ((u32)color.blue << 16);
    if (pedLightCache.valid && pedLightCache.viewSerial == c.viewSerial &&
        pedLightCache.lightsSerial == c.currentLightsSerial && pedLightCache.colorRgb == colorRgb &&
        memcmp(&pedLightCache.surfaceAmbient, &surfaceAmbient, sizeof(surfaceAmbient)) == 0 &&
        memcmp(&pedLightCache.surfaceDiffuse, &surfaceDiffuse, sizeof(surfaceDiffuse)) == 0) {
        rimColorOut = pedLightCache.rimColor;
        if (!c.pedLightBound) {
            C3D_LightEnvBind(&pedLightEnv);
            c.pedLightBound = true;
        }
        return;
    }
    UpdatePedLightEnv(c, color, surfaceAmbient, surfaceDiffuse, rimColorOut);
    pedLightCache.valid = true;
    pedLightCache.viewSerial = c.viewSerial;
    pedLightCache.lightsSerial = c.currentLightsSerial;
    pedLightCache.colorRgb = colorRgb;
    pedLightCache.surfaceAmbient = surfaceAmbient;
    pedLightCache.surfaceDiffuse = surfaceDiffuse;
    pedLightCache.rimColor = rimColorOut;
    C3D_LightEnvBind(&pedLightEnv);
    c.pedLightBound = true;
}

void InvalidateNativeState(RenderContext &c)
{
    if (c.main) {
        UnbindPedLightEnv(c);
        pedLightCache.valid = false;
    }
    InvalidateUniformCache(c);
    c.native.textureValid = false;
    c.native.fixedValid = false;
    c.native.pedCombinerValid = false;
    c.native.blendValid = false;
    c.native.alphaValid = false;
    c.native.depthValid = false;
    c.native.stencilValid = false;
    c.native.cullValid = false;
    c.native.bufferValid = false;
    // Force hardware scissor re-evaluation after full native state invalidation
    c.native.scissorValid = false;
    c.passTextureValid = false;
    c.stateDirty = STATE_DIRTY_ALL;
}

void MarkWorldUniforms();

// Reset shadow GPU state on main context after replaying an isolated far command list
void InvalidateFarState(RenderContext &c)
{
    InvalidateNativeState(c);
    c.direct.stageValid = 0;
    c.direct.bufferValid = false;
    c.direct.componentsValid = false;
    c.direct.boolsPending = true;
    c.direct.cachePending = true;
    c.direct.farDirty = true;
    c.direct.units = 0xff;
    c.projectionProgram = PROGRAM_NONE;
    c.objectValid = false;
    c.passUniforms = true;
    if (c.localCount == 0)
        c.localCount = 1;
    MarkWorldUniforms();
    C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] = true;
}

// Untextured draws sample this white texture
bool CreateWhiteTexture()
{
    if (!C3D_TexInit(&whiteTexture, WHITE_TEXTURE_SIZE, WHITE_TEXTURE_SIZE, GPU_RGBA4))
        return false;
    memset(whiteTexture.data, 0xff, whiteTexture.size);
    C3D_TexFlush(&whiteTexture);
    C3D_TexSetFilter(&whiteTexture, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&whiteTexture, GPU_REPEAT, GPU_REPEAT);
    whiteTexturePhysAddress = osConvertVirtToPhys(whiteTexture.data);
    gpuTextureBytes += whiteTexture.size;
    PortMemoryTextureAlloc(whiteTexture.size, false);
    return true;
}

void DeleteWhiteTexture()
{
    gpuTextureBytes -= whiteTexture.size;
    PortMemoryTextureFree(whiteTexture.size, false);
    whiteTexturePhysAddress = 0;
    C3D_TexDelete(&whiteTexture);
}

// Alpha ramp: u is the fog amount
// - sampled by unit 1 from texcoord1
// - stays bound, so unit 1 is never NULL
bool CreateFogRamp()
{
    if (!C3D_TexInit(&fogRamp, FOG_RAMP_WIDTH, FOG_RAMP_HEIGHT, GPU_A8))
        return false;
    RwUInt8 *texels = (RwUInt8 *)fogRamp.data;
    for (RwUInt32 y = 0; y < FOG_RAMP_HEIGHT; y++)
        for (RwUInt32 x = 0; x < FOG_RAMP_WIDTH; x++)
            texels[TiledOffset(x, y, FOG_RAMP_WIDTH)] = (RwUInt8)(x * 255 / (FOG_RAMP_WIDTH - 1));
    FlushForGpu(fogRamp.data, fogRamp.size);
    C3D_TexSetFilter(&fogRamp, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&fogRamp, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    fogRampPhysAddress = osConvertVirtToPhys(fogRamp.data);
    gpuTextureBytes += fogRamp.size;
    PortMemoryTextureAlloc(fogRamp.size, false);
    return true;
}

void DeleteFogRamp()
{
    gpuTextureBytes -= fogRamp.size;
    PortMemoryTextureFree(fogRamp.size, false);
    fogRampPhysAddress = 0;
    C3D_TexDelete(&fogRamp);
}

void SetIm2DAttributes()
{
    C3D_AttrInfo *attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 4);
    AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 4);
    AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
}

// Build PICA200 vertex attribute loaders preserving shader input order v0, v3, v2, v1, v4:
// - unloaded attributes fall back to fixed zero UVs, white colour, and front normal
void BuildWorldAttributes(C3D_AttrInfo *attributes, int layout, bool diagnostic)
{
    AttrInfo_Init(attributes);
    static const int REGISTERS[5] = {0, 3, 2, 1, 4};
    static const GPU_FORMATS FORMATS[5] = {GPU_FLOAT, GPU_BYTE, GPU_FLOAT, GPU_UNSIGNED_BYTE, GPU_UNSIGNED_BYTE};
    static const int SIZES[5] = {3, 4, 2, 4, 4};
    static const float FIXED[5][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 127.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 0.0f},
        {255.0f, 255.0f, 255.0f, 255.0f},
        {255.0f, 255.0f, 255.0f, 255.0f},
    };
    bool packed = !diagnostic && PortWorldLayoutPacked(layout);
    bool four = !diagnostic && PortWorldLayoutFour(layout);
    for (int i = 0; i < 5; i++) {
        bool loaded = diagnostic ? WorldFieldLoaded(i) : !four || i != 1;
        if (loaded) {
            GPU_FORMATS format = FORMATS[i];
            int size = SIZES[i];
            if (packed && i == 0) {
                format = GPU_SHORT;
                size = 4;
            } else if (packed && i == 2) {
                format = GPU_SHORT;
                size = 2;
            } else if (four && i == 0) {
                size = 4;
            }
            AttrInfo_AddLoader(attributes, REGISTERS[i], format, size);
            continue;
        }
        int id = AttrInfo_AddFixed(attributes, REGISTERS[i]);
        if (diagnostic)
            C3D_FixedAttribSet(id, FIXED[i][0], FIXED[i][1], FIXED[i][2], FIXED[i][3]);
    }
}

void SetWorldAttributes()
{
    BuildWorldAttributes(C3D_GetAttrInfo(), PORT_WORLD_LAYOUT_FLOAT_5, true);
}

// Configure 5-component 32-byte PortSkinGpuVertex attribute loaders for GPU skinning
void SetSkinAttributes()
{
    C3D_AttrInfo *attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attributes, 1, GPU_UNSIGNED_BYTE, 4);
    AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attributes, 3, GPU_BYTE, 4);
    AttrInfo_AddLoader(attributes, 4, GPU_UNSIGNED_BYTE, 4);
}

// Prebuilt immutable attribute layouts prepared on main thread for float and packed meshes
C3D_AttrInfo directComponentLayouts[PORT_WORLD_LAYOUT_COUNT];
u32 directFixedNormal[3];
void PrepareDirectComponents()
{
    for (int i = 0; i < PORT_WORLD_LAYOUT_COUNT; i++)
        BuildWorldAttributes(&directComponentLayouts[i], i, false);
    const u32 values[4] = {f32tof24(0.0f), f32tof24(0.0f), f32tof24(127.0f), f32tof24(0.0f)};
    PortWorldPackFixed(values, directFixedNormal);
}

// Emit direct PICA200 attribute format, fixed normal, and stride registers for layout
void WriteDirectComponents(RenderContext &c, int layout)
{
    if (layout < 0 || layout >= PORT_WORLD_LAYOUT_COUNT)
        layout = PORT_WORLD_LAYOUT_FLOAT_5;
    const C3D_AttrInfo &attr = directComponentLayouts[layout];
    EmitWrites(c, GPUREG_ATTRIBBUFFERS_FORMAT_LOW, true, attr.flags, 2);
    if (PortWorldLayoutFour(layout)) {
        Emit(c, GPUREG_FIXEDATTRIB_INDEX, 0xF, 1);
        EmitWrites(c, GPUREG_FIXEDATTRIB_DATA0, true, directFixedNormal, 3);
    }
    u32 buffer[2];
    u32 stride;
    PortWorldLayoutBuffer(layout, &buffer[0], &buffer[1], &stride, NULL);
    EmitWrites(c, GPUREG_ATTRIBBUFFER0_CONFIG1, true, buffer, 2);
    c.direct.layout = layout;
    c.direct.componentsValid = true;
    c.direct.bufferStride = stride;
}

int WorldUniform(const char *name)
{
    return shaderInstanceGetUniformLocation(worldProgram.vertexShader, name);
}

void FindWorldUniforms()
{
    worldUniforms.projection = WorldUniform("projection");
    worldUniforms.modelview = WorldUniform("modelview");
    worldUniforms.normalMatrix = WorldUniform("normalMatrix");
    worldUniforms.cameraNormalMatrix = WorldUniform("cameraNormalMatrix");
    // Wheel set matrices require wheelRows to sit immediately after modelview and normalMatrix
    wheelRowsUniform = WorldUniform("wheelRows");
    if (wheelRowsUniform != worldUniforms.normalMatrix + 3 || worldUniforms.normalMatrix != worldUniforms.modelview + 3)
        wheelRowsUniform = -1;
    worldUniforms.lightDirection = WorldUniform("lightDirection");
    worldUniforms.lightColor = WorldUniform("lightColor");
    worldUniforms.ambient = WorldUniform("ambient");
    worldUniforms.surface = WorldUniform("surface");
    worldUniforms.materialColor = WorldUniform("materialColor");
    worldUniforms.shading = WorldUniform("shading");
    worldUniforms.lightLoop = WorldUniform("lightLoop");
    worldUniforms.localPosition = WorldUniform("localPosition");
    worldUniforms.localDirection = WorldUniform("localDirection");
    worldUniforms.localColor = WorldUniform("localColor");
    worldUniforms.localLoop = WorldUniform("localLoop");
    worldUniforms.lit = WorldUniform("lit");
    worldUniforms.dayNight = WorldUniform("dayNight");
    worldUniforms.fog = WorldUniform("fog");
    worldUniforms.directionals = WorldUniform("directionals");
    worldUniforms.locals = WorldUniform("locals");
    worldUniforms.lightOnly = WorldUniform("lightOnly");
    worldUniforms.envU = WorldUniform("envU");
    worldUniforms.envV = WorldUniform("envV");
    worldUniforms.envW = WorldUniform("envW");
    worldUniforms.specularDirection = WorldUniform("specularDirection");
    worldUniforms.specularHalf = WorldUniform("specularHalf");
    worldUniforms.specularColor = WorldUniform("specularColor");
    worldUniforms.envMap = WorldUniform("envMap");
    worldUniforms.envNormal = WorldUniform("envNormal");
    worldUniforms.cameraNormal = WorldUniform("cameraNormal");
    worldUniforms.specular = WorldUniform("specular");
    worldUniforms.uvTransform = WorldUniform("uvTransform");
    worldUniforms.stereoParams = WorldUniform("stereoParams");
    worldUniforms.stereoInfinity = WorldUniform("stereoInfinity");
}

// Touch uniform write pointers so citro3d marks them dirty for program rebinds:
// - citro3d only re-emits uniforms written through its API, not direct command writes
void MarkWorldUniforms()
{
    const int floats[][2] = {
        {worldUniforms.modelview, 3},
        {worldUniforms.normalMatrix, 3},
        {worldUniforms.cameraNormalMatrix, 3},
        {worldUniforms.lightDirection, PORT_MAX_DIRECTIONALS},
        {worldUniforms.lightColor, PORT_MAX_DIRECTIONALS},
        {worldUniforms.localPosition, PORT_MAX_LOCALS},
        {worldUniforms.localDirection, PORT_MAX_LOCALS},
        {worldUniforms.localColor, PORT_MAX_LOCALS},
        {worldUniforms.ambient, 1},
        {worldUniforms.surface, 1},
        {worldUniforms.materialColor, 1},
        {worldUniforms.shading, 1},
        {worldUniforms.envU, 1},
        {worldUniforms.envV, 1},
        {worldUniforms.envW, 1},
        {worldUniforms.specularDirection, 1},
        {worldUniforms.specularHalf, 1},
        {worldUniforms.specularColor, 1},
        {worldUniforms.uvTransform, 1},
        // Omit stereoParams so stereo slice recording never re-emits left-eye parallax into right-eye replay.
        {im2dDepthParamsUniform, 1},
        {grassBendUniform, 1},
    };
    for (unsigned i = 0; i < sizeof(floats) / sizeof(floats[0]); i++)
        if (floats[i][0] >= 0 && floats[i][0] + floats[i][1] <= C3D_FVUNIF_COUNT)
            C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, floats[i][0], floats[i][1]);
    if (worldUniforms.lightLoop >= 0x60)
        C3D_IVUnifWritePtr(GPU_VERTEX_SHADER, worldUniforms.lightLoop);
    if (worldUniforms.localLoop >= 0x60)
        C3D_IVUnifWritePtr(GPU_VERTEX_SHADER, worldUniforms.localLoop);
}

shaderProgram_s *WorldVariantProgram()
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (gpuCost.world == WORLD_APART)
        return &worldApartProgram;
    if (gpuCost.world == WORLD_SHORT)
        return &worldShortProgram;
#endif
    return &worldProgram;
}

void UpdateIm2DProjection(RenderContext &c)
{
    if (bottomPassActive) {
        bool same = !im2dProjectionOffscreen && im2dProjectionLeft == 0.0f && im2dProjectionRight == 320.0f;
        if (!same) {
            Mtx_OrthoTilt(&im2dProjection, 0.0f, 320.0f, 240.0f, 0.0f, 0.0f, 1.0f, true);
            im2dProjectionOffscreen = false;
            im2dProjectionLeft = 0.0f;
            im2dProjectionRight = 320.0f;
        }
        if (c.activeProgram != PROGRAM_IM2D) {
            if (!same)
                c.projectionProgram = PROGRAM_NONE;
            return;
        }
        if (same && c.projectionProgram == PROGRAM_IM2D)
            return;
        SetMatrixUniform(c, projectionUniform, &im2dProjection, 4);
        c.projectionProgram = PROGRAM_IM2D;
        if (c.main)
            PortCountersUniforms(4);
        return;
    }
    if (c.view.offscreenTarget) {
        bool same = im2dProjectionOffscreen && im2dProjectionOffscreenW == c.view.offscreenWidth &&
                    im2dProjectionOffscreenH == c.view.offscreenHeight;
        if (!same) {
            Mtx_Ortho(&im2dProjection, 0.0f, (float)c.view.offscreenWidth, 0.0f, (float)c.view.offscreenHeight, 0.0f,
                      1.0f, true);
            im2dProjectionOffscreen = true;
            im2dProjectionOffscreenW = c.view.offscreenWidth;
            im2dProjectionOffscreenH = c.view.offscreenHeight;
        }
        if (c.activeProgram != PROGRAM_IM2D) {
            if (!same)
                c.projectionProgram = PROGRAM_NONE;
            return;
        }
        if (same && c.projectionProgram == PROGRAM_IM2D)
            return;
        SetMatrixUniform(c, projectionUniform, &im2dProjection, 4);
        c.projectionProgram = PROGRAM_IM2D;
        if (c.main)
            PortCountersUniforms(4);
        return;
    }
    float left;
    float right;
    PortHudSqueezeRange(DISPLAY_WIDTH, DISPLAY_HEIGHT, PortHudFrontendActive(), &left, &right);
    bool same = !im2dProjectionOffscreen && left == im2dProjectionLeft && right == im2dProjectionRight;
    if (!same) {
        Mtx_OrthoTilt(&im2dProjection, left, right, 240.0f, 0.0f, 0.0f, 1.0f, true);
        im2dProjectionOffscreen = false;
        im2dProjectionLeft = left;
        im2dProjectionRight = right;
    }
    if (c.activeProgram != PROGRAM_IM2D) {
        if (!same)
            c.projectionProgram = PROGRAM_NONE;
        return;
    }
    if (same && c.projectionProgram == PROGRAM_IM2D)
        return;
    SetMatrixUniform(c, projectionUniform, &im2dProjection, 4);
    c.projectionProgram = PROGRAM_IM2D;
    if (c.main)
        PortCountersUniforms(4);
}

void RecordHardwareScissorReset(RenderContext &c)
{
    c.native.scissorMode = SCISSOR_OFF;
    c.native.scissorWidth = 0;
    c.native.scissorHeight = 0;
    c.native.scissorValid = true;
}

// Clip squeezed frontend Im2D or preserve a 1-pixel transparent shadow-map border.
void ApplyScissor(RenderContext &c, bool squeezed)
{
    if (bottomPassActive) {
        int mode = bottomScissorActive ? SCISSOR_BOTTOM : SCISSOR_OFF;
        if (c.native.scissorValid && c.native.scissorMode == mode)
            return;
        if (c.direct.active)
            ExitDirect(c);
        if (bottomScissorActive)
            C3D_SetScissor(GPU_SCISSOR_NORMAL, bottomScissorLeft, bottomScissorTop, bottomScissorRight,
                           bottomScissorBottom);
        else
            C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
        c.native.scissorMode = mode;
        c.native.scissorWidth = 0;
        c.native.scissorHeight = 0;
        c.native.scissorValid = true;
        return;
    }
    int mode = SCISSOR_OFF;
    int width = 0;
    int height = 0;
    if (c.view.offscreenTarget && c.view.offscreenWidth > 2 && c.view.offscreenHeight > 2) {
        mode = SCISSOR_OFFSCREEN_BORDER;
        width = c.view.offscreenWidth;
        height = c.view.offscreenHeight;
#ifdef GTASA_3DS_TEST_HARNESS
    } else if (squeezed && gpuCost.viewSide >= 1000) {
#else
    } else if (squeezed) {
#endif
        mode = SCISSOR_SQUEEZED;
    }
    if (c.native.scissorValid && c.native.scissorMode == mode &&
        (mode != SCISSOR_OFFSCREEN_BORDER || (c.native.scissorWidth == width && c.native.scissorHeight == height)))
        return;
    if (c.direct.active)
        ExitDirect(c);
    if (mode == SCISSOR_OFFSCREEN_BORDER)
        C3D_SetScissor(GPU_SCISSOR_NORMAL, 1, 1, (u32)(width - 1), (u32)(height - 1));
    else if (mode == SCISSOR_SQUEEZED) {
        u32 sLeft = 0, sTop = 0, sRight = 0, sBottom = 0;
        PortTop2DScissorSqueezedBounds(activeTop2DMode, &sLeft, &sTop, &sRight, &sBottom);
        C3D_SetScissor(GPU_SCISSOR_NORMAL, sLeft, sTop, sRight, sBottom);
    } else
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    c.native.scissorMode = mode;
    c.native.scissorWidth = width;
    c.native.scissorHeight = height;
    c.native.scissorValid = true;
}

void UpdateIm2DDepthParams(RenderContext &c)
{
    if (im2dDepthParamsUniform < 0)
        return;
    C3D_FVec value;
    if (!bottomPassActive && !c.view.offscreenTarget && c.view.valid && c.view.nearPlane > 0.0f &&
        c.view.farPlane > c.view.nearPlane) {
        float invNear = 1.0f / c.view.nearPlane;
        float invFar = 1.0f / c.view.farPlane;
        value.x = invNear;
        value.y = -(invNear - invFar);
        value.z = 0.005f;
        value.w = invFar;
    } else {
        value.x = 0.0f;
        value.y = 0.0f;
        value.z = 2.0f;
        value.w = 0.0f;
    }
    if (c.uniformCache.im2dDepthValid && !memcmp(&value, &c.uniformCache.im2dDepthParams, sizeof(value)))
        return;
    SetFloatUniforms(c, im2dDepthParamsUniform, &value, 1);
    c.uniformCache.im2dDepthParams = value;
    c.uniformCache.im2dDepthValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

// Programs share one DVLP: switching skips code upload
// - the shared projection register is reloaded
// - attribute layouts differ per program
void UseProgram(RenderContext &c, ShaderProgram program)
{
    if (program == PROGRAM_IM2D) {
        UpdateIm2DProjection(c);
        ApplyScissor(c, !bottomPassActive && !c.view.offscreenTarget &&
                            (im2dProjectionLeft < 0.0f || im2dProjectionRight > DISPLAY_WIDTH));
    } else {
        ApplyScissor(c, false);
    }
    if (program == c.activeProgram) {
        if (program == PROGRAM_IM2D)
            UpdateIm2DDepthParams(c);
        return;
    }
    if (c.main)
        FarBreak(FAR_BREAK_PROGRAM);
    // Return GPU control to citro3d before switching shader programs
    ExitDirect(c);
    bool wasPed = c.activeProgram == PROGRAM_PED || c.activeProgram == PROGRAM_SKIN_PED;
    bool isPed = program == PROGRAM_PED || program == PROGRAM_SKIN_PED;
    if (wasPed && !isPed)
        UnbindPedLightEnv(c);
    if (program == PROGRAM_WORLD) {
        C3D_BindProgram(WorldVariantProgram());
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_GRASS) {
        // Grass shader shares world attributes and DVLP while adding vertex wind bend
        C3D_BindProgram(&grassProgram);
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_PED) {
        // Ped lighting shader shares world attributes while routing lighting to C3D_LightEnv
        C3D_BindProgram(&pedProgram);
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_SKIN_WORLD) {
        C3D_BindProgram(&skinWorldProgram);
        SetSkinAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_SKIN;
    } else if (program == PROGRAM_SKIN_PED) {
        C3D_BindProgram(&skinPedProgram);
        SetSkinAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_SKIN;
    } else {
        C3D_BindProgram(&im2dProgram);
        SetIm2DAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_IM2D;
    }
    c.activeProgram = program;
    c.native.fixedValid = false;
    c.native.pedCombinerValid = false;
    c.native.cullValid = false;
    c.native.bufferValid = false;
    // Preserve freshly staged world normal matrices across world program binds.
    bool keepObjectNormals = program == PROGRAM_WORLD && c.objectValid && c.objectNormalsValid;
    bool keepObjectCameraNormals = program == PROGRAM_WORLD && c.objectValid && c.objectCameraNormalsValid;
    // Binding reloads shader bools and constants
    InvalidateUniformCache(c);
    if (keepObjectNormals)
        c.objectNormalsValid = true;
    if (keepObjectCameraNormals)
        c.objectCameraNormalsValid = true;
    if (c.main)
        PortCountersChange(PORT_CHANGE_PROGRAM);
    // All non-Im2D programs share the camera view projection matrix
    ShaderProgram projection = program == PROGRAM_IM2D ? PROGRAM_IM2D : PROGRAM_WORLD;
    if (c.projectionProgram != projection) {
        SetMatrixUniform(c, projectionUniform,
                         projection == PROGRAM_WORLD ? &c.view.projection[0] : &im2dProjection, 4);
        c.projectionProgram = projection;
        if (c.main)
            PortCountersUniforms(4);
    }
    if (program == PROGRAM_IM2D)
        UpdateIm2DDepthParams(c);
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

void WaitGxQueueIdle()
{
    DrainGxQueueNow();
}

void ReleaseTopTargets()
{
    if (topTarget)
        C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_LEFT, 0);
    if (stereoOutputActive) {
        C3D_RenderTargetSetOutput(NULL, GFX_TOP, GFX_RIGHT, 0);
        gfxSet3D(false);
        stereoOutputActive = false;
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
    frameStereoActive = false;
    framePaced = false;
    paceExitTick = 0;
    paceExitVBlank = 0;
    prevPaceExitTick = 0;
    firstGpuSubmitTick = 0;
    prevFrameActiveCpuMs = 0.0f;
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
    char vramDetail[128];
    FormatVramTexReport(vramDetail, sizeof(vramDetail));
    PortDiagEvent("renderer", vramDetail);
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
    // Restore hardware display gamma ramp before releasing render targets
    PortGammaStop();
    PortSuspendShutdown();
    PortSkinShutdown();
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

GPU_BLENDFACTOR BlendFactor(RwBlendFunction blend)
{
    static const GPU_BLENDFACTOR factors[] = {
        GPU_ZERO, GPU_ZERO, GPU_ONE, GPU_SRC_COLOR, GPU_ONE_MINUS_SRC_COLOR, GPU_SRC_ALPHA,
        GPU_ONE_MINUS_SRC_ALPHA, GPU_DST_ALPHA, GPU_ONE_MINUS_DST_ALPHA, GPU_DST_COLOR,
        GPU_ONE_MINUS_DST_COLOR, GPU_SRC_ALPHA_SATURATE,
    };
    return blend >= rwBLENDZERO && blend <= rwBLENDSRCALPHASAT ? factors[blend] : GPU_ONE;
}

GPU_TESTFUNC TestFunction(RwAlphaTestFunction function)
{
    static const GPU_TESTFUNC functions[] = {
        GPU_ALWAYS, GPU_NEVER, GPU_LESS, GPU_EQUAL, GPU_LEQUAL, GPU_GREATER, GPU_NOTEQUAL, GPU_GEQUAL, GPU_ALWAYS,
    };
    return function >= rwALPHATESTFUNCTIONNEVER && function <= rwALPHATESTFUNCTIONALWAYS ? functions[function] : GPU_ALWAYS;
}

// Map RenderWare D3D stencil comparison enum order to PICA200 GPU_TESTFUNC values
GPU_TESTFUNC StencilFunction(RwStencilFunction function)
{
    static const GPU_TESTFUNC functions[] = {
        GPU_ALWAYS, GPU_NEVER, GPU_LESS, GPU_EQUAL, GPU_LEQUAL, GPU_GREATER, GPU_NOTEQUAL, GPU_GEQUAL, GPU_ALWAYS,
    };
    return function >= rwSTENCILFUNCTIONNEVER && function <= rwSTENCILFUNCTIONALWAYS ? functions[function] : GPU_ALWAYS;
}

GPU_STENCILOP StencilOperation(RwStencilOperation operation)
{
    static const GPU_STENCILOP operations[] = {
        GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_ZERO, GPU_STENCIL_REPLACE, GPU_STENCIL_INCR,
        GPU_STENCIL_DECR, GPU_STENCIL_INVERT, GPU_STENCIL_INCR_WRAP, GPU_STENCIL_DECR_WRAP,
    };
    return operation >= rwSTENCILOPERATIONKEEP && operation <= rwSTENCILOPERATIONDECR ? operations[operation] : GPU_STENCIL_KEEP;
}

GPU_TEXTURE_WRAP_PARAM WrapMode(RwTextureAddressMode mode)
{
    switch (mode) {
    case rwTEXTUREADDRESSCLAMP:
        return GPU_CLAMP_TO_EDGE;
    case rwTEXTUREADDRESSBORDER:
        return GPU_CLAMP_TO_BORDER;
    case rwTEXTUREADDRESSMIRROR:
        return GPU_MIRRORED_REPEAT;
    default:
        return GPU_REPEAT;
    }
}

// Bind a texture, never NULL
// - citro3d reads a unit's type through the pointer
// - a NULL there aborts on the console
void BindTexture(RenderContext &c, int unit, C3D_Tex *texture)
{
    C3D_Tex *bound = texture ? texture : &whiteTexture;
    c.boundUnits |= (u8)BIT(unit);
    if (c.direct.active)
        EmitTexture(c, unit, bound);
    else
        C3D_TexBind(unit, bound);
}

// Texture source for one draw
struct DrawTexture {
    RasterData *data;
    RwTextureFilterMode filter;
    RwTextureAddressMode addressU;
    RwTextureAddressMode addressV;
};
struct ResolvedTexture {
    C3D_Tex *texture;
    u32 border;
    u32 dim;
    u32 param;
    u32 lodParam;
    u32 address;
    u8 fmt;
    bool alpha;
    bool allocated;
    // Replaces texture alpha with primary alpha for opaque RGBA8 camera-raster copies
    bool opaqueTex;
};

void StateTexture(const RenderContext &c, DrawTexture &texture)
{
    texture.data = GetRasterData(c.state.texture);
    texture.filter = c.state.filter;
    texture.addressU = c.state.addressU;
    texture.addressV = c.state.addressV;
}

// Resolve texture pointer and compute immutable sampler words without mutating RasterData
void ResolveTexture(const DrawTexture &source, ResolvedTexture &resolved)
{
    RasterData *data = source.data;
    if (data && data->allocated) {
        const C3D_Tex *tex = &data->texture;
        resolved.texture = &data->texture;
        resolved.alpha = data->alpha;
        resolved.allocated = true;
        resolved.opaqueTex = data->cameraCopy && !data->alpha;
        bool linear = source.filter == rwFILTERLINEAR || source.filter == rwFILTERMIPLINEAR ||
                      source.filter == rwFILTERLINEARMIPLINEAR;
        bool mipLinear = source.filter == rwFILTERLINEARMIPNEAREST || source.filter == rwFILTERLINEARMIPLINEAR;
        GPU_TEXTURE_FILTER_PARAM filt = linear ? GPU_LINEAR : GPU_NEAREST;
        GPU_TEXTURE_FILTER_PARAM mipFilt = mipLinear ? GPU_LINEAR : GPU_NEAREST;
        GPU_TEXTURE_WRAP_PARAM wrapS = data->cameraCopy ? WrapMode(source.addressV) : WrapMode(source.addressU);
        GPU_TEXTURE_WRAP_PARAM wrapT = data->cameraCopy ? WrapMode(source.addressU) : WrapMode(source.addressV);
        resolved.border = tex->border;
        resolved.dim = tex->dim;
        resolved.param = ComputeTexParam(data->baseParam, filt, filt, mipFilt, wrapS, wrapT);
        resolved.lodParam = tex->lodParam;
        resolved.fmt = (u8)(tex->fmt & 0xF);
        resolved.address = data->physAddress ? data->physAddress : osConvertVirtToPhys(tex->data);
    } else {
        resolved.texture = &whiteTexture;
        resolved.alpha = data && data->alpha;
        resolved.allocated = false;
        resolved.opaqueTex = false;
        resolved.border = whiteTexture.border;
        resolved.dim = whiteTexture.dim;
        resolved.param = whiteTexture.param;
        resolved.lodParam = whiteTexture.lodParam;
        resolved.fmt = (u8)(whiteTexture.fmt & 0xF);
        resolved.address = whiteTexturePhysAddress ? whiteTexturePhysAddress : osConvertVirtToPhys(whiteTexture.data);
    }
}

void ApplyTexture(RenderContext &c, const ResolvedTexture &resolved)
{
    C3D_Tex *texture = resolved.texture;
    // Sampler changes need a rebind too
    if (!c.native.textureValid || texture != c.native.texture || resolved.param != c.native.textureParam) {
        if (c.direct.active) {
            c.boundUnits |= (u8)BIT(0);
            EmitTextureWords(c, 0, texture, resolved.border, resolved.dim, resolved.param, resolved.lodParam,
                             resolved.fmt, resolved.address);
        } else if (texture != &whiteTexture) {
            c.boundTexCopy[0] = *texture;
            c.boundTexCopy[0].param = resolved.param;
            BindTexture(c, 0, &c.boundTexCopy[0]);
        } else {
            BindTexture(c, 0, texture);
        }
        c.native.texture = texture;
        c.native.textureParam = resolved.param;
        c.native.textureValid = true;
        if (c.main)
            PortCountersChange(PORT_CHANGE_TEXTURE);
    }
}

// RenderWare ARGB to TEV 0xAABBGGRR
u32 CombinerColor(RwUInt32 argb)
{
    return (argb & 0xff00ff00) | ((argb >> 16) & 0xff) | ((argb & 0xff) << 16);
}

// Restore TEV stages 1-3 from baseStages after a vehicle pass chain
void RestoreBaseStages(RenderContext &c)
{
    for (int unit = 1; unit < 4; unit++)
        SetStage(c, unit, c.baseStages[unit]);
    c.passStages = false;
    c.native.pedCombinerValid = false;
    if (c.main)
        PortCountersChange(PORT_CHANGE_COMBINER);
}

bool FogStage(RenderContext &c)
{
    return c.state.fog && PortDrawPassOn(PORT_PASS_FOG);
}

void ApplyCombiner(RenderContext &c, bool fog, bool world, bool opaqueTex = false)
{
    bool offscreenShadow = c.view.offscreenTarget != NULL && world;
    if (offscreenShadow)
        fog = false;
    RwUInt32 fogColor = fog ? c.state.fogColor : 0;
    // Debug modes differ per program: no cache
    if (!RENDER_DEBUG && c.native.fixedValid && c.native.fog == fog && c.native.fogColor == fogColor &&
        c.native.opaqueTex == opaqueTex && c.native.offscreenShadow == offscreenShadow) {
        // World draws: ApplyPass keeps or restores
        if (c.passStages && !world)
            RestoreBaseStages(c);
        return;
    }
    C3D_TexEnv stages[6];
    C3D_TexEnv *environment = &stages[0];
    C3D_TexEnvInit(environment);
    if (offscreenShadow) {
        // Emit opaque white silhouette pixels onto black-cleared offscreen shadow texture.
        C3D_TexEnvSrc(environment, C3D_Both, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
        C3D_TexEnvFunc(environment, C3D_Both, GPU_REPLACE);
        C3D_TexEnvColor(environment, 0xffffffff);
    } else if (opaqueTex) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvSrc(environment, C3D_Alpha, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_Alpha, GPU_REPLACE);
    } else {
        C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_Both, GPU_MODULATE);
    }
    if (!offscreenShadow && world && RENDER_DEBUG == 2) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_REPLACE);
    } else if (!offscreenShadow && world && RENDER_DEBUG == 3) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_REPLACE);
    } else if (!offscreenShadow && world && RENDER_DEBUG == 5) {
        // Fog amount as grey, opaque
        C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE1, GPU_CONSTANT, GPU_CONSTANT);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
        C3D_TexEnvSrc(environment, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
        C3D_TexEnvFunc(environment, C3D_Both, GPU_REPLACE);
        C3D_TexEnvColor(environment, 0xffffffff);
        fog = false;
    }
    environment = &stages[1];
    C3D_TexEnvInit(environment);
    if (fog) {
        // fog * amount + previous * (1 - amount)
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE1);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerColor(fogColor));
    }
    for (int unit = 2; unit < 6; unit++)
        C3D_TexEnvInit(&stages[unit]);
    for (int unit = 0; unit < 6; unit++)
        SetStage(c, unit, stages[unit]);
    // Save stages 1-3 as the base chain for RestoreBaseStages
    memcpy(c.baseStages + 1, stages + 1, 3 * sizeof(C3D_TexEnv));
    c.passStages = false;
    c.native.fog = fog;
    c.native.fogColor = fogColor;
    c.native.opaqueTex = opaqueTex;
    c.native.offscreenShadow = offscreenShadow;
    c.native.fixedValid = true;
    c.native.pedCombinerValid = false;
    if (c.main)
        PortCountersChange(PORT_CHANGE_COMBINER);
}

// Configure TEV stages for PICA200 per-fragment ped lighting, specular, and Fresnel rim
void ApplyPedCombiner(RenderContext &c, bool fog, bool opaqueTex, RwUInt32 rimColor)
{
    RwUInt32 fogColor = fog ? c.state.fogColor : 0;
    if (c.native.pedCombinerValid && c.native.pedCombinerFog == fog && c.native.pedCombinerFogColor == fogColor &&
        c.native.pedCombinerOpaqueTex == opaqueTex) {
        if (c.native.pedRimColor == rimColor)
            return;
        C3D_TexEnv stage3 = c.direct.stage[3];
        C3D_TexEnvColor(&stage3, rimColor);
        SetStage(c, 3, stage3);
        c.native.pedRimColor = rimColor;
        if (c.main)
            PortCountersChange(PORT_CHANGE_COMBINER);
        return;
    }
    C3D_TexEnv stages[6];
    // Stage 0: fragment diffuse+ambient plus prelit; alpha from material/texture
    C3D_TexEnv *env = &stages[0];
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_FRAGMENT_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_ADD);
    if (opaqueTex) {
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    } else {
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
    }
    // Stage 1: modulate diffuse texture
    env = &stages[1];
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PREVIOUS, GPU_PREVIOUS);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    // Stage 2: add per-fragment specular highlight
    env = &stages[2];
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_FRAGMENT_SECONDARY_COLOR, GPU_PREVIOUS);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_ADD);
    // Stage 3: add Schlick Fresnel rim tinted by scene light
    env = &stages[3];
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_FRAGMENT_SECONDARY_COLOR, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MULTIPLY_ADD);
    C3D_TexEnvColor(env, rimColor);
    // Stage 4: linear fog
    env = &stages[4];
    C3D_TexEnvInit(env);
    if (fog) {
        C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE1);
        C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(env, CombinerColor(fogColor));
    }
    C3D_TexEnvInit(&stages[5]);
    for (int unit = 0; unit < 6; unit++)
        SetStage(c, unit, stages[unit]);
    c.passStages = false;
    c.native.fixedValid = false;
    c.native.pedCombinerValid = true;
    c.native.pedCombinerFog = fog;
    c.native.pedCombinerFogColor = fogColor;
    c.native.pedCombinerOpaqueTex = opaqueTex;
    c.native.pedRimColor = rimColor;
    if (c.main)
        PortCountersChange(PORT_CHANGE_COMBINER);
}

// D3D9 culls clockwise as back faces
// - the tilted projection keeps the winding
GPU_CULLMODE CullMode(RwCullMode mode)
{
    switch (mode) {
    case rwCULLMODECULLBACK:
        return GPU_CULL_BACK_CCW;
    case rwCULLMODECULLFRONT:
        return GPU_CULL_FRONT_CCW;
    default:
        return GPU_CULL_NONE;
    }
}

void ApplyCull(RenderContext &c, GPU_CULLMODE mode)
{
    if (c.native.cullValid && c.native.cullMode == mode)
        return;
    SetCull(c, mode);
    c.native.cullMode = mode;
    c.native.cullValid = true;
    if (c.main)
        PortCountersChange(PORT_CHANGE_CULL);
}

void ApplyResolvedRenderState(RenderContext &c, const ResolvedTexture &texture, bool world, bool fog,
                              GPU_CULLMODE cull, bool blendPass, bool applyCombiner = true)
{
    ApplyTexture(c, texture);
    if (applyCombiner)
        ApplyCombiner(c, fog, world, texture.opaqueTex);
    ApplyCull(c, cull);

    bool blend = c.state.vertexAlpha || texture.alpha;
    // Disable alpha blending on world draws when the blend pass toggle is off
    bool blended = blend && blendPass;
    if (!c.native.blendValid || (c.stateDirty & STATE_DIRTY_BLEND) || blended != c.native.blended) {
        GPU_BLENDFACTOR sourceBlend = blended ? BlendFactor(c.state.sourceBlend) : GPU_ONE;
        GPU_BLENDFACTOR destBlend = blended ? BlendFactor(c.state.destBlend) : GPU_ZERO;
        if (!c.native.blendValid || sourceBlend != c.native.sourceBlend || destBlend != c.native.destBlend) {
            SetBlend(c, sourceBlend, destBlend);
            c.native.sourceBlend = sourceBlend;
            c.native.destBlend = destBlend;
            c.native.blendValid = true;
            if (c.main)
                PortCountersChange(PORT_CHANGE_BLEND);
        }
        c.native.blended = blended;
        c.stateDirty &= (u8)~STATE_DIRTY_BLEND;
    }

    bool alphaTest = c.state.alphaFunction != rwALPHATESTFUNCTIONALWAYS && blend;
    if (!c.native.alphaValid || (c.stateDirty & STATE_DIRTY_ALPHA) || alphaTest != c.native.alphaTest) {
        GPU_TESTFUNC alphaFunction = TestFunction(c.state.alphaFunction);
        int alphaReference = (int)c.state.alphaReference;
        if (!c.native.alphaValid || alphaTest != c.native.alphaTest || alphaFunction != c.native.alphaFunction ||
            alphaReference != c.native.alphaReference) {
            SetAlphaTest(c, alphaTest, alphaFunction, alphaReference);
            c.native.alphaTest = alphaTest;
            c.native.alphaFunction = alphaFunction;
            c.native.alphaReference = alphaReference;
            c.native.alphaValid = true;
            if (c.main)
                PortCountersChange(PORT_CHANGE_ALPHA);
        }
        c.stateDirty &= (u8)~STATE_DIRTY_ALPHA;
    }

    if (!c.native.depthValid || (c.stateDirty & STATE_DIRTY_DEPTH)) {
        // Depth is reversed: near 1, far 0
        GPU_TESTFUNC depthFunction = c.state.depthTest ? GPU_GEQUAL : GPU_ALWAYS;
        GPU_WRITEMASK writeMask =
            (GPU_WRITEMASK)((c.state.colorWriteMask & GPU_WRITE_COLOR) | (c.state.depthWrite ? GPU_WRITE_DEPTH : 0));
        if (!c.native.depthValid || c.state.depthTest != c.native.depthTest || depthFunction != c.native.depthFunction ||
            writeMask != c.native.writeMask) {
            SetDepthTest(c, c.state.depthTest, depthFunction, writeMask);
            c.native.depthTest = c.state.depthTest;
            c.native.depthFunction = depthFunction;
            c.native.writeMask = writeMask;
            c.native.depthValid = true;
            if (c.main)
                PortCountersChange(PORT_CHANGE_DEPTH);
        }
        c.stateDirty &= (u8)~STATE_DIRTY_DEPTH;
    }

    if (!c.native.stencilValid || (c.stateDirty & STATE_DIRTY_STENCIL)) {
        if (!c.native.stencilValid || c.state.stencil || c.native.stencil) {
            GPU_TESTFUNC stencilFunction = StencilFunction(c.state.stencilFunction);
            GPU_STENCILOP stencilFail = StencilOperation(c.state.stencilFail);
            GPU_STENCILOP stencilZFail = StencilOperation(c.state.stencilZFail);
            GPU_STENCILOP stencilPass = StencilOperation(c.state.stencilPass);
            int stencilReference = c.state.stencilReference & 0xff;
            int stencilMask = (int)(c.state.stencilMask & 0xff);
            int stencilWriteMask = (int)(c.state.stencilWriteMask & 0xff);
            if (!c.native.stencilValid || c.state.stencil != c.native.stencil ||
                stencilFunction != c.native.stencilFunction || stencilReference != c.native.stencilReference ||
                stencilMask != c.native.stencilMask || stencilWriteMask != c.native.stencilWriteMask ||
                stencilFail != c.native.stencilFail || stencilZFail != c.native.stencilZFail ||
                stencilPass != c.native.stencilPass) {
                SetStencil(c, c.state.stencil, stencilFunction, stencilReference, stencilMask, stencilWriteMask,
                           stencilFail, stencilZFail, stencilPass);
                c.native.stencil = c.state.stencil;
                c.native.stencilFunction = stencilFunction;
                c.native.stencilReference = stencilReference;
                c.native.stencilMask = stencilMask;
                c.native.stencilWriteMask = stencilWriteMask;
                c.native.stencilFail = stencilFail;
                c.native.stencilZFail = stencilZFail;
                c.native.stencilPass = stencilPass;
                c.native.stencilValid = true;
                if (c.main)
                    PortCountersChange(PORT_CHANGE_STENCIL);
            }
        }
        c.stateDirty &= (u8)~STATE_DIRTY_STENCIL;
    }
}

void ApplyRenderState(RenderContext &c, const DrawTexture &texture, bool world, bool applyCombiner = true)
{
    if (c.main && frameActive)
        NoteVramTextureUse(texture.data);
    GPU_CULLMODE cull = world ? CullMode(c.state.cullMode) : GPU_CULL_NONE;
    if (world && vpath.cull)
        cull = vpath.cull == 1 ? CullMode(rwCULLMODECULLBACK) : GPU_CULL_NONE;
    ResolvedTexture resolved;
    ResolveTexture(texture, resolved);
    ApplyResolvedRenderState(c, resolved, world, world && FogStage(c), cull,
                             !world || PortDrawPassOn(PORT_PASS_BLEND), applyCombiner);
}

// Reject a whole draw that cannot fit
// - libctru panics on overflow mid-draw
// - citro3d splits never free space inside a frame
bool ReserveCommands(RenderContext &c, RwInt32 vertices)
{
    u32 size = *c.writer.size, offset = PortGpuWords(c.writer);
    u32 needed = (u32)vertices * GX_WORDS_PER_VERTEX + GX_RESERVED_WORDS;
    if (offset <= size && needed <= size - offset)
        return true;
    if (!c.droppedDraws)
        PortDiagFailure("gx command buffer", NULL, (int)(needed * 4));
    c.droppedDraws++;
    return false;
}

const PortCameraCopyLayout *CameraCopyLayout(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->cameraCopy ? &data->copyLayout : NULL;
}

bool HasCameraCopy(RwRaster *raster)
{
    return CameraCopyLayout(raster) != NULL;
}

bool HasOffscreenTarget(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->offscreenTarget != NULL;
}

// Clamp Im2D rhw into finite PICA200 float24 range, zeroing subnormal or overflow exponents
float SafeIm2DRhw(float value)
{
    union {
        float f;
        u32 u;
    } bits;
    bits.f = value;
    u32 exponent = (bits.u >> 23) & 0xff;
    if (exponent < 64)
        return 0.0f;
    if (exponent >= 191)
        return 0.0f;
    bits.u &= 0xffffff80u;
    return bits.f;
}

void SendVertex(const RwIm2DVertex *input, const PortCameraCopyLayout *uvRemap = NULL)
{
    C3D_ImmSendAttrib(input->x, input->y, input->z, SafeIm2DRhw(input->rhw));
    C3D_ImmSendAttrib(BYTE_TO_FLOAT[(input->emissiveColor >> 16) & 0xff],
                      BYTE_TO_FLOAT[(input->emissiveColor >> 8) & 0xff],
                      BYTE_TO_FLOAT[input->emissiveColor & 0xff],
                      BYTE_TO_FLOAT[(input->emissiveColor >> 24) & 0xff]);
    float u = input->u;
    float v = input->v;
    if (uvRemap)
        PortCameraCopyRemapUV(*uvRemap, u, v, &u, &v);
    C3D_ImmSendAttrib(u, v, 0.0f, 1.0f);
}

GPU_Primitive_t PrimitiveType(RwPrimitiveType type)
{
    switch (type) {
    case rwPRIMTYPETRISTRIP:
        return GPU_TRIANGLE_STRIP;
    case rwPRIMTYPETRIFAN:
        return GPU_TRIANGLE_FAN;
    default:
        return GPU_TRIANGLES;
    }
}

struct Im2DBufferVertex {
    float position[4];
    float color[4];
    float texCoord[2];
};

// Quantize float32 to PICA200 float24 precision so buffered and immediate Im2D draws match:
// - exponents outside f24 range map to signed zero or infinity like f32tof24
float F24Value(float value)
{
    union {
        float f;
        u32 u;
    } bits;
    bits.f = value;
    u32 exponent = (bits.u >> 23) & 0xff;
    if (exponent < 64)
        bits.u &= 0x80000000u;
    else if (exponent >= 191)
        bits.u = (bits.u & 0x80000000u) | 0x7f800000u;
    else
        bits.u &= 0xffffff80u;
    return bits.f;
}

// Colour channels as SendVertex sends them
float im2dChannel[256];
bool im2dChannelReady;

// Map triangle-list vertex index i back to triangle-strip or fan source index, preserving winding
RwInt32 ListedVertex(RwPrimitiveType type, RwInt32 i)
{
    RwInt32 triangle = i / 3;
    RwInt32 corner = i % 3;
    if (type == rwPRIMTYPETRIFAN)
        return corner ? triangle + corner : 0;
    if (type == rwPRIMTYPETRISTRIP && (triangle & 1) && corner < 2)
        return triangle + 1 - corner;
    return type == rwPRIMTYPETRILIST ? i : triangle + corner;
}

// Compute one physical screen pixel width in current Im2D projection X units
float Im2DPixelX()
{
    if (bottomPassActive || im2dProjectionOffscreen)
        return 1.0f;
    float span = im2dProjectionRight - im2dProjectionLeft;
    return span > 0.0f ? span / (float)DISPLAY_WIDTH : 1.0f;
}

void WriteIm2DBufferVertex(Im2DBufferVertex &vertex, const RwIm2DVertex &input,
                           const PortCameraCopyLayout *uvRemap = NULL)
{
    vertex.position[0] = F24Value(input.x);
    vertex.position[1] = F24Value(input.y);
    vertex.position[2] = F24Value(input.z);
    vertex.position[3] = SafeIm2DRhw(input.rhw);
    vertex.color[0] = im2dChannel[(input.emissiveColor >> 16) & 0xff];
    vertex.color[1] = im2dChannel[(input.emissiveColor >> 8) & 0xff];
    vertex.color[2] = im2dChannel[input.emissiveColor & 0xff];
    vertex.color[3] = im2dChannel[(input.emissiveColor >> 24) & 0xff];
    float u = input.u;
    float v = input.v;
    if (uvRemap)
        PortCameraCopyRemapUV(*uvRemap, u, v, &u, &v);
    vertex.texCoord[0] = F24Value(u);
    vertex.texCoord[1] = F24Value(v);
}

// Submit Im2D primitives as buffered triangle lists from the per-frame transient ring:
// - expanding strips and fans to lists avoids fan rendering issues; returns false when full
bool DrawIm2DBuffer(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices,
                    const RwImVertexIndex *indices, RwInt32 count)
{
    RwInt32 triangles = PortIm2DTriangleCount(type, count);
    // Nothing to draw, as on the GPU
    if (triangles <= 0)
        return true;
    RwInt32 listed = triangles * 3;
    Im2DBufferVertex *out = (Im2DBufferVertex *)PortRenderTransientAlloc((size_t)listed * sizeof(Im2DBufferVertex));
    if (!out)
        return false;
    if (!im2dChannelReady) {
        for (int i = 0; i < 256; i++)
            im2dChannel[i] = F24Value(i / 255.0f);
        im2dChannelReady = true;
    }
    const PortCameraCopyLayout *uvRemap = CameraCopyLayout(c.state.texture);
    if (PortIm2DIsExpandedPrimitive(type)) {
        float pixelX = Im2DPixelX();
        RwInt32 primitives = PortIm2DPrimitiveCount(type, count);
        for (RwInt32 p = 0; p < primitives; p++) {
            RwIm2DVertex quad[6];
            PortIm2DExpandPrimitive(type, vertices, indices, p, pixelX, 1.0f, quad);
            for (int k = 0; k < 6; k++)
                WriteIm2DBufferVertex(out[p * 6 + k], quad[k], uvRemap);
        }
    } else {
        for (RwInt32 i = 0; i < listed; i++) {
            RwInt32 source = ListedVertex(type, i);
            const RwIm2DVertex &input = vertices[indices ? indices[source] : source];
            WriteIm2DBufferVertex(out[i], input, uvRemap);
        }
    }
    C3D_BufInfo *buffers = C3D_GetBufInfo();
    BufInfo_Init(buffers);
    BufInfo_Add(buffers, out, sizeof(Im2DBufferVertex), 3, 0x210);
    // The world paths bind theirs again
    c.native.bufferValid = false;
    c.direct.bufferValid = false;
    if (c.main)
        PortCountersChange(PORT_CHANGE_BUFFER);
    C3D_DrawArrays(GPU_TRIANGLES, 0, listed);
    return true;
}

void DrawIm2D(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, const RwImVertexIndex *indices,
              RwInt32 count)
{
    if (im2dBuffer && DrawIm2DBuffer(c, type, vertices, indices, count))
        return;
    // Record transient ring exhaustion and fall back to immediate Im2D submission
    if (im2dBuffer)
        im2dRingRefused++;
    const PortCameraCopyLayout *uvRemap = CameraCopyLayout(c.state.texture);
    if (PortIm2DIsExpandedPrimitive(type)) {
        RwInt32 primitives = PortIm2DPrimitiveCount(type, count);
        if (primitives <= 0)
            return;
        float pixelX = Im2DPixelX();
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (RwInt32 p = 0; p < primitives; p++) {
            RwIm2DVertex quad[6];
            PortIm2DExpandPrimitive(type, vertices, indices, p, pixelX, 1.0f, quad);
            for (int k = 0; k < 6; k++)
                SendVertex(&quad[k], uvRemap);
        }
        C3D_ImmDrawEnd();
        return;
    }
    C3D_ImmDrawBegin(PrimitiveType(type));
    for (RwInt32 i = 0; i < count; i++)
        SendVertex(&vertices[indices ? indices[i] : i], uvRemap);
    C3D_ImmDrawEnd();
}

unsigned long im2dTypes[rwPRIMTYPEPOINTLIST + 1];
unsigned long im3dTypes[rwPRIMTYPEPOINTLIST + 1];

void CountType(unsigned long *types, RwPrimitiveType type)
{
    types[type >= rwPRIMTYPELINELIST && type <= rwPRIMTYPEPOINTLIST ? type : 0]++;
}

// Camera-texture rasters hold no image unless RasterRenderFast or an offscreen RT backs them
bool CameraTexture(RwRaster *raster)
{
    while (raster && raster->parent && raster->parent != raster)
        raster = raster->parent;
    return raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
}

// Skip and count a camera-texture draw lacking a copy
bool SkipCameraTexture(RenderContext &c, RwRaster *raster)
{
    if (!CameraTexture(raster) || HasCameraCopy(raster) || HasOffscreenTarget(raster))
        return false;
    c.frameStats.cameraTextureDraws++;
    return true;
}

// The PC colour filter quad (PostEffects.cpp:1826)
// - camera texture, SRCALPHA/ONE, vertex alpha
// - depth test off, one colour, six indices
bool ColourFilterQuad(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, RwInt32 numVertices,
                      RwInt32 numIndices)
{
    if (type != rwPRIMTYPETRILIST || numVertices != 4 || numIndices != 6)
        return false;
    if (!CameraTexture(c.state.texture) || !c.state.vertexAlpha || c.state.depthTest)
        return false;
    if (c.state.sourceBlend != rwBLENDSRCALPHA || c.state.destBlend != rwBLENDONE)
        return false;
    for (int i = 1; i < 4; i++)
        if (vertices[i].emissiveColor != vertices[0].emissiveColor)
            return false;
    return true;
}

// Accumulate a fallback colour-filter quad when no camera copy or offscreen RT exists:
// - each quad adds colour * alpha onto the 1:1 opaque copy multiply factor
bool DeferColourFilter(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, RwInt32 numVertices,
                       const RwImVertexIndex *indices, RwInt32 numIndices)
{
    if (HasCameraCopy(c.state.texture) || HasOffscreenTarget(c.state.texture))
        return false;
    if (!ColourFilterQuad(c, type, vertices, numVertices, numIndices))
        return false;
    if (!c.colourFilter.pending) {
        memcpy(c.colourFilter.vertices, vertices, sizeof(c.colourFilter.vertices));
        memcpy(c.colourFilter.indices, indices, sizeof(c.colourFilter.indices));
        c.colourFilter.k[0] = c.colourFilter.k[1] = c.colourFilter.k[2] = 0.0f;
        c.colourFilter.pending = true;
    }
    RwUInt32 color = vertices[0].emissiveColor;
    float alpha = ((color >> 24) & 0xff) / 255.0f;
    for (int channel = 0; channel < 3; channel++)
        c.colourFilter.k[channel] += ((color >> (16 - 8 * channel)) & 0xff) / 255.0f * alpha;
    if (RENDER_DEBUG) {
        if (debugFilter.sources < 2)
            debugFilter.source[debugFilter.sources] = color;
        debugFilter.sources++;
    }
    return true;
}

#if defined(GTASA_3DS_TEST_HARNESS) || GTASA_3DS_RENDER_DEBUG > 0
// Mode 9: one opaque 6x6 patch at x
void DrawDebugPatch(RenderContext &c, float x, RwUInt32 color)
{
    static const float corners[6][2] = {{0, 0}, {6, 0}, {0, 6}, {6, 0}, {6, 6}, {0, 6}};
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (int i = 0; i < 6; i++) {
        RwIm2DVertex vertex = c.colourFilter.vertices[0];
        vertex.x = x + corners[i][0];
        vertex.y = corners[i][1];
        vertex.emissiveColor = color;
        SendVertex(&vertex);
    }
    C3D_ImmDrawEnd();
}
#endif

#ifdef GTASA_3DS_TEST_HARNESS
// Shrink active 3D viewport about its center to isolate fill-rate cost without changing geometry
void ApplyViewSide()
{
    if (gpuCost.viewSide >= 1000)
        return;
    int width = (int)(topTargetWidth * gpuCost.viewSide / 1000);
    int height = (int)(topTargetHeight * gpuCost.viewSide / 1000);
    C3D_SetViewport((topTargetWidth - width) / 2, (topTargetHeight - height) / 2, width, height);
    // Record that C3D_SetViewport cleared the hardware scissor register
    RecordHardwareScissorReset(mainContext);
}

// Draw diagnostic full-screen blended quads to measure alpha-blending fill cost
void DrawFillScreens(RenderContext &c)
{
    static const float corners[6][2] = {{0, 0}, {400, 0}, {0, 240}, {400, 0}, {400, 240}, {0, 240}};
    if (gpuCost.fillScreens <= 0 || !frameActive)
        return;
    ExitDirect(c);
    RenderState saved = c.state;
    c.state.texture = NULL;
    c.state.colorWriteMask = GPU_WRITE_COLOR;
    c.state.vertexAlpha = true;
    c.state.fog = false;
    c.state.depthTest = false;
    c.state.depthWrite = false;
    c.state.stencil = false;
    c.state.alphaFunction = rwALPHATESTFUNCTIONALWAYS;
    c.state.sourceBlend = rwBLENDSRCALPHA;
    c.state.destBlend = rwBLENDINVSRCALPHA;
    c.stateDirty = STATE_DIRTY_ALL;
    DrawTexture texture = {NULL, rwFILTERNEAREST, rwTEXTUREADDRESSCLAMP, rwTEXTUREADDRESSCLAMP};
    UseProgram(c, PROGRAM_IM2D);
    ApplyRenderState(c, texture, false);
    for (int screen = 0; screen < gpuCost.fillScreens && ReserveCommands(c, 6); screen++) {
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int i = 0; i < 6; i++) {
            RwIm2DVertex vertex;
            memset(&vertex, 0, sizeof(vertex));
            vertex.x = corners[i][0];
            vertex.y = corners[i][1];
            vertex.z = 0.5f;
            vertex.emissiveColor = FILL_COLOUR;
            SendVertex(&vertex);
        }
        C3D_ImmDrawEnd();
        if (c.main)
            PortCountersDraw(GPU_TRIANGLES, 6, 6, true);
    }
    c.state = saved;
    c.stateDirty = STATE_DIRTY_ALL;
}
#else
inline void ApplyViewSide() {}
#endif

// Draw the pending filter: frame * (1 + k)
// - blend: dst * colour + dst, alpha kept
// - a quad at most doubles a channel
// - each step divides the remainder: exact product
// - error: half of 1/255 of dst per quad
void FlushColourFilter(RenderContext &c)
{
    if (!c.colourFilter.pending)
        return;
    c.colourFilter.pending = false;
    if (!frameActive)
        return;
    ExitDirect(c);
    float factor[3];
    for (int channel = 0; channel < 3; channel++)
        factor[channel] = 1.0f + c.colourFilter.k[channel];
    RenderState saved = c.state;
    c.state.texture = NULL;
    c.state.colorWriteMask = GPU_WRITE_COLOR;
    c.state.vertexAlpha = false;
    c.state.fog = false;
    c.state.depthTest = false;
    c.state.depthWrite = false;
    c.state.stencil = false;
    c.state.alphaFunction = rwALPHATESTFUNCTIONALWAYS;
    c.stateDirty = STATE_DIRTY_ALL;
    DrawTexture texture = {NULL, rwFILTERNEAREST, rwTEXTUREADDRESSCLAMP, rwTEXTUREADDRESSCLAMP};
    UseProgram(c, PROGRAM_IM2D);
    ApplyRenderState(c, texture, false);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE, GPU_ZERO, GPU_ONE);
    c.native.blendValid = false;
    for (int quad = 0; quad < MAX_FILTER_QUADS; quad++) {
        RwUInt32 color = 0xff000000;
        for (int channel = 0; channel < 3; channel++) {
            float step = factor[channel] > 2.0f ? 1.0f : factor[channel] - 1.0f;
            int level = (int)(step * 255.0f + 0.5f);
            if (level < 0)
                level = 0;
            color |= (RwUInt32)level << (16 - 8 * channel);
            factor[channel] /= 1.0f + level / 255.0f;
        }
        if (!(color & 0xffffff) || !ReserveCommands(c, 6))
            break;
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int i = 0; i < 6; i++) {
            RwIm2DVertex vertex = c.colourFilter.vertices[c.colourFilter.indices[i]];
            vertex.emissiveColor = color;
            if (RENDER_DEBUG == 9 && vertex.x > DEBUG_FILTER_EDGE)
                vertex.x = DEBUG_FILTER_EDGE;
            SendVertex(&vertex);
        }
        C3D_ImmDrawEnd();
        c.frameStats.filterQuads++;
        if (RENDER_DEBUG && debugFilter.quads < MAX_FILTER_QUADS)
            debugFilter.quad[debugFilter.quads++] = color;
    }
    if (RENDER_DEBUG)
        memcpy(debugFilter.k, c.colourFilter.k, sizeof(debugFilter.k));
#if defined(GTASA_3DS_TEST_HARNESS) || GTASA_3DS_RENDER_DEBUG > 0
    // Mode 9: quad colours as corner patches
    if (RENDER_DEBUG == 9) {
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        for (unsigned quad = 0; quad < debugFilter.quads && ReserveCommands(c, 6); quad++)
            DrawDebugPatch(c, 8.0f * quad, debugFilter.quad[quad]);
    }
#endif
    c.state = saved;
    c.stateDirty = STATE_DIRTY_ALL;
}

bool FxBlended(const RenderState &state, bool vertexAlpha)
{
    return vertexAlpha || state.sourceBlend != rwBLENDONE || state.destBlend != rwBLENDZERO;
}

PortFxClass FxClass()
{
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_RENDER_STAGES)
    return PortFxClassCurrent(PortRenderStageCurrent());
#else
    return PortFxClassCurrent(PORT_RENDER_OTHER);
#endif
}

unsigned FxTriangles(RwPrimitiveType type, RwUInt32 count)
{
    if (type == rwPRIMTYPETRILIST)
        return count / 3;
    if (type == rwPRIMTYPETRISTRIP || type == rwPRIMTYPETRIFAN)
        return count > 2 ? count - 2 : 0;
    return 0;
}

void Im2DClip(const RwIm2DVertex &vertex, float clip[4])
{
    clip[0] = 2.0f * (vertex.x - im2dProjectionLeft) / (im2dProjectionRight - im2dProjectionLeft) - 1.0f;
    clip[1] = 1.0f - 2.0f * vertex.y / DISPLAY_HEIGHT;
    clip[2] = vertex.z;
    clip[3] = 1.0f;
}

bool MeterIm2D(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, const RwImVertexIndex *indices,
               RwUInt32 count, float *measured = NULL)
{
    if (c.view.offscreenTarget)
        return true;
    if (!FxBlended(c.state, c.state.vertexAlpha))
        return true;
    PortFxClass cls = FxClass();
    unsigned triangles = (unsigned)PortIm2DTriangleCount(type, (RwInt32)count);
    if (!PortFxClassDraw(cls, triangles))
        return false;
    if (!PortFxMeterOn() || !triangles)
        return true;
    float screens = 0.0f;
    if (PortIm2DIsExpandedPrimitive(type)) {
        float pixelX = Im2DPixelX();
        RwInt32 primitives = PortIm2DPrimitiveCount(type, (RwInt32)count);
        for (RwInt32 p = 0; p < primitives; p++) {
            RwIm2DVertex quad[6];
            PortIm2DExpandPrimitive(type, vertices, indices, p, pixelX, 1.0f, quad);
            for (int tri = 0; tri < 2; tri++) {
                float clip[3][4];
                for (int corner = 0; corner < 3; corner++)
                    Im2DClip(quad[tri * 3 + corner], clip[corner]);
                screens += PortFxTriangleScreens(clip[0], clip[1], clip[2]);
            }
        }
    } else {
        for (unsigned triangle = 0; triangle < triangles; triangle++) {
            float clip[3][4];
            for (unsigned corner = 0; corner < 3; corner++) {
                RwUInt32 listed = triangle * 3 + corner;
                RwUInt32 source = (RwUInt32)ListedVertex(type, (RwInt32)listed);
                const RwIm2DVertex &vertex = vertices[indices ? indices[source] : source];
                Im2DClip(vertex, clip[corner]);
            }
            screens += PortFxTriangleScreens(clip[0], clip[1], clip[2]);
        }
    }
    PortFxClassFill(cls, screens);
    if (measured)
        *measured = screens;
    return true;
}

void Im3DClip(const RxObjSpace3DVertex &vertex, const RwMatrix *ltm, float clip[4])
{
    float relative[3];
    const float input[3] = {vertex.objVertex.x, vertex.objVertex.y, vertex.objVertex.z};
    const float origin[3] = {mainContext.view.origin.x, mainContext.view.origin.y, mainContext.view.origin.z};
    for (int i = 0; i < 3; i++) {
        relative[i] = input[i] - origin[i];
        // RenderWare RwMatrix rows store right, up, at, and pos in contiguous order
        if (ltm)
            relative[i] = (&ltm->right.x)[i] * input[0] + (&ltm->up.x)[i] * input[1] + (&ltm->at.x)[i] * input[2] +
                          (&ltm->pos.x)[i] - origin[i];
    }
    float view[3];
    for (int i = 0; i < 3; i++)
        view[i] = mainContext.view.rotation[i][0] * relative[0] + mainContext.view.rotation[i][1] * relative[1] +
                  mainContext.view.rotation[i][2] * relative[2];
    const C3D_Mtx &projection = mainContext.view.projection[0];
    for (int i = 0; i < 4; i++)
        clip[i] = projection.r[i].x * view[0] + projection.r[i].y * view[1] + projection.r[i].z * view[2] +
                  projection.r[i].w;
}

RwBool SubmitIndexed(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, RwInt32 numVertices,
                     const RwImVertexIndex *indices, RwInt32 numIndices)
{
    if (c.main)
        FarBreak(FAR_BREAK_IM);
    CountType(im2dTypes, type);
    if (!frameActive || !vertices || !indices || numVertices <= 0 || numIndices <= 0 || numVertices > MAX_VERTICES ||
        numIndices > MAX_INDICES)
        return FALSE;
    if (!PortIm2DSupportedPrimitive(type))
        return FALSE;
    for (RwInt32 i = 0; i < numIndices; i++)
        if (indices[i] >= numVertices)
            return FALSE;
    if (c.view.offscreen) {
        c.frameStats.offscreen++;
        return TRUE;
    }
    // Drop the entire Im2D draw when its FX budget class is disabled
    float filterScreens = 0.0f;
    if (!MeterIm2D(c, type, vertices, indices, (RwUInt32)numIndices, &filterScreens))
        return TRUE;
    bool expanded = PortIm2DIsExpandedPrimitive(type);
    RwInt32 submitted = expanded ? PortIm2DTriangleCount(type, numIndices) * 3 : numIndices;
    if (expanded && submitted <= 0)
        return TRUE;
    GPU_Primitive_t gpuType = expanded ? GPU_TRIANGLES : PrimitiveType(type);
    // Coalesced filter quads share one composite pass, so subsequent merged quads subtract duplicate fill
    bool filterPending = c.colourFilter.pending;
    if (DeferColourFilter(c, type, vertices, numVertices, indices, numIndices)) {
        if (filterPending)
            PortFxClassFill(FxClass(), -filterScreens);
        return TRUE;
    }
    FlushColourFilter(c);
    ExitDirect(c);
    if (!ReserveCommands(c, submitted))
        return FALSE;
    if (SkipCameraTexture(c, c.state.texture))
        return TRUE;
    UseProgram(c, PROGRAM_IM2D);
    DrawTexture texture;
    StateTexture(c, texture);
    ApplyRenderState(c, texture, false);
    DrawIm2D(c, type, vertices, indices, numIndices);
    if (c.main)
        PortCountersDraw(gpuType, (unsigned)submitted, (unsigned)submitted, true);
    NoteDraw(c, gpuType, (u32)submitted, c.state.texture);
    return TRUE;
}

RwBool SubmitPrimitive(RenderContext &c, RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices)
{
    if (c.main)
        FarBreak(FAR_BREAK_IM);
    CountType(im2dTypes, type);
    if (!frameActive || !vertices || numVertices <= 0 || numVertices > MAX_VERTICES)
        return FALSE;
    if (!PortIm2DSupportedPrimitive(type))
        return FALSE;
    if (c.view.offscreen) {
        c.frameStats.offscreen++;
        return TRUE;
    }
    // Drop the entire Im2D draw when its FX budget class is disabled
    if (!MeterIm2D(c, type, vertices, NULL, (RwUInt32)numVertices))
        return TRUE;
    bool expanded = PortIm2DIsExpandedPrimitive(type);
    RwInt32 submitted = expanded ? PortIm2DTriangleCount(type, numVertices) * 3 : numVertices;
    if (expanded && submitted <= 0)
        return TRUE;
    GPU_Primitive_t gpuType = expanded ? GPU_TRIANGLES : PrimitiveType(type);
    FlushColourFilter(c);
    ExitDirect(c);
    if (!ReserveCommands(c, submitted))
        return FALSE;
    if (SkipCameraTexture(c, c.state.texture))
        return TRUE;
    UseProgram(c, PROGRAM_IM2D);
    DrawTexture texture;
    StateTexture(c, texture);
    ApplyRenderState(c, texture, false);
    DrawIm2D(c, type, vertices, NULL, numVertices);
    if (c.main)
        PortCountersDraw(gpuType, (unsigned)submitted, (unsigned)submitted, true);
    NoteDraw(c, gpuType, (u32)submitted, c.state.texture);
    return TRUE;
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

// Camera view and projection, as D3D9 builds them
// - rotation only: object origins arrive camera-relative
// - PICA rows from D3D clip rows:
//   x = y, y = -x, z = z - w, w = w
// - depth is reversed: near 1, far 0
void SetupView(RenderContext &c, RwCamera *camera)
{
    bool recordingView = c.main && farVerify.recording;
    RwV3d prevOrigin = c.view.origin;
    float prevRotation[3][3];
    bool prevOffscreen = c.view.offscreen;
    C3D_RenderTarget *prevOffscreenTarget = c.view.offscreenTarget;
    if (recordingView)
        memcpy(prevRotation, c.view.rotation, sizeof(prevRotation));
    RwMatrix *ltm = RwFrameGetLTM(RwCameraGetFrame(camera));
    RwMatrix inverse;
    RwMatrixInvert(&inverse, ltm);
    const RwV3d *rows[3] = {&inverse.right, &inverse.up, &inverse.at};
    for (int k = 0; k < 3; k++) {
        c.view.rotation[0][k] = -rows[k]->x;
        c.view.rotation[1][k] = rows[k]->y;
        c.view.rotation[2][k] = rows[k]->z;
    }
    c.view.origin = *RwMatrixGetPos(ltm);
    c.viewSerial++;

    float nearPlane = camera->nearPlane;
    float farPlane = camera->farPlane;
    float range = farPlane - nearPlane;
    float d3dX[4] = {camera->recipViewWindow.x, 0.0f, camera->viewOffset.x * camera->recipViewWindow.x,
                     -(camera->viewOffset.x * camera->recipViewWindow.x)};
    float d3dY[4] = {0.0f, camera->recipViewWindow.y, camera->viewOffset.y * camera->recipViewWindow.y,
                     -(camera->viewOffset.y * camera->recipViewWindow.y)};
    float d3dZ[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float d3dW[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (camera->projectionType == rwPARALLEL) {
        d3dZ[2] = 1.0f / range;
        d3dW[3] = 1.0f;
    } else {
        d3dZ[2] = farPlane / range;
        d3dW[2] = 1.0f;
    }
    d3dZ[3] = -d3dZ[2] * nearPlane;
    C3D_Mtx &projection = c.view.projection[0];
    if (c.view.offscreenTarget) {
        // Offscreen render targets are unrotated, matching texture (u, v) coordinates without tilt
        projection.r[0].x = d3dX[0];
        projection.r[0].y = d3dX[1];
        projection.r[0].z = d3dX[2];
        projection.r[0].w = d3dX[3];
        projection.r[1].x = -d3dY[0];
        projection.r[1].y = -d3dY[1];
        projection.r[1].z = -d3dY[2];
        projection.r[1].w = -d3dY[3];
    } else {
        projection.r[0].x = d3dY[0];
        projection.r[0].y = d3dY[1];
        projection.r[0].z = d3dY[2];
        projection.r[0].w = d3dY[3];
        projection.r[1].x = -d3dX[0];
        projection.r[1].y = -d3dX[1];
        projection.r[1].z = -d3dX[2];
        projection.r[1].w = -d3dX[3];
    }
    projection.r[2].x = d3dZ[0] - d3dW[0];
    projection.r[2].y = d3dZ[1] - d3dW[1];
    projection.r[2].z = d3dZ[2] - d3dW[2];
    projection.r[2].w = d3dZ[3] - d3dW[3];
    projection.r[3].x = d3dW[0];
    projection.r[3].y = d3dW[1];
    projection.r[3].z = d3dW[2];
    projection.r[3].w = d3dW[3];
    // Apply camera zShift as a reversed-depth projection bias for overlapping LOD passes
    {
        float zOutInf = RwIm2DGetNearScreenZ();
        float zOutSup = RwIm2DGetFarScreenZ();
        float zInInf = camera->projectionType == rwPARALLEL ? nearPlane : (nearPlane != 0.0f ? 1.0f / nearPlane : 0.0f);
        float zInSup = camera->projectionType == rwPARALLEL ? farPlane : (farPlane != 0.0f ? 1.0f / farPlane : 0.0f);
        float zDelta = (zOutSup - zOutInf) * 0.0001f;
        zOutSup -= zDelta;
        zOutInf += zDelta;
        float zInWid = zInSup - zInInf;
        if (fabsf(zInWid) > 1e-12f) {
            float zScale = (zOutSup - zOutInf) / zInWid;
            float baselineZShift = 0.5f * ((zOutSup + zOutInf) - (zScale * (zInSup + zInInf)));
            float delta = camera->zShift - baselineZShift;
            if (fabsf(delta) > 1e-4f) {
                // Reversed depth (near 1, far 0): negative delta pushes farther
                float bias = delta / 16777216.0f;
                if (bias < -1e-3f)
                    bias = -1e-3f;
                else if (bias > 1e-3f)
                    bias = 1e-3f;
                projection.r[2].z -= bias * d3dW[2];
                projection.r[2].w -= bias * d3dW[3];
            }
        }
    }
    // Diagnostic clip override maps every vertex to (2, 2, 2, 1) to skip rasterization
    if (vpath.clip) {
        for (int row = 0; row < 4; row++) {
            projection.r[row].x = 0.0f;
            projection.r[row].y = 0.0f;
            projection.r[row].z = 0.0f;
            projection.r[row].w = row == 3 ? 1.0f : 2.0f;
        }
    }
    c.view.projection[1] = projection;
    c.view.viewWindowX = camera->viewWindow.x;
    c.view.viewWindowY = camera->viewWindow.y;
    c.view.nearPlane = nearPlane;

    // RW linear fog: fogPlane to farPlane
    float fogRange = farPlane - camera->fogPlane;
    c.view.fogScale = fogRange > 0.0f ? 1.0f / fogRange : 0.0f;
    c.view.fogOffset = -camera->fogPlane * c.view.fogScale;
    c.view.fogStart = camera->fogPlane;
    c.view.farPlane = farPlane;
    // Skip unbacked camera-texture views while allowing backed offscreen render targets to draw
    RwRaster *raster = RwCameraGetRaster(camera);
    c.view.offscreen = !c.view.offscreenTarget && raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
    c.view.valid = !c.view.offscreen;
    c.objectValid = false;
    c.objectNormalsValid = false;
    c.objectCameraNormalsValid = false;
    if (recordingView) {
        bool viewUnchanged = !c.view.offscreen && !prevOffscreen && c.view.offscreenTarget == prevOffscreenTarget &&
                             !memcmp(&c.view.origin, &prevOrigin, sizeof(prevOrigin)) &&
                             !memcmp(c.view.rotation, prevRotation, sizeof(prevRotation));
        if (!viewUnchanged)
            FarBreak(FAR_BREAK_PART);
    }
    if (c.activeProgram == PROGRAM_WORLD || c.activeProgram == PROGRAM_GRASS || c.activeProgram == PROGRAM_PED ||
        IsSkinProgram(c.activeProgram)) {
        if (c.main && farVerify.recording) {
            FarProjectionRecord projRec;
            projRec.projection = c.view.projection[0];
            projRec.fogScale = c.view.fogScale;
            projRec.fogOffset = c.view.fogOffset;
            FarAppend(FAR_RECORD_PROJECTION, projRec);
            if (farVerify.listActive && farVerify.recording) {
                c.projectionProgram = PROGRAM_WORLD;
                farVerify.projectionDirty = true;
            } else {
                SetMatrixUniform(c, projectionUniform, &c.view.projection[0], 4);
                c.projectionProgram = PROGRAM_WORLD;
                PortCountersUniforms(4);
            }
        } else {
            SetMatrixUniform(c, projectionUniform, &c.view.projection[0], 4);
            c.projectionProgram = PROGRAM_WORLD;
            if (c.main)
                PortCountersUniforms(4);
        }
    } else if (c.projectionProgram == PROGRAM_WORLD) {
        c.projectionProgram = PROGRAM_NONE;
    }
    c.uniformCache.im2dDepthValid = false;
    if (c.activeProgram == PROGRAM_IM2D)
        UpdateIm2DDepthParams(c);
}

inline bool IsIdentity3x3(const float m[3][3])
{
    return m[0][0] == 1.0f && m[0][1] == 0.0f && m[0][2] == 0.0f &&
           m[1][0] == 0.0f && m[1][1] == 1.0f && m[1][2] == 0.0f &&
           m[2][0] == 0.0f && m[2][1] == 0.0f && m[2][2] == 1.0f;
}

void UploadNormalMatrix(RenderContext &c)
{
    C3D_FVec rows[3];
    for (int i = 0; i < 3; i++) {
        rows[i].x = c.objectModel[0][i];
        rows[i].y = c.objectModel[1][i];
        rows[i].z = c.objectModel[2][i];
        rows[i].w = 0.0f;
    }
    SetFloatUniforms(c, worldUniforms.normalMatrix, rows, 3);
    c.objectNormalsValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(3);
}

void UploadCameraNormalMatrix(RenderContext &c)
{
    C3D_FVec rows[3];
    if (IsIdentity3x3(c.objectModel)) {
        for (int i = 0; i < 3; i++) {
            rows[i].x = c.view.rotation[i][0];
            rows[i].y = c.view.rotation[i][1];
            rows[i].z = c.view.rotation[i][2];
            rows[i].w = 0.0f;
        }
    } else {
        float cameraNormal[3][3];
        PortCameraNormalMatrix(c.view.rotation, c.objectModel, cameraNormal);
        for (int i = 0; i < 3; i++) {
            rows[i].x = cameraNormal[i][0];
            rows[i].y = cameraNormal[i][1];
            rows[i].z = cameraNormal[i][2];
            rows[i].w = 0.0f;
        }
    }
    SetFloatUniforms(c, worldUniforms.cameraNormalMatrix, rows, 3);
    c.objectCameraNormalsValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(3);
}

// Lazily upload world or camera-space normal matrices before a draw that reads them.
inline void EnsureObjectNormals(RenderContext &c, bool needNormals, bool needCameraNormals)
{
    if (!c.objectValid)
        return;
    if (needNormals && !c.objectNormalsValid)
        UploadNormalMatrix(c);
    if (needCameraNormals && !c.objectCameraNormalsValid)
        UploadCameraNormalMatrix(c);
}

// Compose modelview and normal matrices on the CPU using float32 camera-relative translation:
// - keeps PICA200 float24 inputs small and folds per-model scale and offset into modelview
// - skips recomputation and uniform upload when raw object inputs match the cached view
void SetObjectMatrix(RenderContext &c, const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3])
{
    if (c.objectValid && !memcmp(model, c.objectModel, sizeof(c.objectModel)) &&
        !memcmp(translation, c.objectTranslation, sizeof(c.objectTranslation)) &&
        !memcmp(posOffset, c.objectPosOffset, sizeof(c.objectPosOffset)) &&
        !memcmp(posScale, c.objectPosScale, sizeof(c.objectPosScale)))
        return;
    float scaledModel[3][3];
    float shiftedTranslation[3];
    PortWorldComposeModel(model, translation, posOffset, posScale, scaledModel, shiftedTranslation);
    C3D_FVec rows[6];
    for (int i = 0; i < 3; i++) {
        rows[i].x = c.view.rotation[i][0] * scaledModel[0][0] + c.view.rotation[i][1] * scaledModel[0][1] +
                    c.view.rotation[i][2] * scaledModel[0][2];
        rows[i].y = c.view.rotation[i][0] * scaledModel[1][0] + c.view.rotation[i][1] * scaledModel[1][1] +
                    c.view.rotation[i][2] * scaledModel[1][2];
        rows[i].z = c.view.rotation[i][0] * scaledModel[2][0] + c.view.rotation[i][1] * scaledModel[2][1] +
                    c.view.rotation[i][2] * scaledModel[2][2];
        rows[i].w = c.view.rotation[i][0] * shiftedTranslation[0] + c.view.rotation[i][1] * shiftedTranslation[1] +
                    c.view.rotation[i][2] * shiftedTranslation[2];
    }
    memcpy(c.objectModel, model, sizeof(c.objectModel));
    memcpy(c.objectTranslation, translation, sizeof(c.objectTranslation));
    memcpy(c.objectPosOffset, posOffset, sizeof(c.objectPosOffset));
    memcpy(c.objectPosScale, posScale, sizeof(c.objectPosScale));
    c.objectValid = true;
    c.objectNormalsValid = false;
    c.objectCameraNormalsValid = false;
    c.worldUniformsCached = true;
    if (c.main)
        InvalidateSkinCache();

    bool uploadNormals = c.lightsDirectional;
    bool uploadCameraNormals = c.lightsLocal || c.activeProgram == PROGRAM_PED;
    if (uploadNormals && worldUniforms.normalMatrix == worldUniforms.modelview + 3) {
        for (int i = 0; i < 3; i++) {
            rows[3 + i].x = model[0][i];
            rows[3 + i].y = model[1][i];
            rows[3 + i].z = model[2][i];
            rows[3 + i].w = 0.0f;
        }
        SetFloatUniforms(c, worldUniforms.modelview, rows, 6);
        c.objectNormalsValid = true;
        if (c.main)
            PortCountersUniforms(6);
    } else {
        SetFloatUniforms(c, worldUniforms.modelview, rows, 3);
        if (c.main)
            PortCountersUniforms(3);
        if (uploadNormals)
            UploadNormalMatrix(c);
    }
    if (uploadCameraNormals)
        UploadCameraNormalMatrix(c);
}

// Record far object matrices without emitting redundant main-buffer uniform writes during listed capture
void SubmitFarOrMainObject(const float model[3][3], const float translation[3], const float posOffset[3],
                           const float posScale[3])
{
    if (farVerify.listActive && farVerify.recording) {
        FarAppendObject(model, translation, posOffset, posScale);
        if (farVerify.recording) {
            memcpy(mainContext.objectModel, model, sizeof(mainContext.objectModel));
            memcpy(mainContext.objectTranslation, translation, sizeof(mainContext.objectTranslation));
            memcpy(mainContext.objectPosOffset, posOffset, sizeof(mainContext.objectPosOffset));
            memcpy(mainContext.objectPosScale, posScale, sizeof(mainContext.objectPosScale));
            mainContext.objectValid = true;
            mainContext.objectNormalsValid = false;
            mainContext.objectCameraNormalsValid = false;
            return;
        }
    } else {
        FarAppendObject(model, translation, posOffset, posScale);
    }
    SetObjectMatrix(mainContext, model, translation, posOffset, posScale);
}

inline void SetMaterialColor(RenderContext &c, RwRGBA color)
{
    u32 rgba;
    memcpy(&rgba, &color, sizeof(rgba));
    if (c.uniformCache.materialValid && c.uniformCache.materialRgba == rgba)
        return;
    C3D_FVec value;
    value.x = BYTE_TO_FLOAT[color.red];
    value.y = BYTE_TO_FLOAT[color.green];
    value.z = BYTE_TO_FLOAT[color.blue];
    value.w = BYTE_TO_FLOAT[color.alpha];
    SetFloatUniforms(c, worldUniforms.materialColor, &value, 1);
    c.uniformCache.material = value;
    c.uniformCache.materialRgba = rgba;
    c.uniformCache.materialValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

void SetUniform(RenderContext &c, int id, C3D_FVec &cached, bool &valid, float x, float y, float z, float w)
{
    C3D_FVec value;
    value.x = x;
    value.y = y;
    value.z = z;
    value.w = w;
    if (valid && !memcmp(&value, &cached, sizeof(value)))
        return;
    SetFloatUniforms(c, id, &value, 1);
    cached = value;
    valid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

// Pack and cache world shader boolean flags as a bitmask before updating registers
void SetBoolUniforms(RenderContext &c, bool lit, bool directionals, bool dayNight, bool fog, bool locals,
                     bool infinityDepth)
{
    u16 bits = (lit ? 1 : 0) | (directionals ? 2 : 0) | (dayNight ? 4 : 0) | (fog ? 8 : 0) | (locals ? 16 : 0) |
               (infinityDepth ? 32 : 0);
    if (c.uniformCache.boolsValid && c.uniformCache.bools == bits)
        return;
    SetBoolUniform(c, worldUniforms.lit, lit);
    SetBoolUniform(c, worldUniforms.directionals, directionals);
    SetBoolUniform(c, worldUniforms.locals, locals);
    SetBoolUniform(c, worldUniforms.dayNight, dayNight);
    SetBoolUniform(c, worldUniforms.fog, fog);
    if (worldUniforms.stereoInfinity >= 0x68)
        SetBoolUniform(c, worldUniforms.stereoInfinity, infinityDepth);
    c.uniformCache.bools = bits;
    c.uniformCache.boolsValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

bool SameLights(const PortWorldLights &a, const PortWorldLights &b, int count)
{
    if (a.directionals != b.directionals || a.locals != b.locals || memcmp(&a.ambient, &b.ambient, 3 * sizeof(RwReal)))
        return false;
    for (int i = 0; i < count; i++)
        if (memcmp(&a.direction[i], &b.direction[i], sizeof(RwV3d)) ||
            memcmp(&a.color[i], &b.color[i], 3 * sizeof(RwReal)))
            return false;
    for (int i = 0; i < a.locals; i++)
        if (memcmp(&a.local[i], &b.local[i], sizeof(PortLocalLight)))
            return false;
    return true;
}

// Reserve a whole world draw
bool ReserveWorldCommands(RenderContext &c)
{
    u32 size = *c.writer.size, offset = PortGpuWords(c.writer);
    u32 needed = GX_WORDS_PER_WORLD_DRAW + GX_RESERVED_WORDS;
    if (offset <= size && needed <= size - offset)
        return true;
    if (!c.droppedDraws)
        PortDiagFailure("gx command buffer", NULL, (int)(needed * 4));
    c.droppedDraws++;
    return false;
}

int Milli(float value)
{
    return (int)(value * 1000.0f + (value < 0.0f ? -0.5f : 0.5f));
}

// Debug builds: frame inputs and per-class state
// - colours and factors in thousandths
// - own file, replaced each frame
void ReportDebug(RenderContext &c)
{
    static const char *names[PORT_DRAW_CLASSES] = {"sector", "atomic", "building", "buildingDN", "im3d"};
    char path[160];
    char temporary[160];
    snprintf(path, sizeof(path), "%s/colour.log", PortGameUserDirectory());
    snprintf(temporary, sizeof(temporary), "%s/colour.tmp", PortGameUserDirectory());
    FILE *file = fopen(temporary, "wb");
    if (!file)
        return;
    char detail[400];
    PortPipeDescribeFrame(detail, sizeof(detail));
    fprintf(file, "colour frame: %s\n", detail);
    snprintf(detail, sizeof(detail), "clear=%u,%u,%u,%u mode=%ld fogScale=%d fogOffset=%d debug=%d",
             debugClearColor.red, debugClearColor.green, debugClearColor.blue, debugClearColor.alpha,
             (long)debugClearMode, Milli(c.view.fogScale * 1000.0f), Milli(c.view.fogOffset), RENDER_DEBUG);
    fprintf(file, "colour view: %s\n", detail);
    // Filter sources and quads as ARGB
    const DebugFilter &f = debugFilter;
    fprintf(file, "colour filter: sources=%u src=%08lx,%08lx k=%d,%d,%d quads=%u quad=%08lx,%08lx,%08lx\n",
            f.sources, (unsigned long)f.source[0], (unsigned long)f.source[1], Milli(f.k[0]), Milli(f.k[1]),
            Milli(f.k[2]), f.quads, (unsigned long)f.quad[0],
            (unsigned long)f.quad[1], (unsigned long)f.quad[2]);
    for (int i = 0; i < debugDrawCount; i++) {
        const DebugDraw &d = debugDraws[i];
        fprintf(file,
                "colour draw %d: %s vertex=%u,%u,%u,%u material=%u,%u,%u,%u lit=%d ambient=%d surfaceA=%d "
                "indices=%lu fog=%d valpha=%d tex=%d talpha=%d blend=%d/%d z=%d/%d\n",
                i, names[d.drawClass], d.vertex.red, d.vertex.green, d.vertex.blue, d.vertex.alpha, d.material.red,
                d.material.green, d.material.blue, d.material.alpha, d.lit, Milli(d.ambient),
                Milli(d.surfaceAmbient), (unsigned long)d.indices, d.fog, d.vertexAlpha, d.textured,
                d.textureAlpha, (int)d.sourceBlend, (int)d.destBlend, d.depthTest, d.depthWrite);
    }
    static const RwV3d ZERO_DIR = {0.0f, 0.0f, 0.0f};
    static const RwRGBAReal ZERO_COL = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i < PORT_DRAW_CLASSES; i++) {
        const DebugClass &record = debugClasses[i];
        if (!record.draws)
            continue;
        const RwV3d &dir0 = record.lights.directionals > 0 ? record.lights.direction[0] : ZERO_DIR;
        const RwRGBAReal &col0 = record.lights.directionals > 0 ? record.lights.color[0] : ZERO_COL;
        snprintf(detail, sizeof(detail),
                 "%s draws=%u lit=%d dirs=%d ambient=%d,%d,%d dir0=%d,%d,%d col0=%d,%d,%d surface=%d,%d "
                 "material=%u,%u,%u,%u balance=%d fog=%d valpha=%d talpha=%d tex=%d blend=%d/%d atest=%d/%lu "
                 "z=%d/%d cull=%d",
                 names[i], record.draws, record.lit, record.lights.directionals, Milli(record.lights.ambient.red),
                 Milli(record.lights.ambient.green), Milli(record.lights.ambient.blue),
                 Milli(dir0.x), Milli(dir0.y), Milli(dir0.z), Milli(col0.red), Milli(col0.green), Milli(col0.blue),
                 record.color.red, record.color.green, record.color.blue, record.color.alpha, Milli(record.balance),
                 record.fog, record.vertexAlpha, record.textureAlpha, record.textured, (int)record.sourceBlend,
                 (int)record.destBlend, (int)record.alphaFunction, (unsigned long)record.alphaReference,
                 record.depthTest, record.depthWrite, (int)record.cullMode);
        fprintf(file, "colour class: %s\n", detail);
    }
    fclose(file);
    // Whole files only: a capture may stop mid-write
    remove(path);
    rename(temporary, path);
    memset(debugClasses, 0, sizeof(debugClasses));
}

// Log scene counters for frames with world draws
void ReportScene(RenderContext &c)
{
    c.sceneTotals.draws += c.frameStats.draws;
    c.sceneTotals.vertices += c.frameStats.vertices;
    c.sceneTotals.indices += c.frameStats.indices;
    c.sceneTotals.whiteDraws += c.frameStats.whiteDraws;
    c.sceneTotals.rejected += c.frameStats.rejected;
    rejectedTotal += c.frameStats.rejected;
    c.sceneTotals.offscreen += c.frameStats.offscreen;
    c.sceneTotals.cameraTextureDraws += c.frameStats.cameraTextureDraws;
    c.sceneTotals.filterQuads += c.frameStats.filterQuads;
    c.sceneTotals.cameraCopies += c.frameStats.cameraCopies;
    c.sceneTotals.cameraCopyUs += c.frameStats.cameraCopyUs;
    c.sceneTotals.locals += c.frameStats.locals;
    c.sceneTotals.localsDropped += c.frameStats.localsDropped;
    c.sceneTotals.directionalsDropped += c.frameStats.directionalsDropped;
    if (!c.frameStats.draws && !c.frameStats.rejected)
        return;
    // Every frame: the capture shows the last
    // - mode 9 keeps game speed: patches carry k
    if (RENDER_DEBUG && (RENDER_DEBUG != 9 || !(presentedFrames % DEBUG_REPORT_FRAMES)))
        ReportDebug(c);
    if (!sceneFrames)
        sceneStartTick = svcGetSystemTick();
    u64 ticks = svcGetSystemTick() - sceneStartTick;
    if (++sceneFrames < 2 || ticks < SCENE_REPORT_TICKS)
        return;
    unsigned long frameUs = (unsigned long)(ticks / (SYSCLOCK_ARM11 / 1000000) / (sceneFrames - 1));
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    char detail[352];
    snprintf(detail, sizeof(detail),
             "scene draws=%u vertices=%u indices=%u white=%u rejected=%u offscreen=%u gx=%lu geometry=%lu/%lu "
             "transient=%lu frameUs=%lu degraded=%u texLinear=%u fog=%d/%d/%08lx camtex=%u filter=%u "
             "four=%u/%u five=%u/%u locals=%u dropped=%u/%u camcopy=%u/%u",
             c.sceneTotals.draws / sceneFrames, c.sceneTotals.vertices / sceneFrames, c.sceneTotals.indices / sceneFrames,
             c.sceneTotals.whiteDraws / sceneFrames, c.sceneTotals.rejected, c.sceneTotals.offscreen / sceneFrames,
             (unsigned long)(C3D_GetCmdBufUsage() * GX_COMMAND_BUFFER_BYTES), (unsigned long)geometryBytes,
             (unsigned long)geometryPeak, (unsigned long)transientPeak, frameUs, usage.degradedTextures,
             textureLinearFails, (int)c.view.fogStart, (int)c.view.farPlane, (unsigned long)c.state.fogColor,
             c.sceneTotals.cameraTextureDraws / sceneFrames, c.sceneTotals.filterQuads / sceneFrames,
             c.components.fourDraws, c.components.fourVertices, c.components.fiveDraws, c.components.fiveVertices,
             c.sceneTotals.locals / sceneFrames, c.sceneTotals.localsDropped, c.sceneTotals.directionalsDropped,
             c.sceneTotals.cameraCopies / sceneFrames, c.sceneTotals.cameraCopyUs / sceneFrames);
    PortDiagReport("renderer", detail);
    // Log received RenderWare primitive type counts prior to list expansion
    snprintf(detail, sizeof(detail), "primitives im2d=%lu/%lu/%lu/%lu/%lu/%lu im3d=%lu/%lu/%lu/%lu/%lu/%lu",
             im2dTypes[rwPRIMTYPETRILIST], im2dTypes[rwPRIMTYPETRISTRIP], im2dTypes[rwPRIMTYPETRIFAN],
             im2dTypes[rwPRIMTYPELINELIST], im2dTypes[rwPRIMTYPEPOLYLINE],
             im2dTypes[rwPRIMTYPEPOINTLIST] + im2dTypes[0], im3dTypes[rwPRIMTYPETRILIST],
             im3dTypes[rwPRIMTYPETRISTRIP], im3dTypes[rwPRIMTYPETRIFAN], im3dTypes[rwPRIMTYPELINELIST],
             im3dTypes[rwPRIMTYPEPOLYLINE], im3dTypes[rwPRIMTYPEPOINTLIST] + im3dTypes[0]);
    PortDiagReport("renderer", detail);
    FormatVramTexReport(detail, sizeof(detail));
    PortDiagReport("renderer", detail);
    memset(&c.sceneTotals, 0, sizeof(c.sceneTotals));
    sceneFrames = 0;
}

}  // namespace

void PortRenderSetCameraCopy(bool enabled)
{
    cameraCopyEnabled = enabled;
}

void PortRenderSetVramTexEnabled(bool enabled)
{
    PortRenderCollectFarList();
    vramTexEnabled = enabled;
    if (!enabled) {
        ClearVramPendingQueue();
        if (graphicsOpen)
            DemoteAllVramGameTextures(false);
    }
}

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

void PortRenderSetDirectDraws(bool enabled)
{
    mainContext.direct.enabled = enabled;
}

// Must be called before InitializeGraphics because shader selection occurs once at startup
void PortRenderSetWorldApart(bool apart)
{
    worldApartRequested = apart;
}

bool PortDrawPassOn(int pass)
{
    return !(gpuCost.passesOff & (1u << pass));
}

void PortDrawPassSet(int pass, bool on)
{
    if (pass < 0 || pass >= PORT_PASSES)
        return;
    if (on)
        gpuCost.passesOff &= ~(1u << pass);
    else
        gpuCost.passesOff |= 1u << pass;
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderSetViewSide(unsigned thousandths)
{
    gpuCost.viewSide = thousandths < 1000 ? thousandths : 1000;
}

void PortRenderSetFillScreens(int screens)
{
    gpuCost.fillScreens = screens > 0 ? screens : 0;
}
#endif

// Stage vertex-path override for the next frame; returns false on invalid inputs
bool PortRenderSetVertexPath(int part, int value)
{
    VertexPathSwitches &want = vpathWanted;
    bool flag = value == 0 || value == 1;
    switch (part) {
    case PORT_VPATH_ATTRIBUTES:
        if (value < 1 || value > 5)
            return false;
        want.attributes = value;
        return true;
    case PORT_VPATH_FIELDS:
        if (value < 0 || value > 31 || want.pack)
            return false;
        want.fields = value;
        return true;
    case PORT_VPATH_PACK:
        want.pack = flag ? value != 0 : want.pack;
        if (want.pack)
            want.fields = 0;
        return flag;
    case PORT_VPATH_VRAM:
        want.vram = flag ? value != 0 : want.vram;
        return flag;
    case PORT_VPATH_INDEX:
        if (value != 8 && value != 16)
            return false;
        want.indexBits = value;
        return true;
    case PORT_VPATH_LIST:
        want.lists = flag ? value != 0 : want.lists;
        return flag;
    case PORT_VPATH_CULL:
        if (value < 0 || value > 2)
            return false;
        want.cull = value;
        return true;
    case PORT_VPATH_CLIP:
        want.clip = flag ? value != 0 : want.clip;
        return flag;
    case PORT_VPATH_TRIS:
        if (value != 50 && value != 100 && value != 200)
            return false;
        want.percent = value;
        return true;
    case PORT_VPATH_FOUR:
        want.four = flag ? value != 0 : want.four;
        return flag;
    default:
        return false;
    }
}

// Tombstone copy-cache entries before freed source addresses can be reused by new allocations
void PortRenderGeometryGone(const void *storage, size_t bytes)
{
    if (!copies.arena)
        return;
    uintptr_t start = (uintptr_t)storage;
    for (unsigned i = 0; i < COPY_SLOTS; i++) {
        if ((uintptr_t)copies.indices[i].source - start < bytes) {
            copies.indices[i].source = COPY_GONE;
            copies.gone++;
        }
        if ((uintptr_t)copies.vertices[i].source - start < bytes) {
            copies.vertices[i].source = (const PortWorldVertex *)COPY_GONE;
            copies.gone++;
        }
    }
}

#ifdef GTASA_3DS_TEST_HARNESS
bool PortRenderSetWorldVariant(int variant)
{
    if (variant < WORLD_START || variant > WORLD_SHORT || !worldVariantReady[variant])
        return false;
    gpuCost.worldWanted = variant;
    return true;
}
#endif

void PortRenderSetIm2DBuffer(bool enabled)
{
    im2dEnabled = enabled;
    im2dBuffer = enabled;
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderCompareIm2D(bool im2d)
{
    compareIm2D = im2d;
}
#endif

void PortRenderCountIm3DType(RwPrimitiveType type)
{
    CountType(im3dTypes, type);
}

namespace {

void Im3DClipCameraRelative(const float rel[3], float clip[4])
{
    float view[3];
    for (int i = 0; i < 3; i++)
        view[i] = mainContext.view.rotation[i][0] * rel[0] + mainContext.view.rotation[i][1] * rel[1] +
                  mainContext.view.rotation[i][2] * rel[2];
    const C3D_Mtx &projection = mainContext.view.projection[0];
    for (int i = 0; i < 4; i++)
        clip[i] = projection.r[i].x * view[0] + projection.r[i].y * view[1] + projection.r[i].z * view[2] +
                  projection.r[i].w;
}

void Im3DMeterEndpoint(const void *vertices, RwInt32 stride, RwUInt32 index, const RwMatrix *ltm, PortIm3DEndpoint *out)
{
    const RxObjSpace3DVertex &vertex = *(const RxObjSpace3DVertex *)((const RwUInt8 *)vertices + index * stride);
    const RwV3d &origin = mainContext.view.origin;
    float x = vertex.objVertex.x;
    float y = vertex.objVertex.y;
    float z = vertex.objVertex.z;
    if (ltm) {
        out->pos[0] = ltm->right.x * x + ltm->up.x * y + ltm->at.x * z + ltm->pos.x - origin.x;
        out->pos[1] = ltm->right.y * x + ltm->up.y * y + ltm->at.y * z + ltm->pos.y - origin.y;
        out->pos[2] = ltm->right.z * x + ltm->up.z * y + ltm->at.z * z + ltm->pos.z - origin.z;
    } else {
        out->pos[0] = x - origin.x;
        out->pos[1] = y - origin.y;
        out->pos[2] = z - origin.z;
    }
    out->u = 0.0f;
    out->v = 0.0f;
    memset(&out->color, 0, sizeof(out->color));
}

}  // namespace

bool PortRenderIm3DMeter(RwPrimitiveType type, const void *vertices, RwInt32 stride, const RwImVertexIndex *indices,
                         RwUInt32 count, const RwMatrix *ltm, bool vertexAlpha)
{
    if (!FxBlended(mainContext.state, vertexAlpha))
        return true;
    PortFxClass cls = FxClass();
    bool expanded = PortIm3DIsExpandedPrimitive(type);
    unsigned triangles = expanded ? (unsigned)PortIm3DExpandedTriangleCount(type, count) : FxTriangles(type, count);
    if (!PortFxClassDraw(cls, triangles))
        return false;
    if (!PortFxMeterOn() || !triangles)
        return true;
    float screens = 0.0f;
    if (expanded) {
        PortIm3DViewBasis view;
        PortRenderGetViewBasis(&view);
        RwUInt32 prims = PortIm3DCappedPrimitiveCount(type, count);
        for (RwUInt32 p = 0; p < prims; p++) {
            RwUInt32 s0 = 0, s1 = 0;
            if (!PortIm3DPrimitiveIndices(type, indices, p, &s0, &s1))
                continue;
            PortIm3DEndpoint quad[4];
            bool ok = false;
            if (type == rwPRIMTYPEPOINTLIST) {
                PortIm3DEndpoint pt;
                Im3DMeterEndpoint(vertices, stride, s0, ltm, &pt);
                ok = PortIm3DExpandPoint(pt, view, quad);
            } else {
                PortIm3DEndpoint a, b;
                Im3DMeterEndpoint(vertices, stride, s0, ltm, &a);
                Im3DMeterEndpoint(vertices, stride, s1, ltm, &b);
                ok = PortIm3DExpandSegment(a, b, view, quad);
            }
            if (!ok)
                continue;
            float clip[4][4];
            for (int c = 0; c < 4; c++)
                Im3DClipCameraRelative(quad[c].pos, clip[c]);
            screens += PortFxTriangleScreens(clip[0], clip[1], clip[2]);
            screens += PortFxTriangleScreens(clip[0], clip[2], clip[3]);
        }
    } else {
        for (unsigned triangle = 0; triangle < triangles; triangle++) {
            float clip[3][4];
            for (unsigned corner = 0; corner < 3; corner++) {
                RwUInt32 listed = triangle * 3 + corner;
                RwUInt32 source = (RwUInt32)ListedVertex(type, (RwInt32)listed);
                RwUInt32 index = indices ? indices[source] : source;
                const RxObjSpace3DVertex &vertex =
                    *(const RxObjSpace3DVertex *)((const RwUInt8 *)vertices + index * stride);
                Im3DClip(vertex, ltm, clip[corner]);
            }
            screens += PortFxTriangleScreens(clip[0], clip[1], clip[2]);
        }
    }
    PortFxClassFill(cls, screens);
    return true;
}

void PortRenderSetTransientBytes(size_t bytes)
{
    // Startup only: the ring is allocated once
    if (!transientBuffer)
        transientBytes = bytes;
}

bool PortRenderGrassProgramReady()
{
    return grassProgramReady;
}

RwUInt32 PortRenderFrameSerial()
{
    return frameSerial;
}

#ifdef GTASA_3DS_TEST_HARNESS
// Schedule A/B path override for the next frame; non-negative labels log colour-buffer hashes
void PortRenderCompareFrame(int label, bool directPath)
{
    compare.set = true;
    compare.label = label;
    compare.direct = directPath;
}
#endif

void PortRenderSetCommandParts(bool enabled)
{
    parts.enabled = enabled;
}

void PortRenderSetCommandChecksum(bool enabled)
{
    commandChecksum.enabled = enabled;
    commandChecksum.frame = 0;
    commandChecksum.lists = 0;
    commandChecksum.words = 0;
    commandChecksum.sum = 2166136261u;
    memset(commandChecksum.parts, 0, sizeof(commandChecksum.parts));
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderCompareParts(bool enabled)
{
    compareParts = enabled;
}
#endif

void PortRenderSetPartTail(bool enabled)
{
    parts.tail = enabled;
}

namespace {

// Keep extra GX queue entries free when front-buffer copy and bloom remain
int PartsQueueReserve()
{
    int reserve = PARTS_QUEUE_RESERVE + (farVerify.listPending ? 1 : 0);
    bool stereoActive = PortRenderStereoActive() || stereoOutputActive || mainContext.view.eyes > 1;
    if (stereoActive || !PortVfxGetBloom() || bloomUsedThisFrame)
        return reserve;
    return reserve + 6;
}

// Flush accumulated commands and transient data as an early GPU command list part:
// - the first part starts citro3d's GX command queue running immediately
void SendPart(RenderContext &c, gxCmdQueue_s *queue)
{
    // Join any active async far-list job first so GPU order is preserved
    if (c.main)
        CollectFarList();
    if (c.main)
        FarBreak(FAR_BREAK_PART);
    unsigned long long start = PortCountersNow();
    // Direct draws: the split flushes the framebuffer
    // - direct writes follow gpuCmdBuf: path stays
    if (c.direct.active && c.direct.drawn) {
        __C3D_Context.flags |= BIT(1);
        c.direct.drawn = false;
    }
    PortSkinJobsJoinDrawn();
    FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
    parts.flushed = transientUsed;
    // Blanket mode: the whole heap, per part
    PortGpuFrameFlush();
    // Commit direct command writer around C3D_FrameSplit so buffer offsets stay synchronized
    bool reopen = c.writer.open;
    if (reopen)
        PortGpuCommit(c.writer);
    EnsureGxQueueRoom(2);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if (reopen)
        PortGpuOpen(c.writer);
    if (!parts.count) {
        firstGpuSubmitTick = svcGetSystemTick();
        parts.firstTick = start;
    }
    gxCmdQueueRun(queue);
    parts.count++;
    parts.nextDraws = c.frameStats.draws + PARTS_STEP_DRAWS;
}

}  // namespace

// Split command list between whole entities once the per-part draw threshold is reached:
// - skipped while recording far lists or holding a pending colour-filter quad
void PortRenderPartPoint()
{
    if (farVerify.recording)
        return;
    if (!parts.frame || !frameActive || mainContext.view.offscreenTarget ||
        mainContext.frameStats.draws < parts.nextDraws || parts.count >= PARTS_MAX || mainContext.colourFilter.pending)
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + PartsQueueReserve() > queue->maxEntries)
        return;
    // Skin jobs still on core 2: a later entity
    // - half a step late: main thread finishes them
    if (!PortSkinJobsDrawnDone() && mainContext.frameStats.draws < parts.nextDraws + PARTS_STEP_DRAWS / 2)
        return;
    SendPart(mainContext, queue);
}

// Split command list between render passes when buffered commands exceed PARTS_TAIL_MIN_WORDS:
// - waits for skin jobs only at PORT_PART_BEFORE_2D and flushes pending colour filters first
void PortRenderPartTail(int point)
{
    if (point == PORT_PART_BEFORE_2D)
        PortRenderEnd3D();
    if (!parts.frame || !parts.tailFrame || !frameActive || parts.count >= PARTS_MAX)
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + PartsQueueReserve() > queue->maxEntries)
        return;
    if (point != PORT_PART_BEFORE_2D && (mainContext.colourFilter.pending || !PortSkinJobsDrawnDone()))
        return;
    FlushColourFilter(mainContext);
    if (PortGpuWords(mainContext.writer) < PARTS_TAIL_MIN_WORDS)
        return;
    SendPart(mainContext, queue);
    parts.tailSent |= 1u << point;
}

bool PortRenderWorldReady()
{
    if (frameActive && mainContext.view.offscreen)
        mainContext.frameStats.offscreen++;
    return frameActive && mainContext.view.valid;
}

void PortRenderSetObjectPacked(const RwMatrix *ltm, const float posOffset[3], const float posScale[3])
{
    float model[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    float translation[3] = {-mainContext.view.origin.x, -mainContext.view.origin.y, -mainContext.view.origin.z};
    if (ltm) {
        const RwV3d *rows[3] = {&ltm->right, &ltm->up, &ltm->at};
        for (int j = 0; j < 3; j++) {
            model[j][0] = rows[j]->x;
            model[j][1] = rows[j]->y;
            model[j][2] = rows[j]->z;
        }
        translation[0] += ltm->pos.x;
        translation[1] += ltm->pos.y;
        translation[2] += ltm->pos.z;
    }
    SubmitFarOrMainObject(model, translation, posOffset, posScale);
}

void PortRenderSetObject(const RwMatrix *ltm)
{
    static const float offset[3] = {0.0f, 0.0f, 0.0f};
    static const float scale[3] = {1.0f, 1.0f, 1.0f};
    PortRenderSetObjectPacked(ltm, offset, scale);
}

// Upload 6 uniform rows per wheel (3 modelview, 3 normal) for batched wheel rendering
void PortRenderSetWheelSet(const RwMatrix *const *ltms, int count)
{
    if (count < 1 || count > PORT_MAX_WHEEL_SET || !PortRenderWheelSetsReady())
        return;
    FarBreak(FAR_BREAK_PLAIN);
    C3D_FVec rows[PORT_MAX_WHEEL_SET * 6];
    for (int k = 0; k < count; k++) {
        const RwMatrix *ltm = ltms[k];
        const RwV3d *axes[3] = {&ltm->right, &ltm->up, &ltm->at};
        float model[3][3];
        for (int j = 0; j < 3; j++) {
            model[j][0] = axes[j]->x;
            model[j][1] = axes[j]->y;
            model[j][2] = axes[j]->z;
        }
        float translation[3] = {-mainContext.view.origin.x + ltm->pos.x, -mainContext.view.origin.y + ltm->pos.y,
                                -mainContext.view.origin.z + ltm->pos.z};
        C3D_FVec *slot = rows + k * 6;
        for (int i = 0; i < 3; i++) {
            float m[4];
            for (int j = 0; j < 3; j++)
                m[j] = mainContext.view.rotation[i][0] * model[j][0] + mainContext.view.rotation[i][1] * model[j][1] +
                       mainContext.view.rotation[i][2] * model[j][2];
            m[3] = mainContext.view.rotation[i][0] * translation[0] + mainContext.view.rotation[i][1] * translation[1] +
                   mainContext.view.rotation[i][2] * translation[2];
            slot[i].x = m[0];
            slot[i].y = m[1];
            slot[i].z = m[2];
            slot[i].w = m[3];
            slot[3 + i].x = model[0][i];
            slot[3 + i].y = model[1][i];
            slot[3 + i].z = model[2][i];
            slot[3 + i].w = 0.0f;
        }
    }
    SetFloatUniforms(mainContext, worldUniforms.modelview, rows, 6);
    if (count > 1)
        SetFloatUniforms(mainContext, wheelRowsUniform, rows + 6, (count - 1) * 6);
    mainContext.objectValid = false;
    mainContext.objectNormalsValid = true;
    mainContext.objectCameraNormalsValid = false;
    mainContext.worldUniformsCached = true;
    InvalidateSkinCache();
    if (mainContext.main)
        PortCountersUniforms(count * 6);
}

bool PortRenderWheelSetsReady()
{
    // Batched wheel sets cannot run when local lights require per-wheel normal transforms
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (world && rwLinkListGetFirstLLLink(&world->lightList) != rwLinkListGetTerminator(&world->lightList))
        return false;
    // The apart world shader reads per-draw matrices and has no wheelRows uniform
#ifdef GTASA_3DS_TEST_HARNESS
    return wheelRowsUniform >= 0 && gpuCost.world != WORLD_APART;
#else
    return wheelRowsUniform >= 0;
#endif
}

bool PortRenderTextureAlpha(RwTexture *texture)
{
    RasterData *data = texture ? GetRasterData(RwTextureGetRaster(texture)) : NULL;
    return data && data->alpha;
}

// Expose level 0 tiled RGB565/RGBA4 storage for direct in-place CPU writes
bool PortRasterTexelsGet(RwRaster *raster, PortRasterTexels *out)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || (raster->parent && raster->parent != raster) || raster->cpPixels || !data->allocated)
        return false;
    if (data->texture.fmt != GPU_RGBA4 && data->texture.fmt != GPU_RGB565)
        return false;
    if ((RwUInt32)raster->width != data->texture.width || (RwUInt32)raster->height != data->texture.height)
        return false;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return false;
    if (data->vram || data->cameraCopy)
        return false;
    // Pin CPU-updated dynamic textures in linear RAM so they never thrash VRAM.
    if (data->vramUseHits > 0)
        data->vramNoPromote = true;
    u32 size;
    out->texels = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, 0, &size);
    out->width = data->texture.width;
    out->height = data->texture.height;
    out->rgb565 = data->texture.fmt == GPU_RGB565;
    out->alpha = data->alpha;
    return out->texels != NULL;
}

// Flush CPU data cache and invalidate texture cache after in-place texel writes
void PortRasterTexelsWritten(RwRaster *raster)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || !data->allocated || data->vram)
        return;
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(mainContext, data);
}

void PortRenderSetCameraRelative()
{
    static const float model[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    static const float translation[3] = {0.0f, 0.0f, 0.0f};
    static const float offset[3] = {0.0f, 0.0f, 0.0f};
    static const float scale[3] = {1.0f, 1.0f, 1.0f};
    SubmitFarOrMainObject(model, translation, offset, scale);
}

const RwV3d *PortRenderViewOrigin()
{
    return &mainContext.view.origin;
}

void PortRenderGetViewBasis(PortIm3DViewBasis *out)
{
    if (!out)
        return;
    memcpy(out->rotation, mainContext.view.rotation, sizeof(out->rotation));
    out->viewWindowX = mainContext.view.viewWindowX;
    out->viewWindowY = mainContext.view.viewWindowY;
    out->nearPlane = mainContext.view.nearPlane;
}

// Flush pending filter quads and update GPU colour-channel write mask for moon phases
void PortRenderSetColorWriteMask(RwUInt32 mask)
{
    FlushColourFilter(mainContext);
    mainContext.state.colorWriteMask = (RwUInt8)(mask & GPU_WRITE_COLOR);
    mainContext.stateDirty |= STATE_DIRTY_DEPTH;
}

inline void CopyActiveLights(PortWorldLights &dst, const PortWorldLights &src)
{
    dst.ambient = src.ambient;
    int dirCount = src.directionals < PORT_MAX_DIRECTIONALS ? src.directionals : PORT_MAX_DIRECTIONALS;
    if (dirCount < 0)
        dirCount = 0;
    int locCount = src.locals < PORT_MAX_LOCALS ? src.locals : PORT_MAX_LOCALS;
    if (locCount < 0)
        locCount = 0;
    dst.directionals = dirCount;
    dst.locals = locCount;
    dst.directionalsDropped = src.directionalsDropped;
    dst.localsDropped = src.localsDropped;
    if (dirCount > 0) {
        memcpy(dst.direction, src.direction, (size_t)dirCount * sizeof(RwV3d));
        memcpy(dst.color, src.color, (size_t)dirCount * sizeof(RwRGBAReal));
    }
    if (locCount > 0)
        memcpy(dst.local, src.local, (size_t)locCount * sizeof(PortLocalLight));
}

void SetWorldLights(RenderContext &c, const PortWorldLights *lights)
{
    bool hadLocals = c.localCount > 0;
    c.lightsLit = lights != NULL;
    c.lightsDirectional = lights && lights->directionals > 0;
    c.lightsLocal = lights && lights->locals > 0;
    c.localCount = lights ? lights->locals : 0;
    if (!lights) {
        c.currentLightsValid = false;
        if (hadLocals) {
            SetIntUniform(c, worldUniforms.localLoop, 0, 0, 1, 0);
            c.uniformCache.lightsValid = false;
            if (c.main)
                InvalidateSkinCache();
        }
        return;
    }
    int count = lights->directionals < PORT_MAX_DIRECTIONALS ? lights->directionals : PORT_MAX_DIRECTIONALS;
    if (c.uniformCache.lightsValid && SameLights(*lights, c.uniformCache.lights, count)) {
        if (!c.currentLightsValid) {
            CopyActiveLights(c.currentLights, *lights);
            c.currentLightsValid = true;
            c.currentLightsSerial++;
        }
        return;
    }
    CopyActiveLights(c.currentLights, *lights);
    c.currentLightsValid = true;
    c.currentLightsSerial++;
    CopyActiveLights(c.uniformCache.lights, *lights);
    c.uniformCache.lightsValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        InvalidateSkinCache();
    SetFloatUniform(c, worldUniforms.ambient, lights->ambient.red, lights->ambient.green, lights->ambient.blue, 0.0f);
    C3D_FVec directions[PORT_MAX_DIRECTIONALS];
    C3D_FVec colors[PORT_MAX_DIRECTIONALS];
    for (int i = 0; i < count; i++) {
        directions[i] = FVec4_New(lights->direction[i].x, lights->direction[i].y, lights->direction[i].z, 0.0f);
        colors[i] = FVec4_New(lights->color[i].red, lights->color[i].green, lights->color[i].blue, 0.0f);
    }
    if (count > 0) {
        SetFloatUniforms(c, worldUniforms.lightDirection, directions, count);
        SetFloatUniforms(c, worldUniforms.lightColor, colors, count);
        SetIntUniform(c, worldUniforms.lightLoop, count - 1, 0, 1, 0);
    }
    if (lights->locals > 0) {
        C3D_FVec positions[PORT_MAX_LOCALS];
        C3D_FVec localDirections[PORT_MAX_LOCALS];
        C3D_FVec localColors[PORT_MAX_LOCALS];
        for (int i = 0; i < lights->locals; i++) {
            positions[i] = FVec4_New(lights->local[i].position[0], lights->local[i].position[1],
                                     lights->local[i].position[2], lights->local[i].position[3]);
            localDirections[i] = FVec4_New(lights->local[i].direction[0], lights->local[i].direction[1],
                                           lights->local[i].direction[2], lights->local[i].direction[3]);
            localColors[i] = FVec4_New(lights->local[i].color[0], lights->local[i].color[1],
                                       lights->local[i].color[2], lights->local[i].color[3]);
        }
        SetFloatUniforms(c, worldUniforms.localPosition, positions, lights->locals);
        SetFloatUniforms(c, worldUniforms.localDirection, localDirections, lights->locals);
        SetFloatUniforms(c, worldUniforms.localColor, localColors, lights->locals);
        SetIntUniform(c, worldUniforms.localLoop, lights->locals - 1, 0, 1, 0);
    } else if (hadLocals)
        SetIntUniform(c, worldUniforms.localLoop, 0, 0, 1, 0);
    if (c.main)
        PortCountersUniforms(1 + 2 * count + (count > 0) + 3 * lights->locals + (lights->locals > 0));
}

namespace {

// Re-emit staged object and light uniforms on main context after a mid-pass break
void RestoreFarBreakState(bool hadObject)
{
    if (!mainContext.direct.active || !mainContext.writer.open)
        return;
    FlushDirtyFarProjection();
    if (hadObject) {
        float model[3][3];
        float translation[3];
        float posOffset[3];
        float posScale[3];
        memcpy(model, mainContext.objectModel, sizeof(model));
        memcpy(translation, mainContext.objectTranslation, sizeof(translation));
        memcpy(posOffset, mainContext.objectPosOffset, sizeof(posOffset));
        memcpy(posScale, mainContext.objectPosScale, sizeof(posScale));
        mainContext.objectValid = false;
        SetObjectMatrix(mainContext, model, translation, posOffset, posScale);
    }
    PortWorldLights lightsCopy;
    const PortWorldLights *lightsPtr = NULL;
    if (mainContext.currentLightsValid) {
        CopyActiveLights(lightsCopy, mainContext.currentLights);
        lightsPtr = &lightsCopy;
    }
    mainContext.uniformCache.lightsValid = false;
    SetWorldLights(mainContext, lightsPtr);
}

}  // namespace

void PortRenderSetLights(const PortWorldLights *lights)
{
    PortWorldLights resolved;
    const PortWorldLights *effective = lights;
    if (lights) {
        mainContext.frameStats.locals += lights->locals;
        mainContext.frameStats.localsDropped += lights->localsDropped;
        mainContext.frameStats.directionalsDropped += lights->directionalsDropped;
        if (lights->locals > 0) {
            CopyActiveLights(resolved, *lights);
            float origin[3] = {mainContext.view.origin.x, mainContext.view.origin.y, mainContext.view.origin.z};
            for (int i = 0; i < resolved.locals; i++) {
                PortLocalLight &light = resolved.local[i];
                PortCameraPoint(mainContext.view.rotation, origin, light.position, light.position);
                PortCameraVector(mainContext.view.rotation, light.direction, light.direction);
                float length = sqrtf(light.direction[0] * light.direction[0] + light.direction[1] * light.direction[1] +
                                     light.direction[2] * light.direction[2]);
                if (length > 0.0f) {
                    float invLength = 1.0f / length;
                    for (int j = 0; j < 3; j++)
                        light.direction[j] *= invLength;
                }
            }
            effective = &resolved;
        }
    }
    if (RENDER_DEBUG && effective)
        CopyActiveLights(debugLights, *effective);
    if (farVerify.recording) {
        bool sameAsRecorded = false;
        if (farVerify.recordedLightsSynced) {
            if (!effective) {
                sameAsRecorded = !mainContext.lightsLit && mainContext.localCount == 0 &&
                                 !mainContext.currentLightsValid;
            } else if (mainContext.lightsLit && mainContext.currentLightsValid) {
                int count = effective->directionals < PORT_MAX_DIRECTIONALS ? effective->directionals
                                                                            : PORT_MAX_DIRECTIONALS;
                sameAsRecorded = SameLights(*effective, mainContext.currentLights, count);
            }
        }
        if (!sameAsRecorded) {
            FarAppendLights(effective);
            if (farVerify.recording)
                farVerify.recordedLightsSynced = true;
        }
        if (farVerify.listActive && farVerify.recording) {
            if (!sameAsRecorded) {
                mainContext.lightsLit = effective != NULL;
                mainContext.lightsDirectional = effective && effective->directionals > 0;
                mainContext.lightsLocal = effective && effective->locals > 0;
                mainContext.localCount = effective ? effective->locals : 0;
                mainContext.currentLightsValid = effective != NULL;
                if (effective) {
                    CopyActiveLights(mainContext.currentLights, *effective);
                    mainContext.currentLightsSerial++;
                }
            }
            return;
        }
    }
    SetWorldLights(mainContext, effective);
}

void SetDayNight(RenderContext &c, RwReal balance)
{
    c.dayNightBalance = balance;
}

void PortRenderSetDayNight(RwReal balance)
{
    if (!memcmp(&balance, &mainContext.dayNightBalance, sizeof(balance)))
        return;
    FarAppend(FAR_RECORD_DAY_NIGHT, balance);
    SetDayNight(mainContext, balance);
}

namespace {

void LogPass(RenderContext &c, PassLog kind, RwTexture *texture, const RasterData *data)
{
    static const char *const kinds[PASS_LOGS] = {"env map at camera normal", "env map at second uv", "specular",
                                                  "env map without gpu texture"};
    static const char *const formats[] = {"rgba8", "rgb8", "rgba5551", "rgb565", "rgba4", "la8", "hilo8",
                                          "l8", "a8", "la4", "l4", "a4", "etc1", "etc1a4"};
    if (c.passLogged[kind])
        return;
    c.passLogged[kind] = true;
    char detail[128];
    if (data && data->allocated) {
        unsigned format = (unsigned)data->texture.fmt;
        snprintf(detail, sizeof(detail), "vehicle %s: %s %ux%u %s", kinds[kind], RwTextureGetName(texture),
                 (unsigned)data->texture.width, (unsigned)data->texture.height,
                 format < sizeof(formats) / sizeof(formats[0]) ? formats[format] : "?");
    } else {
        snprintf(detail, sizeof(detail), "vehicle %s%s%s", kinds[kind], texture ? ": " : "",
                 texture ? RwTextureGetName(texture) : "");
    }
    PortDiagEvent("renderer", detail);
}

// TEV constant: grey of a 0..1 factor
u32 CombinerGrey(float value)
{
    float scaled = value * 255.0f + 0.5f;
    u32 grey = scaled <= 0.0f ? 0 : scaled >= 255.0f ? 255 : (u32)scaled;
    return 0xff000000 | grey | (grey << 8) | (grey << 16);
}

// Env stages: map blended, then added
// - the fog stage follows, then pass-through
void SetPassStages(RenderContext &c, const PortRenderPass &pass)
{
    // Reuse existing TEV stages and update only constant colours when blend toggles match
    u32 blendGrey = CombinerGrey(pass.blend);
    u32 coefficientGrey = CombinerGrey(pass.coefficient);
    bool hasBlend = pass.blend > 0.0f;
    bool hasCoefficient = pass.coefficient > 0.0f;
    if (c.passStages && c.passFog == c.native.fog && c.passFogColor == c.native.fogColor &&
        c.passHasBlend == hasBlend && c.passHasCoefficient == hasCoefficient && c.passDiffuseEnv == pass.diffuseEnv) {
        int constant = 1;
        if (hasBlend)
            c.passChain[constant++].color = blendGrey;
        if (hasCoefficient)
            c.passChain[constant++].color = coefficientGrey;
        if (blendGrey != c.passBlendGrey || coefficientGrey != c.passCoefficientGrey) {
            for (int unit = 1; unit < constant; unit++)
                SetStage(c, unit, c.passChain[unit]);
        }
        c.passBlend = pass.blend;
        c.passCoefficient = pass.coefficient;
        c.passBlendGrey = blendGrey;
        c.passCoefficientGrey = coefficientGrey;
        return;
    }
    int stage = 1;
    C3D_TexEnv stages[4];
    C3D_TexEnv *environment;
    if (pass.blend > 0.0f) {
        // map * blend + previous * (1 - blend)
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_PREVIOUS, GPU_CONSTANT);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerGrey(pass.blend));
    }
    if (pass.coefficient > 0.0f) {
        // map * coefficient + previous
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_CONSTANT, GPU_PREVIOUS);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MULTIPLY_ADD);
        C3D_TexEnvColor(environment, CombinerGrey(pass.coefficient));
    }
    // CustomBuildingDNPipeline adds environment map modulated by vertex diffuse colour
    if (pass.diffuseEnv && stage < 4) {
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_PRIMARY_COLOR, GPU_PREVIOUS);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MULTIPLY_ADD);
    }
    if (c.native.fog && stage < 4) {
        // As ApplyCombiner's fog stage
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE1);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerColor(c.native.fogColor));
    }
    // Stages a longer chain used
    for (; stage < 4; stage++)
        C3D_TexEnvInit(&stages[stage]);
    for (stage = 1; stage < 4; stage++)
        SetStage(c, stage, stages[stage]);
    c.passStages = true;
    c.native.pedCombinerValid = false;
    c.passBlend = pass.blend;
    c.passCoefficient = pass.coefficient;
    c.passDiffuseEnv = pass.diffuseEnv;
    c.passFog = c.native.fog;
    c.passFogColor = c.native.fogColor;
    memcpy(c.passChain + 1, stages + 1, 3 * sizeof(C3D_TexEnv));
    c.passBlendGrey = blendGrey;
    c.passCoefficientGrey = coefficientGrey;
    c.passHasBlend = hasBlend;
    c.passHasCoefficient = hasCoefficient;
}

void RestoreStages(RenderContext &c, bool fog)
{
    if (!c.passStages)
        return;
    // This draw's ApplyCombiner made the base current
    if (c.native.fixedValid) {
        RestoreBaseStages(c);
        return;
    }
    c.passStages = false;
    ApplyCombiner(c, fog, true);
}

void RestoreStages(RenderContext &c)
{
    RestoreStages(c, FogStage(c));
}

void SetPassBools(RenderContext &c, bool envMap, bool envNormal, bool cameraNormal, bool specular)
{
    u16 bits = (envMap ? 1 : 0) | (envNormal ? 2 : 0) | (cameraNormal ? 4 : 0) | (specular ? 8 : 0);
    if (c.uniformCache.passBoolsValid && c.uniformCache.passBools == bits)
        return;
    SetBoolUniform(c, worldUniforms.envMap, envMap);
    SetBoolUniform(c, worldUniforms.envNormal, envNormal);
    SetBoolUniform(c, worldUniforms.cameraNormal, cameraNormal);
    SetBoolUniform(c, worldUniforms.specular, specular);
    c.uniformCache.passBools = bits;
    c.uniformCache.passBoolsValid = true;
    c.worldUniformsCached = true;
}

void ApplyPlainPass(RenderContext &c, bool fog)
{
    RestoreStages(c, fog);
    if (c.passUniforms) {
        SetBoolUniform(c, worldUniforms.envMap, false);
        SetBoolUniform(c, worldUniforms.cameraNormal, false);
        SetBoolUniform(c, worldUniforms.specular, false);
        c.passUniforms = false;
        // Invalidate passBools cache because envNormal stays untouched when clearing vehicle pass bools
        c.uniformCache.passBoolsValid = false;
    }
}

inline void SetPassFloat4(RenderContext &c, int id, C3D_FVec &cached, bool &valid, const float v[4])
{
    if (valid && cached.x == v[0] && cached.y == v[1] && cached.z == v[2] && cached.w == v[3])
        return;
    C3D_FVec value;
    value.x = v[0];
    value.y = v[1];
    value.z = v[2];
    value.w = v[3];
    SetFloatUniforms(c, id, &value, 1);
    cached = value;
    valid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

// The car pipeline terms of one draw
// - env map: unit 2 and TEV stage 1
// - specular: shader only, lit draws
// - state stays until a draw without it
void ApplyPass(RenderContext &c, bool lit, bool hasLocals)
{
    if (!c.renderPassSet) {
        ApplyPlainPass(c, FogStage(c));
        return;
    }
    const PortRenderPass &pass = *c.renderPass;
    RwRaster *raster = pass.envTexture ? RwTextureGetRaster(pass.envTexture) : NULL;
    if (raster != c.passRaster) {
        c.passRasterData = GetRasterData(raster);
        c.passRaster = raster;
    }
    RasterData *data = c.passRasterData;
    bool envMap = data && data->allocated;
    if (pass.envTexture && !envMap)
        LogPass(c, PASS_LOG_MISSING, pass.envTexture, data);
    // Zero shininess adds nothing
    envMap = envMap && (pass.coefficient > 0.0f || pass.blend > 0.0f || pass.diffuseEnv);
    bool specular = pass.specular && lit;
    if (envMap) {
        if (c.main && frameActive)
            NoteVramTextureUse(data);
        LogPass(c, pass.envNormal ? PASS_LOG_NORMAL : PASS_LOG_UV, pass.envTexture, data);
        C3D_Tex *texture = &data->texture;
        const RwUInt32 filterAddr = pass.envTexture->filterAddressing;
        if (!c.passTextureValid || texture != c.passTexture || filterAddr != c.passTextureFilterAddr) {
            RwTextureFilterMode filter = RwTextureGetFilterMode(pass.envTexture);
            bool linear = filter == rwFILTERLINEAR || filter == rwFILTERMIPLINEAR || filter == rwFILTERLINEARMIPLINEAR;
            bool mipLinear = filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR;
            GPU_TEXTURE_FILTER_PARAM filt = linear ? GPU_LINEAR : GPU_NEAREST;
            GPU_TEXTURE_FILTER_PARAM mipFilt = mipLinear ? GPU_LINEAR : GPU_NEAREST;
            u32 param = ComputeTexParam(data->baseParam, filt, filt, mipFilt,
                                        WrapMode(RwTextureGetAddressingU(pass.envTexture)),
                                        WrapMode(RwTextureGetAddressingV(pass.envTexture)));
            if (!c.passTextureValid || texture != c.passTexture || param != c.passTextureParam) {
                if (c.direct.active) {
                    c.boundUnits |= (u8)BIT(2);
                    u32 addr = data->physAddress ? data->physAddress : osConvertVirtToPhys(texture->data);
                    EmitTextureWords(c, 2, texture, texture->border, texture->dim, param, texture->lodParam,
                                     (u8)(texture->fmt & 0xF), addr);
                } else {
                    c.boundTexCopy[2] = *texture;
                    c.boundTexCopy[2].param = param;
                    BindTexture(c, 2, &c.boundTexCopy[2]);
                }
                c.passTexture = texture;
                c.passTextureParam = param;
                c.passTextureValid = true;
            }
            c.passTextureFilterAddr = filterAddr;
        }
        SetPassFloat4(c, worldUniforms.envU, c.uniformCache.envU, c.uniformCache.envUValid, pass.envU);
        SetPassFloat4(c, worldUniforms.envV, c.uniformCache.envV, c.uniformCache.envVValid, pass.envV);
        SetPassFloat4(c, worldUniforms.envW, c.uniformCache.envW, c.uniformCache.envWValid, pass.envW);
        // ApplyCombiner rebuilds on a fog change
        if (!c.passStages || !c.lastEnvColorValid || c.lastEnvColor[0] != pass.blend ||
            c.lastEnvColor[1] != pass.coefficient || c.passDiffuseEnv != pass.diffuseEnv || c.passFog != c.native.fog ||
            c.passFogColor != c.native.fogColor) {
            SetPassStages(c, pass);
            c.lastEnvColor[0] = pass.blend;
            c.lastEnvColor[1] = pass.coefficient;
            c.lastEnvColorValid = true;
            c.worldUniformsCached = true;
        }
    } else {
        RestoreStages(c);
    }
    if (specular) {
        LogPass(c, PASS_LOG_SPECULAR, NULL, NULL);
        // Camera space, as the view rotation
        const RwV3d &toLight = pass.specularToLight;
        if (!c.lastSpecToLightValid || !c.passLight.valid || c.passLight.view != c.viewSerial ||
            c.lastSpecToLight.x != toLight.x || c.lastSpecToLight.y != toLight.y || c.lastSpecToLight.z != toLight.z) {
            float *l = c.passLight.direction;
            float *h = c.passLight.half;
            if (!c.passLight.valid || c.passLight.view != c.viewSerial || c.passLight.toLight.x != toLight.x ||
                c.passLight.toLight.y != toLight.y || c.passLight.toLight.z != toLight.z) {
                for (int i = 0; i < 3; i++)
                    l[i] = c.view.rotation[i][0] * toLight.x + c.view.rotation[i][1] * toLight.y +
                           c.view.rotation[i][2] * toLight.z;
                float length = sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
                if (length > 0.0f)
                    for (int i = 0; i < 3; i++)
                        l[i] /= length;
                // Viewer at infinity: toward -z
                h[0] = l[0];
                h[1] = l[1];
                h[2] = l[2] - 1.0f;
                length = sqrtf(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]);
                if (length > 0.0f)
                    for (int i = 0; i < 3; i++)
                        h[i] /= length;
                c.passLight.toLight = toLight;
                c.passLight.view = c.viewSerial;
                c.passLight.valid = true;
            }
            const float dirVec[4] = {l[0], l[1], l[2], 0.0f};
            const float halfVec[4] = {h[0], h[1], h[2], 0.0f};
            SetPassFloat4(c, worldUniforms.specularDirection, c.uniformCache.specularDirection,
                          c.uniformCache.specularDirectionValid, dirVec);
            SetPassFloat4(c, worldUniforms.specularHalf, c.uniformCache.specularHalf, c.uniformCache.specularHalfValid,
                          halfVec);
            c.lastSpecToLight = toLight;
            c.lastSpecToLightValid = true;
            c.worldUniformsCached = true;
        }
        if (!c.lastSpecColorValid || c.lastSpecColor[0] != pass.specularColor[0] ||
            c.lastSpecColor[1] != pass.specularColor[1] || c.lastSpecColor[2] != pass.specularColor[2] ||
            c.lastSpecColor[3] != pass.specularPower) {
            const float specVec[4] = {pass.specularColor[0], pass.specularColor[1], pass.specularColor[2],
                                      pass.specularPower};
            SetPassFloat4(c, worldUniforms.specularColor, c.uniformCache.specularColor,
                          c.uniformCache.specularColorValid, specVec);
            c.lastSpecColor[0] = specVec[0];
            c.lastSpecColor[1] = specVec[1];
            c.lastSpecColor[2] = specVec[2];
            c.lastSpecColor[3] = specVec[3];
            c.lastSpecColorValid = true;
            c.worldUniformsCached = true;
        }
    }
    bool envNormal = envMap && pass.envNormal;
    SetPassBools(c, envMap, envNormal, (envNormal || specular) && !hasLocals, specular);
    c.passUniforms = true;
}

struct ResolvedDraw {
    ResolvedTexture texture;
    DirectGeometry geometry;
    GPU_CULLMODE cull;
    bool textureAlpha;
    bool textured;
    bool fogStage;
    bool blendPass;
    bool lit;
    bool directionals;
    bool locals;
    bool grass;
    bool plain;
};

struct FarDrawRecord {
    PortWorldMesh mesh;
    ResolvedDraw draw;
};

// Immutable per-mesh material and resolved texture snapshot read on Core 2 during far replay.
struct FarAtomicMeshSnapshot {
    RwUInt32 firstIndex;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    RwRGBA color;
    RwReal surfaceAmbient;
    RwReal surfaceDiffuse;
    ResolvedTexture texture;
    RwUInt8 vertexAlpha;
    RwUInt8 pad[3];
};

// Immutable far-LOD atomic header followed inline by meshCount FarAtomicMeshSnapshot entries.
struct FarAtomicSnapshotHeader {
    PortFarAtomicRecord record;
    const void *vertices;
    const RwUInt16 *indices;
    u32 vertexPhysAddr;
    u32 indicesPhysAddr;
    RwUInt32 numVertices;
    int vertexLayout;
    PortWorldPackTransform pack;
    RwUInt16 meshCount;
    RwUInt8 normals;
    RwUInt8 pad;
};

bool DefaultVertexPath();

void ResolveDrawWithTexture(RenderContext &c, const PortWorldMesh &mesh, const ResolvedTexture &resolvedTex,
                            bool grass, ResolvedDraw &draw)
{
    c.state.vertexAlpha = mesh.vertexAlpha;
    draw.plain = c.direct.active && !c.renderPassSet && vpath.pack == VERTEX_PATH_START.pack &&
                 vpath.vram == VERTEX_PATH_START.vram && vpath.indexBits == VERTEX_PATH_START.indexBits &&
                 vpath.lists == VERTEX_PATH_START.lists;
    if (!draw.plain)
        return;
    draw.texture = resolvedTex;
    draw.textureAlpha = draw.texture.alpha;
    draw.textured = draw.texture.allocated;
    draw.lit = mesh.lit && c.lightsLit;
    draw.directionals = draw.lit && mesh.directionals && c.lightsDirectional;
    draw.locals = draw.lit && mesh.directionals && c.lightsLocal;
    draw.grass = grass;
    draw.fogStage = c.state.fog && PortDrawPassOn(PORT_PASS_FOG);
    draw.blendPass = PortDrawPassOn(PORT_PASS_BLEND);
    draw.cull = CullMode(c.state.cullMode);
    if (vpath.cull)
        draw.cull = vpath.cull == 1 ? CullMode(rwCULLMODECULLBACK) : GPU_CULL_NONE;
    draw.geometry.vertices = mesh.vertices;
    draw.geometry.indices = mesh.indices;
    draw.geometry.count = mesh.numIndices;
    draw.geometry.drawn = mesh.numIndices;
    draw.geometry.primitive = mesh.primitive;
    draw.geometry.stride = sizeof(PortWorldVertex);
    if (vpath.percent == 50) {
        RwUInt32 half = mesh.primitive == GPU_TRIANGLES ? mesh.numIndices / 6 * 3 : mesh.numIndices / 2;
        if (half >= 3)
            draw.geometry.drawn = half;
    }
    draw.geometry.repeats = vpath.percent == 200 ? 2 : 1;
    draw.geometry.narrow = false;
    draw.geometry.vertexAddress = mesh.vertexPhysAddr ? mesh.vertexPhysAddr : osConvertVirtToPhys(mesh.vertices);
    draw.geometry.indexAddress = mesh.indexPhysAddr ? mesh.indexPhysAddr : osConvertVirtToPhys(mesh.indices);
    // Packed vertex layouts fix stride and component count; float meshes select 4 or 5
    if (PortWorldLayoutPacked(mesh.vertexLayout)) {
        draw.geometry.layout = mesh.vertexLayout;
        draw.geometry.four = PortWorldLayoutFour(mesh.vertexLayout);
        PortWorldLayoutBuffer(draw.geometry.layout, &draw.geometry.permutation, &draw.geometry.config,
                              &draw.geometry.stride, &draw.geometry.fetchedBytes);
    } else {
        draw.geometry.four = vpath.four && draw.plain && !grass && !draw.directionals && !draw.locals && !mesh.rows &&
                             DefaultVertexPath();
        draw.geometry.layout = draw.geometry.four ? PORT_WORLD_LAYOUT_FLOAT_4 : PORT_WORLD_LAYOUT_FLOAT_5;
        WorldBufferLayout(sizeof(PortWorldVertex), &draw.geometry.permutation, &draw.geometry.config);
        if (draw.geometry.four)
            PortWorldComponentLayout(true, &draw.geometry.permutation, &draw.geometry.config);
        draw.geometry.fetchedBytes = WorldFetchedBytes();
    }
    draw.geometry.unitOff = gpuCost.unitOff;
}

void ResolveDraw(RenderContext &c, const PortWorldMesh &mesh, const DrawTexture &texture, bool grass,
                 ResolvedDraw &draw)
{
    c.state.vertexAlpha = mesh.vertexAlpha;
    draw.plain = c.direct.active && !c.renderPassSet && vpath.pack == VERTEX_PATH_START.pack &&
                 vpath.vram == VERTEX_PATH_START.vram && vpath.indexBits == VERTEX_PATH_START.indexBits &&
                 vpath.lists == VERTEX_PATH_START.lists;
    if (!draw.plain)
        return;
    if (c.main && frameActive)
        NoteVramTextureUse(texture.data);
    ResolvedTexture resolvedTex;
    ResolveTexture(texture, resolvedTex);
    ResolveDrawWithTexture(c, mesh, resolvedTex, grass, draw);
}

RwRGBA MeshVertexColor(const PortWorldMesh &mesh, RwUInt16 index)
{
    if (mesh.vertexLayout == PORT_WORLD_LAYOUT_PACKED_20)
        return ((const PortWorldPackedVertex *)mesh.vertices)[index].color;
    if (mesh.vertexLayout == PORT_WORLD_LAYOUT_PACKED_24)
        return ((const PortWorldPackedNormalVertex *)mesh.vertices)[index].color;
    return ((const PortWorldVertex *)mesh.vertices)[index].color;
}

void SetUvTransform(RenderContext &c, const PortWorldMesh &mesh)
{
    if (worldUniforms.uvTransform < 0)
        return;
    if (PortWorldLayoutPacked(mesh.vertexLayout)) {
        SetUniform(c, worldUniforms.uvTransform, c.uniformCache.uvTransform, c.uniformCache.uvTransformValid,
                   mesh.uvScale[0], mesh.uvScale[1], mesh.uvOffset[0], mesh.uvOffset[1]);
    } else {
        SetUniform(c, worldUniforms.uvTransform, c.uniformCache.uvTransform, c.uniformCache.uvTransformValid,
                   1.0f, 1.0f, 0.0f, 0.0f);
    }
}

void RecordDebugDraw(RenderContext &c, const PortWorldMesh &mesh, bool lit, bool textureAlpha, bool textured)
{
    if (!RENDER_DEBUG)
        return;
    SetBoolUniform(c, worldUniforms.lightOnly, RENDER_DEBUG == 4);
    // Worker replay contexts leave debug state untouched and never dereference mesh pointers
    if (!c.main)
        return;
    DebugClass &record = debugClasses[mesh.drawClass];
    record.draws++;
    record.lit = lit;
    record.directionals = lit && mesh.directionals && c.lightsDirectional;
    record.lights = debugLights;
    record.color = mesh.color;
    record.surfaceAmbient = mesh.surfaceAmbient;
    record.surfaceDiffuse = mesh.surfaceDiffuse;
    record.balance = c.dayNightBalance;
    record.fog = c.state.fog;
    record.vertexAlpha = c.state.vertexAlpha;
    record.textureAlpha = textureAlpha;
    record.textured = textured;
    record.sourceBlend = c.state.sourceBlend;
    record.destBlend = c.state.destBlend;
    record.alphaFunction = c.state.alphaFunction;
    record.alphaReference = c.state.alphaReference;
    record.depthTest = c.state.depthTest;
    record.depthWrite = c.state.depthWrite;
    record.cullMode = c.state.cullMode;
    if (debugDrawCount < DEBUG_DRAWS) {
        DebugDraw &draw = debugDraws[debugDrawCount++];
        draw.drawClass = mesh.drawClass;
        draw.vertex = MeshVertexColor(mesh, mesh.indices[0]);
        draw.material = mesh.color;
        draw.ambient = lit ? debugLights.ambient.red : -1.0f;
        draw.surfaceAmbient = mesh.surfaceAmbient;
        draw.indices = mesh.numIndices;
        draw.lit = lit;
        draw.fog = c.state.fog;
        draw.vertexAlpha = c.state.vertexAlpha;
        draw.textured = textured;
        draw.textureAlpha = textureAlpha;
        draw.sourceBlend = c.state.sourceBlend;
        draw.destBlend = c.state.destBlend;
        draw.depthTest = c.state.depthTest;
        draw.depthWrite = c.state.depthWrite;
    }
}

bool WriteDraw(RenderContext &c, const PortWorldMesh &mesh, const ResolvedDraw &draw)
{
    c.state.vertexAlpha = mesh.vertexAlpha;
    ApplyResolvedRenderState(c, draw.texture, true, draw.fogStage, draw.cull, draw.blendPass);
    SetBoolUniforms(c, draw.lit, draw.directionals, c.dayNightBalance >= 0.0f, c.state.fog, draw.locals,
                    mesh.infinityDepth);
    SetMaterialColor(c, mesh.color);
    SetUniform(c, worldUniforms.surface, c.uniformCache.surface, c.uniformCache.surfaceValid,
               mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    SetUniform(c, worldUniforms.shading, c.uniformCache.shading, c.uniformCache.shadingValid, c.dayNightBalance,
               c.view.fogScale, c.view.fogOffset, 0.0f);
    // Grass vertices carry raw float UVs and skip packed 16-bit UV scaling
    if (!draw.grass)
        SetUvTransform(c, mesh);
    ApplyPlainPass(c, draw.fogStage);
    if (draw.grass)
        SetFloatUniform(c, grassBendUniform, mesh.bend, mesh.bend, 0.0f, 0.0f);
    EnsureObjectNormals(c, draw.directionals, draw.locals);
    RecordDebugDraw(c, mesh, draw.lit, draw.textureAlpha, draw.textured);
    return WriteDirect(c, mesh, draw.geometry);
}

bool AccountListedDraw(RenderContext &c, const PortWorldMesh &mesh, const ResolvedDraw &draw)
{
    if (draw.geometry.indexAddress < BUFFER_BASE)
        return false;
    RecordDebugDraw(c, mesh, draw.lit, draw.textureAlpha, draw.textured);
    c.native.cullMode = draw.cull;
    c.submitted.primitive = draw.geometry.primitive;
    c.submitted.indices = draw.geometry.drawn;
    c.submitted.repeats = draw.geometry.repeats;
    c.pathFigures.draws += draw.geometry.repeats;
    c.pathFigures.vertices += mesh.numVertices;
    c.pathFigures.fetched += (unsigned long long)mesh.numVertices * draw.geometry.fetchedBytes;
    c.pathFigures.footprint += (unsigned long long)mesh.numVertices * draw.geometry.stride;
    c.pathFigures.indices +=
        (unsigned long long)draw.geometry.drawn * draw.geometry.repeats * (draw.geometry.narrow ? 1 : 2);
    c.pathFigures.arenaDraws += draw.geometry.indices != mesh.indices;
    if (draw.geometry.four) {
        c.components.fourDraws++;
        c.components.fourVertices += mesh.numVertices;
    } else {
        c.components.fiveDraws++;
        c.components.fiveVertices += mesh.numVertices;
    }
    PortCountersDirectDraw();
    return true;
}

bool DefaultVertexPath()
{
    return vpath.attributes == VERTEX_PATH_START.attributes && vpath.fields == VERTEX_PATH_START.fields &&
           vpath.pack == VERTEX_PATH_START.pack && vpath.vram == VERTEX_PATH_START.vram &&
           vpath.indexBits == VERTEX_PATH_START.indexBits && vpath.lists == VERTEX_PATH_START.lists &&
           vpath.cull == VERTEX_PATH_START.cull && vpath.clip == VERTEX_PATH_START.clip &&
           vpath.percent == VERTEX_PATH_START.percent;
}

void ResetFarContext()
{
    farVerify.context = farVerify.start;
    farVerify.writerBuffer = farVerify.farBuffer;
    farVerify.writerOffset = 0;
    farVerify.writerSize = FAR_BUFFER_WORDS;
    farVerify.context.writer.buffer = &farVerify.writerBuffer;
    farVerify.context.writer.offset = &farVerify.writerOffset;
    farVerify.context.writer.size = &farVerify.writerSize;
    farVerify.context.writer.reserve = GX_RESERVED_WORDS;
    // Replay context writes directly into its dedicated linear farBuffer without citro3d
    PortGpuOpen(farVerify.context.writer);
    memcpy(farVerify.floats, farVerify.startFloats, sizeof(farVerify.floats));
    memcpy(farVerify.ints, farVerify.startInts, sizeof(farVerify.ints));
    farVerify.bools = farVerify.startBools;
    farVerify.context.floatUniforms = farVerify.floats;
    farVerify.context.intUniforms = farVerify.ints;
    farVerify.context.boolUniforms = &farVerify.bools;
    farVerify.context.main = false;
}

// Expand one snapshotted far-LOD atomic into direct GPU draw commands on Core 2.
void ReplayFarAtomic(RenderContext &c, const FarAtomicSnapshotHeader &header, const FarAtomicMeshSnapshot *snapshots,
                     u32 stopWord, bool *stopped)
{
    const PortFarAtomicRecord &record = header.record;
    if (!header.vertices || !header.indices)
        return;
    float translation[3] = {
        -c.view.origin.x + record.position[0],
        -c.view.origin.y + record.position[1],
        -c.view.origin.z + record.position[2],
    };
    SetObjectMatrix(c, record.model, translation, header.pack.posOffset, header.pack.posScale);
    if (c.direct.lost)
        return;
    if (PortGpuWords(c.writer) > stopWord) {
        *stopped = true;
        return;
    }
    SetDayNight(c, record.dayNightBalance);
    RwCullMode savedCull = c.state.cullMode;
    c.state.cullMode = (RwCullMode)record.cullMode;

    const bool lit = (record.flags & PORT_FAR_ATOMIC_LIT) != 0;

    PortWorldMesh mesh;
    mesh.drawClass = (PortDrawClass)record.drawClass;
    mesh.vertices = header.vertices;
    mesh.vertexPhysAddr = header.vertexPhysAddr;
    mesh.vertexLayout = header.vertexLayout;
    if (header.pack.packed) {
        mesh.uvScale[0] = header.pack.uvScale[0];
        mesh.uvScale[1] = header.pack.uvScale[1];
        mesh.uvOffset[0] = header.pack.uvOffset[0];
        mesh.uvOffset[1] = header.pack.uvOffset[1];
    } else {
        mesh.uvScale[0] = 0.0f;
        mesh.uvScale[1] = 0.0f;
        mesh.uvOffset[0] = 0.0f;
        mesh.uvOffset[1] = 0.0f;
    }
    mesh.texture = NULL;
    mesh.stateTexture = false;
    mesh.lit = lit;
    mesh.directionals = header.normals != 0;
    mesh.rows = false;
    mesh.grassBend = false;
    mesh.bend = 0.0f;
    mesh.lastingIndices = true;
    mesh.lastingVertices = true;
    mesh.skinned = false;
    mesh.infinityDepth = false;

    bool counted = false;
    for (RwUInt16 i = 0; i < header.meshCount; i++) {
        const FarAtomicMeshSnapshot &snap = snapshots[i];
        mesh.indices = header.indices + snap.firstIndex;
        mesh.indexPhysAddr = header.indicesPhysAddr ? header.indicesPhysAddr + snap.firstIndex * sizeof(RwUInt16) : 0;
        mesh.numVertices = counted ? 0 : header.numVertices;
        mesh.numIndices = snap.numIndices;
        mesh.primitive = snap.primitive;
        mesh.color = snap.color;
        mesh.surfaceAmbient = snap.surfaceAmbient;
        mesh.surfaceDiffuse = snap.surfaceDiffuse;
        mesh.vertexAlpha = snap.vertexAlpha != 0;
        ResolvedDraw resolved;
        ResolveDrawWithTexture(c, mesh, snap.texture, false, resolved);
        if (!resolved.plain)
            continue;
        if (WriteDraw(c, mesh, resolved))
            counted = true;
        if (c.direct.lost)
            break;
        if (PortGpuWords(c.writer) > stopWord) {
            *stopped = true;
            break;
        }
    }
    c.state.cullMode = savedCull;
    SetDayNight(c, -1.0f);
}

void ReplayFarRecords(RenderContext &c, const PortFarRecords &records, u32 stopWord, int *stopRecord)
{
    size_t cursor = 0;
    uint32_t tag, bytes;
    const void *data;
    int index = 0;
    *stopRecord = -1;
    while (PortFarRecordsRead(records, &cursor, &tag, &data, &bytes)) {
        if (tag == FAR_RECORD_OBJECT && bytes == sizeof(FarObjectRecord)) {
            const FarObjectRecord *object = (const FarObjectRecord *)data;
            SetObjectMatrix(c, object->model, object->translation, object->posOffset, object->posScale);
        } else if (tag == FAR_RECORD_LIGHTS && bytes >= 4) {
            const uint8_t *p = (const uint8_t *)data;
            if (!p[0]) {
                SetWorldLights(c, NULL);
            } else if (bytes >= sizeof(FarLightsHeader)) {
                FarLightsHeader hdr;
                memcpy(&hdr, p, sizeof(hdr));
                int dirCount = hdr.directionals <= PORT_MAX_DIRECTIONALS ? hdr.directionals : PORT_MAX_DIRECTIONALS;
                int locCount = hdr.locals <= PORT_MAX_LOCALS ? hdr.locals : PORT_MAX_LOCALS;
                size_t expected = sizeof(FarLightsHeader) +
                                  (size_t)dirCount * (sizeof(RwV3d) + sizeof(RwRGBAReal)) +
                                  (size_t)locCount * sizeof(PortLocalLight);
                if (bytes == expected) {
                    PortWorldLights lights;
                    lights.ambient = hdr.ambient;
                    lights.directionals = dirCount;
                    lights.locals = locCount;
                    lights.directionalsDropped = 0;
                    lights.localsDropped = 0;
                    const uint8_t *src = p + sizeof(FarLightsHeader);
                    if (dirCount > 0) {
                        memcpy(lights.direction, src, (size_t)dirCount * sizeof(RwV3d));
                        src += (size_t)dirCount * sizeof(RwV3d);
                        memcpy(lights.color, src, (size_t)dirCount * sizeof(RwRGBAReal));
                        src += (size_t)dirCount * sizeof(RwRGBAReal);
                    }
                    if (locCount > 0)
                        memcpy(lights.local, src, (size_t)locCount * sizeof(PortLocalLight));
                    SetWorldLights(c, &lights);
                }
            }
        } else if (tag == FAR_RECORD_DAY_NIGHT && bytes == sizeof(RwReal)) {
            SetDayNight(c, *(const RwReal *)data);
        } else if (tag == FAR_RECORD_STATE && bytes == sizeof(RenderState)) {
            memcpy(&c.state, data, sizeof(c.state));
            c.stateDirty = STATE_DIRTY_ALL;
        } else if (tag == FAR_RECORD_DRAW && bytes == sizeof(FarDrawRecord)) {
            const FarDrawRecord *record = (const FarDrawRecord *)data;
            WriteDraw(c, record->mesh, record->draw);
        } else if (tag == FAR_RECORD_ATOMIC && bytes >= sizeof(FarAtomicSnapshotHeader)) {
            const FarAtomicSnapshotHeader *header = (const FarAtomicSnapshotHeader *)data;
            size_t needed =
                sizeof(FarAtomicSnapshotHeader) + (size_t)header->meshCount * sizeof(FarAtomicMeshSnapshot);
            if (bytes >= needed) {
                const FarAtomicMeshSnapshot *snapshots =
                    (const FarAtomicMeshSnapshot *)((const uint8_t *)data + sizeof(FarAtomicSnapshotHeader));
                bool stopped = false;
                ReplayFarAtomic(c, *header, snapshots, stopWord, &stopped);
                if (c.direct.lost)
                    return;
                if (stopped) {
                    *stopRecord = index;
                    return;
                }
            }
        } else if (tag == FAR_RECORD_PROJECTION && bytes == sizeof(FarProjectionRecord)) {
            FarProjectionRecord projRec;
            memcpy(&projRec, data, sizeof(projRec));
            c.view.projection[0] = projRec.projection;
            c.view.projection[1] = projRec.projection;
            c.view.fogScale = projRec.fogScale;
            c.view.fogOffset = projRec.fogOffset;
            c.objectValid = false;
            c.objectNormalsValid = false;
            c.objectCameraNormalsValid = false;
            SetMatrixUniform(c, projectionUniform, &c.view.projection[0], 4);
            c.projectionProgram = PROGRAM_WORLD;
        }
        if (c.direct.lost)
            return;
        if (PortGpuWords(c.writer) > stopWord) {
            *stopRecord = index;
            return;
        }
        index++;
    }
}

// Flush framebuffer caches, pad, and finalize the far command list
void CloseFarList()
{
    Emit(farVerify.context, GPUREG_FRAMEBUFFER_FLUSH, 0xF, 1);
    Emit(farVerify.context, GPUREG_FRAMEBUFFER_INVALIDATE, 0xF, 1);
    Emit(farVerify.context, GPUREG_EARLYDEPTH_CLEAR, 0xF, 1);
    Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    if (PortGpuWords(farVerify.context.writer) & 3)
        Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    PortGpuCommit(farVerify.context.writer);
}

void QueueFarList()
{
    u32 words = PortGpuWords(farVerify.context.writer);
    if (words == 0)
        return;
    // Flush farBuffer on Core 0 after join to avoid concurrent Core 2 GSP IPC
    GSPGPU_FlushDataCache(farVerify.farBuffer, words * sizeof(u32));
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    EnsureGxQueueRoom(2);
    GX_ProcessCommandList(farVerify.farBuffer, words * sizeof(u32), GX_CMDLIST_FLUSH);
    if (stereoOutputActive && stereo3dSlices.active)
        stereoFarBufferUsedThisFrame = true;
    __C3D_Context.flags |= BIT(1);
    gxCmdQueueRun(queue);
    parts.count++;
    farVerify.listStats.words += farVerify.broken ? 0 : words;
}

void AccountFarList()
{
    QueueFarList();
    if (!farVerify.broken) {
        farVerify.listStats.listed++;
        farVerify.listStats.draws += farVerify.drawCount;
        farVerify.listStats.atomics += farVerify.atomicCount;
    }
}

void ReplayFarListOnMain()
{
    ResetFarContext();
    unsigned long long started = PortCountersNow();
    int ignored;
    ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
    farVerify.listStats.replayTicks += PortCountersNow() - started;
    CloseFarList();
    AccountFarList();
    InvalidateFarState(mainContext);
}

void ReplayFarJob(void *)
{
    ResetFarContext();
    unsigned long long started = svcGetSystemTick();
    int ignored;
    ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
    farVerify.jobReplayTicks = svcGetSystemTick() - started;
    CloseFarList();
}

void CollectFarList()
{
    if (!farVerify.listPending)
        return;
    unsigned long long waited = 0;
    PortSkinJobsFarJoin(&waited);
    farVerify.listPending = false;
    farVerify.listStats.waitTicks += waited;
    farVerify.listStats.replayTicks += farVerify.jobReplayTicks;
    if (!gspHasGpuRight())
        return;
    AccountFarList();
}

void DeferFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    if (farVerify.drawCount == 0) {
        if (farVerify.records.used > 0)
            InvalidateFarState(mainContext);
        return;
    }
    SendPart(mainContext, &__C3D_Context.gxQueue);
    if (PortSkinJobsFarStart(ReplayFarJob, NULL)) {
        farVerify.listPending = true;
        InvalidateFarState(mainContext);
        return;
    }
    farVerify.core2Available = false;
    farVerify.listMode = PORT_FAR_LIST_INLINE;
    ReplayFarListOnMain();
}

// Replay broken far passes synchronously on main thread to preserve command ordering
void FlushFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    if (farVerify.drawCount == 0) {
        if (farVerify.records.used > 0)
            InvalidateFarState(mainContext);
        return;
    }
    SendPart(mainContext, &__C3D_Context.gxQueue);
    ReplayFarListOnMain();
}

void ReportFarList()
{
    FarListStats &stats = farVerify.listStats;
    unsigned long long draws = stats.listed ? stats.draws / stats.listed : 0;
    unsigned long long atomics = stats.listed ? stats.atomics / stats.listed : 0;
    unsigned long long words = stats.listed ? stats.words / stats.listed : 0;
    unsigned long long replay = stats.frames ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    unsigned long long wait = stats.frames ? stats.waitTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    char detail[256];
    snprintf(detail, sizeof(detail),
             "frames=%u listed=%u draws=%lu atomics=%lu words=%lu breaks=%u (plain=%u program=%u direct=%u im=%u "
             "part=%u full=%u) replay=%luus wait=%luus",
             stats.frames, stats.listed, (unsigned long)draws, (unsigned long)atomics, (unsigned long)words,
             stats.breaks, stats.breaksByReason[FAR_BREAK_PLAIN], stats.breaksByReason[FAR_BREAK_PROGRAM],
             stats.breaksByReason[FAR_BREAK_DIRECT], stats.breaksByReason[FAR_BREAK_IM],
             stats.breaksByReason[FAR_BREAK_PART], stats.breaksByReason[FAR_BREAK_FULL], (unsigned long)replay,
             (unsigned long)wait);
    PortDiagEvent("far list", detail);
    memset(&stats, 0, sizeof(stats));
}

#ifdef GTASA_3DS_TEST_HARNESS
void ReportFarVerify()
{
    FarVerifyStats &stats = farVerify.stats;
    if (farVerify.listMode) {
        char detail[64];
        snprintf(detail, sizeof(detail), "comparison=off farlist=%u", farVerify.listMode);
        PortDiagEvent("far verify", detail);
        memset(&stats, 0, sizeof(stats));
        return;
    }
    unsigned recorded = stats.recorded;
    unsigned long long records = recorded ? stats.records / recorded : 0;
    unsigned long long draws = recorded ? stats.draws / recorded : 0;
    unsigned long long atomics = recorded ? stats.atomics / recorded : 0;
    unsigned long long words = recorded ? stats.words / recorded : 0;
    unsigned long long replay = recorded ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / recorded : 0;
    unsigned breaks = 0;
    for (int reason = 0; reason < FAR_BREAK_REASONS; reason++)
        breaks += stats.breaks[reason];
    char detail[256];
    snprintf(detail, sizeof(detail),
             "frames=%u recorded=%u records=%lu draws=%lu atomics=%lu words=%lu equal=%u mismatch=%u moved=%u "
             "breaks=%u (plain=%u program=%u direct=%u im=%u part=%u full=%u) replay=%luus",
             stats.frames, stats.recorded, (unsigned long)records, (unsigned long)draws, (unsigned long)atomics,
             (unsigned long)words, stats.equal, stats.mismatch, stats.moved, breaks, stats.breaks[FAR_BREAK_PLAIN],
             stats.breaks[FAR_BREAK_PROGRAM], stats.breaks[FAR_BREAK_DIRECT], stats.breaks[FAR_BREAK_IM],
             stats.breaks[FAR_BREAK_PART], stats.breaks[FAR_BREAK_FULL], (unsigned long)replay);
    PortDiagEvent("far verify", detail);
    memset(&stats, 0, sizeof(stats));
}
#endif

}  // namespace

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderSetFarVerify(bool enabled)
{
    farVerify.enabled = enabled;
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = false;
    farVerify.projectionDirty = false;
    farVerify.totalFrames = 0;
    memset(&farVerify.stats, 0, sizeof(farVerify.stats));
}

void PortRenderSetFarList(int mode)
{
    CollectFarList();
    EnsureFarCore2Checked();
    farVerify.listModeExplicit = true;
    farVerify.listMode = PortFarEffectiveListMode((unsigned)mode, farVerify.core2Available);
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    memset(&farVerify.listStats, 0, sizeof(farVerify.listStats));
}
#endif

void PortRenderFarBegin()
{
    CollectFarList();
    farVerify.recording = false;
    farVerify.recordingPaused = false;
    farVerify.broken = false;
    farVerify.listActive = false;
    farVerify.projectionDirty = false;
    bool stereoBlocked =
        stereoReplaying || stereo2dSlices.active || mainContext.view.eyes > 1 ||
        (stereoOutputActive && (stereoPhase != STEREO_PHASE_3D || stereo3dReplayedThisFrame ||
                                !stereo3dSlices.active || stereoFarBufferUsedThisFrame
#ifdef GTASA_3DS_TEST_HARNESS
                                || (farVerify.enabled && !farVerify.listMode)
#endif
                                ));
    if (stereoBlocked)
        return;
#ifdef GTASA_3DS_TEST_HARNESS
    if (farVerify.enabled) {
        farVerify.frame = farVerify.totalFrames++;
        farVerify.stats.frames++;
    }
#endif
    if (farVerify.listMode)
        farVerify.listStats.frames++;
    PortFarBeginState beginState = {
#ifdef GTASA_3DS_TEST_HARNESS
        farVerify.enabled,
#else
        false,
#endif
        farVerify.listMode,
        farVerify.core2Available,
        stereoBlocked,
        mainContext.direct.frame,
#ifdef GTASA_3DS_TEST_HARNESS
        compare.pending,
#else
        false,
#endif
        PortDrawPassOn(PORT_PASS_FAR),
        DefaultVertexPath(),
        mainContext.view.offscreenTarget != NULL,
        mainContext.view.valid,
        mainContext.view.eyes,
        topBound,
        bottomPassActive,
        farVerify.records.storage != NULL && farVerify.farBuffer != NULL,
        true,
    };
    // Ensure two extra GX queue entries remain free for split and replayed list
    if (farVerify.listMode) {
        gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
        beginState.queueReady = queue->numEntries + PartsQueueReserve() + 2 <= queue->maxEntries;
    }
    if (!PortFarShouldRecord(beginState))
        return;
    // Restore world direct mode after batched GPU-skinned peds before snapshotting context state
    FlushColourFilter(mainContext);
    UseProgram(mainContext, PROGRAM_WORLD);
    UnbindPedLightEnv(mainContext);
    EnterDirect(mainContext);
    if (!mainContext.direct.active)
        return;
    farVerify.recording = true;
    farVerify.listActive =
        PortFarEffectiveListMode(farVerify.listMode, farVerify.core2Available) != PORT_FAR_LIST_INLINE;
    farVerify.recordCount = 0;
    farVerify.drawCount = 0;
    farVerify.atomicCount = 0;
    farVerify.wordReserve = FAR_WORDS_INIT_RESERVE;
    memcpy(&farVerify.lastRecordedState, &mainContext.state, sizeof(RenderState));
    farVerify.lastRecordedStateValid = true;
    if (!mainContext.lightsLit && mainContext.localCount == 0 && !mainContext.currentLightsValid) {
        farVerify.recordedLightsSynced = true;
    } else if (mainContext.lightsLit && mainContext.currentLightsValid && mainContext.uniformCache.lightsValid) {
        int count = mainContext.currentLights.directionals < PORT_MAX_DIRECTIONALS
                        ? mainContext.currentLights.directionals
                        : PORT_MAX_DIRECTIONALS;
        farVerify.recordedLightsSynced = SameLights(mainContext.currentLights, mainContext.uniformCache.lights, count);
    } else {
        farVerify.recordedLightsSynced = false;
    }
    PortFarRecordsReset(farVerify.records);
    farVerify.start = mainContext;
    memcpy(farVerify.startFloats, mainContext.floatUniforms, sizeof(farVerify.startFloats));
    memcpy(farVerify.startInts, mainContext.intUniforms, sizeof(farVerify.startInts));
    farVerify.startBools = *mainContext.boolUniforms;
#ifdef GTASA_3DS_TEST_HARNESS
    farVerify.mainBuffer = *mainContext.writer.buffer;
    farVerify.mainOffset = PortGpuWords(mainContext.writer);
#endif
}

void PortRenderFarEnd()
{
    farVerify.recordingPaused = false;
    if (farVerify.listMode) {
        bool flushProjection = farVerify.projectionDirty && farVerify.drawCount == 0;
        // Mode 2 offloads intact far-pass command generation to a background worker job
        if (farVerify.listMode == PORT_FAR_LIST_WORKER)
            DeferFarList();
        else
            FlushFarList();
        farVerify.recording = false;
        if (flushProjection)
            FlushDirtyFarProjection();
        else
            farVerify.projectionDirty = false;
#ifdef GTASA_3DS_TEST_HARNESS
    } else if (farVerify.enabled && farVerify.recording && !farVerify.broken) {
        ResetFarContext();
        unsigned long long started = PortCountersNow();
        int ignored;
        ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
        unsigned long long replayTicks = PortCountersNow() - started;
        u32 farWords = PortGpuWords(farVerify.context.writer);
        farVerify.stats.recorded++;
        farVerify.stats.records += farVerify.recordCount;
        farVerify.stats.draws += farVerify.drawCount;
        farVerify.stats.atomics += farVerify.atomicCount;
        farVerify.stats.words += farWords;
        farVerify.stats.replayTicks += replayTicks;
        farVerify.recording = false;
        farVerify.projectionDirty = false;
        if (*mainContext.writer.buffer != farVerify.mainBuffer) {
            farVerify.stats.moved++;
        } else {
            u32 mainOffset = PortGpuWords(mainContext.writer);
            u32 mainWords = mainOffset >= farVerify.mainOffset ? mainOffset - farVerify.mainOffset : 0;
            u32 common = farWords < mainWords ? farWords : mainWords;
            u32 word = 0;
            while (word < common && farVerify.farBuffer[word] == farVerify.mainBuffer[farVerify.mainOffset + word])
                word++;
            if (word == common && farWords == mainWords) {
                farVerify.stats.equal++;
            } else {
                farVerify.stats.mismatch++;
                if (farVerify.mismatchLogs < 8) {
                    farVerify.mismatchLogs++;
                    int record = -1;
                    if (word < farWords) {
                        ResetFarContext();
                        ReplayFarRecords(farVerify.context, farVerify.records, word, &record);
                    }
                    u32 farWord = word < farWords ? farVerify.farBuffer[word] : 0;
                    u32 mainWord = word < mainWords ? farVerify.mainBuffer[farVerify.mainOffset + word] : 0;
                    char detail[160];
                    snprintf(detail, sizeof(detail),
                             "frame=%u record=%d word=%lu far=%08lx main=%08lx words=%lu/%lu", farVerify.frame,
                             record, (unsigned long)word, (unsigned long)farWord, (unsigned long)mainWord,
                             (unsigned long)farWords, (unsigned long)mainWords);
                    PortDiagEvent("far verify mismatch", detail);
                }
            }
        }
#endif
    } else {
        farVerify.recording = false;
        farVerify.projectionDirty = false;
    }
    if (farVerify.listMode && farVerify.listStats.frames >= 300)
        ReportFarList();
#ifdef GTASA_3DS_TEST_HARNESS
    if (farVerify.enabled && farVerify.stats.frames >= 300)
        ReportFarVerify();
#endif
}

bool PortRenderFarCanSubmitAtomic()
{
    return farVerify.recording && !farVerify.broken && !RENDER_DEBUG && PortRenderWorldReady() &&
           mainContext.direct.active && !mainContext.renderPassSet && !mainContext.colourFilter.pending &&
           mainContext.activeProgram == PROGRAM_WORLD && !mainContext.pedLightBound &&
           mainContext.native.scissorValid && mainContext.native.scissorMode == SCISSOR_OFF &&
           mainContext.direct.frame && mainContext.view.eyes == 1 && !mainContext.view.offscreenTarget &&
           !bottomPassActive && mainContext.dayNightBalance < 0.0f;
}

PortFarAtomicResult PortRenderSubmitFarAtomic(const PortFarAtomicRecord &record, bool cullBackface, RwUInt16 numMeshes,
                                              RwUInt32 numVertices, RwUInt32 totalIndices)
{
    static const RwRGBA WHITE_COLOR = {255, 255, 255, 255};
    static const RwRGBA OPAQUE_BLACK_COLOR = {0, 0, 0, 255};
    if (!PortRenderFarCanSubmitAtomic() || !numMeshes)
        return PORT_FAR_ATOMIC_REJECTED;
    if (!cullBackface && mainContext.state.cullMode != rwCULLMODECULLBACK)
        return PORT_FAR_ATOMIC_REJECTED;
    PortFarInstanceView inst;
    PortPipeGetFarInstanceView(record.instance, &inst);
    if (!inst.vertices || !inst.indices || !inst.meshes || !inst.numMeshes || inst.numMeshes > 4096)
        return PORT_FAR_ATOMIC_REJECTED;
    bool stateChanged = !farVerify.lastRecordedStateValid;
    if (!stateChanged) {
        farVerify.lastRecordedState.vertexAlpha = mainContext.state.vertexAlpha;
        stateChanged = memcmp(&mainContext.state, &farVerify.lastRecordedState, sizeof(RenderState)) != 0;
    }
    if (stateChanged) {
        void *stateSlot = FarReserve(FAR_RECORD_STATE, sizeof(RenderState));
        if (!stateSlot)
            return PORT_FAR_ATOMIC_REJECTED;
        memcpy(stateSlot, &mainContext.state, sizeof(RenderState));
        memcpy(&farVerify.lastRecordedState, &mainContext.state, sizeof(RenderState));
        farVerify.lastRecordedStateValid = true;
    }
    const u32 reserve = FAR_WORDS_PER_OBJECT_RESERVE + FAR_WORDS_PER_ATOMIC_FIRST_MESH +
                        (u32)(inst.numMeshes - 1u) * FAR_WORDS_PER_ATOMIC_EXTRA_MESH;
    const uint32_t payloadBytes =
        (uint32_t)(sizeof(FarAtomicSnapshotHeader) + (size_t)inst.numMeshes * sizeof(FarAtomicMeshSnapshot));
    uint8_t *raw = (uint8_t *)FarReserveWithBudget(FAR_RECORD_ATOMIC, payloadBytes, reserve, (u32)inst.numMeshes);
    if (!raw)
        return PORT_FAR_ATOMIC_REJECTED;
    FarAtomicSnapshotHeader *header = (FarAtomicSnapshotHeader *)raw;
    header->record = record;
    header->record.cullMode = cullBackface ? (RwUInt8)mainContext.state.cullMode : (RwUInt8)rwCULLMODECULLNONE;
    header->vertices = inst.vertices;
    header->indices = inst.indices;
    header->vertexPhysAddr = inst.vertexPhysAddr;
    header->indicesPhysAddr = inst.indicesPhysAddr;
    header->numVertices = inst.numVertices;
    header->vertexLayout = inst.vertexLayout;
    header->pack = inst.pack;
    header->normals = inst.normals ? 1 : 0;
    header->pad = 0;

    const bool textured = (record.flags & PORT_FAR_ATOMIC_TEXTURED) != 0;
    const bool modulate = (record.flags & PORT_FAR_ATOMIC_MODULATE) != 0;
    const bool unlitBuilding = (record.flags & PORT_FAR_ATOMIC_UNLIT_BUILDING) != 0;
    const bool unlitNotPrelit = (record.flags & PORT_FAR_ATOMIC_UNLIT_NOT_PRELIT) != 0;
    const bool trackVram = farVerify.listActive && farVerify.recording && frameActive;

    FarAtomicMeshSnapshot *dstMeshes = (FarAtomicMeshSnapshot *)(raw + sizeof(FarAtomicSnapshotHeader));
    RwUInt16 meshCount = 0;
    for (RwUInt16 i = 0; i < inst.numMeshes; i++) {
        const PortFarMeshView &source = inst.meshes[i];
        RpMaterial *material = source.material;
        if (!material || !source.numIndices)
            continue;
        RwRGBA color = modulate ? material->color : WHITE_COLOR;
        RwTexture *rwTex = textured ? material->texture : NULL;
        if (unlitBuilding)
            color = WHITE_COLOR;
        if (unlitNotPrelit) {
            rwTex = NULL;
            color = OPAQUE_BLACK_COLOR;
        }
        RwRaster *raster = rwTex ? RwTextureGetRaster(rwTex) : NULL;
        if (CameraTexture(raster) && !HasCameraCopy(raster) && !HasOffscreenTarget(raster)) {
            if (farVerify.listActive && farVerify.recording)
                mainContext.frameStats.cameraTextureDraws++;
            continue;
        }
        DrawTexture texture;
        texture.data = GetRasterData(raster);
        texture.filter = rwTex ? RwTextureGetFilterMode(rwTex) : rwFILTERLINEAR;
        texture.addressU = rwTex ? RwTextureGetAddressingU(rwTex) : rwTEXTUREADDRESSWRAP;
        texture.addressV = rwTex ? RwTextureGetAddressingV(rwTex) : rwTEXTUREADDRESSWRAP;
        if (trackVram && texture.data)
            NoteVramTextureUse(texture.data);
        FarAtomicMeshSnapshot &snap = dstMeshes[meshCount++];
        snap.firstIndex = source.firstIndex;
        snap.numIndices = source.numIndices;
        snap.primitive = source.primitive;
        snap.color = color;
        snap.surfaceAmbient = material->surfaceProps.ambient;
        snap.surfaceDiffuse = material->surfaceProps.diffuse;
        ResolveTexture(texture, snap.texture);
        snap.vertexAlpha = (source.vertexAlpha || material->color.alpha != 255) ? 1 : 0;
        snap.pad[0] = snap.pad[1] = snap.pad[2] = 0;
    }
    header->meshCount = meshCount;
    farVerify.atomicCount++;
    if (farVerify.listActive && farVerify.recording) {
        mainContext.objectValid = false;
        mainContext.frameStats.draws += meshCount;
        mainContext.frameStats.vertices += numVertices;
        mainContext.frameStats.indices += totalIndices;
        return PORT_FAR_ATOMIC_QUEUED;
    }
    return PORT_FAR_ATOMIC_VERIFY;
}

void PortRenderFarPauseRecording(bool paused)
{
    if (paused) {
        if (farVerify.recording && !farVerify.listActive) {
            farVerify.recording = false;
            farVerify.recordingPaused = true;
        }
    } else if (farVerify.recordingPaused) {
        farVerify.recordingPaused = false;
        if (!farVerify.broken)
            farVerify.recording = true;
    }
}

void PortRenderCollectFarList(void)
{
    if (farVerify.recording)
        FarBreak(FAR_BREAK_PART);
    else if (farVerify.recordingPaused)
        farVerify.broken = true;
    if (farVerify.listPending)
        CollectFarList();
}

void PortRenderSetPass(const PortRenderPass *pass)
{
    mainContext.renderPassSet = pass != NULL;
    mainContext.renderPass = pass;
}

void PortRenderEndPasses()
{
    mainContext.renderPassSet = false;
    // Keep pass TEV stages and unit 2 bound until the next draw updates them
}

// The shared eye-aware draw helper
// - pipelines prepare transform, lights and material
// - one indexed buffered draw per eye
bool PortRenderDrawMesh(const PortWorldMesh &mesh)
{
    // Capture parts.count before FlushColourFilter and UseProgram in case a break splits
    unsigned partsBefore = parts.count;
    FlushColourFilter(mainContext);
    bool timing = mainContext.main && PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    u32 commandStart = PortGpuWords(mainContext.writer);
    if (!PortRenderWorldReady() || !mesh.vertices || !mesh.indices || !mesh.numIndices) {
        PortRenderRejectMesh("world draw outside frame");
        return false;
    }
    if (!ReserveWorldCommands(mainContext)) {
        mainContext.frameStats.rejected++;
        return false;
    }
    RwRaster *sampled = mesh.stateTexture ? mainContext.state.texture
                                           : mesh.texture ? RwTextureGetRaster(mesh.texture) : NULL;
    if (SkipCameraTexture(mainContext, sampled))
        return false;
    if ((RENDER_DEBUG == 6 && mesh.drawClass != PORT_DRAW_IM3D) ||
        (RENDER_DEBUG == 7 && mesh.drawClass != PORT_DRAW_BUILDING && mesh.drawClass != PORT_DRAW_BUILDING_DN) ||
        (RENDER_DEBUG == 8 && mesh.drawClass != PORT_DRAW_ATOMIC))
        return true;
    bool grass = mesh.grassBend && grassProgramReady;
    bool pedFrag = mesh.skinned && !grass && !mainContext.view.offscreenTarget && PortVfxGetFragLighting() &&
                   !PortRenderStereoActive() && pedProgramReady && pedLightReady && mesh.lit && mesh.directionals &&
                   mainContext.lightsLit && mainContext.currentLightsValid && !mainContext.renderPassSet &&
                   !RENDER_DEBUG;
    if (grass || pedFrag || mainContext.activeProgram != PROGRAM_WORLD || !mainContext.direct.active ||
        mainContext.pedLightBound || mainContext.view.offscreenTarget || bottomPassActive ||
        !mainContext.native.scissorValid || mainContext.native.scissorMode != SCISSOR_OFF ||
        !mainContext.direct.frame || mainContext.view.eyes != 1) {
        UseProgram(mainContext, grass ? PROGRAM_GRASS : (pedFrag ? PROGRAM_PED : PROGRAM_WORLD));
        if (!pedFrag)
            UnbindPedLightEnv(mainContext);
        // Direct command writes support mono world draws on topTarget without ped fragment lighting
        if (!pedFrag && !mainContext.view.offscreenTarget && mainContext.direct.frame && mainContext.view.eyes == 1)
            EnterDirect(mainContext);
        else
            ExitDirect(mainContext);
    }

    DrawTexture texture;
    if (mesh.stateTexture) {
        StateTexture(mainContext, texture);
    } else {
        RwRaster *raster = mesh.texture ? RwTextureGetRaster(mesh.texture) : NULL;
        texture.data = GetRasterData(raster);
        texture.filter = mesh.texture ? RwTextureGetFilterMode(mesh.texture) : rwFILTERLINEAR;
        texture.addressU = mesh.texture ? RwTextureGetAddressingU(mesh.texture) : rwTEXTUREADDRESSWRAP;
        texture.addressV = mesh.texture ? RwTextureGetAddressingV(mesh.texture) : rwTEXTUREADDRESSWRAP;
        if (mesh.texture && !(texture.data && texture.data->allocated))
            mainContext.frameStats.whiteDraws++;
    }
    ResolvedDraw resolved;
    ResolveDraw(mainContext, mesh, texture, grass, resolved);
    bool listed = false;
    if (parts.count != partsBefore) {
        commandStart = PortGpuWords(mainContext.writer);
        partsBefore = parts.count;
    }
    if (farVerify.recording) {
        if (mesh.drawClass == PORT_DRAW_IM3D)
            FarBreak(FAR_BREAK_IM);
        else if (!resolved.plain)
            FarBreak(FAR_BREAK_PLAIN);
        else {
            bool stateChanged = !farVerify.lastRecordedStateValid;
            if (!stateChanged) {
                farVerify.lastRecordedState.vertexAlpha = mainContext.state.vertexAlpha;
                stateChanged = memcmp(&mainContext.state, &farVerify.lastRecordedState, sizeof(RenderState)) != 0;
            }
            if (stateChanged) {
                void *stateSlot = FarReserve(FAR_RECORD_STATE, sizeof(RenderState));
                if (stateSlot) {
                    memcpy(stateSlot, &mainContext.state, sizeof(RenderState));
                    memcpy(&farVerify.lastRecordedState, &mainContext.state, sizeof(RenderState));
                    farVerify.lastRecordedStateValid = true;
                }
            }
            FarDrawRecord *recordSlot = (FarDrawRecord *)FarReserve(FAR_RECORD_DRAW, sizeof(FarDrawRecord));
            if (recordSlot) {
                recordSlot->mesh = mesh;
                recordSlot->draw = resolved;
            }
            listed = farVerify.listMode && farVerify.recording;
        }
    }
    // Reset commandStart if FarBreak split the command buffer during recording
    if (parts.count != partsBefore)
        commandStart = PortGpuWords(mainContext.writer);
    if (resolved.plain) {
        if (timing)
            stage = PortCountersStage(PORT_STAGE_LOOKUP, stage);
        bool drawn = listed ? AccountListedDraw(mainContext, mesh, resolved) : WriteDraw(mainContext, mesh, resolved);
        PortVisibilityCull(mainContext.native.cullMode != GPU_CULL_NONE);
        if (timing) {
            stage = PortCountersStage(PORT_STAGE_STATE, stage);
            stage = PortCountersStage(PORT_STAGE_UNIFORMS, stage);
            stage = PortCountersStage(PORT_STAGE_PASS, stage);
        }
        if (!drawn) {
            mainContext.frameStats.rejected++;
            return false;
        }
        if (timing) {
            PortCountersStage(PORT_STAGE_SUBMIT, stage);
            // Deferred far-list draws write into farBuffer rather than the main command buffer
            if (!listed)
                PortCountersDrawCommands(*mainContext.writer.buffer + commandStart,
                                         PortGpuWords(mainContext.writer) - commandStart);
        }
        if (mesh.drawClass == PORT_DRAW_IM3D || mesh.drawClass == PORT_DRAW_SECTOR)
            PortVisibilityModelTriangles(mesh.primitive == GPU_TRIANGLES ? (int)mesh.numIndices / 3
                                                                         : (int)mesh.numIndices - 2);
        mainContext.frameStats.draws++;
        mainContext.frameStats.vertices += mesh.numVertices;
        mainContext.frameStats.indices += mesh.numIndices;
        if (mainContext.main) {
            PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, mesh.numVertices, false);
            for (int repeat = 1; repeat < mainContext.submitted.repeats; repeat++)
                PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, 0, false);
        }
        NoteDraw(mainContext, mesh.primitive, mesh.numIndices, mesh.indices);
        return true;
    }
    // As _rwD3D9RenderStateVertexAlphaEnable
    mainContext.state.vertexAlpha = mesh.vertexAlpha;
    if (timing)
        stage = PortCountersStage(PORT_STAGE_LOOKUP, stage);
    ApplyRenderState(mainContext, texture, true, !pedFrag);
    // Override TEV stages and bind PICA200 light environment for per-fragment ped lighting
    if (pedFrag) {
        RwUInt32 rimColor = 0xff000000u;
        BindPedLightEnv(mainContext, mesh.color, mesh.surfaceAmbient, mesh.surfaceDiffuse, rimColor);
        bool opaqueTex = texture.data && texture.data->cameraCopy && !texture.data->alpha;
        ApplyPedCombiner(mainContext, FogStage(mainContext), opaqueTex, rimColor);
    }
    PortVisibilityCull(mainContext.native.cullMode != GPU_CULL_NONE);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_STATE, stage);

    bool offscreenShadow = mainContext.view.offscreenTarget != NULL;
    bool lit = !offscreenShadow && mesh.lit && mainContext.lightsLit;
    bool drawDirectionals = lit && mesh.directionals && mainContext.lightsDirectional;
    bool drawLocals = lit && mesh.directionals && mainContext.lightsLocal;
    SetBoolUniforms(mainContext, lit, drawDirectionals,
                    !offscreenShadow && mainContext.dayNightBalance >= 0.0f,
                    !offscreenShadow && mainContext.state.fog,
                    drawLocals,
                    !offscreenShadow && mesh.infinityDepth);
    SetMaterialColor(mainContext, mesh.color);
    SetUniform(mainContext, worldUniforms.surface, mainContext.uniformCache.surface,
               mainContext.uniformCache.surfaceValid, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    SetUniform(mainContext, worldUniforms.shading, mainContext.uniformCache.shading,
               mainContext.uniformCache.shadingValid, mainContext.dayNightBalance, mainContext.view.fogScale,
               mainContext.view.fogOffset, 0.0f);
    // Grass vertices carry raw float UVs and skip packed 16-bit UV scaling
    if (!grass)
        SetUvTransform(mainContext, mesh);
    EnsureObjectNormals(mainContext, drawDirectionals, drawLocals || pedFrag);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_UNIFORMS, stage);
    // Configure vehicle environment-map and specular state when not using per-fragment ped shading
    if (offscreenShadow)
        ApplyPlainPass(mainContext, false);
    else if (!pedFrag)
        ApplyPass(mainContext, lit && mesh.directionals, drawLocals && !mesh.rows);
    if (grass)
        SetFloatUniform(mainContext, grassBendUniform, mesh.bend, mesh.bend, 0.0f, 0.0f);
    if (RENDER_DEBUG) {
        SetBoolUniform(mainContext, worldUniforms.lightOnly, RENDER_DEBUG == 4);
        DebugClass &record = debugClasses[mesh.drawClass];
        record.draws++;
        record.lit = lit;
        record.directionals = drawDirectionals;
        record.lights = debugLights;
        record.color = mesh.color;
        record.surfaceAmbient = mesh.surfaceAmbient;
        record.surfaceDiffuse = mesh.surfaceDiffuse;
        record.balance = mainContext.dayNightBalance;
        record.fog = mainContext.state.fog;
        record.vertexAlpha = mainContext.state.vertexAlpha;
        record.textureAlpha = texture.data && texture.data->alpha;
        record.textured = texture.data && texture.data->allocated;
        record.sourceBlend = mainContext.state.sourceBlend;
        record.destBlend = mainContext.state.destBlend;
        record.alphaFunction = mainContext.state.alphaFunction;
        record.alphaReference = mainContext.state.alphaReference;
        record.depthTest = mainContext.state.depthTest;
        record.depthWrite = mainContext.state.depthWrite;
        record.cullMode = mainContext.state.cullMode;
        if (debugDrawCount < DEBUG_DRAWS) {
            DebugDraw &draw = debugDraws[debugDrawCount++];
            draw.drawClass = mesh.drawClass;
            draw.vertex = MeshVertexColor(mesh, mesh.indices[0]);
            draw.material = mesh.color;
            draw.ambient = lit ? debugLights.ambient.red : -1.0f;
            draw.surfaceAmbient = mesh.surfaceAmbient;
            draw.indices = mesh.numIndices;
            draw.lit = lit;
            draw.fog = mainContext.state.fog;
            draw.vertexAlpha = mainContext.state.vertexAlpha;
            draw.textured = record.textured;
            draw.textureAlpha = record.textureAlpha;
            draw.sourceBlend = mainContext.state.sourceBlend;
            draw.destBlend = mainContext.state.destBlend;
            draw.depthTest = mainContext.state.depthTest;
            draw.depthWrite = mainContext.state.depthWrite;
        }
    }

    if (timing)
        stage = PortCountersStage(PORT_STAGE_PASS, stage);

    // Default submitted stats from the mesh; DrawDirect overrides them when diagnostic copies run
    mainContext.submitted.primitive = mesh.primitive;
    mainContext.submitted.indices = mesh.numIndices;
    mainContext.submitted.repeats = 1;
    if (mainContext.direct.active) {
        if (!DrawDirect(mainContext, mesh)) {
            mainContext.frameStats.rejected++;
            return false;
        }
    } else {
        // Swap citro3d attribute info and stride whenever switching between float and packed layouts
        int drawLayout = PortWorldLayoutPacked(mesh.vertexLayout) ? mesh.vertexLayout : PORT_WORLD_LAYOUT_FLOAT_5;
        if (mainContext.native.vertexLayout != drawLayout) {
            if (PortWorldLayoutPacked(drawLayout)) {
                *C3D_GetAttrInfo() = directComponentLayouts[drawLayout];
                if (PortWorldLayoutFour(drawLayout))
                    C3D_FixedAttribSet(1, 0.0f, 0.0f, 127.0f, 0.0f);
            } else {
                SetWorldAttributes();
            }
            mainContext.native.vertexLayout = drawLayout;
            mainContext.native.bufferValid = false;
        }
        if (!mainContext.native.bufferValid || mainContext.native.vertexBuffer != mesh.vertices) {
            C3D_BufInfo *buffers = C3D_GetBufInfo();
            BufInfo_Init(buffers);
            u32 layout[2];
            u32 stride = sizeof(PortWorldVertex);
            if (PortWorldLayoutPacked(drawLayout))
                PortWorldLayoutBuffer(drawLayout, &layout[0], &layout[1], &stride, NULL);
            else
                WorldBufferLayout(sizeof(PortWorldVertex), &layout[0], &layout[1]);
            BufInfo_Add(buffers, mesh.vertices, stride, layout[1] >> 28, layout[0]);
            mainContext.native.vertexBuffer = mesh.vertices;
            mainContext.native.bufferValid = true;
            // Mark direct buffer shadow dirty because citro3d will emit its own buffer registers
            mainContext.direct.bufferValid = false;
            if (mainContext.main)
                PortCountersChange(PORT_CHANGE_BUFFER);
        }
    }
    for (int eye = 0; !mainContext.direct.active && eye < mainContext.view.eyes; eye++) {
        if (mainContext.view.eyes > 1) {
            C3D_FrameDrawOn(mainContext.view.target[eye]);
            // Record that C3D_FrameDrawOn cleared the hardware scissor register
            RecordHardwareScissorReset(mainContext);
            ApplyViewSide();
            topBound = false;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &mainContext.view.projection[eye]);
        }
        C3D_DrawElements(mesh.primitive, (int)mesh.numIndices, C3D_UNSIGNED_SHORT, mesh.indices);
    }
    if (timing) {
        PortCountersStage(PORT_STAGE_SUBMIT, stage);
        PortCountersDrawCommands(*mainContext.writer.buffer + commandStart, PortGpuWords(mainContext.writer) - commandStart);
    }
    // Count primitive triangles for Im3D and sectors; atomics report via geometry visibility
    if (mesh.drawClass == PORT_DRAW_IM3D || mesh.drawClass == PORT_DRAW_SECTOR)
        PortVisibilityModelTriangles(mesh.primitive == GPU_TRIANGLES ? (int)mesh.numIndices / 3
                                                                     : (int)mesh.numIndices - 2);
    mainContext.frameStats.draws++;
    mainContext.frameStats.vertices += mesh.numVertices;
    mainContext.frameStats.indices += mesh.numIndices;
    if (mainContext.main) {
        PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, mesh.numVertices, false);
        for (int repeat = 1; repeat < mainContext.submitted.repeats; repeat++)
            PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, 0, false);
    }
    NoteDraw(mainContext, mesh.primitive, mesh.numIndices, mesh.indices);
    return true;
}

bool PortRenderSkinReady()
{
    return graphicsOpen && skinWorldProgramReady;
}

void PortRenderGetViewRotation(float out[3][3])
{
    memcpy(out, mainContext.view.rotation, sizeof(mainContext.view.rotation));
}

void PortRenderSetSkinLights(const PortWorldLights *lights)
{
    mainContext.lightsLit = lights != NULL;
    mainContext.lightsDirectional = lights && lights->directionals > 0;
    mainContext.lightsLocal = lights && lights->locals > 0;
    mainContext.localCount = lights ? lights->locals : 0;
    mainContext.uniformCache.lightsValid = false;
    if (!lights) {
        mainContext.currentLightsValid = false;
        return;
    }
    mainContext.frameStats.locals += lights->locals;
    mainContext.frameStats.localsDropped += lights->localsDropped;
    mainContext.frameStats.directionalsDropped += lights->directionalsDropped;
    PortWorldLights transformed;
    const PortWorldLights *effective = lights;
    if (lights->locals > 0) {
        CopyActiveLights(transformed, *lights);
        float origin[3] = {mainContext.view.origin.x, mainContext.view.origin.y, mainContext.view.origin.z};
        for (int i = 0; i < transformed.locals; i++) {
            PortLocalLight &light = transformed.local[i];
            PortCameraPoint(mainContext.view.rotation, origin, light.position, light.position);
            PortCameraVector(mainContext.view.rotation, light.direction, light.direction);
            float length = sqrtf(light.direction[0] * light.direction[0] + light.direction[1] * light.direction[1] +
                                 light.direction[2] * light.direction[2]);
            if (length > 0.0f) {
                float invLength = 1.0f / length;
                for (int j = 0; j < 3; j++)
                    light.direction[j] *= invLength;
            }
        }
        effective = &transformed;
    }
    int count = effective->directionals < PORT_MAX_DIRECTIONALS ? effective->directionals : PORT_MAX_DIRECTIONALS;
    if (!mainContext.currentLightsValid || !SameLights(*effective, mainContext.currentLights, count)) {
        CopyActiveLights(mainContext.currentLights, *effective);
        mainContext.currentLightsValid = true;
        mainContext.currentLightsSerial++;
    }
}

bool PortRenderDrawSkinMesh(const PortSkinMesh &mesh)
{
    FlushColourFilter(mainContext);
    bool timing = mainContext.main && PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    u32 commandStart = PortGpuWords(mainContext.writer);
    if (!PortRenderWorldReady() || !skinWorldProgramReady || !mesh.vertices || !mesh.indices || !mesh.numIndices) {
        PortRenderRejectMesh("skin draw outside frame");
        return false;
    }
    if (!ReserveWorldCommands(mainContext)) {
        mainContext.frameStats.rejected++;
        return false;
    }
    RwRaster *sampled = mesh.texture ? RwTextureGetRaster(mesh.texture) : NULL;
    if (SkipCameraTexture(mainContext, sampled))
        return false;
    if ((RENDER_DEBUG == 6 && mesh.drawClass != PORT_DRAW_IM3D) ||
        (RENDER_DEBUG == 7 && mesh.drawClass != PORT_DRAW_BUILDING && mesh.drawClass != PORT_DRAW_BUILDING_DN) ||
        (RENDER_DEBUG == 8 && mesh.drawClass != PORT_DRAW_ATOMIC))
        return true;

    bool pedFrag = !mainContext.view.offscreenTarget && PortVfxGetFragLighting() &&
                   !PortRenderStereoActive() && skinPedProgramReady &&
                   pedLightReady && mesh.lit && mainContext.lightsLit && mainContext.currentLightsValid &&
                   !mainContext.renderPassSet && !RENDER_DEBUG;
    UseProgram(mainContext, pedFrag ? PROGRAM_SKIN_PED : PROGRAM_SKIN_WORLD);
    if (!pedFrag)
        UnbindPedLightEnv(mainContext);
    ExitDirect(mainContext);

    DrawTexture texture;
    texture.data = GetRasterData(sampled);
    texture.filter = mesh.texture ? RwTextureGetFilterMode(mesh.texture) : rwFILTERLINEAR;
    texture.addressU = mesh.texture ? RwTextureGetAddressingU(mesh.texture) : rwTEXTUREADDRESSWRAP;
    texture.addressV = mesh.texture ? RwTextureGetAddressingV(mesh.texture) : rwTEXTUREADDRESSWRAP;
    if (mesh.texture && !(texture.data && texture.data->allocated))
        mainContext.frameStats.whiteDraws++;

    mainContext.state.vertexAlpha = mesh.vertexAlpha;
    if (timing)
        stage = PortCountersStage(PORT_STAGE_LOOKUP, stage);
    ApplyRenderState(mainContext, texture, true, !pedFrag);
    if (pedFrag) {
        RwUInt32 rimColor = 0xff000000u;
        BindPedLightEnv(mainContext, mesh.color, mesh.surfaceAmbient, mesh.surfaceDiffuse, rimColor);
        bool opaqueTex = texture.data && texture.data->cameraCopy && !texture.data->alpha;
        ApplyPedCombiner(mainContext, FogStage(mainContext), opaqueTex, rimColor);
    }
    PortVisibilityCull(mainContext.native.cullMode != GPU_CULL_NONE);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_STATE, stage);

    // Upload only changed skin uniforms across consecutive submeshes (c5..c93)
    unsigned uniformCount = 0;
    u32 materialRgba;
    memcpy(&materialRgba, &mesh.color, sizeof(materialRgba));
    if (!skinCache.materialValid || skinCache.materialRgba != materialRgba) {
        C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.materialColor, BYTE_TO_FLOAT[mesh.color.red],
                      BYTE_TO_FLOAT[mesh.color.green], BYTE_TO_FLOAT[mesh.color.blue],
                      BYTE_TO_FLOAT[mesh.color.alpha]);
        skinCache.materialRgba = materialRgba;
        skinCache.materialValid = true;
        uniformCount++;
    }
    if (!skinCache.shadingValid ||
        memcmp(&skinCache.fogScale, &mainContext.view.fogScale, sizeof(float)) != 0 ||
        memcmp(&skinCache.fogOffset, &mainContext.view.fogOffset, sizeof(float)) != 0) {
        C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.shading, 0.0f, mainContext.view.fogScale,
                      mainContext.view.fogOffset, 0.0f);
        skinCache.fogScale = mainContext.view.fogScale;
        skinCache.fogOffset = mainContext.view.fogOffset;
        skinCache.shadingValid = true;
        uniformCount++;
    }
    bool offscreenShadow = mainContext.view.offscreenTarget != NULL;
    bool fogOn = !offscreenShadow && mainContext.state.fog;
    if (!skinCache.fogValid || skinCache.fog != fogOn) {
        C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.fog, fogOn);
        skinCache.fog = fogOn;
        skinCache.fogValid = true;
    }
    if (!pedFrag) {
        bool lit = !offscreenShadow && mesh.lit && mainContext.lightsLit && mainContext.currentLightsValid;
        const PortWorldLights &lights = mainContext.currentLights;
        int dirCount = lit ? (lights.directionals < PORT_SKIN_MAX_DIRECTIONALS ? lights.directionals
                                                                               : PORT_SKIN_MAX_DIRECTIONALS)
                           : 0;
        int locCount = lit ? (lights.locals < PORT_MAX_LOCALS ? lights.locals : PORT_MAX_LOCALS) : 0;
        u8 worldBools = (u8)((lit ? 1 : 0) | ((dirCount > 0) ? 2 : 0) | ((locCount > 0) ? 4 : 0));
        if (!skinCache.worldBoolsValid || skinCache.worldBools != worldBools) {
            C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.lit, lit);
            C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.directionals, dirCount > 0);
            C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.locals, locCount > 0);
            skinCache.worldBools = worldBools;
            skinCache.worldBoolsValid = true;
            uniformCount++;
        }
        if (lit) {
            if (!skinCache.surfaceValid ||
                memcmp(&skinCache.surfaceAmbient, &mesh.surfaceAmbient, sizeof(float)) != 0 ||
                memcmp(&skinCache.surfaceDiffuse, &mesh.surfaceDiffuse, sizeof(float)) != 0) {
                C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.surface, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f,
                              0.0f);
                skinCache.surfaceAmbient = mesh.surfaceAmbient;
                skinCache.surfaceDiffuse = mesh.surfaceDiffuse;
                skinCache.surfaceValid = true;
                uniformCount++;
            }
            if (!skinCache.lightsValid || skinCache.lightsSerial != mainContext.currentLightsSerial ||
                skinCache.viewSerial != mainContext.viewSerial) {
                C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.ambient, lights.ambient.red, lights.ambient.green,
                              lights.ambient.blue, 0.0f);
                uniformCount++;
                if (dirCount > 0) {
                    C3D_FVec directions[PORT_SKIN_MAX_DIRECTIONALS];
                    C3D_FVec colors[PORT_SKIN_MAX_DIRECTIONALS];
                    for (int i = 0; i < dirCount; i++) {
                        const RwV3d &d = lights.direction[i];
                        float lx = mainContext.view.rotation[0][0] * d.x + mainContext.view.rotation[0][1] * d.y +
                                   mainContext.view.rotation[0][2] * d.z;
                        float ly = mainContext.view.rotation[1][0] * d.x + mainContext.view.rotation[1][1] * d.y +
                                   mainContext.view.rotation[1][2] * d.z;
                        float lz = mainContext.view.rotation[2][0] * d.x + mainContext.view.rotation[2][1] * d.y +
                                   mainContext.view.rotation[2][2] * d.z;
                        float len = sqrtf(lx * lx + ly * ly + lz * lz);
                        if (len > 1e-6f) {
                            lx /= len;
                            ly /= len;
                            lz /= len;
                        }
                        directions[i] = FVec4_New(lx, ly, lz, 0.0f);
                        colors[i] = FVec4_New(lights.color[i].red, lights.color[i].green, lights.color[i].blue, 0.0f);
                    }
                    memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.lightDirection, dirCount), directions,
                           (size_t)dirCount * sizeof(C3D_FVec));
                    memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.lightColor, dirCount), colors,
                           (size_t)dirCount * sizeof(C3D_FVec));
                    C3D_IVUnifSet(GPU_VERTEX_SHADER, skinUniforms.lightLoop, dirCount - 1, 0, 1, 0);
                    uniformCount += (unsigned)(2 * dirCount + 1);
                }
                if (locCount > 0) {
                    C3D_FVec positions[PORT_MAX_LOCALS];
                    C3D_FVec localDirections[PORT_MAX_LOCALS];
                    C3D_FVec localColors[PORT_MAX_LOCALS];
                    for (int i = 0; i < locCount; i++) {
                        positions[i] = FVec4_New(lights.local[i].position[0], lights.local[i].position[1],
                                                 lights.local[i].position[2], lights.local[i].position[3]);
                        localDirections[i] = FVec4_New(lights.local[i].direction[0], lights.local[i].direction[1],
                                                       lights.local[i].direction[2], lights.local[i].direction[3]);
                        localColors[i] = FVec4_New(lights.local[i].color[0], lights.local[i].color[1],
                                                   lights.local[i].color[2], lights.local[i].color[3]);
                    }
                    memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.localPosition, locCount), positions,
                           (size_t)locCount * sizeof(C3D_FVec));
                    memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.localDirection, locCount), localDirections,
                           (size_t)locCount * sizeof(C3D_FVec));
                    memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.localColor, locCount), localColors,
                           (size_t)locCount * sizeof(C3D_FVec));
                    C3D_IVUnifSet(GPU_VERTEX_SHADER, skinUniforms.localLoop, locCount - 1, 0, 1, 0);
                    uniformCount += (unsigned)(3 * locCount + 1);
                }
                skinCache.lightsSerial = mainContext.currentLightsSerial;
                skinCache.viewSerial = mainContext.viewSerial;
                skinCache.lightsValid = true;
            }
        }
    }
    if (mesh.boneRows && mesh.boneCount > 0) {
        int clamped = mesh.boneCount < PORT_SKIN_MAX_PALETTE_BONES ? mesh.boneCount : PORT_SKIN_MAX_PALETTE_BONES;
        int rows = clamped * 3;
        size_t bytes = (size_t)rows * sizeof(C3D_FVec);
        uint32_t boneGen = mesh.boneGen ? mesh.boneGen : PortSkinBatchBonesGen();
        if (!skinCache.bonePaletteValid || skinCache.boneCount != clamped ||
            skinCache.boneRowsPtr != mesh.boneRows || skinCache.boneGen != boneGen) {
            memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.boneMatrices, rows), mesh.boneRows, bytes);
            skinCache.boneRowsPtr = mesh.boneRows;
            skinCache.boneGen = boneGen;
            skinCache.boneCount = clamped;
            skinCache.bonePaletteValid = true;
            uniformCount += (unsigned)rows;
        }
    }
    if (mainContext.main && uniformCount > 0)
        PortCountersUniforms(uniformCount);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_UNIFORMS, stage);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_PASS, stage);

    if (mainContext.native.vertexLayout != VERTEX_LAYOUT_SKIN) {
        SetSkinAttributes();
        mainContext.native.vertexLayout = VERTEX_LAYOUT_SKIN;
        mainContext.native.bufferValid = false;
    }
    if (!mainContext.native.bufferValid || mainContext.native.vertexBuffer != mesh.vertices) {
        C3D_BufInfo *buffers = C3D_GetBufInfo();
        BufInfo_Init(buffers);
        BufInfo_Add(buffers, mesh.vertices, sizeof(PortSkinGpuVertex), 5, 0x43210);
        mainContext.native.vertexBuffer = mesh.vertices;
        mainContext.native.bufferValid = true;
        mainContext.direct.bufferValid = false;
        if (mainContext.main)
            PortCountersChange(PORT_CHANGE_BUFFER);
    }

    mainContext.submitted.primitive = GPU_TRIANGLES;
    mainContext.submitted.indices = mesh.numIndices;
    mainContext.submitted.repeats = 1;
    for (int eye = 0; eye < mainContext.view.eyes; eye++) {
        if (mainContext.view.eyes > 1) {
            C3D_FrameDrawOn(mainContext.view.target[eye]);
            RecordHardwareScissorReset(mainContext);
            ApplyViewSide();
            topBound = false;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &mainContext.view.projection[eye]);
        }
        C3D_DrawElements(GPU_TRIANGLES, (int)mesh.numIndices, C3D_UNSIGNED_SHORT, mesh.indices);
    }

    // Invalidate cached world uniforms without resetting the active skin shader cache
    if (mainContext.worldUniformsCached)
        InvalidateWorldUniformCache(mainContext);
    mainContext.objectValid = false;
    mainContext.passUniforms = true;

    if (timing) {
        PortCountersStage(PORT_STAGE_SUBMIT, stage);
        PortCountersDrawCommands(*mainContext.writer.buffer + commandStart,
                                 PortGpuWords(mainContext.writer) - commandStart);
    }
    mainContext.frameStats.draws++;
    mainContext.frameStats.vertices += mesh.numVertices;
    mainContext.frameStats.indices += mesh.numIndices;
    if (mainContext.main)
        PortCountersDraw(GPU_TRIANGLES, mesh.numIndices, mesh.numVertices, false);
    NoteDraw(mainContext, GPU_TRIANGLES, mesh.numIndices, mesh.indices);
    return true;
}

void PortRenderRejectMesh(const char *reason)
{
    if (!mainContext.frameStats.rejected && !mainContext.sceneTotals.rejected)
        PortDiagFailure(reason, NULL, 0);
    mainContext.frameStats.rejected++;
}

void *PortRenderTransientAlloc(size_t bytes, size_t keep)
{
    // 16-byte steps keep attributes aligned
    size_t aligned = (bytes + 15) & ~(size_t)15;
    size_t room = transientBytes - transientUsed;
    if (!transientBuffer || !frameActive || keep > room || aligned > room - keep)
        return NULL;
    void *memory = transientBuffer + transientUsed;
    transientUsed += aligned;
    if (transientUsed > transientPeak)
        transientPeak = transientUsed;
    return memory;
}

void PortRenderGeometryAlloc(size_t bytes)
{
    geometryBytes += bytes;
    if (geometryBytes > geometryPeak)
        geometryPeak = geometryBytes;
    if (bytes > largestMesh)
        largestMesh = bytes;
    frameMeshBytes += bytes;
    if (frameMeshBytes > frameMeshPeak)
        frameMeshPeak = frameMeshBytes;
}

void PortRenderGeometryFree(size_t bytes)
{
    geometryBytes -= bytes;
}

namespace {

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

C3D_RenderTarget *ActiveTopTarget()
{
    return postActiveTarget ? postActiveTarget : topTarget;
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
    mainContext.direct.drawn = false;
    PortSkinJobsJoinDrawn();
    FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
    parts.flushed = transientUsed;
    PortGpuFrameFlush();
    EnsureGxQueueRoom(4);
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
    // Force texture cache clear and rebind target on next draw
    mainContext.native.textureValid = false;
    topBound = false;
    u64 elapsed = svcGetSystemTick() - startTick;
    mainContext.frameStats.cameraCopies++;
    mainContext.frameStats.cameraCopyUs += (unsigned)(elapsed / (SYSCLOCK_ARM11 / 1000000));
    return TRUE;
}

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

void EnsureGxQueueRoom(int margin)
{
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + margin > queue->maxEntries)
        DrainGxQueueNow();
}

namespace {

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
    EnsureGxQueueRoom((int)rec.count + 8);
    if (clearAll)
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clearColor, 0);
    if (rec.count > 0) {
        BindStereoTargetPrefix(target, stereoX, stereoY, true);
        for (unsigned i = 0; i < rec.count; i++) {
            EnsureGxQueueRoom(2);
            GX_ProcessCommandList((u32 *)rec.slices[i].cmdPtr, (u32)(rec.slices[i].words * sizeof(u32)),
                                  GX_CMDLIST_FLUSH);
        }
        __C3D_Context.flags |= BIT(1);
    } else {
        C3D_FrameDrawOn(target);
        ApplyViewSide();
    }
    stereoReplaying = false;
}

}  // namespace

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
        prevFrameEndMs = (float)((double)frameEndTicks * 1000.0 / (double)SYSCLOCK_ARM11);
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
        ReportCommandBuffer(mainContext);
    }
    return TRUE;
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
        lastCompletedFrameMs =
            Port3dsStereoCompletedFrameMs(prevFrameActiveCpuMs, gpuWaitMs, prevFrameEndMs, lastGpuDrawMs);
        hasCompletedFrameTiming = true;
    }
    prevPaceExitTick = paceExitTick;
    firstGpuSubmitTick = 0;
    PortCountersFrameBegin(start, synced, PortCountersNow(), lastGpuDrawMs);
    PortGpuReleaseFrameBegin();
    frameSerial++;
    if (!C3D_FrameBegin(0))
        return false;
    // Queue VRAM texture promotions right after C3D_FrameBegin so DMA copies run before draws.
    PromoteVramGameTextures();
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
        BindStereoTargetPrefix(target, sx, sy, true);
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

struct NativeTextureHeader {
    RwUInt32 id;
    RwUInt32 filterAndAddress;
    RwChar name[32];
    RwChar mask[32];
    RwInt32 format;
    RwUInt32 d3dFormat;
    RwUInt16 width;
    RwUInt16 height;
    RwUInt8 depth;
    RwUInt8 numMipLevels;
    RwUInt8 type;
    RwUInt8 flags;
};

bool NativeHasAlpha(const NativeTextureHeader &header)
{
    if (header.d3dFormat == D3DFMT_A8R8G8B8 || header.d3dFormat == D3DFMT_DXT3 ||
        header.d3dFormat == D3DFMT_DXT5 || header.d3dFormat == D3DFMT_A1R5G5B5 ||
        header.d3dFormat == D3DFMT_A4R4G4B4)
        return true;
    return (header.flags & 1) != 0;
}

bool degradedLogged;

RwTexDictionary *NewestDictionaryCB(RwTexDictionary *dictionary, void *out)
{
    *(RwTexDictionary **)out = dictionary;
    return NULL;
}

RwTexture *AnyTextureCB(RwTexture *, void *out)
{
    *(bool *)out = true;
    return NULL;
}

// Log at most one degraded-texture notice per texture dictionary:
// - an empty newest dictionary resets degradedLogged because incoming textures load into it
void NoteDictionaryTexture(const NativeTextureHeader &header, const RasterData *data)
{
    RwTexDictionary *dictionary = NULL;
    bool filled = false;
    RwTexDictionaryForAllTexDictionaries(NewestDictionaryCB, &dictionary);
    if (dictionary)
        RwTexDictionaryForAllTextures(dictionary, AnyTextureCB, &filled);
    if (!filled)
        degradedLogged = false;
    if (data->allocated || degradedLogged)
        return;
    degradedLogged = true;
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    char detail[112];
    snprintf(detail, sizeof(detail), "%s %ux%u; total %u textures, %lu KiB refused", header.name,
             (unsigned)header.width, (unsigned)header.height, usage.degradedTextures,
             (unsigned long)(usage.degradedBytes / 1024));
    PortDiagEvent("texture degraded", detail);
}

// Allocate a decoded texture raster, dropping top mip levels before degrading.
RwRaster *CreateDecodedRaster(RwUInt32 srcWidth, RwUInt32 srcHeight, RwUInt32 srcLevels, bool alpha, bool isRadar,
                              bool allowSkip, RwUInt32 *outSkip)
{
    *outSkip = 0;
    if (!allowSkip || srcWidth == 0 || srcHeight == 0) {
        return RwRasterCreate(srcWidth, srcHeight, 32,
                              rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                  (srcLevels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                  (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    }
    RwUInt32 initialSkip = PortDecodedTexInitialSkip(srcWidth, srcHeight, srcLevels, isRadar);
    RwUInt32 skip = initialSkip;
    for (;;) {
        uint32_t allocWidth = 0;
        uint32_t allocHeight = 0;
        PortDecodedTexShiftedDims(srcWidth, srcHeight, skip, &allocWidth, &allocHeight);
        uint32_t allocLevels = PortDecodedTexLevelCount(srcLevels, skip);
        uint32_t nextSkip = PortDecodedTexNextSkip(srcWidth, srcHeight, srcLevels, skip);
        pendingDecodedLevels = allocLevels;
        suppressTextureDegrade = nextSkip > 0;
        RwRaster *raster = RwRasterCreate((RwInt32)allocWidth, (RwInt32)allocHeight, 32,
                                          rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                              (allocLevels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                              (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
        pendingDecodedLevels = 0;
        suppressTextureDegrade = false;
        if (raster) {
            if (skip > initialSkip)
                decodedMipDropped++;
            else if (skip > 0)
                decodedMipSkipped++;
            *outSkip = skip;
            return raster;
        }
        if (nextSkip == 0)
            return NULL;
        skip = nextSkip;
    }
}

RwBool NativeTextureRead(void *streamIn, void *textureOut, RwInt32)
{
    RwStream *stream = (RwStream *)streamIn;
    RwUInt32 length, version;
    NativeTextureHeader header;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &length, &version) || length < sizeof(header))
        return FALSE;
    if (RwStreamRead(stream, &header, sizeof(header)) != sizeof(header))
        return FALSE;
    // Read pre-encoded ETC textures from cache when available, bypassing DXT/RGBA decoding
    int cached = PortTexCacheReadTexture(stream, length, &header, sizeof(header), (RwTexture **)textureOut);
    if (cached >= 0)
        return cached ? TRUE : FALSE;
    header.name[31] = header.mask[31] = '\0';
    bool alpha = NativeHasAlpha(header);
    RwUInt32 levels = header.numMipLevels ? header.numMipLevels : 1;
    bool mipFallback = !PortTexCacheIsActive();
    bool isRadar = mipFallback && TexCache::IsRadarTextureName(header.name);
    RwUInt32 skip = 0;
    RwRaster *raster = CreateDecodedRaster(header.width, header.height, levels, alpha, isRadar, mipFallback, &skip);
    if (!raster)
        return FALSE;
    RasterData *data = GetRasterData(raster);
    NoteDictionaryTexture(header, data);
    if (data && !data->allocated)
        PortTexCacheNoteUnrefillable();
    RwUInt32 width = header.width;
    RwUInt32 height = header.height;

    for (RwUInt32 level = 0; level < levels; level++) {
        RwUInt32 size;
        if (RwStreamRead(stream, &size, sizeof(size)) != sizeof(size) || size > MAX_TEXTURE_SOURCE_BYTES) {
            RwRasterDestroy(raster);
            return FALSE;
        }
        // Skip decoding and uploading mip levels outside the allocated GPU mip chain.
        if (level >= skip && (level - skip) < data->levels && size && data->allocated) {
            RwUInt32 dstLevel = level - skip;
            RwUInt8 *pixels = (RwUInt8 *)malloc(size);
            if (pixels)
                PortMemoryRasterAlloc(size);
            if (!pixels || RwStreamRead(stream, pixels, size) != size) {
                if (pixels) {
                    PortMemoryRasterFree(size);
                    free(pixels);
                }
                RwRasterDestroy(raster);
                return FALSE;
            }
            if (header.d3dFormat == D3DFMT_DXT1 || header.d3dFormat == D3DFMT_DXT3 ||
                header.d3dFormat == D3DFMT_DXT5) {
                UploadDXT(mainContext, data, dstLevel, pixels, width, height, header.d3dFormat);
            } else if (header.d3dFormat == D3DFMT_A8R8G8B8 || header.d3dFormat == D3DFMT_X8R8G8B8) {
                if (size < width * height * 4) {
                    PortMemoryRasterFree(size);
                    free(pixels);
                    RwRasterDestroy(raster);
                    return FALSE;
                }
                UploadRGBA(mainContext, data, dstLevel, pixels, width, height);
            } else {
                PortMemoryRasterFree(size);
                free(pixels);
                RwRasterDestroy(raster);
                return FALSE;
            }
            PortMemoryRasterFree(size);
            free(pixels);
        } else if (!RwStreamSkip(stream, size)) {
            RwRasterDestroy(raster);
            return FALSE;
        }
        if (width > 1)
            width >>= 1;
        if (height > 1)
            height >>= 1;
    }

    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        return FALSE;
    }
    header.name[31] = header.mask[31] = '\0';
    RwTextureSetName(texture, header.name);
    RwTextureSetMaskName(texture, header.mask);
    RwTextureSetFilterMode(texture, (RwTextureFilterMode)(header.filterAndAddress & 0xff));
    RwTextureSetAddressingU(texture, (RwTextureAddressMode)((header.filterAndAddress >> 8) & 0xf));
    RwTextureSetAddressingV(texture, (RwTextureAddressMode)((header.filterAndAddress >> 12) & 0xf));
    *(RwTexture **)textureOut = texture;
    return TRUE;
}

RwBool NativeTextureGetSize(void *sizeOut, void *, RwInt32)
{
    *(RwUInt32 *)sizeOut = 0;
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

RwBool PortRenderRegisterPlugins(void)
{
    rasterPluginOffset = RwRasterRegisterPlugin(sizeof(RasterData), rwID_DEVICEMODULE, NULL, NULL, NULL);
    return rasterPluginOffset >= 0;
}

void PortRenderLinearSnap(const char *label)
{
    char detail[192];
    size_t used = (size_t)snprintf(detail, sizeof(detail), "label=%s ", label);
    if (used < sizeof(detail))
        FormatLinear(detail + used, sizeof(detail) - used);
    PortDiagReport("renderer linear snap", detail);
}

static void UnrotateBgr8ToRgbx(const u8 *srcBgr, int srcFbW, int srcFbH, RwUInt8 *rgbxOut)
{
    bool wide = (srcFbH == DISPLAY_WIDTH * 2);
    for (int y = 0; y < DISPLAY_HEIGHT; y++) {
        int srcRow = srcFbW - 1 - y;
        RwUInt8 *dst = rgbxOut + (size_t)y * DISPLAY_WIDTH * 4;
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            if (wide) {
                const u8 *p0 = srcBgr + ((size_t)(x * 2) * (size_t)srcFbW + (size_t)srcRow) * 3;
                const u8 *p1 = srcBgr + ((size_t)(x * 2 + 1) * (size_t)srcFbW + (size_t)srcRow) * 3;
                dst[0] = (RwUInt8)(((unsigned)p0[2] + p1[2] + 1u) >> 1);
                dst[1] = (RwUInt8)(((unsigned)p0[1] + p1[1] + 1u) >> 1);
                dst[2] = (RwUInt8)(((unsigned)p0[0] + p1[0] + 1u) >> 1);
            } else {
                const u8 *p = srcBgr + ((size_t)x * (size_t)srcFbW + (size_t)srcRow) * 3;
                dst[0] = p[2];
                dst[1] = p[1];
                dst[2] = p[0];
            }
            dst[3] = 255;
            dst += 4;
        }
    }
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
            mainContext.direct.drawn = false;
            PortSkinJobsJoinDrawn();
            FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
            parts.flushed = transientUsed;
            PortGpuFrameFlush();
            EnsureGxQueueRoom(3);
            C3D_FrameSplit(GX_CMDLIST_FLUSH);
            u32 inDim = GX_BUFFER_DIM(topTargetWidth, topTargetHeight);
            u32 outDim = GX_BUFFER_DIM(outW, outH);
            GX_DisplayTransfer((u32 *)topTarget->frameBuf.colorBuf, inDim, (u32 *)linear, outDim,
                               PortTop2DTransferFlags(activeTop2DMode));
            DrainGxQueueNow();
            GSPGPU_InvalidateDataCache(linear, transferBytes);
            UnrotateBgr8ToRgbx(linear, outW, outH, rgbxOut);
            linearFree(linear);
            topBound = false;
            return true;
        }
    }
    if (!frameActive)
        DrainGxQueueNow();
    u16 fbW = 0, fbH = 0;
    u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fbW, &fbH);
    if (!fb || fbW != DISPLAY_HEIGHT || (fbH != DISPLAY_WIDTH && fbH != DISPLAY_WIDTH * 2) ||
        gfxGetScreenFormat(GFX_TOP) != GSP_BGR8_OES)
        return false;
    GSPGPU_InvalidateDataCache(fb, (size_t)fbW * fbH * 3);
    UnrotateBgr8ToRgbx(fb, fbW, fbH, rgbxOut);
    return true;
}

extern "C" RwDevice *_rwDeviceGetHandle(void)
{
    static RwDevice device = {
        1.0f, System, 0.0f, 1.0f, SetRenderState, GetRenderState, Im2DLine, Im2DTriangle,
        Im2DPrimitive, Im2DIndexedPrimitive, NULL, NULL, NULL, NULL,
    };
    return &device;
}

// Create an ETC1 or ETC1A4 raster for a cached texture:
// - preserves declared alpha in RenderWare format flags and degrades cleanly over budget
RwRaster *Port3dsCreateEtcRaster(const char *name, int width, int height, int levels, bool declaredAlpha,
                                 bool storedAlpha, void **storage, size_t *bytes)
{
    pendingEtcFormat = storedAlpha ? GPU_ETC1A4 : GPU_ETC1;
    RwRaster *raster = RwRasterCreate(width, height, 32,
                                      rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                          (levels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                          (declaredAlpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    pendingEtcFormat = -1;
    *storage = NULL;
    *bytes = 0;
    if (!raster)
        return NULL;
    RasterData *data = GetRasterData(raster);
    NativeTextureHeader note;
    memset(&note, 0, sizeof(note));
    strncpy(note.name, name, sizeof(note.name) - 1);
    note.width = (RwUInt16)width;
    note.height = (RwUInt16)height;
    NoteDictionaryTexture(note, data);
    if (data->allocated && data->levels == (RwUInt32)levels) {
        *storage = data->texture.data;
        *bytes = data->gpuBytes;
    } else if (data->allocated) {
        RwRasterDestroy(raster);
        return NULL;
    }
    return raster;
}

void Port3dsEtcRasterLoaded(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    if (!data || !data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    if (data->vram)
        return;
    FlushForGpu(data->texture.data, data->gpuBytes);
    TextureContentsChanged(mainContext, data);
}

void PortRenderSetRasterRefillSlot(RwRaster *raster, int32_t slot)
{
    RasterData *data = FindRasterData(raster);
    if (data)
        data->refillSlot = slot;
}

uint32_t PortRenderSubstitutedNow()
{
    return substitutedNow;
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderRefuseEtcForMs(uint32_t durationMs)
{
    if (!durationMs) {
        refuseEtcUntilTick = 0;
        return;
    }
    refuseEtcUntilTick = svcGetSystemTick() + ((u64)durationMs * SYSCLOCK_ARM11) / 1000ULL;
}

void PortRenderSetRefuseEtcAfterWarpMs(uint32_t durationMs)
{
    refuseEtcWarpMs = durationMs;
}

void PortRenderNotifyWarp()
{
    if (refuseEtcWarpMs)
        PortRenderRefuseEtcForMs(refuseEtcWarpMs);
}

bool PortRenderRefusingEtc()
{
    return refuseEtcUntilTick != 0 && svcGetSystemTick() < refuseEtcUntilTick;
}
#else
bool PortRenderRefusingEtc()
{
    return false;
}
#endif

bool Port3dsRefillEtcRaster(RwRaster *raster, int width, int height, int levels, bool alpha, bool etc1a4,
                            const void *payload, size_t payloadBytes)
{
    if (!graphicsOpen || frameActive || !raster || !payload || !payloadBytes)
        return false;
    RasterData *data = FindRasterData(raster);
    if (!data || data->allocated || !data->substituted || data->vram || data->cameraCopy ||
        data->offscreenTarget || raster->cpPixels)
        return false;
    if (raster->width != width || raster->height != height || levels <= 0 || data->levels != (RwUInt32)levels)
        return false;
    RwUInt32 texWidth = PowerOfTwo((RwUInt32)width);
    RwUInt32 texHeight = PowerOfTwo((RwUInt32)height);
    if (width <= 0 || height <= 0 || texWidth > MAX_TEXTURE_SIZE || texHeight > MAX_TEXTURE_SIZE ||
        (texWidth != (RwUInt32)width && width > 8) || (texHeight != (RwUInt32)height && height > 8))
        return false;
    int maxLevel = C3D_TexCalcMaxLevel(texWidth, texHeight);
    if (maxLevel < 0)
        maxLevel = 0;
    if (levels - 1 < maxLevel)
        maxLevel = levels - 1;
    if (maxLevel + 1 != levels)
        return false;
    GPU_TEXCOLOR gpuFormat = etc1a4 ? GPU_ETC1A4 : GPU_ETC1;
    size_t level0 = gpuFormat == GPU_ETC1A4 ? (size_t)texWidth * texHeight : ((size_t)texWidth * texHeight) / 2;
    if (C3D_TexCalcTotalSize(level0, maxLevel) != payloadBytes)
        return false;
    if (PortMemoryTexturePoolFree() < GTASA_3DS_TEXTURE_POOL_RESERVE + payloadBytes)
        return false;
    if (!TexturePoolFits(payloadBytes + GTASA_3DS_TEXTURE_POOL_RESERVE))
        return false;
    C3D_Tex tex;
    memset(&tex, 0, sizeof(tex));
    C3D_TexInitParams params = {(u16)texWidth, (u16)texHeight, (u8)maxLevel, gpuFormat, GPU_TEX_2D, false};
    bool created = C3D_TexInitWithParams(&tex, NULL, params);
    // Retry between frames after draining deferred frees to relieve linear fragmentation.
    if (!created && ReleaseDeferred())
        created = C3D_TexInitWithParams(&tex, NULL, params);
    if (!created) {
        PortMemoryLinearShortfall(payloadBytes);
        PortTexCacheNotePressure();
        return false;
    }
    if (!tex.data || C3D_TexCalcTotalSize(tex.size, tex.maxLevel) < payloadBytes) {
        C3D_TexDelete(&tex);
        return false;
    }
    memcpy(tex.data, payload, payloadBytes);
    data->texture = tex;
    data->allocated = true;
    data->substituted = false;
    data->refillSlot = -1;
    data->gpuBytes = payloadBytes;
    data->levels = (RwUInt32)levels;
    data->alpha = alpha;
    if (payloadBytes > largestTexture)
        largestTexture = payloadBytes;
    gpuTextureBytes += payloadBytes;
    PortMemoryTextureAlloc(payloadBytes, false);
    substitutedNow--;
    PortMemoryTextureSubstituted(-1);
    C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&data->texture, GPU_LINEAR);
    if (maxLevel > 0)
        C3D_TexSetLodBias(&data->texture, -0.5f);
    SyncRasterTexCache(data);
    FlushForGpu(data->texture.data, payloadBytes);
    TextureContentsChanged(mainContext, data);
    return true;
}

static void DownsampleMipLevel(const RwUInt8 *source, RwUInt32 width, RwUInt32 height, bool alpha, RwUInt8 *destination)
{
    RwUInt32 outWidth = width >> 1;
    RwUInt32 outHeight = height >> 1;
    for (RwUInt32 y = 0; y < outHeight; y++) {
        for (RwUInt32 x = 0; x < outWidth; x++) {
            const RwUInt8 *p0 = source + ((2 * y) * width + 2 * x) * 4;
            const RwUInt8 *p1 = p0 + 4;
            const RwUInt8 *p2 = p0 + width * 4;
            const RwUInt8 *p3 = p2 + 4;
            RwUInt8 *out = destination + (y * outWidth + x) * 4;
            RwUInt32 alphaSum = (RwUInt32)p0[3] + p1[3] + p2[3] + p3[3];
            for (int c = 0; c < 3; c++) {
                if (alpha && alphaSum) {
                    RwUInt32 sum = (RwUInt32)p0[c] * p0[3] + (RwUInt32)p1[c] * p1[3] +
                                   (RwUInt32)p2[c] * p2[3] + (RwUInt32)p3[c] * p3[3];
                    out[c] = (RwUInt8)((sum + alphaSum / 2) / alphaSum);
                } else {
                    out[c] = (RwUInt8)(((RwUInt32)p0[c] + p1[c] + p2[c] + p3[c] + 2) / 4);
                }
            }
            out[3] = (RwUInt8)((alphaSum + 2) / 4);
        }
    }
}

void Port3dsPushRgba8Textures(bool enable)
{
    if (enable)
        rgba8TextureDepth++;
    else if (rgba8TextureDepth > 0)
        rgba8TextureDepth--;
}

void Port3dsGenerateMipmaps(RwRaster *raster)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (data && data->allocated && data->vram && data->vramGameTex)
        DemoteVramGameTexture(data, false, false);
    if (!data || !data->allocated || data->vram || data->cameraCopy)
        return;
    GPU_TEXCOLOR fmt = (GPU_TEXCOLOR)data->texture.fmt;
    if (fmt != GPU_RGBA8 && fmt != GPU_RGB565 && fmt != GPU_RGBA4)
        return;
    RwUInt32 width = data->texture.width;
    RwUInt32 height = data->texture.height;
    int maxLevel = C3D_TexCalcMaxLevel(width, height);
    if (maxLevel <= 0)
        return;
    RwUInt8 *bufA = (RwUInt8 *)malloc((size_t)width * height * 4);
    RwUInt8 *bufB = (RwUInt8 *)malloc((size_t)(width >> 1) * (height >> 1) * 4);
    if (!bufA || !bufB) {
        free(bufA);
        free(bufB);
        return;
    }
    ReadbackRGBA(data, 0, bufA, width, height);
    bool reallocated = false;
    if (data->levels != (RwUInt32)maxLevel + 1) {
        size_t bpp = fmt == GPU_RGBA8 ? 4 : 2;
        size_t newBytes = C3D_TexCalcTotalSize((size_t)width * height * bpp, maxLevel);
        if (!TexturePoolFits(newBytes)) {
            free(bufA);
            free(bufB);
            return;
        }
        C3D_Tex newTex;
        C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel, fmt, GPU_TEX_2D, false};
        bool created = C3D_TexInitWithParams(&newTex, NULL, params);
        if (!created && !frameActive && ReleaseDeferred())
            created = C3D_TexInitWithParams(&newTex, NULL, params);
        if (!created) {
            free(bufA);
            free(bufB);
            return;
        }
        if (farVerify.listPending)
            CollectFarList();
        ForgetBoundRaster(mainContext, raster, data);
        ReleaseTextureStorage(data->texture.data, data->gpuBytes);
        data->texture = newTex;
        data->levels = (RwUInt32)maxLevel + 1;
        data->gpuBytes = newBytes;
        if (newBytes > largestTexture)
            largestTexture = newBytes;
        gpuTextureBytes += newBytes;
        PortMemoryTextureAlloc(newBytes, false);
        C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
        C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetFilterMipmap(&data->texture, GPU_LINEAR);
        SyncRasterTexCache(data);
        reallocated = true;
    }
    if (reallocated)
        UploadLevelNoFlush(data, 0, bufA, width, height);
    RwUInt8 *src = bufA;
    RwUInt8 *dst = bufB;
    RwUInt32 curW = width;
    RwUInt32 curH = height;
    for (int level = 1; level <= maxLevel; level++) {
        DownsampleMipLevel(src, curW, curH, data->alpha, dst);
        curW >>= 1;
        curH >>= 1;
        UploadLevelNoFlush(data, (RwUInt32)level, dst, curW, curH);
        RwUInt8 *tmp = src;
        src = dst;
        dst = tmp;
    }
    free(bufA);
    free(bufB);
    C3D_TexSetLodBias(&data->texture, -0.5f);
    FlushForGpu(data->texture.data, data->gpuBytes);
    TextureContentsChanged(mainContext, data);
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
    InvalidateStereoDrawState();
    topBound = true;
    stereoPhase = STEREO_PHASE_2D;
    stereo2dSlices.active = true;
    stereoReplayTicks += PortCountersNow() - replayStart;
}

namespace {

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

    static const float offsets[5] = {0.0f, 1.3846154f, -1.3846154f, 3.2307692f, -3.2307692f};
    static const float weights[5] = {0.2270270f, 0.3162162f, 0.3162162f, 0.0702703f, 0.0702703f};

    // Pass 2: horizontal blur along V axis (64x128)
    C3D_FrameDrawOn(bloomTargets[1]);
    C3D_TexBind(0, &bloomTex[0]);
    for (int tap = 0; tap < 5; tap++) {
        if (tap == 0)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        else if (tap == 1)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ONE);
        float dv = offsets[tap] / (float)BLOOM_HEIGHT;
        float w = weights[tap];
        DrawBloomQuad(1.0f, 1.0f + dv, 1.0f, dv, 0.0f, 1.0f + dv, 0.0f, dv, w, w, w, 1.0f);
    }

    EnsureGxQueueRoom(5);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    // Pass 3: vertical blur along U axis (64x128)
    C3D_FrameDrawOn(bloomTargets[0]);
    C3D_TexBind(0, &bloomTex[1]);
    for (int tap = 0; tap < 5; tap++) {
        if (tap == 0)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        else if (tap == 1)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ONE);
        float du = offsets[tap] / (float)BLOOM_WIDTH;
        float w = weights[tap];
        DrawBloomQuad(1.0f + du, 1.0f, 1.0f + du, 0.0f, du, 1.0f, du, 0.0f, w, w, w, 1.0f);
    }

    EnsureGxQueueRoom(dualComposite ? 5 : 4);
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
    DrainGxQueueNow();
    WaitPresentLatched();
    for (int i = 0; i < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_BOTTOM); i++)
        gspWaitForVBlank1();
    if (isHomeSuspend && gfxIsWide()) {
        // Switch wide output back to 400x240 before HOME capture imports display info.
        wideSuspended = true;
        gfxSetWide(false);
        u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
        if (fb) {
            const u32 fbBytes = (u32)(DISPLAY_WIDTH * DISPLAY_HEIGHT * 3);
            memset(fb, 0, fbBytes);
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
        if (!frameActive && activeTop2DMode == PORT_TOP_2D_WIDE_800 && !gfxIsWide())
            ApplyStereoModeBeforeFrame();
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
