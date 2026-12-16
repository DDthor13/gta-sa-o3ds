#ifndef GTASA_3DS_PERSISTENCE_H
#define GTASA_3DS_PERSISTENCE_H

#include "paths_public_3ds.h"

bool PortPersistReplace(const char *temporary, const char *target, bool writeThrough);
bool PortPersistRecover(const char *target);

#endif
