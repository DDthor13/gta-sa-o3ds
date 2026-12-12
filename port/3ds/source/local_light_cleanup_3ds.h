#ifndef GTASA_LOCAL_LIGHT_CLEANUP_3DS_H
#define GTASA_LOCAL_LIGHT_CLEANUP_3DS_H

#include <rpworld.h>

// task-6.19: unlink sector ties before destroying either object
inline void PortDestroyLocalLight(RpLight *light, RwFrame *frame)
{
    if (!light) {
        if (frame)
            RwFrameDestroy(frame);
        return;
    }
    RpWorld *world = RpLightGetWorld(light);
    if (world)
        RpWorldRemoveLight(world, light);
    RpLightDestroy(light);
    if (frame)
        RwFrameDestroy(frame);
}

#endif
