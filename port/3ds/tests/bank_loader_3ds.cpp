#include "Audio/AEMP3BankLoader.h"
#include "Audio/AEAudioUtility.h"
#include "Core/FileMgr.h"
#include "IOP/cdstream/CdStream.h"
#include "RwStuff/MemoryMgr.h"
#include "skeleton/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

#define CHECK(condition)                                                               \
    do                                                                                 \
    {                                                                                  \
        if (!(condition))                                                              \
        {                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                        \
            gFailures++;                                                               \
        }                                                                              \
    } while (0)

// Fake virtual files returned by CFileMgr stubs for loader initialization.
struct FakeFile
{
    std::string path;
    std::vector<unsigned char> data;
};

std::vector<FakeFile> gFiles;
struct OpenHandle
{
    int fileIndex;
    size_t pos;
    bool open;
};
OpenHandle gHandles[16];

// Simulated SFX pack image bytes served by CdStreamRead.
std::vector<unsigned char> gPackImage;

// Configurable allocator stub to inject transient and sustained OOM conditions.
size_t gMallocSizeLimit = 0;
int gMallocFailCountdown = 0;
int gMallocFailOnCall = 0;
bool gMallocFailAll = false;
int gLiveAllocs = 0;
int gMallocCalls = 0;
int gMallocFailCalls = 0;

// Configurable CdStream stub tracking active reads and injecting failures.
int gCdReadCalls = 0;
int gCdSyncCalls = 0;
int gCdSyncLastChannel = -1;
int gCdFreeWhilePending = 0;
int gCdNullBufferCalls = 0;
int gCdFailCountdown = 0;
bool gCdBusyOnFail = false;
int gCdStatus = 0;
bool gCdPending = false;
bool gCdNextReadError = false;
bool gCdEveryReadFails = false;

std::vector<std::string> gDiagEvents;

void ResetStubs()
{
    gFiles.clear();
    memset(gHandles, 0, sizeof(gHandles));
    gPackImage.clear();
    gMallocSizeLimit = 0;
    gMallocFailCountdown = 0;
    gMallocFailOnCall = 0;
    gMallocFailAll = false;
    gLiveAllocs = 0;
    gMallocCalls = 0;
    gMallocFailCalls = 0;
    gCdReadCalls = 0;
    gCdSyncCalls = 0;
    gCdSyncLastChannel = -1;
    gCdFreeWhilePending = 0;
    gCdNullBufferCalls = 0;
    gCdFailCountdown = 0;
    gCdBusyOnFail = false;
    gCdStatus = 0;
    gCdPending = false;
    gCdNextReadError = false;
    gCdEveryReadFails = false;
    gDiagEvents.clear();
}

void AddFakeFile(const char *path, const void *bytes, size_t size)
{
    FakeFile f;
    f.path = path;
    f.data.resize(size);
    if (size > 0)
        memcpy(&f.data[0], bytes, size);
    gFiles.push_back(f);
}

void CompletePendingCdRead()
{
    if (gCdPending)
    {
        gCdPending = false;
        gCdStatus = gCdNextReadError || gCdEveryReadFails ? CDSTREAM_STATUS_READ_ERROR : 0;
        gCdNextReadError = false;
    }
}

void PopulateBank(std::vector<unsigned char> &pack, UInt32 offset, const unsigned char *sound0, UInt32 size0,
                  const unsigned char *sound1, UInt32 size1)
{
    UInt32 total = offset + (UInt32)sizeof(tBankHeader) + size0 + size1 + 4096;
    if (pack.size() < total)
        pack.resize(total, 0xCC);

    tBankHeader header;
    memset(&header, 0, sizeof(header));
    header.NumSounds = 2;
    header.Sounds[0].BankOffset = 0;
    header.Sounds[0].LoopStartOffset = -1;
    header.Sounds[0].Frequency = 22050;
    header.Sounds[0].Headroom = 0;
    header.Sounds[1].BankOffset = (int)size0;
    header.Sounds[1].LoopStartOffset = -1;
    header.Sounds[1].Frequency = 32000;
    header.Sounds[1].Headroom = -100;

    memcpy(&pack[offset], &header, sizeof(header));
    if (size0 > 0)
        memcpy(&pack[offset + sizeof(tBankHeader)], sound0, size0);
    if (size1 > 0)
        memcpy(&pack[offset + sizeof(tBankHeader) + size0], sound1, size1);
}

void SetupConfigWithSlotBytes(UInt32 slotBytes, UInt32 bank0Offset, UInt32 bank0Bytes, UInt32 bank1Offset,
                              UInt32 bank1Bytes)
{
    // Build BANKSLOT.DAT with 4 slots of the requested SRAM capacity each.
    const Int16 slotCount = 4;
    std::vector<unsigned char> slotFile(sizeof(Int16) + slotCount * sizeof(tBankSlot), 0);
    memcpy(&slotFile[0], &slotCount, sizeof(Int16));
    tBankSlot *slots = (tBankSlot *)&slotFile[sizeof(Int16)];
    for (int i = 0; i < slotCount; i++)
    {
        slots[i].NumBytes = slotBytes;
        slots[i].Bank = -1;
        slots[i].NumSounds = -1;
    }
    AddFakeFile("AUDIO\\CONFIG\\BANKSLOT.DAT", &slotFile[0], slotFile.size());

    // Build BANKLKUP.DAT with two banks at distinct offsets and sizes.
    tBankLookup lookups[2];
    memset(lookups, 0, sizeof(lookups));
    lookups[0].PackFile = 0;
    lookups[0].FileOffset = bank0Offset;
    lookups[0].NumBytes = bank0Bytes;
    lookups[1].PackFile = 0;
    lookups[1].FileOffset = bank1Offset;
    lookups[1].NumBytes = bank1Bytes;
    AddFakeFile("AUDIO\\CONFIG\\BANKLKUP.DAT", lookups, sizeof(lookups));

    // Build PAKFILES.DAT with a single pack entry for streaming reads.
    tSfxPackFile pak;
    memset(&pak, 0, sizeof(pak));
    strcpy(pak.BaseFilename, "GENRL");
    AddFakeFile("AUDIO\\CONFIG\\PAKFILES.DAT", &pak, sizeof(pak));
}

