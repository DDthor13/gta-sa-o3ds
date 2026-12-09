#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);
// Periodic report: buffered, one synced append per 10 s
// - events and failures stay immediate and carry it
void PortDiagReport(const char *event, const char *detail);
// task-8.19: a scripted run's measurement file
// - truncated here, never rotated, capped at 2 MiB
// - receives script, player-control, snap and exit lines
// - task-8.21: starts with the build and grant lines of
//   the start-up and a measure line: families, KEY=0|1
void PortDiagMeasureBegin(const char *families);

#endif
