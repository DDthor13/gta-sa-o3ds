#include "audio_reverb_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

int failures = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                                        \
        }                                                                      \
    } while (0)

bool IsFiniteFloat(float v)
{
    return (v == v) && (v > -1e30f) && (v < 1e30f);
}

double ComputeBlockRms(const float *stereo, unsigned int frames)
{
    double sumSq = 0.0;
    for (unsigned int i = 0; i < frames * 2u; i++) {
        double s = (double)stereo[i];
        sumSq += s * s;
    }
    return sqrt(sumSq / (double)(frames * 2u));
}

void TestMemoryBudgetAndPresets()
{
    CHECK(sizeof(PortAudioReverb3ds) <= 64u * 1024u);

    for (uint32_t env = 0; env < PORT_AUDIO_REVERB_ENV_COUNT; env++) {
        const PortAudioReverbPreset *preset = PortAudioReverbGetPreset(env);
        CHECK(preset != NULL);
        CHECK(preset->defaultRoomMb >= PORT_AUDIO_REVERB_ROOM_MIN_MB &&
              preset->defaultRoomMb <= PORT_AUDIO_REVERB_ROOM_MAX_MB);
        CHECK(preset->gainHF > 0.0f && preset->gainHF <= 1.0f);
        CHECK(preset->decayTime >= 0.15f && preset->decayTime <= 20.0f);
        CHECK(preset->decayHFRatio >= 0.10f && preset->decayHFRatio <= 2.0f);
        CHECK(preset->wetScale > 0.0f && preset->wetScale <= 2.0f);
        CHECK(preset->preDelaySec >= 0.0f && preset->preDelaySec <= 0.05f);
    }
    CHECK(PortAudioReverbGetPreset(999u) == PortAudioReverbGetPreset(0u));

    CHECK(PortAudioReverbGainFromMb(-10000, -10000, 0) == 0.0f);
    CHECK(PortAudioReverbGainFromMb(-12000, -10000, 0) == 0.0f);
    CHECK(PortAudioReverbGainFromMb(0, -10000, 0) == 1.0f);
    float g1000 = PortAudioReverbGainFromMb(-1000, -10000, 0);
    CHECK(g1000 > 0.31f && g1000 < 0.325f);
    float g2000 = PortAudioReverbGainFromMb(-2000, -10000, 0);
    CHECK(g2000 > 0.095f && g2000 < 0.105f);
}

void TestDryAndIdleBypass()
{
    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);
    PortAudioReverbInit(rev);

    CHECK(!PortAudioReverbAcceptsSend(rev));
    CHECK(!PortAudioReverbIsActive(rev));

    float send[512];
    float out[1024];
    for (int i = 0; i < 512; i++)
        send[i] = 10000.0f;
    for (int i = 0; i < 1024; i++)
        out[i] = 123.0f;

    CHECK(!PortAudioReverbProcessBlock(rev, send, out, 512u));
    CHECK(out[0] == 123.0f && out[1023] == 123.0f);

    // Active environment with silent input also bypasses DSP while idle.
    PortAudioReverbConfigure(rev, 10u, -1000);
    CHECK(PortAudioReverbAcceptsSend(rev));
    memset(send, 0, sizeof(send));
    CHECK(!PortAudioReverbProcessBlock(rev, send, out, 512u));
    CHECK(out[0] == 123.0f && out[1023] == 123.0f);

    free(rev);
}