void SetupStandardConfig(UInt32 bank0Offset, UInt32 bank0Bytes, UInt32 bank1Offset, UInt32 bank1Bytes)
{
    SetupConfigWithSlotBytes(65536, bank0Offset, bank0Bytes, bank1Offset, bank1Bytes);
}

bool HasDiagSubstring(const char *needle)
{
    for (size_t i = 0; i < gDiagEvents.size(); i++)
    {
        if (gDiagEvents[i].find(needle) != std::string::npos)
            return true;
    }
    return false;
}

class TestBankLoader : public CAEMP3BankLoader
{
public:
    Int16 PendingCount() const { return field_666; }
    Int16 WriteCursor() const { return field_668; }
    UInt32 AllocFailCount() const { return m_AllocFailCount; }
    UInt32 StreamFailCount() const { return m_StreamFailCount; }
    const tBankRequest &RequestAt(int index) const { return field_24[index]; }
    UInt8 RetriesAt(int index) const { return m_RequestRetries[index]; }
    UInt8 CooldownAt(int index) const { return m_RequestCooldown[index]; }
    void *ReadScratch() const { return m_pReadScratch; }
    UInt32 ReadScratchSize() const { return m_nReadScratchSize; }
    Bool8 ScratchInUse() const { return m_bReadScratchInUse; }
    void SetScratchInUse(Bool8 inUse) { m_bReadScratchInUse = inUse; }

    int CountRequestsWithStatus(int32 status) const
    {
        int count = 0;
        for (int i = 0; i < BANK_MAX_REQUESTS; i++)
        {
            if (field_24[i].Status == status)
                count++;
        }
        return count;
    }

    int FindRequest(Int16 bank, Int16 slot, Int16 sound) const
    {
        for (int i = 0; i < BANK_MAX_REQUESTS; i++)
        {
            if (field_24[i].Status != BANK_REQUEST_FREE && field_24[i].Bank == bank &&
                field_24[i].BankSlot == slot && field_24[i].Sound == sound)
                return i;
        }
        return -1;
    }

    // Inject malformed request entries to verify completion-path defensive guards.
    void InjectRequest(int index, int32 status, Int16 bank, Int16 slot, Int16 sound, void *buffer, char *data,
                       tBankSlot *bankSlot, UInt32 numBytes)
    {
        field_24[index].Status = status;
        field_24[index].Bank = bank;
        field_24[index].BankSlot = slot;
        field_24[index].Sound = sound;
        field_24[index].pBuffer = buffer;
        field_24[index].pData = data;
        field_24[index].pBankSlot = bankSlot;
        field_24[index].NumBytes = numBytes;
        field_24[index].PackFile = 0;
        field_24[index].Offset = 0;
        m_RequestRetries[index] = 0;
        m_RequestCooldown[index] = 0;
        field_666++;
    }

    tBankSlot *SlotPtr(int slot) { return &m_pBankSlotData[slot]; }
    using CAEBankLoader::InitialiseBankRequests;
};

void StepLoader(TestBankLoader &loader)
{
    CompletePendingCdRead();
    loader.readAudioStreams();
}

// Fail only the startup scratch allocation so fallback Malloc OOM paths can run.
bool InitWithoutScratch(TestBankLoader &loader)
{
    gMallocCalls = 0;
    gMallocFailOnCall = 2;
    bool ok = loader.Initialise();
    gMallocFailOnCall = 0;
    return ok;
}

void TestFullBankNormalAndTransientOom()
{
    ResetStubs();
    std::vector<unsigned char> s0(512, 0x3A);
    std::vector<unsigned char> s1(512, 0x7B);
    PopulateBank(gPackImage, 777, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    SetupStandardConfig(777, 1024, 20000, 1024);

    TestBankLoader loader;
    CHECK(InitWithoutScratch(loader) == true);
    CHECK(loader.ReadScratch() == NULL);
    CHECK(gLiveAllocs == 1);

    // Fail the first two temp buffer allocations to simulate transient OOM.
    gMallocFailCountdown = 2;
    gMallocCalls = 0;
    loader.LoadSoundBank(0, 0);
    CHECK(loader.PendingCount() == 1);

    // Failure #1: no CdStreamRead, stays WAITING, cooldown set to 2.
    loader.readAudioStreams();
    CHECK(gCdReadCalls == 0);
    CHECK(gCdNullBufferCalls == 0);
    CHECK(gLiveAllocs == 1);
    CHECK(!loader.IsSoundBankLoaded(0, 0));
    int idx = loader.FindRequest(0, 0, -1);
    CHECK(idx >= 0);
    if (idx >= 0)
    {
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_WAITING);
        CHECK(loader.RequestAt(idx).pBuffer == NULL);
        CHECK(loader.RequestAt(idx).pData == NULL);
        CHECK(loader.RetriesAt(idx) == 1);
        CHECK(loader.CooldownAt(idx) == 2);
    }
    CHECK(HasDiagSubstring("alloc failed"));

    // Cooldown frames must skip Malloc so heap pressure is not hammered.
    int mallocCallsAfterFail1 = gMallocCalls;
    loader.readAudioStreams();
    loader.readAudioStreams();
    CHECK(gMallocCalls == mallocCallsAfterFail1);

    // Failure #2 triggers on the next pass, advancing cooldown to 4.
    loader.readAudioStreams();
    CHECK(gMallocCalls == mallocCallsAfterFail1 + 1);
    CHECK(gCdReadCalls == 0);
    if (idx >= 0)
    {
        CHECK(loader.RetriesAt(idx) == 2);
        CHECK(loader.CooldownAt(idx) == 4);
    }

    // Drain the 4-frame cooldown, then the 3rd attempt allocates and reads.
    for (int t = 0; t < 4; t++)
        loader.readAudioStreams();
    CHECK(gCdReadCalls == 0);

    loader.readAudioStreams();
    CHECK(gCdReadCalls == 1);
    CHECK(gCdNullBufferCalls == 0);
    CHECK(gLiveAllocs == 2);
    if (idx >= 0)
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_READING);

    // Complete read and verify payload integrity and freed temp buffer.
    StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(0, 0) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);

    UInt32 numBytes = 0;
    UInt16 freq = 0;
    void *buf = loader.GetSoundBuffer(1, 0, &numBytes, &freq);
    CHECK(buf != NULL);
    CHECK(numBytes == 512);
    CHECK(freq == 32000);
    if (buf)
        CHECK(memcmp(buf, &s1[0], 512) == 0);
}

