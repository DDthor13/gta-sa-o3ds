#ifndef GTASA_3DS_DIAGNOSTICS_SCREEN_H
#define GTASA_3DS_DIAGNOSTICS_SCREEN_H

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
void PortDiagScreenInit();
void PortDiagScreenReset();
void PortDiagScreenState(const char *state);
void PortDiagScreenFailure(const char *operation, const char *path, int error);
void PortDiagScreenFrame(unsigned long long frameStartNs);
void PortDiagScreenGrant(const char *text);
#else
static inline void PortDiagScreenInit() {}
static inline void PortDiagScreenReset() {}
static inline void PortDiagScreenState(const char *) {}
static inline void PortDiagScreenFailure(const char *, const char *, int) {}
static inline void PortDiagScreenFrame(unsigned long long) {}
static inline void PortDiagScreenGrant(const char *) {}
#endif

#endif