void TestImpulseDecayAndStereoSpread()
{
    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);
    PortAudioReverbInit(rev);
    // Sewerpipe (env 21): strong, unmistakable tunnel echo.
    PortAudioReverbConfigure(rev, 21u, -600);

    float send[512];
    float out[1024];
    memset(send, 0, sizeof(send));
    for (int i = 0; i < 64; i++)
        send[i] = 12000.0f;

    memset(out, 0, sizeof(out));
    CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
    CHECK(PortAudioReverbIsActive(rev));

    memset(send, 0, sizeof(send));
    double peakEarly = 0.0;
    double sumL = 0.0;
    double sumR = 0.0;
    double diffLR = 0.0;
    for (int b = 0; b < 24; b++) {
        memset(out, 0, sizeof(out));
        CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
        double rms = ComputeBlockRms(out, 512u);
        if (rms > peakEarly)
            peakEarly = rms;
        for (int i = 0; i < 512; i++) {
            sumL += fabs((double)out[i * 2]);
            sumR += fabs((double)out[i * 2 + 1]);
            diffLR += fabs((double)(out[i * 2] - out[i * 2 + 1]));
        }
    }
    CHECK(peakEarly > 50.0);
    CHECK(sumL > 100.0 && sumR > 100.0);
    CHECK(diffLR > 10.0);

    // Advance several seconds until tail decays monotonically and self-clears.
    double lateRms = 0.0;
    for (int b = 0; b < 120; b++) {
        memset(out, 0, sizeof(out));
        PortAudioReverbProcessBlock(rev, send, out, 512u);
        if (b == 119)
            lateRms = ComputeBlockRms(out, 512u);
    }
    CHECK(lateRms < peakEarly * 0.25);

    // Switching to dry room fades out in one block and restores clean bypass.
    PortAudioReverbConfigure(rev, 21u, PORT_AUDIO_REVERB_ROOM_MIN_MB);
    memset(out, 0, sizeof(out));
    CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
    CHECK(rev->buffersClean);
    CHECK(!PortAudioReverbIsActive(rev));
    CHECK(!PortAudioReverbProcessBlock(rev, send, out, 512u));

    free(rev);
}

void TestPresetAcousticsDifferentiation()
{
    // Compare short PADDEDCELL (0.17 s) against large HANGAR (10.05 s) at +0.5 s.
    PortAudioReverb3ds *shortRev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    PortAudioReverb3ds *longRev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(shortRev != NULL && longRev != NULL);

    PortAudioReverbInit(shortRev);
    PortAudioReverbInit(longRev);
    PortAudioReverbConfigure(shortRev, 1u, -600);
    PortAudioReverbConfigure(longRev, 10u, -600);

    float send[512];
    float outShort[1024];
    float outLong[1024];
    memset(send, 0, sizeof(send));
    for (int i = 0; i < 64; i++)
        send[i] = 14000.0f;

    memset(outShort, 0, sizeof(outShort));
    memset(outLong, 0, sizeof(outLong));
    PortAudioReverbProcessBlock(shortRev, send, outShort, 512u);
    PortAudioReverbProcessBlock(longRev, send, outLong, 512u);

    memset(send, 0, sizeof(send));
    double rmsShort = 0.0;
    double rmsLong = 0.0;
    for (int b = 0; b < 32; b++) {
        memset(outShort, 0, sizeof(outShort));
        memset(outLong, 0, sizeof(outLong));
        PortAudioReverbProcessBlock(shortRev, send, outShort, 512u);
        PortAudioReverbProcessBlock(longRev, send, outLong, 512u);
        if (b == 31) {
            rmsShort = ComputeBlockRms(outShort, 512u);
            rmsLong = ComputeBlockRms(outLong, 512u);
        }
    }
    CHECK(rmsLong > rmsShort * 3.0);

    // Compare bright CAVE (gainHF=1.0) vs muffled UNDERWATER (gainHF=0.01) on Nyquist energy.
    PortAudioReverbInit(shortRev);
    PortAudioReverbInit(longRev);
    PortAudioReverbConfigure(shortRev, 8u, -600);
    PortAudioReverbConfigure(longRev, 22u, -600);

    for (int i = 0; i < 512; i++)
        send[i] = (i & 1) ? 10000.0f : -10000.0f;

    double caveHighEnergy = 0.0;
    double waterHighEnergy = 0.0;
    for (int b = 0; b < 12; b++) {
        memset(outShort, 0, sizeof(outShort));
        memset(outLong, 0, sizeof(outLong));
        PortAudioReverbProcessBlock(shortRev, send, outShort, 512u);
        PortAudioReverbProcessBlock(longRev, send, outLong, 512u);
        caveHighEnergy += ComputeBlockRms(outShort, 512u);
        waterHighEnergy += ComputeBlockRms(outLong, 512u);
    }
    CHECK(caveHighEnergy > waterHighEnergy * 1.5);

    free(shortRev);
    free(longRev);
}

void TestNanInfAndClippingSafety()
{
    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);
    PortAudioReverbInit(rev);
    PortAudioReverbConfigure(rev, 25u, 0);

    float send[512];
    float out[1024];
    float zero = 0.0f;
    float nanVal = zero / zero;
    float posInf = 1.0f / zero;
    float negInf = -1.0f / zero;

    for (int i = 0; i < 512; i++) {
        if ((i % 4) == 0)
            send[i] = nanVal;
        else if ((i % 4) == 1)
            send[i] = posInf;
        else if ((i % 4) == 2)
            send[i] = negInf;
        else
            send[i] = 1e9f;
    }

    for (int b = 0; b < 16; b++) {
        memset(out, 0, sizeof(out));
        CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
        for (int i = 0; i < 1024; i++) {
            CHECK(IsFiniteFloat(out[i]));
            CHECK(out[i] >= -32767.0f && out[i] <= 32767.0f);
        }
        memset(send, 0, sizeof(send));
    }

    free(rev);
}

