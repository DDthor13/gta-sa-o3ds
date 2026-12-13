#ifndef GTASA_3DS_FIRE_BUDGET_H
#define GTASA_3DS_FIRE_BUDGET_H

#include <stddef.h>

const int PORT_3DS_MAX_FIRE_POINT_LIGHTS = 6;
const float PORT_3DS_FIRE_LIGHT_DEDUP_DIST_SQR = 16.0f;
const float PORT_3DS_FIRE_LIGHT_MAX_DIST_SQR = 625.0f;

// Tracks accepted fire point light positions within one frame up to the cap.
struct PortFireLightBudget {
    int count;
    float x[PORT_3DS_MAX_FIRE_POINT_LIGHTS];
    float y[PORT_3DS_MAX_FIRE_POINT_LIGHTS];
    float z[PORT_3DS_MAX_FIRE_POINT_LIGHTS];
};

// Resets the per-frame fire point light budget counter to zero.
inline void PortFireLightBudgetReset(PortFireLightBudget *budget)
{
    if (budget)
        budget->count = 0;
}

// Claims a point light slot unless the cap is reached or another lies nearby.
inline bool PortFireLightBudgetTake(PortFireLightBudget *budget, float x, float y, float z)
{
    if (!budget || budget->count >= PORT_3DS_MAX_FIRE_POINT_LIGHTS)
        return false;
    if (budget->count < 0)
        budget->count = 0;

    for (int i = 0; i < budget->count; i++)
    {
        float dx = x - budget->x[i];
        float dy = y - budget->y[i];
        float dz = z - budget->z[i];
        if ((dx * dx + dy * dy + dz * dz) < PORT_3DS_FIRE_LIGHT_DEDUP_DIST_SQR)
            return false;
    }

    budget->x[budget->count] = x;
    budget->y[budget->count] = y;
    budget->z[budget->count] = z;
    budget->count++;
    return true;
}

// Returns true when an object model index corresponds to burnable grass or shacks.
inline bool PortFireObjectCanBurn(int modelIndex, int grassPlantModel, int grassHouseModel)
{
    return modelIndex == grassPlantModel || modelIndex == grassHouseModel;
}

#endif
