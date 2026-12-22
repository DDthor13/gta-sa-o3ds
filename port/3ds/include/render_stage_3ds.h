#ifndef GTASA_3DS_RENDER_STAGE_H
#define GTASA_3DS_RENDER_STAGE_H

// Exclusive render time per stage on the main thread.
// - nested stages subtract their elapsed time from the enclosing stage
// - measured from frame begin to present; unattributed time is PORT_RENDER_OTHER
enum PortRenderStage {
    PORT_RENDER_OTHER,
    // Sky polygons, clouds, horizon, moving fog, volumetric clouds
    PORT_RENDER_SKY,
    // Roads and other entity lists, before the first entity
    PORT_RENDER_LISTS,
    // Entity lists by the class of the entity drawn
    // - its pipeline nodes and draws included
    // - the list loop goes to the last class
    // - a driver returns to its vehicle's stage
    // - sorted alpha list: vehicles and characters only, and back
    PORT_RENDER_DETAIL,
    PORT_RENDER_FAR,
    PORT_RENDER_VEHICLES,
    PORT_RENDER_CHARACTERS,
    // CPU skinning of one atomic, its flush included
    PORT_RENDER_SKIN,
    // Sorted and fading lists, weapon peds, draw-last objects
    // - and the first-person vehicle; not their vehicles and characters
    PORT_RENDER_ALPHA,
    PORT_RENDER_WATER,
    // Static, stored and stencil shadows
    PORT_RENDER_SHADOWS,
    // CPlantMgr::Render
    PORT_RENDER_GRASS,
    // Corona reflections, coronas, sun reflection
    PORT_RENDER_CORONAS,
    // g_fx.Render, the particle systems
    PORT_RENDER_PARTICLES,
    // Other effects: breakables, birds, skid marks, glass, rain, lights
    PORT_RENDER_EFFECTS,
    // CPostEffects::Render, the colour filter, motion blur
    PORT_RENDER_POST,
    // 2D: HUD, messages, menu, fade, credits
    PORT_RENDER_HUD,
    // CHud::DrawRadar
    PORT_RENDER_RADAR,
    // RenderFontBuffer: the text printed this frame
    PORT_RENDER_TEXT,
    // DoRWStuffEndOfFrame up to the present
    PORT_RENDER_END,
    // 2D stages reported on their own diagnostic log line.
    // Im2D submission in the port, inside any stage
    PORT_RENDER_IM2D,
    // CHud::Draw parts
    PORT_RENDER_HUD_CROSS,
    PORT_RENDER_HUD_INFO,
    PORT_RENDER_HUD_WANTED,
    PORT_RENDER_HUD_VEHICLE,
    PORT_RENDER_HUD_TIMERS,
    // 3D markers, script text and menus
    PORT_RENDER_HUD_SCRIPT,
    // Help text and subtitles
    PORT_RENDER_HUD_HELP,
    // Odd job, passed, failed, busted, wasted
    PORT_RENDER_HUD_BIG,
    // Render2dStuff around CHud::Draw: replay, pickups, radio, messages
    PORT_RENDER_MESSAGES,
    // CHud::DrawAfterFade and its messages
    PORT_RENDER_AFTER_FADE,
    // Frame stages reported on their own diagnostic log line.
    // Device frame begin: buffer release, queue wait, state reset, clear
    PORT_RENDER_FRAME_BEGIN,
    // Promotion of hot game textures to VRAM at frame begin
    PORT_RENDER_VRAM_TEXTURES,
    // Real-time shadow targets, once their first clear opened the frame
    PORT_RENDER_RT_SHADOWS,
    // Mirror pass, main camera clear and begin, default render state
    PORT_RENDER_SETUP,
    // Dispatch of skinning jobs to the second core
    PORT_RENDER_SKIN_QUEUE,
    // Command list tails between passes and the stereo replay
    PORT_RENDER_PART_TAIL,
    // Bottom screen interface outside its Im2D submissions
    PORT_RENDER_BOTTOM,
    PORT_RENDER_STAGES
};

#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_RENDER_STAGES)

// Switch to stage; returns the stage to leave to
// - -1 outside the render part of a frame
int PortRenderStageEnter(int stage);
void PortRenderStageLeave(int previous);
// Returns the active render stage, resolving Im2D back to its caller.
int PortRenderStageCurrent();
// Names the stage that unscoped render time goes to from here on
// - a frame that opens later begins in it
// - call outside every stage scope; PORT_RENDER_OTHER ends it
void PortRenderStageBase(int stage);

class PortRenderStageScope {
public:
    explicit PortRenderStageScope(int stage) : previous(PortRenderStageEnter(stage)) {}
    ~PortRenderStageScope() { PortRenderStageLeave(previous); }

private:
    int previous;
    PortRenderStageScope(const PortRenderStageScope &);
    PortRenderStageScope &operator=(const PortRenderStageScope &);
};

// Runs one statement inside a stage
#define PORT_RENDER(stage, statement)                                                                                   \
    do {                                                                                                               \
        PortRenderStageScope portRenderScope(stage);                                                                    \
        statement;                                                                                                     \
    } while (0)
// A stage up to the matching end; name is function-local
#define PORT_RENDER_BEGIN(name, stage) int portRender_##name = PortRenderStageEnter(stage)
#define PORT_RENDER_END(name) PortRenderStageLeave(portRender_##name)
#define PORT_RENDER_BASE(stage) PortRenderStageBase(stage)

#else

#define PORT_RENDER(stage, statement) statement
#define PORT_RENDER_BEGIN(name, stage)
#define PORT_RENDER_END(name)
#define PORT_RENDER_BASE(stage)

#endif

#endif
