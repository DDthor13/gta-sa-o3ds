#ifndef GTASA_3DS_SUSPEND_H
#define GTASA_3DS_SUSPEND_H

// Coordinates HOME Menu and sleep quiescing across port background workers.

#if defined(__3DS__) || defined(GTASA_3DS_SUSPEND_TEST)
void PortSuspendInit();
void PortSuspendShutdown();
void PortSuspendMoveToFront(void);
void PortSuspendPrepareHome();
bool PortSuspendPumpApt();
bool PortSuspendOnResumeFrame();
void PortSuspendOnExit();
bool PortSuspendActive();
bool PortSuspendExiting();
#else
static inline void PortSuspendInit() {}
static inline void PortSuspendShutdown() {}
static inline void PortSuspendMoveToFront(void) {}
static inline void PortSuspendPrepareHome() {}
static inline bool PortSuspendPumpApt() { return true; }
static inline bool PortSuspendOnResumeFrame() { return false; }
static inline void PortSuspendOnExit() {}
static inline bool PortSuspendActive() { return false; }
static inline bool PortSuspendExiting() { return false; }
#endif

// Subsystem suspend and resume hooks called in strict dependency order.
void PortAudioSuspend();
void PortAudioResume();
void PortStreamThreadSuspend();
void PortStreamThreadResume();
void PortSmoothFadeSuspend();
void PortSmoothFadeResume();
void PortCdStreamSuspend();
void PortCdStreamResume();
void PortGeoCacheSuspend();
void PortGeoCacheResume();
void PortTexCacheGenerateSuspend(void);
void PortTexCacheGenerateResume(void);
void PortPlayerCacheSuspend();
void PortSettingsSuspend();
void PortUpdateSuspend();
void PortSkinSuspend();
void PortSkinResume();
void PortRenderSuspend(bool isHomeSuspend);
void PortRenderOnResumeFrame();
void PortDiagSuspend();
void PortDiagResume();
void PortGammaSuspend();
void PortGammaOnResumeFrame();

#endif
