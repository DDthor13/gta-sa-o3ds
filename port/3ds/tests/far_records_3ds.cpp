#include "far_records_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

// Verify far-pass record buffer operations and mode eligibility rules
static PortFarBeginState MakeEligibleState()
{
    PortFarBeginState state;
    state.verifyEnabled = false;
    state.listMode = PORT_FAR_LIST_WORKER;
    state.core2Available = true;
    state.stereoActive = false;
    state.directFrame = true;
    state.comparePending = false;
    state.farPassEnabled = true;
    state.defaultVertexPath = true;
    state.offscreenTarget = false;
    state.viewValid = true;
    state.viewEyes = 1;
    state.topBound = true;
    state.bottomPassActive = false;
    state.buffersReady = true;
    state.queueReady = true;
    return state;
}

static void CheckRecordsBuffer()
{
    uint8_t storage[64];
    PortFarRecords records = {storage, sizeof(storage), 0};
    const uint8_t first[] = {1, 2, 3};
    const uint32_t second = 0xa1b2c3d4u;
    CHECK(PortFarRecordsAppend(records, 7, first, sizeof(first)));
    CHECK(PortFarRecordsAppend(records, 9, &second, sizeof(second)));

    size_t cursor = 0;
    uint32_t tag = 0, bytes = 0;
    const void *data = NULL;
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 7 && bytes == sizeof(first));
    CHECK(memcmp(data, first, sizeof(first)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 9 && bytes == sizeof(second));
    CHECK(memcmp(data, &second, sizeof(second)) == 0);
    CHECK(!PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));

    PortFarRecords full = {storage, 24, 0};
    const uint8_t payload[16] = {0};
    CHECK(PortFarRecordsAppend(full, 3, payload, sizeof(payload)));
    size_t used = full.used;
    CHECK(!PortFarRecordsAppend(full, 4, first, sizeof(first)));
    CHECK(full.used == used);
    cursor = 0;
    CHECK(PortFarRecordsRead(full, &cursor, &tag, &data, &bytes));
    CHECK(tag == 3 && bytes == sizeof(payload));
    CHECK(memcmp(data, payload, sizeof(payload)) == 0);
    CHECK(!PortFarRecordsRead(full, &cursor, &tag, &data, &bytes));

    PortFarRecords nullStorage = {NULL, 64, 16};
    cursor = 0;
    CHECK(!PortFarRecordsRead(nullStorage, &cursor, &tag, &data, &bytes));

    PortFarRecordsReset(records);
    CHECK(records.used == 0);
}

static void CheckListModePolicies()
{
    CHECK(PortFarSanitizeListMode(0) == PORT_FAR_LIST_INLINE);
    CHECK(PortFarSanitizeListMode(1) == PORT_FAR_LIST_MAIN);
    CHECK(PortFarSanitizeListMode(2) == PORT_FAR_LIST_WORKER);
    CHECK(PortFarSanitizeListMode(-1) == PORT_FAR_LIST_INLINE);
    CHECK(PortFarSanitizeListMode(3) == PORT_FAR_LIST_INLINE);

    // Worker offload is enabled by default only on New 3DS without core0-only or skin-inline
    CHECK(PortFarDefaultListMode(true, false, false) == PORT_FAR_LIST_WORKER);
    CHECK(PortFarDefaultListMode(false, false, false) == PORT_FAR_LIST_INLINE);
    CHECK(PortFarDefaultListMode(true, true, false) == PORT_FAR_LIST_INLINE);
    CHECK(PortFarDefaultListMode(true, false, true) == PORT_FAR_LIST_INLINE);

    // Core 2 unavailability forces mode 2 back to inline while leaving mode 1 intact
    CHECK(PortFarEffectiveListMode(PORT_FAR_LIST_WORKER, true) == PORT_FAR_LIST_WORKER);
    CHECK(PortFarEffectiveListMode(PORT_FAR_LIST_WORKER, false) == PORT_FAR_LIST_INLINE);
    CHECK(PortFarEffectiveListMode(PORT_FAR_LIST_MAIN, false) == PORT_FAR_LIST_MAIN);
    CHECK(PortFarEffectiveListMode(PORT_FAR_LIST_INLINE, true) == PORT_FAR_LIST_INLINE);
}

