// Console rules the emulator does not enforce:
// - shaders write each output once, whole
// - FlushForGpu before the GPU reads a buffer
// - BindTexture never binds NULL on any unit
#include "render_internal_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "platform/platform.h"
#include "command_parts_3ds.h"
#include "ctru_abi_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "draw_passes_3ds.h"
#include "fx_fill_3ds.h"
#include "im2d_prim_3ds.h"
#include "paths_3ds.h"
#include "pipeline_3ds.h"
#include "render_stage_3ds.h"
#include "skin_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_palette_3ds.h"
#include "vertex_path_3ds.h"
#include "vehicle_pipe_3ds.h"
#include "vfx_settings_3ds.h"
#include "view_aspect_3ds.h"
#include "visibility_3ds.h"
#include "skeleton/skeleton.h"

using namespace Render3ds;

namespace Render3ds {

// Exact lookup table for byte-to-unit-float color conversions without division.
extern const float BYTE_TO_FLOAT[256] = {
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

// Bytes of the first n PortWorldVertex fields
extern const u32 FIELD_BYTES[6] = {0, 12, 16, 24, 28, 32};

// Per-frame Im3D and grass vertices and indices sized with headroom above dense-scene peaks.
const size_t TRANSIENT_BYTES = 11 * 256 * 1024;
const VertexPathSwitches VERTEX_PATH_START = {5, 0, false, false, 16, false, 0, false, 100, true};

DVLB_s *im2dDvlb;
shaderProgram_s im2dProgram;
shaderProgram_s worldProgram;
// Optional grass vertex shader, ready only when its entry and uniform load
shaderProgram_s grassProgram;
bool grassProgramReady;
int grassBendUniform = -1;
int im2dDepthParamsUniform = -1;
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
bool pedLightReady;
DVLB_s *skinDvlb;
shaderProgram_s skinWorldProgram;
shaderProgram_s skinPedProgram;
bool skinWorldProgramReady;
bool skinPedProgramReady;
SkinUniforms skinUniforms;
WorldUniforms worldUniforms;
int projectionUniform;
RwUInt8 *transientBuffer;
// Transient ring capacity in bytes, overridable at startup before allocation
size_t transientBytes = TRANSIENT_BYTES;
// Monotonic frame counter exposed via PortRenderFrameSerial for per-frame buffer reuse
RwUInt32 frameSerial;
size_t transientUsed;
C3D_Mtx im2dProjection;
float im2dProjectionLeft = 0.0f;
float im2dProjectionRight = DISPLAY_WIDTH;
bool im2dProjectionOffscreen;
size_t largestMesh;
size_t frameMeshBytes;
size_t frameMeshPeak;
unsigned long rejectedTotal;
// Count of 2D draws that fell back after transient ring exhaustion
unsigned long im2dRingRefused;
#ifdef GTASA_3DS_TEST_HARNESS
CompareState compare;
#endif
CommandParts parts = {false, false, 0, 0, 0, 0, false, true, false, 0};
CommandChecksum commandChecksum;
#ifdef GTASA_3DS_TEST_HARNESS
GpuCostSwitches gpuCost = {0, 1000, 0, 0, 0, false};
#else
GpuCostSwitches gpuCost = {0, false};
#endif
VertexPathSwitches vpath = VERTEX_PATH_START;
DebugFilter debugFilter;
int debugDrawCount;
RwRGBA debugClearColor;
RwInt32 debugClearMode;

RenderContext mainContext = {
    {&gpuCmdBuf, &gpuCmdBufOffset, &gpuCmdBufSize, GX_RESERVED_WORDS, NULL, NULL, false},
    -1.0f,
    C3D_FVUnif[GPU_VERTEX_SHADER],
    &C3D_BoolUnifs[GPU_VERTEX_SHADER],
    C3D_IVUnif[GPU_VERTEX_SHADER],
    true,
};

}  // namespace Render3ds

namespace {

const int MAX_VERTICES = 1536;
const int MAX_INDICES = 4096;
// Three immediate attributes, four words each
const u32 GX_WORDS_PER_VERTEX = 12;
// World draw: state, uniforms and DrawElements
const u32 GX_WORDS_PER_WORLD_DRAW = 512;
const u64 SCENE_REPORT_TICKS = 10ULL * SYSCLOCK_ARM11;
const int PORT_SKIN_MAX_DIRECTIONALS = 5;
const int VERTEX_LAYOUT_SKIN = -1;
const int PED_MAX_LIGHTS = 4;
const int PED_MAX_LOCAL_LIGHTS = 2;
// Split first command part after 48 draws, then every 192 up to 6
const unsigned PARTS_FIRST_DRAWS = 48;
const unsigned PARTS_STEP_DRAWS = 192;
const int PARTS_MAX = 6;
// Limit mid-frame command splits in stereo 3D so right-eye replay avoids excessive tile flushes.
const int STEREO_PARTS_MAX = 2;
// GX queue entries kept free for the frame end
// - final list, display transfer, two spare
const int PARTS_QUEUE_RESERVE = 4;
// Minimum buffered command words (4 KiB) required before emitting a tail split
const u32 PARTS_TAIL_MIN_WORDS = 1024;
#ifdef GTASA_3DS_TEST_HARNESS
// The fill colour: white at alpha 16
const RwUInt32 FILL_COLOUR = 0x10ffffff;
#endif
// BufInfo_Init's base: buffer offsets count from it
const u32 BUFFER_BASE = 0x18000000;
// World buffer: stride 32, 5 attributes, loaders 0-4
const u32 WORLD_BUFFER_PERMUTATION = 0x43210;
const u32 WORLD_BUFFER_CONFIG = (sizeof(PortWorldVertex) << 16) | (5u << 28);
const int DEBUG_DRAWS = 96;
// Mode 9: unfiltered columns from here
const int DEBUG_FILTER_EDGE = DISPLAY_WIDTH - 16;
// Mode 9: colour log interval, keeps game speed
const unsigned DEBUG_REPORT_FRAMES = 64;

// Constant register base for wheel-set matrices following normalMatrix:
// - omitted from MarkWorldUniforms because each set draw writes it fresh
// - no other shader program shares these constant register slots
int wheelRowsUniform = -1;
int im2dProjectionOffscreenW;
int im2dProjectionOffscreenH;
#ifdef GTASA_3DS_TEST_HARNESS
// The compare alternates Im2D paths, not world ones
bool compareIm2D;
// The compare alternates parts, not world paths
bool compareParts;
#endif

struct PedLightCache {
    bool valid;
    unsigned viewSerial;
    unsigned lightsSerial;
    u32 colorRgb;
    float surfaceAmbient;
    float surfaceDiffuse;
    RwUInt32 rimColor;
};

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

C3D_LightEnv pedLightEnv;
C3D_Light pedLights[PED_MAX_LIGHTS];
C3D_LightLut pedLutSpec;
C3D_LightLut pedLutFresnel;
C3D_LightLutDA pedLutDistAttn[PED_MAX_LOCAL_LIGHTS];
float pedLocalScale[PED_MAX_LOCAL_LIGHTS];
PedLightCache pedLightCache;
SkinUniformCache skinCache;
unsigned sceneFrames;
u64 sceneStartTick;
size_t geometryBytes;
size_t geometryPeak;
size_t transientPeak;
// Buffered Im2D toggle and the per-frame latched state used during rendering
bool im2dEnabled = true;
bool im2dBuffer = true;
VertexPathSwitches vpathWanted = VERTEX_PATH_START;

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

// Cold debug telemetry kept outside RenderContext so hot state fits L1D cache.
DebugClass debugClasses[PORT_DRAW_CLASSES];
DebugDraw debugDraws[DEBUG_DRAWS];
PortWorldLights debugLights;

C3D_AttrInfo directComponentLayouts[PORT_WORLD_LAYOUT_COUNT];
u32 directFixedNormal[3];
float im2dChannel[256];
bool im2dChannelReady;
unsigned long im2dTypes[rwPRIMTYPEPOINTLIST + 1];
unsigned long im3dTypes[rwPRIMTYPEPOINTLIST + 1];

// Forward declarations for TU-local helpers
void SetWorldAttributes();
void WriteDirectComponents(RenderContext &c, int layout);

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

// TEV stage id, six registers from GPUREG_TEXENV0_SOURCE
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

// Pack unloaded attribute gaps into padding words inside the PICA buffer descriptor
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

// Index range and draw trigger registers, 32 words at most
void EmitIndexedDraw(RenderContext &c, GPU_Primitive_t primitive, u32 indexAddress, u32 indexType, RwUInt32 count)
{
    bool triangles = primitive == GPU_TRIANGLES;
    Emit(c, GPUREG_PRIMITIVE_CONFIG, 0x2, triangles ? GPU_GEOMETRY_PRIM : primitive);
    Emit(c, GPUREG_RESTART_PRIMITIVE, 0xF, 1);
    Emit(c, GPUREG_INDEXBUFFER_CONFIG, 0xF, (indexAddress - BUFFER_BASE) | (indexType << 31));
    Emit(c, GPUREG_NUMVERTICES, 0xF, count);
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
    u32 indexType = geometry.narrow ? C3D_UNSIGNED_BYTE : C3D_UNSIGNED_SHORT;
    for (int repeat = 0; repeat < geometry.repeats; repeat++)
        EmitIndexedDraw(c, geometry.primitive, geometry.indexAddress, indexType, geometry.drawn);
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
    c.objectModelViewUploaded = false;
    c.objectMvpUploaded = false;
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

    // Read rim sky tint from the last directional light because dynamic lights prepend ahead of sun.
    const int totalDirs = lights.directionals < PORT_MAX_DIRECTIONALS ? lights.directionals : PORT_MAX_DIRECTIONALS;
    const int sunIdx = totalDirs - 1;
    float sunR = sunIdx >= 0 ? lights.color[sunIdx].red : 0.0f;
    float sunG = sunIdx >= 0 ? lights.color[sunIdx].green : 0.0f;
    float sunB = sunIdx >= 0 ? lights.color[sunIdx].blue : 0.0f;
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

// Write component registers for the selected vertex layout (4 or 5 attributes, float or packed)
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

void StateTexture(const RenderContext &c, DrawTexture &texture)
{
    texture.data = GetRasterData(c.state.texture);
    texture.filter = c.state.filter;
    texture.addressU = c.state.addressU;
    texture.addressV = c.state.addressV;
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

void ApplyCombiner(RenderContext &c, bool fog, bool world, bool opaqueTex = false, bool alphaOnly = false)
{
    bool offscreenShadow = c.view.offscreenTarget != NULL && world;
    if (offscreenShadow)
        fog = false;
    RwUInt32 fogColor = fog ? c.state.fogColor : 0;
    // Debug modes differ per program: no cache
    if (!RENDER_DEBUG && c.native.fixedValid && c.native.fog == fog && c.native.fogColor == fogColor &&
        c.native.opaqueTex == opaqueTex && c.native.alphaOnly == alphaOnly &&
        c.native.offscreenShadow == offscreenShadow) {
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
    } else if (alphaOnly) {
        // Sample GPU_A8 font alpha while taking glyph RGB directly from vertex color.
        C3D_TexEnvSrc(environment, C3D_RGB, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_RGB, GPU_REPLACE);
        C3D_TexEnvSrc(environment, C3D_Alpha, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(environment, C3D_Alpha, GPU_MODULATE);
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
    c.native.alphaOnly = alphaOnly;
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
        ApplyCombiner(c, fog, world, texture.opaqueTex, texture.alphaOnly);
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

void CountType(unsigned long *types, RwPrimitiveType type)
{
    types[type >= rwPRIMTYPELINELIST && type <= rwPRIMTYPEPOINTLIST ? type : 0]++;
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

inline bool CanUseWorldMvp(const RenderContext &c, bool grass, bool pedFrag, bool locals, bool cameraNormal, bool rows)
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (gpuCost.world != WORLD_START)
        return false;
#endif
    return worldUniforms.mvp >= 0 && worldUniforms.useMvp >= 0x68 && c.activeProgram == PROGRAM_WORLD &&
           c.view.perspective && c.view.eyes == 1 && !grass && !pedFrag && !locals && !cameraNormal && !rows;
}

void UploadMvpMatrix(RenderContext &c)
{
    const C3D_Mtx &p = c.view.projection[0];
    const C3D_FVec *mv = c.objectModelView;
    C3D_FVec rows[4];
    for (int i = 0; i < 3; i++) {
        const float px = p.r[i].x;
        const float py = p.r[i].y;
        const float pz = p.r[i].z;
        rows[i].x = px * mv[0].x + py * mv[1].x + pz * mv[2].x;
        rows[i].y = px * mv[0].y + py * mv[1].y + pz * mv[2].y;
        rows[i].z = px * mv[0].z + py * mv[1].z + pz * mv[2].z;
        rows[i].w = px * mv[0].w + py * mv[1].w + pz * mv[2].w + p.r[i].w;
    }
    // Perspective projection row 3 is (0, 0, 1, 0), so clip w equals view z directly.
    rows[3] = mv[2];
    SetFloatUniforms(c, worldUniforms.mvp, rows, 4);
    c.objectMvpUploaded = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(4);
}

// Lazily upload MVP or modelview plus required normal matrices before a draw reads them.
inline void EnsureObjectTransform(RenderContext &c, bool useMvp, bool needNormals, bool needCameraNormals)
{
    if (!c.objectValid)
        return;
    if (useMvp) {
        if (!c.objectMvpUploaded)
            UploadMvpMatrix(c);
        if (needNormals && !c.objectNormalsValid)
            UploadNormalMatrix(c);
    } else {
        if (!c.objectModelViewUploaded) {
            if (needNormals && !c.objectNormalsValid && worldUniforms.normalMatrix == worldUniforms.modelview + 3) {
                C3D_FVec rows[6];
                memcpy(rows, c.objectModelView, 3 * sizeof(C3D_FVec));
                for (int i = 0; i < 3; i++) {
                    rows[3 + i].x = c.objectModel[0][i];
                    rows[3 + i].y = c.objectModel[1][i];
                    rows[3 + i].z = c.objectModel[2][i];
                    rows[3 + i].w = 0.0f;
                }
                SetFloatUniforms(c, worldUniforms.modelview, rows, 6);
                c.objectModelViewUploaded = true;
                c.objectNormalsValid = true;
                c.worldUniformsCached = true;
                if (c.main)
                    PortCountersUniforms(6);
            } else {
                SetFloatUniforms(c, worldUniforms.modelview, c.objectModelView, 3);
                c.objectModelViewUploaded = true;
                c.worldUniformsCached = true;
                if (c.main)
                    PortCountersUniforms(3);
            }
        }
        if (needNormals && !c.objectNormalsValid)
            UploadNormalMatrix(c);
    }
    if (needCameraNormals && !c.objectCameraNormalsValid)
        UploadCameraNormalMatrix(c);
}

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
            mainContext.objectModelViewUploaded = false;
            mainContext.objectMvpUploaded = false;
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
                     bool infinityDepth, bool useMvp)
{
    u16 bits = (lit ? 1 : 0) | (directionals ? 2 : 0) | (dayNight ? 4 : 0) | (fog ? 8 : 0) | (locals ? 16 : 0) |
               (infinityDepth ? 32 : 0) | (useMvp ? 64 : 0);
    if (c.uniformCache.boolsValid && c.uniformCache.bools == bits)
        return;
    SetBoolUniform(c, worldUniforms.lit, lit);
    SetBoolUniform(c, worldUniforms.directionals, directionals);
    SetBoolUniform(c, worldUniforms.locals, locals);
    SetBoolUniform(c, worldUniforms.dayNight, dayNight);
    SetBoolUniform(c, worldUniforms.fog, fog);
    if (worldUniforms.stereoInfinity >= 0x68)
        SetBoolUniform(c, worldUniforms.stereoInfinity, infinityDepth);
    if (worldUniforms.useMvp >= 0x68)
        SetBoolUniform(c, worldUniforms.useMvp, useMvp);
    c.uniformCache.bools = bits;
    c.uniformCache.boolsValid = true;
    c.worldUniformsCached = true;
    if (c.main)
        PortCountersUniforms(1);
}

// World draw: direct writes or citro3d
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
            bool mipLinear =
                data->levels > 1 && (filter == rwFILTERLINEARMIPNEAREST || filter == rwFILTERLINEARMIPLINEAR);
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

}  // namespace

namespace Render3ds {

void SetMatrixUniform(RenderContext &c, int id, const C3D_Mtx *matrix, int rows)
{
    SetFloatUniforms(c, id, matrix->r, rows);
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
    c.objectModelViewUploaded = false;
    c.objectMvpUploaded = false;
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

void SetIm2DAttributes()
{
    C3D_AttrInfo *attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 4);
    AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 4);
    AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
}

void PrepareDirectComponents()
{
    for (int i = 0; i < PORT_WORLD_LAYOUT_COUNT; i++)
        BuildWorldAttributes(&directComponentLayouts[i], i, false);
    const u32 values[4] = {f32tof24(0.0f), f32tof24(0.0f), f32tof24(127.0f), f32tof24(0.0f)};
    PortWorldPackFixed(values, directFixedNormal);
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
    worldUniforms.mvp = WorldUniform("mvp");
    worldUniforms.useMvp = WorldUniform("useMvp");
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
        {worldUniforms.mvp, 4},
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
    if (worldUniforms.stereoInfinity >= 0x68) {
        bool im2dInfinity = !bottomPassActive && !c.view.offscreenTarget && c.infinityDepth;
        u16 bit = (u16)BIT(worldUniforms.stereoInfinity - 0x68);
        bool current = (C3D_BoolUnifs[GPU_VERTEX_SHADER] & bit) != 0;
        if (current != im2dInfinity) {
            SetBoolUniform(c, worldUniforms.stereoInfinity, im2dInfinity);
            c.uniformCache.boolsValid = false;
        }
    }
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
        resolved.alphaOnly = data->alphaOnly;
        bool linear = source.filter == rwFILTERLINEAR || source.filter == rwFILTERMIPLINEAR ||
                      source.filter == rwFILTERLINEARMIPLINEAR;
        bool mipLinear =
            data->levels > 1 && (source.filter == rwFILTERLINEARMIPNEAREST || source.filter == rwFILTERLINEARMIPLINEAR);
        GPU_TEXTURE_FILTER_PARAM filt = linear ? GPU_LINEAR : GPU_NEAREST;
        GPU_TEXTURE_FILTER_PARAM mipFilt = mipLinear ? GPU_LINEAR : GPU_NEAREST;
        GPU_TEXTURE_WRAP_PARAM wrapS = data->cameraCopy ? WrapMode(source.addressV) : WrapMode(source.addressU);
        GPU_TEXTURE_WRAP_PARAM wrapT = data->cameraCopy ? WrapMode(source.addressU) : WrapMode(source.addressV);
        if (data->nearestOnly) {
            filt = GPU_NEAREST;
            mipFilt = GPU_NEAREST;
            wrapS = GPU_CLAMP_TO_EDGE;
            wrapT = GPU_CLAMP_TO_EDGE;
        } else if (data->alphaOnly) {
            if (data->levels > 1 && linear)
                mipFilt = GPU_LINEAR;
            wrapS = GPU_CLAMP_TO_EDGE;
            wrapT = GPU_CLAMP_TO_EDGE;
        }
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
        resolved.alphaOnly = false;
        resolved.border = whiteTexture.border;
        resolved.dim = whiteTexture.dim;
        resolved.param = whiteTexture.param;
        resolved.lodParam = whiteTexture.lodParam;
        resolved.fmt = (u8)(whiteTexture.fmt & 0xF);
        resolved.address = whiteTexturePhysAddress ? whiteTexturePhysAddress : osConvertVirtToPhys(whiteTexture.data);
    }
}

// Room in the command buffer, keeping the frame-end reserve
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
    c.view.perspective = projection.r[3].x == 0.0f && projection.r[3].y == 0.0f &&
                         projection.r[3].z == 1.0f && projection.r[3].w == 0.0f;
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
    c.objectModelViewUploaded = false;
    c.objectMvpUploaded = false;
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

// Compute camera-relative object modelview rows and defer GPU upload until draw dispatch.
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
    for (int i = 0; i < 3; i++) {
        c.objectModelView[i].x = c.view.rotation[i][0] * scaledModel[0][0] + c.view.rotation[i][1] * scaledModel[0][1] +
                                 c.view.rotation[i][2] * scaledModel[0][2];
        c.objectModelView[i].y = c.view.rotation[i][0] * scaledModel[1][0] + c.view.rotation[i][1] * scaledModel[1][1] +
                                 c.view.rotation[i][2] * scaledModel[1][2];
        c.objectModelView[i].z = c.view.rotation[i][0] * scaledModel[2][0] + c.view.rotation[i][1] * scaledModel[2][1] +
                                 c.view.rotation[i][2] * scaledModel[2][2];
        c.objectModelView[i].w = c.view.rotation[i][0] * shiftedTranslation[0] +
                                 c.view.rotation[i][1] * shiftedTranslation[1] +
                                 c.view.rotation[i][2] * shiftedTranslation[2];
    }
    memcpy(c.objectModel, model, sizeof(c.objectModel));
    memcpy(c.objectTranslation, translation, sizeof(c.objectTranslation));
    memcpy(c.objectPosOffset, posOffset, sizeof(c.objectPosOffset));
    memcpy(c.objectPosScale, posScale, sizeof(c.objectPosScale));
    c.objectValid = true;
    c.objectModelViewUploaded = false;
    c.objectMvpUploaded = false;
    c.objectNormalsValid = false;
    c.objectCameraNormalsValid = false;
    if (c.main)
        InvalidateSkinCache();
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

// Keep extra GX queue entries free when front-buffer copy and bloom remain
int PartsQueueReserve()
{
    int reserve = PARTS_QUEUE_RESERVE + (farVerify.listPending ? 1 : 0);
    if (!PortVfxGetBloom() || bloomUsedThisFrame)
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
        if (!firstGpuSubmitTick)
            firstGpuSubmitTick = svcGetSystemTick();
        parts.firstTick = start;
    }
    gxCmdQueueRun(queue);
    parts.count++;
    parts.nextDraws = c.frameStats.draws + PARTS_STEP_DRAWS;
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

void SetDayNight(RenderContext &c, RwReal balance)
{
    c.dayNightBalance = balance;
}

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

bool WriteDraw(RenderContext &c, const PortWorldMesh &mesh, const ResolvedDraw &draw)
{
    c.state.vertexAlpha = mesh.vertexAlpha;
    ApplyResolvedRenderState(c, draw.texture, true, draw.fogStage, draw.cull, draw.blendPass);
    const bool useMvp = CanUseWorldMvp(c, draw.grass, false, draw.locals, false, mesh.rows);
    SetBoolUniforms(c, draw.lit, draw.directionals, c.dayNightBalance >= 0.0f, c.state.fog, draw.locals,
                    mesh.infinityDepth, useMvp);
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
    EnsureObjectTransform(c, useMvp, draw.directionals, draw.locals);
    RecordDebugDraw(c, mesh, draw.lit, draw.textureAlpha, draw.textured);
    return WriteDirect(c, mesh, draw.geometry);
}

bool DefaultVertexPath()
{
    return vpath.attributes == VERTEX_PATH_START.attributes && vpath.fields == VERTEX_PATH_START.fields &&
           vpath.pack == VERTEX_PATH_START.pack && vpath.vram == VERTEX_PATH_START.vram &&
           vpath.indexBits == VERTEX_PATH_START.indexBits && vpath.lists == VERTEX_PATH_START.lists &&
           vpath.cull == VERTEX_PATH_START.cull && vpath.clip == VERTEX_PATH_START.clip &&
           vpath.percent == VERTEX_PATH_START.percent;
}

}  // namespace Render3ds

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

// Split command list between whole entities once the per-part draw threshold is reached:
// - skipped while recording far lists or holding a pending colour-filter quad
void PortRenderPartPoint()
{
    if (farVerify.recording)
        return;
    int maxParts = stereoOutputActive ? STEREO_PARTS_MAX : PARTS_MAX;
    if (!parts.frame || !frameActive || mainContext.view.offscreenTarget ||
        mainContext.frameStats.draws < parts.nextDraws || parts.count >= maxParts || mainContext.colourFilter.pending)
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
    mainContext.objectModelViewUploaded = false;
    mainContext.objectMvpUploaded = false;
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

void PortRenderSetDayNight(RwReal balance)
{
    if (!memcmp(&balance, &mainContext.dayNightBalance, sizeof(balance)))
        return;
    FarAppend(FAR_RECORD_DAY_NIGHT, balance);
    SetDayNight(mainContext, balance);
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
    bool passMayUseCameraNormal = !offscreenShadow && !pedFrag && mainContext.renderPassSet;
    bool useMvp = CanUseWorldMvp(mainContext, grass, pedFrag, drawLocals, passMayUseCameraNormal, mesh.rows);
    SetBoolUniforms(mainContext, lit, drawDirectionals,
                    !offscreenShadow && mainContext.dayNightBalance >= 0.0f,
                    !offscreenShadow && mainContext.state.fog,
                    drawLocals,
                    !offscreenShadow && mesh.infinityDepth,
                    useMvp);
    SetMaterialColor(mainContext, mesh.color);
    SetUniform(mainContext, worldUniforms.surface, mainContext.uniformCache.surface,
               mainContext.uniformCache.surfaceValid, mesh.surfaceAmbient, mesh.surfaceDiffuse, 0.0f, 0.0f);
    SetUniform(mainContext, worldUniforms.shading, mainContext.uniformCache.shading,
               mainContext.uniformCache.shadingValid, mainContext.dayNightBalance, mainContext.view.fogScale,
               mainContext.view.fogOffset, 0.0f);
    // Grass vertices carry raw float UVs and skip packed 16-bit UV scaling
    if (!grass)
        SetUvTransform(mainContext, mesh);
    EnsureObjectTransform(mainContext, useMvp, drawDirectionals, drawLocals || pedFrag);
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

bool PortRenderRepeatDraw(GPU_Primitive_t primitive, const RwUInt16 *indices, u32 indexPhysAddr, RwUInt32 numIndices)
{
    RenderContext &c = mainContext;
    // Diagnostic paths and recorded lists need every draw resolved in full.
    if (!c.direct.active || !c.direct.drawn || c.view.offscreenTarget || PortRenderStereoActive() || copies.arena ||
        vpath.percent != 100 || farVerify.recording || RENDER_DEBUG || indexPhysAddr < BUFFER_BASE || !numIndices)
        return false;
    if (!ReserveWorldCommands(c) || !DirectRoom(c, 32))
        return false;
    bool timing = c.main && PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    EmitIndexedDraw(c, primitive, indexPhysAddr, C3D_UNSIGNED_SHORT, numIndices);
    if (timing)
        PortCountersStage(PORT_STAGE_SUBMIT, stage);
    PortVisibilityCull(c.native.cullMode != GPU_CULL_NONE);
    c.frameStats.draws++;
    c.frameStats.indices += numIndices;
    if (c.main) {
        PortCountersDraw(primitive, numIndices, 0, false);
        PortCountersDirectDraw();
    }
    NoteDraw(c, primitive, numIndices, indices);
    return true;
}

bool PortRenderHidesZeroAlpha()
{
    return mainContext.state.alphaFunction == rwALPHATESTFUNCTIONGREATER && !mainContext.view.offscreenTarget;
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
