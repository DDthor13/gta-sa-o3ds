#ifndef GTASA_3DS_UPDATE_STAGE_H
#define GTASA_3DS_UPDATE_STAGE_H

// task-8.8: game update time per subsystem
// - exclusive time: a nested stage takes its time from the one around it
// - main thread only, between the frame start and the first camera begin
// - time outside every stage is PORT_STAGE_OTHER
enum PortStage {
    PORT_STAGE_OTHER,
    // CStreaming::Update, path streaming
    PORT_STAGE_STREAM,
    // CTheScripts::Process
    PORT_STAGE_SCRIPT,
    // CPopulation::Update
    PORT_STAGE_POPULATION,
    // Car generation and removal, generators, trains, helicopters
    PORT_STAGE_CARS,
    // CWorld::Process: event dispatch to peds and groups
    PORT_STAGE_EVENTS,
    // CWorld::Process: UpdateAnim over the moving list
    PORT_STAGE_ANIM,
    // CWorld::Process: ProcessControl by entity type, postponed loop included
    PORT_STAGE_CONTROL_PED,
    PORT_STAGE_CONTROL_VEHICLE,
    PORT_STAGE_CONTROL_OBJECT,
    // CWorld::Process: ProcessControlLogic of objects
    PORT_STAGE_OBJECT_LOGIC,
    // CWorld::Process: collision passes, and the shift passes after them
    PORT_STAGE_COLLISION,
    PORT_STAGE_SHIFT,
    // CWorld::Process: ped intelligence after collision
    PORT_STAGE_AFTER_COLLISION,
    // CWorld::Process: the rest, attachments and messages included
    PORT_STAGE_WORLD,
    PORT_STAGE_CAMERA,
    // g_fx.Update, the particle systems
    PORT_STAGE_PARTICLES,
    // Fires, clouds, skid marks, glass, coronas, special effects
    PORT_STAGE_EFFECTS,
    PORT_STAGE_PLANTS,
    PORT_STAGE_SHADOWS,
    PORT_STAGE_WATER,
    // AudioEngine.Service
    PORT_STAGE_AUDIO,
    // CRenderer::ConstructRenderList
    PORT_STAGE_VISIBLE,
    // CRenderer::PreRender and the ped pass after it
    PORT_STAGE_PRERENDER,
    PORT_STAGES
};

// Counts per frame, beside the stage entries
enum PortStageCount {
    // UpdateAnim calls, and those with an animation to blend
    PORT_COUNT_ANIM,
    PORT_COUNT_ANIM_ACTIVE,
    // ProcessCollision calls: first pass, repeat passes, stuck pass
    PORT_COUNT_COLLISION_FIRST,
    PORT_COUNT_COLLISION_REPEAT,
    PORT_COUNT_COLLISION_STUCK,
    // ProcessShift calls
    PORT_COUNT_SHIFT,
    // Objects with control code
    PORT_COUNT_OBJECT_LOGIC,
    PORT_COUNTS
};

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)

// Switch to stage; returns what to give PortStageLeave, or -1 outside a frame
int PortStageEnter(int stage);
void PortStageLeave(int previous);
void PortStageCount(int count);

class PortStageScope {
public:
    explicit PortStageScope(int stage) : previous(PortStageEnter(stage)) {}
    ~PortStageScope() { PortStageLeave(previous); }

private:
    int previous;
    PortStageScope(const PortStageScope &);
    PortStageScope &operator=(const PortStageScope &);
};

// Runs one statement inside a stage
#define PORT_STAGE(stage, statement)                                                                                   \
    do {                                                                                                               \
        PortStageScope portStageScope(stage);                                                                          \
        statement;                                                                                                     \
    } while (0)
// A stage from here to the matching end; name is local to the function
#define PORT_STAGE_BEGIN(name, stage) int portStage_##name = PortStageEnter(stage)
#define PORT_STAGE_END(name) PortStageLeave(portStage_##name)
#define PORT_COUNT(count) PortStageCount(count)

#else

#define PORT_STAGE(stage, statement) statement
#define PORT_STAGE_BEGIN(name, stage)
#define PORT_STAGE_END(name)
#define PORT_COUNT(count)

#endif

#endif
