#include "suspend_3ds.h"
#include "gyro_3ds.h"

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
int renderResumeCalls;
int gammaResumeCalls;
int gyroSuspendCalls;
int gyroResumeCalls;
bool lastRenderHomeSuspend;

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
    renderResumeCalls = 0;
    gammaResumeCalls = 0;
    gyroSuspendCalls = 0;
    gyroResumeCalls = 0;
    lastRenderHomeSuspend = false;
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
void PortRenderSuspend(bool isHomeSuspend)
{
    lastRenderHomeSuspend = isHomeSuspend;
    Record(isHomeSuspend ? "render:suspend:home" : "render:suspend:sleep");
}
void PortRenderOnResumeFrame()
{
    renderResumeCalls++;
    Record("render:resume");
}
void PortStreamThreadSuspend() { Record("stream:suspend"); }
void PortStreamThreadResume() { Record("stream:resume"); }
void PortSmoothFadeSuspend() { Record("smoothfade:suspend"); }
void PortSmoothFadeResume() { Record("smoothfade:resume"); }
void PortAudioSuspend() { Record("audio:suspend"); }
void PortAudioResume() { Record("audio:resume"); }
void PortCdStreamSuspend() { Record("cdstream:suspend"); }
void PortCdStreamResume() { Record("cdstream:resume"); }
void PortGeoCacheSuspend() { Record("geocache:suspend"); }
void PortGeoCacheResume() { Record("geocache:resume"); }
void PortPlayerCacheSuspend() { Record("playercache:suspend"); }
void PortSettingsSuspend() { Record("settings:suspend"); }
void PortUpdateSuspend() { Record("updater:suspend"); }
void PortDiagSuspend() { Record("diag:suspend"); }
void PortDiagResume() { Record("diag:resume"); }
void PortGammaSuspend() { Record("gamma:suspend"); }
void PortGammaOnResumeFrame()
{
    gammaResumeCalls++;
    Record("gamma:resume");
}
void PortGyroSuspend()
{
    gyroSuspendCalls++;
    Record("gyro:suspend");
}
void PortGyroOnResumeFrame()
{
    gyroResumeCalls++;
    Record("gyro:resume");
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
    CHECK(!PortSuspendOnResumeFrame());
    CHECK(callCount == 0);

    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(PortSuspendActive());
    CHECK(lastRenderHomeSuspend);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 13);
    CHECK(strcmp(callLog[0], "render:suspend:home") == 0);
    CHECK(strcmp(callLog[1], "skin:suspend") == 0);
    CHECK(strcmp(callLog[2], "stream:suspend") == 0);
    CHECK(strcmp(callLog[3], "smoothfade:suspend") == 0);
    CHECK(strcmp(callLog[4], "audio:suspend") == 0);
    CHECK(strcmp(callLog[5], "cdstream:suspend") == 0);
    CHECK(strcmp(callLog[6], "geocache:suspend") == 0);
    CHECK(strcmp(callLog[7], "playercache:suspend") == 0);
    CHECK(strcmp(callLog[8], "settings:suspend") == 0);
    CHECK(strcmp(callLog[9], "updater:suspend") == 0);
    CHECK(strcmp(callLog[10], "gamma:suspend") == 0);
    CHECK(strcmp(callLog[11], "gyro:suspend") == 0);
    CHECK(strcmp(callLog[12], "diag:suspend") == 0);

    // Duplicate sleep or suspend hooks while already suspended are idempotent.
    TriggerHook(APTHOOK_ONSLEEP);
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(callCount == 13);
    CHECK(gyroSuspendCalls == 1);
    CHECK(PortSuspendActive());
    CHECK(lastRenderHomeSuspend);

    // Restore and wakeup hooks defer worker wakeup until the main frame returns.
    TriggerHook(APTHOOK_ONWAKEUP);
    TriggerHook(APTHOOK_ONRESTORE);
    CHECK(callCount == 13);
    CHECK(PortSuspendActive());
    CHECK(renderResumeCalls == 0);
    CHECK(gammaResumeCalls == 0);
    CHECK(gyroResumeCalls == 0);

    ResetLog();
    CHECK(PortSuspendOnResumeFrame());
    CHECK(!PortSuspendActive());
    CHECK(renderResumeCalls == 1);
    CHECK(gammaResumeCalls == 1);
    CHECK(gyroResumeCalls == 1);
    CHECK(callCount == 10);
    CHECK(strcmp(callLog[0], "diag:resume") == 0);
    CHECK(strcmp(callLog[1], "geocache:resume") == 0);
    CHECK(strcmp(callLog[2], "cdstream:resume") == 0);
    CHECK(strcmp(callLog[3], "audio:resume") == 0);
    CHECK(strcmp(callLog[4], "smoothfade:resume") == 0);
    CHECK(strcmp(callLog[5], "stream:resume") == 0);
    CHECK(strcmp(callLog[6], "skin:resume") == 0);
    CHECK(strcmp(callLog[7], "render:resume") == 0);
    CHECK(strcmp(callLog[8], "gamma:resume") == 0);
    CHECK(strcmp(callLog[9], "gyro:resume") == 0);

    // Subsequent frame resume checks hit the fast path without repeating callbacks.
    CHECK(!PortSuspendOnResumeFrame());
    CHECK(callCount == 10);

    PortSuspendShutdown();
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);
}

