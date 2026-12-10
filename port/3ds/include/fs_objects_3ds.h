#ifndef GTASA_3DS_FS_OBJECTS_H
#define GTASA_3DS_FS_OBJECTS_H

#include <3ds.h>

// task-8.60: file system objects the process holds
// - files and directories, every thread, from the first open
// - counters builds, through the card call wraps
// - a table of handles with each path's last part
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
// task-8.60: the fsprobe script step
// - one file opened until refused or 128 held
// - then all closed; one line with the result
void PortFsProbe();
#else
static inline void PortFsReport(const char *) {}
static inline void PortFsProbe() {}
#endif

#endif
