#ifndef GTASA_3DS_RENDER_H
#define GTASA_3DS_RENDER_H

#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>
#include "im3d_lines_3ds.h"
#include "local_lights_3ds.h"
#include "render_hooks_3ds.h"
#include "world_layout_3ds.h"

// Interface between the device and the pipelines
// - render_3ds.cpp owns frames, state and the draw helper
// - pipeline_3ds.cpp instances geometry and submits meshes

const int PORT_MAX_DIRECTIONALS = 8;

// One vertex of world.v.pica, 32 bytes
struct PortWorldVertex {
    float position[3];
    // Normal times 127, w unused
    RwInt8 normal[4];
    float texCoord[2];
    // Prelit or day colour
    RwRGBA color;
    // Night colour, day when absent
    // - car pipeline: packed second texture coordinate set
    RwRGBA night;
};

// Packed 20-byte static map vertex format without vertex normals.
struct PortWorldPackedVertex {
    RwInt16 position[4];
    RwInt16 texCoord[2];
    RwRGBA color;
    RwRGBA night;
};

// Packed 24-byte static map vertex format with vertex normals.
struct PortWorldPackedNormalVertex {
    RwInt16 position[4];
    RwInt8 normal[4];
    RwInt16 texCoord[2];
    RwRGBA color;
    RwRGBA night;
};

// Lights for one object, RenderWare D3D9 terms
struct PortWorldLights {
    // Summed ambient lights
    RwRGBAReal ambient;
    // World direction toward each light
    RwV3d direction[PORT_MAX_DIRECTIONALS];
    RwRGBAReal color[PORT_MAX_DIRECTIONALS];
    int directionals;
    // Resolved camera-space local point and spot light uniforms.
    PortLocalLight local[PORT_MAX_LOCALS];
    int locals;
    int directionalsDropped;
    int localsDropped;
};

// Which pipeline issued a draw
enum PortDrawClass {
    PORT_DRAW_SECTOR,
    PORT_DRAW_ATOMIC,
    PORT_DRAW_BUILDING,
    PORT_DRAW_BUILDING_DN,
    PORT_DRAW_IM3D,
    PORT_DRAW_CLASSES,
};

// One indexed draw of buffered vertices
struct PortWorldMesh {
    PortDrawClass drawClass;
    // Linear memory, flushed before the frame ends
    const void *vertices;
    const RwUInt16 *indices;
    // Precomputed physical addresses for lasting linear buffers; zero falls back to runtime lookup.
    u32 vertexPhysAddr;
    u32 indexPhysAddr;
    // Statistics only; 0 for a shared buffer
    RwUInt32 numVertices;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    // Vertex buffer layout enum value (0 selects 32-byte float).
    int vertexLayout;
    float uvScale[2];
    float uvOffset[2];
    // NULL draws white
    RwTexture *texture;
    // Im3D: the render state's raster instead
    bool stateTexture;
    // White unless the material modulates
    RwRGBA color;
    RwReal surfaceAmbient;
    RwReal surfaceDiffuse;
    bool lit;
    bool directionals;
    // When true, nonzero normal w selects per-vertex matrix rows.
    bool rows;
    bool vertexAlpha;
    // Select grass vertex shader interpreting normal w as bend weight.
    // - bend: world x and y offset per weight unit
    bool grassBend;
    RwReal bend;
    // Buffers remain allocated until PortRenderGeometryGone is called:
    // - vpath steps copy only such data
    bool lastingIndices;
    bool lastingVertices;
    // Mark skinned pedestrian mesh as eligible for per-fragment lighting.
    bool skinned;
    // Place geometry at optical infinity in stereoscopic 3D regardless of world distance.
    bool infinityDepth;
};

// A frame is open on a screen camera
bool PortRenderWorldReady();
// Configure transient ring capacity and query retained grass shader state:
// - ring size, before the renderer opens
// - grass program loaded
// - frames begun; a frame's buffers free at the next
void PortRenderSetTransientBytes(size_t bytes);
bool PortRenderGrassProgramReady();
RwUInt32 PortRenderFrameSerial();
// Batch up to six wheels of a vehicle into one draw:
// - at most this many wheels, 6 rows each
// - the shader's wheel rows follow the object's
// - each wheel's frame matrix, copy order
#define PORT_MAX_WHEEL_SET 6
bool PortRenderWheelSetsReady();
void PortRenderSetWheelSet(const RwMatrix *const *ltms, int count);
// The texture's alpha makes its draws blend
bool PortRenderTextureAlpha(RwTexture *texture);
const RwV3d *PortRenderViewOrigin();