double MeasureBurstTailDb(uint32_t env, int32_t roomMb, double *outEarlyDb)
{
    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);
    PortAudioReverbInit(rev);
    PortAudioReverbConfigure(rev, env, roomMb);

    float send[512];
    float out[1024];
    const float burstAmp = 16000.0f;
    // Settle wet gain to the configured room depth before firing a 150 ms sound burst.
    memset(send, 0, sizeof(send));
    memset(out, 0, sizeof(out));
    PortAudioReverbProcessBlock(rev, send, out, 512u);

    double drySumSq = 0.0;
    double earlyPeak = 0.0;
    uint32_t rng = 0x51A7F00Du;
    // Feed 10 blocks (~156 ms) of 600 Hz horn tone plus broadband transient burst.
    for (int b = 0; b < 10; b++) {
        for (int i = 0; i < 512; i++) {
            rng = rng * 1664525u + 1013904223u;
            float n = (float)(int16_t)(rng >> 16) / 32768.0f;
            float t = sinf(2.0f * 3.14159265f * 600.0f * (float)(b * 512 + i) / (float)PORT_AUDIO_REVERB_SAMPLE_RATE);
            float s = (0.5f * t + 0.5f * n) * burstAmp;
            send[i] = s;
            drySumSq += (double)s * (double)s;
        }
        memset(out, 0, sizeof(out));
        PortAudioReverbProcessBlock(rev, send, out, 512u);
        for (int i = 0; i < 1024; i++) {
            double a = fabs((double)out[i]);
            if (a > earlyPeak)
                earlyPeak = a;
        }
    }
    const double dryRms = sqrt(drySumSq / (10.0 * 512.0));

    // Measure pure reverb tail RMS 100..300 ms after the dry burst stops completely.
    memset(send, 0, sizeof(send));
    double tailSumSq = 0.0;
    int tailSamples = 0;
    for (int b = 0; b < 22; b++) {
        memset(out, 0, sizeof(out));
        PortAudioReverbProcessBlock(rev, send, out, 512u);
        if (b >= 6 && b < 20) {
            for (int i = 0; i < 1024; i++) {
                double s = (double)out[i];
                tailSumSq += s * s;
                tailSamples++;
            }
        }
    }

    free(rev);
    if (outEarlyDb)
        *outEarlyDb = earlyPeak > 0.0 ? 20.0 * log10(earlyPeak / (double)burstAmp) : -200.0;
    const double tailRms = tailSamples > 0 ? sqrt(tailSumSq / (double)tailSamples) : 0.0;
    return (tailRms > 0.0 && dryRms > 0.0) ? 20.0 * log10(tailRms / dryRms) : -200.0;
}

void TestRealZoneTransientAudibility()
{
    // Verify real GTA SA zone depths produce clearly audible late echo tails on speakers.
    double hangarEarly = -200.0;
    double hangarTail = MeasureBurstTailDb(10u, -3000, &hangarEarly);
    CHECK(hangarEarly >= -16.0 && hangarEarly <= -7.0);
    CHECK(hangarTail >= -20.5 && hangarTail <= -11.5);

    double stone2000Early = -200.0;
    double stone2000Tail = MeasureBurstTailDb(5u, -2000, &stone2000Early);
    CHECK(stone2000Early >= -14.0 && stone2000Early <= -5.0);
    CHECK(stone2000Tail >= -21.0 && stone2000Tail <= -11.0);

    double stone3000Tail = MeasureBurstTailDb(5u, -3000, NULL);
    CHECK(stone3000Tail >= -24.0 && stone3000Tail <= -13.5);

    double arenaTail = MeasureBurstTailDb(9u, -2000, NULL);
    CHECK(arenaTail >= -19.5 && arenaTail <= -10.5);

    double roomEarly = -200.0;
    MeasureBurstTailDb(2u, -2000, &roomEarly);
    CHECK(roomEarly >= -17.0 && roomEarly <= -8.0);

    double livingEarly = -200.0;
    MeasureBurstTailDb(4u, -1200, &livingEarly);
    CHECK(livingEarly >= -20.0 && livingEarly <= -10.0);

    double waterEarly = -200.0;
    double waterTail = MeasureBurstTailDb(22u, -1200, &waterEarly);
    CHECK(waterEarly >= -13.0 && waterEarly <= -5.0);
    CHECK(waterTail >= -23.0 && waterTail <= -11.0);
}

