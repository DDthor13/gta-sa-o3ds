// written by tools/windowsrender.py (#4688): the renderer sets the Windows exes link (PC's D3D9 driver and
// RWMBR's, render_sets_x86.asm's and render_sets_x64.asm's tables), and the choice of one, which osw.cpp's
// device selection makes before RenderWare starts
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// the data of a renamed class that both sets use (render-sets.txt's shared): one copy, the D3D9 set's, which
// the plain name and RWMBR's (whose units leave it out) are then
#if defined(_M_IX86)
#pragma comment(linker, "/alternatename:?m_fDNBalanceParam@CCustomBuildingDNPipeline@@0MA=?m_fDNBalanceParam@d3d9_CCustomBuildingDNPipeline@@0MA")
#pragma comment(linker, "/alternatename:?m_fDNBalanceParam@mbr_CCustomBuildingDNPipeline@@0MA=?m_fDNBalanceParam@d3d9_CCustomBuildingDNPipeline@@0MA")
#pragma comment(linker, "/alternatename:?m_EnvMapLightingMult@CCustomCarEnvMapPipeline@@2MA=?m_EnvMapLightingMult@d3d9_CCustomCarEnvMapPipeline@@2MA")
#pragma comment(linker, "/alternatename:?m_EnvMapLightingMult@mbr_CCustomCarEnvMapPipeline@@2MA=?m_EnvMapLightingMult@d3d9_CCustomCarEnvMapPipeline@@2MA")
#else
#pragma comment(linker, "/alternatename:?m_fDNBalanceParam@CCustomBuildingDNPipeline@@0MA=?m_fDNBalanceParam@d3d9_CCustomBuildingDNPipeline@@0MA")
#pragma comment(linker, "/alternatename:?m_fDNBalanceParam@mbr_CCustomBuildingDNPipeline@@0MA=?m_fDNBalanceParam@d3d9_CCustomBuildingDNPipeline@@0MA")
#pragma comment(linker, "/alternatename:?m_EnvMapLightingMult@CCustomCarEnvMapPipeline@@2MA=?m_EnvMapLightingMult@d3d9_CCustomCarEnvMapPipeline@@2MA")
#pragma comment(linker, "/alternatename:?m_EnvMapLightingMult@mbr_CCustomCarEnvMapPipeline@@2MA=?m_EnvMapLightingMult@d3d9_CCustomCarEnvMapPipeline@@2MA")
#endif

enum { SLOTS = 147 };
extern "C" void *PortRenderSetSlots[SLOTS];
extern "C" void *const PortRenderSet_d3d9[SLOTS];
extern "C" void *const PortRenderSet_mbr[SLOTS];
bool RQSelectBackend(const char *name);
bool RQBackendWantsVulkanWindow();
void PortWindowUseVulkan(bool vulkan);
const char *PortRendererFailure();

namespace {
struct Renderer
{
    const char *name;  // osw.cpp's (its rendererOptions)
    void *const *row;
    const char *backend;  // the render queue's, for RWMBR's
};
const Renderer renderers[] = {
    {"d3d9", PortRenderSet_d3d9, NULL},
    {"opengl", PortRenderSet_mbr, "gles2"},
    {"vulkan", PortRenderSet_mbr, "vulkan"},
};
const Renderer *selected;

const Renderer *Find(const char *name)
{
    for (unsigned i = 0; i < sizeof(renderers) / sizeof(renderers[0]); i++)
        if (name && strcmp(renderers[i].name, name) == 0)
            return &renderers[i];
    return NULL;
}
}  // namespace

// whether this exe has the renderer osw.cpp names (d3d9, opengl, vulkan)
extern "C" int PortRenderSetLinked(const char *name) { return Find(name) != NULL; }

// before RwEngineInit: the renderer's set is the one RenderWare's device and the game's D3D9 calls go to
extern "C" int PortRenderSetSelect(const char *name)
{
    // a window program's stderr goes nowhere: $GTASA_PORT_LOG names a file for the renderers' traces
    static bool logOpened;
    if (!logOpened && getenv("GTASA_PORT_LOG")) {
        logOpened = true;
        freopen(getenv("GTASA_PORT_LOG"), "a", stderr);
        setvbuf(stderr, NULL, _IONBF, 0);
    }
    const Renderer *renderer = Find(name);
    if (!renderer)
        return 0;
    if (renderer->backend && !RQSelectBackend(renderer->backend))
        return 0;
    // the window layer's full-screen window is Vulkan's or GL's (window_win32.cpp's CoverMonitor, #4766)
    if (renderer->backend)
        PortWindowUseVulkan(RQBackendWantsVulkanWindow());
    memcpy(PortRenderSetSlots, renderer->row, sizeof(PortRenderSetSlots));
    selected = renderer;
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: %s (147 functions dispatched)\n", name);
    return 1;
}

extern "C" const char *PortRenderSetSelected() { return selected ? selected->name : "d3d9"; }

// why RWMBR's renderer didn't start (glue/rwmbr_os.cpp's, #4745), for osw.cpp's note in the dialog; D3D9 says nothing
extern "C" const char *PortRenderSetFailure()
{
    return selected && selected->backend ? PortRendererFailure() : "";
}
