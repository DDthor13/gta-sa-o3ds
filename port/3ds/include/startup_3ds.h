#ifndef GTASA_3DS_STARTUP_H
#define GTASA_3DS_STARTUP_H

// task-6.91: start-up split by stage, counters builds
// - a mark ends the running stage and names the next
// - per stage: card reads and opens, waits, the rest
// - one table at player control, then marks are ignored
enum PortStartupWait {
    // Frame pacing and GPU waits, one per frame
    PORT_STARTUP_WAIT_PRESENT,
    // Present latch waits
    PORT_STARTUP_WAIT_LATCH,
    // Main thread waiting for the stream reader
    PORT_STARTUP_WAIT_READER,
    PORT_STARTUP_WAITS
};

// task-6.91: in every build
// A stdio file read in 32 KiB card reads
// - before its first read; four files at a time
// - main thread; others read as before
// - the port owns the buffer: stdio's own frees
//   with newlib's free, not the wrapped one
void PortReadBuffered(void *file);
// After that file's close: frees its buffer
void PortReadBufferedEnd(void *file);
// Logo and title fades end once a button is pressed
// - true from the press on, for every later fade
bool PortSplashSkip();
// task-6.108: title frames at 60 Hz, others at 30
// - the PC's title length, same frame counts
void PortTitleFramePacing(bool title);

#ifdef GTASA_3DS_COUNTERS
// stage: what runs from here; NULL continues the last
void PortStartupMark(const char *stage);
// True until the table is written
bool PortStartupOpen();
unsigned long long PortStartupNow();
// Main thread wait of a kind, in system ticks
void PortStartupWaited(int wait, unsigned long long ticks);
// One script command; logged when slow
void PortStartupCommand(const char *script, int command, unsigned long long start);
// One main loop frame; a slow one gets a line
void PortStartupFrame(unsigned long long ticks);
// Ends the running stage, writes the table; once
void PortStartupReport();
#else
static inline void PortStartupMark(const char *) {}
static inline bool PortStartupOpen()
{
    return false;
}
static inline unsigned long long PortStartupNow()
{
    return 0;
}
static inline void PortStartupWaited(int, unsigned long long) {}
static inline void PortStartupCommand(const char *, int, unsigned long long) {}
static inline void PortStartupFrame(unsigned long long) {}
static inline void PortStartupReport() {}
#endif

#endif
