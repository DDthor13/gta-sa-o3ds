#ifndef GTASA_3DS_DIAGNOSTICS_H
#define GTASA_3DS_DIAGNOSTICS_H

#include <stddef.h>

#include "diag_hooks_3ds.h"

// Writes and syncs one event line on the caller, for probes that may not return.
// - writes waiting buffered lines first, without screen output or deduplication
// - never for play: it can wait two seconds for the log worker
void PortDiagEventNow(const char *event, const char *detail);
// Returns true while the current thread holds the diagnostics lock.
bool PortDiagHeldHere();
// Periodic statistics line, buffered and appended by the log worker every 10 s.
#ifdef GTASA_3DS_RUN_REPORTS
void PortDiagReport(const char *event, const char *detail);
#else
inline void PortDiagReport(const char *, const char *) {}
#endif
// Writes and syncs all buffered lines on the caller before an exit without an exit event.
// - gives up after two seconds when the worker does not release the log
void PortDiagFlush();
// Opens and truncates the 2 MiB measurement log for a scripted run.
// - never rotated; records script, player-control, snap, and exit lines
// - writes start-up build and grant headers plus the enabled KEY=0|1 families line
void PortDiagMeasureBegin(const char *families);
// Buffers scripted run event lines into the worker report queue.
// - handed to the log worker during the per-frame poll
// - final shutdown lines flush buffered lines synchronously first
void PortDiagScriptLines(bool on);
// Once a frame: hands waiting lines to a free worker
void PortDiagPoll();

#endif