void TestFullBankSustainedOomCancelsCleanly()
{
    ResetStubs();
    std::vector<unsigned char> b0s0(512, 0x11);
    std::vector<unsigned char> b0s1(512, 0x22);
    std::vector<unsigned char> b1s0(256, 0x55);
    std::vector<unsigned char> b1s1(256, 0x66);
    PopulateBank(gPackImage, 500, &b0s0[0], (UInt32)b0s0.size(), &b0s1[0], (UInt32)b0s1.size());
    PopulateBank(gPackImage, 16384, &b1s0[0], (UInt32)b1s0.size(), &b1s1[0], (UInt32)b1s1.size());
    SetupStandardConfig(500, 1024, 16384, 512);

    TestBankLoader loader;
    CHECK(InitWithoutScratch(loader) == true);

    // Preload Bank 1 into slot 0 before injecting sustained OOM for Bank 0.
    loader.LoadSoundBank(1, 0);
    StepLoader(loader);
    StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(1, 0) == true);

    gMallocFailAll = true;
    gCdReadCalls = 0;
    loader.LoadSoundBank(0, 0);
    CHECK(loader.PendingCount() == 1);

    // Pump enough ticks to exceed the 16-retry ceiling and trigger cancellation.
    for (int t = 0; t < 600 && loader.PendingCount() > 0; t++)
        loader.readAudioStreams();

    CHECK(loader.PendingCount() == 0);
    CHECK(loader.CountRequestsWithStatus(BANK_REQUEST_FREE) == BANK_MAX_REQUESTS);
    CHECK(gCdReadCalls == 0);
    CHECK(gCdNullBufferCalls == 0);
    CHECK(gLiveAllocs == 1);
    CHECK(loader.IsSoundBankLoaded(1, 0) == true);
    CHECK(!loader.IsSoundBankLoaded(0, 0));
    CHECK(HasDiagSubstring("request cancelled"));

    // Once memory recovers, slot 0 is unjammed and loads Bank 0 cleanly.
    gMallocFailAll = false;
    loader.LoadSoundBank(0, 0);
    StepLoader(loader);
    StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(0, 0) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);
}

void TestOtherSlotsProceedWhileSameSlotPreservesOrder()
{
    ResetStubs();
    std::vector<unsigned char> big0(16384, 0xA1);
    std::vector<unsigned char> big1(16384, 0xA2);
    std::vector<unsigned char> small0(256, 0xB1);
    std::vector<unsigned char> small1(256, 0xB2);
    PopulateBank(gPackImage, 100, &big0[0], (UInt32)big0.size(), &big1[0], (UInt32)big1.size());
    PopulateBank(gPackImage, 49152, &small0[0], (UInt32)small0.size(), &small1[0], (UInt32)small1.size());
    SetupStandardConfig(100, 32768, 49152, 512);

    TestBankLoader loader;
    CHECK(InitWithoutScratch(loader) == true);

    // Cap allocations at 16 KiB so Bank 0 fails while Bank 1 fits.
    gMallocSizeLimit = 16384;
    loader.LoadSoundBank(0, 0);
    loader.LoadSoundBank(1, 0);
    loader.LoadSoundBank(1, 1);

    // Slot 0 keeps Bank 1 behind Bank 0 while slot 1 starts immediately.
    loader.readAudioStreams();
    CHECK(loader.FindRequest(0, 0, -1) >= 0);
    CHECK(loader.RequestAt(loader.FindRequest(0, 0, -1)).Status == BANK_REQUEST_WAITING);
    CHECK(loader.RequestAt(loader.FindRequest(1, 0, -1)).Status == BANK_REQUEST_WAITING);
    CHECK(loader.RequestAt(loader.FindRequest(1, 1, -1)).Status == BANK_REQUEST_READING);

    // Complete slot 1 while slot 0 remains ordered behind Bank 0.
    StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(1, 1) == true);
    CHECK(!loader.IsSoundBankLoaded(1, 0));
    CHECK(!loader.IsSoundBankLoaded(0, 0));

    // Lift allocation cap and verify Bank 0 finishes before Bank 1 on slot 0.
    gMallocSizeLimit = 0;
    bool sawBank0OnSlot0 = false;
    for (int t = 0; t < 20; t++)
    {
        StepLoader(loader);
        if (loader.IsSoundBankLoaded(0, 0))
            sawBank0OnSlot0 = true;
    }
    CHECK(sawBank0OnSlot0 == true);
    CHECK(loader.IsSoundBankLoaded(1, 0) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);
}

