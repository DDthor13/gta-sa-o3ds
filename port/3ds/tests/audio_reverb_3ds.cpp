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

}  // namespace

int main()
{
    TestMemoryBudgetAndPresets();
    TestDryAndIdleBypass();
    TestImpulseDecayAndStereoSpread();
    TestPresetAcousticsDifferentiation();
    TestNanInfAndClippingSafety();

    if (failures) {
        fprintf(stderr, "audio_reverb_3ds_test: %d failures\n", failures);
        return 1;
    }
    return 0;
}
