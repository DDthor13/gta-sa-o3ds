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

#include <map>

#include "platform/platform.h"
#include "camera_copy_3ds.h"
#include "command_parts_3ds.h"
#include "counters_3ds.h"
#include "ctru_abi_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "draw_passes_3ds.h"
#include "dxt_3ds.h"
#include "far_records_3ds.h"
#include "fx_fill_3ds.h"
#include "gamma_3ds.h"
#include "gpu_release_3ds.h"
#include "gpu_writer_3ds.h"
#include "im2d_prim_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "raster_texels_3ds.h"
#include "render_3ds.h"
#include "render_stage_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_palette_3ds.h"
// task-55: stereoscopic 3D slider state and hysteresis
#include "stereo_state_3ds.h"
#include "stream_counters_3ds.h"
#include "texcache_reader_3ds.h"
#include "vertex_path_3ds.h"
#include "vfx_settings_3ds.h"
#include "view_aspect_3ds.h"
#include "world_layout_3ds.h"
#include "visibility_3ds.h"

extern "C" {
// task-6.16: superseded
// #include "im2d_shbin.h"
#include "shaders_shbin.h"
#include "skin_shaders_shbin.h"
RwDevice *_rwDeviceGetHandle(void);
// citro3d internal: waits for submitted GPU work
void C3Di_RenderQueueWaitDone(void);
// citro3d internal: pending state to commands
void C3Di_UpdateContext(void);
Result __real_GX_ProcessCommandList(u32 *buffer, u32 size, u8 flags);
}

// task-6.46: citro3d 1.7.1 context head
// - source/internal.h, C3D_Context's first fields
// - C3D_DrawElements sets flags BIT(1) at 0x20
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

const int DISPLAY_WIDTH = 400;
const int DISPLAY_HEIGHT = 240;
const int MAX_VERTICES = 1536;
const int MAX_INDICES = 4096;
const int MAX_TEXTURE_SIZE = 1024;
const RwUInt32 TOP_TARGET_BYTES = 240 * 400 * 8;
// task-55: shared-depth RGBA8 right-eye colour buffer (375 KiB)
const RwUInt32 TOP_TARGET_RIGHT_BYTES = 240 * 400 * 4;
// task-62: 64x128 ping-pong RGBA8 bloom targets (32 KiB each)
const int BLOOM_WIDTH = 64;
const int BLOOM_HEIGHT = 128;
const RwUInt32 BLOOM_TARGET_BYTES = BLOOM_WIDTH * BLOOM_HEIGHT * 4;
// Reference renderer size: 2 MiB
const size_t GX_COMMAND_BUFFER_BYTES = C3D_DEFAULT_CMDBUF_SIZE * 8;
// Three immediate attributes, four words each
const u32 GX_WORDS_PER_VERTEX = 12;
// State updates and frame-end commands
const u32 GX_RESERVED_WORDS = 1024;
const unsigned GX_REPORT_INTERVAL = 512;
// World draw: state, uniforms and DrawElements
const u32 GX_WORDS_PER_WORLD_DRAW = 512;
// task-6.29: superseded frame-count interval
// const unsigned SCENE_REPORT_INTERVAL = 64;
// Scene counters are reported this often
const u64 SCENE_REPORT_TICKS = 10ULL * SYSCLOCK_ARM11;
// task-6.53: superseded, Im3D alone
// const size_t TRANSIENT_BYTES = 1024 * 1024;
// task-8.55: superseded, dense grass drew plants alone
// const size_t TRANSIENT_BYTES = 2 * 1024 * 1024;
// Per-frame Im3D and grass vertices and indices
// - 3.5 MiB: every plant of the woods batched
const size_t TRANSIENT_BYTES = 7 * 512 * 1024;
// Linear fog amount ramp on texture unit 1
const RwUInt32 FOG_RAMP_WIDTH = 128;
const RwUInt32 FOG_RAMP_HEIGHT = 8;
// Shader binary entries, in assembly order
const int DVLE_IM2D = 0;
const int DVLE_WORLD = 1;
// task-6.78: kept grass, the world outputs plus bend
const int DVLE_GRASS = 2;
// task-6.97: the world before wheel sets
const int DVLE_WORLD_APART = 3;
// task-6.100: the shortest world program
const int DVLE_WORLD_SHORT = 4;
// task-61: per-fragment ped lighting shader
const int DVLE_PED = 5;
// task-64: dedicated skin_shaders.shbin entries and limits
const int DVLE_SKIN_WORLD = 0;
const int DVLE_SKIN_PED = 1;
const int PORT_SKIN_MAX_DIRECTIONALS = 5;
const int VERTEX_LAYOUT_SKIN = -1;
const RwUInt32 WHITE_TEXTURE_SIZE = 8;
// task-6.28: superseded, the limit follows the heap split
// const size_t MAX_GPU_TEXTURE_BYTES = GTASA_3DS_TEXTURE_BUDGET;
const size_t MAX_LOCKED_TEXTURE_BYTES = GTASA_3DS_LOCKED_TEXTURE_BUDGET;
const size_t MAX_TEXTURE_SOURCE_BYTES = GTASA_3DS_TEXTURE_CONVERSION_BUDGET;
// Deferred bytes held between frames before waiting
const size_t MAX_DEFERRED_RELEASE_BYTES = 2 * 1024 * 1024;
// task-6.32: frame cap, top-screen blanks per frame
// - 2 blanks of the 60 Hz top screen: 30 per second
// - RsGlobal.maxFPS, PC's limiter rate
const u32 FRAME_VBLANKS = 2;
// task-6.108: blanks per frame now
// - 1 for the title: the PC's 60 Hz fades
u32 frameVBlanks = FRAME_VBLANKS;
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

struct RasterData {
    C3D_Tex texture;
    RwUInt8 *pixels;
    RwUInt8 *palette;
    RwUInt32 levels;
    RwUInt32 lockedLevel;
    RwUInt32 gpuBytes;
    RwUInt32 lockAccess;
    size_t pixelBytes;
    bool allocated;
    bool alpha;
    // task-6.22: VRAM-backed camera-raster copy state
    bool vram;
    bool cameraCopy;
    bool cameraCleared;
    PortCameraCopyLayout copyLayout;
    // task-62: lazy offscreen VRAM render target for shadow cameras
    C3D_RenderTarget *offscreenTarget;
    RwUInt32 offscreenBytes;
    bool offscreenEligible;
    bool offscreenDepth;

    RasterData()
        : pixels(NULL), palette(NULL), levels(1), lockedLevel(0), gpuBytes(0), lockAccess(0), pixelBytes(0),
          allocated(false), alpha(false), vram(false), cameraCopy(false), cameraCleared(false),
          offscreenTarget(NULL), offscreenBytes(0), offscreenEligible(false), offscreenDepth(false)
    {
        memset(&texture, 0, sizeof(texture));
        memset(&copyLayout, 0, sizeof(copyLayout));
    }
};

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
    // task-60: D3DRS_COLORWRITEENABLE channel mask (GPU_WRITE_*)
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
struct NativeState {
    C3D_Tex *texture;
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
    // task-6.60: citro3d world attribute layout
    int vertexLayout;
    RwUInt32 fogColor;
    bool fog;
    bool opaqueTex;
    bool alphaTest;
    bool depthTest;
    bool stencil;
    bool textureValid;
    bool cullValid;
    bool bufferValid;
    bool fixedValid;
    bool blendValid;
    bool alphaValid;
    bool depthValid;
    bool stencilValid;
    // task-54: squeezed frontend Im2D scissor state
    bool scissorSqueezed;
    bool scissorValid;
};

enum ShaderProgram {
    PROGRAM_NONE,
    PROGRAM_IM2D,
    PROGRAM_WORLD,
    // task-6.78: world inputs and outputs, bent
    PROGRAM_GRASS,
    // task-61: per-fragment ped lighting shader
    PROGRAM_PED,
    // task-64: dedicated 4-weight GPU skinning shaders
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
    // task-60: view window and near plane for Im3D lines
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
    // task-62: active backed offscreen shadow render target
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
    // task-6.24: car pipeline terms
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
    // task-6.60: packed UV scale and offset
    int uvTransform;
    // task-55: stereoscopic off-axis shift
    int stereoParams;
};

// task-64: skin_shaders.shbin shared uniform locations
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
    // task-6.22: camera-raster copies and CPU time (us)
    unsigned cameraCopies;
    unsigned cameraCopyUs;
    unsigned locals;
    unsigned localsDropped;
    unsigned directionalsDropped;
};
// task-6.22: camera-raster GPU copy enabled by default
bool cameraCopyEnabled = true;
// task-6.126: the main context's last direct frame
struct ComponentStats {
    unsigned fourDraws;
    unsigned fourVertices;
    unsigned fiveDraws;
    unsigned fiveVertices;
};

std::map<RwRaster *, RasterData> rasterData;
// task-6.110: owned rasters' data by pointer hash
// - direct-mapped in front of rasterData
// - map nodes stay put until erased
// - a destroy or the shutdown clears its slot
const unsigned RASTER_SLOT_BITS = 10;
struct RasterSlot {
    RwRaster *raster;
    RasterData *data;
};
RasterSlot rasterSlots[1u << RASTER_SLOT_BITS];
size_t gpuTextureBytes;
size_t lockedTextureBytes;
C3D_RenderTarget *topTarget;
// task-55: shared-depth right-eye render target
C3D_RenderTarget *topTargetRight;
// task-55: live stereoscopic slider and menu toggle state
PortStereoState stereoState;
int im2dStereoUniform = -1;
DVLB_s *im2dDvlb;
shaderProgram_s im2dProgram;
shaderProgram_s worldProgram;
// task-6.78: kept grass; ready when the entry loads
shaderProgram_s grassProgram;
bool grassProgramReady;
int grassBendUniform = -1;
// task-6.83: wheels 1-6 of a set, after normalMatrix
// - not marked: written before each set draw
// - no program's constants share their registers
int wheelRowsUniform = -1;
// task-6.97: earlier world program, chosen at start
bool worldApartRequested;
// task-6.100: world programs a script picks
// - by WorldVariant; ready when the entry loads
shaderProgram_s worldApartProgram;
shaderProgram_s worldShortProgram;
bool worldVariantReady[3];
// task-61: per-fragment ped lighting program and PICA200 light environment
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
// task-64: dedicated GPU skinning shader binary and programs
DVLB_s *skinDvlb;
shaderProgram_s skinWorldProgram;
shaderProgram_s skinPedProgram;
bool skinWorldProgramReady;
bool skinPedProgramReady;
SkinUniforms skinUniforms;
WorldUniforms worldUniforms;
C3D_Tex fogRamp;
// task-6.33: last world uniform values set
// - an equal value is skipped: citro3d holds it
// - cleared with native state and on program change
struct UniformCache {
    C3D_FVec material;
    C3D_FVec surface;
    C3D_FVec shading;
    PortWorldLights lights;
    u16 bools;
    // task-6.70: car pass terms
    C3D_FVec envU;
    C3D_FVec envV;
    C3D_FVec envW;
    C3D_FVec specularDirection;
    C3D_FVec specularHalf;
    C3D_FVec specularColor;
    // task-6.60: packed UV transform
    C3D_FVec uvTransform;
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
};
unsigned sceneFrames;
u64 sceneStartTick;
size_t geometryBytes;
size_t geometryPeak;
RwUInt8 *transientBuffer;
// task-6.78: smaller with kept grass
size_t transientBytes = TRANSIENT_BYTES;
// task-6.78: frames begun, for kept grass reuse
RwUInt32 frameSerial;
size_t transientUsed;
size_t transientPeak;
C3D_Mtx im2dProjection;
float im2dProjectionLeft = 0.0f;
float im2dProjectionRight = DISPLAY_WIDTH;
// task-62: offscreen ortho tracking and lazy bloom targets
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
bool graphicsOpen;
bool frameActive;
// task-6.71: this frame draws on topTarget
bool topBound;
unsigned presentedFrames;
// task-54: rolling FPS over 250 ms window
u64 fpsWindowStart;
unsigned fpsWindowFrames;
float currentFps;
// task-6.32: blank count the next frame starts at
u32 nextFrameVBlank;
bool framePaced;
// task-6.50: blank time anchor, last pacing entry
// - a wake from the blank wait anchors blank times
// - top-screen blank period in system ticks
const u64 BLANK_TICKS = 4481136;
u64 paceEnteredTick;
u64 blankAnchorTick;
u32 blankAnchorCount;
bool blankAnchored;
unsigned releaseWaits;
// task-6.62: textures refused by linear memory
unsigned textureLinearFails;
// task-6.62: largest linear allocations, mesh bytes per frame
size_t largestMesh;
size_t largestTexture;
size_t frameMeshBytes;
size_t frameMeshPeak;
// task-6.62: refused mesh draws since start
unsigned long rejectedTotal;
// task-6.62: 2D draws the transient ring refused
unsigned long im2dRingRefused;
float commandPeak;
int projectionUniform;

// task-6.46: direct world draws
// - world draws write PICA registers themselves
// - citro3d keeps frames, targets, clears and Im2D
// - entry: C3Di_UpdateContext sends citro3d's pending state
// - exit: changed state goes back into citro3d's context
// - float uniforms also land in citro3d's copies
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
    // task-6.126: the GPU's world component layout
    // task-6.60: superseded
    // bool four;
    int layout;
    // task-8.65: component layout is known
    bool componentsValid;
    // Buffer registers hold the world layout
    bool bufferValid;
    const void *vertexBuffer;
    // task-6.112: buffer 0's stride, bytes
    u32 bufferStride;
    // Written at the next draw
    bool boolsPending;
    bool cachePending;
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
// task-6.46: draw-compare test frames
// - set: the coming frame's path and label
// - pending: the frame in flight, hashed next begin
struct CompareState {
    bool set;
    bool direct;
    int label;
    bool pending;
    bool pendingDirect;
    int pendingLabel;
};
CompareState compare;
// task-6.69: Im2D through buffers; the switch and this frame
bool im2dEnabled = true;
bool im2dBuffer = true;
// The compare alternates Im2D paths, not world ones
bool compareIm2D;
// task-6.99: the command list in parts
// - enabled: switch; frame: this frame's mode
// - flushed: ring bytes the parts flushed
// - firstTick: the first part's submission
struct CommandParts {
    bool enabled;
    bool frame;
    int count;
    unsigned nextDraws;
    size_t flushed;
    unsigned long long firstTick;
    bool clashLogged;
    // task-6.106: tail points: switch, frame, points sent
    bool tail;
    bool tailFrame;
    unsigned tailSent;
};
// task-6.106: superseded, no tail points
// CommandParts parts;
CommandParts parts = {false, false, 0, 0, 0, 0, false, true, false, 0};
// task-8.64: submitted command words by frame
struct CommandChecksum {
    bool enabled;
    unsigned frame;
    unsigned lists;
    u32 words;
    u32 sum;
    u32 parts[8];
};
CommandChecksum commandChecksum;
// The compare alternates parts, not world paths
bool compareParts;
// task-6.99: first part after these world draws
// - then one every step, at most the maximum
const unsigned PARTS_FIRST_DRAWS = 48;
const unsigned PARTS_STEP_DRAWS = 192;
const int PARTS_MAX = 6;
// GX queue entries kept free for the frame end
// - final list, display transfer, two spare
const int PARTS_QUEUE_RESERVE = 4;
// task-6.106: a tail part needs this many words
// - 4 KiB of commands, some 20 draws
const u32 PARTS_TAIL_MIN_WORDS = 1024;
// The frame-begin clear colour, RGBA
const u32 BEGIN_CLEAR_COLOUR = 0x000000ff;
// task-6.100: the GPU cost session's switches
// - passesOff: PortDrawPass bits turned off
// - viewSide: 3D view side, thousandths
// - fillScreens: blended screens over each frame
// - world: this frame's WorldVariant
// - unitOff: fog unit off for direct draws
struct GpuCostSwitches {
    unsigned passesOff;
    unsigned viewSide;
    int fillScreens;
    int worldWanted;
    int world;
    bool unitOff;
};
GpuCostSwitches gpuCost = {0, 1000, 0, 0, 0, false};
// task-6.100: the vprog step's values
enum WorldVariant { WORLD_START, WORLD_APART, WORLD_SHORT };
// The fill colour: white at alpha 16
const RwUInt32 FILL_COLOUR = 0x10ffffff;
// BufInfo_Init's base: buffer offsets count from it
const u32 BUFFER_BASE = 0x18000000;
// World buffer: stride 32, 5 attributes, loaders 0-4
const u32 WORLD_BUFFER_PERMUTATION = 0x43210;
const u32 WORLD_BUFFER_CONFIG = (sizeof(PortWorldVertex) << 16) | (5u << 28);
// task-6.112: the per-triangle session's switches
// - attributes: world attributes fetched, 1 to 5
// - fields: selected world fields, 0 follows attributes
// - pack: vertices copied at the fetched size
// - vram: copies in VRAM, else linear memory
// - indexBits: 8 where a draw's indices fit
// - lists: strips and fans copied as lists
// - cull: 0 as drawn, 1 back faces, 2 none
// - clip: every world vertex outside the view
// - percent: of each draw's indices drawn
// task-6.126: four: fixed normal where unused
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
// task-6.124: superseded
// const VertexPathSwitches VERTEX_PATH_START = {5, false, false, 16, false, 0, false, 100};
const VertexPathSwitches VERTEX_PATH_START = {5, 0, false, false, 16, false, 0, false, 100, true};
VertexPathSwitches vpath = VERTEX_PATH_START;
VertexPathSwitches vpathWanted = VERTEX_PATH_START;
// Bytes of the first n PortWorldVertex fields
const u32 FIELD_BYTES[6] = {0, 12, 16, 24, 28, 32};
// task-6.124: position always comes from the buffer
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
// task-6.112: copied world geometry for vpath steps
// - keyed by source address and index count
// - one bump arena, linear memory or VRAM
// - closed on a change, its figures logged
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
// task-6.112: direct draws' bytes while a setting holds
// - vertices: counted vertices of the draws
// - fetched: those times the fields' bytes
// - footprint: those times the buffer stride
// - indices: index bytes the GPU reads
// - logged per frame when a setting changes
struct PathFigures {
    unsigned frames;
    unsigned long long draws;
    unsigned long long vertices;
    unsigned long long fetched;
    unsigned long long footprint;
    unsigned long long indices;
    unsigned long long arenaDraws;
};
// task-6.112: what DrawDirect gave the GPU
struct DrawSubmitted {
    GPU_Primitive_t primitive;
    RwUInt32 indices;
    int repeats;
};
// task-8.65: resolved direct geometry inputs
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
    // task-6.126: four loaded components, fixed normal
    bool four;
    // task-6.60: world vertex layout
    int layout;
};
// task-6.27: PC colour filter as one multiply
// - PC: frame + copy*c1*a1 + copy*c2*a2
// - both quads read one copy: frame*(1 + k)
// - consecutive filter quads sum into k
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

// task-6.70: camera-space specular light
// - again after SetupView or a light change
struct PassLight {
    bool valid;
    unsigned view;
    RwV3d toLight;
    float direction[3];
    float half[3];
};
// First draw of each term, logged once
enum PassLog { PASS_LOG_NORMAL, PASS_LOG_UV, PASS_LOG_SPECULAR, PASS_LOG_MISSING, PASS_LOGS };

// task-8.64: one direct draw path's state
struct RenderContext {
    PortGpuWriter writer;
    float dayNightBalance;
    C3D_FVec *floatUniforms;
    u16 *boolUniforms;
    C3D_IVec *intUniforms;
    bool main;
    RenderState state;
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
    // task-6.60: cached packed model offset and scale
    float objectPosOffset[3];
    float objectPosScale[3];
    bool objectValid;
    RenderView view;
    unsigned viewSerial;
    u8 boundUnits;
    RwRaster *passRaster;
    RasterData *passRasterData;
    C3D_Tex *passTexture;
    PendingFilter colourFilter;
    DebugFilter debugFilter;
    DebugClass debugClasses[PORT_DRAW_CLASSES];
    DebugDraw debugDraws[DEBUG_DRAWS];
    int debugDrawCount;
    PortWorldLights debugLights;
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
    bool passLogged[PASS_LOGS];
    SceneStats frameStats;
    SceneStats sceneTotals;
    unsigned droppedDraws;
    u32 frameDrawOrder;
    unsigned frameDrawCount;
    PathFigures pathFigures;
    DrawSubmitted submitted;
    ComponentStats components;
    // task-61: resolved lights for ped fragment lighting and MatFX diffuse env
    PortWorldLights currentLights;
    bool currentLightsValid;
    bool pedLightBound;
    bool passDiffuseEnv;
};
RenderContext mainContext = {
    {&gpuCmdBuf, &gpuCmdBufOffset, &gpuCmdBufSize, GX_RESERVED_WORDS, NULL, NULL, false},
    -1.0f,
    C3D_FVUnif[GPU_VERTEX_SHADER],
    &C3D_BoolUnifs[GPU_VERTEX_SHADER],
    C3D_IVUnif[GPU_VERTEX_SHADER],
    true,
};

// task-8.65: far-record tags and break reasons
enum FarRecordTag { FAR_RECORD_OBJECT, FAR_RECORD_LIGHTS, FAR_RECORD_DAY_NIGHT, FAR_RECORD_DRAW };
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
    // task-6.60: packed model offset and scale
    float posOffset[3];
    float posScale[3];
};
struct FarLightsRecord {
    PortWorldLights lights;
    bool present;
};
struct FarVerifyStats {
    unsigned frames;
    unsigned recorded;
    unsigned equal;
    unsigned mismatch;
    unsigned moved;
    unsigned breaks[FAR_BREAK_REASONS];
    unsigned long long records;
    unsigned long long draws;
    unsigned long long words;
    unsigned long long replayTicks;
};
// task-8.65: recorded-list report totals
struct FarListStats {
    unsigned frames;
    unsigned listed;
    unsigned breaks;
    unsigned long long draws;
    unsigned long long words;
    unsigned long long replayTicks;
    unsigned long long waitTicks;
};
struct FarVerifyState {
    bool enabled;
    bool recording;
    bool broken;
    // task-8.65: this pass uses the list
    bool listActive;
    bool listPending;
    unsigned long long jobReplayTicks;
    unsigned listMode;
    unsigned wordReserve;
    unsigned frame;
    unsigned totalFrames;
    unsigned mismatchLogs;
    unsigned recordCount;
    unsigned drawCount;
    PortFarRecords records;
    u32 *farBuffer;
    u32 *writerBuffer;
    u32 writerOffset;
    u32 writerSize;
    u32 *mainBuffer;
    u32 mainOffset;
    RenderContext start;
    RenderContext context;
    C3D_FVec startFloats[C3D_FVUNIF_COUNT];
    C3D_IVec startInts[C3D_IVUNIF_COUNT];
    C3D_FVec floats[C3D_FVUNIF_COUNT];
    C3D_IVec ints[C3D_IVUNIF_COUNT];
    u16 startBools;
    u16 bools;
    FarVerifyStats stats;
    FarListStats listStats;
};
FarVerifyState farVerify;

// task-8.65: send records before a break
void FlushFarList();
void CollectFarList();

// task-8.65: stop recording for this frame
void FarBreak(FarBreakReason reason)
{
    if (!farVerify.recording)
        return;
    farVerify.recording = false;
    farVerify.broken = true;
    farVerify.stats.breaks[reason]++;
    if (farVerify.listMode) {
        farVerify.listStats.breaks++;
        FlushFarList();
    }
}

// task-8.65: append one plain-data record
template <typename T> void FarAppend(FarRecordTag tag, const T &data)
{
    if (!farVerify.recording)
        return;
    if (!PortFarRecordsAppend(farVerify.records, tag, &data, sizeof(data))) {
        FarBreak(FAR_BREAK_FULL);
        return;
    }
    farVerify.recordCount++;
    farVerify.drawCount += tag == FAR_RECORD_DRAW;
}

// task-8.65: record composed object inputs
void FarAppendObject(const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3])
{
    if (!farVerify.recording)
        return;
    FarObjectRecord record;
    memcpy(record.model, model, sizeof(record.model));
    memcpy(record.translation, translation, sizeof(record.translation));
    memcpy(record.posOffset, posOffset, sizeof(record.posOffset));
    memcpy(record.posScale, posScale, sizeof(record.posScale));
    FarAppend(FAR_RECORD_OBJECT, record);
}

// task-8.65: allocate verify buffers once
void PrepareDirectComponents();
void StartFarVerify()
{
    PrepareDirectComponents();
    farVerify.records.storage = (uint8_t *)malloc(192 * 1024);
    farVerify.records.capacity = 192 * 1024;
    farVerify.farBuffer = (u32 *)linearAlloc(64 * 1024 * sizeof(u32));
    if (!farVerify.records.storage || !farVerify.farBuffer)
        PortDiagFailure("far verify buffers", NULL, 0);
}

// task-8.65: release verify buffers once
void StopFarVerify()
{
    CollectFarList();
    free(farVerify.records.storage);
    farVerify.records.storage = NULL;
    linearFree(farVerify.farBuffer);
    farVerify.farBuffer = NULL;
}

