#ifndef GTASA_3DS_UPDATE_STAGE_H
#define GTASA_3DS_UPDATE_STAGE_H

// Exclusive per-subsystem game update timing measured on the main thread.
// - nested stages subtract their elapsed time from the enclosing stage
// - measured from frame start to first camera begin; unattributed time is PORT_UPDATE_OTHER
enum PortUpdateStage {
    PORT_UPDATE_OTHER,
    // CStreaming::Update, path streaming
    PORT_UPDATE_STREAM,
    // CTheScripts::Process
    PORT_UPDATE_SCRIPT,
    // CPopulation::Update
    PORT_UPDATE_POPULATION,
    // Car generation and removal, generators, trains, helicopters
    PORT_UPDATE_CARS,
    // CWorld::Process: event dispatch to peds and groups
    PORT_UPDATE_EVENTS,
    // CWorld::Process: UpdateAnim over the moving list
    PORT_UPDATE_ANIM,
    // CWorld::Process: ProcessControl by entity type, postponed loop included
    PORT_UPDATE_CONTROL_PED,
    PORT_UPDATE_CONTROL_VEHICLE,
    PORT_UPDATE_CONTROL_OBJECT,
    // CWorld::Process: ProcessControlLogic of objects
    PORT_UPDATE_OBJECT_LOGIC,
    // CWorld::Process: collision passes, and the shift passes after them
    PORT_UPDATE_COLLISION,
    PORT_UPDATE_SHIFT,
    // CWorld::Process: ped intelligence after collision
    PORT_UPDATE_AFTER_COLLISION,
    // CWorld::Process: the rest, attachments and messages included
    PORT_UPDATE_WORLD,
    PORT_UPDATE_CAMERA,
    // g_fx.Update, the particle systems
    PORT_UPDATE_PARTICLES,
    // Fires, clouds, skid marks, glass, coronas, special effects
    PORT_UPDATE_EFFECTS,
    PORT_UPDATE_PLANTS,
    PORT_UPDATE_SHADOWS,
    PORT_UPDATE_WATER,
    // AudioEngine.Service
    PORT_UPDATE_AUDIO,
    // CRenderer::ConstructRenderList
    PORT_UPDATE_VISIBLE,
    // CRenderer::PreRender and the ped pass after it
    PORT_UPDATE_PRERENDER,
    // Render-list visibility sub-stages carved out from the visible update stage.
    // Tunnel zone, ground heights, mirrors
    PORT_UPDATE_VIS_PREP,
    // COcclusion::ProcessBeforeRendering
    PORT_UPDATE_VIS_OCCLUDERS,
    // Sector scan to 300 m, then the LOD sector scan
    PORT_UPDATE_VIS_SECTORS,
    PORT_UPDATE_VIS_LOD_SECTORS,
    // Sampled decisions: set-up, sphere test, occlusion test
    PORT_UPDATE_VIS_DECIDE,
    PORT_UPDATE_VIS_SCREEN,
    PORT_UPDATE_VIS_OCCLUDED,
    // Sampled: list insertion, model requests
    PORT_UPDATE_VIS_ADD,
    PORT_UPDATE_VIS_REQUEST,
    // CreateRwObject inside decisions, every call
    PORT_UPDATE_VIS_CREATE,
    // ProcessLodRenderLists
    PORT_UPDATE_VIS_LOD,
    // Empty part per timed decision: one switch pair's cost
    PORT_UPDATE_VIS_EMPTY,
    // Sampled sub-stages inside the occluder visibility test.
    // Area and behind tests of one occluder
    PORT_UPDATE_VIS_OCC_AREA,
    // Bounding-box corner path of one occluder
    PORT_UPDATE_VIS_OCC_CORNERS,
    // Detailed update sub-stages enabled when GTASA_3DS_UPDATE_PARTS is defined.
    // - nested stages subtract their elapsed time from the enclosing stage
    // Ped intelligence Process; its scanners and ProcessFirst
    PORT_UPDATE_PED_AI,
    PORT_UPDATE_PED_SCAN,
    // CPhysical::ProcessControl from CPed::ProcessControl
    PORT_UPDATE_PED_PHYSICS,
    // Vehicle ProcessAI; vehicle physics and wheels block
    PORT_UPDATE_VEH_AI,
    PORT_UPDATE_VEH_PHYSICS,
    // Route searches and nearest-node searches
    PORT_UPDATE_PATHS,
    // Ped and vehicle audio entities' Service
    PORT_UPDATE_AUDIO_ENTITY,
    // AudioEngine.Service: track managers; sound manager
    PORT_UPDATE_AUDIO_TRACKS,
    PORT_UPDATE_AUDIO_SOUNDS,
    // PreRender of peds and vehicles; ped pass after it
    PORT_UPDATE_PRE_PED,
    PORT_UPDATE_PRE_VEHICLE,
    PORT_UPDATE_PRE_AFTER,
    // Permanent, stencil and real-time shadow updates
    PORT_UPDATE_SHADOW_PERMANENT,
    PORT_UPDATE_SHADOW_STENCIL,
    PORT_UPDATE_SHADOW_REAL,
    // CGame::Process outside every stage and part
    PORT_UPDATE_GAME_MISC,
    // Zones, cover, audio zones, wind
    PORT_UPDATE_ZONES,
    PORT_UPDATE_REPLAY,
    // Pickups, garages, entry exits, stunt jumps, birds, ropes
    PORT_UPDATE_PICKUPS,
    // Break, interior, procedural object, water creature managers
    PORT_UPDATE_OBJECT_MANAGERS,
    // Detailed sound manager sub-stages inside AESoundManager::Service.
    // Hardware play times, sound lengths, loop starts
    PORT_UPDATE_SOUND_HW_READ,
    // UpdateParameters, then CalculateVolume, over sounds in use
    PORT_UPDATE_SOUND_PARAMETERS,
    PORT_UPDATE_SOUND_VOLUME,
    // Priority order, channel stops and starts
    PORT_UPDATE_SOUND_PRIORITY,
    // Volume, frequency, position of playing channels
    PORT_UPDATE_SOUND_CHANNELS,
    // AEAudioHardware.Service
    PORT_UPDATE_SOUND_HW_SERVICE,
    // Past 64: no screen group bit of their own
    // Entity-tied position; the audio entity's UpdateParameters
    PORT_UPDATE_SOUND_POSITION,
    PORT_UPDATE_SOUND_ENTITY,
    // Contenders' insertion into the priority list
    PORT_UPDATE_SOUND_INSERT,
    // Hardware: SynchPlayback, channel Service, bank loader
    PORT_UPDATE_SOUND_HW_SYNC,
    PORT_UPDATE_SOUND_HW_CHANNELS,
    PORT_UPDATE_SOUND_HW_BANK,
    // A channel start with its settings; a channel stop
    PORT_UPDATE_SOUND_PLAY,
    PORT_UPDATE_SOUND_STOP,
    // Hardware: deferred 3D settings; volume rescaling
    PORT_UPDATE_SOUND_HW_COMMIT,
    PORT_UPDATE_SOUND_HW_RESCALE,
    // Real-time shadow sub-stages inside the shadow update pass.
    // RenderWare's frame sync, else the camera's first begin
    PORT_UPDATE_SHADOW_SYNC,
    // The player drawn into the shadow raster
    PORT_UPDATE_SHADOW_DRAW,
    // Resample, blur passes, distance gradient
    PORT_UPDATE_SHADOW_RESAMPLE,
    PORT_UPDATE_SHADOW_BLUR,
    PORT_UPDATE_SHADOW_GRADIENT,
    // Parts of the time outside every stage above; other keeps the rest.
    // Main loop messages and pad state
    PORT_UPDATE_OTHER_INPUT,
    // Test harness: script commands, scripted traffic and camera
    PORT_UPDATE_OTHER_HARNESS,
    // Checks only the counters need: thrown peds, render-list checksum
    PORT_UPDATE_OTHER_CHECKS,
    PORT_UPDATE_OTHER_RADAR,
    // Cutscene manager and menu
    PORT_UPDATE_OTHER_MENU,
    // Sprites, cheats, clock, weather
    PORT_UPDATE_OTHER_WEATHER,
    // Wanted level, set pieces, spreading fire
    PORT_UPDATE_OTHER_WANTED,
    // Projectiles and explosions
    PORT_UPDATE_OTHER_WEAPONS,
    // Cranes, moving things, water cannons, on-screen counters
    PORT_UPDATE_OTHER_THINGS,
    // Post effects, time cycle, population cycle
    PORT_UPDATE_OTHER_TIMECYCLE,
    PORT_UPDATE_OTHER_INTEREST,
    // Cull zones, game logic, gang wars, conversations, bridge, sun
    PORT_UPDATE_OTHER_LOGIC,
    PORT_UPDATE_OTHER_ROADBLOCKS,
    // Scene lights by the time of day
    PORT_UPDATE_OTHER_LIGHTS,
    PORT_UPDATE_OTHER_PED_ROOTS,
    PORT_UPDATE_OTHER_GARAGES,
    // Mirrors, camera size and clear
    PORT_UPDATE_OTHER_BEGIN,
    // Camera begin up to the frame begin: matrices of the changed frames
    PORT_UPDATE_OTHER_FRAME_SYNC,
#ifdef GTASA_3DS_COLL_PARTS
    // Collision caller stages, timed for one outermost call in PORT_COLL_SAMPLE_EVERY.
    // ProcessCollision by entity type
    PORT_UPDATE_COLL_PED,
    PORT_UPDATE_COLL_VEHICLE,
    PORT_UPDATE_COLL_OBJECT,
    // CheckCollision outside ProcessCollision, as TestCollision
    PORT_UPDATE_COLL_TEST,
    // World line, sphere and ground queries, by calling stage
    PORT_UPDATE_COLL_QUERY_PED,
    PORT_UPDATE_COLL_QUERY_VEHICLE,
    PORT_UPDATE_COLL_QUERY_CAMERA,
    PORT_UPDATE_COLL_QUERY_AUDIO,
    PORT_UPDATE_COLL_QUERY_OTHER,
    // Collision breakdown stages measured inside timed collision calls.
    // CheckCollision sector loops, less the parts below
    PORT_UPDATE_COLL_WALK,
    // CEntity::GetIsTouching; one visit in 8 from the walk
    PORT_UPDATE_COLL_BOUND,
    // ProcessEntityCollision, less ProcessColModels
    PORT_UPDATE_COLL_ENTITY,
    // ProcessColModels: set-up and bound test, primitive culling
    PORT_UPDATE_COLL_MODEL,
    PORT_UPDATE_COLL_SELECT,
    // CalculateTrianglePlanes: cache upkeep, planes when missing
    PORT_UPDATE_COLL_PLANES,
    // Triangles culled against the other model's bound sphere
    PORT_UPDATE_COLL_CULL,
    // Spheres against spheres, boxes, triangles; lines and disks
    PORT_UPDATE_COLL_SPHERE,
    PORT_UPDATE_COLL_BOX,
    PORT_UPDATE_COLL_TRIANGLE,
    PORT_UPDATE_COLL_LINE,
    // ApplyCollision, ApplySoftCollision, ApplyFriction
    PORT_UPDATE_COLL_RESPONSE,
    // RemoveAndAdd: sector list relinking
    PORT_UPDATE_COLL_RELINK,
    // A query's line or sphere test of one model
    PORT_UPDATE_COLL_LINE_TEST,
    // Primitive tests inside a line or sphere query past the bounding box.
    PORT_UPDATE_COLL_LINE_PRIMS,
    // Collision store calls, timed at every call
    PORT_UPDATE_COLL_STORE,
    // Empty part per timed call: one switch pair's cost
    PORT_UPDATE_COLL_EMPTY,
#endif
    PORT_UPDATE_STAGES
};

