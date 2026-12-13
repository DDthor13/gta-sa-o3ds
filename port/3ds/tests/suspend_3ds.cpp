#include "suspend_3ds.h"

#include <stdio.h>
#include <string.h>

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

namespace {

int failures;
aptHookCookie *hookHead;
int hookCount;
char callLog[64][32];
int callCount;
int gammaResumeCalls;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void Record(const char *entry)
{
    if (callCount < 64) {
        snprintf(callLog[callCount], sizeof(callLog[callCount]), "%s", entry);
        callCount++;
    }
}

void ResetLog()
{
    callCount = 0;
    gammaResumeCalls = 0;
}

void TriggerHook(APT_HookType type)
{
    for (aptHookCookie *cookie = hookHead; cookie; cookie = cookie->next) {
        if (cookie->callback)
            cookie->callback(type, cookie->param);
    }
}

}  // namespace

extern "C" void aptHook(aptHookCookie *cookie, aptHookFn callback, void *param)
{
    cookie->callback = callback;
    cookie->param = param;
    cookie->next = hookHead;
    hookHead = cookie;
    hookCount++;
}

extern "C" void aptUnhook(aptHookCookie *cookie)
{
    aptHookCookie **link = &hookHead;
    while (*link) {
        if (*link == cookie) {
            *link = cookie->next;
            cookie->next = NULL;
            hookCount--;
            return;
        }
        link = &(*link)->next;
    }
}

void PortSkinSuspend() { Record("skin:suspend"); }
void PortSkinResume() { Record("skin:resume"); }
void PortStreamThreadSuspend() { Record("stream:suspend"); }
void PortStreamThreadResume() { Record("stream:resume"); }
void PortAudioSuspend() { Record("audio:suspend"); }
void PortAudioResume() { Record("audio:resume"); }
void PortCdStreamSuspend() { Record("cdstream:suspend"); }
void PortCdStreamResume() { Record("cdstream:resume"); }
void PortDiagSuspend() { Record("diag:suspend"); }
void PortDiagResume() { Record("diag:resume"); }
void PortGammaOnResumeFrame()
{
    gammaResumeCalls++;
    Record("gamma:resume");
}

namespace {

void TestSuspendAndResumeOrder()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);
    CHECK(!PortSuspendActive());
    CHECK(!PortSuspendExiting());

    // Fast-path frame check does nothing before any suspend occurs.
    PortSuspendOnResumeFrame();
    CHECK(callCount == 0);

    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(PortSuspendActive());
    CHECK(callCount == 5);
    CHECK(strcmp(callLog[0], "skin:suspend") == 0);
    CHECK(strcmp(callLog[1], "stream:suspend") == 0);
    CHECK(strcmp(callLog[2], "audio:suspend") == 0);
    CHECK(strcmp(callLog[3], "cdstream:suspend") == 0);
    CHECK(strcmp(callLog[4], "diag:suspend") == 0);

    // Duplicate sleep or suspend hooks while already suspended are idempotent.
    TriggerHook(APTHOOK_ONSLEEP);
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(callCount == 5);
    CHECK(PortSuspendActive());

    // Restore and wakeup hooks defer worker wakeup until the main frame returns.
    TriggerHook(APTHOOK_ONWAKEUP);
    TriggerHook(APTHOOK_ONRESTORE);
    CHECK(callCount == 5);
    CHECK(PortSuspendActive());
    CHECK(gammaResumeCalls == 0);

    ResetLog();
    PortSuspendOnResumeFrame();
    CHECK(!PortSuspendActive());
    CHECK(gammaResumeCalls == 1);
    CHECK(callCount == 6);
    CHECK(strcmp(callLog[0], "diag:resume") == 0);
    CHECK(strcmp(callLog[1], "cdstream:resume") == 0);
    CHECK(strcmp(callLog[2], "audio:resume") == 0);
    CHECK(strcmp(callLog[3], "stream:resume") == 0);
    CHECK(strcmp(callLog[4], "skin:resume") == 0);
    CHECK(strcmp(callLog[5], "gamma:resume") == 0);

    // Subsequent frame resume checks hit the fast path without repeating callbacks.
    PortSuspendOnResumeFrame();
    CHECK(callCount == 6);

    PortSuspendShutdown();
    CHECK(hookCount == 0);
}

void TestSleepAndWakeCycle()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    TriggerHook(APTHOOK_ONSLEEP);
    CHECK(PortSuspendActive());
    CHECK(callCount == 5);
    CHECK(strcmp(callLog[0], "skin:suspend") == 0);
    CHECK(strcmp(callLog[4], "diag:suspend") == 0);

    TriggerHook(APTHOOK_ONWAKEUP);
    CHECK(PortSuspendActive());
    CHECK(callCount == 5);

    ResetLog();
    PortSuspendOnResumeFrame();
    CHECK(!PortSuspendActive());
    CHECK(callCount == 6);
    CHECK(gammaResumeCalls == 1);
    CHECK(strcmp(callLog[0], "diag:resume") == 0);
    CHECK(strcmp(callLog[5], "gamma:resume") == 0);

    PortSuspendShutdown();
    CHECK(hookCount == 0);
}

void TestExitWhileSuspended()
{
    ResetLog();
    PortSuspendInit();
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(PortSuspendActive());
    CHECK(callCount == 5);

    // Exit hook unparks workers for clean shutdown without reloading display gamma.
    ResetLog();
    TriggerHook(APTHOOK_ONEXIT);
    CHECK(PortSuspendExiting());
    CHECK(gammaResumeCalls == 0);
    CHECK(callCount == 5);
    CHECK(strcmp(callLog[0], "diag:resume") == 0);
    CHECK(strcmp(callLog[1], "cdstream:resume") == 0);
    CHECK(strcmp(callLog[2], "audio:resume") == 0);
    CHECK(strcmp(callLog[3], "stream:resume") == 0);
    CHECK(strcmp(callLog[4], "skin:resume") == 0);

    // Resume frame and repeated exit or shutdown calls must not double-resume.
    PortSuspendOnResumeFrame();
    PortSuspendOnExit();
    PortSuspendShutdown();
    CHECK(callCount == 5);
    CHECK(gammaResumeCalls == 0);
    CHECK(hookCount == 0);
}

void TestMainLoopExitWithoutHook()
{
    ResetLog();
    PortSuspendInit();
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(PortSuspendActive());

    // Closing from HOME Menu returns false from aptMainLoop before ONEXIT fires.
    ResetLog();
    PortSuspendOnExit();
    CHECK(PortSuspendExiting());
    CHECK(gammaResumeCalls == 0);
    CHECK(callCount == 5);

    TriggerHook(APTHOOK_ONEXIT);
    PortSuspendShutdown();
    CHECK(callCount == 5);
    CHECK(hookCount == 0);
}

}  // namespace

int main()
{
    TestSuspendAndResumeOrder();
    TestSleepAndWakeCycle();
    TestExitWhileSuspended();
    TestMainLoopExitWithoutHook();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("suspend_3ds: all checks passed\n");
    return 0;
}
