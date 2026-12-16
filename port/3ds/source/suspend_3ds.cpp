#include "suspend_3ds.h"

#ifdef __3DS__
#include <3ds.h>
#else
#include <stddef.h>

// Host declarations matching libctru hook types when compiling without libctru.
typedef enum {
    APTHOOK_ONSUSPEND = 0,
    APTHOOK_ONRESTORE,
    APTHOOK_ONSLEEP,
    APTHOOK_ONWAKEUP,
    APTHOOK_ONEXIT,
    APTHOOK_COUNT
} APT_HookType;

typedef void (*aptHookFn)(APT_HookType hook, void *param);

typedef struct tag_aptHookCookie {
    struct tag_aptHookCookie *next;
    aptHookFn callback;
    void *param;
} aptHookCookie;

extern "C" void aptHook(aptHookCookie *cookie, aptHookFn callback, void *param);
extern "C" void aptUnhook(aptHookCookie *cookie);
#endif

namespace {

bool initialized;
bool workersPaused;
volatile bool suspended;
volatile bool resumePending;
volatile bool exiting;
aptHookCookie hookCookie;

void ResumeWorkers()
{
    PortDiagResume();
#ifdef __3DS__
    PortTexCacheGenerateResume();
#endif
    PortGeoCacheResume();
    PortCdStreamResume();
    PortAudioResume();
    PortSmoothFadeResume();
    PortStreamThreadResume();
    PortSkinResume();
}

// Quiesce background workers before libctru suspends graphics, audio, and GSP rights.
void HandleSuspend(bool isHomeSuspend)
{
    if (__atomic_load_n(&suspended, __ATOMIC_ACQUIRE))
        return;
    __atomic_store_n(&suspended, true, __ATOMIC_RELEASE);
    __atomic_store_n(&resumePending, true, __ATOMIC_RELEASE);
    workersPaused = true;
    PortRenderSuspend(isHomeSuspend);
    PortSkinSuspend();
    PortStreamThreadSuspend();
    PortSmoothFadeSuspend();
    PortAudioSuspend();
    PortCdStreamSuspend();
    PortGeoCacheSuspend();
#ifdef __3DS__
    PortTexCacheGenerateSuspend();
#endif
    PortPlayerCacheSuspend();
    PortUpdateSuspend();
    PortDiagSuspend();
}

// Release any paused workers cleanly on exit without triggering resume work.
void HandleExit()
{
    __atomic_store_n(&exiting, true, __ATOMIC_RELEASE);
    __atomic_store_n(&resumePending, false, __ATOMIC_RELEASE);
    if (workersPaused) {
        workersPaused = false;
        ResumeWorkers();
    }
}

void SuspendHook(APT_HookType type, void *)
{
    switch (type) {
    case APTHOOK_ONSUSPEND:
        HandleSuspend(true);
        break;
    case APTHOOK_ONSLEEP:
        HandleSuspend(false);
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        // Defer worker wakeup until aptMainLoop finishes restoring DSP and GSP rights.
        if (__atomic_load_n(&suspended, __ATOMIC_ACQUIRE) && !__atomic_load_n(&exiting, __ATOMIC_ACQUIRE))
            __atomic_store_n(&resumePending, true, __ATOMIC_RELEASE);
        break;
    case APTHOOK_ONEXIT:
        HandleExit();
        break;
    default:
        break;
    }
}

}  // namespace

void PortSuspendInit()
{
    if (initialized)
        return;
    workersPaused = false;
    __atomic_store_n(&suspended, false, __ATOMIC_RELEASE);
    __atomic_store_n(&resumePending, false, __ATOMIC_RELEASE);
    __atomic_store_n(&exiting, false, __ATOMIC_RELEASE);
    aptHook(&hookCookie, SuspendHook, NULL);
    initialized = true;
}

void PortSuspendShutdown()
{
    if (!initialized)
        return;
    HandleExit();
    aptUnhook(&hookCookie);
    __atomic_store_n(&suspended, false, __ATOMIC_RELEASE);
    initialized = false;
}

void PortSuspendMoveToFront(void)
{
    if (!initialized)
        return;
    // Re-register the hook at the head of libctru's LIFO APT chain.
    aptUnhook(&hookCookie);
    aptHook(&hookCookie, SuspendHook, NULL);
}

bool PortSuspendOnResumeFrame()
{
    if (!__atomic_load_n(&resumePending, __ATOMIC_ACQUIRE))
        return false;
    if (__atomic_load_n(&exiting, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&resumePending, false, __ATOMIC_RELEASE);
        return false;
    }
    __atomic_store_n(&resumePending, false, __ATOMIC_RELEASE);
    __atomic_store_n(&suspended, false, __ATOMIC_RELEASE);
    if (workersPaused) {
        workersPaused = false;
        ResumeWorkers();
    }
    PortRenderOnResumeFrame();
    PortGammaOnResumeFrame();
    return true;
}

void PortSuspendOnExit()
{
    HandleExit();
}

bool PortSuspendActive()
{
    return __atomic_load_n(&suspended, __ATOMIC_ACQUIRE);
}

bool PortSuspendExiting()
{
    return __atomic_load_n(&exiting, __ATOMIC_ACQUIRE);
}