#ifdef GTASA_3DS_COLL_PARTS
// GTASA_3DS_COLL_PARTS excludes GTASA_3DS_UPDATE_PARTS so collision ticks are not double-counted.
#ifdef GTASA_3DS_UPDATE_PARTS
#error "GTASA_3DS_COLL_PARTS and GTASA_3DS_UPDATE_PARTS are built apart"
#endif
#define PORT_UPDATE_COLL_FIRST PORT_UPDATE_COLL_PED
#define PORT_UPDATE_COLL_PARTS PORT_UPDATE_COLL_WALK

// Primitive tests in timed calls, beside the part visits
enum PortCollTest {
    PORT_COLL_TEST_SPHERE,
    PORT_COLL_TEST_BOX,
    PORT_COLL_TEST_TRIANGLE,
    PORT_COLL_TEST_LINE,
    // Triangles culled against a bound sphere
    PORT_COLL_TEST_SELECT,
    // Sections tested; spheres and disks moved into the other's space
    PORT_COLL_TEST_SECTION,
    PORT_COLL_TEST_TRANSFORM,
    PORT_COLL_TESTS
};

// Counted at every call, timed or not
enum PortCollTally {
    // Sector list nodes walked by ProcessCollisionSectorList
    PORT_COLL_TALLY_NODES,
    // ProcessColModels calls, and those past the bound test
    PORT_COLL_TALLY_MODELS,
    PORT_COLL_TALLY_MODELS_NEAR,
    // Triangle planes worked out: models, triangles
    PORT_COLL_TALLY_PLANE_MODELS,
    PORT_COLL_TALLY_PLANE_TRIANGLES,
    // Sphere-triangle tests past the plane test
    PORT_COLL_TALLY_NEAR_PLANE,
    // Of those: proved apart, apart but guard failed
    PORT_COLL_TALLY_APART,
    PORT_COLL_TALLY_APART_GUARD,
    // Culled triangles proved apart by the collision grid test.
    PORT_COLL_TALLY_GRID_APART,
    // Check builds: proved apart, full test touched
    PORT_COLL_TALLY_MISMATCH,
    // Model line tests passing the bounding box and their triangle counts.
    PORT_COLL_TALLY_LINE_TESTS,
    PORT_COLL_TALLY_LINE_PASSES,
    PORT_COLL_TALLY_LINE_TRIANGLES,
    // Of those, skipped by the inline plane-side test
    PORT_COLL_TALLY_LINE_SKIPS,
    // Lines of sight the last blocker answered
    PORT_COLL_TALLY_LINE_BLOCKER,
    PORT_COLL_TALLIES
};
#endif

