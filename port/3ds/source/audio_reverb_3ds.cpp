#include "audio_reverb_3ds.h"

#include <math.h>
#include <string.h>

namespace {

const float ALLPASS_FEEDBACK = 0.5f;
const float STEREO_FOCUS_MAIN = 0.78f;
const float STEREO_FOCUS_CROSS = 0.22f;
const float INPUT_CLAMP = 65536.0f;
const float OUTPUT_CLAMP = 28000.0f;
const float SILENCE_PEAK = 0.05f;
const float DENORMAL_FLOOR = 1e-6f;
const float WET_GAIN_EPSILON = 1e-4f;
// Exceed maximum pre-delay + comb + allpass transit before declaring silence.
const uint32_t TAIL_SILENCE_SAMPLES =
    PORT_AUDIO_REVERB_PREDELAY_MAX + PORT_AUDIO_REVERB_COMB_R3 + PORT_AUDIO_REVERB_AP_R1 + 512u;

const uint16_t kCombLenL[PORT_AUDIO_REVERB_COMBS_PER_CH] = {
    PORT_AUDIO_REVERB_COMB_L0,
    PORT_AUDIO_REVERB_COMB_L1,
    PORT_AUDIO_REVERB_COMB_L2,
    PORT_AUDIO_REVERB_COMB_L3,
};

const uint16_t kCombLenR[PORT_AUDIO_REVERB_COMBS_PER_CH] = {
    PORT_AUDIO_REVERB_COMB_R0,
    PORT_AUDIO_REVERB_COMB_R1,
    PORT_AUDIO_REVERB_COMB_R2,
    PORT_AUDIO_REVERB_COMB_R3,
};

const uint16_t kApLenL[PORT_AUDIO_REVERB_ALLPASS_PER_CH] = {
    PORT_AUDIO_REVERB_AP_L0,
    PORT_AUDIO_REVERB_AP_L1,
};

const uint16_t kApLenR[PORT_AUDIO_REVERB_ALLPASS_PER_CH] = {
    PORT_AUDIO_REVERB_AP_R0,
    PORT_AUDIO_REVERB_AP_R1,
};

// Creative EAX 4.0 environment presets mapped to decay, damping, wet level, and pre-delay.
const PortAudioReverbPreset kPresets[PORT_AUDIO_REVERB_ENV_COUNT] = {
    {-1000, 0.8913f, 1.49f, 0.83f, 0.70f, 0.018f},  // 0  GENERIC
    {-1000, 0.0010f, 0.17f, 0.10f, 0.72f, 0.003f},  // 1  PADDEDCELL
    {-1000, 0.5929f, 0.40f, 0.83f, 0.62f, 0.005f},  // 2  ROOM
    {-1000, 0.2512f, 1.49f, 0.54f, 1.15f, 0.018f},  // 3  BATHROOM
    {-1000, 0.0010f, 0.50f, 0.10f, 0.30f, 0.007f},  // 4  LIVINGROOM
    {-1000, 0.7079f, 2.31f, 0.64f, 0.74f, 0.029f},  // 5  STONEROOM
    {-1000, 0.5781f, 4.32f, 0.59f, 0.56f, 0.040f},  // 6  AUDITORIUM
    {-1000, 0.5623f, 3.92f, 0.70f, 0.64f, 0.040f},  // 7  CONCERTHALL
    {-1000, 1.0000f, 2.91f, 1.00f, 0.62f, 0.037f},  // 8  CAVE
    {-1000, 0.4477f, 7.24f, 0.33f, 0.66f, 0.040f},  // 9  ARENA
    {-1000, 0.3162f, 10.05f, 0.23f, 0.84f, 0.040f}, // 10 HANGAR
    {-1000, 0.0100f, 0.30f, 0.10f, 0.22f, 0.032f},  // 11 CARPETEDHALLWAY
    {-1000, 0.7079f, 1.49f, 0.59f, 0.92f, 0.018f},  // 12 HALLWAY
    {-1000, 0.7612f, 2.70f, 0.79f, 0.90f, 0.033f},  // 13 STONECORRIDOR
    {-1000, 0.7328f, 1.49f, 0.86f, 0.66f, 0.018f},  // 14 ALLEY
    {-1000, 0.0224f, 1.49f, 0.54f, 0.48f, 0.040f},  // 15 FOREST
    {-1000, 0.3981f, 1.49f, 0.67f, 0.18f, 0.018f},  // 16 CITY
    {-1000, 0.0562f, 1.49f, 0.21f, 0.20f, 0.040f},  // 17 MOUNTAINS
    {-1000, 0.3162f, 1.49f, 0.83f, 0.92f, 0.040f},  // 18 QUARRY
    {-1000, 0.1000f, 1.49f, 0.50f, 0.14f, 0.040f},  // 19 PLAIN
    {-1000, 1.0000f, 1.65f, 1.00f, 0.32f, 0.020f},  // 20 PARKINGLOT
    {-1000, 0.3162f, 2.81f, 0.14f, 1.25f, 0.035f},  // 21 SEWERPIPE
    {-1000, 0.0100f, 1.49f, 0.10f, 1.45f, 0.018f},  // 22 UNDERWATER
    {-1000, 1.0000f, 8.39f, 1.00f, 1.15f, 0.032f},  // 23 DRUGGED
    {-1000, 0.6310f, 12.00f, 0.56f, 0.42f, 0.040f}, // 24 DIZZY
    {-1000, 0.8404f, 7.56f, 0.91f, 1.05f, 0.040f},  // 25 PSYCHOTIC
};

float ClampFloat(float v, float lo, float hi)
{
    if (!(v == v))
        return 0.0f;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

float FlushSmall(float v)
{
    return (v > -DENORMAL_FLOOR && v < DENORMAL_FLOOR) ? 0.0f : v;
}

void ClearDelayBuffers(PortAudioReverb3ds *state)
{
    memset(state->preDelayBuf, 0, sizeof(state->preDelayBuf));
    memset(state->combL0, 0, sizeof(state->combL0));
    memset(state->combL1, 0, sizeof(state->combL1));
    memset(state->combL2, 0, sizeof(state->combL2));
    memset(state->combL3, 0, sizeof(state->combL3));
    memset(state->combR0, 0, sizeof(state->combR0));
    memset(state->combR1, 0, sizeof(state->combR1));
    memset(state->combR2, 0, sizeof(state->combR2));
    memset(state->combR3, 0, sizeof(state->combR3));
    memset(state->apL0, 0, sizeof(state->apL0));
    memset(state->apL1, 0, sizeof(state->apL1));
    memset(state->apR0, 0, sizeof(state->apR0));
    memset(state->apR1, 0, sizeof(state->apR1));
    memset(state->combLpL, 0, sizeof(state->combLpL));
    memset(state->combLpR, 0, sizeof(state->combLpR));
    state->inputLpState = 0.0f;
    state->silentSamples = 0u;
    state->tailActive = false;
    state->buffersClean = true;
}

float ComputeCombFeedback(uint16_t delaySamples, float decayTime)
{
    const float clampedDecay = ClampFloat(decayTime, 0.15f, 12.0f);
    const float exponent = -3.0f * (float)delaySamples / ((float)PORT_AUDIO_REVERB_SAMPLE_RATE * clampedDecay);
    const float g = powf(10.0f, exponent);
    return ClampFloat(g, 0.15f, 0.985f);
}

}  // namespace

float PortAudioReverbGainFromMb(int32_t mb, int32_t minMb, int32_t maxMb)
{
    if (mb <= minMb)
        return 0.0f;
    if (mb > maxMb)
        mb = maxMb;
    if (mb == 0)
        return 1.0f;
    return powf(10.0f, (float)mb / 2000.0f);
}

const PortAudioReverbPreset *PortAudioReverbGetPreset(uint32_t environment)
{
    if (environment >= PORT_AUDIO_REVERB_ENV_COUNT)
        return &kPresets[0];
    return &kPresets[environment];
}

void PortAudioReverbInit(PortAudioReverb3ds *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->buffersClean = true;
    PortAudioReverbConfigure(state, 0u, PORT_AUDIO_REVERB_ROOM_MIN_MB);
    state->currentWetGain = 0.0f;
}

void PortAudioReverbConfigure(PortAudioReverb3ds *state, uint32_t environment, int32_t roomMb)
{
    if (!state)
        return;
    if (environment >= PORT_AUDIO_REVERB_ENV_COUNT)
        environment = 0u;
    if (roomMb < PORT_AUDIO_REVERB_ROOM_MIN_MB)
        roomMb = PORT_AUDIO_REVERB_ROOM_MIN_MB;
    if (roomMb > PORT_AUDIO_REVERB_ROOM_MAX_MB)
        roomMb = PORT_AUDIO_REVERB_ROOM_MAX_MB;

    const PortAudioReverbPreset *preset = &kPresets[environment];
    state->environment = environment;
    state->roomMb = roomMb;

    const float roomGain =
        PortAudioReverbGainFromMb(roomMb, PORT_AUDIO_REVERB_ROOM_MIN_MB, PORT_AUDIO_REVERB_ROOM_MAX_MB);
    state->targetWetGain = roomGain * preset->wetScale;
    if (state->targetWetGain < WET_GAIN_EPSILON)
        state->targetWetGain = 0.0f;

    // Shape high-frequency input absorption and feedback damping from preset parameters.
    const float hf = ClampFloat(preset->gainHF, 0.001f, 1.0f);
    state->inputLpCoeff = ClampFloat((1.0f - sqrtf(hf)) * 0.86f, 0.0f, 0.84f);

    const float hfRatio = ClampFloat(preset->decayHFRatio, 0.10f, 1.0f);
    state->combDamp = ClampFloat((1.0f - hfRatio) * 0.65f, 0.04f, 0.62f);

    float fbSum = 0.0f;
    for (int i = 0; i < PORT_AUDIO_REVERB_COMBS_PER_CH; i++) {
        state->combFeedbackL[i] = ComputeCombFeedback(kCombLenL[i], preset->decayTime);
        state->combFeedbackR[i] = ComputeCombFeedback(kCombLenR[i], preset->decayTime);
        fbSum += 0.5f * (state->combFeedbackL[i] + state->combFeedbackR[i]);
    }
    const float avgFb = fbSum * 0.25f;
    // Normalize tank energy so long hangar decays do not overpower short rooms.
    const float energyNorm = sqrtf(ClampFloat(1.0f - avgFb * avgFb, 0.03f, 1.0f));
    state->inputDrive = 0.45f * energyNorm;

    int delaySamples = (int)(preset->preDelaySec * (float)PORT_AUDIO_REVERB_SAMPLE_RATE + 0.5f);
    if (delaySamples < 1)
        delaySamples = 1;
    if (delaySamples >= PORT_AUDIO_REVERB_PREDELAY_MAX)
        delaySamples = PORT_AUDIO_REVERB_PREDELAY_MAX - 1;
    state->preDelaySamples = (uint16_t)delaySamples;
}

bool PortAudioReverbAcceptsSend(const PortAudioReverb3ds *state)
{
    if (!state)
        return false;
    return state->targetWetGain > 0.0f || state->currentWetGain > WET_GAIN_EPSILON;
}

bool PortAudioReverbIsActive(const PortAudioReverb3ds *state)
{
    if (!state)
        return false;
    return state->targetWetGain > 0.0f || state->currentWetGain > WET_GAIN_EPSILON || state->tailActive;
}

bool PortAudioReverbProcessBlock(PortAudioReverb3ds *state, const float *monoSend, float *stereoOut,
                                 unsigned int frames)
{
    if (!state || !stereoOut || frames == 0u)
        return false;

    const bool dryTarget = state->targetWetGain <= 0.0f;
    if (dryTarget && state->currentWetGain <= WET_GAIN_EPSILON && !state->tailActive) {
        state->currentWetGain = 0.0f;
        return false;
    }

    // Check whether incoming wet send carries audible signal before waking an idle tank.
    float sendPeak = 0.0f;
    if (monoSend && !dryTarget) {
        for (unsigned int i = 0; i < frames; i++) {
            float a = fabsf(monoSend[i]);
            if (a > sendPeak)
                sendPeak = a;
        }
    }
    if (sendPeak < SILENCE_PEAK && !state->tailActive) {
        state->currentWetGain = state->targetWetGain;
        return false;
    }

    float *combBufL[PORT_AUDIO_REVERB_COMBS_PER_CH] = {state->combL0, state->combL1, state->combL2, state->combL3};
    float *combBufR[PORT_AUDIO_REVERB_COMBS_PER_CH] = {state->combR0, state->combR1, state->combR2, state->combR3};
    float *apBufL[PORT_AUDIO_REVERB_ALLPASS_PER_CH] = {state->apL0, state->apL1};
    float *apBufR[PORT_AUDIO_REVERB_ALLPASS_PER_CH] = {state->apR0, state->apR1};

    const float damp = state->combDamp;
    const float dampInv = 1.0f - damp;
    const float inLp = state->inputLpCoeff;
    const float inLpInv = 1.0f - inLp;
    const float drive = dryTarget ? 0.0f : state->inputDrive;

    float wetGain = state->currentWetGain;
    const float wetStep = (state->targetWetGain - wetGain) / (float)frames;

    uint16_t preWrite = state->preDelayWrite;
    const uint16_t preDelay = state->preDelaySamples;
    float lpInState = state->inputLpState;

    float tankPeak = 0.0f;
    state->buffersClean = false;

    for (unsigned int i = 0; i < frames; i++) {
        wetGain += wetStep;

        const float rawIn = (monoSend && !dryTarget) ? ClampFloat(monoSend[i], -INPUT_CLAMP, INPUT_CLAMP) : 0.0f;
        lpInState = rawIn * inLpInv + lpInState * inLp;

        // Pre-delay ring introduces room/hall/tunnel early-reflection onset timing.
        int preRead = (int)preWrite - (int)preDelay;
        if (preRead < 0)
            preRead += PORT_AUDIO_REVERB_PREDELAY_MAX;
        const float delayed = state->preDelayBuf[preRead];
        state->preDelayBuf[preWrite] = lpInState * drive;
        preWrite++;
        if (preWrite >= PORT_AUDIO_REVERB_PREDELAY_MAX)
            preWrite = 0;

        // Four damped Schroeder comb filters per channel with stereo delay spread.
        float sumL = 0.0f;
        float sumR = 0.0f;
        for (int c = 0; c < PORT_AUDIO_REVERB_COMBS_PER_CH; c++) {
            uint16_t idxL = state->combIdxL[c];
            float yL = combBufL[c][idxL];
            float fL = yL * dampInv + state->combLpL[c] * damp;
            state->combLpL[c] = fL;
            combBufL[c][idxL] = delayed + fL * state->combFeedbackL[c];
            idxL++;
            if (idxL >= kCombLenL[c])
                idxL = 0;
            state->combIdxL[c] = idxL;
            sumL += yL;

            uint16_t idxR = state->combIdxR[c];
            float yR = combBufR[c][idxR];
            float fR = yR * dampInv + state->combLpR[c] * damp;
            state->combLpR[c] = fR;
            combBufR[c][idxR] = delayed + fR * state->combFeedbackR[c];
            idxR++;
            if (idxR >= kCombLenR[c])
                idxR = 0;
            state->combIdxR[c] = idxR;
            sumR += yR;
        }

        // Two series allpass diffusers per channel smooth metallic comb echoes.
        float diffL = sumL * 0.5f;
        float diffR = sumR * 0.5f;
        for (int a = 0; a < PORT_AUDIO_REVERB_ALLPASS_PER_CH; a++) {
            uint16_t idxL = state->apIdxL[a];
            float bufL = apBufL[a][idxL];
            apBufL[a][idxL] = diffL + bufL * ALLPASS_FEEDBACK;
            diffL = bufL - diffL;
            idxL++;
            if (idxL >= kApLenL[a])
                idxL = 0;
            state->apIdxL[a] = idxL;

            uint16_t idxR = state->apIdxR[a];
            float bufR = apBufR[a][idxR];
            apBufR[a][idxR] = diffR + bufR * ALLPASS_FEEDBACK;
            diffR = bufR - diffR;
            idxR++;
            if (idxR >= kApLenR[a])
                idxR = 0;
            state->apIdxR[a] = idxR;
        }

        const float absL = fabsf(diffL);
        const float absR = fabsf(diffR);
        if (absL > tankPeak)
            tankPeak = absL;
        if (absR > tankPeak)
            tankPeak = absR;

        // Narrow stereo correlation slightly so tails stay stable on handheld speakers.
        const float wetL = ClampFloat((diffL * STEREO_FOCUS_MAIN + diffR * STEREO_FOCUS_CROSS) * wetGain, -OUTPUT_CLAMP,
                                      OUTPUT_CLAMP);
        const float wetR = ClampFloat((diffR * STEREO_FOCUS_MAIN + diffL * STEREO_FOCUS_CROSS) * wetGain, -OUTPUT_CLAMP,
                                      OUTPUT_CLAMP);
        stereoOut[i * 2] += wetL;
        stereoOut[i * 2 + 1] += wetR;
    }

    state->preDelayWrite = preWrite;
    state->inputLpState = FlushSmall(lpInState);
    for (int c = 0; c < PORT_AUDIO_REVERB_COMBS_PER_CH; c++) {
        state->combLpL[c] = FlushSmall(state->combLpL[c]);
        state->combLpR[c] = FlushSmall(state->combLpR[c]);
    }
    state->currentWetGain = state->targetWetGain;

    if (dryTarget && state->currentWetGain <= WET_GAIN_EPSILON) {
        // Clear delay lines once faded to zero so stale tails never leak later.
        ClearDelayBuffers(state);
        state->currentWetGain = 0.0f;
    } else if (sendPeak < SILENCE_PEAK && tankPeak < SILENCE_PEAK) {
        state->silentSamples += frames;
        if (state->silentSamples >= TAIL_SILENCE_SAMPLES)
            ClearDelayBuffers(state);
        else
            state->tailActive = true;
    } else {
        state->silentSamples = 0u;
        state->tailActive = true;
    }
    return true;
}
