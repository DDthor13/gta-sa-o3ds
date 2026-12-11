#ifndef GTASA_3DS_DIAGNOSTICS_SCREEN_H
#define GTASA_3DS_DIAGNOSTICS_SCREEN_H

// task-8.10: figures the lower screen pages show
// - reported about once a second, any thread
// - value and capacity in the unit named here
// - a figure never reported shows "n/a"
enum PortScreenFigure
{
    // Frames in the interval; capacity: its length, us
    PORT_FIGURE_FRAMES,
    // Longest frame of the interval, us
    PORT_FIGURE_FRAME_MAX,
    // task-8.10: superseded, per core
    // PORT_FIGURE_CORE0,
    // PORT_FIGURE_CORE1,
    // PORT_FIGURE_CORE2,
    // Port thread busy per second, us; capacity 1,000,000
    // - mixer, reader, stream, from PortDiagScreenThreads
    // - task-6.43: and the skinning worker
    PORT_FIGURE_THREAD0,
    PORT_FIGURE_THREAD1,
    PORT_FIGURE_THREAD2,
    PORT_FIGURE_THREAD3,
    // Busy time per frame, us; capacity: mean frame
    PORT_FIGURE_MAIN,
    PORT_FIGURE_GPU,
    // Bytes in use; capacity: bytes available
    PORT_FIGURE_HEAP,
    PORT_FIGURE_LINEAR,
    PORT_FIGURE_VRAM,
    PORT_FIGURE_TEXTURE_POOL,
    PORT_FIGURE_MODEL_POOL,
    // GX command bytes per frame; capacity: buffer
    PORT_FIGURE_COMMANDS,
    // Mean times per frame, us; capacity unused
    PORT_FIGURE_FRAME,
    PORT_FIGURE_GAME,
    PORT_FIGURE_DRAW,
    PORT_FIGURE_GPU_WAIT,
    PORT_FIGURE_VSYNC,
    PORT_FIGURE_OTHER,
    // Counts per frame
    PORT_FIGURE_DRAWS,
    PORT_FIGURE_DRAWS_2D,
    // Model triangles, as the log's tris
    PORT_FIGURE_TRIANGLES,
    PORT_FIGURE_SKINNED,
    // Longest frame of the interval and its parts, us
    PORT_FIGURE_LONG_FRAME,
    PORT_FIGURE_LONG_GAME,
    PORT_FIGURE_LONG_DRAW,
    PORT_FIGURE_LONG_GPU_WAIT,
    PORT_FIGURE_LONG_VSYNC,
    PORT_FIGURE_LONG_OTHER,
    // In the interval; capacity: its length, us
    // - KiB read, reads, reader busy us
    PORT_FIGURE_SD_KIB,
    PORT_FIGURE_SD_READS,
    PORT_FIGURE_SD_BUSY,
    // task-8.10: superseded, per interval
    // // Model conversions per frame
    // Model conversions; capacity: interval length, us
    PORT_FIGURE_CONVERSIONS,
    // Conversion time per frame, us
    PORT_FIGURE_CONVERT_TIME,
    // Frames late by their conversion; capacity: frames
    PORT_FIGURE_CONVERT_LATE,
    // Requests waiting; capacity: queue size, or 0
    // - task-8.10: the most in the interval
    PORT_FIGURE_QUEUE,
    // Age of the oldest waiting request, ms
    // - task-8.10: the most in the interval
    PORT_FIGURE_OLDEST,
    // Longest synchronous load of the interval, us
    PORT_FIGURE_STALL,
    // Textures substituted so far; capacity: their KiB
    PORT_FIGURE_SUBSTITUTED,
    // Heap allocations refused so far
    PORT_FIGURE_REFUSED,
    // Log append time; capacity: interval length, us
    PORT_FIGURE_LOG,
    // Diagnostics time per frame, us; capacity: mean frame
    PORT_FIGURE_SCREEN,
    // task-8.10: update time per frame by group, us
    // - capacity: update time per frame
    PORT_FIGURE_UPDATE_STREAM,
    PORT_FIGURE_UPDATE_SCRIPT,
    PORT_FIGURE_UPDATE_POPULATION,
    PORT_FIGURE_UPDATE_PEDS,
    PORT_FIGURE_UPDATE_VEHICLES,
    PORT_FIGURE_UPDATE_ANIM,
    PORT_FIGURE_UPDATE_WORLD,
    PORT_FIGURE_UPDATE_COLLISION,
    PORT_FIGURE_UPDATE_CAMERA,
    PORT_FIGURE_UPDATE_EFFECTS,
    PORT_FIGURE_UPDATE_PLANTS,
    PORT_FIGURE_UPDATE_SHADOWS,
    PORT_FIGURE_UPDATE_AUDIO,
    PORT_FIGURE_UPDATE_VISIBLE,
    PORT_FIGURE_UPDATE_PRERENDER,
    PORT_FIGURE_UPDATE_OTHER,
    // Peds, vehicles, objects updated per frame
    PORT_FIGURE_PEDS,
    PORT_FIGURE_VEHICLES,
    PORT_FIGURE_OBJECTS,
    // Collision tests per frame: first, repeated, stuck
    PORT_FIGURE_COLLISIONS,
    PORT_FIGURE_COLLISION_REPEATS,
    PORT_FIGURE_COLLISION_STUCK,
    PORT_FIGURES
};