// Stage boundary markers dividing visibility, update, sound, and shadow sub-stages.
// - stages from PORT_UPDATE_EXTRA_FIRST upward share parent group bits past bit 63
#define PORT_UPDATE_VIS_FIRST PORT_UPDATE_VIS_PREP
#define PORT_UPDATE_PART_FIRST PORT_UPDATE_PED_AI
#define PORT_UPDATE_SOUND_FIRST PORT_UPDATE_SOUND_HW_READ
#define PORT_UPDATE_EXTRA_FIRST PORT_UPDATE_SOUND_POSITION
#define PORT_UPDATE_SOUND_END (PORT_UPDATE_SOUND_HW_RESCALE + 1)
#define PORT_UPDATE_SHADOW_FIRST PORT_UPDATE_SHADOW_SYNC
#define PORT_UPDATE_SHADOW_END (PORT_UPDATE_SHADOW_GRADIENT + 1)
#define PORT_UPDATE_OTHER_FIRST PORT_UPDATE_OTHER_INPUT
#define PORT_UPDATE_EXTRA_END (PORT_UPDATE_OTHER_FRAME_SYNC + 1)

// A/B builds alternate between new collision optimizations and baseline code on odd frames.
#ifdef GTASA_3DS_COLL_AB
extern bool portCollAbOff;
#define PORT_COLL_AB_ON() (!portCollAbOff)
#else
#define PORT_COLL_AB_ON() true
#endif

