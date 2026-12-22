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

// Places where the game thread waits until the audio stream thread has acted.
enum PortAudioWaitPlace {
    // CAudioEngine::Reset: the radio, or a cutscene or beat track, stops
    PORT_AUDIO_WAIT_RESET_RADIO,
    PORT_AUDIO_WAIT_RESET_TRACK,
    // CAudioEngine::PreloadCutsceneTrack: the radio, or the track before, stops
    PORT_AUDIO_WAIT_CUTSCENE_RADIO,
    PORT_AUDIO_WAIT_CUTSCENE_TRACK,
    // CAECutsceneTrackManager::PreloadCutsceneTrack: the cutscene's track opens
    PORT_AUDIO_WAIT_CUTSCENE_OPEN,
    // CAudioEngine::StopCutsceneTrack: the track of a cutscene or a rhythm challenge stops
    PORT_AUDIO_WAIT_CUTSCENE_STOP,
    // CAudioEngine::PreloadBeatTrack, the mission-passed tune included: as for a cutscene
    PORT_AUDIO_WAIT_BEAT_RADIO,
    PORT_AUDIO_WAIT_BEAT_TRACK,
    // CAudioEngine::StopAmbienceTrack: the ambience track stops before one of the above
    PORT_AUDIO_WAIT_AMBIENCE_STOP,
    // CAERadioTrackManager::Service: a skipped user track stops
    PORT_AUDIO_WAIT_USER_SKIP,
    // CAEStreamThread::PlayTrack and StopTrack: the request lock, inside the waits above too
    PORT_AUDIO_WAIT_REQUEST_LOCK,
    // CUserTracksStuff::InitializeUtrax: a track being opened, then the user track lock
    PORT_AUDIO_WAIT_USER_TRACKS,
    PORT_AUDIO_WAIT_PLACES
};

struct PortAudioWaitSnapshot {
    uint32_t count;
    uint32_t longestUs;
    // Game clock at the end of the longest wait, in milliseconds.
    uint32_t longestAtMs;
    uint64_t totalUs;
};

#ifdef __cplusplus
extern "C" {
#endif

#ifdef GTASA_3DS_RUN_REPORTS
// Waits of the game thread, kept in memory and written with the periodic statistics:
// - called on the game thread only
// - the clock leaves out the time spent in the HOME Menu or asleep
// - a pass under a tenth of a millisecond found nothing to wait for and is not counted
unsigned long long PortAudioWaitBegin(void);
void PortAudioWaitEnd(PortAudioWaitPlace place, unsigned long long start, uint32_t gameMs);
// Leaves out the time since pumpStart, in which the game was suspended.
void PortAudioWaitSuspended(unsigned long long pumpStart);
void PortAudioWaitGet(PortAudioWaitPlace place, PortAudioWaitSnapshot *out);
// One entry for each place that has waited: name=count/total/longest@game time, in milliseconds.
void PortAudioWaitsFormat(char *buffer, size_t bufferSize);
// Writes the waits since the start of the run:
// - with the label of a snap
// - without a label, only when they have changed since the last line
void PortAudioWaitsReport(const char *label);
#else
static inline unsigned long long PortAudioWaitBegin(void) { return 0; }
static inline void PortAudioWaitEnd(PortAudioWaitPlace, unsigned long long, uint32_t) {}
static inline void PortAudioWaitSuspended(unsigned long long) {}
static inline void PortAudioWaitsReport(const char *) {}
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

// Bracket one wait of the game thread; the file that uses them includes Timer.h.
#define PORT_AUDIO_WAIT_BEGIN(name) const unsigned long long name = PortAudioWaitBegin()
#define PORT_AUDIO_WAIT_END(name, place) PortAudioWaitEnd(place, name, CTimer::GetTimeInMilliseconds())

#endif