// task-8.10: one-row texts the pages show
// - "n/a" until set
enum PortScreenText
{
    PORT_TEXT_BUILD,
    PORT_TEXT_FLUSH,
    PORT_TEXT_CORES,
    PORT_TEXT_THREADS,
    PORT_TEXT_CPU,
    PORT_TEXT_DRAW_STAGES,
    // task-8.10: superseded, update groups are figures
    // PORT_TEXT_UPDATE_PARTS,
    // task-6.97: world program, "sets shader" or "apart shader"
    PORT_TEXT_WORLD,
    PORT_TEXTS
};

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
void PortDiagScreenInit();
void PortDiagScreenReset();
void PortDiagScreenState(const char *state);
void PortDiagScreenFailure(const char *operation, const char *path, int error);
void PortDiagScreenFrame(unsigned long long frameStartNs);
void PortDiagScreenGrant(const char *text);
// task-8.7: active draw distance scale, for example "0.700 file"
void PortDiagScreenDrawDistance(const char *text);
// task-8.9: thread cores and busy times
// - task-8.10: fills the load page thread rows
void PortDiagScreenThreads(const char *text);
// task-8.10: superseded, the pages take figures
// // Counter lines, shown on the next redraw
// void PortDiagScreenCounters(const char *text);
// task-8.10: superseded, update groups are figures
// // task-8.8: update time per stage, up to three rows, shown last
// void PortDiagScreenUpdateSplit(const char *text);
// Ticks the last refresh took, drawing and present
unsigned long long PortDiagScreenRefreshTicks();
// task-8.10: pages, figures, navigation, log
void PortDiagScreenFigure(PortScreenFigure figure, long long value, long long capacity);
void PortDiagScreenText(PortScreenText slot, const char *text);
// task-8.67: script name, green when finished
void PortDiagScreenTestName(const char *name, bool done);
// Bottom-screen pixel touched
void PortDiagScreenTouch(int x, int y);
void PortDiagScreenNextPage();
// Every page to the log, as "screen" reports
void PortDiagScreenLogPages();
// task-6.86: an event line, events page shown
// - drawn at once, for work before the game
void PortDiagScreenNote(const char *text);
#else
static inline void PortDiagScreenInit() {}
static inline void PortDiagScreenReset() {}
static inline void PortDiagScreenState(const char *) {}
static inline void PortDiagScreenFailure(const char *, const char *, int) {}
static inline void PortDiagScreenFrame(unsigned long long) {}
static inline void PortDiagScreenGrant(const char *) {}
static inline void PortDiagScreenDrawDistance(const char *) {}
static inline void PortDiagScreenThreads(const char *) {}
// task-8.10: superseded
// static inline void PortDiagScreenCounters(const char *) {}
// static inline void PortDiagScreenUpdateSplit(const char *) {}
static inline unsigned long long PortDiagScreenRefreshTicks()
{
    return 0;
}
static inline void PortDiagScreenFigure(PortScreenFigure, long long, long long) {}
static inline void PortDiagScreenText(PortScreenText, const char *) {}
static inline void PortDiagScreenTestName(const char *, bool) {}
static inline void PortDiagScreenTouch(int, int) {}
static inline void PortDiagScreenNextPage() {}
static inline void PortDiagScreenLogPages() {}
static inline void PortDiagScreenNote(const char *) {}
#endif

#endif
