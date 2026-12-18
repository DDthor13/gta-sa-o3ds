#ifndef GTASA_3DS_VFX_SETTINGS_H
#define GTASA_3DS_VFX_SETTINGS_H

// Runtime toggles for optional 3DS visual effects.
enum PortVfxEffect {
    PORT_VFX_BLOOM,
    PORT_VFX_REALTIME_SHADOW,
    PORT_VFX_FRAG_LIGHTING,
    PORT_VFX_STENCIL_SHADOWS,
    PORT_VFX_MATFX_ENV,
    PORT_VFX_HQ_TEXTURES,
    // Enable hardware four-weight GPU vertex-shader skinning for meshes.
    PORT_VFX_GPU_SKINNING,
    // Master toggle controlling all cast world, player, and stencil shadows.
    PORT_VFX_SHADOWS,
    PORT_VFX_COUNT,
};

bool PortVfxGetBloom();
void PortVfxSetBloom(bool enabled);
bool PortVfxGetRealTimeShadow();
void PortVfxSetRealTimeShadow(bool enabled);
bool PortVfxGetFragLighting();
void PortVfxSetFragLighting(bool enabled);
bool PortVfxGetStencilShadows();
void PortVfxSetStencilShadows(bool enabled);
bool PortVfxGetMatFxEnv();
void PortVfxSetMatFxEnv(bool enabled);
bool PortVfxGetHqTextures();
void PortVfxSetHqTextures(bool enabled);
bool PortVfxGetGpuSkinning();
void PortVfxSetGpuSkinning(bool enabled);
bool PortVfxGetShadows();
void PortVfxSetShadows(bool enabled);

// Top-screen 2D output super-resolution mode (0 = 400x240, 1 = 2x AA, 2 = 800x240 wide).
int PortVfxGetTop2DMode();
void PortVfxSetTop2DMode(int mode);

bool PortVfxGetById(int id);
void PortVfxSetById(int id, bool enabled);
const char *PortVfxName(int id);

#endif