// Room for words, keeping the frame-end reserve
bool DirectRoom(RenderContext &c, u32 words)
{
    if (PortGpuRoom(c.writer, words))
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
void EmitWrites(RenderContext &c, u32 reg, bool incremental, const u32 *values, u32 count)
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

// task-8.65: emit resolved texture registers
void EmitTextureWords(RenderContext &c, int unit, const C3D_Tex *texture, u32 param, u32 address)
{
    static const u32 firstRegister[3] = {GPUREG_TEXUNIT0_BORDER_COLOR, GPUREG_TEXUNIT1_BORDER_COLOR,
                                         GPUREG_TEXUNIT2_BORDER_COLOR};
    static const u32 typeRegister[3] = {GPUREG_TEXUNIT0_TYPE, GPUREG_TEXUNIT1_TYPE, GPUREG_TEXUNIT2_TYPE};
    if (!DirectRoom(c, 10))
        return;
    u32 values[5] = {texture->border, texture->dim, param, texture->lodParam, address >> 3};
    EmitWrites(c, firstRegister[unit], true, values, 5);
    Emit(c, typeRegister[unit], 0xF, texture->fmt & 0xF);
    c.direct.unitTexture[unit] = (C3D_Tex *)texture;
    c.direct.changedUnits |= (u8)BIT(unit);
    c.direct.cachePending = true;
}

void EmitTexture(RenderContext &c, int unit, const C3D_Tex *texture)
{
    EmitTextureWords(c, unit, texture, texture->param, osConvertVirtToPhys(texture->data));
}

// One TEV stage, unless the GPU holds it
// - task-6.85: a colour-only change writes one register
void SetStage(RenderContext &c, int id, const C3D_TexEnv &environment)
{
    if (!c.direct.active) {
        *C3D_GetTexEnv(id) = environment;
    } else if (!(c.direct.stageValid & BIT(id)) || memcmp(&c.direct.stage[id], &environment, sizeof(environment))) {
        // task-6.85: superseded, five words each change
        // if (!DirectRoom(6))
        //     return;
        // // Stages 4 and 5 follow a gap
        // EmitWrites(GPUREG_TEXENV0_SOURCE + (id < 4 ? id : id + 2) * 8, true, (const u32 *)&environment, 5);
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
    // task-61: mask stencil bytes to prevent bitfield clobbering
    int refByte = reference & 0xff;
    int maskByte = mask & 0xff;
    int writeByte = writeMask & 0xff;
    if (!c.direct.active) {
        // task-61: superseded
        // C3D_StencilTest(enable, function, reference, mask, writeMask);
        C3D_StencilTest(enable, function, refByte, maskByte, writeByte);
        C3D_StencilOp(fail, zFail, pass);
    } else if (DirectRoom(c, 4)) {
        // task-61: superseded
        // Emit(c, GPUREG_STENCIL_TEST, 0xF,
        //      (enable ? 1 : 0) | ((function & 7) << 4) | ((u32)writeMask << 8) | ((u32)reference << 16) |
        //          ((u32)mask << 24));
        Emit(c, GPUREG_STENCIL_TEST, 0xF,
             (enable ? 1 : 0) | ((function & 7) << 4) | ((u32)writeByte << 8) | ((u32)refByte << 16) |
                 ((u32)maskByte << 24));
        Emit(c, GPUREG_STENCIL_OP, 0xF, fail | (zFail << 4) | (pass << 8));
        c.direct.effects |= EFFECT_STENCIL;
    }
}

// task-6.126: defined with the world attributes
// task-6.60: superseded
// void WriteDirectComponents(RenderContext &c, bool four);
void SetWorldAttributes();
void WriteDirectComponents(RenderContext &c, int layout);

// Direct writes from here; citro3d's pending state first
void EnterDirect(RenderContext &c)
{
    if (c.direct.active)
        return;
    // task-8.64: entering with an open writer
    static bool openLogged;
    if (c.writer.open && !openLogged) {
        PortDiagEvent("gpu writer", "already open entering direct mode");
        openLogged = true;
    }
    // task-6.60: citro3d must hold float-5 before direct mode
    if (c.native.vertexLayout != PORT_WORLD_LAYOUT_FLOAT_5) {
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    }
    C3Di_UpdateContext();
    // task-6.126: citro3d installed five components
    // task-6.60: superseded
    // c.direct.four = false;
    c.direct.layout = PORT_WORLD_LAYOUT_FLOAT_5;
    c.direct.componentsValid = true;
    // task-8.64: citro3d finished moving the position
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
    // task-6.126: restore citro3d's five before publishing
    // task-6.60: superseded
    // if (c.direct.four && DirectRoom(c, 14))
    //     WriteDirectComponents(c, false);
    if (c.direct.layout != PORT_WORLD_LAYOUT_FLOAT_5 && DirectRoom(c, 14))
        WriteDirectComponents(c, PORT_WORLD_LAYOUT_FLOAT_5);
    // task-8.64: publish before citro3d takes over
    PortGpuCommit(c.writer);
    // task-8.65: leaving direct breaks recording
    if (c.main)
        FarBreak(FAR_BREAK_DIRECT);
    c.direct.active = false;
    // As C3D_DrawElements: the target needs a flush
    if (c.direct.drawn)
        __C3D_Context.flags |= BIT(1);
    for (int unit = 0; unit < 3; unit++)
        if (c.direct.changedUnits & BIT(unit))
            C3D_TexBind(unit, c.direct.unitTexture[unit]);
    for (int id = 0; id < 6; id++)
        if (c.direct.changedStages & BIT(id))
            C3D_SetTexEnv(id, &c.direct.stage[id]);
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
        // task-61: superseded
        // C3D_StencilTest(c.native.stencil, c.native.stencilFunction, c.native.stencilReference, c.native.stencilMask,
        //                 c.native.stencilWriteMask);
        C3D_StencilTest(c.native.stencil, c.native.stencilFunction, c.native.stencilReference & 0xff,
                        c.native.stencilMask & 0xff, c.native.stencilWriteMask & 0xff);
        C3D_StencilOp(c.native.stencilFail, c.native.stencilZFail, c.native.stencilPass);
    }
    // Not on the GPU yet: citro3d sends it
    if (c.direct.boolsPending)
        C3D_BoolUnifsDirty[GPU_VERTEX_SHADER] = true;
    // citro3d's buffer info is not the GPU's
    c.native.bufferValid = false;
    c.direct.changedUnits = 0;
    c.direct.changedStages = 0;
    c.direct.effects = 0;
    c.direct.boolsPending = false;
    c.direct.cachePending = false;
}

// task-6.124: append 4, 8, 12 or 16-byte padding
void WorldBufferPad(u32 rest, u32 *order, u32 *components)
{
    while (rest) {
        u32 pad = rest > 16 ? 16 : rest;
        *order |= (0xBu + pad / 4) << (4 * *components);
        (*components)++;
        rest -= pad;
    }
}

// task-6.112: buffer 0's components for a stride
// - the first n fields, or the masked fields
// - skipped fields become padding components
// - padding components up to the stride
// - 5 fields at 32 bytes: the constants above
void WorldBufferLayout(u32 stride, u32 *permutation, u32 *config)
{
    // task-6.124: superseded
    // u32 order = WORLD_BUFFER_PERMUTATION & ((1u << (4 * vpath.attributes)) - 1);
    // u32 components = (u32)vpath.attributes;
    // u32 rest = stride - FIELD_BYTES[vpath.attributes];
    // while (rest) {
    //     u32 pad = rest > 16 ? 16 : rest;
    //     order |= (0xBu + pad / 4) << (4 * components);
    //     components++;
    //     rest -= pad;
    // }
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

// task-6.112: the closing setting's bytes per frame
void LogPathFigures(RenderContext &c)
{
    unsigned frames = c.pathFigures.frames;
    if (frames) {
        char detail[200];
        // task-6.124: superseded
        // snprintf(detail, sizeof(detail),
        //          "path attr=%d pack=%d vram=%d index=%d list=%d cull=%d clip=%d tris=%d frames=%u draws=%llu "
        //          "verts=%llu fetch=%llu footprint=%llu ibytes=%llu arena=%llu",
        //          vpath.attributes, vpath.pack, vpath.vram, vpath.indexBits, vpath.lists, vpath.cull, vpath.clip,
        //          vpath.percent, frames, pathFigures.draws / frames, pathFigures.vertices / frames,
        //          pathFigures.fetched / frames, pathFigures.footprint / frames, pathFigures.indices / frames,
        //          pathFigures.arenaDraws / frames);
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

// task-6.112: the copy arena's figures, then freed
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

// task-6.112: an arena for the steps that copy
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

// task-6.112: a draw's indices, as the steps want
// - lists: strips and fans, degenerates dropped
// - 8 bits where the largest index fits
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

// task-6.112: vertices up to an index, at the stride
// - all of a counted buffer at its first draw
// - a larger need copies the buffer again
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

// task-8.65: write resolved indexed geometry
// - buffer base fixed: only buffer 0's offset changes
bool WriteDirect(RenderContext &c, const PortWorldMesh &mesh, const DirectGeometry &geometry)
{
    // task-6.126: superseded, room for four components
    // if (c.direct.lost || !DirectRoom(c, 80 + 32 * (geometry.repeats - 1)))
    //     return false;
    if (c.direct.lost || !DirectRoom(c, 94 + 32 * (geometry.repeats - 1)))
        return false;
    // As C3D_DrawElements: nothing below the base
    if (geometry.indexAddress < BUFFER_BASE)
        return false;
    // task-6.112: superseded, the mesh's own vertices
    // if (!direct.bufferValid) {
    //     u32 buffers[36] = {0};
    //     buffers[0] = osConvertVirtToPhys(mesh.vertices) - BUFFER_BASE;
    //     buffers[1] = WORLD_BUFFER_PERMUTATION;
    //     buffers[2] = WORLD_BUFFER_CONFIG;
    //     Emit(GPUREG_ATTRIBBUFFERS_LOC, 0xF, BUFFER_BASE >> 3);
    //     EmitWrites(GPUREG_ATTRIBBUFFER0_OFFSET, true, buffers, 36);
    //     direct.bufferValid = true;
    //     direct.vertexBuffer = mesh.vertices;
    //     PortCountersChange(PORT_CHANGE_BUFFER);
    // } else if (direct.vertexBuffer != mesh.vertices) {
    //     Emit(GPUREG_ATTRIBBUFFER0_OFFSET, 0xF, osConvertVirtToPhys(mesh.vertices) - BUFFER_BASE);
    //     direct.vertexBuffer = mesh.vertices;
    //     PortCountersChange(PORT_CHANGE_BUFFER);
    // }
    // task-6.126: formats, fixed normal and buffer layout
    // task-8.65: superseded
    // if (geometry.four != c.direct.four)
    // task-6.60: superseded
    // if (!c.direct.componentsValid || geometry.four != c.direct.four)
    //     WriteDirectComponents(c, geometry.four);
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
    // As citro3d: units, then a texture cache clear
    // task-6.100: superseded, units as bound
    // if (direct.cachePending) {
    //     if (direct.units != boundUnits) {
    //         Emit(GPUREG_TEXUNIT_CONFIG, 0x1, boundUnits);
    //         direct.units = boundUnits;
    //     }
    //     Emit(GPUREG_TEXUNIT_CONFIG, 0x4, BIT(16));
    //     direct.cachePending = false;
    // }
    // - the fog unit left out when switched off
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
    // task-6.112: superseded, one draw of the mesh's indices
    // bool triangles = mesh.primitive == GPU_TRIANGLES;
    // Emit(GPUREG_PRIMITIVE_CONFIG, 0x2, triangles ? GPU_GEOMETRY_PRIM : mesh.primitive);
    // Emit(GPUREG_RESTART_PRIMITIVE, 0xF, 1);
    // Emit(GPUREG_INDEXBUFFER_CONFIG, 0xF, (indices - BUFFER_BASE) | ((u32)C3D_UNSIGNED_SHORT << 31));
    // Emit(GPUREG_NUMVERTICES, 0xF, mesh.numIndices);
    // Emit(GPUREG_VERTEX_OFFSET, 0xF, 0);
    // if (triangles) {
    //     Emit(GPUREG_GEOSTAGE_CONFIG, 0x2, 0x100);
    //     Emit(GPUREG_GEOSTAGE_CONFIG2, 0x2, 0x100);
    // }
    // Emit(GPUREG_START_DRAW_FUNC0, 0x1, 0);
    // Emit(GPUREG_DRAWELEMENTS, 0xF, 1);
    // Emit(GPUREG_START_DRAW_FUNC0, 0x1, 1);
    // if (triangles) {
    //     Emit(GPUREG_GEOSTAGE_CONFIG, 0x2, 0);
    //     Emit(GPUREG_GEOSTAGE_CONFIG2, 0x2, 0);
    // }
    // // Post-vertex cache clear, written twice as citro3d does
    // Emit(GPUREG_VTX_FUNC, 0xF, 1);
    // Emit(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
    // Emit(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
    // - the tris step draws it twice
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
        // task-6.126: last frame's component figures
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

// task-8.65: resolve legacy geometry copies
bool DrawDirect(RenderContext &c, const PortWorldMesh &mesh)
{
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
    geometry.vertexAddress = osConvertVirtToPhys(geometry.vertices);
    geometry.indexAddress = osConvertVirtToPhys(geometry.indices);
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

// task-6.46: a finished frame's colour buffer hash
// - after C3D_FrameBegin the GPU is done with it
// - also per strip of 50 screen columns
void LogCompareHash(RenderContext &c)
{
    const int STRIPS = 8;
    const unsigned STRIP_PIXELS = 240 * 400 / STRIPS;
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
    // task-6.99: superseded, room for draws and parts
    // char detail[160];
    char detail[224];
    // task-6.69: superseded, world paths only
    // snprintf(detail, sizeof(detail), "frame=%d path=%s hash=%08lx strips=%s", compare.pendingLabel,
    //          compare.pendingDirect ? "direct" : "citro3d", (unsigned long)hash, strips);
    // task-6.99: superseded, no parts compare
    // const char *path = compareIm2D ? (compare.pendingDirect ? "buffer" : "immediate")
    //                                : (compare.pendingDirect ? "direct" : "citro3d");
    const char *path = compareParts  ? (compare.pendingDirect ? "parts" : "whole")
                       : compareIm2D ? (compare.pendingDirect ? "buffer" : "immediate")
                                     : (compare.pendingDirect ? "direct" : "citro3d");
    // task-6.99: superseded, no draw order
    // snprintf(detail, sizeof(detail), "frame=%d path=%s hash=%08lx strips=%s", compare.pendingLabel, path,
    //          (unsigned long)hash, strips);
    snprintf(detail, sizeof(detail), "frame=%d path=%s hash=%08lx strips=%s draws=%u order=%08lx parts=%d",
             compare.pendingLabel, path, (unsigned long)hash, strips, c.frameDrawCount, (unsigned long)c.frameDrawOrder,
             parts.count);
    PortDiagEvent("draw compare", detail);
}

void BindTexture(RenderContext &c, int unit, C3D_Tex *texture);

// task-6.100: the script's program and fog unit
// - a new program binds at its next use
// - unit 1 bound again: citro3d enables it
void BeginCostFrame(RenderContext &c)
{
    if (gpuCost.worldWanted != gpuCost.world) {
        gpuCost.world = gpuCost.worldWanted;
        if (c.activeProgram == PROGRAM_WORLD)
            c.activeProgram = PROGRAM_NONE;
    }
    bool unitOff = !PortDrawPassOn(PORT_PASS_FOG) && !PortDrawPassOn(PORT_PASS_FOG_UNIT);
    if (unitOff != gpuCost.unitOff) {
        gpuCost.unitOff = unitOff;
        BindTexture(c, 1, &fogRamp);
    }
    // task-6.112: the vpath steps; the GPU is idle here
    // - new attributes: world and grass bind again
    // - a copy change closes and opens the arena
    const VertexPathSwitches &want = vpathWanted;
    // task-6.124: superseded
    // bool changed = want.attributes != vpath.attributes || want.pack != vpath.pack || want.vram != vpath.vram ||
    //                want.indexBits != vpath.indexBits || want.lists != vpath.lists || want.cull != vpath.cull ||
    //                want.clip != vpath.clip || want.percent != vpath.percent;
    bool changed = want.attributes != vpath.attributes || want.fields != vpath.fields || want.pack != vpath.pack ||
                   want.vram != vpath.vram || want.indexBits != vpath.indexBits || want.lists != vpath.lists ||
                   want.cull != vpath.cull || want.clip != vpath.clip || want.percent != vpath.percent ||
                   want.four != vpath.four;
    if (changed)
        LogPathFigures(c);
    // task-6.124: superseded
    // bool attributes = want.attributes != vpath.attributes;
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

// task-6.46: frame start: the path and fresh shadows
// - shadows reset: APT restore loses GPU state
void BeginDirectFrame(RenderContext &c)
{
    // Layout check: C3D_FrameBegin set this buffer
    if (!c.direct.refused && (!(__C3D_Context.flags & BIT(0)) || __C3D_Context.cmdBuf != *c.writer.buffer)) {
        c.direct.refused = true;
        PortDiagFailure("direct draws", "citro3d context layout", 0);
    }
    if (compare.pending)
        LogCompareHash(c);
    compare.pending = compare.set && compare.label >= 0;
    compare.pendingDirect = compare.direct;
    compare.pendingLabel = compare.label;
    // task-6.69: superseded, world paths only
    // direct.frame = (compare.set ? compare.direct : direct.enabled) && !direct.refused;
    // task-6.99: superseded, no parts compare
    // bool worldCompare = compare.set && !compareIm2D;
    bool worldCompare = compare.set && !compareIm2D && !compareParts;
    c.direct.frame = (worldCompare ? compare.direct : c.direct.enabled) && !c.direct.refused;
    im2dBuffer = compare.set && compareIm2D ? compare.direct : im2dEnabled;
    // task-6.99: this frame's parts, from the start
    parts.frame = compare.set && compareParts ? compare.direct : parts.enabled;
    parts.count = 0;
    // task-6.106: tail points from a frame start
    parts.tailFrame = parts.tail;
    parts.tailSent = 0;
    parts.nextDraws = PARTS_FIRST_DRAWS;
    parts.flushed = 0;
    c.frameDrawOrder = 2166136261u;
    c.frameDrawCount = 0;
    // task-6.100: switches take effect at a frame start
    BeginCostFrame(c);
    compare.set = false;
    c.direct.stageValid = 0;
    c.direct.bufferValid = false;
    c.direct.lost = false;
}

// task-6.99: one draw into the order hash
// - primitive, count and its data
void NoteDraw(RenderContext &c, u32 primitive, u32 count, const void *data)
{
    const u32 words[3] = {primitive, count, (u32)data};
    for (int i = 0; i < 3; i++)
        c.frameDrawOrder = (c.frameDrawOrder ^ words[i]) * 16777619u;
    c.frameDrawCount++;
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

// task-6.110: Fibonacci hash of the raster address
RasterSlot &RasterSlotOf(const RwRaster *raster)
{
    return rasterSlots[((u32)(uintptr_t)raster * 2654435761u) >> (32 - RASTER_SLOT_BITS)];
}

RasterData *GetRasterData(RwRaster *raster)
{
    if (!raster)
        return NULL;
    // task-6.110: one load for a raster seen before
    RasterSlot &slot = RasterSlotOf(raster);
    if (slot.raster == raster)
        return slot.data;
    // task-6.1: superseded
    // while (raster->parent && raster->parent != raster)
    //     raster = raster->parent;
    // std::map<RwRaster *, RasterData>::iterator found = rasterData.find(raster);
    // return found == rasterData.end() ? NULL : &found->second;
    // Owned rasters resolve without dereferencing
    std::map<RwRaster *, RasterData>::iterator found = rasterData.find(raster);
    // task-6.110: superseded, the map walk every draw
    // if (found != rasterData.end())
    //     return &found->second;
    if (found != rasterData.end()) {
        slot.raster = raster;
        slot.data = &found->second;
        return slot.data;
    }
    while (raster->parent && raster->parent != raster)
        raster = raster->parent;
    found = rasterData.find(raster);
    return found == rasterData.end() ? NULL : &found->second;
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

// Bound deferred storage between frames
// - only submitted frames can read it then
// - wait for them, then release everything
void ReclaimBetweenFrames()
{
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (frameActive || stats.pendingBytes <= MAX_DEFERRED_RELEASE_BYTES)
        return;
    C3Di_RenderQueueWaitDone();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
}

// task-6.28: queued bytes count as pool room
void FreeQueuedTextureStorage(void *storage, size_t bytes)
{
    PortMemoryTextureDequeued(bytes);
    FreeTextureStorage(storage, bytes);
}

// The GPU may read it until next frame
// - accounting drops only at the real free
void ReleaseTextureStorage(void *storage, size_t bytes)
{
    // task-6.28: superseded
    // if (graphicsOpen && PortGpuReleaseDefer(FreeTextureStorage, storage, bytes)) {
    if (graphicsOpen && PortGpuReleaseDefer(FreeQueuedTextureStorage, storage, bytes)) {
        PortMemoryTextureQueued(bytes);
        ReclaimBetweenFrames();
        return;
    }
    if (graphicsOpen)
        PortDiagFailure("gpu release queue", NULL, 0);
    FreeTextureStorage(storage, bytes);
}

// task-6.22: deferred VRAM texture release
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
    if (graphicsOpen)
        PortDiagFailure("gpu release queue", NULL, 0);
    FreeVramTextureStorage(storage, bytes);
}

// task-62: delete offscreen render targets only when !frameActive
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
    // task-62: release lazy offscreen shadow render target safely
    if (data.offscreenTarget) {
        QueueRenderTargetDelete(data.offscreenTarget, data.allocated ? data.texture.data : NULL, data.offscreenBytes);
        data.offscreenTarget = NULL;
        data.offscreenBytes = 0;
        data.allocated = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
        memset(&data.texture, 0, sizeof(data.texture));
    } else if (data.allocated) {
        // task-6.14: superseded
        // gpuTextureBytes -= data.gpuBytes;
        // C3D_TexDelete(&data.texture);
        // PortMemoryTextureFree(data.gpuBytes, false);
        if (data.vram)
            ReleaseVramTextureStorage(data.texture.data, data.gpuBytes);
        else
            ReleaseTextureStorage(data.texture.data, data.gpuBytes);
        data.allocated = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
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
    // task-8.5: superseded untimed flush
    // if (data && bytes)
    //     GSPGPU_FlushDataCache(data, bytes);
    PortGpuFlush(data, bytes);
}

void WriteTexel(RasterData *data, RwUInt32 level, RwUInt32 x, RwUInt32 y, RwUInt32 width,
                RwUInt8 red, RwUInt8 green, RwUInt8 blue, RwUInt8 alpha)
{
    u32 size;
    RwUInt8 *pixels = (RwUInt8 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    // task-6.1: superseded
    // RwUInt32 offset = TiledOffset(x, y, data->texture.width);
    RwUInt32 offset = TexelOffset(data->texture, level, x, y);
    // task-52: superseded
    // if (data->texture.fmt == GPU_RGB565) {
    //     RwUInt16 pixel = ((RwUInt16)(red >> 3) << 11) | ((RwUInt16)(green >> 2) << 5) | (blue >> 3);
    //     ((RwUInt16 *)pixels)[offset] = pixel;
    // } else {
    //     RwUInt16 pixel = ((RwUInt16)(red >> 4) << 12) | ((RwUInt16)(green >> 4) << 8) |
    //                      ((RwUInt16)(blue >> 4) << 4) | (alpha >> 4);
    //     ((RwUInt16 *)pixels)[offset] = pixel;
    // }
    if (data->texture.fmt == GPU_RGBA8) {
        ((RwUInt32 *)pixels)[offset] = PortPackRgba8(red, green, blue, alpha);
    } else if (data->texture.fmt == GPU_RGB565) {
        ((RwUInt16 *)pixels)[offset] = PortPackRgb565Dither(red, green, blue, x, y);
    } else {
        ((RwUInt16 *)pixels)[offset] = PortPackRgba4Dither(red, green, blue, alpha, x, y);
    }
}

// Rebinding clears the GPU texture cache
void TextureContentsChanged(RenderContext &c, RasterData *data)
{
    if (c.native.texture == &data->texture)
        c.native.textureValid = false;
}

// task-6.103: TiledOffset split into its x and y bits
// - the bits never overlap, so the parts add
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

// task-52: write one BGRA level without flushing GPU cache
void UploadLevelNoFlush(RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width, RwUInt32 height)
{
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
    // task-6.13: degraded rasters keep no texels
    if (!data->allocated)
        return;
    unsigned long long start = PortCountersNow();
    // task-6.103: superseded, a call and an image look-up per texel
    // for (RwUInt32 y = 0; y < data->texture.height >> level; y++) {
    //     for (RwUInt32 x = 0; x < data->texture.width >> level; x++) {
    //         RwUInt32 sx = x < width ? x : width - 1;
    //         RwUInt32 sy = y < height ? y : height - 1;
    //         const RwUInt8 *pixel = source + (sy * width + sx) * 4;
    //         WriteTexel(data, level, x, y, width, pixel[2], pixel[1], pixel[0], data->alpha ? pixel[3] : 255);
    //     }
    // }
    // task-52: superseded
    // // WriteTexel's texels, row by row
    // u32 size;
    // RwUInt16 *pixels = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    // RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    // RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    // bool rgb565 = data->texture.fmt == GPU_RGB565;
    // for (RwUInt32 y = 0; y < levelHeight; y++) {
    //     RwUInt32 sy = y < height ? y : height - 1;
    //     const RwUInt8 *row = source + sy * width * 4;
    //     RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
    //     for (RwUInt32 x = 0; x < levelWidth; x++) {
    //         RwUInt32 sx = x < width ? x : width - 1;
    //         const RwUInt8 *pixel = row + sx * 4;
    //         RwUInt32 offset = rowBase + (x >> 3) * 64 + TiledXBits(x);
    //         RwUInt8 red = pixel[2], green = pixel[1], blue = pixel[0];
    //         if (rgb565) {
    //             pixels[offset] = ((RwUInt16)(red >> 3) << 11) | ((RwUInt16)(green >> 2) << 5) | (blue >> 3);
    //         } else {
    //             RwUInt8 alpha = data->alpha ? pixel[3] : 255;
    //             pixels[offset] = ((RwUInt16)(red >> 4) << 12) | ((RwUInt16)(green >> 4) << 8) |
    //                              ((RwUInt16)(blue >> 4) << 4) | (alpha >> 4);
    //         }
    //     }
    // }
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
    // task-6.5: superseded, rounded opaque DXT1 selection
    // if (first > second || !alpha) {
    //     for (int channel = 0; channel < 3; channel++) {
    //         colors[2][channel] = (RwUInt8)((2 * colors[0][channel] + colors[1][channel] + 1) / 3);
    //         colors[3][channel] = (RwUInt8)((colors[0][channel] + 2 * colors[1][channel] + 1) / 3);
    //     }
    //     colors[2][3] = colors[3][3] = 255;
    // } else {
    //     for (int channel = 0; channel < 3; channel++) {
    //         colors[2][channel] = (RwUInt8)((colors[0][channel] + colors[1][channel] + 1) / 2);
    //         colors[3][channel] = 0;
    //     }
    //     colors[2][3] = 255;
    //     colors[3][3] = 0;
    // }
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
    // task-8.5: superseded untimed flush
    // GSPGPU_FlushDataCache(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(c, data);
}

void FillGpuTexture(RasterData *data)
{
    if (!data->allocated)
        return;
    for (RwUInt32 level = 0; level < data->levels; level++)
        for (RwUInt32 y = 0; y < data->texture.height >> level; y++)
            for (RwUInt32 x = 0; x < data->texture.width >> level; x++)
                WriteTexel(data, level, x, y, data->texture.width, 255, 255, 255, 255);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
}

void ReadbackRGBA(RasterData *data, RwUInt32 level, RwUInt8 *destination, RwUInt32 width, RwUInt32 height)
{
    u32 size;
    // task-6.103: TexelOffset's sum, a row at a time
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
            // task-6.1: superseded
            // RwUInt16 pixel = source[TiledOffset(x, y, data->texture.width)];
            // task-6.103: superseded, the whole sum per texel
            // RwUInt16 pixel = source[TexelOffset(data->texture, level, x, y)];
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

// task-6.13: a refused texture keeps no storage
// - holds no budget and binds white
// - locks to zeroes; unlock uploads nothing
bool DegradeTexture(RasterData *data, int maxLevel, bool alpha, size_t bytes)
{
    data->allocated = false;
    data->alpha = alpha;
    data->levels = (RwUInt32)maxLevel + 1;
    data->gpuBytes = 0;
    PortMemoryTextureDegraded(bytes);
    return true;
}

// task-6.8: set while a cache raster is created
int pendingEtcFormat = -1;
// task-52: nested scope for RGBA8 texture creation
int rgba8TextureDepth = 0;

// task-6.28: room in the texture pool
// - queued storage waits for submitted frames
// - between frames: wait for the GPU, free it
// - inside a frame: the open list may read it
bool TexturePoolFits(size_t bytes)
{
    size_t budget = PortMemoryTextureBudget();
    if (gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes)
        return true;
    if (frameActive || bytes > PortMemoryTexturePoolFree())
        return false;
    C3Di_RenderQueueWaitDone();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
    return gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes;
}

// task-6.62: free pending storage between frames
// - false when nothing was pending
bool ReleaseDeferred()
{
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (!stats.pending)
        return false;
    C3Di_RenderQueueWaitDone();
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
    // task-6.8: superseded 16-bit size for every raster
    // size_t bytes = C3D_TexCalcTotalSize(width * height * 2, maxLevel);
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
    // task-6.28: superseded fixed cap
    // if (bytes > MAX_GPU_TEXTURE_BYTES - gpuTextureBytes) {
    if (!TexturePoolFits(bytes)) {
        if (degrade)
            return DegradeTexture(data, maxLevel, alpha, bytes);
        PortDiagFailure("texture gpu cap", NULL, 0);
        return false;
    }
    // task-6.8: superseded fixed 16-bit format
    // C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel,
    //                             alpha ? GPU_RGBA4 : GPU_RGB565, GPU_TEX_2D, false};
    C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel, gpuFormat, GPU_TEX_2D, false};
    bool created = C3D_TexInitWithParams(&data->texture, NULL, params);
    // task-6.62: between frames, release deferred storage first
    if (!created && !frameActive && ReleaseDeferred())
        created = C3D_TexInitWithParams(&data->texture, NULL, params);
    if (!created) {
        // task-6.62: pool had room, linear did not
        if (!textureLinearFails++)
            PortDiagFailure("texture linear memory", NULL, 0);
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
    // task-51: keep oblique mipmaps crisp
    if (maxLevel > 0)
        C3D_TexSetLodBias(&data->texture, -0.5f);
    return true;
}

// Forget cached state; next draw resends it
// task-6.33: next sets reach citro3d again
void InvalidateUniformCache(RenderContext &c)
{
    c.uniformCache.materialValid = false;
    c.uniformCache.surfaceValid = false;
    c.uniformCache.shadingValid = false;
    c.uniformCache.lightsValid = false;
    c.uniformCache.boolsValid = false;
    // task-6.70: car pass terms
    c.uniformCache.envUValid = false;
    c.uniformCache.envVValid = false;
    c.uniformCache.envWValid = false;
    c.uniformCache.specularDirectionValid = false;
    c.uniformCache.specularHalfValid = false;
    c.uniformCache.specularColorValid = false;
    c.uniformCache.passBoolsValid = false;
    c.uniformCache.uvTransformValid = false;
}

// task-61: PICA200 per-fragment ped lighting helpers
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
    LightLut_Phong(&pedLutSpec, 24.0f);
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
    pedLightReady = true;
}

void UnbindPedLightEnv(RenderContext &c)
{
    if (!c.pedLightBound)
        return;
    C3D_LightEnvBind(NULL);
    c.pedLightBound = false;
    c.native.fixedValid = false;
    c.passStages = false;
}

// Configure ped light environment in Z-negated PICA lighting space
// task-64: shared between PROGRAM_PED and PROGRAM_SKIN_PED
void UpdatePedLightEnv(const RenderContext &c, RwRGBA color, RwReal surfaceAmbient, RwReal surfaceDiffuse,
                       RwUInt32 &rimColorOut)
{
    const PortWorldLights &lights = c.currentLights;
    float matR = color.red / 255.0f;
    float matG = color.green / 255.0f;
    float matB = color.blue / 255.0f;

    C3D_Material mat;
    memset(&mat, 0, sizeof(mat));
    // citro3d C3D_Material arrays store BGR ([0]=B, [1]=G, [2]=R)
    mat.emission[0] = Clamp01(lights.ambient.blue * surfaceAmbient * matB);
    mat.emission[1] = Clamp01(lights.ambient.green * surfaceAmbient * matG);
    mat.emission[2] = Clamp01(lights.ambient.red * surfaceAmbient * matR);
    mat.diffuse[0] = matB;
    mat.diffuse[1] = matG;
    mat.diffuse[2] = matR;
    mat.specular0[0] = 0.16f * matB;
    mat.specular0[1] = 0.16f * matG;
    mat.specular0[2] = 0.16f * matR;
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
    float rimR = Clamp01((lights.ambient.red * 0.65f + sunR * 0.35f) * matR);
    float rimG = Clamp01((lights.ambient.green * 0.65f + sunG * 0.35f) * matG);
    float rimB = Clamp01((lights.ambient.blue * 0.65f + sunB * 0.35f) * matB);
    u32 rByte = (u32)(rimR * 255.0f + 0.5f);
    u32 gByte = (u32)(rimG * 255.0f + 0.5f);
    u32 bByte = (u32)(rimB * 255.0f + 0.5f);
    rimColorOut = 0xff000000u | rByte | (gByte << 8) | (bByte << 16);
}

void UpdatePedLightEnv(const RenderContext &c, const PortWorldMesh &mesh, RwUInt32 &rimColorOut)
{
    UpdatePedLightEnv(c, mesh.color, mesh.surfaceAmbient, mesh.surfaceDiffuse, rimColorOut);
}

void InvalidateNativeState(RenderContext &c)
{
    if (c.main)
        UnbindPedLightEnv(c);
    InvalidateUniformCache(c);
    c.native.textureValid = false;
    c.native.fixedValid = false;
    c.native.blendValid = false;
    c.native.alphaValid = false;
    c.native.depthValid = false;
    c.native.stencilValid = false;
    c.native.cullValid = false;
    c.native.bufferValid = false;
    // task-54: re-evaluate squeezed scissor after reset
    c.native.scissorValid = false;
}

// task-8.65: forget all replayed GPU state
void InvalidateFarState(RenderContext &c)
{
    InvalidateNativeState(c);
    c.direct.stageValid = 0;
    c.direct.bufferValid = false;
    c.direct.componentsValid = false;
    c.direct.boolsPending = true;
    c.direct.cachePending = true;
    c.direct.units = 0xff;
    c.objectValid = false;
    c.passUniforms = true;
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
    gpuTextureBytes += whiteTexture.size;
    PortMemoryTextureAlloc(whiteTexture.size, false);
    return true;
}

void DeleteWhiteTexture()
{
    gpuTextureBytes -= whiteTexture.size;
    PortMemoryTextureFree(whiteTexture.size, false);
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
    gpuTextureBytes += fogRamp.size;
    PortMemoryTextureAlloc(fogRamp.size, false);
    return true;
}

void DeleteFogRamp()
{
    gpuTextureBytes -= fogRamp.size;
    PortMemoryTextureFree(fogRamp.size, false);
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

// PortWorldVertex fields, in memory order
// - loader i reads buffer component i
// task-6.112: the attr step keeps the first n
// task-6.124: fields selects them instead
// - the rest fixed: no UV, white, front normal
// task-6.126: build current, four or five attributes
// task-6.60: four world layouts, keeping slot order v0,v3,v2,v1,v4
void BuildWorldAttributes(C3D_AttrInfo *attributes, int layout, bool diagnostic)
{
    AttrInfo_Init(attributes);
    // task-6.112: superseded, all five loaded
    // AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
    // AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
    // AttrInfo_AddLoader(attributes, 1, GPU_UNSIGNED_BYTE, 4);
    // AttrInfo_AddLoader(attributes, 4, GPU_UNSIGNED_BYTE, 4);
    // AttrInfo_AddLoader(attributes, 3, GPU_BYTE, 4);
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
        // task-6.126: superseded, direct layouts are fixed
        // if (WorldFieldLoaded(i)) {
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

// task-64: 5-component 32-byte PortSkinGpuVertex attribute layout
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

// task-8.65: immutable component words, prepared on main
// task-6.60: float and packed direct attribute tables
C3D_AttrInfo directComponentLayouts[PORT_WORLD_LAYOUT_COUNT];
u32 directFixedNormal[3];
void PrepareDirectComponents()
{
    for (int i = 0; i < PORT_WORLD_LAYOUT_COUNT; i++)
        BuildWorldAttributes(&directComponentLayouts[i], i, false);
    const u32 values[4] = {f32tof24(0.0f), f32tof24(0.0f), f32tof24(127.0f), f32tof24(0.0f)};
    PortWorldPackFixed(values, directFixedNormal);
}

// task-6.126: change direct world components and layout
// task-6.60: write float or packed direct layout
void WriteDirectComponents(RenderContext &c, int layout)
{
    // task-8.65: superseded lazy initialization
    // static C3D_AttrInfo layouts[2];
    // static u32 fixedNormal[3];
    // static bool ready;
    // if (!ready) {
    //     BuildWorldAttributes(&layouts[0], false, false);
    //     BuildWorldAttributes(&layouts[1], true, false);
    //     const u32 values[4] = {f32tof24(0.0f), f32tof24(0.0f), f32tof24(127.0f), f32tof24(0.0f)};
    //     PortWorldPackFixed(values, fixedNormal);
    //     ready = true;
    // }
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
    // task-6.83: usable only right after the object rows
    wheelRowsUniform = WorldUniform("wheelRows");
    if (wheelRowsUniform != worldUniforms.normalMatrix + 3 || worldUniforms.normalMatrix != worldUniforms.modelview + 4)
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
    // task-55: stereoscopic off-axis shift uniform
    worldUniforms.stereoParams = WorldUniform("stereoParams");
}

// task-6.46: citro3d resends these on program binds
// - it resends only uniforms it once sent itself
// - direct writes alone would not count
void MarkWorldUniforms()
{
    const int floats[][2] = {
        {worldUniforms.modelview, 4},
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
        {worldUniforms.stereoParams, 1},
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

// task-6.100: this frame's world program
shaderProgram_s *WorldVariantProgram()
{
    if (gpuCost.world == WORLD_APART)
        return &worldApartProgram;
    if (gpuCost.world == WORLD_SHORT)
        return &worldShortProgram;
    return &worldProgram;
}

void UpdateIm2DProjection(RenderContext &c)
{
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

// task-54: scissor squeezed frontend Im2D to 4:3 band
void ApplyScissor(RenderContext &c, bool squeezed)
{
    if (gpuCost.viewSide < 1000)
        squeezed = false;
    if (c.native.scissorValid && c.native.scissorSqueezed == squeezed)
        return;
    if (c.direct.active)
        ExitDirect(c);
    if (squeezed)
        C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 40, 240, 360);
    else
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    c.native.scissorSqueezed = squeezed;
    c.native.scissorValid = true;
}

// Programs share one DVLP: switching skips code upload
// - the shared projection register is reloaded
// - attribute layouts differ per program
void UseProgram(RenderContext &c, ShaderProgram program)
{
    if (program == PROGRAM_IM2D) {
        UpdateIm2DProjection(c);
        // task-54: clip squeezed frontend Im2D to 4:3 columns
        ApplyScissor(c, !c.view.offscreenTarget && (im2dProjectionLeft < 0.0f || im2dProjectionRight > DISPLAY_WIDTH));
    } else {
        ApplyScissor(c, false);
    }
    if (program == c.activeProgram)
        return;
    // task-8.65: program changes break recording
    if (c.main)
        FarBreak(FAR_BREAK_PROGRAM);
    // task-6.46: citro3d binds programs
    ExitDirect(c);
    // task-64: superseded, single PROGRAM_PED check
    // if (c.activeProgram == PROGRAM_PED && program != PROGRAM_PED)
    //     UnbindPedLightEnv(c);
    bool wasPed = c.activeProgram == PROGRAM_PED || c.activeProgram == PROGRAM_SKIN_PED;
    bool isPed = program == PROGRAM_PED || program == PROGRAM_SKIN_PED;
    if (wasPed && !isPed)
        UnbindPedLightEnv(c);
    if (program == PROGRAM_WORLD) {
        // task-6.100: superseded, one world program
        // C3D_BindProgram(&worldProgram);
        C3D_BindProgram(WorldVariantProgram());
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_GRASS) {
        // task-6.78: same DVLP, attributes and outputs
        C3D_BindProgram(&grassProgram);
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_PED) {
        // task-61: per-fragment ped shader, shared world attributes
        C3D_BindProgram(&pedProgram);
        SetWorldAttributes();
        c.native.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    } else if (program == PROGRAM_SKIN_WORLD) {
        // task-64: dedicated GPU skinning shader (lit and shadow)
        C3D_BindProgram(&skinWorldProgram);
        SetSkinAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_SKIN;
    } else if (program == PROGRAM_SKIN_PED) {
        // task-64: dedicated GPU skinning shader (per-fragment ped lighting)
        C3D_BindProgram(&skinPedProgram);
        SetSkinAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_SKIN;
    } else {
        C3D_BindProgram(&im2dProgram);
        SetIm2DAttributes();
        c.native.vertexLayout = VERTEX_LAYOUT_SKIN;
    }
    c.activeProgram = program;
    c.native.fixedValid = false;
    c.native.cullValid = false;
    c.native.bufferValid = false;
    // Binding reloads shader bools and constants
    InvalidateUniformCache(c);
    if (c.main)
        PortCountersChange(PORT_CHANGE_PROGRAM);
    // task-6.78: grass shares the world projection
    ShaderProgram projection = program == PROGRAM_IM2D ? PROGRAM_IM2D : PROGRAM_WORLD;
    // task-6.78: superseded, one projection per program
    // if (projectionProgram != program) {
    if (c.projectionProgram != projection) {
        // task-6.46: superseded, citro3d only
        // C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform,
        //                  program == PROGRAM_WORLD ? &view.projection[0] : &im2dProjection);
        // task-6.78: superseded, by program
        // SetMatrixUniform(projectionUniform, program == PROGRAM_WORLD ? &view.projection[0] : &im2dProjection, 4);
        // projectionProgram = program;
        SetMatrixUniform(c, projectionUniform,
                         projection == PROGRAM_WORLD ? &c.view.projection[0] : &im2dProjection, 4);
        c.projectionProgram = projection;
        if (c.main)
            PortCountersUniforms(4);
    }
}

bool InitializeGraphics()
{
    if (graphicsOpen)
        return true;
    // task-5.15: superseded, BGR8 under the lower RGB565 picture
    // gfxInitDefault();
    // task-5.15: screens stay open from the diagnostics screen
    // - top stays BGR8, lower screen keeps its format
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();
    gfxSet3D(false);
    // task-6.1: superseded
    // if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
    if (!C3D_Init(GX_COMMAND_BUFFER_BYTES)) {
        gfxExit();
        return false;
    }
    if (!CreateWhiteTexture()) {
        C3D_Fini();
        gfxExit();
        return false;
    }
    topTarget = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!topTarget) {
        DeleteWhiteTexture();
        C3D_Fini();
        gfxExit();
        return false;
    }
    PortMemoryRenderTargetAlloc(TOP_TARGET_BYTES);
    C3D_RenderTargetSetOutput(topTarget, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
    // task-55: pre-allocate shared-depth right-eye colour buffer (375 KiB)
    topTargetRight = PortRenderTargetCreateSharedDepth(topTarget);
    if (topTargetRight)
        PortMemoryRenderTargetAlloc(TOP_TARGET_RIGHT_BYTES);

    // task-6.16: superseded
    // im2dDvlb = DVLB_ParseFile((u32 *)im2d_shbin, im2d_shbin_size);
    // if (!im2dDvlb || shaderProgramInit(&im2dProgram) != 0 ||
    //     shaderProgramSetVsh(&im2dProgram, &im2dDvlb->DVLE[0]) != 0) {
    im2dDvlb = DVLB_ParseFile((u32 *)shaders_shbin, shaders_shbin_size);
    // task-6.78: superseded, one size
    // transientBuffer = (RwUInt8 *)linearAlloc(TRANSIENT_BYTES);
    transientBuffer = (RwUInt8 *)linearAlloc(transientBytes);
    const char *failed = NULL;
    // task-6.97: the earlier entry when asked
    bool worldApart = worldApartRequested && im2dDvlb && im2dDvlb->numDVLE > DVLE_WORLD_APART;
    int worldEntry = worldApart ? DVLE_WORLD_APART : DVLE_WORLD;
    if (!im2dDvlb || im2dDvlb->numDVLE <= DVLE_WORLD)
        failed = "shader binary";
    else if (shaderProgramInit(&im2dProgram) != 0 ||
             shaderProgramSetVsh(&im2dProgram, PortShaderEntry(im2dDvlb, DVLE_IM2D)) != 0)
        failed = "im2d shader";
    // task-6.97: superseded, one world entry
    // else if (shaderProgramInit(&worldProgram) != 0 ||
    //          shaderProgramSetVsh(&worldProgram, PortShaderEntry(im2dDvlb, DVLE_WORLD)) != 0)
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
        if (topTargetRight) {
            C3D_RenderTargetDelete(topTargetRight);
            topTargetRight = NULL;
            PortMemoryRenderTargetFree(TOP_TARGET_RIGHT_BYTES);
        }
        C3D_RenderTargetDelete(topTarget);
        topTarget = NULL;
        PortMemoryRenderTargetFree(TOP_TARGET_BYTES);
        DeleteWhiteTexture();
        C3D_Fini();
        gfxExit();
        return false;
    }
    // task-6.78: optional; grass falls back without it
    grassProgramReady = im2dDvlb->numDVLE > DVLE_GRASS && shaderProgramInit(&grassProgram) == 0 &&
                        shaderProgramSetVsh(&grassProgram, PortShaderEntry(im2dDvlb, DVLE_GRASS)) == 0;
    if (grassProgramReady)
        grassBendUniform = shaderInstanceGetUniformLocation(grassProgram.vertexShader, "bend");
    grassProgramReady = grassProgramReady && grassBendUniform >= 0;
    if (!grassProgramReady)
        PortDiagFailure("renderer init", "grass shader", 0);
    // task-6.100: run-time world programs, optional
    worldVariantReady[WORLD_START] = true;
    worldVariantReady[WORLD_APART] =
        im2dDvlb->numDVLE > DVLE_WORLD_APART && shaderProgramInit(&worldApartProgram) == 0 &&
        shaderProgramSetVsh(&worldApartProgram, PortShaderEntry(im2dDvlb, DVLE_WORLD_APART)) == 0;
    worldVariantReady[WORLD_SHORT] =
        im2dDvlb->numDVLE > DVLE_WORLD_SHORT && shaderProgramInit(&worldShortProgram) == 0 &&
        shaderProgramSetVsh(&worldShortProgram, PortShaderEntry(im2dDvlb, DVLE_WORLD_SHORT)) == 0;
    // task-61: optional per-fragment ped lighting shader and light environment
    pedProgramReady = im2dDvlb->numDVLE > DVLE_PED && shaderProgramInit(&pedProgram) == 0 &&
                      shaderProgramSetVsh(&pedProgram, PortShaderEntry(im2dDvlb, DVLE_PED)) == 0;
    if (!pedProgramReady)
        PortDiagFailure("renderer init", "ped shader", 0);
    InitPedLightEnv();
    C3D_BindProgram(&im2dProgram);
    mainContext.activeProgram = PROGRAM_IM2D;
    mainContext.projectionProgram = PROGRAM_IM2D;
    FindWorldUniforms();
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
    // task-6.46: sent by the first citro3d update
    MarkWorldUniforms();
    BindTexture(mainContext, 1, &fogRamp);
    mainContext.view.eyes = 1;
    // task-55: superseded, both slots pointed to topTarget
    // mainContext.view.target[0] = mainContext.view.target[1] = topTarget;
    mainContext.view.target[0] = topTarget;
    mainContext.view.target[1] = topTargetRight ? topTargetRight : topTarget;
    mainContext.native.texture = NULL;
    InvalidateNativeState(mainContext);
    projectionUniform = shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "projection");
    im2dStereoUniform = shaderInstanceGetUniformLocation(im2dProgram.vertexShader, "stereoParams");
    // task-64: dedicated skin_shaders.shbin (optional, falls back to CPU skinning)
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
    // task-55: keep stereoscopic shader shifts zeroed on bind
    if (worldUniforms.stereoParams >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
    if (im2dStereoUniform >= 0 && im2dStereoUniform != worldUniforms.stereoParams)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, im2dStereoUniform, 0.0f, 0.0f, 0.0f, 0.0f);
    // task-6.1: superseded
    // Mtx_OrthoTilt(&im2dProjection, 0.0f, 400.0f, 0.0f, 240.0f, 0.0f, 1.0f, true);
    // RenderWare screen space: y grows downward
    Mtx_OrthoTilt(&im2dProjection, 0.0f, 400.0f, 240.0f, 0.0f, 0.0f, 1.0f, true);
    im2dProjectionLeft = 0.0f;
    im2dProjectionRight = DISPLAY_WIDTH;
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &im2dProjection);

    // task-6.16: superseded
    // C3D_AttrInfo *attributes = C3D_GetAttrInfo();
    // AttrInfo_Init(attributes);
    // AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 4);
    // AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 4);
    // AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
    SetIm2DAttributes();

    C3D_CullFace(GPU_CULL_NONE);
    C3D_SetViewport(0, 0, 240, 400);
    // task-54: viewport reset disables hardware scissor
    mainContext.native.scissorSqueezed = false;
    mainContext.native.scissorValid = true;
    fpsWindowStart = 0;
    fpsWindowFrames = 0;
    currentFps = 0.0f;
    graphicsOpen = true;
    PortDiagEvent("renderer", "citro3d 400x240");
    // task-64: report GPU skinning shader readiness and bone uniform slot
    char skinDetail[96];
    snprintf(skinDetail, sizeof(skinDetail), "world=%d ped=%d bones=c%d..c%d enabled=%d",
             skinWorldProgramReady ? 1 : 0, skinPedProgramReady ? 1 : 0, skinUniforms.boneMatrices,
             skinUniforms.boneMatrices + PORT_SKIN_MAX_PALETTE_BONES * 3 - 1, PortVfxGetGpuSkinning() ? 1 : 0);
    PortDiagEvent("gpu skin", skinDetail);
    // task-55: report stereo groundwork target, VRAM, and slider
    PortStereoUpdate(stereoState, osGet3DSliderState());
    char stereoDetail[160];
    snprintf(stereoDetail, sizeof(stereoDetail),
             "target=%s vramFree=%luKiB unif=%d/%d enabled=%d slider=%.3f active=%d",
             topTargetRight ? "375KiB(shared-depth)" : "none",
             (unsigned long)(vramSpaceFree() / 1024u), worldUniforms.stereoParams, im2dStereoUniform,
             stereoState.enabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
    PortDiagEvent("stereo", stereoDetail);
    // task-6.97: which world program runs
    // - apart: no wheel rows, so no sets
    if (worldApartRequested && !worldApart)
        PortDiagFailure("renderer init", "world apart shader", 0);
    PortDiagEvent("world program", worldApart ? "apart, rows per draw" : "sets, rows per vertex");
    PortDiagScreenText(PORT_TEXT_WORLD, worldApart ? "apart shader" : "sets shader");
    // task-6.101: brightness, from the colour table
    PortGammaStart();
    StartFarVerify();
    return true;
}

void ShutdownGraphics()
{
    if (!graphicsOpen)
        return;
    // task-8.65: no job outlives the renderer
    CollectFarList();
    // task-6.46: citro3d's context consistent
    ExitDirect(mainContext);
    // task-6.8: final cache totals
    // task-6.29: superseded one-argument form
    // PortTexCacheReport("shutdown");
    PortTexCacheReport("shutdown", false);
    if (frameActive) {
        C3D_FrameEnd(0);
        frameActive = false;
    }
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    ReleaseBloomTargets();
    for (std::map<RwRaster *, RasterData>::iterator item = rasterData.begin(); item != rasterData.end(); ++item)
        ReleaseRaster(item->second);
    rasterData.clear();
    DrainPendingRenderTargetDeletes();
    // task-6.110: no slot outlives its node
    memset(rasterSlots, 0, sizeof(rasterSlots));
    // task-6.112: the copy arena's figures, then freed
    CloseCopies();
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    mainContext.state.texture = NULL;
    mainContext.native.texture = NULL;
    InvalidateNativeState(mainContext);
    shaderProgramFree(&im2dProgram);
    shaderProgramFree(&worldProgram);
    shaderProgramFree(&grassProgram);
    // task-6.100: freeing an unloaded one is harmless
    shaderProgramFree(&worldApartProgram);
    shaderProgramFree(&worldShortProgram);
    // task-61: release per-fragment ped shader and light env
    UnbindPedLightEnv(mainContext);
    shaderProgramFree(&pedProgram);
    pedProgramReady = false;
    pedLightReady = false;
    // task-64: release dedicated GPU skinning shader binary
    shaderProgramFree(&skinWorldProgram);
    shaderProgramFree(&skinPedProgram);
    skinWorldProgramReady = false;
    skinPedProgramReady = false;
    if (skinDvlb) {
        DVLB_Free(skinDvlb);
        skinDvlb = NULL;
    }
    worldVariantReady[WORLD_APART] = worldVariantReady[WORLD_SHORT] = false;
    gpuCost.world = gpuCost.worldWanted = WORLD_START;
    grassProgramReady = false;
    DVLB_Free(im2dDvlb);
    mainContext.activeProgram = PROGRAM_NONE;
    mainContext.projectionProgram = PROGRAM_NONE;
    // task-6.101: the found colour table returns
    PortGammaStop();
    // task-55: delete shared-depth right target before primary
    if (topTargetRight) {
        C3D_RenderTargetDelete(topTargetRight);
        PortMemoryRenderTargetFree(TOP_TARGET_RIGHT_BYTES);
        topTargetRight = NULL;
    }
    C3D_RenderTargetDelete(topTarget);
    PortMemoryRenderTargetFree(TOP_TARGET_BYTES);
    topTarget = NULL;
    DeleteFogRamp();
    DeleteWhiteTexture();
    StopFarVerify();
    C3D_Fini();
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

// task-61: map RenderWare D3D stencil compare order to PICA GPU_TESTFUNC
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

// task-6.1: superseded
// void ApplyRenderState()
// {
//     RasterData *data = GetRasterData(state.texture);
//     C3D_TexBind(0, data && data->allocated ? &data->texture : NULL);
//     if (data && data->allocated) {
//         bool linear = state.filter == rwFILTERLINEAR || state.filter == rwFILTERMIPLINEAR ||
//                       state.filter == rwFILTERLINEARMIPNEAREST || state.filter == rwFILTERLINEARMIPLINEAR;
//         C3D_TexSetFilter(&data->texture, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
//         C3D_TexSetFilterMipmap(&data->texture,
//                                state.filter == rwFILTERMIPLINEAR || state.filter == rwFILTERLINEARMIPLINEAR
//                                    ? GPU_LINEAR : GPU_NEAREST);
//         C3D_TexSetWrap(&data->texture, WrapMode(state.addressU), WrapMode(state.addressV));
//     }
//
//     C3D_TexEnv *environment = C3D_GetTexEnv(0);
//     C3D_TexEnvInit(environment);
//     if (data && data->allocated) {
//         C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
//         C3D_TexEnvFunc(environment, C3D_Both, GPU_MODULATE);
//     } else {
//         C3D_TexEnvSrc(environment, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
//         C3D_TexEnvFunc(environment, C3D_Both, GPU_REPLACE);
//     }
//     for (int unit = 1; unit < 6; unit++) {
//         environment = C3D_GetTexEnv(unit);
//         C3D_TexEnvInit(environment);
//     }
//
//     bool blend = state.vertexAlpha || (data && data->alpha);
//     C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
//                    blend ? BlendFactor(state.sourceBlend) : GPU_ONE,
//                    blend ? BlendFactor(state.destBlend) : GPU_ZERO,
//                    blend ? BlendFactor(state.sourceBlend) : GPU_ONE,
//                    blend ? BlendFactor(state.destBlend) : GPU_ZERO);
//     bool alphaTest = state.alphaFunction != rwALPHATESTFUNCTIONALWAYS && (blend || (data && data->alpha));
//     C3D_AlphaTest(alphaTest, TestFunction(state.alphaFunction), (int)state.alphaReference);
//     C3D_DepthTest(state.depthTest, state.depthTest ? GPU_LEQUAL : GPU_ALWAYS,
//                   state.depthWrite ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
//     C3D_CullFace(GPU_CULL_NONE);
//     C3D_StencilTest(state.stencil, (GPU_TESTFUNC)(state.stencilFunction - rwSTENCILFUNCTIONNEVER),
//                     state.stencilReference, state.stencilMask, state.stencilWriteMask);
//     C3D_StencilOp(StencilOperation(state.stencilFail), StencilOperation(state.stencilZFail),
//                   StencilOperation(state.stencilPass));
// }

// Bind a texture, never NULL
// - citro3d reads a unit's type through the pointer
// - a NULL there aborts on the console
void BindTexture(RenderContext &c, int unit, C3D_Tex *texture)
{
    // task-6.46: superseded, citro3d only
    // C3D_TexBind(unit, texture ? texture : &whiteTexture);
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
// task-8.65: resolved texture and sampler words
struct ResolvedTexture {
    C3D_Tex *texture;
    u32 param;
    u32 previousParam;
    u32 address;
    bool alpha;
    bool allocated;
    // task-6.22: ignore render-target alpha on opaque copies
    bool opaqueTex;
};

// task-8.65: superseded
// DrawTexture StateTexture(RenderContext &c)
// {
//     DrawTexture texture = {GetRasterData(c.state.texture), c.state.filter, c.state.addressU, c.state.addressV};
//     return texture;
void StateTexture(const RenderContext &c, DrawTexture &texture)
{
    texture.data = GetRasterData(c.state.texture);
    texture.filter = c.state.filter;
    texture.addressU = c.state.addressU;
    texture.addressV = c.state.addressV;
}

// task-8.65: superseded
// ResolvedTexture ResolveTexture(const DrawTexture &source)
// {
//     ResolvedTexture resolved;
// task-8.65: resolve and mutate the sampler
void ResolveTexture(const DrawTexture &source, ResolvedTexture &resolved)
{
    RasterData *data = source.data;
    resolved.texture = data && data->allocated ? &data->texture : &whiteTexture;
    resolved.previousParam = resolved.texture->param;
    resolved.alpha = data && data->alpha;
    resolved.allocated = data && data->allocated;
    resolved.opaqueTex = data && data->cameraCopy && !data->alpha;
    if (resolved.texture != &whiteTexture) {
        // task-51: superseded
        // bool linear = source.filter == rwFILTERLINEAR || source.filter == rwFILTERMIPLINEAR ||
        //               source.filter == rwFILTERLINEARMIPNEAREST || source.filter == rwFILTERLINEARMIPLINEAR;
        // C3D_TexSetFilter(resolved.texture, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
        // C3D_TexSetFilterMipmap(resolved.texture,
        //                        source.filter == rwFILTERMIPLINEAR || source.filter == rwFILTERLINEARMIPLINEAR
        //                            ? GPU_LINEAR : GPU_NEAREST);
        bool linear = source.filter == rwFILTERLINEAR || source.filter == rwFILTERMIPLINEAR ||
                      source.filter == rwFILTERLINEARMIPLINEAR;
        bool mipLinear = source.filter == rwFILTERLINEARMIPNEAREST || source.filter == rwFILTERLINEARMIPLINEAR;
        C3D_TexSetFilter(resolved.texture, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
        C3D_TexSetFilterMipmap(resolved.texture, mipLinear ? GPU_LINEAR : GPU_NEAREST);
        if (data && data->cameraCopy)
            C3D_TexSetWrap(resolved.texture, WrapMode(source.addressV), WrapMode(source.addressU));
        else
            C3D_TexSetWrap(resolved.texture, WrapMode(source.addressU), WrapMode(source.addressV));
    }
    resolved.param = resolved.texture->param;
    resolved.address = osConvertVirtToPhys(resolved.texture->data);
}

// task-8.65: bind resolved texture words
void ApplyTexture(RenderContext &c, const ResolvedTexture &resolved)
{
    C3D_Tex *texture = resolved.texture;
    // Sampler changes need a rebind too
    if (!c.native.textureValid || texture != c.native.texture || resolved.param != resolved.previousParam) {
        if (c.direct.active) {
            c.boundUnits |= (u8)BIT(0);
            EmitTextureWords(c, 0, texture, resolved.param, resolved.address);
        } else {
            BindTexture(c, 0, texture);
        }
        c.native.texture = texture;
        c.native.textureValid = true;
        if (c.main)
            PortCountersChange(PORT_CHANGE_TEXTURE);
    }
}

// task-6.16: superseded
// // TEV and cull mode never vary
// void ApplyFixedState()
// {
//     if (native.fixedValid)
//         return;
//     C3D_TexEnv *environment = C3D_GetTexEnv(0);
//     C3D_TexEnvInit(environment);
//     C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
//     C3D_TexEnvFunc(environment, C3D_Both, GPU_MODULATE);
//     for (int unit = 1; unit < 6; unit++) {
//         environment = C3D_GetTexEnv(unit);
//         C3D_TexEnvInit(environment);
//     }
//     C3D_CullFace(GPU_CULL_NONE);
//     native.fixedValid = true;
// }

// RenderWare ARGB to TEV 0xAABBGGRR
u32 CombinerColor(RwUInt32 argb)
{
    return (argb & 0xff00ff00) | ((argb >> 16) & 0xff) | ((argb & 0xff) << 16);
}

// TEV chain, explicit per stage
// - stage 0: texture 0 times vertex colour
// - stage 1: fog, toward the fog colour by unit 1
// - stages 2-5 pass through
// task-6.85: stages 1-3 back from the kept base
// - after the car pass chain; base current
void RestoreBaseStages(RenderContext &c)
{
    for (int unit = 1; unit < 4; unit++)
        SetStage(c, unit, c.baseStages[unit]);
    c.passStages = false;
    if (c.main)
        PortCountersChange(PORT_CHANGE_COMBINER);
}

// task-6.100: fog asked and its stage on
bool FogStage(RenderContext &c)
{
    return c.state.fog && PortDrawPassOn(PORT_PASS_FOG);
}

void ApplyCombiner(RenderContext &c, bool fog, bool world, bool opaqueTex = false)
{
    RwUInt32 fogColor = fog ? c.state.fogColor : 0;
    // Debug modes differ per program: no cache
    // task-6.85: superseded, pass chain left for others
    // if (!RENDER_DEBUG && native.fixedValid && native.fog == fog && native.fogColor == fogColor)
    //     return;
    // task-6.22: superseded
    // if (!RENDER_DEBUG && c.native.fixedValid && c.native.fog == fog && c.native.fogColor == fogColor) {
    if (!RENDER_DEBUG && c.native.fixedValid && c.native.fog == fog && c.native.fogColor == fogColor &&
        c.native.opaqueTex == opaqueTex) {
        // World draws: ApplyPass keeps or restores
        if (c.passStages && !world)
            RestoreBaseStages(c);
        return;
    }
    // task-6.46: superseded, citro3d's stages written in place
    // C3D_TexEnv *environment = C3D_GetTexEnv(0);
    // - stages built here, then SetStage
    C3D_TexEnv stages[6];
    C3D_TexEnv *environment = &stages[0];
    C3D_TexEnvInit(environment);
    if (opaqueTex) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvSrc(environment, C3D_Alpha, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_Alpha, GPU_REPLACE);
    } else {
        C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_Both, GPU_MODULATE);
    }
    if (world && RENDER_DEBUG == 2) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_REPLACE);
    } else if (world && RENDER_DEBUG == 3) {
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_REPLACE);
    } else if (world && RENDER_DEBUG == 5) {
        // Fog amount as grey, opaque
        C3D_TexEnvSrc(environment, C3D_Both, GPU_TEXTURE1, GPU_CONSTANT, GPU_CONSTANT);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
        C3D_TexEnvSrc(environment, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
        C3D_TexEnvFunc(environment, C3D_Both, GPU_REPLACE);
        C3D_TexEnvColor(environment, 0xffffffff);
        fog = false;
    }
    // task-6.46: superseded
    // environment = C3D_GetTexEnv(1);
    environment = &stages[1];
    C3D_TexEnvInit(environment);
    if (fog) {
        // fog * amount + previous * (1 - amount)
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE1);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerColor(fogColor));
    }
    // task-6.46: superseded
    // for (int unit = 2; unit < 6; unit++) {
    //     environment = C3D_GetTexEnv(unit);
    //     C3D_TexEnvInit(environment);
    // }
    for (int unit = 2; unit < 6; unit++)
        C3D_TexEnvInit(&stages[unit]);
    for (int unit = 0; unit < 6; unit++)
        SetStage(c, unit, stages[unit]);
    // task-6.85: the base, for RestoreBaseStages
    memcpy(c.baseStages + 1, stages + 1, 3 * sizeof(C3D_TexEnv));
    c.passStages = false;
    c.native.fog = fog;
    c.native.fogColor = fogColor;
    c.native.opaqueTex = opaqueTex;
    c.native.fixedValid = true;
    if (c.main)
        PortCountersChange(PORT_CHANGE_COMBINER);
}

// task-61: TEV chain for PICA200 per-fragment ped lighting + Fresnel rim
void ApplyPedCombiner(RenderContext &c, bool fog, bool opaqueTex, RwUInt32 rimColor)
{
    RwUInt32 fogColor = fog ? c.state.fogColor : 0;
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
    // task-6.46: superseded, citro3d only
    // C3D_CullFace(mode);
    SetCull(c, mode);
    c.native.cullMode = mode;
    c.native.cullValid = true;
    if (c.main)
        PortCountersChange(PORT_CHANGE_CULL);
}

// task-6.16: superseded head; body continues below
// void ApplyRenderState()
// {
//     RasterData *data = GetRasterData(state.texture);
//     ApplyTexture(data);
//     ApplyFixedState();

// task-8.65: apply resolved render state
void ApplyResolvedRenderState(RenderContext &c, const ResolvedTexture &texture, bool world, bool fog,
                              GPU_CULLMODE cull, bool blendPass)
{
    ApplyTexture(c, texture);
    // task-6.22: superseded
    // ApplyCombiner(c, fog, world);
    ApplyCombiner(c, fog, world, texture.opaqueTex);
    ApplyCull(c, cull);

    bool blend = c.state.vertexAlpha || texture.alpha;
    // task-6.100: superseded, blending always on
    // GPU_BLENDFACTOR sourceBlend = blend ? BlendFactor(state.sourceBlend) : GPU_ONE;
    // GPU_BLENDFACTOR destBlend = blend ? BlendFactor(state.destBlend) : GPU_ZERO;
    // - world draws opaque when switched off
    bool blended = blend && blendPass;
    GPU_BLENDFACTOR sourceBlend = blended ? BlendFactor(c.state.sourceBlend) : GPU_ONE;
    GPU_BLENDFACTOR destBlend = blended ? BlendFactor(c.state.destBlend) : GPU_ZERO;
    if (!c.native.blendValid || sourceBlend != c.native.sourceBlend || destBlend != c.native.destBlend) {
        // task-6.46: superseded, citro3d only
        // C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, sourceBlend, destBlend, sourceBlend, destBlend);
        SetBlend(c, sourceBlend, destBlend);
        c.native.sourceBlend = sourceBlend;
        c.native.destBlend = destBlend;
        c.native.blendValid = true;
        if (c.main)
            PortCountersChange(PORT_CHANGE_BLEND);
    }

    bool alphaTest = c.state.alphaFunction != rwALPHATESTFUNCTIONALWAYS && (blend || texture.alpha);
    GPU_TESTFUNC alphaFunction = TestFunction(c.state.alphaFunction);
    int alphaReference = (int)c.state.alphaReference;
    if (!c.native.alphaValid || alphaTest != c.native.alphaTest || alphaFunction != c.native.alphaFunction ||
        alphaReference != c.native.alphaReference) {
        // task-6.46: superseded, citro3d only
        // C3D_AlphaTest(alphaTest, alphaFunction, alphaReference);
        SetAlphaTest(c, alphaTest, alphaFunction, alphaReference);
        c.native.alphaTest = alphaTest;
        c.native.alphaFunction = alphaFunction;
        c.native.alphaReference = alphaReference;
        c.native.alphaValid = true;
        if (c.main)
            PortCountersChange(PORT_CHANGE_ALPHA);
    }

    // task-6.16: superseded
    // GPU_TESTFUNC depthFunction = state.depthTest ? GPU_LEQUAL : GPU_ALWAYS;
    // Depth is reversed: near 1, far 0
    GPU_TESTFUNC depthFunction = c.state.depthTest ? GPU_GEQUAL : GPU_ALWAYS;
    // task-60: superseded
    // GPU_WRITEMASK writeMask = c.state.depthWrite ? GPU_WRITE_ALL : GPU_WRITE_COLOR;
    GPU_WRITEMASK writeMask =
        (GPU_WRITEMASK)((c.state.colorWriteMask & GPU_WRITE_COLOR) | (c.state.depthWrite ? GPU_WRITE_DEPTH : 0));
    if (!c.native.depthValid || c.state.depthTest != c.native.depthTest || depthFunction != c.native.depthFunction ||
        writeMask != c.native.writeMask) {
        // task-6.46: superseded, citro3d only
        // C3D_DepthTest(state.depthTest, depthFunction, writeMask);
        SetDepthTest(c, c.state.depthTest, depthFunction, writeMask);
        c.native.depthTest = c.state.depthTest;
        c.native.depthFunction = depthFunction;
        c.native.writeMask = writeMask;
        c.native.depthValid = true;
        if (c.main)
            PortCountersChange(PORT_CHANGE_DEPTH);
    }

    // task-61: superseded
    // GPU_TESTFUNC stencilFunction = (GPU_TESTFUNC)(c.state.stencilFunction - rwSTENCILFUNCTIONNEVER);
    GPU_TESTFUNC stencilFunction = StencilFunction(c.state.stencilFunction);
    GPU_STENCILOP stencilFail = StencilOperation(c.state.stencilFail);
    GPU_STENCILOP stencilZFail = StencilOperation(c.state.stencilZFail);
    GPU_STENCILOP stencilPass = StencilOperation(c.state.stencilPass);
    // task-61: superseded
    // int stencilMask = (int)c.state.stencilMask;
    // int stencilWriteMask = (int)c.state.stencilWriteMask;
    int stencilReference = c.state.stencilReference & 0xff;
    int stencilMask = (int)(c.state.stencilMask & 0xff);
    int stencilWriteMask = (int)(c.state.stencilWriteMask & 0xff);
    if (!c.native.stencilValid || c.state.stencil != c.native.stencil || stencilFunction != c.native.stencilFunction ||
        stencilReference != c.native.stencilReference || stencilMask != c.native.stencilMask ||
        stencilWriteMask != c.native.stencilWriteMask || stencilFail != c.native.stencilFail ||
        stencilZFail != c.native.stencilZFail || stencilPass != c.native.stencilPass) {
        // task-6.46: superseded, citro3d only
        // C3D_StencilTest(state.stencil, stencilFunction, state.stencilReference, stencilMask, stencilWriteMask);
        // C3D_StencilOp(stencilFail, stencilZFail, stencilPass);
        SetStencil(c, c.state.stencil, stencilFunction, stencilReference, stencilMask, stencilWriteMask, stencilFail,
                   stencilZFail, stencilPass);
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

// task-8.65: resolve legacy render-state inputs
void ApplyRenderState(RenderContext &c, const DrawTexture &texture, bool world)
{
    GPU_CULLMODE cull = world ? CullMode(c.state.cullMode) : GPU_CULL_NONE;
    if (world && vpath.cull)
        cull = vpath.cull == 1 ? CullMode(rwCULLMODECULLBACK) : GPU_CULL_NONE;
    ResolvedTexture resolved;
    ResolveTexture(texture, resolved);
    ApplyResolvedRenderState(c, resolved, world, world && FogStage(c), cull,
                             !world || PortDrawPassOn(PORT_PASS_BLEND));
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

// task-6.22: active rotated camera copy layout, or NULL
const PortCameraCopyLayout *CameraCopyLayout(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->cameraCopy ? &data->copyLayout : NULL;
}

bool HasCameraCopy(RwRaster *raster)
{
    return CameraCopyLayout(raster) != NULL;
}

// task-62: backed offscreen render-target raster (shadow cameras)
bool HasOffscreenTarget(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->offscreenTarget != NULL;
}

// task-55: clamp Im2D rhw to finite f24 range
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
    // task-55: superseded, hardcoded 1.0f ignored rhw
    // C3D_ImmSendAttrib(input->x, input->y, input->z, 1.0f);
    C3D_ImmSendAttrib(input->x, input->y, input->z, SafeIm2DRhw(input->rhw));
    C3D_ImmSendAttrib(((input->emissiveColor >> 16) & 0xff) / 255.0f,
                      ((input->emissiveColor >> 8) & 0xff) / 255.0f,
                      (input->emissiveColor & 0xff) / 255.0f,
                      ((input->emissiveColor >> 24) & 0xff) / 255.0f);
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

// task-6.69: an Im2D vertex as its loaders read it
struct Im2DBufferVertex {
    float position[4];
    float color[4];
    float texCoord[2];
};

// task-6.69: the value f32tof24 sends, as a float
// - immediate and buffer draws then get equal inputs
// - beyond the f24 range: signed zero or infinity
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

// task-6.69: source vertex of list vertex i
// - fans and strips become lists, triangle by triangle
// - strip triangles keep their alternating order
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

// task-6.15: one screen pixel in Im2D X units
float Im2DPixelX()
{
    if (im2dProjectionOffscreen)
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
    // task-55: superseded, hardcoded 1.0f ignored rhw
    // vertex.position[3] = 1.0f;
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

// task-6.69: Im2D vertices from the transient ring
// - sending them one by one took 2.7 ms a frame
// - every draw a triangle list: Azahar misdrew fans
// - false when the ring is full
bool DrawIm2DBuffer(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices,
                    const RwImVertexIndex *indices, RwInt32 count)
{
    // task-6.15: superseded
    // RwInt32 triangles = type == rwPRIMTYPETRILIST ? count / 3 : count - 2;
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

// task-6.69: one Im2D draw, buffered unless switched off
// - indices: NULL for a plain primitive
void DrawIm2D(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, const RwImVertexIndex *indices,
              RwInt32 count)
{
    if (im2dBuffer && DrawIm2DBuffer(c, type, vertices, indices, count))
        return;
    // task-6.62: counted; the old path draws it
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

// task-6.69: primitive types received, session totals
// - Im2D by RwPrimitiveType; Im3D from the pipeline
unsigned long im2dTypes[rwPRIMTYPEPOINTLIST + 1];
unsigned long im3dTypes[rwPRIMTYPEPOINTLIST + 1];

void CountType(unsigned long *types, RwPrimitiveType type)
{
    types[type >= rwPRIMTYPELINELIST && type <= rwPRIMTYPEPOINTLIST ? type : 0]++;
}

// A camera texture without a copy holds no image
// - task-6.22: RasterRenderFast fills post-effect copies
bool CameraTexture(RwRaster *raster)
{
    while (raster && raster->parent && raster->parent != raster)
        raster = raster->parent;
    return raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
}

// Skip and count a camera-texture draw lacking a copy
bool SkipCameraTexture(RenderContext &c, RwRaster *raster)
{
    // task-6.22: superseded
    // if (!CameraTexture(raster))
    //     return false;
    // task-62: superseded, backed offscreen shadow RTs are sampled too
    // if (!CameraTexture(raster) || HasCameraCopy(raster))
    //     return false;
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

// Add one filter quad's term to k
// - term: copy * colour * alpha
// - the copy is opaque, sampled 1:1
// - task-6.22: fallback when no camera copy exists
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
        if (c.debugFilter.sources < 2)
            c.debugFilter.source[c.debugFilter.sources] = color;
        c.debugFilter.sources++;
    }
    return true;
}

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

// task-6.100: the 3D view shrunk about its centre
// - side in thousandths: pixels go as its square
// - draws, triangles and vertices unchanged
void ApplyViewSide()
{
    if (gpuCost.viewSide >= 1000)
        return;
    int width = (int)(240 * gpuCost.viewSide / 1000);
    int height = (int)(400 * gpuCost.viewSide / 1000);
    C3D_SetViewport((240 - width) / 2, (400 - height) / 2, width, height);
    // task-54: viewport reset disables hardware scissor
    mainContext.native.scissorSqueezed = false;
    mainContext.native.scissorValid = true;
}

// task-6.100: blended screens over the frame
// - white at alpha 16, no depth test, no texture
// - through citro3d, counted as Im2D draws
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
}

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
    // task-6.46: the filter draws through citro3d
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
        if (RENDER_DEBUG && c.debugFilter.quads < MAX_FILTER_QUADS)
            c.debugFilter.quad[c.debugFilter.quads++] = color;
    }
    if (RENDER_DEBUG)
        memcpy(c.debugFilter.k, c.colourFilter.k, sizeof(c.debugFilter.k));
    // Mode 9: quad colours as corner patches
    if (RENDER_DEBUG == 9) {
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        for (unsigned quad = 0; quad < c.debugFilter.quads && ReserveCommands(c, 6); quad++)
            DrawDebugPatch(c, 8.0f * quad, c.debugFilter.quad[quad]);
    }
    c.state = saved;
}

// task-6.130: the immediate-mode blend test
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

// task-6.130: count or drop one blended Im2D draw
bool MeterIm2D(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, const RwImVertexIndex *indices,
               RwUInt32 count, float *measured = NULL)
{
    if (c.view.offscreenTarget)
        return true;
    if (!FxBlended(c.state, c.state.vertexAlpha))
        return true;
    PortFxClass cls = FxClass();
    // task-6.15: superseded
    // unsigned triangles = FxTriangles(type, count);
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
        // task-6.130: RenderWare row vectors: x right, y up, z at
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
    // task-8.65: Im2D breaks recording
    if (c.main)
        FarBreak(FAR_BREAK_IM);
    CountType(im2dTypes, type);
    if (!frameActive || !vertices || !indices || numVertices <= 0 || numIndices <= 0 || numVertices > MAX_VERTICES ||
        numIndices > MAX_INDICES)
        return FALSE;
    // task-6.15: superseded
    // // task-6.130: indexed lines count without fill
    // if (type == rwPRIMTYPELINELIST || type == rwPRIMTYPEPOLYLINE) {
    //     if (!MeterIm2D(c, type, vertices, indices, (RwUInt32)numIndices))
    //         return TRUE;
    //     return FALSE;
    // }
    // if (type != rwPRIMTYPETRILIST && type != rwPRIMTYPETRISTRIP && type != rwPRIMTYPETRIFAN)
    //     return FALSE;
    if (!PortIm2DSupportedPrimitive(type))
        return FALSE;
    for (RwInt32 i = 0; i < numIndices; i++)
        if (indices[i] >= numVertices)
            return FALSE;
    // task-6.15: skip offscreen camera-texture targets
    if (c.view.offscreen) {
        c.frameStats.offscreen++;
        return TRUE;
    }
    // task-6.130: class switches skip the whole draw
    float filterScreens = 0.0f;
    if (!MeterIm2D(c, type, vertices, indices, (RwUInt32)numIndices, &filterScreens))
        return TRUE;
    bool expanded = PortIm2DIsExpandedPrimitive(type);
    RwInt32 submitted = expanded ? PortIm2DTriangleCount(type, numIndices) * 3 : numIndices;
    if (expanded && submitted <= 0)
        return TRUE;
    GPU_Primitive_t gpuType = expanded ? GPU_TRIANGLES : PrimitiveType(type);
    // task-6.27: filter quads become one multiply
    // task-6.130: the merged second quad adds no fill
    bool filterPending = c.colourFilter.pending;
    if (DeferColourFilter(c, type, vertices, numVertices, indices, numIndices)) {
        if (filterPending)
            PortFxClassFill(FxClass(), -filterScreens);
        return TRUE;
    }
    FlushColourFilter(c);
    // task-6.46: Im2D draws through citro3d
    ExitDirect(c);
    if (!ReserveCommands(c, submitted))
        return FALSE;
    if (SkipCameraTexture(c, c.state.texture))
        return TRUE;
    // task-6.16: superseded
    // ApplyRenderState();
    UseProgram(c, PROGRAM_IM2D);
    DrawTexture texture;
    StateTexture(c, texture);
    ApplyRenderState(c, texture, false);
    // task-6.69: superseded by DrawIm2D
    // C3D_ImmDrawBegin(PrimitiveType(type));
    // for (RwInt32 i = 0; i < numIndices; i++)
    //     SendVertex(&vertices[indices[i]]);
    // C3D_ImmDrawEnd();
    DrawIm2D(c, type, vertices, indices, numIndices);
    if (c.main)
        PortCountersDraw(gpuType, (unsigned)submitted, (unsigned)submitted, true);
    NoteDraw(c, gpuType, (u32)submitted, c.state.texture);
    return TRUE;
}

RwBool SubmitPrimitive(RenderContext &c, RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices)
{
    // task-8.65: Im2D breaks recording
    if (c.main)
        FarBreak(FAR_BREAK_IM);
    CountType(im2dTypes, type);
    if (!frameActive || !vertices || numVertices <= 0 || numVertices > MAX_VERTICES)
        return FALSE;
    // task-6.15: superseded
    // if (type == rwPRIMTYPELINELIST || type == rwPRIMTYPEPOLYLINE) {
    //     // task-6.130: plain lines count without fill
    //     if (!MeterIm2D(c, type, vertices, NULL, (RwUInt32)numVertices))
    //         return TRUE;
    //     return FALSE;
    // }
    // if (type != rwPRIMTYPETRILIST && type != rwPRIMTYPETRISTRIP && type != rwPRIMTYPETRIFAN)
    //     return FALSE;
    if (!PortIm2DSupportedPrimitive(type))
        return FALSE;
    // task-6.15: skip offscreen camera-texture targets
    if (c.view.offscreen) {
        c.frameStats.offscreen++;
        return TRUE;
    }
    // task-6.130: class switches skip the whole draw
    if (!MeterIm2D(c, type, vertices, NULL, (RwUInt32)numVertices))
        return TRUE;
    bool expanded = PortIm2DIsExpandedPrimitive(type);
    RwInt32 submitted = expanded ? PortIm2DTriangleCount(type, numVertices) * 3 : numVertices;
    if (expanded && submitted <= 0)
        return TRUE;
    GPU_Primitive_t gpuType = expanded ? GPU_TRIANGLES : PrimitiveType(type);
    FlushColourFilter(c);
    // task-6.46: Im2D draws through citro3d
    ExitDirect(c);
    if (!ReserveCommands(c, submitted))
        return FALSE;
    if (SkipCameraTexture(c, c.state.texture))
        return TRUE;
    // task-6.16: superseded
    // ApplyRenderState();
    UseProgram(c, PROGRAM_IM2D);
    DrawTexture texture;
    StateTexture(c, texture);
    ApplyRenderState(c, texture, false);
    // task-6.69: superseded by DrawIm2D
    // C3D_ImmDrawBegin(PrimitiveType(type));
    // for (RwInt32 i = 0; i < numVertices; i++)
    //     SendVertex(&vertices[i]);
    // C3D_ImmDrawEnd();
    DrawIm2D(c, type, vertices, NULL, numVertices);
    if (c.main)
        PortCountersDraw(gpuType, (unsigned)submitted, (unsigned)submitted, true);
    NoteDraw(c, gpuType, (u32)submitted, c.state.texture);
    return TRUE;
}

RwBool Im2DLine(RwIm2DVertex *vertices, RwInt32 numVertices, RwInt32 first, RwInt32 second)
{
    // task-6.15: superseded
    // // task-6.69: lines are counted, not drawn
    // CountType(im2dTypes, rwPRIMTYPELINELIST);
    // // task-6.130: blended lines count without fill
    // MeterIm2D(mainContext, rwPRIMTYPELINELIST, vertices, NULL, 2);
    // (void)numVertices;
    // (void)first;
    // (void)second;
    // return TRUE;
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
    // task-6.69: superseded, untimed
    // return SubmitIndexed(rwPRIMTYPETRILIST, vertices, numVertices, indices, 3);
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D,
                result = SubmitIndexed(mainContext, rwPRIMTYPETRILIST, vertices, numVertices, indices, 3));
    return result;
}

RwBool Im2DPrimitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices)
{
    // task-6.69: superseded, untimed
    // return SubmitPrimitive(type, vertices, numVertices);
    RwBool result = FALSE;
    PORT_RENDER(PORT_RENDER_IM2D, result = SubmitPrimitive(mainContext, type, vertices, numVertices));
    return result;
}

RwBool Im2DIndexedPrimitive(RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices,
                            RwImVertexIndex *indices, RwInt32 numIndices)
{
    // task-6.69: superseded, untimed
    // return SubmitIndexed(type, vertices, numVertices, indices, numIndices);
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
        break;
    case rwRENDERSTATEDESTBLEND:
        mainContext.state.destBlend = (RwBlendFunction)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATEVERTEXALPHAENABLE:
        mainContext.state.vertexAlpha = value != NULL;
        break;
    case rwRENDERSTATEZTESTENABLE:
        mainContext.state.depthTest = value != NULL;
        break;
    case rwRENDERSTATEZWRITEENABLE:
        mainContext.state.depthWrite = value != NULL;
        break;
    case rwRENDERSTATESHADEMODE:
        mainContext.state.shadeMode = (RwShadeMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATECULLMODE:
        mainContext.state.cullMode = (RwCullMode)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATEALPHATESTFUNCTION:
        mainContext.state.alphaFunction = (RwAlphaTestFunction)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATEALPHATESTFUNCTIONREF:
        mainContext.state.alphaReference = (RwUInt32)(u_native)value;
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
        break;
    case rwRENDERSTATESTENCILFUNCTION:
        mainContext.state.stencilFunction = (RwStencilFunction)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILFUNCTIONREF:
        mainContext.state.stencilReference = (RwInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILFUNCTIONMASK:
        mainContext.state.stencilMask = (RwUInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILFUNCTIONWRITEMASK:
        mainContext.state.stencilWriteMask = (RwUInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILFAIL:
        mainContext.state.stencilFail = (RwStencilOperation)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILZFAIL:
        mainContext.state.stencilZFail = (RwStencilOperation)(RwInt32)(u_native)value;
        break;
    case rwRENDERSTATESTENCILPASS:
        mainContext.state.stencilPass = (RwStencilOperation)(RwInt32)(u_native)value;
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
        // task-62: untitled offscreen RT matches direct texture (u, v) 1:1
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
    // task-60: camera zShift reversed-depth bias for LOD pass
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
    // task-6.112: the clip step, every vertex at (2,2,2,1)
    // - beyond x, y and the far plane
    // - the same draws, no triangle rasterised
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
    // Render-target cameras are TASK-6.4
    RwRaster *raster = RwCameraGetRaster(camera);
    // task-62: superseded, backed offscreen targets draw normally
    // c.view.offscreen = raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
    c.view.offscreen = !c.view.offscreenTarget && raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
    c.view.valid = !c.view.offscreen;
    c.objectValid = false;
    // task-6.78: superseded, world only
    // if (activeProgram == PROGRAM_WORLD) {
    // task-61: superseded
    // if (c.activeProgram == PROGRAM_WORLD || c.activeProgram == PROGRAM_GRASS) {
    // task-64: superseded, lacked skin shader programs
    // if (c.activeProgram == PROGRAM_WORLD || c.activeProgram == PROGRAM_GRASS || c.activeProgram == PROGRAM_PED) {
    if (c.activeProgram == PROGRAM_WORLD || c.activeProgram == PROGRAM_GRASS || c.activeProgram == PROGRAM_PED ||
        IsSkinProgram(c.activeProgram)) {
        // task-6.46: superseded, citro3d only
        // C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &view.projection[0]);
        SetMatrixUniform(c, projectionUniform, &c.view.projection[0], 4);
        c.projectionProgram = PROGRAM_WORLD;
        if (c.main)
            PortCountersUniforms(4);
    } else if (c.projectionProgram == PROGRAM_WORLD) {
        c.projectionProgram = PROGRAM_NONE;
    }
}

// Object matrix composed on the CPU
// - float32 camera-relative translation
// - PICA float24 then sees small values only
// task-6.70: superseded, composed before the compare
// void SetObjectMatrix(const float model[3][3], const float translation[3])
// {
//     C3D_Mtx modelview;
//     C3D_Mtx normal;
//     Mtx_Identity(&modelview);
//     Mtx_Identity(&normal);
//     for (int i = 0; i < 3; i++) {
//         float m[4];
//         for (int j = 0; j < 3; j++)
//             m[j] = view.rotation[i][0] * model[j][0] + view.rotation[i][1] * model[j][1] +
//                    view.rotation[i][2] * model[j][2];
//         m[3] = view.rotation[i][0] * translation[0] + view.rotation[i][1] * translation[1] +
//                view.rotation[i][2] * translation[2];
//         modelview.r[i].x = m[0];
//         modelview.r[i].y = m[1];
//         modelview.r[i].z = m[2];
//         modelview.r[i].w = m[3];
//         normal.r[i].x = model[0][i];
//         normal.r[i].y = model[1][i];
//         normal.r[i].z = model[2][i];
//         normal.r[i].w = 0.0f;
//     }
//     if (objectValid && !memcmp(&modelview, &objectModelview, sizeof(modelview)) &&
//         !memcmp(&normal, &objectNormal, sizeof(normal)))
//         return;
//     objectModelview = modelview;
//     objectNormal = normal;
//     objectValid = true;
//     // task-6.46: superseded, citro3d only
//     // C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, worldUniforms.modelview, &modelview);
//     // C3D_FVUnifMtx3x4(GPU_VERTEX_SHADER, worldUniforms.normalMatrix, &normal);
//     SetMatrixUniform(worldUniforms.modelview, &modelview, 4);
//     SetMatrixUniform(worldUniforms.normalMatrix, &normal, 3);
//     PortCountersUniforms(7);
// }

// task-6.70: inputs compared, one upload
// - same inputs in one view give the same rows
// - rows: modelview 0-3, then normal 0-2
// task-6.60: fold per-model scale and offset into modelview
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
    C3D_FVec rows[10];
    float cameraNormal[3][3];
    PortCameraNormalMatrix(c.view.rotation, model, cameraNormal);
    for (int i = 0; i < 3; i++) {
        float m[4];
        for (int j = 0; j < 3; j++)
            m[j] = c.view.rotation[i][0] * scaledModel[j][0] + c.view.rotation[i][1] * scaledModel[j][1] +
                   c.view.rotation[i][2] * scaledModel[j][2];
        m[3] = c.view.rotation[i][0] * shiftedTranslation[0] + c.view.rotation[i][1] * shiftedTranslation[1] +
               c.view.rotation[i][2] * shiftedTranslation[2];
        rows[i].x = m[0];
        rows[i].y = m[1];
        rows[i].z = m[2];
        rows[i].w = m[3];
        rows[4 + i].x = model[0][i];
        rows[4 + i].y = model[1][i];
        rows[4 + i].z = model[2][i];
        rows[4 + i].w = 0.0f;
        rows[7 + i] = FVec4_New(cameraNormal[i][0], cameraNormal[i][1], cameraNormal[i][2], 0.0f);
    }
    // As Mtx_Identity's last row
    rows[3].x = 0.0f;
    rows[3].y = 0.0f;
    rows[3].z = 0.0f;
    rows[3].w = 1.0f;
    memcpy(c.objectModel, model, sizeof(c.objectModel));
    memcpy(c.objectTranslation, translation, sizeof(c.objectTranslation));
    memcpy(c.objectPosOffset, posOffset, sizeof(c.objectPosOffset));
    memcpy(c.objectPosScale, posScale, sizeof(c.objectPosScale));
    c.objectValid = true;
    // Adjacent in the shader: one write
    if (worldUniforms.normalMatrix == worldUniforms.modelview + 4) {
        SetFloatUniforms(c, worldUniforms.modelview, rows, 7);
    } else {
        SetFloatUniforms(c, worldUniforms.modelview, rows, 4);
        SetFloatUniforms(c, worldUniforms.normalMatrix, rows + 4, 3);
    }
    SetFloatUniforms(c, worldUniforms.cameraNormalMatrix, rows + 7, 3);
    if (c.main)
        PortCountersUniforms(10);
}

// task-6.33: set unless it holds these bits
void SetUniform(RenderContext &c, int id, C3D_FVec &cached, bool &valid, float x, float y, float z, float w)
{
    C3D_FVec value;
    value.x = x;
    value.y = y;
    value.z = z;
    value.w = w;
    if (valid && !memcmp(&value, &cached, sizeof(value)))
        return;
    // task-6.46: superseded, citro3d only
    // C3D_FVUnifSet(GPU_VERTEX_SHADER, id, x, y, z, w);
    SetFloatUniforms(c, id, &value, 1);
    cached = value;
    valid = true;
    if (c.main)
        PortCountersUniforms(1);
}

// task-6.33: the world bools, one register
void SetBoolUniforms(RenderContext &c, bool lit, bool directionals, bool dayNight, bool fog, bool locals)
{
    u16 bits = (lit ? 1 : 0) | (directionals ? 2 : 0) | (dayNight ? 4 : 0) | (fog ? 8 : 0) | (locals ? 16 : 0);
    if (c.uniformCache.boolsValid && c.uniformCache.bools == bits)
        return;
    // task-6.46: superseded, citro3d only
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.lit, lit);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.directionals, directionals);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.dayNight, dayNight);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.fog, fog);
    SetBoolUniform(c, worldUniforms.lit, lit);
    SetBoolUniform(c, worldUniforms.directionals, directionals);
    SetBoolUniform(c, worldUniforms.locals, locals);
    SetBoolUniform(c, worldUniforms.dayNight, dayNight);
    SetBoolUniform(c, worldUniforms.fog, fog);
    c.uniformCache.bools = bits;
    c.uniformCache.boolsValid = true;
    if (c.main)
        PortCountersUniforms(1);
}

// task-6.33: the uploaded light values, bitwise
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
    const DebugFilter &f = c.debugFilter;
    fprintf(file, "colour filter: sources=%u src=%08lx,%08lx k=%d,%d,%d quads=%u quad=%08lx,%08lx,%08lx\n",
            f.sources, (unsigned long)f.source[0], (unsigned long)f.source[1], Milli(f.k[0]), Milli(f.k[1]),
            Milli(f.k[2]), f.quads, (unsigned long)f.quad[0],
            (unsigned long)f.quad[1], (unsigned long)f.quad[2]);
    for (int i = 0; i < c.debugDrawCount; i++) {
        const DebugDraw &d = c.debugDraws[i];
        fprintf(file,
                "colour draw %d: %s vertex=%u,%u,%u,%u material=%u,%u,%u,%u lit=%d ambient=%d surfaceA=%d "
                "indices=%lu fog=%d valpha=%d tex=%d talpha=%d blend=%d/%d z=%d/%d\n",
                i, names[d.drawClass], d.vertex.red, d.vertex.green, d.vertex.blue, d.vertex.alpha, d.material.red,
                d.material.green, d.material.blue, d.material.alpha, d.lit, Milli(d.ambient),
                Milli(d.surfaceAmbient), (unsigned long)d.indices, d.fog, d.vertexAlpha, d.textured,
                d.textureAlpha, (int)d.sourceBlend, (int)d.destBlend, d.depthTest, d.depthWrite);
    }
    for (int i = 0; i < PORT_DRAW_CLASSES; i++) {
        const DebugClass &record = c.debugClasses[i];
        if (!record.draws)
            continue;
        snprintf(detail, sizeof(detail),
                 "%s draws=%u lit=%d dirs=%d ambient=%d,%d,%d dir0=%d,%d,%d col0=%d,%d,%d surface=%d,%d "
                 "material=%u,%u,%u,%u balance=%d fog=%d valpha=%d talpha=%d tex=%d blend=%d/%d atest=%d/%lu "
                 "z=%d/%d cull=%d",
                 names[i], record.draws, record.lit, record.lights.directionals, Milli(record.lights.ambient.red),
                 Milli(record.lights.ambient.green), Milli(record.lights.ambient.blue),
                 Milli(record.lights.direction[0].x), Milli(record.lights.direction[0].y),
                 Milli(record.lights.direction[0].z), Milli(record.lights.color[0].red),
                 Milli(record.lights.color[0].green), Milli(record.lights.color[0].blue), record.color.red,
                 record.color.green, record.color.blue, record.color.alpha, Milli(record.balance), record.fog,
                 record.vertexAlpha, record.textureAlpha, record.textured, (int)record.sourceBlend,
                 (int)record.destBlend, (int)record.alphaFunction, (unsigned long)record.alphaReference,
                 record.depthTest, record.depthWrite, (int)record.cullMode);
        fprintf(file, "colour class: %s\n", detail);
    }
    fclose(file);
    // Whole files only: a capture may stop mid-write
    remove(path);
    rename(temporary, path);
    memset(c.debugClasses, 0, sizeof(c.debugClasses));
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
    // task-6.27: superseded
    // if (RENDER_DEBUG)
    if (RENDER_DEBUG && (RENDER_DEBUG != 9 || !(presentedFrames % DEBUG_REPORT_FRAMES)))
        ReportDebug(c);
    if (!sceneFrames)
        sceneStartTick = svcGetSystemTick();
    // task-6.29: superseded frame-count trigger
    // if (++sceneFrames < SCENE_REPORT_INTERVAL)
    //     return;
    // u64 ticks = svcGetSystemTick() - sceneStartTick;
    // unsigned long frameUs = (unsigned long)(ticks / (SYSCLOCK_ARM11 / 1000000) / (SCENE_REPORT_INTERVAL - 1));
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
    // task-6.29: periodic, batched
    PortDiagReport("renderer", detail);
    // task-6.69: types received; strips, fans drawn as lists
    snprintf(detail, sizeof(detail), "primitives im2d=%lu/%lu/%lu/%lu/%lu/%lu im3d=%lu/%lu/%lu/%lu/%lu/%lu",
             im2dTypes[rwPRIMTYPETRILIST], im2dTypes[rwPRIMTYPETRISTRIP], im2dTypes[rwPRIMTYPETRIFAN],
             im2dTypes[rwPRIMTYPELINELIST], im2dTypes[rwPRIMTYPEPOLYLINE],
             im2dTypes[rwPRIMTYPEPOINTLIST] + im2dTypes[0], im3dTypes[rwPRIMTYPETRILIST],
             im3dTypes[rwPRIMTYPETRISTRIP], im3dTypes[rwPRIMTYPETRIFAN], im3dTypes[rwPRIMTYPELINELIST],
             im3dTypes[rwPRIMTYPEPOLYLINE], im3dTypes[rwPRIMTYPEPOINTLIST] + im3dTypes[0]);
    PortDiagReport("renderer", detail);
    memset(&c.sceneTotals, 0, sizeof(c.sceneTotals));
    sceneFrames = 0;
}

}  // namespace

// task-6.22: camera-raster GPU copy switch
void PortRenderSetCameraCopy(bool enabled)
{
    cameraCopyEnabled = enabled;
}

// task-6.46: world draws direct unless draw-citro3d
void PortRenderSetDirectDraws(bool enabled)
{
    mainContext.direct.enabled = enabled;
}

// task-6.97: read once, at graphics start
void PortRenderSetWorldApart(bool apart)
{
    worldApartRequested = apart;
}

// task-6.100: the GPU cost session's switches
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

void PortRenderSetViewSide(unsigned thousandths)
{
    gpuCost.viewSide = thousandths < 1000 ? thousandths : 1000;
}

void PortRenderSetFillScreens(int screens)
{
    gpuCost.fillScreens = screens > 0 ? screens : 0;
}

// From the next frame; false when not loaded
// task-6.112: a vpath step, from the next frame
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
        // task-6.124: superseded
        // want.pack = flag ? value != 0 : want.pack;
        // return flag;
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
        // task-6.126: fixed normal where unused
        want.four = flag ? value != 0 : want.four;
        return flag;
    default:
        return false;
    }
}

// task-6.112: copies of freed storage not used again
// - before the address can be handed out again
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

bool PortRenderSetWorldVariant(int variant)
{
    if (variant < WORLD_START || variant > WORLD_SHORT || !worldVariantReady[variant])
        return false;
    gpuCost.worldWanted = variant;
    return true;
}

// task-6.69: Im2D path switch, and what compares alternate
void PortRenderSetIm2DBuffer(bool enabled)
{
    im2dEnabled = enabled;
    im2dBuffer = enabled;
}

void PortRenderCompareIm2D(bool im2d)
{
    compareIm2D = im2d;
}

// task-6.69: one Im3D primitive received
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

// task-6.130: count or drop one blended Im3D draw
bool PortRenderIm3DMeter(RwPrimitiveType type, const void *vertices, RwInt32 stride, const RwImVertexIndex *indices,
                         RwUInt32 count, const RwMatrix *ltm, bool vertexAlpha)
{
    if (!FxBlended(mainContext.state, vertexAlpha))
        return true;
    PortFxClass cls = FxClass();
    // task-60: superseded
    // unsigned triangles = FxTriangles(type, count);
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

// task-6.46: draw-compare test, the coming frame
// - its path; labels from 0 log its hash
void PortRenderCompareFrame(int label, bool directPath)
{
    compare.set = true;
    compare.label = label;
    compare.direct = directPath;
}

// task-6.99: parts from the next frame on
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

void PortRenderCompareParts(bool enabled)
{
    compareParts = enabled;
}

// task-6.106: tail points from the next frame on
void PortRenderSetPartTail(bool enabled)
{
    parts.tail = enabled;
}

namespace {

// task-6.99: the list so far to the GPU
// - task-6.106: entity and tail points share it
// - first part starts the queue citro3d holds
void SendPart(RenderContext &c, gxCmdQueue_s *queue)
{
    // task-8.65: the far part precedes this one
    if (c.main)
        CollectFarList();
    // task-8.65: submitted parts break recording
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
    // task-8.64: synchronize around citro3d's split
    bool reopen = c.writer.open;
    if (reopen)
        PortGpuCommit(c.writer);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if (reopen)
        PortGpuOpen(c.writer);
    if (!parts.count) {
        gxCmdQueueRun(queue);
        parts.firstTick = start;
    }
    parts.count++;
    parts.nextDraws = c.frameStats.draws + PARTS_STEP_DRAWS;
}

}  // namespace

// task-6.99: the list so far to the GPU
// - called between entities: no half-written data
// - not with a filter quad pending: it would split
void PortRenderPartPoint()
{
    // task-8.65: recorded ranges never split
    if (farVerify.recording)
        return;
    if (!parts.frame || !frameActive || mainContext.view.offscreenTarget ||
        mainContext.frameStats.draws < parts.nextDraws || parts.count >= PARTS_MAX || mainContext.colourFilter.pending)
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + PARTS_QUEUE_RESERVE > queue->maxEntries)
        return;
    // Skin jobs still on core 2: a later entity
    // - half a step late: main thread finishes them
    if (!PortSkinJobsDrawnDone() && mainContext.frameStats.draws < parts.nextDraws + PARTS_STEP_DRAWS / 2)
        return;
    SendPart(mainContext, queue);
}

// task-6.106: the list so far, between passes
// - no draw step: a minimum of commands instead
// - skin jobs unfinished: the next point, or 2D's
// - before 2D the filter is complete: drawn first
void PortRenderPartTail(int point)
{
    if (!parts.frame || !parts.tailFrame || !frameActive || parts.count >= PARTS_MAX)
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + PARTS_QUEUE_RESERVE > queue->maxEntries)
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

// task-6.60: fold per-model scale and offset into object matrix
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
    // task-8.65: record the object inputs
    FarAppendObject(model, translation, posOffset, posScale);
    SetObjectMatrix(mainContext, model, translation, posOffset, posScale);
}

void PortRenderSetObject(const RwMatrix *ltm)
{
    // task-6.60: superseded
    // float model[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    // float translation[3] = {-mainContext.view.origin.x, -mainContext.view.origin.y, -mainContext.view.origin.z};
    // if (ltm) {
    //     const RwV3d *rows[3] = {&ltm->right, &ltm->up, &ltm->at};
    //     for (int j = 0; j < 3; j++) {
    //         model[j][0] = rows[j]->x;
    //         model[j][1] = rows[j]->y;
    //         model[j][2] = rows[j]->z;
    //     }
    //     translation[0] += ltm->pos.x;
    //     translation[1] += ltm->pos.y;
    //     translation[2] += ltm->pos.z;
    // }
    // // task-8.65: record the object inputs
    // FarAppendObject(model, translation);
    // SetObjectMatrix(mainContext, model, translation);
    static const float offset[3] = {0.0f, 0.0f, 0.0f};
    static const float scale[3] = {1.0f, 1.0f, 1.0f};
    PortRenderSetObjectPacked(ltm, offset, scale);
}

// task-6.83: each wheel's rows, as SetObjectMatrix
// - modelview rows 0-3, normal rows 4-6, per wheel
// - one write; spinning wheels change every frame
void PortRenderSetWheelSet(const RwMatrix *const *ltms, int count)
{
    // task-6.100: superseded, rows alone
    // if (count < 1 || count > PORT_MAX_WHEEL_SET || wheelRowsUniform < 0)
    if (count < 1 || count > PORT_MAX_WHEEL_SET || !PortRenderWheelSetsReady())
        return;
    // task-8.65: wheel uniforms break recording
    FarBreak(FAR_BREAK_PLAIN);
    C3D_FVec rows[PORT_MAX_WHEEL_SET * 7];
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
        C3D_FVec *slot = rows + k * 7;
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
            slot[4 + i].x = model[0][i];
            slot[4 + i].y = model[1][i];
            slot[4 + i].z = model[2][i];
            slot[4 + i].w = 0.0f;
        }
        slot[3].x = 0.0f;
        slot[3].y = 0.0f;
        slot[3].z = 0.0f;
        slot[3].w = 1.0f;
    }
    SetFloatUniforms(mainContext, wheelRowsUniform, rows, count * 7);
    if (mainContext.main)
        PortCountersUniforms(count * 7);
}

