// Vehicle pipeline environment-map and specular state for the native node:
// - PC's pipeline: port/linux/renderer/pipes
// - its meshes draw through the native node
// - base colour: the callback's paint colour swap
// - env map: texture unit 2, one TEV stage
// - specular: added to the vertex colour
#include <rwcore.h>
#include <rpworld.h>
#include <string.h>
#include "render_3ds.h"
#include "vehicle_pipe_3ds.h"
#include "renderer/glue/custompipes.h"
namespace {
// Active vehicle render pass state read at each draw.
PortRenderPass pass;

void Update()
{
    PortRenderSetPass(pass.envTexture || pass.specular ? &pass : NULL);
}
}  // namespace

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
    // Scale environment map intensity by vertex diffuse when diffuseWeight is positive.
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

void PortVehiclePipeSetMeshPass(bool *ioPassActive, RwTexture *envTexture, RwBool fromTexCoords1, const RwReal *u,
                                const RwReal *v, const RwReal *w, RwReal coefficient, RwReal blend, bool specular,
                                const RwV3d *specToLight, const float specColor[3], RwReal specPower)
{
    RwTexture *validEnv = (envTexture && RwTextureGetRaster(envTexture)) ? envTexture : NULL;
    pass.envTexture = validEnv;
    pass.diffuseEnv = false;
    if (validEnv) {
        pass.envNormal = !fromTexCoords1;
        memcpy(pass.envU, u, sizeof(pass.envU));
        memcpy(pass.envV, v, sizeof(pass.envV));
        memcpy(pass.envW, w, sizeof(pass.envW));
        pass.coefficient = coefficient;
        pass.blend = blend;
    }
    pass.specular = specular;
    if (specular) {
        pass.specularToLight = *specToLight;
        pass.specularColor[0] = specColor[0];
        pass.specularColor[1] = specColor[1];
        pass.specularColor[2] = specColor[2];
        pass.specularPower = specPower;
    }
    // Notify renderer only when entering or leaving an active pass across meshes.
    const bool wantActive = (validEnv != NULL) || specular;
    if (wantActive != *ioPassActive) {
        *ioPassActive = wantActive;
        PortRenderSetPass(wantActive ? &pass : NULL);
    }
}

void PortVehiclePipeClearPass(bool *ioPassActive)
{
    pass.envTexture = NULL;
    pass.diffuseEnv = false;
    pass.specular = false;
    if (*ioPassActive) {
        *ioPassActive = false;
        PortRenderSetPass(NULL);
    }
}