void TestSingleSoundPhase1AndPhase2OomRecovery()
{
    ResetStubs();
    std::vector<unsigned char> s0(1000, 0x41);
    std::vector<unsigned char> s1(6000, 0x9E);
    PopulateBank(gPackImage, 333, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    SetupStandardConfig(333, 7000, 32768, 1024);

    TestBankLoader loader;
    CHECK(InitWithoutScratch(loader) == true);

    // Phase 1 OOM on header read, then Phase 2 OOM on sound payload read.
    gMallocFailCountdown = 1;
    loader.LoadSound(0, 1, 2);
    loader.readAudioStreams();
    CHECK(gCdReadCalls == 0);
    int idx = loader.FindRequest(0, 2, 1);
    CHECK(idx >= 0);
    if (idx >= 0)
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_WAITING);

    // Drain cooldown so Phase 1 header read succeeds.
    loader.readAudioStreams();
    loader.readAudioStreams();
    loader.readAudioStreams();
    CHECK(gCdReadCalls == 1);
    if (idx >= 0)
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_READING);

    // Now fail Phase 2 allocation twice right when Phase 1 completes.
    gMallocFailCountdown = 2;
    StepLoader(loader);
    CHECK(gCdReadCalls == 1);
    CHECK(gCdNullBufferCalls == 0);
    CHECK(gLiveAllocs == 1);
    UInt32 savedOffset = 0;
    UInt32 savedNumBytes = 0;
    if (idx >= 0)
    {
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_WAITING_SOUND);
        CHECK(loader.RequestAt(idx).pBuffer == NULL);
        CHECK(loader.RequestAt(idx).pData == NULL);
        CHECK(loader.RetriesAt(idx) == 1);
        savedOffset = loader.RequestAt(idx).Offset;
        savedNumBytes = loader.RequestAt(idx).NumBytes;
        CHECK(savedOffset == 333 + (UInt32)sizeof(tBankHeader) + 1000);
        CHECK(savedNumBytes == 6000);
    }

    // Pump past second Phase 2 failure and verify Offset and NumBytes stay intact.
    for (int t = 0; t < 20 && !loader.IsSoundLoaded(0, 1, 2); t++)
    {
        StepLoader(loader);
        if (idx >= 0 && loader.RequestAt(idx).Status == BANK_REQUEST_WAITING_SOUND)
        {
            CHECK(loader.RequestAt(idx).Offset == savedOffset);
            CHECK(loader.RequestAt(idx).NumBytes == savedNumBytes);
        }
    }

    // Header was read once and payload once; total CdStreamRead calls must be 2.
    CHECK(gCdReadCalls == 2);
    CHECK(loader.IsSoundLoaded(0, 1, 2) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);

    UInt32 numBytes = 0;
    UInt16 freq = 0;
    void *buf = loader.GetSoundBuffer(1, 2, &numBytes, &freq);
    CHECK(buf != NULL);
    CHECK(numBytes == 6000);
    CHECK(freq == 32000);
    if (buf)
        CHECK(memcmp(buf, &s1[0], 6000) == 0);

    // Sustained Phase 2 OOM cancels cleanly and leaves slot unloaded.
    loader.LoadSound(0, 0, 3);
    StepLoader(loader);
    CHECK(gCdReadCalls == 3);
    gMallocFailAll = true;
    for (int t = 0; t < 600 && loader.PendingCount() > 0; t++)
        StepLoader(loader);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);
    CHECK(!loader.IsSoundLoaded(0, 0, 3));
    CHECK(loader.GetSoundBuffer(0, 3, &numBytes, &freq) == NULL);
}

void TestCdStreamReadFailureAndReadErrorRecovery()
{
    ResetStubs();
    std::vector<unsigned char> s0(512, 0xD4);
    std::vector<unsigned char> s1(512, 0xE5);
    PopulateBank(gPackImage, 256, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    SetupStandardConfig(256, 1024, 16384, 1024);

    TestBankLoader loader;
    CHECK(loader.Initialise() == true);
    CHECK(loader.ReadScratch() != NULL);
    CHECK(gLiveAllocs == 2);
    gMallocCalls = 0;

    // Inject CdStreamRead returning 0; scratch must be released immediately and retried.
    gCdFailCountdown = 2;
    gCdBusyOnFail = true;
    loader.LoadSoundBank(0, 0);
    loader.readAudioStreams();
    CHECK(gLiveAllocs == 2);
    CHECK(gMallocCalls == 0);
    CHECK(!loader.ScratchInUse());
    int idx = loader.FindRequest(0, 0, -1);
    CHECK(idx >= 0);
    if (idx >= 0)
    {
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_WAITING);
        CHECK(loader.RequestAt(idx).pBuffer == NULL);
        CHECK(loader.RequestAt(idx).pData == NULL);
        CHECK(loader.RetriesAt(idx) == 1);
    }
    CHECK(HasDiagSubstring("stream failed"));

    // Clear busy state and let retries proceed until queued, then inject a read error.
    gCdStatus = 0;
    gCdBusyOnFail = false;
    gCdNextReadError = true;
    for (int t = 0; t < 20; t++)
    {
        loader.readAudioStreams();
        if (idx >= 0 && loader.RequestAt(idx).Status == BANK_REQUEST_READING)
            break;
    }
    CHECK(idx >= 0 && loader.RequestAt(idx).Status == BANK_REQUEST_READING);
    CHECK(loader.ScratchInUse() == true);

    // Read completes with CDSTREAM_STATUS_READ_ERROR: must release scratch and roll back to WAITING.
    CompletePendingCdRead();
    CHECK(gCdStatus == CDSTREAM_STATUS_READ_ERROR);
    loader.readAudioStreams();
    CHECK(gLiveAllocs == 2);
    CHECK(!loader.ScratchInUse());
    CHECK(!loader.IsSoundBankLoaded(0, 0));
    if (idx >= 0)
    {
        CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_WAITING);
        CHECK(loader.RequestAt(idx).pBuffer == NULL);
    }

    // Subsequent retry succeeds and loads the full bank payload cleanly.
    for (int t = 0; t < 20 && !loader.IsSoundBankLoaded(0, 0); t++)
        StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(0, 0) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 2);
    CHECK(gMallocCalls == 0);
    CHECK(!loader.ScratchInUse());

    // Exercise CdStreamRead returning 0 and read error during single-sound phase 2.
    loader.LoadSound(0, 1, 1);
    StepLoader(loader);
    int sndIdx = loader.FindRequest(0, 1, 1);
    CHECK(sndIdx >= 0);
    gCdFailCountdown = 1;
    StepLoader(loader);
    CHECK(gLiveAllocs == 2);
    CHECK(!loader.ScratchInUse());
    if (sndIdx >= 0)
    {
        CHECK(loader.RequestAt(sndIdx).Status == BANK_REQUEST_WAITING_SOUND);
        CHECK(loader.RequestAt(sndIdx).pBuffer == NULL);
        CHECK(loader.RequestAt(sndIdx).pData == NULL);
    }

    // Next Phase 2 read queues then finishes with CDSTREAM_STATUS_READ_ERROR.
    gCdNextReadError = true;
    for (int t = 0; t < 10; t++)
    {
        loader.readAudioStreams();
        if (sndIdx >= 0 && loader.RequestAt(sndIdx).Status == BANK_REQUEST_READING_SOUND)
            break;
    }
    CHECK(sndIdx >= 0 && loader.RequestAt(sndIdx).Status == BANK_REQUEST_READING_SOUND);
    CompletePendingCdRead();
    loader.readAudioStreams();
    CHECK(gLiveAllocs == 2);
    CHECK(!loader.ScratchInUse());
    CHECK(!loader.IsSoundLoaded(0, 1, 1));
    if (sndIdx >= 0)
        CHECK(loader.RequestAt(sndIdx).Status == BANK_REQUEST_WAITING_SOUND);

    // Final retry succeeds and loads the lone sound payload intact.
    for (int t = 0; t < 20 && !loader.IsSoundLoaded(0, 1, 1); t++)
        StepLoader(loader);
    CHECK(loader.IsSoundLoaded(0, 1, 1) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 2);
    CHECK(gMallocCalls == 0);
    CHECK(!loader.ScratchInUse());
}

