// Host unit tests for grass batching modes and default grouped selection
#include <3ds.h>
#include <citro3d.h>
#ifndef GPU_TRIANGLE_STRIP
typedef int GPU_Primitive_t;
#define GPU_TRIANGLE_STRIP 1
#endif
#ifdef GTASA_3DS_HOST_STUB_CITRO3D_H
typedef struct {
    float c[4];
} C3D_FVec;
#endif

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../source/grass_3ds.cpp"

namespace {

const size_t TEST_RING_BYTES = 1024 * 1024;
const int MAX_RECORDED_DRAWS = 64;

struct RecordedDraw {
    RwTexture *texture;
    RwUInt32 numVertices;
    RwUInt32 numIndices;
    bool vertexAlpha;
    RwUInt16 firstIndex;
    RwUInt16 lastIndex;
};

int failures;
RwUInt8 transientBuffer[TEST_RING_BYTES];
size_t transientUsed;
RwV3d viewOrigin = {0.0f, 0.0f, 0.0f};
RecordedDraw recordedDraws[MAX_RECORDED_DRAWS];
int recordedDrawCount;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                                               \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void ResetFrameState()
{
    transientUsed = 0;
    recordedDrawCount = 0;
    memset(recordedDraws, 0, sizeof(recordedDraws));
}

struct TestMeshStorage {
    RpMeshHeader header;
    RpMesh mesh;
};

struct TestPlant {
    RwFrame frame;
    RpAtomic atomic;
    RpGeometry geometry;
    RpMorphTarget morph;
    RpMaterial material;
    TestMeshStorage meshStorage;
    RwV3d verts[4];
    RwTexCoords uvs[4];
    RwRGBA colors[4];
    RwUInt16 indices[4];
};

void InitTestPlant(TestPlant *plant, RwTexture *texture, RwUInt32 numVertices, RwUInt32 numIndices, RwUInt8 alpha)
{
    memset(plant, 0, sizeof(*plant));
    plant->frame.ltm.right.x = 1.0f;
    plant->frame.ltm.up.y = 1.0f;
    plant->frame.ltm.at.z = 1.0f;

    for (RwUInt32 i = 0; i < numVertices; i++) {
        plant->verts[i].x = (float)i;
        plant->verts[i].z = (float)(i & 1);
        plant->uvs[i].u = 0.0f;
        plant->uvs[i].v = 1.0f;
        plant->colors[i].red = 255;
        plant->colors[i].green = 255;
        plant->colors[i].blue = 255;
        plant->colors[i].alpha = i == 0 ? alpha : 255;
    }
    for (RwUInt32 i = 0; i < numIndices; i++)
        plant->indices[i] = (RwUInt16)(i % numVertices);

    plant->material.texture = texture;
    plant->material.color.red = 255;
    plant->material.color.green = 255;
    plant->material.color.blue = 255;
    plant->material.color.alpha = 255;

    plant->morph.parentGeom = &plant->geometry;
    plant->morph.verts = plant->verts;

    plant->meshStorage.header.flags = rpMESHHEADERTRISTRIP;
    plant->meshStorage.header.numMeshes = 1;
    plant->meshStorage.header.totalIndicesInMesh = numIndices;
    plant->meshStorage.header.firstMeshOffset =
        (RwUInt32)(offsetof(TestMeshStorage, mesh) - sizeof(RpMeshHeader));
    plant->meshStorage.mesh.indices = plant->indices;
    plant->meshStorage.mesh.numIndices = numIndices;
    plant->meshStorage.mesh.material = &plant->material;

    plant->geometry.flags = rpGEOMETRYPRELIT | rpGEOMETRYTEXTURED;
    plant->geometry.numMorphTargets = 1;
    plant->geometry.numTexCoordSets = 1;
    plant->geometry.numVertices = (RwInt32)numVertices;
    plant->geometry.preLitLum = plant->colors;
    plant->geometry.texCoords[0] = plant->uvs;
    plant->geometry.morphTarget = &plant->morph;
    plant->geometry.mesh = &plant->meshStorage.header;

    plant->atomic.object.object.parent = &plant->frame;
    plant->atomic.geometry = &plant->geometry;
}

// Verify default mode groups alternating textures into one draw per texture.
void CheckDefaultModeIsGrouped()
{
    RwTexture texA;
    RwTexture texB;
    memset(&texA, 0, sizeof(texA));
    memset(&texB, 0, sizeof(texB));

    TestPlant plants[4];
    InitTestPlant(&plants[0], &texA, 4, 4, 255);
    InitTestPlant(&plants[1], &texB, 4, 4, 255);
    InitTestPlant(&plants[2], &texA, 4, 4, 255);
    InitTestPlant(&plants[3], &texB, 4, 4, 255);

    ResetFrameState();
    PortGrassBegin();
    for (int i = 0; i < 4; i++)
        CHECK(PortGrassAdd(&plants[i].atomic));
    PortGrassFlush();

    CHECK(recordedDrawCount == 2);
    CHECK(recordedDraws[0].texture == &texA);
    CHECK(recordedDraws[0].numVertices == 16);
    CHECK(recordedDraws[0].numIndices == 10);
    CHECK(recordedDraws[1].texture == &texB);
    CHECK(recordedDraws[1].numVertices == 0);
    CHECK(recordedDraws[1].numIndices == 10);
}

// Verify grouped mode merges multi-texture sequences, alpha flags, and odd strip joins.
void CheckGroupedMode()
{
    RwTexture texA;
    RwTexture texB;
    RwTexture texC;
    memset(&texA, 0, sizeof(texA));
    memset(&texB, 0, sizeof(texB));
    memset(&texC, 0, sizeof(texC));

    TestPlant plants[6];
    InitTestPlant(&plants[0], &texA, 3, 3, 255);
    InitTestPlant(&plants[1], &texB, 4, 4, 128);
    InitTestPlant(&plants[2], &texC, 4, 4, 255);
    InitTestPlant(&plants[3], &texB, 4, 4, 255);
    InitTestPlant(&plants[4], &texA, 3, 3, 255);
    InitTestPlant(&plants[5], &texC, 4, 4, 255);

    PortGrassSetMode(PORT_GRASS_GROUPS);
    ResetFrameState();
    PortGrassBegin();
    for (int i = 0; i < 6; i++)
        CHECK(PortGrassAdd(&plants[i].atomic));
    PortGrassFlush();

    CHECK(recordedDrawCount == 3);
    CHECK(recordedDraws[0].texture == &texA);
    CHECK(recordedDraws[0].numVertices == 22);
    CHECK(recordedDraws[0].numIndices == 9);
    CHECK(!recordedDraws[0].vertexAlpha);

    CHECK(recordedDraws[1].texture == &texB);
    CHECK(recordedDraws[1].numVertices == 0);
    CHECK(recordedDraws[1].numIndices == 10);
    CHECK(recordedDraws[1].vertexAlpha);

    CHECK(recordedDraws[2].texture == &texC);
    CHECK(recordedDraws[2].numVertices == 0);
    CHECK(recordedDraws[2].numIndices == 10);
    CHECK(!recordedDraws[2].vertexAlpha);
}

// Verify explicit runs mode flushes whenever consecutive textures change.
void CheckExplicitRunsMode()
{
    RwTexture texA;
    RwTexture texB;
    memset(&texA, 0, sizeof(texA));
    memset(&texB, 0, sizeof(texB));

    TestPlant alternating[4];
    InitTestPlant(&alternating[0], &texA, 4, 4, 255);
    InitTestPlant(&alternating[1], &texB, 4, 4, 255);
    InitTestPlant(&alternating[2], &texA, 4, 4, 255);
    InitTestPlant(&alternating[3], &texB, 4, 4, 255);

    PortGrassSetMode(PORT_GRASS_RUNS);
    ResetFrameState();
    PortGrassBegin();
    for (int i = 0; i < 4; i++)
        CHECK(PortGrassAdd(&alternating[i].atomic));
    PortGrassFlush();

    CHECK(recordedDrawCount == 4);
    CHECK(recordedDraws[0].texture == &texA && recordedDraws[0].numIndices == 4);
    CHECK(recordedDraws[1].texture == &texB && recordedDraws[1].numIndices == 4);
    CHECK(recordedDraws[2].texture == &texA && recordedDraws[2].numIndices == 4);
    CHECK(recordedDraws[3].texture == &texB && recordedDraws[3].numIndices == 4);

    TestPlant runs[5];
    InitTestPlant(&runs[0], &texA, 4, 4, 255);
    InitTestPlant(&runs[1], &texA, 4, 4, 255);
    InitTestPlant(&runs[2], &texB, 4, 4, 255);
    InitTestPlant(&runs[3], &texB, 4, 4, 255);
    InitTestPlant(&runs[4], &texA, 4, 4, 255);

    ResetFrameState();
    PortGrassBegin();
    for (int i = 0; i < 5; i++)
        CHECK(PortGrassAdd(&runs[i].atomic));
    PortGrassFlush();

    CHECK(recordedDrawCount == 3);
    CHECK(recordedDraws[0].texture == &texA && recordedDraws[0].numIndices == 10);
    CHECK(recordedDraws[1].texture == &texB && recordedDraws[1].numIndices == 10);
    CHECK(recordedDraws[2].texture == &texA && recordedDraws[2].numIndices == 4);
}

// Verify per-plant mode declines batching and emits no batched draws.
void CheckPerPlantMode()
{
    RwTexture texA;
    memset(&texA, 0, sizeof(texA));
    TestPlant plant;
    InitTestPlant(&plant, &texA, 4, 4, 255);

    PortGrassSetMode(PORT_GRASS_PER_PLANT);
    ResetFrameState();
    PortGrassBegin();
    CHECK(!PortGrassAdd(&plant.atomic));
    PortGrassFlush();
    CHECK(recordedDrawCount == 0);
}

// Verify grouped mode flushes cleanly when distinct textures exceed MAX_GROUPS.
void CheckGroupCapacityFlush()
{
    RwTexture textures[MAX_GROUPS + 1];
    TestPlant plants[MAX_GROUPS + 1];
    for (int i = 0; i <= MAX_GROUPS; i++) {
        memset(&textures[i], 0, sizeof(textures[i]));
        InitTestPlant(&plants[i], &textures[i], 4, 4, 255);
    }

    PortGrassSetMode(PORT_GRASS_GROUPS);
    ResetFrameState();
    PortGrassBegin();
    for (int i = 0; i <= MAX_GROUPS; i++)
        CHECK(PortGrassAdd(&plants[i].atomic));
    PortGrassFlush();

    CHECK(recordedDrawCount == MAX_GROUPS + 1);
}

}  // namespace

