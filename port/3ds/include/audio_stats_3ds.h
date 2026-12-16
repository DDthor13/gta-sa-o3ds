#ifndef GTASA_3DS_AUDIO_STATS_H
#define GTASA_3DS_AUDIO_STATS_H

#include <stddef.h>
#include <stdint.h>

// Bounded audio mixer and stream counter snapshot for periodic diagnostics.
// - distinguishes NDSP output underruns from stream starvation
// - reported periodically through PortDiagReport, never per frame
struct PortAudioStatsSnapshot {
    bool active;
    bool silentFallback;
    bool openDspFallback;
    uint32_t outputUnderruns;
    uint32_t mixerPasses;
    uint32_t mixerBlocks;
    uint32_t mixerMaxUs;
    uint32_t streamRefills;
    uint32_t streamShortRefills;
    uint32_t streamRefillMaxUs;
    uint32_t streamStarved;
    // Count of times the playback cursor overtook the refilled ring slot.
    uint32_t streamOverruns;
};

#ifdef __cplusplus
extern "C" {
#endif

void PortAudioStreamReadEnter(void);
void PortAudioStreamReadLeave(void);
bool PortAudioStreamReading(void);
void PortAudioStatsInit(bool silentFallback, bool openDspFallback);
void PortAudioStatsOutputPrimed();
unsigned long long PortAudioStatsNow();
unsigned long long PortAudioStatsElapsedUs(unsigned long long startTick);
void PortAudioStatsOutputService(unsigned int readyBefore, unsigned int mixedBlocks, unsigned int totalBuffers,
                                 unsigned long long mixUs);
void PortAudioStatsStreamRefill(unsigned long long refillUs, unsigned long bytesRead, unsigned long bytesWanted);
void PortAudioStatsStreamStarved();
void PortAudioStatsStreamOverrun();
void PortAudioStatsGet(PortAudioStatsSnapshot *out);
void PortAudioStatsFormat(char *buffer, size_t bufferSize);
void PortAudioStatsReport();

#ifdef __cplusplus
}
#endif

#endif
