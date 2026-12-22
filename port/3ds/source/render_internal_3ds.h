#ifndef GTASA_3DS_RENDER_INTERNAL_H
#define GTASA_3DS_RENDER_INTERNAL_H

#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>

#include <stddef.h>
#include <string.h>

#include "camera_copy_3ds.h"
#include "counters_3ds.h"
#include "far_records_3ds.h"
#include "gpu_writer_3ds.h"
#include "memory_3ds.h"
#include "render_3ds.h"
#include "stereo_state_3ds.h"
#include "vram_tex_cache_3ds.h"
#include "wide_aa_3ds.h"
#include "world_layout_3ds.h"

#ifndef GTASA_3DS_RENDER_DEBUG
#define GTASA_3DS_RENDER_DEBUG 0
#endif

extern "C" {
// citro3d internal: waits for submitted GPU work
void C3Di_RenderQueueWaitDone(void);
// citro3d internal: pending state to commands
void C3Di_UpdateContext(void);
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

namespace Render3ds {

const int DISPLAY_WIDTH = 400;
const int DISPLAY_HEIGHT = 240;
const int MAX_TEXTURE_SIZE = 1024;
// Two ping-pong RGBA8 bloom targets sized in rotated PICA framebuffer coordinates
const int BLOOM_WIDTH = 64;
const int BLOOM_HEIGHT = 128;
const RwUInt32 BLOOM_TARGET_BYTES = BLOOM_WIDTH * BLOOM_HEIGHT * 4;
// Command buffer capacity: 1 MiB (4x citro3d default 256 KiB).
const size_t GX_COMMAND_BUFFER_BYTES = C3D_DEFAULT_CMDBUF_SIZE * 4;
// State updates and frame-end commands
const u32 GX_RESERVED_WORDS = 1024;
const int VERTEX_LAYOUT_IM2D = -2;
const RwUInt8 RASTER_HAS_DATA_FLAG = 0x80;
const u32 TEX_PARAM_SAMPLER_MASK = GPU_TEXTURE_MAG_FILTER(GPU_LINEAR) | GPU_TEXTURE_MIN_FILTER(GPU_LINEAR) |
                                   GPU_TEXTURE_MIP_FILTER(GPU_LINEAR) | GPU_TEXTURE_WRAP_S(3) | GPU_TEXTURE_WRAP_T(3);
// A step multiplies by at most 2
const int MAX_FILTER_QUADS = 3;

// Colour debug modes, build-time only (0 off)
// - 1 logs time cycle, uniforms and states
// - 2 texture, 3 vertex colour, 4 lighting only
// - 5 fog amount as grey
// - 6 Im3D, 7 buildings, 8 default atomics only
// - 9 colour filter left of a 16-column strip
const int RENDER_DEBUG = GTASA_3DS_RENDER_DEBUG;

// Exact lookup table for byte-to-unit-float color conversions without division.
extern const float BYTE_TO_FLOAT[256];
// Bytes of the first n PortWorldVertex fields
extern const u32 FIELD_BYTES[6];

// Upscaling progress of world radar map tiles; other rasters stay at NONE.
enum RadarTileState { RADAR_TILE_NONE, RADAR_TILE_DECODED, RADAR_TILE_UPSCALED };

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
    // Alpha-only GPU_A8 font atlas and forced point sampling flags.
    bool alphaOnly;
    bool nearestOnly;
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
    RwUInt8 radarTile;
    RasterData *vramPrev;
    RasterData *vramNext;
    // Owner raster pointer and intrusive list links for shutdown cleanup.
    RwRaster *ownerRaster;
    RasterData *allPrev;
    RasterData *allNext;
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
    bool alphaOnly;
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
    bool perspective;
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
    // CPU-premultiplied clip-space matrix rows and selector for static world draws
    int mvp;
    int useMvp;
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

// Main-context draw and vertex counts split by four- or five-component layout
struct ComponentStats {
    unsigned fourDraws;
    unsigned fourVertices;
    unsigned fiveDraws;
    unsigned fiveVertices;
};

enum StereoPhase {
    STEREO_PHASE_NONE,
    STEREO_PHASE_3D,
    STEREO_PHASE_2D,
};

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

struct CommandChecksum {
    bool enabled;
    unsigned frame;
    unsigned lists;
    u32 words;
    u32 sum;
    u32 parts[8];
};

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
enum WorldVariant { WORLD_START, WORLD_APART, WORLD_SHORT };
#endif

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

// Last frame's filter, for the debug log
struct DebugFilter {
    unsigned sources;
    RwUInt32 source[2];
    float k[3];
    unsigned quads;
    RwUInt32 quad[MAX_FILTER_QUADS];
};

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
    C3D_FVec objectModelView[3];
    bool objectValid;
    bool objectModelViewUploaded;
    bool objectMvpUploaded;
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
    // Replaces texture RGB with vertex color when sampling GPU_A8 font atlases.
    bool alphaOnly;
};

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

struct FarProjectionRecord {
    C3D_Mtx projection;
    float fogScale;
    float fogOffset;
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
    u32 farBufferBase;
    RwUInt32 farBufferFrameSerial;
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

struct FarDrawRecord {
    PortWorldMesh mesh;
    ResolvedDraw draw;
};

// Shared state owned by render_3ds.cpp
extern RenderContext mainContext;
extern DVLB_s *im2dDvlb;
extern shaderProgram_s im2dProgram;
extern shaderProgram_s worldProgram;
extern shaderProgram_s grassProgram;
extern bool grassProgramReady;
extern int grassBendUniform;
extern int im2dDepthParamsUniform;
extern bool worldApartRequested;
#ifdef GTASA_3DS_TEST_HARNESS
extern shaderProgram_s worldApartProgram;
extern shaderProgram_s worldShortProgram;
extern bool worldVariantReady[3];
#endif
extern shaderProgram_s pedProgram;
extern bool pedProgramReady;
extern bool pedLightReady;
extern DVLB_s *skinDvlb;
extern shaderProgram_s skinWorldProgram;
extern shaderProgram_s skinPedProgram;
extern bool skinWorldProgramReady;
extern bool skinPedProgramReady;
extern SkinUniforms skinUniforms;
extern WorldUniforms worldUniforms;
extern int projectionUniform;
extern RwUInt8 *transientBuffer;
extern size_t transientBytes;
extern RwUInt32 frameSerial;
extern size_t transientUsed;
extern C3D_Mtx im2dProjection;
extern float im2dProjectionLeft;
extern float im2dProjectionRight;
extern bool im2dProjectionOffscreen;
extern size_t largestMesh;
extern size_t frameMeshBytes;
extern size_t frameMeshPeak;
extern unsigned long rejectedTotal;
extern unsigned long im2dRingRefused;
#ifdef GTASA_3DS_TEST_HARNESS
extern CompareState compare;
#endif
extern CommandParts parts;
extern CommandChecksum commandChecksum;
extern GpuCostSwitches gpuCost;
extern VertexPathSwitches vpath;
extern DebugFilter debugFilter;
extern int debugDrawCount;
extern RwRGBA debugClearColor;
extern RwInt32 debugClearMode;

// Shared state owned by render_far_3ds.cpp
extern FarVerifyState farVerify;

// Shared state owned by render_textures_3ds.cpp
extern size_t gpuTextureBytes;
extern size_t lockedTextureBytes;
extern bool vramTexEnabled;
extern RasterData *vramListHead;
extern RasterData *vramListTail;
extern PortVramTexPendingRing vramPendingRing;
extern PortVramTexBackoff vramPromoteBackoff;
extern PortVramTexByteCount vramCameraCopyBytes;
extern size_t vramGameTexBytes;
extern unsigned vramGameTexCount;
extern unsigned vramPromotedCount;
extern unsigned vramDemotedCount;
extern unsigned vramEvictedCount;
extern C3D_Tex whiteTexture;
extern u32 whiteTexturePhysAddress;
extern C3D_Tex fogRamp;
extern u32 fogRampPhysAddress;
extern unsigned releaseWaits;
extern unsigned textureLinearFails;
extern uint32_t substitutedNow;
extern size_t largestTexture;
extern unsigned radarTilesUpscaled;
extern RwUInt32 pendingDecodedLevels;
extern bool suppressTextureDegrade;
extern unsigned decodedMipSkipped;
extern unsigned decodedMipDropped;

// Shared state owned by render_post_3ds.cpp
extern bool cameraCopyEnabled;
extern C3D_RenderTarget *postActiveTarget;
extern int postActiveEye;
extern bool postStereoWas2dRecording;
extern C3D_RenderTarget *bloomTargets[2];
extern bool bloomUsedThisFrame;

// Shared state owned by render_rw_device_3ds.cpp
extern RwInt32 rasterPluginOffset;
extern RasterData *rasterDataHead;
extern C3D_RenderTarget *topTarget;
extern C3D_RenderTarget *topTargetRight;
extern int activeTop2DMode;
extern int topTargetWidth;
extern int topTargetHeight;
extern bool bottomPassActive;
extern bool bottomScissorActive;
extern u32 bottomScissorLeft;
extern u32 bottomScissorTop;
extern u32 bottomScissorRight;
extern u32 bottomScissorBottom;
extern bool stereoOutputActive;
extern StereoPhase stereoPhase;
extern PortStereoRecorder stereo3dSlices;
extern PortStereoRecorder stereo2dSlices;
extern bool stereo3dReplayedThisFrame;
extern bool stereoFarBufferUsedThisFrame;
extern bool stereoReplaying;
extern float stereoLeftX;
extern float stereoLeftY;
extern float stereoRightX;
extern float stereoRightY;
extern bool graphicsOpen;
extern bool frameActive;
extern bool topBound;
extern unsigned presentedFrames;
extern u64 firstGpuSubmitTick;

// Cross-TU declarations referenced by hot inline helpers below
void TouchVramGameTextureLru(RasterData *data);
void *FarReserve(FarRecordTag tag, uint32_t bytes);

static inline u32 ComputeTexParam(u32 baseParam, GPU_TEXTURE_FILTER_PARAM mag, GPU_TEXTURE_FILTER_PARAM min,
                                  GPU_TEXTURE_FILTER_PARAM mip, GPU_TEXTURE_WRAP_PARAM wrapS,
                                  GPU_TEXTURE_WRAP_PARAM wrapT)
{
    return baseParam | GPU_TEXTURE_MAG_FILTER(mag) | GPU_TEXTURE_MIN_FILTER(min) | GPU_TEXTURE_MIP_FILTER(mip) |
           GPU_TEXTURE_WRAP_S(wrapS) | GPU_TEXTURE_WRAP_T(wrapT);
}

static inline void SyncRasterTexCache(RasterData *data)
{
    data->physAddress = data->texture.data ? osConvertVirtToPhys(data->texture.data) : 0;
    data->baseParam = data->texture.param & ~TEX_PARAM_SAMPLER_MASK;
}

static inline bool IsSkinProgram(ShaderProgram program)
{
    return program == PROGRAM_SKIN_WORLD || program == PROGRAM_SKIN_PED;
}

// Room for words, keeping the frame-end reserve
static inline bool DirectRoom(RenderContext &c, u32 words)
{
    if (!c.direct.lost && PortGpuRoom(c.writer, words))
        return true;
    c.direct.lost = true;
    return false;
}

// One register write, masked bytes
static inline void Emit(RenderContext &c, u32 reg, u32 mask, u32 value)
{
    PortGpuEmit(c.writer, reg, mask, value);
}

// Values to one register, or consecutive ones
// - as GPUCMD_Add: pad when count is even
static inline void EmitWrites(RenderContext &c, u32 reg, bool incremental, const u32 *values, u32 count)
{
    PortGpuEmitWrites(c.writer, reg, incremental, values, count);
}

static inline void NoteDraw(RenderContext &c, u32 primitive, u32 count, const void *data)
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

static inline void InitRasterData(RasterData *data, RwRaster *raster)
{
    memset(data, 0, sizeof(*data));
    data->levels = 1;
    data->refillSlot = -1;
    data->ownerRaster = raster;
}

static inline void LinkRasterData(RwRaster *raster, RasterData *data)
{
    data->ownerRaster = raster;
    data->allPrev = NULL;
    data->allNext = rasterDataHead;
    if (rasterDataHead)
        rasterDataHead->allPrev = data;
    rasterDataHead = data;
    raster->privateFlags |= RASTER_HAS_DATA_FLAG;
}

static inline void UnlinkRasterData(RwRaster *raster, RasterData *data)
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

static inline RasterData *FindRasterData(RwRaster *raster)
{
    if (!raster || !(raster->privateFlags & RASTER_HAS_DATA_FLAG))
        return NULL;
    return RWPLUGINOFFSET(RasterData, raster, rasterPluginOffset);
}

static inline RasterData *GetRasterData(RwRaster *raster)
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

static inline const PortCameraCopyLayout *CameraCopyLayout(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->cameraCopy ? &data->copyLayout : NULL;
}

static inline bool HasCameraCopy(RwRaster *raster)
{
    return CameraCopyLayout(raster) != NULL;
}

static inline bool HasOffscreenTarget(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    return data && data->allocated && data->offscreenTarget != NULL;
}

// Camera-texture rasters hold no image unless RasterRenderFast or an offscreen RT backs them
static inline bool CameraTexture(RwRaster *raster)
{
    while (raster && raster->parent && raster->parent != raster)
        raster = raster->parent;
    return raster && RwRasterGetType(raster) == rwRASTERTYPECAMERATEXTURE;
}

// Return true when a raster counts toward the VRAM camera copy byte total.
static inline bool HoldsVramCameraCopy(const RasterData *data)
{
    return data->allocated && data->vram && !data->offscreenTarget &&
           (data->cameraCopy ||
            (data->ownerRaster && RwRasterGetType(data->ownerRaster) == rwRASTERTYPECAMERATEXTURE));
}

// Forget the VRAM camera copy byte total when this raster counts toward it.
// - Call it before the raster stops counting, or after it starts.
static inline void NoteVramCameraCopyChange(const RasterData *data)
{
    if (HoldsVramCameraCopy(data))
        vramCameraCopyBytes.Forget();
}

// Position attribute (field 0) is always loaded from the vertex buffer
static inline bool WorldFieldLoaded(int field)
{
    return field == 0 || (vpath.fields ? (vpath.fields & BIT(field)) != 0 : field < vpath.attributes);
}

static inline u32 WorldFetchedBytes()
{
    if (!vpath.fields)
        return FIELD_BYTES[vpath.attributes];
    u32 bytes = 0;
    for (int field = 0; field < 5; field++)
        if (WorldFieldLoaded(field))
            bytes += FIELD_BYTES[field + 1] - FIELD_BYTES[field];
    return bytes;
}

static inline void NoteVramTextureUse(RasterData *data)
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

// Make CPU writes visible to the GPU
// - every linear buffer the GPU reads goes through here
// - call it before the draw that reads the buffer
static inline void FlushForGpu(const void *data, size_t bytes)
{
    PortGpuFlush(data, bytes);
}

static inline C3D_RenderTarget *ActiveTopTarget()
{
    return postActiveTarget ? postActiveTarget : topTarget;
}

static inline void CopyActiveLights(PortWorldLights &dst, const PortWorldLights &src)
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

template <typename T> inline void FarAppend(FarRecordTag tag, const T &data)
{
    void *slot = FarReserve(tag, (uint32_t)sizeof(data));
    if (slot)
        memcpy(slot, &data, sizeof(data));
}

// Cross-TU functions defined in render_far_3ds.cpp
void FarBreak(FarBreakReason reason);
void FarAppendObject(const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3]);
void FarAppendLights(const PortWorldLights *lights);
void StartFarVerify();
void StopFarVerify();
void CollectFarList();
void FlushFarList();

// Cross-TU functions defined in render_textures_3ds.cpp
void ReleasePixels(RasterData &data);
void FreeTextureStorage(void *storage, size_t bytes);
void FreeVramTextureStorage(void *storage, size_t bytes);
void DrainGxQueueNow();
void DrainGxQueueTimeout(s64 timeoutNs);
void ClearVramPendingQueue();
bool DemoteVramGameTexture(RasterData *data, bool gpuAlreadyIdle, bool immediateVramFree);
bool DemoteOneVramForTargetAlloc();
void DemoteVramGameTexturesUntilFree(size_t requiredFreeBytes, bool gpuAlreadyIdle);
size_t ModeCameraCopyBytes(int mode);
void PromoteVramGameTextures();
void FormatVramTexReport(char *detail, size_t size);
void ReleaseRaster(RasterData &data);
void UploadRGBA(RenderContext &c, RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width,
                RwUInt32 height);
void FillGpuTexture(RasterData *data);
void ReadbackRGBA(RasterData *data, RwUInt32 level, RwUInt8 *destination, RwUInt32 width, RwUInt32 height);
bool ReleaseDeferred();
bool CreateGpuTexture(RwRaster *raster, RasterData *data, RwUInt32 levels, bool alpha, bool degrade);
// Replace linear texture storage with an already accounted texture between draws.
void ReplaceTextureStorage(RwRaster *raster, RasterData *data, const C3D_Tex &texture, size_t bytes);
// Drop upscaling bookkeeping for a radar tile whose storage is being released.
void ForgetRadarTile(RasterData *data);
bool CreateWhiteTexture();
void DeleteWhiteTexture();
bool CreateFogRamp();
void DeleteFogRamp();
RwBool NativeTextureRead(void *streamIn, void *textureOut, RwInt32);
RwBool NativeTextureGetSize(void *sizeOut, void *, RwInt32);

// Cross-TU functions defined in render_post_3ds.cpp
void ReleaseBloomTargets();
RwBool RasterRenderFast(void *srcIn, void *rectIn, RwInt32);

// Cross-TU functions defined in render_rw_device_3ds.cpp
void FreeRenderTargetNow(C3D_RenderTarget *target, void *colorVram, size_t rtBytes);
void QueueRenderTargetDelete(C3D_RenderTarget *target, void *colorVram, size_t rtBytes);
void WaitGxQueueIdle();
void ForgetBoundRaster(RenderContext &c, RwRaster *raster, RasterData *data);
void EnsureGxQueueRoom(int margin);
void BindStereoTargetPrefix(C3D_RenderTarget *target, float stereoX, float stereoY, bool splitPrefix);
void InvalidateStereoDrawState();
void FlushAndSplitFrame(int queueMargin);

// Cross-TU functions defined in render_3ds.cpp
void SetMatrixUniform(RenderContext &c, int id, const C3D_Mtx *matrix, int rows);
void EmitTexture(RenderContext &c, int unit, const C3D_Tex *texture);
void EnterDirect(RenderContext &c);
void ExitDirect(RenderContext &c);
void CloseCopies();
void BeginDirectFrame(RenderContext &c);
void InitPedLightEnv();
void UnbindPedLightEnv(RenderContext &c);
void InvalidateNativeState(RenderContext &c);
void InvalidateFarState(RenderContext &c);
void SetIm2DAttributes();
void PrepareDirectComponents();
void FindWorldUniforms();
void MarkWorldUniforms();
void UpdateIm2DProjection(RenderContext &c);
void RecordHardwareScissorReset(RenderContext &c);
void ApplyScissor(RenderContext &c, bool squeezed);
void UpdateIm2DDepthParams(RenderContext &c);
void UseProgram(RenderContext &c, ShaderProgram program);
void BindTexture(RenderContext &c, int unit, C3D_Tex *texture);
void ResolveTexture(const DrawTexture &source, ResolvedTexture &resolved);
bool ReserveCommands(RenderContext &c, RwInt32 vertices);
#ifdef GTASA_3DS_TEST_HARNESS
void ApplyViewSide();
void DrawFillScreens(RenderContext &c);
#else
static inline void ApplyViewSide() {}
#endif
void FlushColourFilter(RenderContext &c);
RwBool SubmitIndexed(RenderContext &c, RwPrimitiveType type, const RwIm2DVertex *vertices, RwInt32 numVertices,
                     const RwImVertexIndex *indices, RwInt32 numIndices);
RwBool SubmitPrimitive(RenderContext &c, RwPrimitiveType type, RwIm2DVertex *vertices, RwInt32 numVertices);
void SetupView(RenderContext &c, RwCamera *camera);
void SetObjectMatrix(RenderContext &c, const float model[3][3], const float translation[3], const float posOffset[3],
                     const float posScale[3]);
bool SameLights(const PortWorldLights &a, const PortWorldLights &b, int count);
void ReportScene(RenderContext &c);
int PartsQueueReserve();
void SendPart(RenderContext &c, gxCmdQueue_s *queue);
void SetWorldLights(RenderContext &c, const PortWorldLights *lights);
void SetDayNight(RenderContext &c, RwReal balance);
void ResolveDrawWithTexture(RenderContext &c, const PortWorldMesh &mesh, const ResolvedTexture &resolvedTex,
                            bool grass, ResolvedDraw &draw);
bool WriteDraw(RenderContext &c, const PortWorldMesh &mesh, const ResolvedDraw &draw);
bool DefaultVertexPath();

}  // namespace Render3ds

#endif
