#ifndef GTASA_3DS_DRAW_PASSES_H
#define GTASA_3DS_DRAW_PASSES_H

// Individual frame draw passes toggleable at runtime:
// - for the GPU cost session; all on at start
// - the draw step names them, in this order
enum PortDrawPass {
    // The LOD entity loop of RenderEverythingBarRoads
    PORT_PASS_FAR,
    // The sorted and fading lists: vehicles, fading models
    PORT_PASS_ALPHA,
    // CPlantMgr::Render
    PORT_PASS_GRASS,
    // RenderEffects: coronas, particles, clouds, lights
    PORT_PASS_EFFECTS,
    // The TEV fog stage of world draws
    PORT_PASS_FOG,
    // Fog ramp unit 1; off only with the stage
    PORT_PASS_FOG_UNIT,
    // World draws' blending; the alpha test stays
    PORT_PASS_BLEND,
    PORT_PASSES
};

bool PortDrawPassOn(int pass);
void PortDrawPassSet(int pass, bool on);

#endif