static void CheckRecordingEligibility()
{
    PortFarBeginState state = MakeEligibleState();
    CHECK(PortFarShouldRecord(state));

    // Stereo 3D must always fall back to inline main-context draws for right-eye slice capture
    PortFarBeginState stereo = state;
    stereo.stereoActive = true;
    CHECK(!PortFarShouldRecord(stereo));
    stereo.verifyEnabled = true;
    CHECK(!PortFarShouldRecord(stereo));

    // Core 2 worker mode falls back cleanly to inline drawing when Core 2 is unavailable
    PortFarBeginState noCore2 = state;
    noCore2.core2Available = false;
    CHECK(!PortFarShouldRecord(noCore2));
    noCore2.listMode = PORT_FAR_LIST_MAIN;
    CHECK(PortFarShouldRecord(noCore2));
    noCore2.listMode = PORT_FAR_LIST_WORKER;
    noCore2.verifyEnabled = true;
    CHECK(PortFarShouldRecord(noCore2));

    // Inline mode without verification does not record
    PortFarBeginState inlineOnly = state;
    inlineOnly.listMode = PORT_FAR_LIST_INLINE;
    CHECK(!PortFarShouldRecord(inlineOnly));
    inlineOnly.verifyEnabled = true;
    inlineOnly.queueReady = false;
    CHECK(PortFarShouldRecord(inlineOnly));

    // Offscreen targets, bottom-screen passes, unready queues, and non-default paths skip recording
    PortFarBeginState bad = state;
    bad.directFrame = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.comparePending = true;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.farPassEnabled = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.defaultVertexPath = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.offscreenTarget = true;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.viewValid = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.viewEyes = 2;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.topBound = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.bottomPassActive = true;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.buffersReady = false;
    CHECK(!PortFarShouldRecord(bad));

    bad = state;
    bad.queueReady = false;
    CHECK(!PortFarShouldRecord(bad));
}

struct CompactAtomicPayload {
    const void *instance;
    float model[3][3];
    float position[3];
    float dayNightBalance;
    uint8_t cullMode;
    uint8_t drawClass;
    uint8_t flags;
    uint8_t pad;
};

struct ProjectionPayload {
    float projection[16];
    float fogScale;
    float fogOffset;
};