void TestSleepAndWakeCycle()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    TriggerHook(APTHOOK_ONSLEEP);
    CHECK(PortSuspendActive());
    CHECK(!lastRenderHomeSuspend);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 13);
    CHECK(strcmp(callLog[0], "render:suspend:sleep") == 0);
    CHECK(strcmp(callLog[1], "skin:suspend") == 0);
    CHECK(strcmp(callLog[2], "stream:suspend") == 0);
    CHECK(strcmp(callLog[3], "smoothfade:suspend") == 0);
    CHECK(strcmp(callLog[4], "audio:suspend") == 0);
    CHECK(strcmp(callLog[5], "cdstream:suspend") == 0);
    CHECK(strcmp(callLog[6], "geocache:suspend") == 0);
    CHECK(strcmp(callLog[7], "playercache:suspend") == 0);
    CHECK(strcmp(callLog[8], "settings:suspend") == 0);
    CHECK(strcmp(callLog[9], "updater:suspend") == 0);
    CHECK(strcmp(callLog[10], "gamma:suspend") == 0);
    CHECK(strcmp(callLog[11], "gyro:suspend") == 0);
    CHECK(strcmp(callLog[12], "diag:suspend") == 0);

    TriggerHook(APTHOOK_ONWAKEUP);
    CHECK(PortSuspendActive());
    CHECK(callCount == 13);
    CHECK(renderResumeCalls == 0);
    CHECK(gammaResumeCalls == 0);
    CHECK(gyroResumeCalls == 0);

    ResetLog();
    CHECK(PortSuspendOnResumeFrame());
    CHECK(!PortSuspendActive());
    CHECK(callCount == 10);
    CHECK(renderResumeCalls == 1);
    CHECK(gammaResumeCalls == 1);
    CHECK(gyroResumeCalls == 1);
    CHECK(strcmp(callLog[0], "diag:resume") == 0);
    CHECK(strcmp(callLog[1], "geocache:resume") == 0);
    CHECK(strcmp(callLog[4], "smoothfade:resume") == 0);
    CHECK(strcmp(callLog[7], "render:resume") == 0);
    CHECK(strcmp(callLog[8], "gamma:resume") == 0);
    CHECK(strcmp(callLog[9], "gyro:resume") == 0);

    PortSuspendShutdown();
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);
}

void TestExitWhileSuspended()
{
    ResetLog();
    PortSuspendInit();
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(PortSuspendActive());
    CHECK(callCount == 13);
    CHECK(gyroSuspendCalls == 1);

    // Exit hook unparks workers for clean shutdown without reloading render or gamma.
    ResetLog();
    TriggerHook(APTHOOK_ONEXIT);
    CHECK(PortSuspendExiting());
    CHECK(renderResumeCalls == 0);
    CHECK(gammaResumeCalls == 0);
    CHECK(gyroResumeCalls == 0);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 8);
    CHECK(strcmp(callLog[0], "gyro:suspend") == 0);
    CHECK(strcmp(callLog[1], "diag:resume") == 0);
    CHECK(strcmp(callLog[2], "geocache:resume") == 0);
    CHECK(strcmp(callLog[3], "cdstream:resume") == 0);
    CHECK(strcmp(callLog[4], "audio:resume") == 0);
    CHECK(strcmp(callLog[5], "smoothfade:resume") == 0);
    CHECK(strcmp(callLog[6], "stream:resume") == 0);
    CHECK(strcmp(callLog[7], "skin:resume") == 0);

    // Resume frame and repeated exit or shutdown calls must not double-resume.
    CHECK(!PortSuspendOnResumeFrame());
    PortSuspendOnExit();
    PortSuspendShutdown();
    CHECK(callCount == 8);
    CHECK(gyroSuspendCalls == 1);
    CHECK(renderResumeCalls == 0);
    CHECK(gammaResumeCalls == 0);
    CHECK(gyroResumeCalls == 0);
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
    CHECK(renderResumeCalls == 0);
    CHECK(gammaResumeCalls == 0);
    CHECK(gyroResumeCalls == 0);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 8);
    CHECK(strcmp(callLog[0], "gyro:suspend") == 0);
    CHECK(strcmp(callLog[1], "diag:resume") == 0);
    CHECK(strcmp(callLog[2], "geocache:resume") == 0);
    CHECK(strcmp(callLog[5], "smoothfade:resume") == 0);
    CHECK(strcmp(callLog[7], "skin:resume") == 0);

    TriggerHook(APTHOOK_ONEXIT);
    PortSuspendShutdown();
    CHECK(callCount == 8);
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);
}

