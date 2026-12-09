#ifndef GTASA_3DS_DIAGNOSTICS_SCREEN_H
#define GTASA_3DS_DIAGNOSTICS_SCREEN_H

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
void PortDiagScreenThreads(const char *text);
// task-6.43: skinning jobs, one row
void PortDiagScreenSkinJobs(const char *text);
// Counter lines, shown on the next redraw
void PortDiagScreenCounters(const char *text);
// task-8.8: update time per stage, up to three rows, shown last
void PortDiagScreenUpdateSplit(const char *text);
// Ticks the last refresh took, drawing and present
unsigned long long PortDiagScreenRefreshTicks();
#else
static inline void PortDiagScreenInit() {}
static inline void PortDiagScreenReset() {}
static inline void PortDiagScreenState(const char *) {}
static inline void PortDiagScreenFailure(const char *, const char *, int) {}
static inline void PortDiagScreenFrame(unsigned long long) {}
static inline void PortDiagScreenGrant(const char *) {}
static inline void PortDiagScreenDrawDistance(const char *) {}
static inline void PortDiagScreenThreads(const char *) {}
static inline void PortDiagScreenSkinJobs(const char *) {}
static inline void PortDiagScreenCounters(const char *) {}
static inline void PortDiagScreenUpdateSplit(const char *) {}
static inline unsigned long long PortDiagScreenRefreshTicks()
{
    return 0;
}
#endif

#endif
