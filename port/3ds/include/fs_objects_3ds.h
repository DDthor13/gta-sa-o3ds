#ifndef GTASA_3DS_FS_OBJECTS_H
#define GTASA_3DS_FS_OBJECTS_H

#include <3ds.h>

// Tracks open filesystem handles across all threads via FS wrapper hooks in counters builds:
// - records active file and directory handles along with each path's final component
enum PortFsKind { PORT_FS_FILE, PORT_FS_DIRECTORY, PORT_FS_KINDS };

#ifdef GTASA_3DS_COUNTERS
// After an open that succeeded
void PortFsOpened(int kind, Handle handle, const FS_Path &path);
// Before the close: the handle is reused after it
void PortFsClosing(int kind, Handle handle);
// A failed open; "not found" gets no line
// - the result decoded, the thread, the time up
// - then the counts and the held names
// - none from the log's own code: it holds its lock
void PortFsRefused(int kind, Result result, const FS_Path &path);
// Counts and held names; at player control
void PortFsReport(const char *when);
// Opens up to limit file handles (default 24, max 128) to test FS limits.
void PortFsProbe(int limit = 24);
#else
static inline void PortFsReport(const char *) {}
static inline void PortFsProbe(int = 24) {}
#endif

#endif
