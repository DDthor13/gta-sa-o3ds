#ifndef GTASA_3DS_REGISTRY_H
#define GTASA_3DS_REGISTRY_H

#include <windows.h>

#include "Game/Core/dma.h"

// Read and write persisted settings keys stored in settings.ini.
LONG ReadRegistryValue(const char *name, void *data, DWORD *type, DWORD size);
bool ReadRegistryNumber(const char *name, int32 *value);
LONG WriteRegistryString(const char *name, const char *value);

#endif
