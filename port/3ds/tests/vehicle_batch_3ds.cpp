// Host unit tests for vehicle panel batching eligibility, bitmasks, grouping, and transforms.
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

static PortVehicleBatchEligibilityInput MakeEligibleHeli()
{
    PortVehicleBatchEligibilityInput in = MakeEligibleCar();
    in.vehicleType = PORT_VEH_TYPE_HELI;
    in.modelIndex = 487;
    return in;
}

static void TestEligibility()
{
    PortVehicleBatchEligibilityInput car = MakeEligibleCar();
    const uint32_t fullCarMask = PortVehicleBatchComputeIntactMask(car);
    CHECK(PortVehicleBatchIsEligible(car));
    CHECK((fullCarMask & PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS)) != 0u);
    CHECK(PortVehicleBatchPopcount32(fullCarMask) == 13u);

    // Helicopters batch only chassis and cabin doors (8..11), never rotors or IDs >= 12.
    PortVehicleBatchEligibilityInput heli = MakeEligibleHeli();
    const uint32_t fullHeliMask = PortVehicleBatchComputeIntactMask(heli);
    CHECK(PortVehicleBatchIsEligible(heli));
    CHECK(fullHeliMask == (PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS) |
                           PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_RF) |
                           PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_RR) |
                           PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_LF) |
                           PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_LR)));
    CHECK((fullHeliMask & ~0x0FFFu) == 0u);

    // Reject non-car, non-heli vehicle subclasses.
    const int excludedTypes[] = {1, 2, 4, 5, 6, 8, 9, 10, 11};
    for (size_t i = 0; i < sizeof(excludedTypes) / sizeof(excludedTypes[0]); i++) {
        PortVehicleBatchEligibilityInput other = car;
        other.vehicleType = excludedTypes[i];
        CHECK(!PortVehicleBatchIsEligible(other));
        CHECK(PortVehicleBatchComputeIntactMask(other) == 0u);
    }

    // Reject car models with animated chassis or bonnet turret components.
    PortVehicleBatchEligibilityInput rhino = car;
    rhino.modelIndex = PORT_VEH_MODEL_RHINO;
    CHECK(!PortVehicleBatchIsEligible(rhino));
    PortVehicleBatchEligibilityInput combine = car;
    combine.modelIndex = PORT_VEH_MODEL_COMBINE;
    CHECK(!PortVehicleBatchIsEligible(combine));

    // Damaged or open doors clear only their own bit so remaining panels still batch.
    const int doorNodeMap[PORT_VEH_BATCH_MAX_DOORS] = {
        PORT_VEH_NODE_BONNET, PORT_VEH_NODE_BOOT, PORT_VEH_NODE_DOOR_LF,
        PORT_VEH_NODE_DOOR_RF, PORT_VEH_NODE_DOOR_LR, PORT_VEH_NODE_DOOR_RR,
    };
    for (int d = 0; d < PORT_VEH_BATCH_MAX_DOORS; d++) {
        PortVehicleBatchEligibilityInput damagedDoor = car;
        damagedDoor.doorStatus[d] = 2;
        const uint32_t dm = PortVehicleBatchComputeIntactMask(damagedDoor);
        CHECK(dm == (fullCarMask & ~PortVehicleBatchNodeBit(doorNodeMap[d])));

        PortVehicleBatchEligibilityInput openDoor = car;
        openDoor.doorClosed[d] = false;
        const uint32_t om = PortVehicleBatchComputeIntactMask(openDoor);
        CHECK(om == (fullCarMask & ~PortVehicleBatchNodeBit(doorNodeMap[d])));
    }

    // Damaged windscreen clears only windscreen bit while keeping all opaque panels eligible.
    PortVehicleBatchEligibilityInput brokenWindscreen = car;
    brokenWindscreen.panelStatus[PORT_VEH_PANEL_WINDSCREEN] = 1;
    CHECK(PortVehicleBatchIsEligible(brokenWindscreen));
    CHECK(PortVehicleBatchComputeIntactMask(brokenWindscreen) ==
          (fullCarMask & ~PortVehicleBatchNodeBit(PORT_VEH_NODE_WINDSCREEN)));

    // Damaged bumpers and wings clear only their respective node bits.
    PortVehicleBatchEligibilityInput damagedBumpers = car;
    damagedBumpers.panelStatus[PORT_VEH_PANEL_FRONT_BUMPER] = 1;
    damagedBumpers.panelStatus[PORT_VEH_PANEL_REAR_BUMPER] = 3;
    CHECK(PortVehicleBatchComputeIntactMask(damagedBumpers) ==
          (fullCarMask & ~PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPFRONT) &
           ~PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPREAR)));

    PortVehicleBatchEligibilityInput damagedWings = car;
    damagedWings.panelStatus[PORT_VEH_PANEL_FRONT_LEFT] = 1;
    damagedWings.panelStatus[PORT_VEH_PANEL_FRONT_RIGHT] = 2;
    CHECK(PortVehicleBatchComputeIntactMask(damagedWings) ==
          (fullCarMask & ~PortVehicleBatchNodeBit(PORT_VEH_NODE_WING_LF) &
           ~PortVehicleBatchNodeBit(PORT_VEH_NODE_WING_RF)));

    // Open windows only affect glass meshes and never block opaque panel batching.
    PortVehicleBatchEligibilityInput windowOpen = car;
    windowOpen.hasDontRenderAlpha = true;
    CHECK(PortVehicleBatchIsEligible(windowOpen));
    CHECK(PortVehicleBatchComputeIntactMask(windowOpen) == fullCarMask);

    // Component-cull range beyond 20 m stays eligible for opaque panel batching.
    PortVehicleBatchEligibilityInput beyond20 = car;
    beyond20.distSqFromCamera = 500.0f;
    beyond20.angleWithHorizontal = 0.1f;
    CHECK(PortVehicleBatchIsEligible(beyond20));
    CHECK(PortVehicleBatchComputeIntactMask(beyond20) == fullCarMask);

    // Bouncing a specific panel clears only that panel; bouncing chassis or legacy flag rejects.
    PortVehicleBatchEligibilityInput bouncingBumper = car;
    bouncingBumper.bouncingNodeMask = PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPFRONT);
    CHECK(PortVehicleBatchComputeIntactMask(bouncingBumper) ==
          (fullCarMask & ~PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPFRONT)));

    PortVehicleBatchEligibilityInput bouncingChassis = car;
    bouncingChassis.bouncingNodeMask = PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS);
    CHECK(PortVehicleBatchComputeIntactMask(bouncingChassis) == 0u);

    PortVehicleBatchEligibilityInput legacyBouncing = car;
    legacyBouncing.hasBouncingPanel = true;
    CHECK(!PortVehicleBatchIsEligible(legacyBouncing));

    // Enforce minimum two active nodes (chassis plus at least one intact panel).
    PortVehicleBatchEligibilityInput heliOneDoor = heli;
    heliOneDoor.doorStatus[PORT_VEH_DOOR_FRONT_RIGHT] = 2;
    heliOneDoor.doorStatus[PORT_VEH_DOOR_REAR_RIGHT] = 2;
    heliOneDoor.doorClosed[PORT_VEH_DOOR_REAR_LEFT] = false;
    const uint32_t oneDoorMask = PortVehicleBatchComputeIntactMask(heliOneDoor);
    CHECK(PortVehicleBatchPopcount32(oneDoorMask) == 2u);
    CHECK(oneDoorMask ==
          (PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS) | PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_LF)));

    PortVehicleBatchEligibilityInput heliNoDoors = heliOneDoor;
    heliNoDoors.doorClosed[PORT_VEH_DOOR_FRONT_LEFT] = false;
    CHECK(PortVehicleBatchComputeIntactMask(heliNoDoors) == 0u);
    CHECK(!PortVehicleBatchIsEligible(heliNoDoors));

    // Reject wrecked, swinging chassis, upgrades, faded clumps, wheel-only cheat, and LOD0 cutoff.
    PortVehicleBatchEligibilityInput wrecked = car;
    wrecked.wrecked = true;
    CHECK(!PortVehicleBatchIsEligible(wrecked));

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

    PortVehicleBatchEligibilityInput upgraded = car;
    upgraded.hasAttachedUpgrade = true;
    CHECK(!PortVehicleBatchIsEligible(upgraded));

    PortVehicleBatchEligibilityInput farLod = car;
    farLod.distSqFromCamera = farLod.vehicleLod0Dist;
    CHECK(!PortVehicleBatchIsEligible(farLod));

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
        CHECK(PortVehicleBatchIsStaticPanelNodeForType(id, PORT_VEH_TYPE_CAR));
        CHECK(!PortVehicleBatchIsMovingNode(id));
    }
    for (int id = PORT_VEH_NODE_HELI_PANEL_FIRST; id <= PORT_VEH_NODE_HELI_PANEL_LAST; id++)
        CHECK(PortVehicleBatchIsStaticPanelNodeForType(id, PORT_VEH_TYPE_HELI));
    for (int id = 12; id <= PORT_VEH_NODE_MISC_LAST; id++)
        CHECK(!PortVehicleBatchIsStaticPanelNodeForType(id, PORT_VEH_TYPE_HELI));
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

    // Panels omitting prelit or second UVs match chassis keys when not using envMap2.
    const uint32_t relaxedFlags =
        PORT_VEH_BATCH_GEOM_FLAG_TEXTURED | PORT_VEH_BATCH_GEOM_FLAG_NORMALS | PORT_VEH_BATCH_GEOM_FLAG_LIGHT |
        PORT_VEH_BATCH_GEOM_FLAG_MODULATE;
    CHECK(PortVehicleBatchGeomFlagsCompatible(relaxedFlags, baseFlags));
    CHECK(!PortVehicleBatchGeomFlagsCompatible(baseFlags, relaxedFlags));
    CHECK(!PortVehicleBatchGeomFlagsCompatible(0xBCu, baseFlags));
    const PortVehicleBatchMaterialKey p1Relaxed = PortVehicleBatchMakeMaterialKey(
        bodyTex, bodyTex, envTexA, 0u, 0xFF000000u, relaxedFlags, 0.5f, 1.0f, 0.0f, PORT_VEH_PAINT_PRIMARY,
        PORT_VEH_TEX_REGULAR, PORT_VEH_PASS_ENVMAP1, 16, 16, 8, 8, 128);
    CHECK(PortVehicleBatchMaterialKeyEqual(p1, p1Relaxed));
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
    // Front/rear bumpers: 2 meshes omitting prelit/UV2 merge; 1 missing modulate stays unmerged.
    const uint32_t relaxedFlags =
        PORT_VEH_BATCH_GEOM_FLAG_TEXTURED | PORT_VEH_BATCH_GEOM_FLAG_NORMALS | PORT_VEH_BATCH_GEOM_FLAG_LIGHT |
        PORT_VEH_BATCH_GEOM_FLAG_MODULATE;
    for (int i = 0; i < 2; i++) {
        meshes[n].opaque = true;
        meshes[n].geomFlags = relaxedFlags;
        meshes[n].numTriangles = 15;
        meshes[n].key = keys[4 + i];
        n++;
    }
    meshes[n].opaque = true;
    meshes[n].geomFlags = mismatchFlags;
    meshes[n].numTriangles = 15;
    meshes[n].key = keys[0];
    n++;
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
    // 2 chassis alpha + 4 door glass + 1 windscreen + 1 modulate-mismatched bumper = 8 unmerged.
    CHECK(unmergedCount == 8);
    // Representative meshes point to chassis indices 0..7.
    for (int g = 0; g < numGroups; g++)
        CHECK(groups[g].repMeshIndex >= 0 && groups[g].repMeshIndex < 8);
    // Total draws drop from 42 to 8 merged + 8 unmerged = 16 (over 60% reduction).
    CHECK(numGroups + unmergedCount == 16);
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

