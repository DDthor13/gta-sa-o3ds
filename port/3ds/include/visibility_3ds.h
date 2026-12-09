#ifndef GTASA_3DS_VISIBILITY_H
#define GTASA_3DS_VISIBILITY_H

// task-6.35: entity visibility and draw class counters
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
};

// task-6.53: source of draws outside entities
// - the game's render sequence marks its stages
// - a nested stage restores the outer one
enum PortRestSource {
    // Unmarked: 2D, mirrors, motion blur
    PORT_REST_OTHER,
    // Clouds, horizon, rain, sun reflection
    PORT_REST_SKY,
    // Renderer lists outside an entity scope
    PORT_REST_WORLD,
    PORT_REST_WATER,
    // Static, stored and stencil shadows
    PORT_REST_SHADOWS,
    // CPlantMgr::Render
    PORT_REST_GRASS,
    PORT_REST_SKIDMARKS,
    PORT_REST_CORONAS,
    // g_fx.Render, the particle systems
    PORT_REST_PARTICLES,
    // The rest of RenderEffects
    PORT_REST_EFFECTS,
    PORT_REST_SOURCES
};

// Projected diameter counted as small, pixels
#define GTASA_3DS_SMALL_PIXELS 4.0f

class CEntity;
// Game renderer: class and projected size, then Enter
PortEntityScope PortEnterEntity(CEntity *entity);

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
// task-6.53: returns the outer source for Leave
int PortRestEnter(int source);
void PortRestLeave(int outer);

class PortRestScope {
public:
    explicit PortRestScope(int source) : outer(PortRestEnter(source)) {}
    ~PortRestScope() { PortRestLeave(outer); }

private:
    int outer;
    PortRestScope(const PortRestScope &);
    PortRestScope &operator=(const PortRestScope &);
};

// Runs one statement as a rest source
#define PORT_REST(source, statement)                                                                                   \
    do {                                                                                                               \
        PortRestScope portRestScope(source);                                                                           \
        statement;                                                                                                     \
    } while (0)
#else
#define PORT_REST(source, statement) statement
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
#endif

#endif
