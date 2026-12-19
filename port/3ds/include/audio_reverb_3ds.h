#ifndef GTASA_3DS_AUDIO_REVERB_H
#define GTASA_3DS_AUDIO_REVERB_H

#include <stddef.h>
#include <stdint.h>

// Lightweight Core 2 Schroeder/Freeverb wet bus for EAX 4.0 environmental acoustics.
enum {
    PORT_AUDIO_REVERB_SAMPLE_RATE = 32728,
    PORT_AUDIO_REVERB_ENV_COUNT = 26,
    PORT_AUDIO_REVERB_ROOM_MIN_MB = -10000,
    PORT_AUDIO_REVERB_ROOM_MAX_MB = 0,
    PORT_AUDIO_REVERB_SOURCE_MIN_MB = -10000,
    PORT_AUDIO_REVERB_SOURCE_MAX_MB = 1000,
    PORT_AUDIO_REVERB_COMBS_PER_CH = 4,
    PORT_AUDIO_REVERB_ALLPASS_PER_CH = 2,
    PORT_AUDIO_REVERB_PREDELAY_MAX = 1312,
    PORT_AUDIO_REVERB_COMB_L0 = 829,
    PORT_AUDIO_REVERB_COMB_L1 = 947,
    PORT_AUDIO_REVERB_COMB_L2 = 1091,
    PORT_AUDIO_REVERB_COMB_L3 = 1223,
    PORT_AUDIO_REVERB_COMB_R0 = 853,
    PORT_AUDIO_REVERB_COMB_R1 = 967,
    PORT_AUDIO_REVERB_COMB_R2 = 1109,
    PORT_AUDIO_REVERB_COMB_R3 = 1249,
    PORT_AUDIO_REVERB_AP_L0 = 167,
    PORT_AUDIO_REVERB_AP_L1 = 419,
    PORT_AUDIO_REVERB_AP_R0 = 181,
    PORT_AUDIO_REVERB_AP_R1 = 433
};

struct PortAudioReverbPreset {
    int32_t defaultRoomMb;
    float gainHF;
    float decayTime;
    float decayHFRatio;
    float wetScale;
    float preDelaySec;
};

struct PortAudioReverb3ds {
    float preDelayBuf[PORT_AUDIO_REVERB_PREDELAY_MAX];
    float combL0[PORT_AUDIO_REVERB_COMB_L0];
    float combL1[PORT_AUDIO_REVERB_COMB_L1];
    float combL2[PORT_AUDIO_REVERB_COMB_L2];
    float combL3[PORT_AUDIO_REVERB_COMB_L3];
    float combR0[PORT_AUDIO_REVERB_COMB_R0];
    float combR1[PORT_AUDIO_REVERB_COMB_R1];
    float combR2[PORT_AUDIO_REVERB_COMB_R2];
    float combR3[PORT_AUDIO_REVERB_COMB_R3];
    float apL0[PORT_AUDIO_REVERB_AP_L0];
    float apL1[PORT_AUDIO_REVERB_AP_L1];
    float apR0[PORT_AUDIO_REVERB_AP_R0];
    float apR1[PORT_AUDIO_REVERB_AP_R1];

    uint16_t preDelayWrite;
    uint16_t preDelaySamples;
    uint16_t targetPreDelaySamples;
    uint16_t combIdxL[PORT_AUDIO_REVERB_COMBS_PER_CH];
    uint16_t combIdxR[PORT_AUDIO_REVERB_COMBS_PER_CH];
    uint16_t apIdxL[PORT_AUDIO_REVERB_ALLPASS_PER_CH];
    uint16_t apIdxR[PORT_AUDIO_REVERB_ALLPASS_PER_CH];

    float combLpL[PORT_AUDIO_REVERB_COMBS_PER_CH];
    float combLpR[PORT_AUDIO_REVERB_COMBS_PER_CH];
    float combFeedbackL[PORT_AUDIO_REVERB_COMBS_PER_CH];
    float combFeedbackR[PORT_AUDIO_REVERB_COMBS_PER_CH];

    float inputLpState;
    float inputLpCoeff;
    float inputDrive;
    float combDamp;
    float targetWetGain;
    float currentWetGain;

    uint32_t environment;
    int32_t roomMb;
    uint32_t silentSamples;
    bool tailActive;
    bool buffersClean;
};

struct PortAudioReverbPending {
    uint32_t stagedEnvironment;
    uint32_t environment;
    int32_t roomMb;
    uint32_t gen;
};

// Convert EAX millibels (-10000..+1000) to linear amplitude gain.
float PortAudioReverbGainFromMb(int32_t mb, int32_t minMb, int32_t maxMb);

// Return the static acoustic preset for an EAX 4.0 environment index (0..25).
const PortAudioReverbPreset *PortAudioReverbGetPreset(uint32_t environment);

// Initialize or clear all reverb delay lines and reset to dry bypass.
void PortAudioReverbInit(PortAudioReverb3ds *state);

// Clear delay lines and filter history while keeping the active reverb preset.
void PortAudioReverbReset(PortAudioReverb3ds *state);

// Apply an EAX environment preset and room depth in millibels.
void PortAudioReverbConfigure(PortAudioReverb3ds *state, uint32_t environment, int32_t roomMb);

// Initialize staged EAX environment and room state to dry bypass.
void PortAudioReverbPendingInit(PortAudioReverbPending *pending);

// Stage an EAX environment index without altering active room depth or generation.
bool PortAudioReverbPendingSetEnvironment(PortAudioReverbPending *pending, uint32_t environment);

// Commit the staged EAX environment and room depth together as one update.
bool PortAudioReverbPendingSetRoom(PortAudioReverbPending *pending, int32_t roomMb);

// Run one sample through a unity-gain Schroeder allpass diffuser.
static inline float PortAudioReverbAllpassStep(float input, float *buffer, uint16_t length, uint16_t *index)
{
    uint16_t idx = *index;
    float delayed = buffer[idx];
    float out = delayed - 0.5f * input;
    buffer[idx] = input + 0.5f * out;
    idx++;
    if (idx >= length)
        idx = 0;
    *index = idx;
    return out;
}

// Return true when buffers should accumulate mono 3D wet send samples.
bool PortAudioReverbAcceptsSend(const PortAudioReverb3ds *state);

// Return true when the wet bus must run (active send or decaying tail).
bool PortAudioReverbIsActive(const PortAudioReverb3ds *state);

// Process mono wet send samples and add stereo wet return into interleaved output.
// Returns true if DSP ran, or false when completely bypassed at zero CPU cost.
bool PortAudioReverbProcessBlock(PortAudioReverb3ds *state, const float *monoSend, float *stereoOut,
                                 unsigned int frames);

#endif