void TestSustainedFullScaleWhiteNoiseSafety()
{
    struct ZoneCase {
        uint32_t env;
        int32_t roomMb;
        float maxAllowed;
    };
    const ZoneCase cases[] = {
        {10u, -3000, 27999.0f},  // HANGAR
        {5u, -3000, 27999.0f},   // STONEROOM
        {2u, -2000, 27999.0f},   // ROOM
        {4u, -1200, 27999.0f},   // LIVINGROOM
        {22u, -1200, 27999.0f},  // UNDERWATER
        {10u, 0, 28000.0f},      // HANGAR max depth
        {22u, 0, 28000.0f},      // UNDERWATER max depth
        {25u, 0, 28000.0f},      // PSYCHOTIC max depth
    };

    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);

    float send[512];
    float out[1024];
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        PortAudioReverbInit(rev);
        PortAudioReverbConfigure(rev, cases[c].env, cases[c].roomMb);
        uint32_t rng = 0x12345678u + (uint32_t)c * 7919u;
        float maxAbs = 0.0f;
        for (int b = 0; b < 64; b++) {
            for (int i = 0; i < 512; i++) {
                rng = rng * 1664525u + 1013904223u;
                int16_t s = (int16_t)(rng >> 16);
                send[i] = (float)s;
            }
            memset(out, 0, sizeof(out));
            CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
            for (int i = 0; i < 1024; i++) {
                CHECK(IsFiniteFloat(out[i]));
                float a = fabsf(out[i]);
                if (a > maxAbs)
                    maxAbs = a;
            }
        }
        CHECK(maxAbs <= cases[c].maxAllowed);
        CHECK(maxAbs < 32767.0f);
    }

    free(rev);
}

void TestUnityGainSchroederAllpassEnergy()
{
    float buf0[PORT_AUDIO_REVERB_AP_L0];
    float buf1[PORT_AUDIO_REVERB_AP_L1];
    memset(buf0, 0, sizeof(buf0));
    memset(buf1, 0, sizeof(buf1));
    uint16_t idx0 = 0u;
    uint16_t idx1 = 0u;

    // Impulse energy through two series Schroeder allpasses must stay unity.
    const double impulse = 10000.0;
    double outEnergy = 0.0;
    for (int i = 0; i < 8192; i++) {
        float x = (i == 0) ? (float)impulse : 0.0f;
        float y = PortAudioReverbAllpassStep(x, buf0, PORT_AUDIO_REVERB_AP_L0, &idx0);
        y = PortAudioReverbAllpassStep(y, buf1, PORT_AUDIO_REVERB_AP_L1, &idx1);
        outEnergy += (double)y * (double)y;
    }
    const double energyRatio = outEnergy / (impulse * impulse);
    CHECK(energyRatio > 0.998 && energyRatio < 1.002);

    // Broadband white noise RMS through both stages must avoid resonant buildup.
    memset(buf0, 0, sizeof(buf0));
    memset(buf1, 0, sizeof(buf1));
    idx0 = 0u;
    idx1 = 0u;
    uint32_t rng = 0xCAFEBABEu;
    double inSumSq = 0.0;
    double outSumSq = 0.0;
    for (int i = 0; i < 65536; i++) {
        rng = rng * 1664525u + 1013904223u;
        float x = (float)(int16_t)(rng >> 16);
        float y = PortAudioReverbAllpassStep(x, buf0, PORT_AUDIO_REVERB_AP_L0, &idx0);
        y = PortAudioReverbAllpassStep(y, buf1, PORT_AUDIO_REVERB_AP_L1, &idx1);
        inSumSq += (double)x * (double)x;
        outSumSq += (double)y * (double)y;
    }
    const double rmsRatio = sqrt(outSumSq / inSumSq);
    CHECK(rmsRatio > 0.97 && rmsRatio < 1.03);
}