// Counts per frame, beside the stage entries
enum PortUpdateTally {
    // UpdateAnim calls, and those with an animation to blend
    PORT_UPDATE_COUNT_ANIM,
    PORT_UPDATE_COUNT_ANIM_ACTIVE,
    // ProcessCollision calls: first pass, repeat passes, stuck pass
    PORT_UPDATE_COUNT_COLLISION_FIRST,
    PORT_UPDATE_COUNT_COLLISION_REPEAT,
    PORT_UPDATE_COUNT_COLLISION_STUCK,
    // ProcessShift calls
    PORT_UPDATE_COUNT_SHIFT,
    // Objects with control code
    PORT_UPDATE_COUNT_OBJECT_LOGIC,
    // Sector, list-node, and visibility-decision counts per scan pass.
    PORT_UPDATE_COUNT_VIS_SECTORS,
    PORT_UPDATE_COUNT_VIS_LOD_SECTORS,
    PORT_UPDATE_COUNT_VIS_NODES,
    PORT_UPDATE_COUNT_VIS_LOD_NODES,
    PORT_UPDATE_COUNT_VIS_DECISIONS,
    PORT_UPDATE_COUNT_VIS_LOD_DECISIONS,
    // LOD render list entries
    PORT_UPDATE_COUNT_VIS_LOD_LIST,
    // Frames where occluder inputs matched and the active set was reused.
    PORT_UPDATE_COUNT_VIS_VIEW_SAME,
    PORT_UPDATE_COUNT_VIS_VIEW_REUSED,
    // Scripts executed, script commands run, and active particle systems.
    PORT_UPDATE_COUNT_SCRIPTS,
    PORT_UPDATE_COUNT_SCRIPT_COMMANDS,
    PORT_UPDATE_COUNT_FX_SYSTEMS,
    // Sounds currently in use, above silence, and bound to channels.
    PORT_UPDATE_COUNT_SOUNDS_IN_USE,
    PORT_UPDATE_COUNT_SOUNDS_AUDIBLE,
    PORT_UPDATE_COUNT_SOUNDS_PHYSICAL,
    // Channels allocated; channel starts and stops
    PORT_UPDATE_COUNT_SOUND_CHANNELS,
    PORT_UPDATE_COUNT_SOUND_PLAYS,
    PORT_UPDATE_COUNT_SOUND_STOPS,
    // Dirty hierarchy roots, visited frames, rebuilt LTMs, and synced objects.
    PORT_UPDATE_COUNT_SYNC_ROOTS,
    PORT_UPDATE_COUNT_SYNC_FRAMES,
    PORT_UPDATE_COUNT_SYNC_LTMS,
    PORT_UPDATE_COUNT_SYNC_OBJECTS,
    // Shadow draw ticks after a frame begin inside it
    PORT_UPDATE_COUNT_SHADOW_DRAW_TICKS,
    // Roots, frames, LTMs by the root's first atomic
    // - skinned clump, other clump, lone atomic, none
    PORT_UPDATE_COUNT_SYNC_KIND_FIRST,
    PORT_UPDATE_COUNT_SYNC_KIND_END = PORT_UPDATE_COUNT_SYNC_KIND_FIRST + 12,
    // Pedestrian roots synced without traversing their bone hierarchy.
    PORT_UPDATE_COUNT_SYNC_PEDS,
    // Entities pre-rendered by type: pedestrians, vehicles, and all others.
    PORT_UPDATE_COUNT_PRE_PEDS,
    PORT_UPDATE_COUNT_PRE_VEHICLES,
    PORT_UPDATE_COUNT_PRE_OTHER,
    // Active fires, skid marks, and coronas updated each frame.
    PORT_UPDATE_COUNT_FIRES,
    PORT_UPDATE_COUNT_SKIDS,
    PORT_UPDATE_COUNT_CORONAS,
    // Entities added to the visible or sorted alpha render lists.
    PORT_UPDATE_COUNT_VIS_ADDED,
    // Outermost world collision queries invoked from the camera update stage.
    PORT_UPDATE_COUNT_CAM_QUERIES,
    // Entities processed outside the control stages inside CWorld::Process.
    PORT_UPDATE_COUNT_WORLD_ENTITIES,
    // Pedestrians and vehicles constructed and destroyed during frame updates.
    PORT_UPDATE_COUNT_PED_CREATED,
    PORT_UPDATE_COUNT_PED_REMOVED,
    PORT_UPDATE_COUNT_VEH_CREATED,
    PORT_UPDATE_COUNT_VEH_REMOVED,
    // Streaming models removed and finished loading during frame updates.
    PORT_UPDATE_COUNT_STREAM_REMOVED,
    PORT_UPDATE_COUNT_STREAM_LOADED,
    PORT_UPDATE_COUNTS
};

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)