void TestDirectExitWithoutSuspend()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    // Direct exit hook without prior suspend still disables gyroscope hardware once.
    TriggerHook(APTHOOK_ONEXIT);
    CHECK(PortSuspendExiting());
    CHECK(callCount == 1);
    CHECK(gyroSuspendCalls == 1);
    CHECK(gyroResumeCalls == 0);
    CHECK(strcmp(callLog[0], "gyro:suspend") == 0);

    PortSuspendOnExit();
    PortSuspendShutdown();
    CHECK(callCount == 1);
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);

    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    // Direct main-loop exit without prior suspend also disables gyroscope hardware once.
    PortSuspendOnExit();
    CHECK(PortSuspendExiting());
    CHECK(callCount == 1);
    CHECK(gyroSuspendCalls == 1);
    CHECK(gyroResumeCalls == 0);
    CHECK(strcmp(callLog[0], "gyro:suspend") == 0);

    TriggerHook(APTHOOK_ONEXIT);
    PortSuspendShutdown();
    CHECK(callCount == 1);
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);
}

void TestPrepareHomeBeforeAptHook()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    // Pre-suspending before aptJumpToHomeMenu makes the later ONSUSPEND hook idempotent.
    PortSuspendPrepareHome();
    CHECK(PortSuspendActive());
    CHECK(lastRenderHomeSuspend);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 13);
    CHECK(strcmp(callLog[0], "render:suspend:home") == 0);
    CHECK(strcmp(callLog[10], "gamma:suspend") == 0);
    CHECK(strcmp(callLog[11], "gyro:suspend") == 0);
    CHECK(strcmp(callLog[12], "diag:suspend") == 0);

    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(callCount == 13);
    CHECK(gyroSuspendCalls == 1);

    TriggerHook(APTHOOK_ONRESTORE);
    ResetLog();
    CHECK(PortSuspendOnResumeFrame());
    CHECK(!PortSuspendActive());
    CHECK(callCount == 10);
    CHECK(renderResumeCalls == 1);
    CHECK(gammaResumeCalls == 1);
    CHECK(gyroResumeCalls == 1);
    CHECK(strcmp(callLog[9], "gyro:resume") == 0);

    PortSuspendShutdown();
    CHECK(gyroSuspendCalls == 1);
    CHECK(hookCount == 0);
}

void TestSleepUpgradeToHome()
{
    ResetLog();
    PortSuspendInit();
    CHECK(hookCount == 1);

    // Sleep suspend leaves homeSuspended unset until a HOME transition upgrades display teardown.
    TriggerHook(APTHOOK_ONSLEEP);
    CHECK(PortSuspendActive());
    CHECK(!lastRenderHomeSuspend);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 13);
    CHECK(strcmp(callLog[0], "render:suspend:sleep") == 0);

    // Duplicate sleep hooks stay idempotent without calling render suspend again.
    TriggerHook(APTHOOK_ONSLEEP);
    CHECK(callCount == 13);

    // Jumping to HOME after sleep wakeup before a resume frame upgrades only render teardown.
    TriggerHook(APTHOOK_ONWAKEUP);
    PortSuspendPrepareHome();
    CHECK(PortSuspendActive());
    CHECK(lastRenderHomeSuspend);
    CHECK(gyroSuspendCalls == 1);
    CHECK(callCount == 14);
    CHECK(strcmp(callLog[13], "render:suspend:home") == 0);

    // Later ONSUSPEND hook after upgrade stays idempotent.
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(callCount == 14);
    CHECK(gyroSuspendCalls == 1);

    TriggerHook(APTHOOK_ONRESTORE);
    ResetLog();
    CHECK(PortSuspendOnResumeFrame());
    CHECK(!PortSuspendActive());
    CHECK(callCount == 10);
    CHECK(renderResumeCalls == 1);

    // Verify homeSuspended resets on resume so a later sleep-to-HOME cycle upgrades again.
    ResetLog();
    TriggerHook(APTHOOK_ONSLEEP);
    CHECK(callCount == 13);
    CHECK(!lastRenderHomeSuspend);
    TriggerHook(APTHOOK_ONSUSPEND);
    CHECK(callCount == 14);
    CHECK(lastRenderHomeSuspend);
    CHECK(strcmp(callLog[13], "render:suspend:home") == 0);

    PortSuspendShutdown();
    CHECK(hookCount == 0);
}

}  // namespace

int main()
{
    TestSuspendAndResumeOrder();
    TestSleepAndWakeCycle();
    TestExitWhileSuspended();
    TestMainLoopExitWithoutHook();
    TestDirectExitWithoutSuspend();
    TestPrepareHomeBeforeAptHook();
    TestSleepUpgradeToHome();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("suspend_3ds: all checks passed\n");
    return 0;
}
