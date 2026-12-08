// Windowed mode's persistent setting and environment override.
#include "platform.h"

#include <stdlib.h>

bool PortWindowedMode()
{
    if (getenv("GTASA_PORT_WINDOWED"))
        return true;
#if defined(__APPLE__)
    int windowed = 0;
    return PortSettingsGetInt("GTA:San Andreas", "Windowed", &windowed) && windowed != 0;
#else
    return false;
#endif
}