// Switch to stage; returns what to give PortUpdateLeave, or -1 outside a frame
int PortUpdateEnter(int stage);
void PortUpdateLeave(int previous);
void PortUpdateCount(int count);
void PortUpdateAdd(int count, unsigned amount);
extern bool portUpdateInCamera;
extern bool portCamQueryActive;

class PortUpdateScope {
public:
    explicit PortUpdateScope(int stage) : previous(PortUpdateEnter(stage)) {}
    ~PortUpdateScope() { PortUpdateLeave(previous); }

private:
    int previous;
    PortUpdateScope(const PortUpdateScope &);
    PortUpdateScope &operator=(const PortUpdateScope &);
};

// Counts outermost world queries called while the camera update stage runs.
class PortCamQueryScope {
public:
    PortCamQueryScope() : outer(portUpdateInCamera && !portCamQueryActive)
    {
        if (outer) {
            portCamQueryActive = true;
            PortUpdateCount(PORT_UPDATE_COUNT_CAM_QUERIES);
        }
    }
    ~PortCamQueryScope()
    {
        if (outer)
            portCamQueryActive = false;
    }

private:
    bool outer;
    PortCamQueryScope(const PortCamQueryScope &);
    PortCamQueryScope &operator=(const PortCamQueryScope &);
};

