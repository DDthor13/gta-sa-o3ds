// MatFX passes of world atomics (task-6.24)
// - env map and dual passes are not drawn
// - their base pass draws on the native node
// - the first material of each is logged
#include <rwcore.h>
#include <rpworld.h>
#include <rpmatfx.h>

#include <stdio.h>

#include "diagnostics_3ds.h"
#include "pipeline_3ds.h"

namespace {

bool envLogged;
bool dualLogged;

void Log(const char *pass, RpMaterial *material)
{
    RwTexture *texture = RpMaterialGetTexture(material);
    char detail[96];
    snprintf(detail, sizeof(detail), "matfx %s pass skipped: %s", pass, texture ? RwTextureGetName(texture) : "-");
    PortDiagEvent("renderer", detail);
}

RpMaterial *NoteMaterial(RpMaterial *material, void *)
{
    switch (RpMatFXMaterialGetEffects(material)) {
    case rpMATFXEFFECTENVMAP:
    case rpMATFXEFFECTBUMPENVMAP:
        if (!envLogged) {
            envLogged = true;
            Log("env map", material);
        }
        break;
    case rpMATFXEFFECTDUAL:
    case rpMATFXEFFECTDUALUVTRANSFORM:
        if (!dualLogged) {
            dualLogged = true;
            Log("dual", material);
        }
        break;
    default:
        break;
    }
    return material;
}

}  // namespace

void PortMatFXSkipped(RpAtomic *atomic)
{
    if (envLogged && dualLogged)
        return;
    if (!RpMatFXAtomicQueryEffects(atomic))
        return;
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (geometry)
        RpGeometryForAllMaterials(geometry, NoteMaterial, NULL);
}
