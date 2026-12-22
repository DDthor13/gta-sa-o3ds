#include "touch_sticks_3ds.h"

#include <math.h>

namespace {

int RoundToInt(float value)
{
    return (int)floorf(value + 0.5f);
}

}  // namespace

PortTouchStick PortTouchStickAt(int x, int y)
{
    if (y < PORT_TOUCH_STICK_TOP || y >= 240 || x < 0 || x >= 320)
        return PORT_TOUCH_STICK_NONE;
    if (x < PORT_TOUCH_STICK_ZONE_WIDTH)
        return PORT_TOUCH_STICK_LEFT;
    if (x >= 320 - PORT_TOUCH_STICK_ZONE_WIDTH)
        return PORT_TOUCH_STICK_RIGHT;
    return PORT_TOUCH_STICK_NONE;
}

int PortTouchStickCenterX(PortTouchStick stick)
{
    return stick == PORT_TOUCH_STICK_RIGHT ? PORT_TOUCH_STICK_RIGHT_CENTER_X : PORT_TOUCH_STICK_LEFT_CENTER_X;
}

void PortTouchStickKnob(PortTouchStick stick, int x, int y, int *outDx, int *outDy)
{
    *outDx = 0;
    *outDy = 0;
    if (stick == PORT_TOUCH_STICK_NONE)
        return;
    const float dx = (float)(x - PortTouchStickCenterX(stick));
    const float dy = (float)(y - PORT_TOUCH_STICK_CENTER_Y);
    const float length = sqrtf(dx * dx + dy * dy);
    const float scale = length > (float)PORT_TOUCH_STICK_TRAVEL ? (float)PORT_TOUCH_STICK_TRAVEL / length : 1.0f;
    *outDx = RoundToInt(dx * scale);
    *outDy = RoundToInt(dy * scale);
}

void PortTouchStickVector(PortTouchStick stick, int x, int y, int *outX, int *outY)
{
    *outX = 0;
    *outY = 0;
    if (stick == PORT_TOUCH_STICK_NONE)
        return;
    const float dx = (float)(x - PortTouchStickCenterX(stick));
    const float dy = (float)(y - PORT_TOUCH_STICK_CENTER_Y);
    const float length = sqrtf(dx * dx + dy * dy);
    const float dead = (float)PORT_TOUCH_STICK_DEAD_CENTER;
    if (length <= dead)
        return;
    float deflection = (length - dead) / ((float)PORT_TOUCH_STICK_TRAVEL - dead);
    if (deflection > 1.0f)
        deflection = 1.0f;
    const float scale = deflection * (float)PORT_TOUCH_STICK_RAW_MAX / length;
    *outX = RoundToInt(dx * scale);
    *outY = RoundToInt(-dy * scale);
}

void PortTouchStickMerge(int touchX, int touchY, int *ioX, int *ioY)
{
    if (touchX * touchX + touchY * touchY <= *ioX * *ioX + *ioY * *ioY)
        return;
    *ioX = touchX;
    *ioY = touchY;
}