void TestStagedEnvironmentRoomHandoffAndReset()
{
    PortAudioReverbPending pending;
    PortAudioReverbPendingInit(&pending);
    CHECK(pending.environment == 0u);
    CHECK(pending.roomMb == PORT_AUDIO_REVERB_ROOM_MIN_MB);
    CHECK(pending.gen == 0u);

    // Entry sequence: ENVIRONMENT alone must never trigger a transient loud room spike.
    CHECK(!PortAudioReverbPendingSetEnvironment(&pending, 99u));
    CHECK(PortAudioReverbPendingSetEnvironment(&pending, 10u));
    CHECK(pending.gen == 0u);
    CHECK(pending.roomMb == PORT_AUDIO_REVERB_ROOM_MIN_MB);
    CHECK(PortAudioReverbPendingSetRoom(&pending, -3000));
    CHECK(pending.gen == 1u);
    CHECK(pending.environment == 10u);
    CHECK(pending.roomMb == -3000);

    // Zone-to-zone sequence: staging HANGAR from LIVINGROOM keeps active state atomic.
    CHECK(PortAudioReverbPendingSetEnvironment(&pending, 4u));
    CHECK(PortAudioReverbPendingSetRoom(&pending, -1200));
    CHECK(pending.gen == 2u);
    CHECK(PortAudioReverbPendingSetEnvironment(&pending, 10u));
    CHECK(pending.gen == 2u);
    CHECK(pending.environment == 4u && pending.roomMb == -1200);
    CHECK(PortAudioReverbPendingSetRoom(&pending, -3000));
    CHECK(pending.gen == 3u);
    CHECK(pending.environment == 10u && pending.roomMb == -3000);

    // Exit sequence: staging GENERIC from LIVINGROOM never spikes before ROOM arrives.
    CHECK(PortAudioReverbPendingSetEnvironment(&pending, 4u));
    CHECK(PortAudioReverbPendingSetRoom(&pending, -1200));
    CHECK(pending.gen == 4u);
    CHECK(PortAudioReverbPendingSetEnvironment(&pending, 0u));
    CHECK(pending.gen == 4u);
    CHECK(pending.environment == 4u && pending.roomMb == -1200);
    CHECK(PortAudioReverbPendingSetRoom(&pending, PORT_AUDIO_REVERB_ROOM_MIN_MB));
    CHECK(pending.gen == 5u);
    CHECK(pending.environment == 0u && pending.roomMb == PORT_AUDIO_REVERB_ROOM_MIN_MB);

    // Pre-delay change crossfades over one block and reset clears stale tails.
    PortAudioReverb3ds *rev = (PortAudioReverb3ds *)calloc(1, sizeof(PortAudioReverb3ds));
    CHECK(rev != NULL);
    PortAudioReverbInit(rev);
    PortAudioReverbConfigure(rev, 2u, -2000);

    float send[512];
    float out[1024];
    for (int i = 0; i < 512; i++)
        send[i] = 8000.0f;
    memset(out, 0, sizeof(out));
    CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
    const uint16_t roomDelay = rev->preDelaySamples;

    PortAudioReverbConfigure(rev, 10u, -3000);
    CHECK(rev->preDelaySamples == roomDelay);
    CHECK(rev->targetPreDelaySamples != roomDelay);
    memset(out, 0, sizeof(out));
    CHECK(PortAudioReverbProcessBlock(rev, send, out, 512u));
    CHECK(rev->preDelaySamples == rev->targetPreDelaySamples);
    for (int i = 0; i < 1024; i++)
        CHECK(IsFiniteFloat(out[i]));

    PortAudioReverbReset(rev);
    CHECK(rev->buffersClean);
    CHECK(!rev->tailActive);
    CHECK(rev->currentWetGain == 0.0f);
    CHECK(rev->environment == 10u && rev->roomMb == -3000);
    CHECK(rev->targetWetGain > 0.0f);
    memset(send, 0, sizeof(send));
    memset(out, 0, sizeof(out));
    CHECK(!PortAudioReverbProcessBlock(rev, send, out, 512u));

    free(rev);
}

}  // namespace

int main()
{
    TestMemoryBudgetAndPresets();
    TestDryAndIdleBypass();
    TestImpulseDecayAndStereoSpread();
    TestPresetAcousticsDifferentiation();
    TestNanInfAndClippingSafety();
    TestRealZoneTransientAudibility();
    TestSustainedFullScaleWhiteNoiseSafety();
    TestUnityGainSchroederAllpassEnergy();
    TestStagedEnvironmentRoomHandoffAndReset();

    if (failures) {
        fprintf(stderr, "audio_reverb_3ds_test: %d failures\n", failures);
        return 1;
    }
    return 0;
}
