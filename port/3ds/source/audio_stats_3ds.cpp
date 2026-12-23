#include <3ds.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"

#include <stdio.h>
#include <string.h>

namespace {

// Separate cache lines prevent false sharing between mixer, stream, and reader threads.
struct AudioConfigStats {
    volatile int active;
    volatile int silent;
    volatile int openDsp;
    volatile int primed;
} __attribute__((aligned(32)));

struct AudioMixerStats {
    volatile uint32_t outputUnderruns;
    volatile uint32_t mixerPasses;
    volatile uint32_t mixerBlocks;
    volatile uint32_t mixerMaxUs;
} __attribute__((aligned(32)));

struct AudioStreamStats {
    volatile uint32_t streamRefills;
    volatile uint32_t streamShortRefills;
    volatile uint32_t streamRefillMaxUs;
    volatile uint32_t streamStarved;
    volatile uint32_t streamOverruns;
} __attribute__((aligned(32)));

struct AudioStreamReadState {
    volatile int depth;
} __attribute__((aligned(32)));

AudioConfigStats configStats;
AudioMixerStats mixerStats;
AudioStreamStats streamStats;
AudioStreamReadState streamReadState;

#ifdef GTASA_3DS_RUN_REPORTS
const uint32_t WAIT_MIN_US = 100;

// Names ordered identically to PortAudioWaitPlace.
const char *const waitNames[PORT_AUDIO_WAIT_PLACES] = {
    "reset.radio", "reset.track", "cutscene.radio", "cutscene.track", "cutscene.open", "cutscene.stop",
    "beat.radio", "beat.track", "ambience.stop", "user.skip", "request.lock", "user.tracks",
};

// Written and read by the game thread alone, so no atomics are needed.
PortAudioWaitSnapshot waits[PORT_AUDIO_WAIT_PLACES];
unsigned long long suspendedTicks;
bool waitsChanged;
#endif

uint32_t ClampUs(unsigned long long us)
{
    return us > 0xffffffffu ? 0xffffffffu : (uint32_t)us;
}

void RaiseMax(volatile uint32_t *target, uint32_t value)
{
    uint32_t current = __atomic_load_n(target, __ATOMIC_RELAXED);
    while (value > current) {
        if (__atomic_compare_exchange_n(target, &current, value, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            return;
    }
}

}  // namespace

extern "C" void PortAudioStreamReadEnter(void)
{
    __atomic_add_fetch(&streamReadState.depth, 1, __ATOMIC_ACQ_REL);
}

extern "C" void PortAudioStreamReadLeave(void)
{
    __atomic_sub_fetch(&streamReadState.depth, 1, __ATOMIC_ACQ_REL);
}

extern "C" bool PortAudioStreamReading(void)
{
    return __atomic_load_n(&streamReadState.depth, __ATOMIC_ACQUIRE) > 0;
}

extern "C" void PortAudioStatsInit(bool silentFallback, bool openDspFallback)
{
    __atomic_store_n(&configStats.silent, silentFallback ? 1 : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&configStats.openDsp, (!silentFallback && openDspFallback) ? 1 : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&configStats.primed, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerStats.outputUnderruns, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerStats.mixerPasses, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerStats.mixerBlocks, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerStats.mixerMaxUs, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStats.streamRefills, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStats.streamShortRefills, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStats.streamRefillMaxUs, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStats.streamStarved, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStats.streamOverruns, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&configStats.active, 1, __ATOMIC_RELEASE);
}

extern "C" void PortAudioStatsOutputPrimed()
{
    __atomic_store_n(&configStats.primed, 1, __ATOMIC_RELEASE);
}

extern "C" unsigned long long PortAudioStatsNow()
{
    return svcGetSystemTick();
}

extern "C" unsigned long long PortAudioStatsElapsedUs(unsigned long long startTick)
{
    unsigned long long now = svcGetSystemTick();
    unsigned long long delta = now >= startTick ? now - startTick : 0;
    return delta * 1000000ULL / SYSCLOCK_ARM11;
}

extern "C" void PortAudioStatsOutputService(unsigned int readyBefore, unsigned int mixedBlocks,
                                            unsigned int totalBuffers, unsigned long long mixUs)
{
    if (!mixedBlocks)
        return;
    bool silent = __atomic_load_n(&configStats.silent, __ATOMIC_RELAXED) != 0;
    bool primed = __atomic_load_n(&configStats.primed, __ATOMIC_ACQUIRE) != 0;
    // Post-start NDSP queue empty: every wave buffer already drained
    if (!silent && primed && totalBuffers > 0 && readyBefore >= totalBuffers)
        __atomic_add_fetch(&mixerStats.outputUnderruns, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&mixerStats.mixerPasses, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&mixerStats.mixerBlocks, (uint32_t)mixedBlocks, __ATOMIC_RELAXED);
    RaiseMax(&mixerStats.mixerMaxUs, ClampUs(mixUs));
}

extern "C" void PortAudioStatsStreamRefill(unsigned long long refillUs, unsigned long bytesRead,
                                           unsigned long bytesWanted)
{
    __atomic_add_fetch(&streamStats.streamRefills, 1u, __ATOMIC_RELAXED);
    if (bytesRead < bytesWanted)
        __atomic_add_fetch(&streamStats.streamShortRefills, 1u, __ATOMIC_RELAXED);
    RaiseMax(&streamStats.streamRefillMaxUs, ClampUs(refillUs));
}

extern "C" void PortAudioStatsStreamStarved()
{
    __atomic_add_fetch(&streamStats.streamStarved, 1u, __ATOMIC_RELAXED);
}

// Records an audio stream overrun when the playback cursor overtakes the refilled slot.
extern "C" void PortAudioStatsStreamOverrun()
{
    __atomic_add_fetch(&streamStats.streamOverruns, 1u, __ATOMIC_RELAXED);
}

extern "C" void PortAudioStatsGet(PortAudioStatsSnapshot *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->active = __atomic_load_n(&configStats.active, __ATOMIC_ACQUIRE) != 0;
    out->silentFallback = __atomic_load_n(&configStats.silent, __ATOMIC_RELAXED) != 0;
    out->openDspFallback = __atomic_load_n(&configStats.openDsp, __ATOMIC_RELAXED) != 0;
    out->outputUnderruns = __atomic_load_n(&mixerStats.outputUnderruns, __ATOMIC_RELAXED);
    out->mixerPasses = __atomic_load_n(&mixerStats.mixerPasses, __ATOMIC_RELAXED);
    out->mixerBlocks = __atomic_load_n(&mixerStats.mixerBlocks, __ATOMIC_RELAXED);
    out->mixerMaxUs = __atomic_load_n(&mixerStats.mixerMaxUs, __ATOMIC_RELAXED);
    out->streamRefills = __atomic_load_n(&streamStats.streamRefills, __ATOMIC_RELAXED);
    out->streamShortRefills = __atomic_load_n(&streamStats.streamShortRefills, __ATOMIC_RELAXED);
    out->streamRefillMaxUs = __atomic_load_n(&streamStats.streamRefillMaxUs, __ATOMIC_RELAXED);
    out->streamStarved = __atomic_load_n(&streamStats.streamStarved, __ATOMIC_RELAXED);
    out->streamOverruns = __atomic_load_n(&streamStats.streamOverruns, __ATOMIC_RELAXED);
}

extern "C" void PortAudioStatsFormat(char *buffer, size_t bufferSize)
{
    if (!buffer || !bufferSize)
        return;
    PortAudioStatsSnapshot s;
    PortAudioStatsGet(&s);
    const char *mode = s.silentFallback ? "silent" : (s.openDspFallback ? "opendsp" : "ndsp");
    snprintf(buffer, bufferSize,
             "mode=%s ndspUnderruns=%u mixPasses=%u mixBlocks=%u mixMaxUs=%u streamRefills=%u streamShort=%u "
             "streamRefillMaxUs=%u streamStarved=%u streamOverruns=%u",
             mode, s.outputUnderruns, s.mixerPasses, s.mixerBlocks, s.mixerMaxUs,
             s.streamRefills, s.streamShortRefills, s.streamRefillMaxUs, s.streamStarved, s.streamOverruns);
}

#ifdef GTASA_3DS_RUN_REPORTS
extern "C" unsigned long long PortAudioWaitBegin(void)
{
    return svcGetSystemTick() - suspendedTicks;
}

extern "C" void PortAudioWaitEnd(PortAudioWaitPlace place, unsigned long long start, uint32_t gameMs)
{
    uint32_t us = ClampUs(PortAudioStatsElapsedUs(start + suspendedTicks));
    if (us < WAIT_MIN_US)
        return;
    PortAudioWaitSnapshot &wait = waits[place];
    wait.count++;
    wait.totalUs += us;
    if (us > wait.longestUs) {
        wait.longestUs = us;
        wait.longestAtMs = gameMs;
    }
    waitsChanged = true;
}

extern "C" void PortAudioWaitSuspended(unsigned long long pumpStart)
{
    suspendedTicks = svcGetSystemTick() - pumpStart;
}

extern "C" void PortAudioWaitGet(PortAudioWaitPlace place, PortAudioWaitSnapshot *out)
{
    *out = waits[place];
}

extern "C" void PortAudioWaitsFormat(char *buffer, size_t bufferSize)
{
    snprintf(buffer, bufferSize, "none");
    size_t used = 0;
    for (int i = 0; i < PORT_AUDIO_WAIT_PLACES && used < bufferSize; i++) {
        const PortAudioWaitSnapshot &wait = waits[i];
        if (!wait.count)
            continue;
        unsigned long totalTenths = (unsigned long)(wait.totalUs / 100);
        unsigned long longestTenths = wait.longestUs / 100;
        used += (size_t)snprintf(buffer + used, bufferSize - used, "%s%s=%lu/%lu.%lu/%lu.%lu@%lu", used ? " " : "",
                                 waitNames[i], (unsigned long)wait.count, totalTenths / 10, totalTenths % 10,
                                 longestTenths / 10, longestTenths % 10, (unsigned long)wait.longestAtMs);
    }
}

extern "C" void PortAudioWaitsReport(const char *label)
{
    if (!label && !waitsChanged)
        return;
    waitsChanged = false;
    char detail[560];
    size_t used = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    PortAudioWaitsFormat(detail + used, sizeof(detail) - used);
    PortDiagReport(label ? "audio waits snap" : "audio waits", detail);
}
#endif

extern "C" void PortAudioStatsReport()
{
#ifdef GTASA_3DS_RUN_REPORTS
    if (!__atomic_load_n(&configStats.active, __ATOMIC_ACQUIRE))
        return;
    char detail[256];
    PortAudioStatsFormat(detail, sizeof(detail));
    PortDiagReport("audio stats", detail);
    PortAudioWaitsReport(NULL);
#endif
}
