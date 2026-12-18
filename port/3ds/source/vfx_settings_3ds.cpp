// Runtime visual effects toggle state and lookup names.
#include "vfx_settings_3ds.h"

#include "wide_aa_3ds.h"

#include <stddef.h>

namespace {

bool vfxEnabled[PORT_VFX_COUNT] = {
    true, true, true, false, true, false, true, true,
};

const char *const vfxNames[PORT_VFX_COUNT] = {
    "bloom", "shadow", "fraglight", "stencil", "matfx", "hqtex", "gpuskin", "shadows",
};

int top2dMode = PORT_TOP_2D_NORMAL;
bool stereoActive;

}  // namespace

void PortVfxSetStereoActive(bool active) { stereoActive = active; }

bool PortVfxGetBloom() { return vfxEnabled[PORT_VFX_BLOOM] && !stereoActive; }
void PortVfxSetBloom(bool enabled) { vfxEnabled[PORT_VFX_BLOOM] = enabled; }

bool PortVfxGetRealTimeShadow() { return vfxEnabled[PORT_VFX_SHADOWS] && vfxEnabled[PORT_VFX_REALTIME_SHADOW]; }
void PortVfxSetRealTimeShadow(bool enabled) { vfxEnabled[PORT_VFX_REALTIME_SHADOW] = enabled; }

bool PortVfxGetFragLighting() { return vfxEnabled[PORT_VFX_FRAG_LIGHTING]; }
void PortVfxSetFragLighting(bool enabled) { vfxEnabled[PORT_VFX_FRAG_LIGHTING] = enabled; }

bool PortVfxGetStencilShadows() { return vfxEnabled[PORT_VFX_SHADOWS] && vfxEnabled[PORT_VFX_STENCIL_SHADOWS]; }
void PortVfxSetStencilShadows(bool enabled) { vfxEnabled[PORT_VFX_STENCIL_SHADOWS] = enabled; }

bool PortVfxGetMatFxEnv() { return vfxEnabled[PORT_VFX_MATFX_ENV]; }
void PortVfxSetMatFxEnv(bool enabled) { vfxEnabled[PORT_VFX_MATFX_ENV] = enabled; }

bool PortVfxGetHqTextures() { return vfxEnabled[PORT_VFX_HQ_TEXTURES]; }
void PortVfxSetHqTextures(bool enabled) { vfxEnabled[PORT_VFX_HQ_TEXTURES] = enabled; }

bool PortVfxGetGpuSkinning() { return vfxEnabled[PORT_VFX_GPU_SKINNING]; }
void PortVfxSetGpuSkinning(bool enabled) { vfxEnabled[PORT_VFX_GPU_SKINNING] = enabled; }

bool PortVfxGetShadows() { return vfxEnabled[PORT_VFX_SHADOWS]; }
void PortVfxSetShadows(bool enabled) { vfxEnabled[PORT_VFX_SHADOWS] = enabled; }

int PortVfxGetTop2DMode() { return top2dMode; }
void PortVfxSetTop2DMode(int mode) { top2dMode = PortTop2DSanitizeMode(mode); }

bool PortVfxGetById(int id)
{
    return id >= 0 && id < PORT_VFX_COUNT ? vfxEnabled[id] : false;
}

void PortVfxSetById(int id, bool enabled)
{
    if (id >= 0 && id < PORT_VFX_COUNT)
        vfxEnabled[id] = enabled;
}

const char *PortVfxName(int id)
{
    return id >= 0 && id < PORT_VFX_COUNT ? vfxNames[id] : NULL;
}
