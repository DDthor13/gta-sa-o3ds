// The car pipeline's renderer terms (task-6.3)
// - PC's pipeline: port/linux/renderer/pipes
// - its meshes draw through the native node
// - base colour: the callback's paint colour swap
// task-6.24: env maps and specular, one draw
// - env map: texture unit 2, one TEV stage
// - specular: added to the vertex colour
#include <rwcore.h>
#include <rpworld.h>
#include <string.h>
#include "render_3ds.h"
#include "renderer/glue/custompipes.h"
namespace {
// task-6.24: superseded
// unsigned envMapsSkipped;
// unsigned speculars;
// task-6.96: the renderer reads it at each draw
PortRenderPass pass;

void Update()
{
    PortRenderSetPass(pass.envTexture || pass.specular ? &pass : NULL);
}
}  // namespace
// task-6.24: superseded
// // Needs a third texture coordinate and TEV stage
// void PortPipeSetEnvMap(RwTexture *, RwBool, const RwReal *, const RwReal *, const RwReal *, RwReal, RwReal, RwReal)
// {
//     if (!envMapsSkipped++)
//         PortDiagEvent("renderer", "vehicle env map passes skipped");
// }
// void PortPipeResetEnvMap() {}
// // Needs a specular light term in the shader
// void PortPipeSetSpecular(const RwV3d *, const RwRGBAReal *, RwReal, RwReal, RwReal, RwReal)
// {
//     if (!speculars++)
//         PortDiagEvent("renderer", "vehicle specular passes skipped");
// }
// void PortPipeResetSpecular() {}

// D3D9 texture stage 1 of the next mesh
// - the last call wins, as on PC
// - diffuseWeight: the car pipeline passes 0
void PortPipeSetEnvMap(RwTexture *texture, RwBool fromTexCoords1, const RwReal *u, const RwReal *v, const RwReal *w,
                       RwReal coefficient, RwReal diffuseWeight, RwReal blend)
{
    pass.envTexture = texture && RwTextureGetRaster(texture) ? texture : NULL;
    pass.envNormal = !fromTexCoords1;
    memcpy(pass.envU, u, sizeof(pass.envU));
    memcpy(pass.envV, v, sizeof(pass.envV));
    memcpy(pass.envW, w, sizeof(pass.envW));
    pass.coefficient = coefficient;
    pass.blend = blend;
    // task-61: support diffuse-scaled env map passes
    pass.diffuseEnv = diffuseWeight > 0.0f;
    Update();
}

void PortPipeResetEnvMap()
{
    pass.envTexture = NULL;
    pass.diffuseEnv = false;
    Update();
}

// One more directional light, D3D9 specular
// - light ambient and diffuse: 0 on this path
void PortPipeSetSpecular(const RwV3d *direction, const RwRGBAReal *lightSpecular, RwReal materialSpecular,
                         RwReal power, RwReal, RwReal)
{
    pass.specular = true;
    pass.specularToLight.x = -direction->x;
    pass.specularToLight.y = -direction->y;
    pass.specularToLight.z = -direction->z;
    pass.specularColor[0] = lightSpecular->red * materialSpecular;
    pass.specularColor[1] = lightSpecular->green * materialSpecular;
    pass.specularColor[2] = lightSpecular->blue * materialSpecular;
    pass.specularPower = power;
    Update();
}

void PortPipeResetSpecular()
{
    pass.specular = false;
    Update();
}