bool PortRenderWheelSetsReady()
{
    // task-6.19: locals use per-wheel normal rows
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (world && rwLinkListGetFirstLLLink(&world->lightList) != rwLinkListGetTerminator(&world->lightList))
        return false;
    // task-6.100: superseded, one world program
    // return wheelRowsUniform >= 0;
    // - the apart program reads no wheel rows
    return wheelRowsUniform >= 0 && gpuCost.world != WORLD_APART;
}

// task-6.83: blending, as ApplyRenderState decides
bool PortRenderTextureAlpha(RwTexture *texture)
{
    RasterData *data = texture ? GetRasterData(RwTextureGetRaster(texture)) : NULL;
    return data && data->alpha;
}

// task-8.54: level 0's storage, for writes in place
bool PortRasterTexelsGet(RwRaster *raster, PortRasterTexels *out)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || (raster->parent && raster->parent != raster) || raster->cpPixels || !data->allocated)
        return false;
    if (data->texture.fmt != GPU_RGBA4 && data->texture.fmt != GPU_RGB565)
        return false;
    if ((RwUInt32)raster->width != data->texture.width || (RwUInt32)raster->height != data->texture.height)
        return false;
    u32 size;
    out->texels = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, 0, &size);
    out->width = data->texture.width;
    out->height = data->texture.height;
    out->rgb565 = data->texture.fmt == GPU_RGB565;
    out->alpha = data->alpha;
    return out->texels != NULL;
}

