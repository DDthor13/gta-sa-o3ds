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
    PORT_UPDATE_STAGES
};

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

#else

#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_COUNT(count)

#endif

#endif
