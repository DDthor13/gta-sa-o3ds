#ifndef GTASA_3DS_DIAGNOSTICS_SCREEN_H
#define GTASA_3DS_DIAGNOSTICS_SCREEN_H

// Figures displayed on the lower diagnostics screen pages, updated once per second.
// - reported from any thread in the unit documented per figure
// - figures never reported display as "n/a"
enum PortScreenFigure
{
    // Frames in the interval; capacity: its length, us
    PORT_FIGURE_FRAMES,
    // Longest frame of the interval, us
    PORT_FIGURE_FRAME_MAX,
    // Port thread busy per second, us; capacity 1,000,000
    // - mixer, reader, stream, and skinning worker from PortDiagScreenThreads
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
    // Model conversions; capacity: interval length, us
    PORT_FIGURE_CONVERSIONS,
    // Conversion time per frame, us
    PORT_FIGURE_CONVERT_TIME,
    // Frames late by their conversion; capacity: frames
    PORT_FIGURE_CONVERT_LATE,
    // Maximum waiting requests in the interval; capacity: queue size, or 0
    PORT_FIGURE_QUEUE,
    // Maximum age of the oldest waiting request in milliseconds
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
    // Per-frame update time by subsystem group in microseconds, relative to total update time.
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

// Single-row text fields displayed on the diagnostics pages, defaulting to "n/a".
enum PortScreenText
{
    PORT_TEXT_BUILD,
    PORT_TEXT_FLUSH,
    PORT_TEXT_CORES,
    PORT_TEXT_THREADS,
    PORT_TEXT_CPU,
    PORT_TEXT_DRAW_STAGES,
    // World shader program label, either "sets shader" or "apart shader".
    PORT_TEXT_WORLD,
    PORT_TEXTS
};

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
void PortDiagScreenInit();
void PortDiagScreenShutdown();
void PortDiagScreenReset();
void PortDiagScreenSetPaused(bool paused);
bool PortDiagScreenIsPaused();
void PortDiagScreenState(const char *state);
void PortDiagScreenFailure(const char *operation, const char *path, int error);
void PortDiagScreenFrame(unsigned long long frameStartNs);
void PortDiagScreenGrant(const char *text);
// Active draw distance scale string, for example "0.700 file".
void PortDiagScreenDrawDistance(const char *text);
// Updates load-page thread rows with active thread cores and busy times.
void PortDiagScreenThreads(const char *text);
// Ticks the last refresh took, drawing and present
unsigned long long PortDiagScreenRefreshTicks();
void PortDiagScreenFigure(PortScreenFigure figure, long long value, long long capacity);
void PortDiagScreenText(PortScreenText slot, const char *text);
// Sets the active test script name, rendered green once finished.
void PortDiagScreenTestName(const char *name, bool done);
// Bottom-screen pixel touched
void PortDiagScreenTouch(int x, int y);
void PortDiagScreenNextPage();
// Every page to the log, as "screen" reports
void PortDiagScreenLogPages();
// Adds an event line, switches to events, and redraws immediately for pre-game work.
void PortDiagScreenNote(const char *text);
#else
static inline void PortDiagScreenInit() {}
static inline void PortDiagScreenShutdown() {}
static inline void PortDiagScreenReset() {}
static inline void PortDiagScreenSetPaused(bool) {}
static inline bool PortDiagScreenIsPaused()
{
    return false;
}
static inline void PortDiagScreenState(const char *) {}
static inline void PortDiagScreenFailure(const char *, const char *, int) {}
static inline void PortDiagScreenFrame(unsigned long long) {}
static inline void PortDiagScreenGrant(const char *) {}
static inline void PortDiagScreenDrawDistance(const char *) {}
static inline void PortDiagScreenThreads(const char *) {}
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