// task-8.54: as UploadRGBA ends
void PortRasterTexelsWritten(RwRaster *raster)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || !data->allocated)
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
    // task-8.65: record camera-relative object inputs
    // task-6.60: superseded
    // FarAppendObject(model, translation);
    // SetObjectMatrix(mainContext, model, translation);
    FarAppendObject(model, translation, offset, scale);
    SetObjectMatrix(mainContext, model, translation, offset, scale);
}

const RwV3d *PortRenderViewOrigin()
{
    return &mainContext.view.origin;
}

// task-60: view basis for Im3D line and point quad expansion
void PortRenderGetViewBasis(PortIm3DViewBasis *out)
{
    if (!out)
        return;
    memcpy(out->rotation, mainContext.view.rotation, sizeof(out->rotation));
    out->viewWindowX = mainContext.view.viewWindowX;
    out->viewWindowY = mainContext.view.viewWindowY;
    out->nearPlane = mainContext.view.nearPlane;
}

// task-60: D3DRS_COLORWRITEENABLE colour channel mask (moon phases)
void PortRenderSetColorWriteMask(RwUInt32 mask)
{
    FlushColourFilter(mainContext);
    mainContext.state.colorWriteMask = (RwUInt8)(mask & GPU_WRITE_COLOR);
}

