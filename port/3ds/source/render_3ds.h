#ifndef GTASA_3DS_RENDER_H
#define GTASA_3DS_RENDER_H

#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>
#include "im3d_lines_3ds.h"
#include "local_lights_3ds.h"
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
    // - car pipeline: packed second UV (task-6.24)
    RwRGBA night;
};

// task-6.60: packed map vertex without normals, 20 bytes
struct PortWorldPackedVertex {
    RwInt16 position[4];
    RwInt16 texCoord[2];
    RwRGBA color;
    RwRGBA night;
};

// task-6.60: packed map vertex with normals, 24 bytes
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
    // task-6.19: resolved camera-space local lights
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
    // task-6.60: superseded
    // const PortWorldVertex *vertices;
    const void *vertices;
    const RwUInt16 *indices;
    // Statistics only; 0 for a shared buffer
    RwUInt32 numVertices;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    // task-6.60: PortWorldVertexLayout (0 = 32-byte float)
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
    // task-6.126: nonzero normal w selects matrix rows
    bool rows;
    bool vertexAlpha;
    // task-6.78: grass program, normal w as bend weight
    // - bend: world x and y offset per weight unit
    bool grassBend;
    RwReal bend;
    // task-6.112: kept until PortRenderGeometryGone
    // - vpath steps copy only such data
    bool lastingIndices;
    bool lastingVertices;
    // task-61: skinned ped mesh eligible for fragment lighting
    bool skinned;
};

// A frame is open on a screen camera
bool PortRenderWorldReady();
// task-6.78: kept grass support
// - ring size, before the renderer opens
// - grass program loaded
// - frames begun; a frame's buffers free at the next
void PortRenderSetTransientBytes(size_t bytes);
bool PortRenderGrassProgramReady();
RwUInt32 PortRenderFrameSerial();
// task-6.83: a vehicle's wheels in one draw
// - at most this many wheels, 7 rows each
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
// task-6.60: model matrix with packed vertex offset and scale
void PortRenderSetObjectPacked(const RwMatrix *ltm, const float posOffset[3], const float posScale[3]);
// Vertices already relative to the view origin
void PortRenderSetCameraRelative();
void PortRenderSetLights(const PortWorldLights *lights);
// Day/night balance: 0 day, 1 night, negative off
void PortRenderSetDayNight(RwReal balance);

// task-6.24: car pipeline terms of the next draws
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
    // task-61: scale added env map by vertex diffuse color
    bool diffuseEnv;
    bool specular;
    // World direction toward the light
    RwV3d specularToLight;
    // Light times material specular
    float specularColor[3];
    float specularPower;
};
// NULL ends the terms
// task-6.96: read at each draw, not copied
// - the caller keeps it until the terms end
void PortRenderSetPass(const PortRenderPass *pass);
// task-6.96: superseded, unit 2 no longer reset
// // After an atomic: unit 2 white, chain rebuilt
// After an atomic: the terms end
// - unit 2 keeps its map until it is destroyed
void PortRenderEndPasses();

// The shared eye-aware draw helper
bool PortRenderDrawMesh(const PortWorldMesh &mesh);
// Counts a mesh the pipelines could not draw
void PortRenderRejectMesh(const char *reason);

// Per-frame linear memory, reset each frame
// task-6.53: keep: bytes left free after it
void *PortRenderTransientAlloc(size_t bytes, size_t keep = 0);
// task-6.69: Im3D primitive types, for the renderer report
void PortRenderCountIm3DType(RwPrimitiveType type);
// task-6.130: false when the class switch drops it
bool PortRenderIm3DMeter(RwPrimitiveType type, const void *vertices, RwInt32 stride, const RwImVertexIndex *indices,
                         RwUInt32 count, const RwMatrix *ltm, bool vertexAlpha);

// Geometry storage accounting, in bytes
void PortRenderGeometryAlloc(size_t bytes);
void PortRenderGeometryFree(size_t bytes);
// task-6.112: storage freed; vpath copies of it dropped
void PortRenderGeometryGone(const void *storage, size_t bytes);

// task-6.62: linear memory figures tagged for a snap
void PortRenderLinearSnap(const char *label);
// task-6.22: camera-raster GPU copy switch
void PortRenderSetCameraCopy(bool enabled);
// task-60: color channel write mask, Im3D view basis, screen grab
void PortRenderSetColorWriteMask(RwUInt32 mask);
void PortRenderGetViewBasis(PortIm3DViewBasis *out);
bool PortRenderGrabTopScreen(RwUInt8 *rgbxOut, int width, int height);
// task-62: hardware bloom pass and lazy offscreen shadow RTs
bool PortRenderBloomPass(RwRaster *frontBuffer, int intensityLimit, int intensity);
void PortRenderMarkOffscreenTarget(RwRaster *raster, bool withDepth);
void PortRenderReleaseOffscreenTarget(RwRaster *raster);

// task-64: 4-weight GPU vertex-shader skinning draw interface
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
};
bool PortRenderSkinReady();
void PortRenderGetViewRotation(float out[3][3]);
void PortRenderSetSkinLights(const PortWorldLights *lights);
bool PortRenderDrawSkinMesh(const PortSkinMesh &mesh);

#endif