// Wait as a mission script does: poll the loading status once per frame.
int FramesUntilScriptGoesOn(TestBankLoader &loader, UInt16 bank, int sound, Int16 slot, bool askEveryFrame)
{
    const int FRAME_LIMIT = 3000;
    for (int frame = 0; frame < FRAME_LIMIT; frame++)
    {
        if (askEveryFrame && sound >= 0)
            loader.LoadSound(bank, (UInt16)sound, slot);
        if (sound >= 0 ? loader.GetSoundLoadingStatus(bank, (UInt16)sound, slot) == 1
                       : loader.GetSoundBankLoadingStatus(bank, slot))
            return frame;
        StepLoader(loader);
    }
    return -1;
}

void TestScriptGoesOnWithoutUnreadableSpeech()
{
    ResetStubs();
    std::vector<unsigned char> s0(512, 0x1C);
    std::vector<unsigned char> s1(512, 0x2D);
    PopulateBank(gPackImage, 256, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    PopulateBank(gPackImage, 16384, &s1[0], (UInt32)s1.size(), &s0[0], (UInt32)s0.size());
    SetupStandardConfig(256, 1024, 16384, 1024);

    TestBankLoader loader;
    CHECK(loader.Initialise() == true);

    // A healthy card: the script waits exactly until the line is in memory.
    loader.LoadSound(0, 0, 0);
    int frames = FramesUntilScriptGoesOn(loader, 0, 0, 0, false);
    CHECK(frames > 0 && frames <= 4);
    CHECK(loader.IsSoundLoaded(0, 0, 0));

    // Every read starts and then fails, as on a card with a bad sector.
    gCdEveryReadFails = true;
    loader.LoadSound(0, 1, 0);
    CHECK(loader.GetSoundLoadingStatus(0, 1, 0) == 0);
    frames = FramesUntilScriptGoesOn(loader, 0, 1, 0, false);
    printf("line that cannot be read: script goes on after %d frames\n", frames);
    CHECK(frames > 0);
    CHECK(loader.PendingCount() == 0);
    CHECK(!loader.IsSoundLoaded(0, 1, 0));

    // A script asking again every frame goes on as well.
    frames = FramesUntilScriptGoesOn(loader, 1, 0, 1, true);
    printf("line asked for every frame: script goes on after %d frames\n", frames);
    CHECK(frames > 0);

    // A read refused before it starts, for a whole mission bank
    gCdEveryReadFails = false;
    gCdFailCountdown = 1000000;
    loader.LoadSoundBank(1, 2);
    CHECK(!loader.GetSoundBankLoadingStatus(1, 2));
    frames = FramesUntilScriptGoesOn(loader, 1, -1, 2, false);
    printf("bank that cannot be read: script goes on after %d frames\n", frames);
    CHECK(frames > 0);
    CHECK(!loader.IsSoundBankLoaded(1, 2));

    // Failing requests fill the ring, so the next line is never queued.
    for (int i = 0; loader.PendingCount() < BANK_MAX_REQUESTS && i < BANK_MAX_REQUESTS; i++)
        loader.LoadSound(0, (UInt16)(2 + i), 3);
    CHECK(loader.PendingCount() == BANK_MAX_REQUESTS);
    loader.LoadSound(1, 1, 0);
    CHECK(loader.FindRequest(1, 0, 1) < 0);
    CHECK(loader.GetSoundLoadingStatus(1, 1, 0) == 1);

    // The card recovers: other lines load, and the lost one loads when asked again.
    gCdFailCountdown = 0;
    loader.InitialiseBankRequests();
    loader.LoadSound(0, 1, 0);
    frames = FramesUntilScriptGoesOn(loader, 0, 1, 0, false);
    CHECK(frames > 0 && frames <= 4);
    CHECK(loader.IsSoundLoaded(0, 1, 0));
    gCdEveryReadFails = true;
    loader.LoadSound(0, 0, 0);
    CHECK(FramesUntilScriptGoesOn(loader, 0, 0, 0, false) > 0);
    gCdEveryReadFails = false;
    loader.LoadSound(1, 0, 0);
    CHECK(loader.GetSoundLoadingStatus(1, 0, 0) == 0);
    CHECK(FramesUntilScriptGoesOn(loader, 1, 0, 0, false) > 0);
    CHECK(loader.IsSoundLoaded(1, 0, 0));
    loader.LoadSound(0, 0, 0);
    CHECK(loader.GetSoundLoadingStatus(0, 0, 0) == 0);
    CHECK(FramesUntilScriptGoesOn(loader, 0, 0, 0, false) > 0);
    CHECK(loader.IsSoundLoaded(0, 0, 0));
}

void TestDefensiveCompletionGuards()
{
    ResetStubs();
    std::vector<unsigned char> s0(256, 0x33);
    std::vector<unsigned char> s1(256, 0x44);
    PopulateBank(gPackImage, 0, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    SetupStandardConfig(0, 512, 8192, 512);

    TestBankLoader loader;
    CHECK(loader.Initialise() == true);

    // Case A: BANK_REQUEST_READING with NULL pBuffer and non-NULL offset pData.
    loader.InjectRequest(0, BANK_REQUEST_READING, 0, 0, -1, NULL, (char *)0x1234, loader.SlotPtr(0), 512);
    // Case B: BANK_REQUEST_READING with valid pBuffer but NULL pBankSlot.
    void *dummyBuf = CMemoryMgr::Malloc(4096, 0);
    loader.InjectRequest(1, BANK_REQUEST_READING, 0, 1, -1, dummyBuf, (char *)dummyBuf, NULL, 512);
    // Case C: BANK_REQUEST_READING_SOUND with NULL pData.
    void *dummyBuf2 = CMemoryMgr::Malloc(4096, 0);
    loader.InjectRequest(2, BANK_REQUEST_READING_SOUND, 0, 2, 0, dummyBuf2, NULL, loader.SlotPtr(2), 256);
    // Case D: BANK_REQUEST_READING with oversized NumBytes exceeding SRAM capacity.
    void *dummyBuf3 = CMemoryMgr::Malloc(4096, 0);
    loader.InjectRequest(3, BANK_REQUEST_READING, 0, 3, -1, dummyBuf3, (char *)dummyBuf3, loader.SlotPtr(3),
                         0x10000000u);
    // Case E: BANK_REQUEST_READING holding the reusable scratch buffer with NULL pBankSlot.
    loader.SetScratchInUse(true);
    loader.InjectRequest(4, BANK_REQUEST_READING, 0, 1, -1, loader.ReadScratch(), (char *)loader.ReadScratch(), NULL,
                         512);

    gCdStatus = 0;
    loader.readAudioStreams();

    CHECK(loader.PendingCount() == 0);
    CHECK(loader.CountRequestsWithStatus(BANK_REQUEST_FREE) == BANK_MAX_REQUESTS);
    CHECK(gLiveAllocs == 2);
    CHECK(!loader.ScratchInUse());
    CHECK(!loader.IsSoundBankLoaded(0, 0));
    CHECK(!loader.IsSoundBankLoaded(0, 1));
    CHECK(!loader.IsSoundLoaded(0, 0, 2));
    CHECK(!loader.IsSoundBankLoaded(0, 3));
}

void TestRingWraparoundAndInitOom()
{
    ResetStubs();
    std::vector<unsigned char> big0(16384, 0x71);
    std::vector<unsigned char> big1(16384, 0x72);
    std::vector<unsigned char> small0(256, 0x81);
    std::vector<unsigned char> small1(256, 0x82);
    PopulateBank(gPackImage, 0, &big0[0], (UInt32)big0.size(), &big1[0], (UInt32)big1.size());
    PopulateBank(gPackImage, 49152, &small0[0], (UInt32)small0.size(), &small1[0], (UInt32)small1.size());
    SetupStandardConfig(0, 32768, 49152, 512);

    // First verify Initialise fails cleanly when field_1c Malloc returns NULL.
    {
        gMallocFailCountdown = 1;
        TestBankLoader initFailLoader;
        CHECK(initFailLoader.Initialise() == false);
        CHECK(gLiveAllocs == 0);
    }

    // Now test ring wraparound past a stuck retrying request at index 0.
    TestBankLoader loader;
    CHECK(InitWithoutScratch(loader) == true);

    gMallocSizeLimit = 16384;
    loader.LoadSoundBank(0, 0);
    loader.readAudioStreams();
    CHECK(loader.FindRequest(0, 0, -1) == 0);

    // Enqueue and complete 55 other requests across slots 1..3 so field_668 wraps past 0.
    for (int round = 0; round < 55; round++)
    {
        Int16 slot = (Int16)(1 + (round % 3));
        loader.SlotPtr(slot)->Bank = -1;
        loader.LoadSoundBank(1, slot);
        StepLoader(loader);
        StepLoader(loader);
        CHECK(loader.IsSoundBankLoaded(1, slot) == true);
    }

    // Index 0 must remain intact after wraparound and succeed once memory recovers.
    CHECK(loader.PendingCount() == 1);
    CHECK(loader.RequestAt(0).Status == BANK_REQUEST_WAITING);
    CHECK(loader.RequestAt(0).Bank == 0 && loader.RequestAt(0).BankSlot == 0);
    gMallocSizeLimit = 0;
    for (int t = 0; t < 40 && !loader.IsSoundBankLoaded(0, 0); t++)
        StepLoader(loader);
    CHECK(loader.IsSoundBankLoaded(0, 0) == true);
    CHECK(loader.PendingCount() == 0);
    CHECK(gLiveAllocs == 1);
}

void TestScratchBufferReuseAndDestructor()
{
    ResetStubs();
    // Size bank 0 so NumSectors is exactly 128 sectors (256 KiB).
    const UInt32 exactBankBytes = 126u * 2048u - (UInt32)sizeof(tBankHeader);
    const UInt32 exactS0Bytes = exactBankBytes / 2;
    const UInt32 exactS1Bytes = exactBankBytes - exactS0Bytes;
    std::vector<unsigned char> exactS0(exactS0Bytes, 0x2A);
    std::vector<unsigned char> exactS1(exactS1Bytes, 0x5C);
    std::vector<unsigned char> smallS0(512, 0x91);
    std::vector<unsigned char> smallS1(1536, 0xE7);
    PopulateBank(gPackImage, 2048, &exactS0[0], exactS0Bytes, &exactS1[0], exactS1Bytes);
    PopulateBank(gPackImage, 270336, &smallS0[0], (UInt32)smallS0.size(), &smallS1[0], (UInt32)smallS1.size());
    SetupConfigWithSlotBytes(327680, 2048, exactBankBytes, 270336, (UInt32)(smallS0.size() + smallS1.size()));

    {
        TestBankLoader loader;
        CHECK(loader.Initialise() == true);
        CHECK(loader.ReadScratch() != NULL);
        CHECK(loader.ReadScratchSize() == BANK_READ_SCRATCH_BYTES);
        CHECK(!loader.ScratchInUse());
        CHECK(gLiveAllocs == 2);

        gMallocCalls = 0;

        // Small full bank reuses the preallocated scratch buffer with zero Malloc calls.
        loader.LoadSoundBank(1, 0);
        loader.readAudioStreams();
        int idx = loader.FindRequest(1, 0, -1);
        CHECK(idx >= 0);
        if (idx >= 0)
        {
            CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_READING);
            CHECK(loader.RequestAt(idx).pBuffer == loader.ReadScratch());
        }
        CHECK(loader.ScratchInUse() == true);
        CHECK(gMallocCalls == 0);
        CHECK(gLiveAllocs == 2);

        StepLoader(loader);
        CHECK(loader.IsSoundBankLoaded(1, 0) == true);
        CHECK(!loader.ScratchInUse());
        CHECK(gMallocCalls == 0);
        CHECK(gLiveAllocs == 2);

        // Lone sound Phase 1 and Phase 2 both reuse the same scratch buffer.
        loader.LoadSound(1, 1, 1);
        loader.readAudioStreams();
        int sndIdx = loader.FindRequest(1, 1, 1);
        CHECK(sndIdx >= 0);
        if (sndIdx >= 0)
            CHECK(loader.RequestAt(sndIdx).pBuffer == loader.ReadScratch());
        CHECK(loader.ScratchInUse() == true);
        CHECK(gMallocCalls == 0);

        StepLoader(loader);
        if (sndIdx >= 0)
        {
            CHECK(loader.RequestAt(sndIdx).Status == BANK_REQUEST_READING_SOUND);
            CHECK(loader.RequestAt(sndIdx).pBuffer == loader.ReadScratch());
        }
        CHECK(loader.ScratchInUse() == true);
        CHECK(gMallocCalls == 0);

        StepLoader(loader);
        CHECK(loader.IsSoundLoaded(1, 1, 1) == true);
        CHECK(!loader.ScratchInUse());
        CHECK(gMallocCalls == 0);
        CHECK(gLiveAllocs == 2);

        UInt32 numBytes = 0;
        UInt16 freq = 0;
        void *buf = loader.GetSoundBuffer(1, 1, &numBytes, &freq);
        CHECK(buf != NULL && numBytes == 1536 && freq == 32000);
        if (buf)
            CHECK(memcmp(buf, &smallS1[0], 1536) == 0);

        // Exact 256 KiB read succeeds even when all heap Malloc calls fail.
        gMallocFailAll = true;
        loader.LoadSoundBank(0, 2);
        loader.readAudioStreams();
        int exactIdx = loader.FindRequest(0, 2, -1);
        CHECK(exactIdx >= 0);
        if (exactIdx >= 0)
        {
            CHECK(loader.RequestAt(exactIdx).Status == BANK_REQUEST_READING);
            CHECK(loader.RequestAt(exactIdx).pBuffer == loader.ReadScratch());
        }
        CHECK(loader.ScratchInUse() == true);
        CHECK(gMallocCalls == 0);

        StepLoader(loader);
        CHECK(loader.IsSoundBankLoaded(0, 2) == true);
        CHECK(!loader.ScratchInUse());
        CHECK(gMallocCalls == 0);
        CHECK(gLiveAllocs == 2);

        buf = loader.GetSoundBuffer(1, 2, &numBytes, &freq);
        CHECK(buf != NULL && numBytes == exactS1Bytes);
        if (buf)
            CHECK(memcmp(buf, &exactS1[0], exactS1Bytes) == 0);
    }

    // Destructor must free both field_1c and the preallocated read scratch buffer.
    CHECK(gLiveAllocs == 0);
}

void TestOversizedFallbackAndOom()
{
    ResetStubs();
    // Bank 0 payload is 256 KiB, so header plus padding exceeds the 256 KiB scratch buffer.
    const UInt32 bigHalf = 128u * 1024u;
    std::vector<unsigned char> bigS0(bigHalf, 0x61);
    std::vector<unsigned char> bigS1(bigHalf, 0x62);
    std::vector<unsigned char> smallS0(512, 0x73);
    std::vector<unsigned char> smallS1(512, 0x74);
    PopulateBank(gPackImage, 0, &bigS0[0], bigHalf, &bigS1[0], bigHalf);
    PopulateBank(gPackImage, 294912, &smallS0[0], (UInt32)smallS0.size(), &smallS1[0], (UInt32)smallS1.size());
    SetupConfigWithSlotBytes(327680, 0, bigHalf * 2u, 294912, 1024);

    {
        TestBankLoader loader;
        CHECK(loader.Initialise() == true);
        CHECK(loader.ReadScratch() != NULL);
        CHECK(gLiveAllocs == 2);
        gMallocCalls = 0;

        // Transient OOM on oversized read retries cleanly without consuming the scratch buffer.
        gMallocFailCountdown = 1;
        loader.LoadSoundBank(0, 0);
        loader.readAudioStreams();
        CHECK(gMallocCalls == 1);
        CHECK(gCdReadCalls == 0);
        CHECK(gLiveAllocs == 2);
        CHECK(!loader.ScratchInUse());
        CHECK(HasDiagSubstring("alloc failed"));

        // Drain 2-frame cooldown, then fallback Malloc succeeds for the oversized bank.
        loader.readAudioStreams();
        loader.readAudioStreams();
        loader.readAudioStreams();
        CHECK(gMallocCalls == 2);
        CHECK(gCdReadCalls == 1);
        CHECK(gLiveAllocs == 3);
        CHECK(!loader.ScratchInUse());
        int idx = loader.FindRequest(0, 0, -1);
        CHECK(idx >= 0);
        if (idx >= 0)
        {
            CHECK(loader.RequestAt(idx).Status == BANK_REQUEST_READING);
            CHECK(loader.RequestAt(idx).pBuffer != NULL);
            CHECK(loader.RequestAt(idx).pBuffer != loader.ReadScratch());
        }

        StepLoader(loader);
        CHECK(loader.IsSoundBankLoaded(0, 0) == true);
        CHECK(gLiveAllocs == 2);
        CHECK(!loader.ScratchInUse());

        UInt32 numBytes = 0;
        UInt16 freq = 0;
        void *buf = loader.GetSoundBuffer(1, 0, &numBytes, &freq);
        CHECK(buf != NULL && numBytes == bigHalf);
        if (buf)
            CHECK(memcmp(buf, &bigS1[0], bigHalf) == 0);

        // Sustained OOM on an oversized bank cancels cleanly after the retry limit.
        gMallocFailAll = true;
        loader.LoadSoundBank(0, 1);
        for (int t = 0; t < 600 && loader.PendingCount() > 0; t++)
            loader.readAudioStreams();
        CHECK(loader.PendingCount() == 0);
        CHECK(!loader.IsSoundBankLoaded(0, 1));
        CHECK(gLiveAllocs == 2);
        CHECK(!loader.ScratchInUse());
        CHECK(HasDiagSubstring("request cancelled"));

        // A small bank still loads via scratch while total heap OOM persists.
        int mallocCallsBefore = gMallocCalls;
        loader.LoadSoundBank(1, 2);
        StepLoader(loader);
        StepLoader(loader);
        CHECK(loader.IsSoundBankLoaded(1, 2) == true);
        CHECK(gMallocCalls == mallocCallsBefore);
        CHECK(gLiveAllocs == 2);
        CHECK(!loader.ScratchInUse());
    }

    CHECK(gLiveAllocs == 0);
}

void TestDestructorSyncsPendingCdReadBeforeFree()
{
    ResetStubs();
    std::vector<unsigned char> s0(512, 0x2A);
    std::vector<unsigned char> s1(512, 0x4B);
    PopulateBank(gPackImage, 500, &s0[0], (UInt32)s0.size(), &s1[0], (UInt32)s1.size());
    SetupStandardConfig(500, 1024, 16384, 1024);

    {
        TestBankLoader loader;
        CHECK(loader.Initialise() == true);
        loader.LoadSoundBank(0, 0);
        loader.readAudioStreams();
        CHECK(gCdPending == true);
        CHECK(gCdSyncCalls == 0);
    }

    CHECK(gCdSyncCalls == 1);
    CHECK(gCdSyncLastChannel == BANK_CDSTREAM_CHANNEL);
    CHECK(gCdPending == false);
    CHECK(gCdFreeWhilePending == 0);
    CHECK(gLiveAllocs == 0);
}

}  // namespace