// task-8.65: write one resolved light set
void SetWorldLights(RenderContext &c, const PortWorldLights *lights)
{
    bool hadLocals = c.localCount > 0;
    c.lightsLit = lights != NULL;
    c.lightsDirectional = lights && lights->directionals > 0;
    c.lightsLocal = lights && lights->locals > 0;
    c.localCount = lights ? lights->locals : 0;
    // task-61: retain resolved lights for ped fragment lighting
    c.currentLightsValid = lights != NULL;
    if (lights)
        c.currentLights = *lights;
    // task-6.19: superseded, clear local state
    // if (!lights)
    //     return;
    if (!lights) {
        if (hadLocals) {
            SetIntUniform(c, worldUniforms.localLoop, 0, 0, 1, 0);
            c.uniformCache.lightsValid = false;
        }
        return;
    }
    int count = lights->directionals < PORT_MAX_DIRECTIONALS ? lights->directionals : PORT_MAX_DIRECTIONALS;
    if (c.uniformCache.lightsValid && SameLights(*lights, c.uniformCache.lights, count))
        return;
    c.uniformCache.lights = *lights;
    c.uniformCache.lightsValid = true;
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

void PortRenderSetLights(const PortWorldLights *lights)
{
    PortWorldLights resolved;
    if (lights) {
        mainContext.frameStats.locals += lights->locals;
        mainContext.frameStats.localsDropped += lights->localsDropped;
        mainContext.frameStats.directionalsDropped += lights->directionalsDropped;
        resolved = *lights;
        float origin[3] = {mainContext.view.origin.x, mainContext.view.origin.y, mainContext.view.origin.z};
        for (int i = 0; i < resolved.locals; i++) {
            PortLocalLight &light = resolved.local[i];
            PortCameraPoint(mainContext.view.rotation, origin, light.position, light.position);
            PortCameraVector(mainContext.view.rotation, light.direction, light.direction);
            float length = sqrtf(light.direction[0] * light.direction[0] + light.direction[1] * light.direction[1] +
                                 light.direction[2] * light.direction[2]);
            if (length > 0.0f)
                for (int j = 0; j < 3; j++)
                    light.direction[j] /= length;
        }
    }
    // task-6.19: superseded unresolved inputs
    // mainContext.debugLights = *lights;
    if (RENDER_DEBUG && lights)
        mainContext.debugLights = resolved;
    // task-8.65: record resolved light inputs
    if (farVerify.recording) {
        FarLightsRecord record;
        record.present = lights != NULL;
        // task-6.19: superseded world-space values
        // if (lights)
        //     record.lights = *lights;
        if (lights)
            record.lights = resolved;
        FarAppend(FAR_RECORD_LIGHTS, record);
    }
    // task-6.19: superseded unresolved light pointer
    // SetWorldLights(mainContext, lights);
    SetWorldLights(mainContext, lights ? &resolved : NULL);
}

// task-8.65: write the day-night input
void SetDayNight(RenderContext &c, RwReal balance)
{
    c.dayNightBalance = balance;
}

void PortRenderSetDayNight(RwReal balance)
{
    // task-8.65: record the day-night input
    FarAppend(FAR_RECORD_DAY_NIGHT, balance);
    SetDayNight(mainContext, balance);
}

namespace {

// task-6.24: car pipeline terms, set per mesh
// - the caller's terms, read at each draw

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
    // task-6.85: same stages: the constants alone
    // - the chain is built from these greys
    u32 blendGrey = CombinerGrey(pass.blend);
    u32 coefficientGrey = CombinerGrey(pass.coefficient);
    bool hasBlend = pass.blend > 0.0f;
    bool hasCoefficient = pass.coefficient > 0.0f;
    // task-61: superseded
    // if (c.passStages && c.passFog == c.native.fog && c.passFogColor == c.native.fogColor &&
    //     c.passHasBlend == hasBlend && c.passHasCoefficient == hasCoefficient) {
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
    // task-6.46: built here, then SetStage
    C3D_TexEnv stages[4];
    C3D_TexEnv *environment;
    if (pass.blend > 0.0f) {
        // map * blend + previous * (1 - blend)
        // task-6.46: superseded
        // environment = C3D_GetTexEnv(stage++);
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_PREVIOUS, GPU_CONSTANT);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerGrey(pass.blend));
    }
    if (pass.coefficient > 0.0f) {
        // map * coefficient + previous
        // task-6.46: superseded
        // environment = C3D_GetTexEnv(stage++);
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_CONSTANT, GPU_PREVIOUS);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MULTIPLY_ADD);
        C3D_TexEnvColor(environment, CombinerGrey(pass.coefficient));
    }
    // task-61: CustomBuildingDNPipeline adds env map scaled by vertex diffuse
    if (pass.diffuseEnv && stage < 4) {
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_TEXTURE2, GPU_PRIMARY_COLOR, GPU_PREVIOUS);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_MULTIPLY_ADD);
    }
    if (c.native.fog && stage < 4) {
        // As ApplyCombiner's fog stage
        // task-6.46: superseded
        // environment = C3D_GetTexEnv(stage++);
        environment = &stages[stage++];
        C3D_TexEnvInit(environment);
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE1);
        C3D_TexEnvOpRgb(environment, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_INTERPOLATE);
        C3D_TexEnvColor(environment, CombinerColor(c.native.fogColor));
    }
    // Stages a longer chain used
    // task-6.46: superseded
    // for (; stage < 4; stage++)
    //     C3D_TexEnvInit(C3D_GetTexEnv(stage));
    for (; stage < 4; stage++)
        C3D_TexEnvInit(&stages[stage]);
    for (stage = 1; stage < 4; stage++)
        SetStage(c, stage, stages[stage]);
    c.passStages = true;
    c.passBlend = pass.blend;
    c.passCoefficient = pass.coefficient;
    c.passDiffuseEnv = pass.diffuseEnv;
    c.passFog = c.native.fog;
    c.passFogColor = c.native.fogColor;
    // task-6.85: the chain and its key
    memcpy(c.passChain + 1, stages + 1, 3 * sizeof(C3D_TexEnv));
    c.passBlendGrey = blendGrey;
    c.passCoefficientGrey = coefficientGrey;
    c.passHasBlend = hasBlend;
    c.passHasCoefficient = hasCoefficient;
}