// Runs one statement inside a stage
#define PORT_UPDATE(stage, statement)                                                                                   \
    do {                                                                                                               \
        PortUpdateScope portStageScope(stage);                                                                          \
        statement;                                                                                                     \
    } while (0)
// A stage from here to the matching end; name is local to the function
#define PORT_UPDATE_BEGIN(name, stage) int portStage_##name = PortUpdateEnter(stage)
#define PORT_UPDATE_END(name) PortUpdateLeave(portStage_##name)
#define PORT_UPDATE_COUNT(count) PortUpdateCount(count)
#define PORT_UPDATE_ADD(count, amount) PortUpdateAdd(count, amount)

#ifdef GTASA_3DS_UPDATE_PARTS
#define PORT_UPDATE_PART(stage, statement)                                                                              \
    do {                                                                                                               \
        PortUpdateScope portPartScope(stage);                                                                           \
        statement;                                                                                                     \
    } while (0)
// Rest of the enclosing block
#define PORT_UPDATE_PART_SCOPE(stage) PortUpdateScope portPartScope(stage)
#define PORT_UPDATE_PART_BEGIN(name, stage) PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_PART_END(name) PORT_UPDATE_END(name)
#define PORT_UPDATE_PART_COUNT(count) PortUpdateCount(count)
#define PORT_UPDATE_PART_ADD(count, amount) PortUpdateAdd(count, amount)
// Tracks whether the shadow draw triggered the frame begin.
bool PortUpdateFrameBegun();
void PortUpdateShadowDrawn(bool begunBefore);
#else
#define PORT_UPDATE_PART(stage, statement) statement
#define PORT_UPDATE_PART_SCOPE(stage)
#define PORT_UPDATE_PART_BEGIN(name, stage)
#define PORT_UPDATE_PART_END(name)
#define PORT_UPDATE_PART_COUNT(count)
#define PORT_UPDATE_PART_ADD(count, amount)
#endif

