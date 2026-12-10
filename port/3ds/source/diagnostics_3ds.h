#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);
// task-8.60: an event line written at once, any thread
// - as a failure: after the waiting lines, synced
// - no screen line and no repeat check
void PortDiagEventNow(const char *event, const char *detail);
// task-8.60: true while this thread runs the log's code
// - the log's own opens happen under its lock
bool PortDiagHeldHere();
// Periodic report: buffered, one synced append per 10 s
// - events and failures stay immediate and carry it
void PortDiagReport(const char *event, const char *detail);
// task-8.19: a scripted run's measurement file
// - truncated here, never rotated, capped at 2 MiB
// - receives script, player-control, snap and exit lines
// - task-8.21: starts with the build and grant lines of
//   the start-up and a measure line: families, KEY=0|1
void PortDiagMeasureBegin(const char *families);
// task-8.58: a running script's event lines join the reports
// - handed to the log's worker at the frame's poll
// - failures and the last lines stay synchronous and
//   write what waits first
void PortDiagScriptLines(bool on);
// Once a frame: hands waiting lines to a free worker
void PortDiagPoll();

#endif