// task-8.65: restore the resolved fog chain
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

// task-6.70: the pass bools, on change only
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
}

// task-8.65: clear prior vehicle-pass state
void ApplyPlainPass(RenderContext &c, bool fog)
{
    RestoreStages(c, fog);
    if (c.passUniforms) {
        SetBoolUniform(c, worldUniforms.envMap, false);
        SetBoolUniform(c, worldUniforms.cameraNormal, false);
        SetBoolUniform(c, worldUniforms.specular, false);
        c.passUniforms = false;
        // task-6.70: envNormal kept: bits unknown
        c.uniformCache.passBoolsValid = false;
    }
}

// The car pipeline terms of one draw
// - env map: unit 2 and TEV stage 1
// - specular: shader only, lit draws
// - state stays until a draw without it
void ApplyPass(RenderContext &c, bool lit)
{
    if (!c.renderPassSet) {
        ApplyPlainPass(c, FogStage(c));
        return;
    }
    // task-6.96: superseded, the copy
    // const PortRenderPass &pass = renderPass;
    const PortRenderPass &pass = *c.renderPass;
    // task-6.70: superseded, a map lookup per draw
    // RasterData *data = pass.envTexture ? GetRasterData(RwTextureGetRaster(pass.envTexture)) : NULL;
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
    // task-61: superseded
    // envMap = envMap && (pass.coefficient > 0.0f || pass.blend > 0.0f);
    envMap = envMap && (pass.coefficient > 0.0f || pass.blend > 0.0f || pass.diffuseEnv);
    bool specular = pass.specular && lit;
    if (envMap) {
        LogPass(c, pass.envNormal ? PASS_LOG_NORMAL : PASS_LOG_UV, pass.envTexture, data);
        C3D_Tex *texture = &data->texture;
        u32 param = texture->param;
        RwTextureFilterMode filter = RwTextureGetFilterMode(pass.envTexture);
        // task-51: superseded
        // bool linear = filter == rwFILTERLINEAR || filter == rwFILTERMIPLINEAR ||
        //               filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR;
        // C3D_TexSetFilter(texture, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
        bool linear = filter == rwFILTERLINEAR || filter == rwFILTERMIPLINEAR || filter == rwFILTERLINEARMIPLINEAR;
        bool mipLinear = filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR;
        C3D_TexSetFilter(texture, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
        C3D_TexSetFilterMipmap(texture, mipLinear ? GPU_LINEAR : GPU_NEAREST);
        C3D_TexSetWrap(texture, WrapMode(RwTextureGetAddressingU(pass.envTexture)),
                       WrapMode(RwTextureGetAddressingV(pass.envTexture)));
        if (texture != c.passTexture || texture->param != param) {
            BindTexture(c, 2, texture);
            c.passTexture = texture;
        }
        // task-6.46: superseded, citro3d only
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.envU, pass.envU[0], pass.envU[1], pass.envU[2],
        //               pass.envU[3]);
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.envV, pass.envV[0], pass.envV[1], pass.envV[2],
        //               pass.envV[3]);
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.envW, pass.envW[0], pass.envW[1], pass.envW[2],
        //               pass.envW[3]);
        // task-6.70: superseded, sent every draw
        // SetFloatUniform(worldUniforms.envU, pass.envU[0], pass.envU[1], pass.envU[2], pass.envU[3]);
        // SetFloatUniform(worldUniforms.envV, pass.envV[0], pass.envV[1], pass.envV[2], pass.envV[3]);
        // SetFloatUniform(worldUniforms.envW, pass.envW[0], pass.envW[1], pass.envW[2], pass.envW[3]);
        SetUniform(c, worldUniforms.envU, c.uniformCache.envU, c.uniformCache.envUValid, pass.envU[0], pass.envU[1],
                   pass.envU[2], pass.envU[3]);
        SetUniform(c, worldUniforms.envV, c.uniformCache.envV, c.uniformCache.envVValid, pass.envV[0], pass.envV[1],
                   pass.envV[2], pass.envV[3]);
        SetUniform(c, worldUniforms.envW, c.uniformCache.envW, c.uniformCache.envWValid, pass.envW[0], pass.envW[1],
                   pass.envW[2], pass.envW[3]);
        // ApplyCombiner rebuilds on a fog change
        // task-61: superseded
        // if (!c.passStages || c.passBlend != pass.blend || c.passCoefficient != pass.coefficient ||
        //     c.passFog != c.native.fog || c.passFogColor != c.native.fogColor)
        if (!c.passStages || c.passBlend != pass.blend || c.passCoefficient != pass.coefficient ||
            c.passDiffuseEnv != pass.diffuseEnv || c.passFog != c.native.fog || c.passFogColor != c.native.fogColor)
            SetPassStages(c, pass);
    } else {
        RestoreStages(c);
    }
    if (specular) {
        LogPass(c, PASS_LOG_SPECULAR, NULL, NULL);
        // Camera space, as the view rotation
        const RwV3d &toLight = pass.specularToLight;
        // task-6.70: superseded, worked out every draw
        // float l[3];
        // for (int i = 0; i < 3; i++)
        //     l[i] = view.rotation[i][0] * toLight.x + view.rotation[i][1] * toLight.y +
        //            view.rotation[i][2] * toLight.z;
        // float length = sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
        // if (length > 0.0f)
        //     for (int i = 0; i < 3; i++)
        //         l[i] /= length;
        // // Viewer at infinity: toward -z
        // float h[3] = {l[0], l[1], l[2] - 1.0f};
        // length = sqrtf(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]);
        // if (length > 0.0f)
        //     for (int i = 0; i < 3; i++)
        //         h[i] /= length;
        float *l = c.passLight.direction;
        float *h = c.passLight.half;
        if (!c.passLight.valid || c.passLight.view != c.viewSerial ||
            memcmp(&c.passLight.toLight, &toLight, sizeof(toLight))) {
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
        // task-6.46: superseded, citro3d only
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.specularDirection, l[0], l[1], l[2], 0.0f);
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.specularHalf, h[0], h[1], h[2], 0.0f);
        // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.specularColor, pass.specularColor[0], pass.specularColor[1],
        //               pass.specularColor[2], pass.specularPower);
        // task-6.70: superseded, sent every draw
        // SetFloatUniform(worldUniforms.specularDirection, l[0], l[1], l[2], 0.0f);
        // SetFloatUniform(worldUniforms.specularHalf, h[0], h[1], h[2], 0.0f);
        // SetFloatUniform(worldUniforms.specularColor, pass.specularColor[0], pass.specularColor[1],
        //                 pass.specularColor[2], pass.specularPower);
        SetUniform(c, worldUniforms.specularDirection, c.uniformCache.specularDirection,
                   c.uniformCache.specularDirectionValid, l[0], l[1], l[2], 0.0f);
        SetUniform(c, worldUniforms.specularHalf, c.uniformCache.specularHalf, c.uniformCache.specularHalfValid,
                   h[0], h[1], h[2], 0.0f);
        SetUniform(c, worldUniforms.specularColor, c.uniformCache.specularColor, c.uniformCache.specularColorValid,
                   pass.specularColor[0], pass.specularColor[1], pass.specularColor[2], pass.specularPower);
    }
    bool envNormal = envMap && pass.envNormal;
    // task-6.46: superseded, citro3d only
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.envMap, envMap);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.envNormal, envNormal);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.cameraNormal, envNormal || specular);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.specular, specular);
    // task-6.70: superseded, four calls every draw
    // SetBoolUniform(worldUniforms.envMap, envMap);
    // SetBoolUniform(worldUniforms.envNormal, envNormal);
    // SetBoolUniform(worldUniforms.cameraNormal, envNormal || specular);
    // SetBoolUniform(worldUniforms.specular, specular);
    SetPassBools(c, envMap, envNormal, envNormal || specular, specular);
    c.passUniforms = true;
}

// task-8.65: plain draw's resolved inputs
struct ResolvedDraw {
    // task-8.65: superseded
    // PortWorldMesh mesh;
    // RenderState state;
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

// task-8.65: recording-only draw snapshot
struct FarDrawRecord {
    PortWorldMesh mesh;
    RenderState state;
    ResolvedDraw draw;
};

// task-6.126: four requires every other default
bool DefaultVertexPath();

// task-8.65: superseded
// ResolvedDraw ResolveDraw(RenderContext &c, const PortWorldMesh &mesh, const DrawTexture &texture, bool grass)
// {
//     ResolvedDraw draw;
//     memset(&draw, 0, sizeof(draw));
//     draw.mesh = mesh;
//     draw.state = c.state;
// task-8.65: resolve one plain direct draw
void ResolveDraw(RenderContext &c, const PortWorldMesh &mesh, const DrawTexture &texture, bool grass,
                 ResolvedDraw &draw)
{
    c.state.vertexAlpha = mesh.vertexAlpha;
    draw.plain = c.direct.active && !c.renderPassSet && vpath.pack == VERTEX_PATH_START.pack &&
                 vpath.vram == VERTEX_PATH_START.vram && vpath.indexBits == VERTEX_PATH_START.indexBits &&
                 vpath.lists == VERTEX_PATH_START.lists;
    if (!draw.plain)
        return;
    ResolveTexture(texture, draw.texture);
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
    draw.geometry.vertexAddress = osConvertVirtToPhys(mesh.vertices);
    draw.geometry.indexAddress = osConvertVirtToPhys(mesh.indices);
    // task-6.126: plain world, no directionals or rows
    // task-6.19: superseded, locals need normals
    // draw.geometry.four = vpath.four && draw.plain && !grass && !draw.directionals && !mesh.rows && DefaultVertexPath();
    // task-6.60: packed layouts fix stride and component count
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

// task-6.60: debug vertex colour across packed and float layouts
RwRGBA MeshVertexColor(const PortWorldMesh &mesh, RwUInt16 index)
{
    if (mesh.vertexLayout == PORT_WORLD_LAYOUT_PACKED_20)
        return ((const PortWorldPackedVertex *)mesh.vertices)[index].color;
    if (mesh.vertexLayout == PORT_WORLD_LAYOUT_PACKED_24)
        return ((const PortWorldPackedNormalVertex *)mesh.vertices)[index].color;
    return ((const PortWorldVertex *)mesh.vertices)[index].color;
}

// task-6.60: upload UV scale and offset for world draws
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

// task-8.65: retain main-thread debug inputs
void RecordDebugDraw(RenderContext &c, const PortWorldMesh &mesh, bool lit, bool textureAlpha, bool textured)
{
    if (!RENDER_DEBUG)
        return;
    SetBoolUniform(c, worldUniforms.lightOnly, RENDER_DEBUG == 4);
    // task-8.65: workers never inspect debug meshes
    if (!c.main)
        return;
    DebugClass &record = c.debugClasses[mesh.drawClass];
    record.draws++;
    record.lit = lit;
    record.directionals = lit && mesh.directionals && c.lightsDirectional;
    record.lights = c.debugLights;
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
    if (c.debugDrawCount < DEBUG_DRAWS) {
        DebugDraw &draw = c.debugDraws[c.debugDrawCount++];
        draw.drawClass = mesh.drawClass;
        // task-6.60: superseded
        // draw.vertex = mesh.vertices[mesh.indices[0]].color;
        draw.vertex = MeshVertexColor(mesh, mesh.indices[0]);
        draw.material = mesh.color;
        draw.ambient = lit ? c.debugLights.ambient.red : -1.0f;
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

// task-8.65: superseded
// bool WriteDraw(RenderContext &c, const ResolvedDraw &draw)
// {
//     c.state = draw.state;
// task-8.65: write one resolved plain draw
bool WriteDraw(RenderContext &c, const PortWorldMesh &mesh, const ResolvedDraw &draw)
{
    ApplyResolvedRenderState(c, draw.texture, true, draw.fogStage, draw.cull, draw.blendPass);
    SetBoolUniforms(c, draw.lit, draw.directionals, c.dayNightBalance >= 0.0f, c.state.fog, draw.locals);
    SetUniform(c, worldUniforms.materialColor, c.uniformCache.material, c.uniformCache.materialValid,
               mesh.color.red / 255.0f, mesh.color.green / 255.0f, mesh.color.blue / 255.0f,
               mesh.color.alpha / 255.0f);
    SetUniform(c, worldUniforms.surface, c.uniformCache.surface, c.uniformCache.surfaceValid,
               mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    SetUniform(c, worldUniforms.shading, c.uniformCache.shading, c.uniformCache.shadingValid, c.dayNightBalance,
               c.view.fogScale, c.view.fogOffset, 0.0f);
    // task-6.60: unpack packed 16-bit texture coordinates
    if (!draw.grass)
        SetUvTransform(c, mesh);
    ApplyPlainPass(c, draw.fogStage);
    if (draw.grass)
        SetFloatUniform(c, grassBendUniform, mesh.bend, mesh.bend, 0.0f, 0.0f);
    RecordDebugDraw(c, mesh, draw.lit, draw.textureAlpha, draw.textured);
    return WriteDirect(c, mesh, draw.geometry);
}

// task-8.65: account for an unwritten draw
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

// task-8.65: check all vertex-path defaults
bool DefaultVertexPath()
{
    return vpath.attributes == VERTEX_PATH_START.attributes && vpath.fields == VERTEX_PATH_START.fields &&
           vpath.pack == VERTEX_PATH_START.pack && vpath.vram == VERTEX_PATH_START.vram &&
           vpath.indexBits == VERTEX_PATH_START.indexBits && vpath.lists == VERTEX_PATH_START.lists &&
           vpath.cull == VERTEX_PATH_START.cull && vpath.clip == VERTEX_PATH_START.clip &&
           vpath.percent == VERTEX_PATH_START.percent;
}

// task-8.65: reset the independent replay context
void ResetFarContext()
{
    farVerify.context = farVerify.start;
    farVerify.writerBuffer = farVerify.farBuffer;
    farVerify.writerOffset = 0;
    farVerify.writerSize = 64 * 1024;
    farVerify.context.writer.buffer = &farVerify.writerBuffer;
    farVerify.context.writer.offset = &farVerify.writerOffset;
    farVerify.context.writer.size = &farVerify.writerSize;
    farVerify.context.writer.reserve = GX_RESERVED_WORDS;
    // task-8.64: replay keeps its writer open
    PortGpuOpen(farVerify.context.writer);
    memcpy(farVerify.floats, farVerify.startFloats, sizeof(farVerify.floats));
    memcpy(farVerify.ints, farVerify.startInts, sizeof(farVerify.ints));
    farVerify.bools = farVerify.startBools;
    farVerify.context.floatUniforms = farVerify.floats;
    farVerify.context.intUniforms = farVerify.ints;
    farVerify.context.boolUniforms = &farVerify.bools;
    farVerify.context.main = false;
}

// task-8.65: replay records without outside state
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
            // task-6.60: superseded
            // SetObjectMatrix(c, object->model, object->translation);
            SetObjectMatrix(c, object->model, object->translation, object->posOffset, object->posScale);
        } else if (tag == FAR_RECORD_LIGHTS && bytes == sizeof(FarLightsRecord)) {
            const FarLightsRecord *lights = (const FarLightsRecord *)data;
            SetWorldLights(c, lights->present ? &lights->lights : NULL);
        } else if (tag == FAR_RECORD_DAY_NIGHT && bytes == sizeof(RwReal)) {
            SetDayNight(c, *(const RwReal *)data);
        } else if (tag == FAR_RECORD_DRAW && bytes == sizeof(FarDrawRecord)) {
            const FarDrawRecord *record = (const FarDrawRecord *)data;
            c.state = record->state;
            WriteDraw(c, record->mesh, record->draw);
        }
        if (PortGpuWords(c.writer) > stopWord) {
            *stopRecord = index;
            return;
        }
        index++;
    }
}

// task-8.65: finalize like GPUCMD_Split
void CloseFarList()
{
    Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    if (PortGpuWords(farVerify.context.writer) & 3)
        Emit(farVerify.context, GPUREG_FINALIZE, 0xF, 0x12345678);
    PortGpuCommit(farVerify.context.writer);
}

// task-8.65: queue the closed far part
void QueueFarList()
{
    u32 words = PortGpuWords(farVerify.context.writer);
    GX_ProcessCommandList(farVerify.farBuffer, words * sizeof(u32), GX_CMDLIST_FLUSH);
    parts.count++;
    farVerify.listStats.words += farVerify.broken ? 0 : words;
}

// task-8.65: count one queued far part
void AccountFarList()
{
    QueueFarList();
    if (!farVerify.broken) {
        farVerify.listStats.listed++;
        farVerify.listStats.draws += farVerify.drawCount;
    }
}

// task-8.65: replay and send this pass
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

// task-8.65: worker entry touches private replay state
void ReplayFarJob(void *)
{
    ResetFarContext();
    unsigned long long started = svcGetSystemTick();
    int ignored;
    ReplayFarRecords(farVerify.context, farVerify.records, 0xffffffffu, &ignored);
    farVerify.jobReplayTicks = svcGetSystemTick() - started;
    CloseFarList();
}

// task-8.65: collect before the next main part
void CollectFarList()
{
    if (!farVerify.listPending)
        return;
    unsigned long long waited = 0;
    PortSkinJobsFarJoin(&waited);
    farVerify.listPending = false;
    farVerify.listStats.waitTicks += waited;
    farVerify.listStats.replayTicks += farVerify.jobReplayTicks;
    AccountFarList();
}

// task-8.65: hand off, or replay inline
void DeferFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    SendPart(mainContext, &__C3D_Context.gxQueue);
    if (PortSkinJobsFarStart(ReplayFarJob, NULL)) {
        farVerify.listPending = true;
        InvalidateFarState(mainContext);
        return;
    }
    ReplayFarListOnMain();
}

// task-8.65: breaks always finish on main
void FlushFarList()
{
    if (!farVerify.listActive)
        return;
    farVerify.listActive = false;
    farVerify.recording = false;
    SendPart(mainContext, &__C3D_Context.gxQueue);
    ReplayFarListOnMain();
}

// task-8.65: report and reset list totals
void ReportFarList()
{
    FarListStats &stats = farVerify.listStats;
    unsigned long long draws = stats.listed ? stats.draws / stats.listed : 0;
    unsigned long long words = stats.listed ? stats.words / stats.listed : 0;
    unsigned long long replay = stats.frames ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    unsigned long long wait = stats.frames ? stats.waitTicks * 1000000ULL / SYSCLOCK_ARM11 / stats.frames : 0;
    char detail[192];
    snprintf(detail, sizeof(detail), "frames=%u listed=%u draws=%lu words=%lu breaks=%u replay=%luus wait=%luus",
             stats.frames, stats.listed, (unsigned long)draws, (unsigned long)words, stats.breaks,
             (unsigned long)replay, (unsigned long)wait);
    PortDiagEvent("far list", detail);
    memset(&stats, 0, sizeof(stats));
}

// task-8.65: report and reset verify totals
void ReportFarVerify()
{
    FarVerifyStats &stats = farVerify.stats;
    // task-8.65: listed passes have no comparison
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
    unsigned long long words = recorded ? stats.words / recorded : 0;
    unsigned long long replay = recorded ? stats.replayTicks * 1000000ULL / SYSCLOCK_ARM11 / recorded : 0;
    unsigned breaks = 0;
    for (int reason = 0; reason < FAR_BREAK_REASONS; reason++)
        breaks += stats.breaks[reason];
    char detail[256];
    snprintf(detail, sizeof(detail),
             "frames=%u recorded=%u records=%lu draws=%lu words=%lu equal=%u mismatch=%u moved=%u breaks=%u "
             "(plain=%u program=%u direct=%u im=%u part=%u full=%u) replay=%luus",
             stats.frames, stats.recorded, (unsigned long)records, (unsigned long)draws, (unsigned long)words,
             stats.equal, stats.mismatch, stats.moved, breaks, stats.breaks[FAR_BREAK_PLAIN],
             stats.breaks[FAR_BREAK_PROGRAM], stats.breaks[FAR_BREAK_DIRECT], stats.breaks[FAR_BREAK_IM],
             stats.breaks[FAR_BREAK_PART], stats.breaks[FAR_BREAK_FULL], (unsigned long)replay);
    PortDiagEvent("far verify", detail);
    memset(&stats, 0, sizeof(stats));
}

}  // namespace

