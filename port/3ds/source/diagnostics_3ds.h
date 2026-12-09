#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);
// Periodic report: buffered, one synced append per 10 s
// - events and failures stay immediate and carry it
void PortDiagReport(const char *event, const char *detail);

#endif
