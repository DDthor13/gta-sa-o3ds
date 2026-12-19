#include "audio_reverb_3ds.h"

#include <math.h>
#include <string.h>

namespace {

const float ROOM_WET_CEILING = 0.78f;
const float ROOM_WET_DB_DIVISOR = 6500.0f;
const float EARLY_REFLECTION_MIX = 0.62f;
const float STEREO_FOCUS_MAIN = 0.78f;
const float STEREO_FOCUS_CROSS = 0.22f;
const float INPUT_CLAMP = 65536.0f;
const float WET_SOFT_KNEE = 18000.0f;
const float OUTPUT_CLAMP = 28000.0f;
const float SILENCE_PEAK = 0.05f;
const float DENORMAL_FLOOR = 1e-6f;
const float ANTI_DENORMAL_OFFSET = 1e-18f;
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

// Creative EAX 4.0 environment presets mapped to decay, damping, wet level, and pre-delay.
const PortAudioReverbPreset kPresets[PORT_AUDIO_REVERB_ENV_COUNT] = {
    {-1000, 0.8913f, 1.49f, 0.83f, 0.70f, 0.018f},  // 0  GENERIC
    {-1000, 0.0010f, 0.17f, 0.10f, 0.72f, 0.003f},  // 1  PADDEDCELL
    {-1000, 0.5929f, 0.40f, 0.83f, 0.72f, 0.005f},  // 2  ROOM
    {-1000, 0.2512f, 1.49f, 0.54f, 1.05f, 0.018f},  // 3  BATHROOM
    {-1000, 0.0010f, 0.50f, 0.10f, 0.50f, 0.007f},  // 4  LIVINGROOM
    {-1000, 0.7079f, 2.31f, 0.64f, 0.95f, 0.029f},  // 5  STONEROOM
    {-1000, 0.5781f, 4.32f, 0.59f, 0.65f, 0.040f},  // 6  AUDITORIUM
    {-1000, 0.5623f, 3.92f, 0.70f, 0.72f, 0.040f},  // 7  CONCERTHALL
    {-1000, 1.0000f, 2.91f, 1.00f, 0.72f, 0.037f},  // 8  CAVE
    {-1000, 0.4477f, 7.24f, 0.33f, 0.90f, 0.040f},  // 9  ARENA
    {-1000, 0.3162f, 10.05f, 0.23f, 1.10f, 0.040f}, // 10 HANGAR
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
    {-1000, 0.3162f, 2.81f, 0.14f, 0.95f, 0.035f},  // 21 SEWERPIPE
    {-1000, 0.0100f, 1.49f, 0.10f, 0.90f, 0.018f},  // 22 UNDERWATER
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

// Compress rare wet-bus peaks smoothly above the knee to prevent harsh clipping.
float SoftLimitWet(float v)
{
    if (!(v == v))
        return 0.0f;
    const float av = fabsf(v);
    if (av <= WET_SOFT_KNEE)
        return v;
    const float excess = av - WET_SOFT_KNEE;
    const float span = OUTPUT_CLAMP - WET_SOFT_KNEE;
    const float limited = WET_SOFT_KNEE + (excess * span) / (excess + span);
    return v < 0.0f ? -limited : limited;
}

float ComputeRoomWetGain(int32_t roomMb)
{
    if (roomMb <= PORT_AUDIO_REVERB_ROOM_MIN_MB)
        return 0.0f;
    if (roomMb >= PORT_AUDIO_REVERB_ROOM_MAX_MB)
        return ROOM_WET_CEILING;
    // Compress millibel depth perceptually so deep zones stay audible without clipping.
    return ROOM_WET_CEILING * powf(10.0f, (float)roomMb / ROOM_WET_DB_DIVISOR);
}

uint16_t ComputeEarlyRightDelay(uint16_t preDelay)
{
    if (preDelay <= 2u)
        return 1u;
    uint16_t rightDelay = (uint16_t)((preDelay * 3u) / 4u);
    if (rightDelay < 1u)
        rightDelay = 1u;
    if (rightDelay >= preDelay)
        rightDelay = (uint16_t)(preDelay - 1u);
    return rightDelay;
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
    state->preDelaySamples = state->targetPreDelaySamples;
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

void PortAudioReverbReset(PortAudioReverb3ds *state)
{
    if (!state)
        return;
    ClearDelayBuffers(state);
    state->preDelayWrite = 0u;
    memset(state->combIdxL, 0, sizeof(state->combIdxL));
    memset(state->combIdxR, 0, sizeof(state->combIdxR));
    memset(state->apIdxL, 0, sizeof(state->apIdxL));
    memset(state->apIdxR, 0, sizeof(state->apIdxR));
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

    const float roomGain = ComputeRoomWetGain(roomMb);
    state->targetWetGain = roomGain * preset->wetScale;
    if (state->targetWetGain < WET_GAIN_EPSILON)
        state->targetWetGain = 0.0f;

    // Shape high-frequency input absorption and feedback damping from preset parameters.
    const float hf = ClampFloat(preset->gainHF, 0.001f, 1.0f);
    const float maxLp = (environment == 22u) ? 0.78f : 0.72f;
    state->inputLpCoeff = ClampFloat((1.0f - sqrtf(hf)) * 0.78f, 0.0f, maxLp);

    const float hfRatio = ClampFloat(preset->decayHFRatio, 0.10f, 1.0f);
    state->combDamp = ClampFloat((1.0f - hfRatio) * 0.65f, 0.04f, 0.62f);

    float fbSum = 0.0f;
    for (int i = 0; i < PORT_AUDIO_REVERB_COMBS_PER_CH; i++) {
        state->combFeedbackL[i] = ComputeCombFeedback(kCombLenL[i], preset->decayTime);
        state->combFeedbackR[i] = ComputeCombFeedback(kCombLenR[i], preset->decayTime);
        fbSum += 0.5f * (state->combFeedbackL[i] + state->combFeedbackR[i]);
    }
    const float avgFb = fbSum * 0.25f;
    // Preserve transient tail loudness in large spaces while relying on soft limiting.
    const float energyNorm = sqrtf(ClampFloat(1.0f - avgFb * avgFb, 0.03f, 1.0f));
    state->inputDrive = 0.74f * powf(energyNorm, 0.35f);

    int delaySamples = (int)(preset->preDelaySec * (float)PORT_AUDIO_REVERB_SAMPLE_RATE + 0.5f);
    if (delaySamples < 1)
        delaySamples = 1;
    if (delaySamples >= PORT_AUDIO_REVERB_PREDELAY_MAX)
        delaySamples = PORT_AUDIO_REVERB_PREDELAY_MAX - 1;
    state->targetPreDelaySamples = (uint16_t)delaySamples;
    if (state->buffersClean || state->preDelaySamples == 0u)
        state->preDelaySamples = state->targetPreDelaySamples;
}

void PortAudioReverbPendingInit(PortAudioReverbPending *pending)
{
    if (!pending)
        return;
    pending->stagedEnvironment = 0u;
    pending->environment = 0u;
    pending->roomMb = PORT_AUDIO_REVERB_ROOM_MIN_MB;
    pending->gen = 0u;
}

bool PortAudioReverbPendingSetEnvironment(PortAudioReverbPending *pending, uint32_t environment)
{
    if (!pending || environment >= PORT_AUDIO_REVERB_ENV_COUNT)
        return false;
    pending->stagedEnvironment = environment;
    return true;
}

bool PortAudioReverbPendingSetRoom(PortAudioReverbPending *pending, int32_t roomMb)
{
    if (!pending || roomMb < PORT_AUDIO_REVERB_ROOM_MIN_MB || roomMb > PORT_AUDIO_REVERB_ROOM_MAX_MB)
        return false;
    pending->environment = pending->stagedEnvironment;
    pending->roomMb = roomMb;
    pending->gen++;
    return true;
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
        state->preDelaySamples = state->targetPreDelaySamples;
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
        state->preDelaySamples = state->targetPreDelaySamples;
        return false;
    }

    float * const preBuf = state->preDelayBuf;
    float * const combL0 = state->combL0;
    float * const combL1 = state->combL1;
    float * const combL2 = state->combL2;
    float * const combL3 = state->combL3;
    float * const combR0 = state->combR0;
    float * const combR1 = state->combR1;
    float * const combR2 = state->combR2;
    float * const combR3 = state->combR3;
    float * const apL0 = state->apL0;
    float * const apL1 = state->apL1;
    float * const apR0 = state->apR0;
    float * const apR1 = state->apR1;

    // Hoist indices, filter state, and feedback into locals across the sample loop.
    uint16_t cIdxL0 = state->combIdxL[0];
    uint16_t cIdxL1 = state->combIdxL[1];
    uint16_t cIdxL2 = state->combIdxL[2];
    uint16_t cIdxL3 = state->combIdxL[3];
    uint16_t cIdxR0 = state->combIdxR[0];
    uint16_t cIdxR1 = state->combIdxR[1];
    uint16_t cIdxR2 = state->combIdxR[2];
    uint16_t cIdxR3 = state->combIdxR[3];

    float cLpL0 = state->combLpL[0];
    float cLpL1 = state->combLpL[1];
    float cLpL2 = state->combLpL[2];
    float cLpL3 = state->combLpL[3];
    float cLpR0 = state->combLpR[0];
    float cLpR1 = state->combLpR[1];
    float cLpR2 = state->combLpR[2];
    float cLpR3 = state->combLpR[3];

    const float cFbL0 = state->combFeedbackL[0];
    const float cFbL1 = state->combFeedbackL[1];
    const float cFbL2 = state->combFeedbackL[2];
    const float cFbL3 = state->combFeedbackL[3];
    const float cFbR0 = state->combFeedbackR[0];
    const float cFbR1 = state->combFeedbackR[1];
    const float cFbR2 = state->combFeedbackR[2];
    const float cFbR3 = state->combFeedbackR[3];

    uint16_t aIdxL0 = state->apIdxL[0];
    uint16_t aIdxL1 = state->apIdxL[1];
    uint16_t aIdxR0 = state->apIdxR[0];
    uint16_t aIdxR1 = state->apIdxR[1];

    const float damp = state->combDamp;
    const float dampInv = 1.0f - damp;
    const float inLp = state->inputLpCoeff;
    const float inLpInv = 1.0f - inLp;
    const float drive = dryTarget ? 0.0f : state->inputDrive;

    float wetGain = state->currentWetGain;
    const float wetStep = (state->targetWetGain - wetGain) / (float)frames;

    uint16_t preWrite = state->preDelayWrite;
    const uint16_t oldPreL = state->preDelaySamples;
    const uint16_t oldPreR = ComputeEarlyRightDelay(oldPreL);
    const uint16_t newPreL = state->targetPreDelaySamples;
    const uint16_t newPreR = ComputeEarlyRightDelay(newPreL);
    const bool crossfadePre = (oldPreL != newPreL);
    float preMix = 0.0f;
    const float preMixStep = crossfadePre ? (1.0f / (float)frames) : 0.0f;

    float lpInState = state->inputLpState;
    float antiDenormal = ANTI_DENORMAL_OFFSET;
    float tankPeak = 0.0f;
    state->buffersClean = false;

    for (unsigned int i = 0; i < frames; i++) {
        wetGain += wetStep;
        antiDenormal = -antiDenormal;

        const float rawIn = (monoSend && !dryTarget) ? ClampFloat(monoSend[i], -INPUT_CLAMP, INPUT_CLAMP) : 0.0f;
        lpInState = rawIn * inLpInv + lpInState * inLp + antiDenormal;

        // Crossfade pre-delay taps over one block so zone transitions never click.
        float earlyL;
        float earlyR;
        if (!crossfadePre) {
            int readL = (int)preWrite - (int)newPreL;
            if (readL < 0)
                readL += PORT_AUDIO_REVERB_PREDELAY_MAX;
            int readR = (int)preWrite - (int)newPreR;
            if (readR < 0)
                readR += PORT_AUDIO_REVERB_PREDELAY_MAX;
            earlyL = preBuf[readL];
            earlyR = preBuf[readR];
        } else {
            preMix += preMixStep;
            int oldReadL = (int)preWrite - (int)oldPreL;
            if (oldReadL < 0)
                oldReadL += PORT_AUDIO_REVERB_PREDELAY_MAX;
            int oldReadR = (int)preWrite - (int)oldPreR;
            if (oldReadR < 0)
                oldReadR += PORT_AUDIO_REVERB_PREDELAY_MAX;
            int newReadL = (int)preWrite - (int)newPreL;
            if (newReadL < 0)
                newReadL += PORT_AUDIO_REVERB_PREDELAY_MAX;
            int newReadR = (int)preWrite - (int)newPreR;
            if (newReadR < 0)
                newReadR += PORT_AUDIO_REVERB_PREDELAY_MAX;
            earlyL = preBuf[oldReadL] + (preBuf[newReadL] - preBuf[oldReadL]) * preMix;
            earlyR = preBuf[oldReadR] + (preBuf[newReadR] - preBuf[oldReadR]) * preMix;
        }
        preBuf[preWrite] = lpInState;
        preWrite++;
        if (preWrite >= PORT_AUDIO_REVERB_PREDELAY_MAX)
            preWrite = 0;

        const float tankIn = earlyL * drive + antiDenormal;

        // Four damped Schroeder comb filters per channel with stereo delay spread.
        float yL0 = combL0[cIdxL0];
        cLpL0 = yL0 * dampInv + cLpL0 * damp + antiDenormal;
        combL0[cIdxL0] = tankIn + cLpL0 * cFbL0;
        if (++cIdxL0 >= PORT_AUDIO_REVERB_COMB_L0)
            cIdxL0 = 0;

        float yL1 = combL1[cIdxL1];
        cLpL1 = yL1 * dampInv + cLpL1 * damp + antiDenormal;
        combL1[cIdxL1] = tankIn + cLpL1 * cFbL1;
        if (++cIdxL1 >= PORT_AUDIO_REVERB_COMB_L1)
            cIdxL1 = 0;

        float yL2 = combL2[cIdxL2];
        cLpL2 = yL2 * dampInv + cLpL2 * damp + antiDenormal;
        combL2[cIdxL2] = tankIn + cLpL2 * cFbL2;
        if (++cIdxL2 >= PORT_AUDIO_REVERB_COMB_L2)
            cIdxL2 = 0;

        float yL3 = combL3[cIdxL3];
        cLpL3 = yL3 * dampInv + cLpL3 * damp + antiDenormal;
        combL3[cIdxL3] = tankIn + cLpL3 * cFbL3;
        if (++cIdxL3 >= PORT_AUDIO_REVERB_COMB_L3)
            cIdxL3 = 0;

        float yR0 = combR0[cIdxR0];
        cLpR0 = yR0 * dampInv + cLpR0 * damp + antiDenormal;
        combR0[cIdxR0] = tankIn + cLpR0 * cFbR0;
        if (++cIdxR0 >= PORT_AUDIO_REVERB_COMB_R0)
            cIdxR0 = 0;

        float yR1 = combR1[cIdxR1];
        cLpR1 = yR1 * dampInv + cLpR1 * damp + antiDenormal;
        combR1[cIdxR1] = tankIn + cLpR1 * cFbR1;
        if (++cIdxR1 >= PORT_AUDIO_REVERB_COMB_R1)
            cIdxR1 = 0;

        float yR2 = combR2[cIdxR2];
        cLpR2 = yR2 * dampInv + cLpR2 * damp + antiDenormal;
        combR2[cIdxR2] = tankIn + cLpR2 * cFbR2;
        if (++cIdxR2 >= PORT_AUDIO_REVERB_COMB_R2)
            cIdxR2 = 0;

        float yR3 = combR3[cIdxR3];
        cLpR3 = yR3 * dampInv + cLpR3 * damp + antiDenormal;
        combR3[cIdxR3] = tankIn + cLpR3 * cFbR3;
        if (++cIdxR3 >= PORT_AUDIO_REVERB_COMB_R3)
            cIdxR3 = 0;

        // Two series unity-gain Schroeder allpasses smooth comb echoes without resonant gain.
        float diffL = (yL0 + yL1 + yL2 + yL3) * 0.5f;
        diffL = PortAudioReverbAllpassStep(diffL, apL0, PORT_AUDIO_REVERB_AP_L0, &aIdxL0);
        diffL = PortAudioReverbAllpassStep(diffL, apL1, PORT_AUDIO_REVERB_AP_L1, &aIdxL1);

        float diffR = (yR0 + yR1 + yR2 + yR3) * 0.5f;
        diffR = PortAudioReverbAllpassStep(diffR, apR0, PORT_AUDIO_REVERB_AP_R0, &aIdxR0);
        diffR = PortAudioReverbAllpassStep(diffR, apR1, PORT_AUDIO_REVERB_AP_R1, &aIdxR1);

        const float mixL = diffL + earlyL * EARLY_REFLECTION_MIX;
        const float mixR = diffR + earlyR * EARLY_REFLECTION_MIX;

        const float absL = fabsf(mixL);
        const float absR = fabsf(mixR);
        if (absL > tankPeak)
            tankPeak = absL;
        if (absR > tankPeak)
            tankPeak = absR;

        // Narrow stereo correlation slightly so tails stay stable on handheld speakers.
        const float wetL = SoftLimitWet((mixL * STEREO_FOCUS_MAIN + mixR * STEREO_FOCUS_CROSS) * wetGain);
        const float wetR = SoftLimitWet((mixR * STEREO_FOCUS_MAIN + mixL * STEREO_FOCUS_CROSS) * wetGain);
        stereoOut[i * 2] += wetL;
        stereoOut[i * 2 + 1] += wetR;
    }

    state->preDelayWrite = preWrite;
    state->preDelaySamples = newPreL;
    state->combIdxL[0] = cIdxL0;
    state->combIdxL[1] = cIdxL1;
    state->combIdxL[2] = cIdxL2;
    state->combIdxL[3] = cIdxL3;
    state->combIdxR[0] = cIdxR0;
    state->combIdxR[1] = cIdxR1;
    state->combIdxR[2] = cIdxR2;
    state->combIdxR[3] = cIdxR3;
    state->combLpL[0] = FlushSmall(cLpL0);
    state->combLpL[1] = FlushSmall(cLpL1);
    state->combLpL[2] = FlushSmall(cLpL2);
    state->combLpL[3] = FlushSmall(cLpL3);
    state->combLpR[0] = FlushSmall(cLpR0);
    state->combLpR[1] = FlushSmall(cLpR1);
    state->combLpR[2] = FlushSmall(cLpR2);
    state->combLpR[3] = FlushSmall(cLpR3);
    state->apIdxL[0] = aIdxL0;
    state->apIdxL[1] = aIdxL1;
    state->apIdxR[0] = aIdxR0;
    state->apIdxR[1] = aIdxR1;
    state->inputLpState = FlushSmall(lpInState);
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