// task-8.65: switch far verification on or off
void PortRenderSetFarVerify(bool enabled)
{
    farVerify.enabled = enabled;
    farVerify.recording = false;
    farVerify.broken = false;
    farVerify.totalFrames = 0;
    memset(&farVerify.stats, 0, sizeof(farVerify.stats));
}

// task-8.65: switch recorded drawing mode
void PortRenderSetFarList(int mode)
{
    CollectFarList();
    farVerify.listMode = (unsigned)mode;
    farVerify.recording = false;
    farVerify.listActive = false;
    memset(&farVerify.listStats, 0, sizeof(farVerify.listStats));
}

// task-8.65: snapshot an eligible far pass
void PortRenderFarBegin()
{
    farVerify.recording = false;
    farVerify.broken = false;
    farVerify.listActive = false;
    if (farVerify.enabled) {
        farVerify.frame = farVerify.totalFrames++;
        farVerify.stats.frames++;
    }
    if (farVerify.listMode)
        farVerify.listStats.frames++;
    if (!farVerify.enabled && !farVerify.listMode)
        return;
    if (!mainContext.direct.frame || !mainContext.direct.active || compare.pending || !PortDrawPassOn(PORT_PASS_FAR) ||
        !DefaultVertexPath() || !farVerify.records.storage || !farVerify.farBuffer)
        return;
    // task-8.65: reserve two more queue entries
    if (farVerify.listMode) {
        gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
        if (queue->numEntries + PARTS_QUEUE_RESERVE + 2 > queue->maxEntries)
            return;
    }
    farVerify.recording = true;
    farVerify.listActive = farVerify.listMode != 0;
    farVerify.recordCount = 0;
    farVerify.drawCount = 0;
    farVerify.wordReserve = 0;
    PortFarRecordsReset(farVerify.records);
    farVerify.start = mainContext;
    memcpy(farVerify.startFloats, mainContext.floatUniforms, sizeof(farVerify.startFloats));
    memcpy(farVerify.startInts, mainContext.intUniforms, sizeof(farVerify.startInts));
    farVerify.startBools = *mainContext.boolUniforms;
    farVerify.mainBuffer = *mainContext.writer.buffer;
    farVerify.mainOffset = PortGpuWords(mainContext.writer);
}

// task-8.65: replay and compare one far pass
void PortRenderFarEnd()
{
    // task-8.65: listed replay replaces comparison
    if (farVerify.listMode) {
        // task-8.65: mode two hands off intact passes
        if (farVerify.listMode == 2)
            DeferFarList();
        else
            FlushFarList();
        farVerify.recording = false;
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
        farVerify.stats.words += farWords;
        farVerify.stats.replayTicks += replayTicks;
        farVerify.recording = false;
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
    } else {
        farVerify.recording = false;
    }
    if (farVerify.listMode && farVerify.listStats.frames >= 300)
        ReportFarList();
    if (farVerify.enabled && farVerify.stats.frames >= 300)
        ReportFarVerify();
}

void PortRenderSetPass(const PortRenderPass *pass)
{
    mainContext.renderPassSet = pass != NULL;
    // task-6.96: superseded, copied each call
    // if (pass)
    //     renderPass = *pass;
    mainContext.renderPass = pass;
}

void PortRenderEndPasses()
{
    mainContext.renderPassSet = false;
    // task-6.85: superseded, the next draw rebuilt it all
    // // The next draw rebuilds the chain
    // if (passStages) {
    //     passStages = false;
    //     native.fixedValid = false;
    // }
    // Chain stays: the next draw keeps or restores
    // task-6.96: superseded, unit 2 kept across atomics
    // // Unit 2 never keeps a raster past an atomic
    // if (passTexture) {
    //     BindTexture(2, &whiteTexture);
    //     passTexture = NULL;
    // }
}

// The shared eye-aware draw helper
// - pipelines prepare transform, lights and material
// - one indexed buffered draw per eye
bool PortRenderDrawMesh(const PortWorldMesh &mesh)
{
    FlushColourFilter(mainContext);
    // task-6.33: stage times on sampled nodes
    bool timing = mainContext.main && PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    // task-6.46: the draw's GX words start here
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
    // task-6.78: superseded, world program only
    // UseProgram(PROGRAM_WORLD);
    // task-61: superseded
    // bool grass = mesh.grassBend && grassProgramReady;
    // UseProgram(mainContext, grass ? PROGRAM_GRASS : PROGRAM_WORLD);
    // // task-6.46: one eye writes commands directly
    // if (mainContext.direct.frame && mainContext.view.eyes == 1)
    //     EnterDirect(mainContext);
    // else
    //     ExitDirect(mainContext);
    bool grass = mesh.grassBend && grassProgramReady;
    bool pedFrag = !grass && !mainContext.view.offscreenTarget && PortVfxGetFragLighting() && pedProgramReady &&
                   pedLightReady && mesh.skinned && mesh.lit && mesh.directionals && mainContext.lightsLit &&
                   mainContext.currentLightsValid && !mainContext.renderPassSet && !RENDER_DEBUG;
    UseProgram(mainContext, grass ? PROGRAM_GRASS : (pedFrag ? PROGRAM_PED : PROGRAM_WORLD));
    if (!pedFrag)
        UnbindPedLightEnv(mainContext);
    // task-6.46: one eye writes commands directly
    if (!pedFrag && !mainContext.view.offscreenTarget && mainContext.direct.frame && mainContext.view.eyes == 1)
        EnterDirect(mainContext);
    else
        ExitDirect(mainContext);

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
    // task-8.65: plain draws resolve then write
    ResolvedDraw resolved;
    ResolveDraw(mainContext, mesh, texture, grass, resolved);
    bool listed = false;
    // task-8.65: a break sends the list so far
    unsigned partsBefore = parts.count;
    if (farVerify.recording) {
        if (mesh.drawClass == PORT_DRAW_IM3D)
            FarBreak(FAR_BREAK_IM);
        else if (!resolved.plain)
            FarBreak(FAR_BREAK_PLAIN);
        else if (farVerify.listMode &&
                 farVerify.wordReserve + GX_WORDS_PER_WORLD_DRAW > 64 * 1024 - GX_RESERVED_WORDS)
            FarBreak(FAR_BREAK_FULL);
        else {
            FarDrawRecord record = {mesh, mainContext.state, resolved};
            FarAppend(FAR_RECORD_DRAW, record);
            listed = farVerify.listMode && farVerify.recording;
            if (listed)
                farVerify.wordReserve += GX_WORDS_PER_WORLD_DRAW;
        }
    }
    // task-8.65: the draw's range starts in the new list
    if (parts.count != partsBefore)
        commandStart = PortGpuWords(mainContext.writer);
    if (resolved.plain) {
        if (timing)
            stage = PortCountersStage(PORT_STAGE_LOOKUP, stage);
        // task-8.65: superseded
        // bool drawn = WriteDraw(mainContext, mesh, resolved);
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
            // task-8.65: listed words have no main range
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
    ApplyRenderState(mainContext, texture, true);
    // task-61: override TEV and bind PICA200 light env for skinned peds
    if (pedFrag) {
        RwUInt32 rimColor = 0xff000000u;
        UpdatePedLightEnv(mainContext, mesh, rimColor);
        C3D_LightEnvBind(&pedLightEnv);
        mainContext.pedLightBound = true;
        bool opaqueTex = texture.data && texture.data->cameraCopy && !texture.data->alpha;
        ApplyPedCombiner(mainContext, FogStage(mainContext), opaqueTex, rimColor);
    }
    // task-6.35: back faces culled or not
    PortVisibilityCull(mainContext.native.cullMode != GPU_CULL_NONE);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_STATE, stage);

    bool lit = mesh.lit && mainContext.lightsLit;
    // task-6.33: superseded, every value every draw
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.lit, lit);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.directionals, lit && mesh.directionals && lightsDirectional);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.dayNight, dayNightBalance >= 0.0f);
    // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.fog, state.fog);
    // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.materialColor, mesh.color.red / 255.0f,
    //               mesh.color.green / 255.0f, mesh.color.blue / 255.0f, mesh.color.alpha / 255.0f);
    // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.surface, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    // C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.shading, dayNightBalance, view.fogScale, view.fogOffset, 0.0f);
    SetBoolUniforms(mainContext, lit, lit && mesh.directionals && mainContext.lightsDirectional,
                    mainContext.dayNightBalance >= 0.0f, mainContext.state.fog,
                    lit && mesh.directionals && mainContext.lightsLocal);
    SetUniform(mainContext, worldUniforms.materialColor, mainContext.uniformCache.material,
               mainContext.uniformCache.materialValid, mesh.color.red / 255.0f, mesh.color.green / 255.0f,
               mesh.color.blue / 255.0f, mesh.color.alpha / 255.0f);
    SetUniform(mainContext, worldUniforms.surface, mainContext.uniformCache.surface,
               mainContext.uniformCache.surfaceValid, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    SetUniform(mainContext, worldUniforms.shading, mainContext.uniformCache.shading,
               mainContext.uniformCache.shadingValid, mainContext.dayNightBalance, mainContext.view.fogScale,
               mainContext.view.fogOffset, 0.0f);
    // task-6.60: unpack packed 16-bit texture coordinates
    if (!grass)
        SetUvTransform(mainContext, mesh);
    // task-6.70: the car terms timed apart
    if (timing)
        stage = PortCountersStage(PORT_STAGE_UNIFORMS, stage);
    // task-6.24: car env map and specular
    if (!pedFrag)
        ApplyPass(mainContext, lit && mesh.directionals);
    // task-6.78: wind bend, both draw paths
    if (grass)
        SetFloatUniform(mainContext, grassBendUniform, mesh.bend, mesh.bend, 0.0f, 0.0f);
    if (RENDER_DEBUG) {
        // task-6.46: superseded, citro3d only
        // C3D_BoolUnifSet(GPU_VERTEX_SHADER, worldUniforms.lightOnly, RENDER_DEBUG == 4);
        SetBoolUniform(mainContext, worldUniforms.lightOnly, RENDER_DEBUG == 4);
        DebugClass &record = mainContext.debugClasses[mesh.drawClass];
        record.draws++;
        record.lit = lit;
        record.directionals = lit && mesh.directionals && mainContext.lightsDirectional;
        record.lights = mainContext.debugLights;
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
        if (mainContext.debugDrawCount < DEBUG_DRAWS) {
            DebugDraw &draw = mainContext.debugDraws[mainContext.debugDrawCount++];
            draw.drawClass = mesh.drawClass;
            // task-6.60: superseded
            // draw.vertex = mesh.vertices[mesh.indices[0]].color;
            draw.vertex = MeshVertexColor(mesh, mesh.indices[0]);
            draw.material = mesh.color;
            draw.ambient = lit ? mainContext.debugLights.ambient.red : -1.0f;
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

    // task-6.70: superseded, the pass apart
    // if (timing)
    //     stage = PortCountersStage(PORT_STAGE_UNIFORMS, stage);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_PASS, stage);

    // task-6.112: the mesh as drawn, unless DrawDirect changes it
    mainContext.submitted.primitive = mesh.primitive;
    mainContext.submitted.indices = mesh.numIndices;
    mainContext.submitted.repeats = 1;
    // task-6.46: the direct path, citro3d bypassed
    if (mainContext.direct.active) {
        if (!DrawDirect(mainContext, mesh)) {
            mainContext.frameStats.rejected++;
            return false;
        }
    } else {
        // task-6.60: packed meshes swap citro3d attributes and stride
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
            // task-6.112: superseded, all five fields
            // BufInfo_Add(buffers, mesh.vertices, sizeof(PortWorldVertex), 5, 0x43210);
            u32 layout[2];
            u32 stride = sizeof(PortWorldVertex);
            if (PortWorldLayoutPacked(drawLayout))
                PortWorldLayoutBuffer(drawLayout, &layout[0], &layout[1], &stride, NULL);
            else
                WorldBufferLayout(sizeof(PortWorldVertex), &layout[0], &layout[1]);
            BufInfo_Add(buffers, mesh.vertices, stride, layout[1] >> 28, layout[0]);
            mainContext.native.vertexBuffer = mesh.vertices;
            mainContext.native.bufferValid = true;
            // task-6.46: the GPU's buffers now citro3d's
            mainContext.direct.bufferValid = false;
            if (mainContext.main)
                PortCountersChange(PORT_CHANGE_BUFFER);
        }
    }
    for (int eye = 0; !mainContext.direct.active && eye < mainContext.view.eyes; eye++) {
        if (mainContext.view.eyes > 1) {
            C3D_FrameDrawOn(mainContext.view.target[eye]);
            // task-54: target bind resets hardware scissor
            mainContext.native.scissorSqueezed = false;
            mainContext.native.scissorValid = true;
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
    // task-6.46: no atomic geometry: primitives
    if (mesh.drawClass == PORT_DRAW_IM3D || mesh.drawClass == PORT_DRAW_SECTOR)
        PortVisibilityModelTriangles(mesh.primitive == GPU_TRIANGLES ? (int)mesh.numIndices / 3
                                                                     : (int)mesh.numIndices - 2);
    mainContext.frameStats.draws++;
    mainContext.frameStats.vertices += mesh.numVertices;
    mainContext.frameStats.indices += mesh.numIndices;
    // task-6.112: superseded, the mesh's indices counted
    // PortCountersDraw(mesh.primitive, mesh.numIndices, mesh.numVertices, false);
    if (mainContext.main) {
        PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, mesh.numVertices, false);
        for (int repeat = 1; repeat < mainContext.submitted.repeats; repeat++)
            PortCountersDraw(mainContext.submitted.primitive, mainContext.submitted.indices, 0, false);
    }
    NoteDraw(mainContext, mesh.primitive, mesh.numIndices, mesh.indices);
    return true;
}

// task-64: 4-weight GPU vertex-shader skinning draw helpers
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
    mainContext.currentLightsValid = lights != NULL;
    if (!lights)
        return;
    mainContext.frameStats.locals += lights->locals;
    mainContext.frameStats.localsDropped += lights->localsDropped;
    mainContext.frameStats.directionalsDropped += lights->directionalsDropped;
    PortWorldLights &resolved = mainContext.currentLights;
    resolved = *lights;
    float origin[3] = {mainContext.view.origin.x, mainContext.view.origin.y, mainContext.view.origin.z};
    for (int i = 0; i < resolved.locals; i++) {
        PortLocalLight &light = resolved.local[i];
        PortCameraPoint(mainContext.view.rotation, origin, light.position, light.position);
        PortCameraVector(mainContext.view.rotation, light.direction, light.direction);
        float length = sqrtf(light.direction[0] * light.direction[0] + light.direction[1] * light.direction[1] +
                             light.direction[2] * light.direction[2]);
        if (length > 0.0f)
            for (int j = 0; j < 3; j++)
                light.direction[j] /= length;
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

    bool pedFrag = !mainContext.view.offscreenTarget && PortVfxGetFragLighting() && skinPedProgramReady &&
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
    ApplyRenderState(mainContext, texture, true);
    if (pedFrag) {
        RwUInt32 rimColor = 0xff000000u;
        UpdatePedLightEnv(mainContext, mesh.color, mesh.surfaceAmbient, mesh.surfaceDiffuse, rimColor);
        C3D_LightEnvBind(&pedLightEnv);
        mainContext.pedLightBound = true;
        bool opaqueTex = texture.data && texture.data->cameraCopy && !texture.data->alpha;
        ApplyPedCombiner(mainContext, FogStage(mainContext), opaqueTex, rimColor);
    }
    PortVisibilityCull(mainContext.native.cullMode != GPU_CULL_NONE);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_STATE, stage);

    // Upload shared skin uniforms (c5..c93)
    unsigned uniformCount = 2;
    C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.materialColor, mesh.color.red / 255.0f, mesh.color.green / 255.0f,
                  mesh.color.blue / 255.0f, mesh.color.alpha / 255.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.shading, 0.0f, mainContext.view.fogScale, mainContext.view.fogOffset,
                  0.0f);
    C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.fog, mainContext.state.fog);
    if (!pedFrag) {
        bool lit = mesh.lit && mainContext.lightsLit && mainContext.currentLightsValid;
        const PortWorldLights &lights = mainContext.currentLights;
        int dirCount = lit ? (lights.directionals < PORT_SKIN_MAX_DIRECTIONALS ? lights.directionals
                                                                               : PORT_SKIN_MAX_DIRECTIONALS)
                           : 0;
        int locCount = lit ? (lights.locals < PORT_MAX_LOCALS ? lights.locals : PORT_MAX_LOCALS) : 0;
        C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.lit, lit);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.directionals, dirCount > 0);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER, skinUniforms.locals, locCount > 0);
        uniformCount++;
        if (lit) {
            C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.ambient, lights.ambient.red, lights.ambient.green,
                          lights.ambient.blue, 0.0f);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, skinUniforms.surface, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f,
                          0.0f);
            uniformCount += 2;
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
        }
    }
    if (mesh.boneRows && mesh.boneCount > 0) {
        int clamped = mesh.boneCount < PORT_SKIN_MAX_PALETTE_BONES ? mesh.boneCount : PORT_SKIN_MAX_PALETTE_BONES;
        int rows = clamped * 3;
        memcpy(C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, skinUniforms.boneMatrices, rows), mesh.boneRows,
               (size_t)rows * sizeof(C3D_FVec));
        uniformCount += (unsigned)rows;
    }
    if (mainContext.main)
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
            mainContext.native.scissorSqueezed = false;
            mainContext.native.scissorValid = true;
            ApplyViewSide();
            topBound = false;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &mainContext.view.projection[eye]);
        }
        C3D_DrawElements(GPU_TRIANGLES, (int)mesh.numIndices, C3D_UNSIGNED_SHORT, mesh.indices);
    }

    // Invalidate world uniform caches after writing skin uniforms into c5..c93
    mainContext.objectValid = false;
    InvalidateUniformCache(mainContext);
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
    // task-6.53: superseded, nothing kept free
    // if (!transientBuffer || !frameActive || aligned > TRANSIENT_BYTES - transientUsed)
    //     return NULL;
    // task-6.78: superseded, one size
    // size_t room = TRANSIENT_BYTES - transientUsed;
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