struct TestSortableGroup {
    PortVehicleBatchGroupPlan plan;
    int originalIndex;
};

static bool TestPanelGroupLess(const TestSortableGroup &a, const TestSortableGroup &b)
{
    if (a.plan.key.passMask != b.plan.key.passMask)
        return a.plan.key.passMask < b.plan.key.passMask;
    if (a.plan.key.envTexturePtr != b.plan.key.envTexturePtr)
        return a.plan.key.envTexturePtr < b.plan.key.envTexturePtr;
    if (a.plan.key.texturePtr != b.plan.key.texturePtr)
        return a.plan.key.texturePtr < b.plan.key.texturePtr;
    return a.originalIndex < b.originalIndex;
}

static void TestGroupSortOrder()
{
    const uint32_t chassisFlags = 0xFCu;
    const uintptr_t texA = 0x1100u;
    const uintptr_t texB = 0x1200u;
    const uintptr_t texC = 0x1300u;
    const uintptr_t envA = 0x2100u;
    const uintptr_t envB = 0x2200u;
    const uintptr_t specTex = 0x3100u;

    // Interleaved discovery order across passes, env textures, diffuse textures, and tie-broken paints.
    PortVehicleBatchMeshInput meshes[10];
    memset(meshes, 0, sizeof(meshes));
    const uint8_t passes[10] = {
        PORT_VEH_PASS_ENVMAP1,
        0u,
        PORT_VEH_PASS_ENVMAP2,
        PORT_VEH_PASS_ENVMAP1,
        PORT_VEH_PASS_ENVMAP1 | PORT_VEH_PASS_SPECMAP,
        0u,
        PORT_VEH_PASS_ENVMAP1,
        PORT_VEH_PASS_ENVMAP2,
        PORT_VEH_PASS_ENVMAP1,
        0u,
    };
    const uintptr_t envTex[10] = {envB, 0u, envA, envA, envA, 0u, envB, envA, envA, 0u};
    const uintptr_t diffTex[10] = {texB, texC, texB, texA, texB, texA, texB, texA, texA, texC};
    const uint8_t paintRole[10] = {
        PORT_VEH_PAINT_PRIMARY,   PORT_VEH_PAINT_NONE,      PORT_VEH_PAINT_NONE, PORT_VEH_PAINT_PRIMARY,
        PORT_VEH_PAINT_SECONDARY, PORT_VEH_PAINT_NONE,      PORT_VEH_PAINT_SECONDARY, PORT_VEH_PAINT_NONE,
        PORT_VEH_PAINT_SECONDARY, PORT_VEH_PAINT_TERTIARY,
    };
    for (int i = 0; i < 10; i++) {
        meshes[i].opaque = true;
        meshes[i].geomFlags = chassisFlags;
        meshes[i].numTriangles = (uint32_t)(10 + i);
        meshes[i].key = PortVehicleBatchMakeMaterialKey(
            diffTex[i], diffTex[i], envTex[i], (passes[i] & PORT_VEH_PASS_SPECMAP) ? specTex : 0u,
            0xFF000000u | (uint32_t)(i + 1), chassisFlags, 0.5f, 1.0f,
            (passes[i] & PORT_VEH_PASS_SPECMAP) ? 0.6f : 0.0f, paintRole[i], PORT_VEH_TEX_REGULAR, passes[i], 16, 16,
            8, 8, 128);
    }

    int groupForMesh[10];
    PortVehicleBatchGroupPlan groups[10];
    const int numGroups = PortVehicleBatchPlanGroups(meshes, 10, chassisFlags, groupForMesh, groups, 10);
    CHECK(numGroups == 10);

    int unsortedPassSwitches = 0;
    int unsortedTexSwitches = 0;
    for (int i = 1; i < numGroups; i++) {
        if (groups[i].key.passMask != groups[i - 1].key.passMask)
            unsortedPassSwitches++;
        if (groups[i].key.texturePtr != groups[i - 1].key.texturePtr)
            unsortedTexSwitches++;
    }

    TestSortableGroup sorted[10];
    for (int i = 0; i < numGroups; i++) {
        sorted[i].plan = groups[i];
        sorted[i].originalIndex = i;
    }
    for (int i = 1; i < numGroups; i++) {
        TestSortableGroup key = sorted[i];
        int j = i;
        while (j > 0 && TestPanelGroupLess(key, sorted[j - 1])) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = key;
    }

    int oldToNew[10];
    for (int i = 0; i < numGroups; i++)
        oldToNew[sorted[i].originalIndex] = i;

    int sortedPassSwitches = 0;
    int sortedTexSwitches = 0;
    uint32_t totalTriangles = 0;
    for (int i = 0; i < numGroups; i++) {
        totalTriangles += sorted[i].plan.totalTriangles;
        if (i > 0) {
            const PortVehicleBatchMaterialKey &prev = sorted[i - 1].plan.key;
            const PortVehicleBatchMaterialKey &cur = sorted[i].plan.key;
            CHECK(prev.passMask <= cur.passMask);
            if (prev.passMask == cur.passMask) {
                CHECK(prev.envTexturePtr <= cur.envTexturePtr);
                if (prev.envTexturePtr == cur.envTexturePtr) {
                    CHECK(prev.texturePtr <= cur.texturePtr);
                    if (prev.texturePtr == cur.texturePtr)
                        CHECK(sorted[i - 1].originalIndex < sorted[i].originalIndex);
                }
            }
            if (cur.passMask != prev.passMask)
                sortedPassSwitches++;
            if (cur.texturePtr != prev.texturePtr)
                sortedTexSwitches++;
        }
    }

    // Verify lossless remapping and strict reduction in pass and texture switches.
    CHECK(totalTriangles == 145u);
    CHECK(sortedPassSwitches == 3);
    CHECK(sortedPassSwitches < unsortedPassSwitches);
    CHECK(sortedTexSwitches < unsortedTexSwitches);
    for (int m = 0; m < 10; m++) {
        const int newGroup = oldToNew[groupForMesh[m]];
        CHECK(PortVehicleBatchMaterialKeyEqual(sorted[newGroup].plan.key, meshes[m].key));
    }

    // Equal (passMask, envTexturePtr, texturePtr) groups preserve original discovery order.
    CHECK(oldToNew[0] < oldToNew[6]);
    CHECK(oldToNew[1] < oldToNew[9]);
    CHECK(oldToNew[3] < oldToNew[8]);
}

int main()
{
    TestEligibility();
    TestHierarchyClassification();
    TestMaterialKeySplittingAndMerging();
    TestDrawReductionPlan();
    TestTransforms();
    TestGroupSortOrder();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
