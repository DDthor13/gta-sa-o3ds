#ifndef GTASA_3DS_DIAG_HOOKS_H
#define GTASA_3DS_DIAG_HOOKS_H

#include <stddef.h>

// Record diagnostic lifecycle events and file failures from shared game code.
void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);

#endif