#ifdef GTASA_3DS_VIS_PARTS
// Visibility decision instrumentation; one decision in 32 is timed unless forced.
void PortVisDecision(int tally);
void PortVisDecisionEnd();
int PortVisPartEnter(int stage, bool always);

class PortVisPartScope {
public:
    PortVisPartScope(int stage, bool always) : previous(PortVisPartEnter(stage, always)) {}
    ~PortVisPartScope() { PortUpdateLeave(previous); }

private:
    int previous;
    PortVisPartScope(const PortVisPartScope &);
    PortVisPartScope &operator=(const PortVisPartScope &);
};

#define PORT_VIS_DECISION(tally) PortVisDecision(tally)
#define PORT_VIS_DECISION_END() PortVisDecisionEnd()
// Rest of the enclosing block, sampled or every visit
#define PORT_VIS_SCOPE(stage) PortVisPartScope portVisScope(stage, false)
#define PORT_VIS_SCOPE_ALWAYS(stage) PortVisPartScope portVisScope(stage, true)
#define PORT_VIS_PART(stage, statement)                                                                                 \
    do {                                                                                                               \
        PortVisPartScope portVisScope(stage, false);                                                                    \
        statement;                                                                                                     \
    } while (0)
// A count kept only with the parts
#define PORT_VIS_COUNT(count) PortUpdateCount(count)

#else

#define PORT_VIS_DECISION(tally)
#define PORT_VIS_DECISION_END()
#define PORT_VIS_SCOPE(stage)
#define PORT_VIS_SCOPE_ALWAYS(stage)
#define PORT_VIS_PART(stage, statement) statement
#define PORT_VIS_COUNT(count)

#endif

#ifdef GTASA_3DS_COLL_PARTS
// Collision call instrumentation; one outermost call in PORT_COLL_SAMPLE_EVERY is timed.
// - nested calls inherit the enclosing outermost caller and timing state
extern bool portCollTimed;
extern unsigned portCollTally[PORT_COLL_TALLIES];
// caller -1: a world query, its stage from the caller's
int PortCollCallEnter(int caller);
void PortCollCallLeave(int previous);
int PortCollPartEnter(int stage);
// Every call in the update, for rare long parts
int PortCollAlwaysEnter(int stage, unsigned long long *start);
void PortCollAlwaysLeave(int previous, unsigned long long start);
void PortCollTests(int test, int count);
// Check builds: logs a pre-test that disagreed
void PortCollMismatch(const float *values, int count);
// Outermost main-thread world queries tracked by function and caller, restarted on snaps.
int PortCollLinesEnter(const char *query, const void *caller);
void PortCollLinesLeave(int state);
void PortCollLinesWrite(unsigned frames, const char *label);
void PortCollLinesSnap();
unsigned long long PortCollLinesFrameTake();

class PortCollLinesScope {
public:
    PortCollLinesScope(const char *query, const void *caller) : state(PortCollLinesEnter(query, caller)) {}
    ~PortCollLinesScope() { PortCollLinesLeave(state); }

private:
    int state;
    PortCollLinesScope(const PortCollLinesScope &);
    PortCollLinesScope &operator=(const PortCollLinesScope &);
};

class PortCollCallScope {
public:
    explicit PortCollCallScope(int caller) : previous(PortCollCallEnter(caller)) {}
    ~PortCollCallScope() { PortCollCallLeave(previous); }

private:
    int previous;
    PortCollCallScope(const PortCollCallScope &);
    PortCollCallScope &operator=(const PortCollCallScope &);
};

class PortCollPartScope {
public:
    // A negative stage times nothing
    explicit PortCollPartScope(int stage) : previous(portCollTimed && stage >= 0 ? PortCollPartEnter(stage) : -1) {}
    ~PortCollPartScope() { End(); }
    // Leaves early; the destructor then does nothing
    void End()
    {
        if (previous >= 0)
            PortUpdateLeave(previous);
        previous = -1;
    }

private:
    int previous;
    PortCollPartScope(const PortCollPartScope &);
    PortCollPartScope &operator=(const PortCollPartScope &);
};