static void CheckCompactAtomicRecords()
{
    uint8_t storage[256];
    PortFarRecords records = {storage, sizeof(storage), 0};
    const uint32_t lightsMarker = 0x00000001u;
    CompactAtomicPayload a;
    memset(&a, 0, sizeof(a));
    a.instance = (const void *)0x12345670u;
    a.model[0][0] = 1.0f;
    a.model[1][1] = 1.0f;
    a.model[2][2] = 1.0f;
    a.position[0] = 128.5f;
    a.position[1] = -64.25f;
    a.position[2] = 12.0f;
    a.dayNightBalance = 0.75f;
    a.cullMode = 2;
    a.drawClass = 3;
    a.flags = 0x17;

    CompactAtomicPayload b = a;
    b.instance = (const void *)0x23456780u;
    b.position[0] = -300.0f;
    b.dayNightBalance = -1.0f;
    b.cullMode = 1;

    CHECK(PortFarRecordsAppend(records, 1, &lightsMarker, sizeof(lightsMarker)));
    CHECK(PortFarRecordsAppend(records, 5, &a, sizeof(a)));
    CHECK(PortFarRecordsAppend(records, 5, &b, sizeof(b)));
    CHECK(records.used == PortFarRecordSize(sizeof(lightsMarker)) + 2 * PortFarRecordSize(sizeof(a)));

    size_t cursor = 0;
    uint32_t tag = 0, bytes = 0;
    const void *data = NULL;
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 1 && bytes == sizeof(lightsMarker));
    CHECK(memcmp(data, &lightsMarker, sizeof(lightsMarker)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 5 && bytes == sizeof(a));
    CHECK(memcmp(data, &a, sizeof(a)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 5 && bytes == sizeof(b));
    CHECK(memcmp(data, &b, sizeof(b)) == 0);
    CHECK(!PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
}

static void CheckProjectionRecord()
{
    CHECK(sizeof(ProjectionPayload) == 72);
    uint8_t storage[320];
    PortFarRecords records = {storage, sizeof(storage), 0};
    CompactAtomicPayload a;
    memset(&a, 0, sizeof(a));
    a.instance = (const void *)0x11223340u;
    a.model[0][0] = 1.0f;
    a.model[1][1] = 1.0f;
    a.model[2][2] = 1.0f;
    a.dayNightBalance = 0.5f;
    a.cullMode = 2;
    a.drawClass = 2;
    a.flags = 0x07;

    ProjectionPayload proj;
    for (int i = 0; i < 16; i++)
        proj.projection[i] = (float)(i + 1) * 0.25f;
    proj.fogScale = 0.005f;
    proj.fogOffset = -0.75f;

    CompactAtomicPayload b = a;
    b.instance = (const void *)0x44556670u;
    b.position[2] = 42.5f;

    // Tag 6 matches FAR_RECORD_PROJECTION with 72-byte projection and fog payload.
    CHECK(PortFarRecordsAppend(records, 5, &a, sizeof(a)));
    CHECK(PortFarRecordsAppend(records, 6, &proj, sizeof(proj)));
    CHECK(PortFarRecordsAppend(records, 5, &b, sizeof(b)));
    CHECK(records.used == 2 * PortFarRecordSize(sizeof(a)) + PortFarRecordSize(sizeof(proj)));

    size_t cursor = 0;
    uint32_t tag = 0, bytes = 0;
    const void *data = NULL;
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 5 && bytes == sizeof(a) && memcmp(data, &a, sizeof(a)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 6 && bytes == sizeof(proj) && memcmp(data, &proj, sizeof(proj)) == 0);
    CHECK(PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
    CHECK(tag == 5 && bytes == sizeof(b) && memcmp(data, &b, sizeof(b)) == 0);
    CHECK(!PortFarRecordsRead(records, &cursor, &tag, &data, &bytes));
}

static uint32_t AlignFarSliceWords(uint32_t words)
{
    return (words + 7u) & ~7u;
}

static void CheckMultiPassSliceAllocation()
{
    const uint32_t capacityWords = 192u * 1024u;
    const uint32_t gxReservedWords = 1024u;
    const uint32_t initReserve = 160u;

    // Pass 1 (roads) occupies the leading 32-byte-aligned slice; pass 2 (buildings + far LODs) follows disjointly.
    uint32_t base = 0u;
    uint32_t roadWords = 14321u;
    uint32_t roadEnd = base + AlignFarSliceWords(roadWords);
    CHECK((roadEnd & 7u) == 0u);
    CHECK(roadEnd >= roadWords && roadEnd - roadWords < 8u);
    base = roadEnd;

    uint32_t availForPass2 = capacityWords - base - gxReservedWords;
    CHECK(availForPass2 > initReserve);
    // Dense Strip pass (384 buildings + 250 far LODs) conservative word reserve fits after roads.
    uint32_t denseStripReserve = initReserve + 634u * (64u + 128u) + 400u * 88u;
    CHECK(denseStripReserve <= availForPass2);

    uint32_t buildingLodWords = 68419u;
    uint32_t pass2Start = base;
    uint32_t pass2End = pass2Start + AlignFarSliceWords(buildingLodWords);
    CHECK(pass2Start >= roadWords);
    CHECK((pass2Start & 7u) == 0u);
    CHECK(pass2End <= capacityWords - gxReservedWords);

    // Exhausted remaining buffer room disables further recording cleanly via buffersReady.
    PortFarBeginState exhausted = MakeEligibleState();
    exhausted.buffersReady = false;
    CHECK(!PortFarShouldRecord(exhausted));
}

int main()
{
    CheckRecordsBuffer();
    CheckListModePolicies();
    CheckRecordingEligibility();
    CheckCompactAtomicRecords();
    CheckProjectionRecord();
    CheckMultiPassSliceAllocation();
    printf("far_records_3ds: ok\n");
    return 0;
}