// task-6.23: camera textures hold no storage
// - nothing renders or copies into them yet
// - bind white, lock to zeroes, no budget
// - never refused, so callers need no checks
void CreateCameraTexture(RwRaster *raster, RasterData *data, bool alpha)
{
    static bool reported;
    if (!reported)
        PortDiagEvent("renderer", "camera textures are placeholders without storage");
    reported = true;
    data->alpha = alpha;
    rasterData[raster] = *data;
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
    // task-6.70: the env lookup again
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    raster->cType = (RwUInt8)(flags & rwRASTERTYPEMASK);
    raster->cFormat = (RwUInt8)((flags & rwRASTERFORMATMASK) >> 8);
    raster->cFlags = (RwUInt8)(flags & ~(rwRASTERTYPEMASK | rwRASTERFORMATMASK));
    if (raster->cType == rwRASTERTYPECAMERA || raster->cType == rwRASTERTYPEZBUFFER) {
        raster->width = DISPLAY_WIDTH;
        raster->height = DISPLAY_HEIGHT;
        // task-61: report 32-bit camera/zbuffer depth for stencil shadow checks
        raster->depth = 32;
        raster->stride = 0;
        return TRUE;
    }
    if (raster->depth == 0)
        raster->depth = 32;
    raster->depth = 32;
    raster->stride = raster->width * 4;

    RwRasterFormat format = (RwRasterFormat)(flags & rwRASTERFORMATMASK);
    bool alpha = (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT8888 ||
                 (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT4444 ||
                 (format & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT1555;
    RwUInt32 levels = (format & rwRASTERFORMATMIPMAP) ? 16 : 1;
    RasterData data;
    if (raster->cType == rwRASTERTYPECAMERATEXTURE && raster->width > 0 && raster->height > 0) {
        CreateCameraTexture(raster, &data, alpha);
        return TRUE;
    }
    // task-6.13: superseded failure for every raster type.
    // if (!CreateGpuTexture(raster, &data, levels, alpha))
    //     return FALSE;
    // Only plain textures may degrade
    if (!CreateGpuTexture(raster, &data, levels, alpha, raster->cType == rwRASTERTYPETEXTURE)) {
        // task-6.23: name refused non-texture rasters
        if (raster->cType != rwRASTERTYPETEXTURE)
            ReportRefusedRaster(raster, flags);
        return FALSE;
    }
    if (!(flags & rwRASTERDONTALLOCATE)) {
        // task-6.2: superseded
        // data.pixels = (RwUInt8 *)calloc((size_t)raster->stride * raster->height, 1);
        // if (!data.pixels) {
        //     C3D_TexDelete(&data.texture);
        //     return FALSE;
        // }
        // RwUInt32 white = 0xffffffff;
        // for (RwInt32 i = 0; i < raster->width * raster->height; i++)
        //     memcpy(data.pixels + i * 4, &white, 4);
        // UploadRGBA(&data, 0, data.pixels, raster->width, raster->height);
        FillGpuTexture(&data);
    }
    rasterData[raster] = data;
    return TRUE;
}

// Unbind a raster before its storage goes
// - clears the RW binding, or one through it
// - unit 0 falls back to white
// - task-6.96: unit 2, the car env map, too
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
    if (data && c.native.texture == &data->texture) {
        BindTexture(c, 0, &whiteTexture);
        c.native.texture = &whiteTexture;
    }
    // task-6.96: unit 2 keeps its map until then
    if (data && c.passTexture == &data->texture) {
        BindTexture(c, 2, &whiteTexture);
        c.passTexture = NULL;
    }
}

RwBool RasterDestroy(void *, void *rasterIn, RwInt32)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    std::map<RwRaster *, RasterData>::iterator found = rasterData.find(raster);
    // task-6.1: superseded
    // if (found != rasterData.end()) {
    //     ReleaseRaster(found->second);
    //     rasterData.erase(found);
    // }
    ForgetBoundRaster(mainContext, raster, found != rasterData.end() ? &found->second : NULL);
    // task-6.70: the env lookup again
    mainContext.passRaster = NULL;
    mainContext.passRasterData = NULL;
    if (found != rasterData.end()) {
        ReleaseRaster(found->second);
        rasterData.erase(found);
    }
    // task-6.110: its slot goes with the node
    RasterSlot &slot = RasterSlotOf(raster);
    if (slot.raster == raster)
        slot.raster = NULL;
    return TRUE;
}

RwBool RasterLock(void *pixelsOut, void *rasterIn, RwInt32 access)
{
    RwRaster *raster = (RwRaster *)rasterIn;
    RasterData *data = GetRasterData(raster);
    if (!data || raster->cpPixels)
        return FALSE;
    RwUInt32 level = (RwUInt32)(access >> 8);
    if (level >= data->levels)
        return FALSE;
    // task-6.8: ETC storage has no CPU view
    if (data->allocated && (data->texture.fmt == GPU_ETC1 || data->texture.fmt == GPU_ETC1A4)) {
        static bool reported;
        if (!reported)
            PortDiagFailure("texture lock etc", NULL, 0);
        reported = true;
        return FALSE;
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
        // task-6.2: superseded
        // data->pixels = (RwUInt8 *)calloc((size_t)raster->width * raster->height, 4);
        data->pixels = (RwUInt8 *)malloc(bytes);
        if (!data->pixels)
            return FALSE;
        data->pixelBytes = bytes;
        lockedTextureBytes += bytes;
        PortMemoryRasterAlloc(bytes);
        // task-6.13: degraded rasters read as zeroes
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
    if ((data->lockAccess & rwRASTERLOCKWRITE) && !data->vram && !data->cameraCopy)
        UploadRGBA(mainContext, data, data->lockedLevel, data->pixels, raster->width, raster->height);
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

// task-6.22: lazy VRAM (or linear fallback) backing for camera-raster copies
bool EnsureCameraCopyStorage(RasterData *data, const PortCameraCopyLayout &layout)
{
    if (data->allocated && data->texture.width == (u16)layout.texWidth &&
        data->texture.height == (u16)layout.texHeight && data->texture.fmt == GPU_RGBA8)
        return true;
    if (data->allocated)
        ReleaseRaster(*data);
    bool inVram = C3D_TexInitVRAM(&data->texture, (u16)layout.texWidth, (u16)layout.texHeight, GPU_RGBA8);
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

// task-6.22: GPU copy of topTarget into a camera-texture raster
RwBool RasterRenderFast(void *srcIn, void *rectIn, RwInt32)
{
    RwRaster *src = (RwRaster *)srcIn;
    RwRaster *dest = RwRasterGetCurrentContext();
    if (!graphicsOpen || !frameActive || !topTarget || !src || !dest)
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
    PortCameraCopyLayout layout;
    if (!PortCameraCopyBuildLayout(DISPLAY_WIDTH, DISPLAY_HEIGHT, dest->width, dest->height, &layout))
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
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + 3 > queue->maxEntries) {
        gxCmdQueueRun(queue);
        gxCmdQueueWait(queue, -1);
        gxCmdQueueStop(queue);
        gxCmdQueueClear(queue);
    }
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if (!data->cameraCleared) {
        GX_MemoryFill((u32 *)data->texture.data, 0, (u32 *)((u8 *)data->texture.data + layout.totalBytes),
                      GX_FILL_TRIGGER | GX_FILL_32BIT_DEPTH, NULL, 0, NULL, 0);
        data->cameraCleared = true;
    }
    u32 inDim = GX_BUFFER_DIM(layout.inLineUnits, layout.inGapUnits);
    u32 outDim = GX_BUFFER_DIM(layout.outLineUnits, layout.outGapUnits);
    u32 *outAddr = (u32 *)((u8 *)data->texture.data + layout.outByteOffset);
    GX_TextureCopy((u32 *)topTarget->frameBuf.colorBuf, inDim, outAddr, outDim, (u32)layout.copyBytes,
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

// Log GX command-buffer use, sparsely
// task-6.62: linear figures, periodic and per snap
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
    // task-6.62: superseded, too short for the linear line
    // char detail[128];
    char detail[192];
    snprintf(detail, sizeof(detail), "gx frames=%u last=%lu peak=%lu/%lu dropped=%u", presentedFrames,
             (unsigned long)(usage * GX_COMMAND_BUFFER_BYTES), (unsigned long)(commandPeak * GX_COMMAND_BUFFER_BYTES),
             (unsigned long)GX_COMMAND_BUFFER_BYTES, c.droppedDraws);
    // task-6.29: periodic, batched
    PortDiagReport("renderer", detail);
    PortGpuReleaseStats release;
    PortGpuReleaseStatsGet(&release);
    snprintf(detail, sizeof(detail), "release pending=%lu bytes=%lu peak=%lu peakBytes=%lu released=%lu waits=%u",
             (unsigned long)release.pending, (unsigned long)release.pendingBytes, (unsigned long)release.peak,
             (unsigned long)release.peakBytes, release.released, releaseWaits);
    PortDiagReport("renderer", detail);
    // task-6.62: what the linear spare must hold
    size_t used = (size_t)snprintf(detail, sizeof(detail), "linear ");
    FormatLinear(detail + used, sizeof(detail) - used);
    PortDiagReport("renderer", detail);
    // task-6.8: cache totals with each report
    // task-6.29: superseded immediate totals
    // PortTexCacheReport("frames");
    PortTexCacheReport("frames", true);
}

// task-6.32: start a frame on its schedule
// - C3D_FrameCounter(0): top-screen blanks (renderqueue.c)
// - early: wait for the scheduled blank
// - late: start at once, no blank wait
// - over a period late: restart the schedule
// - as PC's WaitForFrameLimit (osw.cpp)
// task-6.50: system tick of the scheduled blank
s64 SlotDeadlineTick()
{
    return (s64)blankAnchorTick + (s64)(s32)(nextFrameVBlank - blankAnchorCount) * (s64)BLANK_TICKS;
}

void PaceFrame()
{
    u64 entered = svcGetSystemTick();
    paceEnteredTick = entered;
    u32 now = C3D_FrameCounter(0);
    // task-6.50: lateness against the scheduled blank
    if (framePaced) {
        bool late = (s32)(now - nextFrameVBlank) >= 0;
        s64 lateTicks = late && blankAnchored ? (s64)entered - SlotDeadlineTick() : 0;
        PortCountersSlot(late, lateTicks > 0 ? (unsigned long long)lateTicks : 0);
    }
    // task-6.108: superseded fixed blanks per frame
    // if (!framePaced || (s32)(now - nextFrameVBlank) > (s32)FRAME_VBLANKS)
    if (!framePaced || (s32)(now - nextFrameVBlank) > (s32)frameVBlanks)
        nextFrameVBlank = now;
    // As C3D_FrameSync: vblank callback runs before the wake
    bool waited = false;
    while ((s32)(C3D_FrameCounter(0) - nextFrameVBlank) < 0) {
        gspWaitForAnyEvent();
        waited = true;
    }
    if (waited) {
        blankAnchorTick = svcGetSystemTick();
        blankAnchorCount = C3D_FrameCounter(0);
        blankAnchored = true;
    }
    // task-6.108: superseded fixed blanks per frame
    // nextFrameVBlank += FRAME_VBLANKS;
    nextFrameVBlank += frameVBlanks;
    framePaced = true;
}

// task-6.32: the last present latched before a transfer
// - the transfer writes the buffer still shown
// - gspPresentBuffer latches at the next blank
// - so no tearing and no replaced present
void WaitPresentLatched()
{
    for (int i = 0; i < MAX_PRESENT_WAITS && gspIsPresentPending(GFX_TOP); i++)
        gspWaitForVBlank0();
}

RwBool RasterShow(void *, void *, RwInt32)
{
    if (frameActive) {
        // task-8.65: frame end always collects replay
        CollectFarList();
        // task-6.43: skin jobs done and flushed
        PortSkinJobsEnd();
        FlushColourFilter(mainContext);
        DrawFillScreens(mainContext);
        // task-6.46: citro3d ends the frame
        ExitDirect(mainContext);
        // task-61: detach ped lighting before frame end
        UnbindPedLightEnv(mainContext);
        // Im3D data, before any draw executes
        // task-6.99: superseded, parts flushed their share
        // FlushForGpu(transientBuffer, transientUsed);
        FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
        ReportScene(mainContext);
        // task-8.5: command bytes and frame end time
        size_t commandBytes = (size_t)(C3D_GetCmdBufUsage() * GX_COMMAND_BUFFER_BYTES);
        unsigned long long ending = PortCountersNow();
        // task-8.6: superseded implicit whole-heap flush
        // C3D_FrameEnd(0);
        PortGpuFrameFlush();
        unsigned long long latch = PortCountersNow();
        WaitPresentLatched();
        unsigned long long latched = PortCountersNow();
        // task-6.99: parts out, first one's lead
        PortCountersParts((unsigned)parts.count, parts.count ? latched - parts.firstTick : 0);
        PortCountersPartTail(parts.tailSent);
        // task-6.99: a drained queue stops: frame end as before
        // - else adds restart it ahead of the swap request
        // - running: the adds wait behind the parts
        // - drained stays drained: only this thread queues
        if (parts.count && gxCmdQueueWait(&__C3D_Context.gxQueue, 0))
            gxCmdQueueStop(&__C3D_Context.gxQueue);
        // GSP flushes the command list itself
        // task-8.64: direct writer must be closed
        static bool openLogged;
        if (mainContext.writer.open && !openLogged) {
            PortDiagEvent("gpu writer", "still open at frame end");
            openLogged = true;
        }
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
        // task-6.32: superseded, no present wait
        // PortCountersFramePresent(ending, PortCountersNow(), commandBytes);
        PortCountersFramePresent(ending, PortCountersNow(), commandBytes, latched - latch);
        frameActive = false;
        topBound = false;
        topNeedsBeginClear = false;
        mainContext.view.offscreenTarget = NULL;
        mainContext.view.offscreenWidth = 0;
        mainContext.view.offscreenHeight = 0;
        // task-6.1: superseded
        // if (presentedFrames < 1) {
        //     presentedFrames++;
        //     PortDiagEvent("renderer", "frame presented");
        // }
        presentedFrames++;
        // task-54: sample rolling FPS every 250 ms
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

// task-62: drain GX queue before split or fill
void EnsureGxQueueRoom(int margin)
{
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (queue->numEntries + margin > queue->maxEntries) {
        gxCmdQueueRun(queue);
        gxCmdQueueWait(queue, -1);
        gxCmdQueueStop(queue);
        gxCmdQueueClear(queue);
    }
}

// task-62: flush pending draws and split command list cleanly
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

// task-62: lazily allocate VRAM offscreen RT for shadow cameras
bool EnsureOffscreenTarget(RasterData *data, int width, int height)
{
    if (!data || !data->offscreenEligible)
        return false;
    if (data->offscreenTarget)
        return true;
    if (width < 8 || height < 8 || width != height || width > 256 || (width & (width - 1)) != 0)
        return false;
    if (!C3D_TexInitVRAM(&data->texture, (u16)width, (u16)height, GPU_RGBA8))
        return false;
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&data->texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_RenderTarget *target = PortRenderTargetCreateFromTex(&data->texture, data->offscreenDepth ? 1 : 0);
    if (!target) {
        C3D_TexDelete(&data->texture);
        memset(&data->texture, 0, sizeof(data->texture));
        return false;
    }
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

// task-62: begin citro3d frame once for offscreen or topTarget
bool EnsureFrameBegun(bool forTopTarget)
{
    if (frameActive)
        return true;
    unsigned long long start = PortCountersNow();
    PaceFrame();
    unsigned long long synced = PortCountersNow();
    // Free retired offscreen and bloom targets before C3D_FrameBegin
    if (!PortVfxGetBloom() && !bloomUsedThisFrame && (bloomTargets[0] || bloomTargets[1]))
        ReleaseBloomTargets();
    DrainPendingRenderTargetDeletes();
    if (!C3D_FrameBegin(0))
        return false;
    PortCountersFrameBegin(start, synced, PortCountersNow(), C3D_GetDrawingTime());
    PortGpuReleaseFrameBegin();
    frameSerial++;
    frameActive = true;
    bloomUsedThisFrame = false;
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    // task-55: poll 3D slider once per frame with hysteresis
    bool wasStereoActive = stereoState.active;
    PortStereoUpdate(stereoState, osGet3DSliderState());
    if (stereoState.active != wasStereoActive) {
        char stereoDetail[96];
        snprintf(stereoDetail, sizeof(stereoDetail), "state: enabled=%d slider=%.3f active=%d",
                 stereoState.enabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
        PortDiagEvent("stereo", stereoDetail);
    }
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
    mainContext.debugDrawCount = 0;
    mainContext.colourFilter.pending = false;
    memset(&mainContext.debugFilter, 0, sizeof(mainContext.debugFilter));
    return true;
}

RwBool CameraBegin(void *, void *cameraIn, RwInt32)
{
    if (!graphicsOpen)
        return FALSE;
    // task-62: handle backed offscreen shadow RTs, still skip CMirrors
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
        if (worldUniforms.stereoParams >= 0)
            C3D_FVUnifSet(GPU_VERTEX_SHADER, worldUniforms.stereoParams, 0.0f, 0.0f, 0.0f, 0.0f);
        if (im2dStereoUniform >= 0 && im2dStereoUniform != worldUniforms.stereoParams)
            C3D_FVUnifSet(GPU_VERTEX_SHADER, im2dStereoUniform, 0.0f, 0.0f, 0.0f, 0.0f);
        C3D_FrameDrawOn(data->offscreenTarget);
        mainContext.native.scissorSqueezed = false;
        mainContext.native.scissorValid = true;
        topBound = false;
        mainContext.view.offscreenTarget = data->offscreenTarget;
        mainContext.view.offscreenWidth = camRaster->width;
        mainContext.view.offscreenHeight = camRaster->height;
        mainContext.view.eyes = 1;
        SetupView(mainContext, cam);
        UpdateIm2DProjection(mainContext);
        return TRUE;
    }
    // task-8.65: collect before a new camera
    CollectFarList();
    // task-6.71: re-begin on the bound target
    // - no handover, no framebuffer flush
    // - the far models' camera pairs
    if (frameActive && topBound && !mainContext.view.offscreenTarget && mainContext.direct.active) {
        if (cameraIn)
            SetupView(mainContext, (RwCamera *)cameraIn);
        return TRUE;
    }
    // task-6.46: citro3d switches targets
    ExitDirect(mainContext);
    if (!EnsureFrameBegun(true))
        return FALSE;
    mainContext.view.offscreenTarget = NULL;
    mainContext.view.offscreenWidth = 0;
    mainContext.view.offscreenHeight = 0;
    if (topNeedsBeginClear) {
        EnsureGxQueueRoom(4);
        C3D_RenderTargetClear(topTarget, C3D_CLEAR_ALL, BEGIN_CLEAR_COLOUR, 0);
        topNeedsBeginClear = false;
    }
    C3D_FrameDrawOn(topTarget);
    // task-54: target bind resets hardware scissor
    mainContext.native.scissorSqueezed = false;
    mainContext.native.scissorValid = true;
    // task-6.100: after the target's full viewport
    ApplyViewSide();
    topBound = true;
    UpdateIm2DProjection(mainContext);
    // task-6.16: superseded
    // C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &im2dProjection);
    if (cameraIn)
        SetupView(mainContext, (RwCamera *)cameraIn);
    return TRUE;
}

// task-62: flush offscreen RT so subsequent passes sample fresh texels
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
    // task-62: clear backed offscreen shadow RTs, skip unbacked CMirrors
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
        bool hasPending = mainContext.direct.drawn || farVerify.recording || mainContext.writer.open ||
                          PortGpuWords(mainContext.writer) > 0;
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
                      farVerify.recording || mainContext.writer.open || PortGpuWords(mainContext.writer) > 0;
    CollectFarList();
    FarBreak(FAR_BREAK_PART);
    // task-6.46: a clear splits citro3d's frame
    ExitDirect(mainContext);
    // task-61: detach ped lighting before frame split
    UnbindPedLightEnv(mainContext);
    mainContext.direct.drawn = false;
    // task-6.71: next begin binds again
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
    // task-60: superseded, mid-frame clears now split before clearing
    // // task-6.99: after a part a fill runs late
    // // - a frame's fills run before its one list
    // // - depth or begin colour then: no change
    // if (parts.count) {
    //     if ((bits & C3D_CLEAR_COLOR) && clearColor != BEGIN_CLEAR_COLOUR && !parts.clashLogged) {
    //         parts.clashLogged = true;
    //         PortDiagEvent("command parts", "colour clear after a part skipped");
    //     }
    //     return TRUE;
    // }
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
    if (stereoState.active && topTargetRight && (bits & C3D_CLEAR_COLOR))
        C3D_RenderTargetClear(topTargetRight, C3D_CLEAR_COLOR, clearColor, 0);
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

// task-6.13: one log line per degraded dictionary
// - a dictionary reads into the newest one
// - an empty newest dictionary starts another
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

RwBool NativeTextureRead(void *streamIn, void *textureOut, RwInt32)
{
    RwStream *stream = (RwStream *)streamIn;
    RwUInt32 length, version;
    NativeTextureHeader header;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &length, &version) || length < sizeof(header))
        return FALSE;
    if (RwStreamRead(stream, &header, sizeof(header)) != sizeof(header))
        return FALSE;
    // task-6.8: cache textures skip the decoder
    int cached = PortTexCacheReadTexture(stream, length, &header, sizeof(header), (RwTexture **)textureOut);
    if (cached >= 0)
        return cached ? TRUE : FALSE;
    header.name[31] = header.mask[31] = '\0';
    bool alpha = NativeHasAlpha(header);
    RwRaster *raster = RwRasterCreate(header.width, header.height, 32,
                                      rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                          (header.numMipLevels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                          (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    if (!raster)
        return FALSE;
    RasterData *data = GetRasterData(raster);
    NoteDictionaryTexture(header, data);
    RwUInt32 levels = header.numMipLevels ? header.numMipLevels : 1;
    RwUInt32 width = header.width;
    RwUInt32 height = header.height;

    for (RwUInt32 level = 0; level < levels; level++) {
        RwUInt32 size;
        if (RwStreamRead(stream, &size, sizeof(size)) != sizeof(size) || size > MAX_TEXTURE_SOURCE_BYTES) {
            RwRasterDestroy(raster);
            return FALSE;
        }
        // task-6.13: degraded rasters skip their texels
        if (level < data->levels && size && data->allocated) {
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
                UploadDXT(mainContext, data, level, pixels, width, height, header.d3dFormat);
            } else if (header.d3dFormat == D3DFMT_A8R8G8B8 || header.d3dFormat == D3DFMT_X8R8G8B8) {
                if (size < width * height * 4) {
                    PortMemoryRasterFree(size);
                    free(pixels);
                    RwRasterDestroy(raster);
                    return FALSE;
                }
                UploadRGBA(mainContext, data, level, pixels, width, height);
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
        // task-62: superseded, offscreen RTs need end-of-pass flush
        // {rwSTANDARDCAMERAENDUPDATE, NullTrue},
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

void PortRenderLinearSnap(const char *label)
{
    char detail[192];
    size_t used = (size_t)snprintf(detail, sizeof(detail), "label=%s ", label);
    if (used < sizeof(detail))
        FormatLinear(detail + used, sizeof(detail) - used);
    PortDiagReport("renderer linear snap", detail);
}

// task-60: un-rotate 240x400 BGR8 top screen to 400x240 RGBX8
static void UnrotateBgr8ToRgbx(const u8 *srcBgr, RwUInt8 *rgbxOut)
{
    for (int y = 0; y < DISPLAY_HEIGHT; y++) {
        int srcRow = DISPLAY_HEIGHT - 1 - y;
        RwUInt8 *dst = rgbxOut + (size_t)y * DISPLAY_WIDTH * 4;
        for (int x = 0; x < DISPLAY_WIDTH; x++) {
            const u8 *p = srcBgr + ((size_t)x * DISPLAY_HEIGHT + srcRow) * 3;
            dst[0] = p[2];
            dst[1] = p[1];
            dst[2] = p[0];
            dst[3] = 255;
            dst += 4;
        }
    }
}

// task-60: capture top screen into 400x240 RGBX8 for psGrabScreen
bool PortRenderGrabTopScreen(RwUInt8 *rgbxOut, int width, int height)
{
    if (!rgbxOut || !graphicsOpen || width != DISPLAY_WIDTH || height != DISPLAY_HEIGHT)
        return false;
    const size_t bgrBytes = (size_t)DISPLAY_WIDTH * DISPLAY_HEIGHT * 3;
    if (frameActive && topTarget) {
        u8 *linear = (u8 *)linearAlloc(bgrBytes);
        if (linear) {
            GSPGPU_FlushDataCache(linear, bgrBytes);
            FlushColourFilter(mainContext);
            CollectFarList();
            FarBreak(FAR_BREAK_PART);
            ExitDirect(mainContext);
            mainContext.direct.drawn = false;
            PortSkinJobsJoinDrawn();
            FlushForGpu(transientBuffer + parts.flushed, transientUsed - parts.flushed);
            parts.flushed = transientUsed;
            PortGpuFrameFlush();
            gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
            if (queue->numEntries + 3 > queue->maxEntries) {
                gxCmdQueueRun(queue);
                gxCmdQueueWait(queue, -1);
                gxCmdQueueStop(queue);
                gxCmdQueueClear(queue);
            }
            C3D_FrameSplit(GX_CMDLIST_FLUSH);
            u32 dim = GX_BUFFER_DIM(DISPLAY_HEIGHT, DISPLAY_WIDTH);
            GX_DisplayTransfer((u32 *)topTarget->frameBuf.colorBuf, dim, (u32 *)linear, dim, DISPLAY_TRANSFER_FLAGS);
            gxCmdQueueRun(queue);
            gxCmdQueueWait(queue, -1);
            gxCmdQueueStop(queue);
            gxCmdQueueClear(queue);
            GSPGPU_InvalidateDataCache(linear, bgrBytes);
            UnrotateBgr8ToRgbx(linear, rgbxOut);
            linearFree(linear);
            topBound = false;
            return true;
        }
    }
    if (!frameActive)
        C3Di_RenderQueueWaitDone();
    u16 fbW = 0, fbH = 0;
    u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fbW, &fbH);
    if (!fb || fbW != DISPLAY_HEIGHT || fbH != DISPLAY_WIDTH || gfxGetScreenFormat(GFX_TOP) != GSP_BGR8_OES)
        return false;
    GSPGPU_InvalidateDataCache(fb, bgrBytes);
    UnrotateBgr8ToRgbx(fb, rgbxOut);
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

// task-6.8: ETC raster for one cache texture
// - over budget degrades like any texture
// - raster format keeps the declared alpha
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
    FlushForGpu(data->texture.data, data->gpuBytes);
    TextureContentsChanged(mainContext, data);
}

// task-52: alpha-weighted 2x2 box filter for mipmaps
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

// task-6.50: for the streaming budget, PortStreamUs domain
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

// task-6.108: the title's frames at every blank
void PortTitleFramePacing(bool title)
{
    frameVBlanks = title ? 1 : FRAME_VBLANKS;
}

// task-54: latest rolling FPS for HUD overlay
float PortRenderGetFps()
{
    return currentFps;
}

// task-55: stereoscopic 3D groundwork toggle and slider queries
void PortRenderSetStereoEnabled(bool enabled)
{
    bool changed = stereoState.enabled != enabled;
    PortStereoSetEnabled(stereoState, enabled);
    if (changed && graphicsOpen) {
        char stereoDetail[96];
        snprintf(stereoDetail, sizeof(stereoDetail), "toggle: enabled=%d slider=%.3f active=%d",
                 stereoState.enabled ? 1 : 0, (double)stereoState.slider, stereoState.active ? 1 : 0);
        PortDiagEvent("stereo", stereoDetail);
    }
}

bool PortRenderStereoActive()
{
    return stereoState.active;
}

float PortRenderStereoSlider()
{
    return stereoState.slider;
}

namespace {

// task-62: lazily allocate 2x 64x128 RGBA8 bloom RTs (64KiB)
bool EnsureBloomTargets()
{
    if (bloomTargets[0] && bloomTargets[1])
        return true;
    for (int i = 0; i < 2; i++) {
        if (!C3D_TexInitVRAM(&bloomTex[i], BLOOM_WIDTH, BLOOM_HEIGHT, GPU_RGBA8)) {
            ReleaseBloomTargets();
            return false;
        }
        C3D_TexSetFilter(&bloomTex[i], GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&bloomTex[i], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        bloomTargets[i] = PortRenderTargetCreateFromTex(&bloomTex[i], 0);
        if (!bloomTargets[i]) {
            C3D_TexDelete(&bloomTex[i]);
            memset(&bloomTex[i], 0, sizeof(bloomTex[i]));
            ReleaseBloomTargets();
            return false;
        }
        PortMemoryRenderTargetAlloc(BLOOM_TARGET_BYTES);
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

// task-62: 4-pass hardware bright-pass, separable H/V blur, additive bloom
bool PortRenderBloomPass(RwRaster *frontBuffer, int intensityLimit, int intensity)
{
    if (!graphicsOpen || !frameActive || !topTarget || !frontBuffer || intensity <= 0)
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

    FlushAndSplitFrame(8);

    // Full-screen tilted ortho matching topTarget and bloomTargets
    C3D_BindProgram(&im2dProgram);
    SetIm2DAttributes();
    C3D_Mtx bloomProj;
    Mtx_OrthoTilt(&bloomProj, 0.0f, (float)DISPLAY_WIDTH, (float)DISPLAY_HEIGHT, 0.0f, 0.0f, 1.0f, true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionUniform, &bloomProj);
    if (im2dStereoUniform >= 0)
        C3D_FVUnifSet(GPU_VERTEX_SHADER, im2dStereoUniform, 0.0f, 0.0f, 0.0f, 0.0f);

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

    const float uMin = 0.5f / (float)DISPLAY_WIDTH;
    const float uMax = 1.0f - uMin;
    const float vMin = 0.5f / (float)DISPLAY_HEIGHT;
    const float vMax = 1.0f - vMin;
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

    EnsureGxQueueRoom(6);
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

    EnsureGxQueueRoom(6);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    // Pass 4: additive composite onto topTargetRight (if stereo) and topTarget
    float scale = (float)intensity * (4.0f / 255.0f);
    if (scale > 0.85f)
        scale = 0.85f;
    C3D_TexBind(0, &bloomTex[0]);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ZERO, GPU_ONE);
    if (stereoState.active && topTargetRight) {
        C3D_FrameDrawOn(topTargetRight);
        ApplyViewSide();
        DrawBloomQuad(1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, scale, scale, scale, 1.0f);
    }
    C3D_FrameDrawOn(topTarget);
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
    mainContext.native.scissorSqueezed = false;
    mainContext.native.scissorValid = true;
    topBound = true;
    return true;
}

// task-62: mark camera-texture raster as eligible for lazy offscreen RT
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

// task-62: free lazy offscreen RT VRAM while keeping eligibility intact
void PortRenderReleaseOffscreenTarget(RwRaster *raster)
{
    if (!raster)
        return;
    while (raster->parent && raster->parent != raster)
        raster = raster->parent;
    RasterData *data = GetRasterData(raster);
    if (!data || !data->offscreenTarget)
        return;
    ForgetBoundRaster(mainContext, raster, data);
    QueueRenderTargetDelete(data->offscreenTarget, data->allocated ? data->texture.data : NULL, data->offscreenBytes);
    data->offscreenTarget = NULL;
    data->offscreenBytes = 0;
    data->allocated = false;
    data->vram = false;
    data->cameraCopy = false;
    data->cameraCleared = false;
    data->gpuBytes = 0;
    memset(&data->texture, 0, sizeof(data->texture));
}

extern "C" Result __wrap_GX_ProcessCommandList(u32 *buffer, u32 size, u8 flags)
{
    if (commandChecksum.enabled) {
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
