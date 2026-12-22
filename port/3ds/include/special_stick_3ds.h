#ifndef GTASA_3DS_SPECIAL_STICK_H
#define GTASA_3DS_SPECIAL_STICK_H

#include <stdint.h>

// Separate horizontal look from vertical special controls to prevent diagonal stick bleed.
inline void Port3dsFilterSpecialVehicleStick(int rightX, int rightY, int *outCameraX, int *outSpecialY, int *outYawX)
{
    int cameraX = 0;
    int specialY = 0;
    int yawX = 0;
    int ax = rightX < 0 ? -rightX : rightX;
    int ay = rightY < 0 ? -rightY : rightY;

    if (ax != 0 || ay != 0)
    {
        // Deliberate horizontal look (> 1.5x vertical) wins
        if (ax * 2 > ay * 3)
        {
            cameraX = rightX;
            yawX = rightX;
        }
        else
        {
            specialY = rightY;
        }
    }

    if (outCameraX)
        *outCameraX = cameraX;
    if (outSpecialY)
        *outSpecialY = specialY;
    if (outYawX)
        *outYawX = yawX;
}

inline int Port3dsSpecialVehicleCameraX(int rightX, int rightY)
{
    int cameraX = 0;
    Port3dsFilterSpecialVehicleStick(rightX, rightY, &cameraX, 0, 0);
    return cameraX;
}

inline int Port3dsSpecialVehicleUpDown(int rightX, int rightY)
{
    int specialY = 0;
    Port3dsFilterSpecialVehicleStick(rightX, rightY, 0, &specialY, 0);
    return specialY;
}

inline int Port3dsSpecialVehicleYawX(int rightX, int rightY)
{
    int yawX = 0;
    Port3dsFilterSpecialVehicleStick(rightX, rightY, 0, 0, &yawX);
    return yawX;
}

// Scale a continuous [-128, 128] stick axis smoothly into camera look output range.
int16_t Port3dsScaleLookAxis(int16_t stick, int16_t maxOutput);
// Store and query the camera rotation scale of each axis, set from the stick driving it.
void Port3dsSetCameraSensitivity(int horizontalPct, int verticalPct);
float Port3dsCameraScaleForPercent(int pct);
float Port3dsCameraScaleX();
float Port3dsCameraScaleY();
float Port3dsScaleCameraSpeedCap(float baseCap, float scale);

#endif
