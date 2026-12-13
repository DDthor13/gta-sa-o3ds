#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

void PortDiagEvent(const char *event, const char *detail = NULL);
void PortDiagFailure(const char *operation, const char *path, int error);
// Writes a single event line immediately and syncs it from any thread.
// - flushes waiting buffered lines first without screen output or deduplication
void PortDiagEventNow(const char *event, const char *detail);
// Returns true while the current thread holds the diagnostics lock.
bool PortDiagHeldHere();
// Periodic report: buffered, one synced append per 10 s
// - events and failures stay immediate and carry it
void PortDiagReport(const char *event, const char *detail);
// Opens and truncates the 2 MiB measurement log for a scripted run.
// - never rotated; records script, player-control, snap, and exit lines
// - writes start-up build and grant headers plus the enabled KEY=0|1 families line
void PortDiagMeasureBegin(const char *families);
// Buffers scripted run event lines into the worker report queue.
// - handed to the log worker during the per-frame poll
// - failures and final shutdown lines flush buffered lines synchronously first
void PortDiagScriptLines(bool on);
// Once a frame: hands waiting lines to a free worker
void PortDiagPoll();

#endif
