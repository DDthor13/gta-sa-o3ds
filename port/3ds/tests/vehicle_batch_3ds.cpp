// Host unit tests for intact vehicle panel batching eligibility, material grouping, and transforms.
#include "vehicle_batch_3ds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool Near(float a, float b)
{
    const float d = a - b;
    return d < 1e-4f && d > -1e-4f;
}

static PortVehicleBatchEligibilityInput MakeEligibleCar()
{
    PortVehicleBatchEligibilityInput in;
    memset(&in, 0, sizeof(in));
    in.vehicleType = PORT_VEH_TYPE_CAR;
    in.modelIndex = 400;
    in.clumpAlpha = 255;
    in.distSqFromCamera = 100.0f;
    in.vehicleLod0Dist = 2800.0f;
    in.cullCompsDist = 400.0f;
    in.angleWithHorizontal = 0.05f;
    for (int i = 0; i < PORT_VEH_BATCH_MAX_DOORS; i++) {
        in.doorStatus[i] = PORT_VEH_DT_DOOR_INTACT;
        in.doorClosed[i] = true;
    }
    for (int i = 0; i < PORT_VEH_BATCH_MAX_PANELS; i++)
        in.panelStatus[i] = PORT_VEH_DT_PANEL_INTACT;
    return in;
}

static void TestEligibility()
{
    PortVehicleBatchEligibilityInput car = MakeEligibleCar();
    CHECK(PortVehicleBatchIsEligible(car));

    // Reject non-car vehicle subclasses.
    const int excludedTypes[] = {1, 2, 3, 4, 5, 6, 8, 9, 10, 11};
    for (size_t i = 0; i < sizeof(excludedTypes) / sizeof(excludedTypes[0]); i++) {
        PortVehicleBatchEligibilityInput other = car;
        other.vehicleType = excludedTypes[i];
        CHECK(!PortVehicleBatchIsEligible(other));
    }

    // Reject car models with animated chassis or bonnet turret components.
    PortVehicleBatchEligibilityInput rhino = car;
    rhino.modelIndex = PORT_VEH_MODEL_RHINO;
    CHECK(!PortVehicleBatchIsEligible(rhino));
    PortVehicleBatchEligibilityInput combine = car;
    combine.modelIndex = PORT_VEH_MODEL_COMBINE;
    CHECK(!PortVehicleBatchIsEligible(combine));

    // Reject any door damage or open door angle.
    for (int d = 0; d < PORT_VEH_BATCH_MAX_DOORS; d++) {
        PortVehicleBatchEligibilityInput damagedDoor = car;
        damagedDoor.doorStatus[d] = 2;
        CHECK(!PortVehicleBatchIsEligible(damagedDoor));
        PortVehicleBatchEligibilityInput openDoor = car;
        openDoor.doorClosed[d] = false;
        CHECK(!PortVehicleBatchIsEligible(openDoor));
    }

    // Reject any panel damage.
    for (int p = 0; p < PORT_VEH_BATCH_MAX_PANELS; p++) {
        PortVehicleBatchEligibilityInput damagedPanel = car;
        damagedPanel.panelStatus[p] = 1;
        CHECK(!PortVehicleBatchIsEligible(damagedPanel));
    }

    // Reject bouncing panels, swinging chassis, upgrades, alpha flags, and wheel-only cheat.
    PortVehicleBatchEligibilityInput bouncing = car;
    bouncing.hasBouncingPanel = true;
    CHECK(!PortVehicleBatchIsEligible(bouncing));

    PortVehicleBatchEligibilityInput swinging = car;
    swinging.chassisDoorSwinging = true;
    CHECK(!PortVehicleBatchIsEligible(swinging));

    PortVehicleBatchEligibilityInput wheelsOnly = car;
    wheelsOnly.onlyRenderWheels = true;
    CHECK(!PortVehicleBatchIsEligible(wheelsOnly));

    PortVehicleBatchEligibilityInput faded = car;
    faded.clumpAlpha = 200;
    CHECK(!PortVehicleBatchIsEligible(faded));

    PortVehicleBatchEligibilityInput fading = car;
    fading.fadeOut = true;
    CHECK(!PortVehicleBatchIsEligible(fading));

    PortVehicleBatchEligibilityInput windowOpen = car;
    windowOpen.hasDontRenderAlpha = true;
    CHECK(!PortVehicleBatchIsEligible(windowOpen));

    PortVehicleBatchEligibilityInput upgraded = car;
    upgraded.hasAttachedUpgrade = true;
    CHECK(!PortVehicleBatchIsEligible(upgraded));

    // Reject LOD0 distance and component culling ranges while allowing overhead angles.
    PortVehicleBatchEligibilityInput farLod = car;
    farLod.distSqFromCamera = farLod.vehicleLod0Dist;
    CHECK(!PortVehicleBatchIsEligible(farLod));

    PortVehicleBatchEligibilityInput culled = car;
    culled.distSqFromCamera = 500.0f;
    culled.angleWithHorizontal = 0.1f;
    CHECK(!PortVehicleBatchIsEligible(culled));

    PortVehicleBatchEligibilityInput highAngle = culled;
    highAngle.angleWithHorizontal = 0.25f;
    CHECK(PortVehicleBatchIsEligible(highAngle));

    CHECK(PortVehicleBatchIsDoorClosed(true, 0.5f, 0.0f));
    CHECK(PortVehicleBatchIsDoorClosed(false, 0.0005f, 0.0f));
    CHECK(!PortVehicleBatchIsDoorClosed(false, 0.002f, 0.0f));
}

