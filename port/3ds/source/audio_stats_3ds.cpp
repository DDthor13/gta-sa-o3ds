// task-7.6: bounded audio output and stream counters
#include <3ds.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"

#include <stdio.h>
#include <string.h>

namespace {

volatile int statsActive;
volatile int statsSilent;
volatile int statsPrimed;
volatile uint32_t outputUnderruns;
volatile uint32_t mixerPasses;
volatile uint32_t mixerBlocks;
volatile uint32_t mixerMaxUs;
volatile uint32_t streamRefills;
volatile uint32_t streamShortRefills;
volatile uint32_t streamRefillMaxUs;
volatile uint32_t streamStarved;
volatile uint32_t streamOverruns;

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

extern "C" void PortAudioStatsInit(bool silentFallback)
{
    __atomic_store_n(&statsSilent, silentFallback ? 1 : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&statsPrimed, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&outputUnderruns, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerPasses, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerBlocks, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&mixerMaxUs, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamRefills, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamShortRefills, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamRefillMaxUs, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamStarved, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&streamOverruns, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&statsActive, 1, __ATOMIC_RELEASE);
}

extern "C" void PortAudioStatsOutputPrimed()
{
    __atomic_store_n(&statsPrimed, 1, __ATOMIC_RELEASE);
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
    bool silent = __atomic_load_n(&statsSilent, __ATOMIC_RELAXED) != 0;
    bool primed = __atomic_load_n(&statsPrimed, __ATOMIC_ACQUIRE) != 0;
    // Post-start NDSP queue empty: every wave buffer already drained
    if (!silent && primed && totalBuffers > 0 && readyBefore >= totalBuffers)
        __atomic_add_fetch(&outputUnderruns, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&mixerPasses, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&mixerBlocks, (uint32_t)mixedBlocks, __ATOMIC_RELAXED);
    RaiseMax(&mixerMaxUs, ClampUs(mixUs));
}

extern "C" void PortAudioStatsStreamRefill(unsigned long long refillUs, unsigned long bytesRead,
                                           unsigned long bytesWanted)
{
    __atomic_add_fetch(&streamRefills, 1u, __ATOMIC_RELAXED);
    if (bytesRead < bytesWanted)
        __atomic_add_fetch(&streamShortRefills, 1u, __ATOMIC_RELAXED);
    RaiseMax(&streamRefillMaxUs, ClampUs(refillUs));
}

extern "C" void PortAudioStatsStreamStarved()
{
    __atomic_add_fetch(&streamStarved, 1u, __ATOMIC_RELAXED);
}

// task-50: ring cursor overtook refilled slot
extern "C" void PortAudioStatsStreamOverrun()
{
    __atomic_add_fetch(&streamOverruns, 1u, __ATOMIC_RELAXED);
}

extern "C" void PortAudioStatsGet(PortAudioStatsSnapshot *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->active = __atomic_load_n(&statsActive, __ATOMIC_ACQUIRE) != 0;
    out->silentFallback = __atomic_load_n(&statsSilent, __ATOMIC_RELAXED) != 0;
    out->outputUnderruns = __atomic_load_n(&outputUnderruns, __ATOMIC_RELAXED);
    out->mixerPasses = __atomic_load_n(&mixerPasses, __ATOMIC_RELAXED);
    out->mixerBlocks = __atomic_load_n(&mixerBlocks, __ATOMIC_RELAXED);
    out->mixerMaxUs = __atomic_load_n(&mixerMaxUs, __ATOMIC_RELAXED);
    out->streamRefills = __atomic_load_n(&streamRefills, __ATOMIC_RELAXED);
    out->streamShortRefills = __atomic_load_n(&streamShortRefills, __ATOMIC_RELAXED);
    out->streamRefillMaxUs = __atomic_load_n(&streamRefillMaxUs, __ATOMIC_RELAXED);
    out->streamStarved = __atomic_load_n(&streamStarved, __ATOMIC_RELAXED);
    out->streamOverruns = __atomic_load_n(&streamOverruns, __ATOMIC_RELAXED);
}

extern "C" void PortAudioStatsFormat(char *buffer, size_t bufferSize)
{
    if (!buffer || !bufferSize)
        return;
    PortAudioStatsSnapshot s;
    PortAudioStatsGet(&s);
    // task-50: superseded, no streamOverruns field
    // snprintf(buffer, bufferSize,
    //          "mode=%s ndspUnderruns=%u mixPasses=%u mixBlocks=%u mixMaxUs=%u streamRefills=%u streamShort=%u "
    //          "streamRefillMaxUs=%u streamStarved=%u",
    //          s.silentFallback ? "silent" : "ndsp", s.outputUnderruns, s.mixerPasses, s.mixerBlocks, s.mixerMaxUs,
    //          s.streamRefills, s.streamShortRefills, s.streamRefillMaxUs, s.streamStarved);
    snprintf(buffer, bufferSize,
             "mode=%s ndspUnderruns=%u mixPasses=%u mixBlocks=%u mixMaxUs=%u streamRefills=%u streamShort=%u "
             "streamRefillMaxUs=%u streamStarved=%u streamOverruns=%u",
             s.silentFallback ? "silent" : "ndsp", s.outputUnderruns, s.mixerPasses, s.mixerBlocks, s.mixerMaxUs,
             s.streamRefills, s.streamShortRefills, s.streamRefillMaxUs, s.streamStarved, s.streamOverruns);
}

extern "C" void PortAudioStatsReport()
{
    if (!__atomic_load_n(&statsActive, __ATOMIC_ACQUIRE))
        return;
    char detail[256];
    PortAudioStatsFormat(detail, sizeof(detail));
    PortDiagReport("audio stats", detail);
}
