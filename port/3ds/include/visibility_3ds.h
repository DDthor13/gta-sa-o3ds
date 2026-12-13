#ifndef GTASA_3DS_VISIBILITY_H
#define GTASA_3DS_VISIBILITY_H

// Entity visibility tracking and per-class draw counters:
// - game renderer hooks call these
// - counted only in counters builds, per frame
// - world draws and triangles split by class
enum PortEntityClass {
    // Outside any entity: sky, water, effects
    PORT_ENTITY_REST,
    // Map models drawn up to 300 m
    PORT_ENTITY_DETAIL,
    // Map models drawn beyond 300 m
    PORT_ENTITY_FAR,
    PORT_ENTITY_VEHICLE,
    PORT_ENTITY_CHARACTER,
    PORT_ENTITY_CLASSES
};

// Entity being drawn; Leave restores the outer one
struct PortEntityScope {
    const void *entity;
    int entityClass;
    int record;
    // Vehicle distance band index, or 0 outside vehicles.
    int band;
    // One-based vehicle table entry index, or 0 outside vehicles.
    int vehicle;
};

// Source component category for vehicle draw call attribution:
// - set by the vehicle render callbacks
enum PortVehiclePart {
    // Drawn without a part set
    PORT_VEHICLE_OTHER,
    PORT_VEHICLE_BODY,
    // Alpha and windscreen atomics
    PORT_VEHICLE_ALPHA,
    // The low-detail model (_vlo)
    PORT_VEHICLE_LOW,
    PORT_VEHICLE_WHEEL,
    // Driver and passengers
    PORT_VEHICLE_CREW,
    PORT_VEHICLE_PARTS
};

// Vehicle distance band count in metres for visibility accounting:
// - 20 component culling, 99 the low-detail switch
// - 53 that switch at 240 of 448 rows
// - 212 vehicles not drawn beyond, big ones excepted
#define GTASA_3DS_VEHICLE_BANDS 5

// Projected diameter counted as small, pixels
#define GTASA_3DS_SMALL_PIXELS 4.0f

class CEntity;
// Game renderer: class and projected size, then Enter
PortEntityScope PortEnterEntity(CEntity *entity);

// Timed visibility and rendering spans for entity profiling builds.
enum PortVisibilitySpan {
    // PortEnterEntity, one call in 8
    PORT_SPAN_ENTER,
    // Atomic or clump render of a timed entity
    PORT_SPAN_RENDER,
    // Far models' camera end and begin, each
    PORT_SPAN_CAMERA,
    PORT_SPANS
};

#ifdef GTASA_3DS_COUNTERS
bool PortVisibilityCounting();
// Brackets one entity's visibility decision
void PortVisibilityTest(bool begin);
void PortVisibilityOnScreen(bool onScreen);
// Counts one occluder rejection; returns true
bool PortVisibilityOccluded();
void PortVisibilityOccluders(int active);
// One map model rejected below the threshold
void PortVisibilitySmallCut();
// lod: the entity's far model, or NULL
PortEntityScope PortVisibilityEnter(const void *entity, const void *lod, PortEntityClass entityClass, float pixels);
void PortVisibilityLeave(PortEntityScope outer);
// One world draw, back faces culled or not
void PortVisibilityCull(bool culled);
// One atomic's model triangles, to the current class
void PortVisibilityModelTriangles(int triangles);
// Record the current vehicle's camera distance, model id, and name.
void PortVisibilityVehicleDistance(float metres, int model, const char *name);
// Set the active vehicle part and return the previous one.
int PortVisibilityVehiclePart(int part);
// Return true if this entity is already on the scope stack.
bool PortVisibilityEntered(const void *entity);
// Record one frame's map and rest render-list checksums.
void PortVisibilityRenderList(unsigned long mapSum, unsigned long restSum);
// Measure vehicle setup duration within its render stage:
// - Begin returns 0 when not a vehicle or not counted
unsigned long long PortVisibilityVehicleSetupBegin(bool vehicle);
void PortVisibilityVehicleSetupEnd(unsigned long long start);
#else
static inline bool PortVisibilityCounting()
{
    return false;
}
static inline void PortVisibilityTest(bool) {}
static inline void PortVisibilityOnScreen(bool) {}
static inline bool PortVisibilityOccluded()
{
    return true;
}
static inline void PortVisibilityOccluders(int) {}
static inline void PortVisibilitySmallCut() {}
static inline PortEntityScope PortVisibilityEnter(const void *, const void *, PortEntityClass, float)
{
    PortEntityScope none = {0, PORT_ENTITY_REST, -1};
    return none;
}
static inline void PortVisibilityLeave(PortEntityScope) {}
static inline void PortVisibilityCull(bool) {}
static inline void PortVisibilityModelTriangles(int) {}
static inline void PortVisibilityVehicleDistance(float, int, const char *) {}
static inline int PortVisibilityVehiclePart(int)
{
    return PORT_VEHICLE_OTHER;
}
static inline bool PortVisibilityEntered(const void *)
{
    return false;
}
static inline void PortVisibilityRenderList(unsigned long, unsigned long) {}
static inline unsigned long long PortVisibilityVehicleSetupBegin(bool)
{
    return 0;
}
static inline void PortVisibilityVehicleSetupEnd(unsigned long long) {}
#endif

#ifdef GTASA_3DS_ENTITY_PARTS
// Start a timed visibility span; return 0 when disabled.
unsigned long long PortVisibilitySpanBegin(int span);
void PortVisibilitySpanEnd(int span, unsigned long long start);
#else
static inline unsigned long long PortVisibilitySpanBegin(int)
{
    return 0;
}
static inline void PortVisibilitySpanEnd(int, unsigned long long) {}
#endif

// RAII scope guard setting and restoring the active vehicle part.
struct PortVehiclePartScope {
    int outer;
    explicit PortVehiclePartScope(int part) : outer(PortVisibilityVehiclePart(part)) {}
    ~PortVehiclePartScope() { PortVisibilityVehiclePart(outer); }
};

#endif