class PortCollAlwaysScope {
public:
    explicit PortCollAlwaysScope(int stage) : previous(PortCollAlwaysEnter(stage, &start)) {}
    ~PortCollAlwaysScope() { PortCollAlwaysLeave(previous, start); }

private:
    unsigned long long start;
    int previous;
    PortCollAlwaysScope(const PortCollAlwaysScope &);
    PortCollAlwaysScope &operator=(const PortCollAlwaysScope &);
};

// Rest of the enclosing block
#define PORT_COLL_CALL(caller) PortCollCallScope portCollCall(caller)
#define PORT_COLL_QUERY()                                                                                              \
    PortCamQueryScope portCamQuery;                                                                                    \
    PortCollLinesScope portCollLines(__FUNCTION__, __builtin_return_address(0));                                       \
    PortCollCallScope portCollCall(-1)
#define PORT_COLL_SCOPE(stage) PortCollPartScope portCollScope(stage)
#define PORT_COLL_ALWAYS(stage) PortCollAlwaysScope portCollAlways(stage)
// A part to its matching end, or the block's end
#define PORT_COLL_BEGIN(name, stage) PortCollPartScope portColl_##name(stage)
#define PORT_COLL_BEGIN_IF(name, stage, condition) PortCollPartScope portColl_##name((condition) ? (stage) : -1)
#define PORT_COLL_END(name) portColl_##name.End()
#define PORT_COLL_TESTS(test, count)                                                                                    \
    do {                                                                                                               \
        if (portCollTimed)                                                                                             \
            PortCollTests(test, count);                                                                                \
    } while (0)
#define PORT_COLL_TALLY(tally) (portCollTally[tally]++)
#define PORT_COLL_TALLY_ADD(tally, count) (portCollTally[tally] += (count))

#else

#define PORT_COLL_CALL(caller)
#define PORT_COLL_QUERY() PortCamQueryScope portCamQuery
#define PORT_COLL_SCOPE(stage)
#define PORT_COLL_ALWAYS(stage)
#define PORT_COLL_BEGIN(name, stage)
#define PORT_COLL_BEGIN_IF(name, stage, condition)
#define PORT_COLL_END(name)
#define PORT_COLL_TESTS(test, count)
#define PORT_COLL_TALLY(tally)
#define PORT_COLL_TALLY_ADD(tally, count)

#endif

#else

#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_COUNT(count)
#define PORT_UPDATE_ADD(count, amount) do {} while (0)
#define PORT_UPDATE_PART(stage, statement) statement
#define PORT_UPDATE_PART_SCOPE(stage)
#define PORT_UPDATE_PART_BEGIN(name, stage)
#define PORT_UPDATE_PART_END(name)
#define PORT_UPDATE_PART_COUNT(count)
#define PORT_UPDATE_PART_ADD(count, amount)
#define PORT_VIS_DECISION(tally)
#define PORT_VIS_DECISION_END()
#define PORT_VIS_SCOPE(stage)
#define PORT_VIS_SCOPE_ALWAYS(stage)
#define PORT_VIS_PART(stage, statement) statement
#define PORT_VIS_COUNT(count)
#define PORT_COLL_CALL(caller)
#define PORT_COLL_QUERY()
#define PORT_COLL_SCOPE(stage)
#define PORT_COLL_ALWAYS(stage)
#define PORT_COLL_BEGIN(name, stage)
#define PORT_COLL_BEGIN_IF(name, stage, condition)
#define PORT_COLL_END(name)
#define PORT_COLL_TESTS(test, count)
#define PORT_COLL_TALLY(tally)
#define PORT_COLL_TALLY_ADD(tally, count)

#endif

// Track airborne pedestrians near the player during each gameplay update tick.
void PortThrownPedsUpdate();

#endif