static void TestHierarchyClassification()
{
    CHECK(!PortVehicleBatchIsStaticPanelNode(PORT_VEH_NODE_CHASSIS));
    CHECK(!PortVehicleBatchIsStaticPanelNode(0));
    for (int id = PORT_VEH_NODE_WHEEL_FIRST; id <= PORT_VEH_NODE_WHEEL_LAST; id++) {
        CHECK(!PortVehicleBatchIsStaticPanelNode(id));
        CHECK(PortVehicleBatchIsMovingNode(id));
    }
    for (int id = PORT_VEH_NODE_PANEL_FIRST; id <= PORT_VEH_NODE_PANEL_LAST; id++) {
        CHECK(PortVehicleBatchIsStaticPanelNode(id));
        CHECK(!PortVehicleBatchIsMovingNode(id));
    }
    for (int id = PORT_VEH_NODE_MISC_FIRST; id <= PORT_VEH_NODE_MISC_LAST; id++) {
        CHECK(!PortVehicleBatchIsStaticPanelNode(id));
        CHECK(PortVehicleBatchIsMovingNode(id));
    }
}

static void TestMaterialKeySplittingAndMerging()
{
    const uint32_t baseFlags = 0xFCu;
    const uintptr_t bodyTex = 0x1000u;
    const uintptr_t lightTexA = 0x2000u;
    const uintptr_t lightTexB = 0x2010u;
    const uintptr_t envTexA = 0x3000u;
    const uintptr_t envTexB = 0x3010u;
    const uintptr_t specTex = 0x4000u;

    // Primary and secondary paint never merge even if raw color matches during setup.
    const PortVehicleBatchMaterialKey p1 = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFF3CFF00u, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_PRIMARY,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP1, 16, 16, 8, 8, 128);
    const PortVehicleBatchMaterialKey p1OtherPanel = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFF000000u, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_PRIMARY,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP1, 16, 16, 8, 8, 128);
    const PortVehicleBatchMaterialKey p2 = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFF000000u, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_SECONDARY,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP1, 16, 16, 8, 8, 128);
    CHECK(PortVehicleBatchMaterialKeyEqual(p1, p1OtherPanel));
    CHECK(!PortVehicleBatchMaterialKeyEqual(p1, p2));

    // Light materials with matching side role merge across on/off texture swaps, but split by side.
    const PortVehicleBatchMaterialKey lightFLOff = PortVehicleBatchMakeMaterialKey(
        lightTexA, lightTexA, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_LIGHT_FRONT_LEFT,
        PORT_VEH_TEX_REGULAR, 0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey lightFLOn = PortVehicleBatchMakeMaterialKey(
        lightTexB, lightTexA, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_LIGHT_FRONT_LEFT,
        PORT_VEH_TEX_REGULAR, 0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey lightFR = PortVehicleBatchMakeMaterialKey(
        lightTexA, lightTexA, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_LIGHT_FRONT_RIGHT,
        PORT_VEH_TEX_REGULAR, 0u, 0, 0, 0, 0, 0);
    CHECK(PortVehicleBatchMaterialKeyEqual(lightFLOff, lightFLOn));
    CHECK(!PortVehicleBatchMaterialKeyEqual(lightFLOff, lightFR));

    // Second environment map splits by texture and scroll scale, while ignoring unused envMap1 scale.
    const PortVehicleBatchMaterialKey env2A = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP2, 8, 8, 12, 12, 64);
    const PortVehicleBatchMaterialKey env2B = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP2, 32, 32, 12, 12, 200);
    const PortVehicleBatchMaterialKey env2OtherTex = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexB, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP2, 8, 8, 12, 12, 64);
    CHECK(PortVehicleBatchMaterialKeyEqual(env2A, env2B));
    CHECK(!PortVehicleBatchMaterialKeyEqual(env2A, env2OtherTex));

    // Dynamic plate, plateback, dirt, and distinct remap textures stay separated.
    const PortVehicleBatchMaterialKey dirtA = PortVehicleBatchMakeMaterialKey(
        0x5000u, 0x5000u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE, PORT_VEH_TEX_DIRT,
        0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey dirtB = PortVehicleBatchMakeMaterialKey(
        0x5010u, 0x5000u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE, PORT_VEH_TEX_DIRT,
        0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey plate = PortVehicleBatchMakeMaterialKey(
        0x6000u, 0x6000u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE, PORT_VEH_TEX_PLATE,
        0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey plateBack = PortVehicleBatchMakeMaterialKey(
        0x6000u, 0x6000u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_PLATEBACK, 0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey remapA = PortVehicleBatchMakeMaterialKey(
        0x7000u, 0x7100u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE, PORT_VEH_TEX_REMAP,
        0u, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey remapB = PortVehicleBatchMakeMaterialKey(
        0x7000u, 0x7200u, 0u, 0u, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_NONE, PORT_VEH_TEX_REMAP,
        0u, 0, 0, 0, 0, 0);
    CHECK(PortVehicleBatchMaterialKeyEqual(dirtA, dirtB));
    CHECK(!PortVehicleBatchMaterialKeyEqual(plate, plateBack));
    CHECK(!PortVehicleBatchMaterialKeyEqual(plate, dirtA));
    CHECK(!PortVehicleBatchMaterialKeyEqual(remapA, remapB));

    // Specular map splits by specularity.
    const PortVehicleBatchMaterialKey specA = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, 0u, specTex, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.4f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_SPECMAP, 0, 0, 0, 0, 0);
    const PortVehicleBatchMaterialKey specB = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, 0u, specTex, 0xFFFFFFFFu, baseFlags, 0.5f, 1.0f, 0.8f, PORT_VEH_PAINT_NONE,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_SPECMAP, 0, 0, 0, 0, 0);
    CHECK(!PortVehicleBatchMaterialKeyEqual(specA, specB));
}

static void TestDrawReductionPlan()
{
    const uint32_t chassisFlags = 0xFCu;
    const uint32_t stripFlags = chassisFlags | 0x01u;
    const uint32_t mismatchFlags = 0xBCu;

    PortVehicleBatchMaterialKey keys[8];
    for (int i = 0; i < 8; i++) {
        keys[i] = PortVehicleBatchMakeMaterialKey(
            (uintptr_t)(0x8000u + i * 0x100u), (uintptr_t)(0x8000u + i * 0x100u), 0x9000u, 0u, 0xFFFFFFFFu,
            chassisFlags, 0.5f, 1.0f, 0.0f, (uint8_t)(i < 4 ? PORT_VEH_PAINT_PRIMARY : PORT_VEH_PAINT_NONE),
            PORT_VEH_TEX_REGULAR, (uint8_t)(i < 4 ? PORT_VEH_PASS_ENVMAP2 : PORT_VEH_PASS_ENVMAP1), 8, 8, 8, 8, 64);
    }

    // Build a realistic 42-mesh intact vehicle across chassis and 9 panels.
    PortVehicleBatchMeshInput meshes[42];
    int n = 0;
    // Chassis: 8 opaque + 2 translucent
    for (int i = 0; i < 8; i++) {
        meshes[n].opaque = true;
        meshes[n].geomFlags = stripFlags;
        meshes[n].numTriangles = 50;
        meshes[n].key = keys[i];
        n++;
    }
    for (int i = 0; i < 2; i++) {
        meshes[n].opaque = false;
        meshes[n].geomFlags = chassisFlags;
        meshes[n].numTriangles = 10;
        meshes[n].key = keys[0];
        n++;
    }
    // Four doors: 4 opaque + 1 glass each (20 meshes), repeating chassis materials.
    for (int door = 0; door < 4; door++) {
        for (int i = 0; i < 4; i++) {
            meshes[n].opaque = true;
            meshes[n].geomFlags = chassisFlags;
            meshes[n].numTriangles = 25;
            meshes[n].key = keys[i];
            n++;
        }
        meshes[n].opaque = false;
        meshes[n].geomFlags = chassisFlags;
        meshes[n].numTriangles = 8;
        meshes[n].key = keys[0];
        n++;
    }
    // Bonnet + boot + wings: 8 opaque meshes repeating chassis materials.
    for (int i = 0; i < 8; i++) {
        meshes[n].opaque = true;
        meshes[n].geomFlags = chassisFlags;
        meshes[n].numTriangles = 20;
        meshes[n].key = keys[i % 6];
        n++;
    }
    // Windscreen: 1 translucent mesh.
    meshes[n].opaque = false;
    meshes[n].geomFlags = chassisFlags;
    meshes[n].numTriangles = 12;
    meshes[n].key = keys[0];
    n++;
    // Front/rear bumpers: 3 meshes with mismatched geomFlags (kept unmerged).
    for (int i = 0; i < 3; i++) {
        meshes[n].opaque = true;
        meshes[n].geomFlags = mismatchFlags;
        meshes[n].numTriangles = 15;
        meshes[n].key = keys[i];
        n++;
    }
    CHECK(n == 42);

    int groupForMesh[42];
    PortVehicleBatchGroupPlan groups[42];
    const int numGroups = PortVehicleBatchPlanGroups(meshes, n, chassisFlags, groupForMesh, groups, 42);
    CHECK(numGroups == 8);

    int unmergedCount = 0;
    for (int i = 0; i < n; i++) {
        if (groupForMesh[i] < 0)
            unmergedCount++;
    }
    // 2 chassis alpha + 4 door glass + 1 windscreen + 3 flag-mismatched bumpers = 10 unmerged.
    CHECK(unmergedCount == 10);
    // Representative meshes point to chassis indices 0..7.
    for (int g = 0; g < numGroups; g++)
        CHECK(groups[g].repMeshIndex >= 0 && groups[g].repMeshIndex < 8);
    // Total draws drop from 42 to 8 merged + 10 unmerged = 18 (over 50% reduction).
    CHECK(numGroups + unmergedCount == 18);
}

static void TestTransforms()
{
    // 90 degree Z rotation plus translation.
    const float relMat[4][3] = {
        {0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {1.2f, -0.5f, 0.8f},
    };
    CHECK(Near(PortVehicleBatchMatrixDeterminant3x3(relMat), 1.0f));

    const float inPt[3] = {1.0f, 2.0f, 3.0f};
    float outPt[3];
    PortVehicleBatchTransformPoint(relMat, inPt, outPt);
    CHECK(Near(outPt[0], -2.0f + 1.2f));
    CHECK(Near(outPt[1], 1.0f - 0.5f));
    CHECK(Near(outPt[2], 3.8f));

    const float inN[3] = {1.0f, 0.0f, 0.0f};
    float outN[3];
    PortVehicleBatchTransformNormal(relMat, inN, outN);
    CHECK(Near(outN[0], 0.0f) && Near(outN[1], 1.0f) && Near(outN[2], 0.0f));

    // Non-uniform scaling uses inverse-transpose cofactor normals.
    const float scaleMat[4][3] = {
        {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f},
    };
    const float diagN[3] = {0.70710678f, 0.70710678f, 0.0f};
    PortVehicleBatchTransformNormal(scaleMat, diagN, outN);
    const float invNorm = 1.0f / sqrtf(0.25f + 1.0f);
    CHECK(Near(outN[0], 0.5f * invNorm) && Near(outN[1], 1.0f * invNorm) && Near(outN[2], 0.0f));

    // Mirrored matrix has negative determinant.
    const float mirrorMat[4][3] = {
        {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f},
    };
    CHECK(PortVehicleBatchMatrixDeterminant3x3(mirrorMat) < 0.0f);
}

int main()
{
    TestEligibility();
    TestHierarchyClassification();
    TestMaterialKeySplittingAndMerging();
    TestDrawReductionPlan();
    TestTransforms();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