// Per object: model matrix, NULL for world space
void PortRenderSetObject(const RwMatrix *ltm);
// Upload model matrix folded with packed vertex offset and scale.
void PortRenderSetObjectPacked(const RwMatrix *ltm, const float posOffset[3], const float posScale[3]);
// Vertices already relative to the view origin
void PortRenderSetCameraRelative();
void PortRenderSetLights(const PortWorldLights *lights);
// Day/night balance: 0 day, 1 night, negative off
void PortRenderSetDayNight(RwReal balance);

// Vehicle environment-map and specular state for upcoming draws:
// - env map: unit 2 at texcoord2, stage 1
// - specular: added to the vertex colour
struct PortRenderPass {
    // NULL: no env map
    RwTexture *envTexture;
    // Camera-space normal, else second UV
    bool envNormal;
    // Transform rows of (x, y, z, 1), projected
    float envU[4];
    float envV[4];
    float envW[4];
    // Map added times this
    float coefficient;
    // Map blended in by this
    float blend;
    // Scale additive environment map contribution by vertex diffuse color.
    bool diffuseEnv;
    bool specular;
    // World direction toward the light
    RwV3d specularToLight;
    // Light times material specular
    float specularColor[3];
    float specularPower;
};
// NULL ends the terms
// Pointer is read at each draw without copying:
// - the caller keeps it until the terms end
void PortRenderSetPass(const PortRenderPass *pass);
// After an atomic: the terms end
// - unit 2 keeps its map until it is destroyed
void PortRenderEndPasses();

// The shared eye-aware draw helper
bool PortRenderDrawMesh(const PortWorldMesh &mesh);
// Draw more indices with the state of the mesh drawn just before, or refuse
bool PortRenderRepeatDraw(GPU_Primitive_t primitive, const RwUInt16 *indices, u32 indexPhysAddr, RwUInt32 numIndices);
// Counts a mesh the pipelines could not draw
void PortRenderRejectMesh(const char *reason);

// Per-frame linear memory, reset each frame
// Allocate transient frame memory while keeping specified trailing bytes free.
void *PortRenderTransientAlloc(size_t bytes, size_t keep = 0);
// Record Im3D primitive type counts for the renderer report.
void PortRenderCountIm3DType(RwPrimitiveType type);
// Account Im3D draw cost; return false if class toggle drops it.
bool PortRenderIm3DMeter(RwPrimitiveType type, const void *vertices, RwInt32 stride, const RwImVertexIndex *indices,
                         RwUInt32 count, const RwMatrix *ltm, bool vertexAlpha);

// Geometry storage accounting, in bytes
void PortRenderGeometryAlloc(size_t bytes);
void PortRenderGeometryFree(size_t bytes);
// Notify renderer that geometry storage was freed to drop cached copies.
void PortRenderGeometryGone(const void *storage, size_t bytes);

// Record tagged linear memory usage snapshot for diagnostics.
void PortRenderLinearSnap(const char *label);
// Enable or disable GPU framebuffer-to-texture camera copy path.
void PortRenderSetCameraCopy(bool enabled);
// Enable or disable promoting hot textures into VRAM, demoting resident entries when disabled.
void PortRenderSetVramTexEnabled(bool enabled);
// Upgrade alpha-bearing decoded textures to RGBA8 inside scoped dictionary loads.
void Port3dsPushHqAlphaTextures(bool enabled);
// Configure renderer draw paths, command-list partitioning, and diagnostic comparison switches.
void PortRenderSetDirectDraws(bool enabled);
void PortRenderSetWorldApart(bool apart);
void PortRenderSetIm2DBuffer(bool enabled);
void PortRenderSetCommandParts(bool enabled);
void PortRenderSetCommandChecksum(bool enabled);
void PortRenderSetPartTail(bool enabled);
#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderCompareIm2D(bool im2d);
void PortRenderCompareFrame(int label, bool directPath);
void PortRenderSetFarVerify(bool enabled);
void PortRenderSetFarList(int mode);
void PortRenderCompareParts(bool enabled);
void PortRenderSetViewSide(unsigned thousandths);
void PortRenderSetFillScreens(int screens);
bool PortRenderSetWorldVariant(int variant);
#endif
// Control color write mask, query view basis, and grab screen.
void PortRenderSetColorWriteMask(RwUInt32 mask);
void PortRenderGetViewBasis(PortIm3DViewBasis *out);
bool PortRenderGrabTopScreen(RwUInt8 *rgbxOut, int width, int height);
#ifdef GTASA_3DS_TEST_HARNESS
// Copy the last presented bottom screen as 320x240 RGBX8, between frames only.
bool PortRenderGrabBottomScreen(RwUInt8 *rgbxOut, int width, int height);
#endif

