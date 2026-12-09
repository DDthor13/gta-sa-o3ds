// The car pipeline's renderer terms (task-6.3)
// - PC's pipeline: port/linux/renderer/pipes
// - its meshes draw through the native node
// - base colour: the callback's paint colour swap
// - env map and specular passes are not drawn
#include <rwcore.h>
#include <rpworld.h>

#include "diagnostics_3ds.h"
#include "renderer/glue/custompipes.h"

namespace {

unsigned envMapsSkipped;
unsigned speculars;

}  // namespace

// Needs a third texture coordinate and TEV stage
void PortPipeSetEnvMap(RwTexture *, RwBool, const RwReal *, const RwReal *, const RwReal *, RwReal, RwReal, RwReal)
{
    if (!envMapsSkipped++)
        PortDiagEvent("renderer", "vehicle env map passes skipped");
}

void PortPipeResetEnvMap()
{
}

// Needs a specular light term in the shader
void PortPipeSetSpecular(const RwV3d *, const RwRGBAReal *, RwReal, RwReal, RwReal, RwReal)
{
    if (!speculars++)
        PortDiagEvent("renderer", "vehicle specular passes skipped");
}

void PortPipeResetSpecular()
{
}