void PortDiagEvent(const char *event, const char *detail)
{
    gDiagEvents.push_back(std::string(event) + ": " + (detail ? detail : ""));
}

void psFatalErrorMessage(const RwChar *) {}

void *CMemoryMgr::Malloc(size_t size, uint32)
{
    gMallocCalls++;
    if (gMallocFailOnCall > 0 && gMallocCalls == gMallocFailOnCall)
    {
        gMallocFailCalls++;
        return NULL;
    }
    if (gMallocFailAll)
    {
        gMallocFailCalls++;
        return NULL;
    }
    if (gMallocFailCountdown > 0)
    {
        gMallocFailCountdown--;
        gMallocFailCalls++;
        return NULL;
    }
    if (gMallocSizeLimit > 0 && size > gMallocSizeLimit)
    {
        gMallocFailCalls++;
        return NULL;
    }
    void *ptr = malloc(size);
    if (ptr)
        gLiveAllocs++;
    return ptr;
}

void CMemoryMgr::Free(void *pMem)
{
    if (pMem)
    {
        if (gCdPending)
            gCdFreeWhilePending++;
        gLiveAllocs--;
        free(pMem);
    }
}

s_native CFileMgr::OpenFile(const char *pFilename, const char *)
{
    for (size_t i = 0; i < gFiles.size(); i++)
    {
        if (gFiles[i].path == pFilename)
        {
            for (int h = 1; h < 16; h++)
            {
                if (!gHandles[h].open)
                {
                    gHandles[h].fileIndex = (int)i;
                    gHandles[h].pos = 0;
                    gHandles[h].open = true;
                    return (s_native)h;
                }
            }
        }
    }
    return 0;
}

