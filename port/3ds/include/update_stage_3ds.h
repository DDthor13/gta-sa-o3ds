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
    PORT_UPDATE_STAGES
};

// task-6.52: first render-list part
#define PORT_UPDATE_VIS_FIRST PORT_UPDATE_VIS_PREP
// task-6.92: first update part; render-list parts end here
#define PORT_UPDATE_PART_FIRST PORT_UPDATE_PED_AI
// task-6.95: first sound manager part; first without a group bit
#define PORT_UPDATE_SOUND_FIRST PORT_UPDATE_SOUND_HW_READ
#define PORT_UPDATE_EXTRA_FIRST PORT_UPDATE_SOUND_POSITION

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

#endif

#endif
