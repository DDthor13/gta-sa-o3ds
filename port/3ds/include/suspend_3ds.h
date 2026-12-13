#ifndef GTASA_3DS_SUSPEND_H
#define GTASA_3DS_SUSPEND_H

// Coordinates HOME Menu and sleep quiescing across port background workers.

#if defined(__3DS__) || defined(GTASA_3DS_SUSPEND_TEST)
void PortSuspendInit();
void PortSuspendShutdown();
void PortSuspendOnResumeFrame();
void PortSuspendOnExit();
bool PortSuspendActive();
bool PortSuspendExiting();
#else
static inline void PortSuspendInit() {}
static inline void PortSuspendShutdown() {}
static inline void PortSuspendOnResumeFrame() {}
static inline void PortSuspendOnExit() {}
static inline bool PortSuspendActive() { return false; }
static inline bool PortSuspendExiting() { return false; }
#endif

// Subsystem suspend and resume hooks called in strict dependency order.
void PortAudioSuspend();
void PortAudioResume();
void PortStreamThreadSuspend();
void PortStreamThreadResume();
void PortCdStreamSuspend();
void PortCdStreamResume();
void PortSkinSuspend();
void PortSkinResume();
void PortDiagSuspend();
void PortDiagResume();
void PortGammaOnResumeFrame();

#endif