int32 CFileMgr::GetTotalSize(s_native id)
{
    if (id <= 0 || id >= 16 || !gHandles[id].open)
        return 0;
    return (int32)gFiles[gHandles[id].fileIndex].data.size();
}

int32 CFileMgr::Read(s_native id, char *pData, int32 size)
{
    if (id <= 0 || id >= 16 || !gHandles[id].open || size <= 0)
        return 0;
    const std::vector<unsigned char> &bytes = gFiles[gHandles[id].fileIndex].data;
    size_t avail = bytes.size() > gHandles[id].pos ? bytes.size() - gHandles[id].pos : 0;
    size_t take = avail < (size_t)size ? avail : (size_t)size;
    if (take > 0)
        memcpy(pData, &bytes[gHandles[id].pos], take);
    gHandles[id].pos += take;
    return (int32)take;
}

int32 CFileMgr::CloseFile(s_native id)
{
    if (id > 0 && id < 16)
        gHandles[id].open = false;
    return 0;
}

int CdStreamOpen(const char *, bool)
{
    return 0;
}

int CdStreamRead(int, void *pBuffer, unsigned int posn, unsigned int size)
{
    gCdReadCalls++;
    if (!pBuffer)
    {
        gCdNullBufferCalls++;
        return 0;
    }
    if (gCdFailCountdown > 0)
    {
        gCdFailCountdown--;
        if (gCdBusyOnFail)
            gCdStatus = CDSTREAM_STATUS_READING;
        return 0;
    }
    size_t byteOffset = (size_t)(posn & CDSTREAM_SECTOR_MASK) * CDSTREAM_SECTOR_SIZE;
    size_t byteCount = (size_t)size * CDSTREAM_SECTOR_SIZE;
    memset(pBuffer, 0, byteCount);
    if (byteOffset < gPackImage.size())
    {
        size_t copy = gPackImage.size() - byteOffset;
        if (copy > byteCount)
            copy = byteCount;
        memcpy(pBuffer, &gPackImage[byteOffset], copy);
    }
    gCdPending = true;
    gCdStatus = CDSTREAM_STATUS_READING;
    return 1;
}

