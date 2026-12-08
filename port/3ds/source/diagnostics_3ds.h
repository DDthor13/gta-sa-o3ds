#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);

#endif