extern "C" void *linearAlloc(size_t)
{
    return NULL;
}

extern "C" RwMatrix *RwFrameGetLTM(RwFrame *frame)
{
    return &frame->ltm;
}

void PortDiagEvent(const char *, const char *) {}
void PortGpuFlush(const void *, size_t) {}

#ifdef GTASA_3DS_COUNTERS
unsigned long long PortCountersNow() { return 0; }
void PortCountersAdd(PortCost, unsigned long long) {}
void PortCountersGrass(unsigned, unsigned, unsigned, unsigned long long, unsigned, unsigned) {}
void PortCountersGrassKept(unsigned, unsigned, unsigned, unsigned, unsigned long long) {}
#endif

bool PortRenderWorldReady() { return true; }
void PortRenderSetTransientBytes(size_t) {}
bool PortRenderGrassProgramReady() { return false; }
RwUInt32 PortRenderFrameSerial() { return 1; }
const RwV3d *PortRenderViewOrigin() { return &viewOrigin; }
void PortRenderSetObject(const RwMatrix *) {}
void PortRenderSetCameraRelative() {}
void PortRenderSetLights(const PortWorldLights *) {}
void PortRenderSetDayNight(RwReal) {}

bool PortRenderDrawMesh(const PortWorldMesh &mesh)
{
    if (recordedDrawCount < MAX_RECORDED_DRAWS) {
        RecordedDraw &draw = recordedDraws[recordedDrawCount];
        draw.texture = mesh.texture;
        draw.numVertices = mesh.numVertices;
        draw.numIndices = mesh.numIndices;
        draw.vertexAlpha = mesh.vertexAlpha;
        draw.firstIndex = mesh.numIndices ? mesh.indices[0] : 0;
        draw.lastIndex = mesh.numIndices ? mesh.indices[mesh.numIndices - 1] : 0;
    }
    recordedDrawCount++;
    return true;
}

void PortRenderRejectMesh(const char *) {}

void *PortRenderTransientAlloc(size_t bytes, size_t keep)
{
    size_t aligned = (bytes + 15) & ~(size_t)15;
    if (transientUsed + aligned + keep > TEST_RING_BYTES)
        return NULL;
    void *ptr = transientBuffer + transientUsed;
    transientUsed += aligned;
    return ptr;
}

int main()
{
    CheckDefaultModeIsGrouped();
    CheckGroupedMode();
    CheckExplicitRunsMode();
    CheckPerPlantMode();
    CheckGroupCapacityFlush();

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("grass 3ds ok\n");
    return 0;
}