int CdStreamGetStatus(int)
{
    int status = gCdStatus;
    if (status == CDSTREAM_STATUS_READ_ERROR)
        gCdStatus = 0;
    return status;
}

int CdStreamSync(int cid)
{
    gCdSyncCalls++;
    gCdSyncLastChannel = cid;
    CompletePendingCdRead();
    return 0;
}

Int32 CAEAudioUtility::ConvertFromBytesToMS(UInt32 NumBytes, UInt32 SamplesPerSecond, UInt16 NumChannels)
{
    if (!SamplesPerSecond || !NumChannels)
        return 0;
    return (Int32)((NumBytes * 500u) / (SamplesPerSecond * NumChannels));
}

int main()
{
    TestFullBankNormalAndTransientOom();
    TestFullBankSustainedOomCancelsCleanly();
    TestOtherSlotsProceedWhileSameSlotPreservesOrder();
    TestSingleSoundPhase1AndPhase2OomRecovery();
    TestCdStreamReadFailureAndReadErrorRecovery();
    TestScriptGoesOnWithoutUnreadableSpeech();
    TestDefensiveCompletionGuards();
    TestRingWraparoundAndInitOom();
    TestScratchBufferReuseAndDestructor();
    TestOversizedFallbackAndOom();
    TestDestructorSyncsPendingCdReadBeforeFree();

    if (gFailures)
        fprintf(stderr, "%d failure(s)\n", gFailures);
    return gFailures ? 1 : 0;
}