// Four-weight GPU vertex-shader skinning mesh draw descriptor:
struct PortSkinMesh {
    PortDrawClass drawClass;
    const void *vertices;
    const RwUInt16 *indices;
    RwUInt32 numVertices;
    RwUInt32 numIndices;
    RwTexture *texture;
    RwRGBA color;
    RwReal surfaceAmbient;
    RwReal surfaceDiffuse;
    bool lit;
    bool vertexAlpha;
    // NULL reuses the currently uploaded bone palette
    const C3D_FVec *boneRows;
    int boneCount;
    // Monotonic palette generation; zero falls back to the latest gathered batch generation.
    uint32_t boneGen;
};
bool PortRenderSkinReady();
void PortRenderGetViewRotation(float out[3][3]);
void PortRenderSetSkinLights(const PortWorldLights *lights);
bool PortRenderDrawSkinMesh(const PortSkinMesh &mesh);
bool PortRenderReleaseDeferred();

// Control stereoscopic rendering and query per-frame right-eye replay telemetry
float PortRenderStereoSlider();
void PortRenderSetStereoOverride(bool active, bool enabled, float slider);
void PortRenderSetStereoContext(bool inInterior, bool closeAim);
void PortRenderSetInfinityDepth(bool enabled);
bool PortRenderInfinityDepth();
bool PortRenderPostBeginEye(int eye);
void PortRenderPostEnd();
unsigned PortRenderStereoReplayUs();
unsigned PortRenderStereoSliceCount();
unsigned PortRenderStereoOverflowCount();

// Control bottom-screen render target ownership and isolated 320x240 drawing pass
void PortRenderSetBottomMode(bool gpuOutput, bool diagConsole);
bool PortRenderBottomActive();
bool PortRenderBottomReady();
bool PortRenderBeginBottom();
void PortRenderEndBottom();

// Immutable mesh slice layout read on Core 2 during far-pass replay.
struct PortFarMeshView {
    RpMaterial *material;
    RwUInt32 firstIndex;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    bool vertexAlpha;
};

// Immutable geometry metadata read on Core 2 during far-pass replay.
struct PortFarInstanceView {
    const void *vertices;
    const RwUInt16 *indices;
    u32 vertexPhysAddr;
    u32 indicesPhysAddr;
    RwUInt32 numVertices;
    const PortFarMeshView *meshes;
    RwUInt16 numMeshes;
    int vertexLayout;
    PortWorldPackTransform pack;
    bool normals;
};

// Geometry and pipeline state bits packed into compact far-LOD atomic records.
enum PortFarAtomicFlags {
    PORT_FAR_ATOMIC_LIT = 1 << 0,
    PORT_FAR_ATOMIC_PRELIT = 1 << 1,
    PORT_FAR_ATOMIC_TEXTURED = 1 << 2,
    PORT_FAR_ATOMIC_MODULATE = 1 << 3,
    PORT_FAR_ATOMIC_UNLIT_BUILDING = 1 << 4,
    PORT_FAR_ATOMIC_UNLIT_NOT_PRELIT = 1 << 5,
};

// Compact far-LOD atomic record emitted on Core 0 and expanded on Core 2.
struct PortFarAtomicRecord {
    const void *instance;
    float model[3][3];
    float position[3];
    float dayNightBalance;
    RwUInt8 cullMode;
    RwUInt8 drawClass;
    RwUInt8 flags;
    RwUInt8 pad;
};

// Outcome of recording one compact far-LOD atomic into the far stream.
enum PortFarAtomicResult {
    PORT_FAR_ATOMIC_REJECTED = 0,
    PORT_FAR_ATOMIC_QUEUED = 1,
    PORT_FAR_ATOMIC_VERIFY = 2,
};

// Far-pass direct atomic submission and cross-core lifetime drain helpers.
PortFarAtomicResult PortRenderSubmitFarAtomic(const PortFarAtomicRecord &record, bool cullBackface, RwUInt16 numMeshes,
                                              RwUInt32 numVertices, RwUInt32 totalIndices);
void PortPipeGetFarInstanceView(const void *opaque, PortFarInstanceView *out);

#endif
