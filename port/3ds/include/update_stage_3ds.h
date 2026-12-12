#ifndef GTASA_3DS_UPDATE_STAGE_H
#define GTASA_3DS_UPDATE_STAGE_H

// task-8.8: game update time per subsystem
// - exclusive time: a nested stage takes its time from the one around it
// - main thread only, between the frame start and the first camera begin
// - time outside every stage is PORT_UPDATE_OTHER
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
    // task-6.52: render-list parts, taken from the vis stage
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
    // task-6.74: inside the occlusion test, sampled
    // Area and behind tests of one occluder
    PORT_UPDATE_VIS_OCC_AREA,
    // Bounding-box corner path of one occluder
    PORT_UPDATE_VIS_OCC_CORNERS,
    // task-6.92: update parts, with GTASA_3DS_UPDATE_PARTS
    // - nested: each takes its time from the stage around it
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
    // task-6.95: inside AESoundManager.Service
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
    // task-6.104: inside the real-time shadow update
    // RenderWare's frame sync, else the camera's first begin
    PORT_UPDATE_SHADOW_SYNC,
    // The player drawn into the shadow raster
    PORT_UPDATE_SHADOW_DRAW,
    // Resample, blur passes, distance gradient
    PORT_UPDATE_SHADOW_RESAMPLE,
    PORT_UPDATE_SHADOW_BLUR,
    PORT_UPDATE_SHADOW_GRADIENT,
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.81: collision callers, their own code
    // - one call in PORT_COLL_SAMPLE_EVERY is timed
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
    // task-6.81: parts inside timed calls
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
    // task-6.88: its primitives, past the bound box
    PORT_UPDATE_COLL_LINE_PRIMS,
    // Collision store calls, timed at every call
    PORT_UPDATE_COLL_STORE,
    // Empty part per timed call: one switch pair's cost
    PORT_UPDATE_COLL_EMPTY,
#endif
    PORT_UPDATE_STAGES
};

#ifdef GTASA_3DS_COLL_PARTS
// task-6.88: not built with the update parts
// - their log reads stage time less collision calls
// - and would list the collision stages as parts
#ifdef GTASA_3DS_UPDATE_PARTS
#error "GTASA_3DS_COLL_PARTS and GTASA_3DS_UPDATE_PARTS are built apart"
#endif
// task-6.81: first caller, first part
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
    // task-6.87: culled triangles proved apart on the grid
    PORT_COLL_TALLY_GRID_APART,
    // Check builds: proved apart, full test touched
    PORT_COLL_TALLY_MISMATCH,
    // task-6.88: model line tests, past the bound box
    // - and triangles of the models past it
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

// task-6.52: first render-list part
#define PORT_UPDATE_VIS_FIRST PORT_UPDATE_VIS_PREP
// task-6.92: first update part; render-list parts end here
#define PORT_UPDATE_PART_FIRST PORT_UPDATE_PED_AI
// task-6.95: first sound manager part; first without a group bit
#define PORT_UPDATE_SOUND_FIRST PORT_UPDATE_SOUND_HW_READ
#define PORT_UPDATE_EXTRA_FIRST PORT_UPDATE_SOUND_POSITION
// task-6.95: first stage after the sound parts
#define PORT_UPDATE_SOUND_END (PORT_UPDATE_SOUND_HW_RESCALE + 1)
// task-6.104: shadow parts; the parts past the bits end there
#define PORT_UPDATE_SHADOW_FIRST PORT_UPDATE_SHADOW_SYNC
#define PORT_UPDATE_EXTRA_END (PORT_UPDATE_SHADOW_GRADIENT + 1)

// task-6.81: A/B builds run the old code on odd frames
// - task-6.87: the grid test of the triangle cull
// - task-6.88: the line tests' plane-side test, the last blocker
// - task-6.89: walk, bound, model set-up and select; line cuts always on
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
    // task-6.52: sectors, list nodes, decisions, per scan
    PORT_UPDATE_COUNT_VIS_SECTORS,
    PORT_UPDATE_COUNT_VIS_LOD_SECTORS,
    PORT_UPDATE_COUNT_VIS_NODES,
    PORT_UPDATE_COUNT_VIS_LOD_NODES,
    PORT_UPDATE_COUNT_VIS_DECISIONS,
    PORT_UPDATE_COUNT_VIS_LOD_DECISIONS,
    // LOD render list entries
    PORT_UPDATE_COUNT_VIS_LOD_LIST,
    // task-6.75: frames with the occluders' inputs unchanged
    // - and of those, frames that reused the active set
    PORT_UPDATE_COUNT_VIS_VIEW_SAME,
    PORT_UPDATE_COUNT_VIS_VIEW_REUSED,
    // task-6.92: scripts run, script commands, particle systems
    PORT_UPDATE_COUNT_SCRIPTS,
    PORT_UPDATE_COUNT_SCRIPT_COMMANDS,
    PORT_UPDATE_COUNT_FX_SYSTEMS,
    // task-6.95: sounds in use, above silence, on a channel
    PORT_UPDATE_COUNT_SOUNDS_IN_USE,
    PORT_UPDATE_COUNT_SOUNDS_AUDIBLE,
    PORT_UPDATE_COUNT_SOUNDS_PHYSICAL,
    // Channels allocated; channel starts and stops
    PORT_UPDATE_COUNT_SOUND_CHANNELS,
    PORT_UPDATE_COUNT_SOUND_PLAYS,
    PORT_UPDATE_COUNT_SOUND_STOPS,
    // task-6.104: the frame sync's dirty roots, frames visited,
    // - LTMs rebuilt, objects synced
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
    // task-6.109: ped roots synced without their bones
    PORT_UPDATE_COUNT_SYNC_PEDS,
    PORT_UPDATE_COUNTS
};

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)

// Switch to stage; returns what to give PortUpdateLeave, or -1 outside a frame
int PortUpdateEnter(int stage);
void PortUpdateLeave(int previous);
void PortUpdateCount(int count);

class PortUpdateScope {
public:
    explicit PortUpdateScope(int stage) : previous(PortUpdateEnter(stage)) {}
    ~PortUpdateScope() { PortUpdateLeave(previous); }

private:
    int previous;
    PortUpdateScope(const PortUpdateScope &);
    PortUpdateScope &operator=(const PortUpdateScope &);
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

#ifdef GTASA_3DS_UPDATE_PARTS
// task-6.92: adds amount to a count
void PortUpdateAdd(int count, unsigned amount);

// task-6.92: update parts, as the stage forms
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
// task-6.104: the frame begun before; ticks past one begun inside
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
// task-6.52: one visibility decision; tally names the scan
// - parts count every visit inside a decision
// - one decision in 32 is timed; always parts every visit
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
// task-6.81: collision calls and their parts
// - a call is outermost; nested calls belong to it
// - one call in PORT_COLL_SAMPLE_EVERY, chosen at random, is timed
// - parts are timed only inside a timed call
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
// task-6.88: world queries by function and caller
// - outermost queries of the main thread, all timed
// - written beside the parts; snaps restart it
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
// task-6.88: superseded, without the caller split
// #define PORT_COLL_QUERY() PortCollCallScope portCollCall(-1)
#define PORT_COLL_QUERY()                                                                                              \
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

#else

#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_COUNT(count)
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

#endif
