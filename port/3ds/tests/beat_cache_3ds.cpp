// Host unit tests for beat header cache hits, invalidation, and cleanup
#include "Audio/AEAudioChannel.h"
#include "Audio/AEAudioEnvironment.h"
#include "Audio/AEAudioHardware.h"
#include "Audio/AEAudioUtility.h"
#include "Audio/AEMP3BankLoader.h"
#include "Audio/AESmoothFadeThread.h"
#include "Audio/AEStaticChannel.h"
#include "Audio/AEStreamThread.h"
#include "Audio/AEStreamingChannel.h"
#include "Audio/AETrackLoader.h"
#include "Audio/AEUserRadioTrackManager.h"
#include "Audio/eax.h"
#include "Core/Timer.h"
#include "FrontEnd/Frontend.h"
#include "skeleton/skeleton.h"
#include "win/osw.h"

#include <stdio.h>
#include <string.h>

namespace {

int failures;
int mockActiveTrackId = -1;
long int mockPlayTimeMs = 0;
int readHeaderCalls = 0;
unsigned int lastReadTrackId = 0;
bool returnNullHeader = false;
int trackLoaderInstances = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

}  // namespace

// Minimal stubs for CAEAudioHardware linkage
RsGlobalType RsGlobal;
CMenuManager FrontEndMenuManager;
CUserTracksStuff userTracksStuff;
float CTimer::ms_fTimeStep = 1.0f;
float CTimer::ms_fTimeStepNonClipped = 1.0f;

extern "C" {
const GUID GUID_NULL = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
const GUID IID_IDirectSound3DBuffer = {1, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
const GUID IID_IDirectSound3DListener = {2, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
const GUID IID_IKsPropertySet = {3, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
const GUID EAXPROPERTYID_EAX40_Context = {4, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
const GUID EAXPROPERTYID_EAX40_FXSlot0 = {5, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
HRESULT WINAPI CoInitialize(LPVOID) { return S_OK; }
HRESULT WINAPI DirectSoundCreate8(LPCGUID, LPDIRECTSOUND8 *, LPUNKNOWN) { return E_FAIL; }
void WINAPI Sleep(DWORD) {}
}

bool IsForeground() { return true; }

Bool8 CAEBankLoader::Initialise() { return true; }
float CAEBankLoader::GetSoundHeadroom(UInt16, Int16) { return 0.0f; }
void CAEBankLoader::readAudioStreams() {}
void CAEBankLoader::UpdateVirtualChannels(tVirtualChannelSettings *, Int16 *, Int16 *) {}

CAEMP3BankLoader::CAEMP3BankLoader() {}
CAEMP3BankLoader::~CAEMP3BankLoader() {}
int CAEMP3BankLoader::GetLoopOffset(UInt16, Int16) { return 0; }
Bool8 CAEMP3BankLoader::IsSoundLoaded(UInt16, UInt16, Int16) { return false; }
void CAEMP3BankLoader::LoadSoundBank(UInt16, Int16) {}
void *CAEMP3BankLoader::GetSoundBuffer(UInt16, Int16, UInt32 *, UInt16 *) { return NULL; }
Bool8 CAEMP3BankLoader::IsSoundBankLoaded(UInt16, Int16) { return false; }
UInt8 CAEMP3BankLoader::GetSoundLoadingStatus(UInt16, UInt16, Int16) { return 0; }
bool CAEMP3BankLoader::GetSoundBankLoadingStatus(UInt16, Int16) { return false; }
void CAEMP3BankLoader::LoadSound(UInt16, UInt16, Int16) {}

CAETrackLoader::CAETrackLoader() : m_bInitialised(false), m_numTracks(0), m_numPacks(0), m_pTrackLookupTable(NULL),
                                   m_pStreamPackTable(NULL), m_bStreamsOnDvd(false), m_pDvdGamePath(NULL)
{
    trackLoaderInstances++;
}
CAETrackLoader::~CAETrackLoader() { trackLoaderInstances--; }
bool CAETrackLoader::Initialise() { return true; }
bool CAETrackLoader::isCurrentAudioStreamAvailable() { return true; }

tTrackHeader *CAETrackLoader::ReadTrackHeader(unsigned int TrackID)
{
    readHeaderCalls++;
    lastReadTrackId = TrackID;
    if (returnNullHeader)
        return NULL;
    tTrackHeader *header = new tTrackHeader;
    memset(header, 0, sizeof(*header));
    // Distinct beat intervals per track ID to verify header switches
    int stepMs = (TrackID == 10) ? 500 : 1000;
    for (int i = 0; i < 10; i++) {
        header->BeatInfoList[i].Time = (i + 1) * stepMs;
        header->BeatInfoList[i].Type = (TrackID == 10) ? 1 : 2;
    }
    header->BeatInfoList[10].Time = -1;
    header->BeatInfoList[10].Type = 0;
    return header;
}

CAEAudioChannel::CAEAudioChannel(IDirectSound *, UInt16, UInt32, UInt16) {}
CAEAudioChannel::~CAEAudioChannel() {}
void CAEAudioChannel::SetPosition(CVector *) {}
Bool8 CAEAudioChannel::SetReverbAndDepth(Int8, Int32) { return false; }
void CAEAudioChannel::UpdateEnvironmentWithSoundType(Bool8) {}
void CAEAudioChannel::SetVolume(float) {}
void CAEAudioChannel::SetFrequencyScalingFactor(float) {}
float CAEAudioUtility::AudioLog10(float) { return 0.0f; }

CAEStreamThread::CAEStreamThread() {}
CAEStreamThread::~CAEStreamThread() {}
bool CAEStreamThread::Initialise(CAEStreamingChannel *) { return true; }
void CAEStreamThread::WaitForExit() {}
int CAEStreamThread::GetActiveTrackID() { return mockActiveTrackId; }
int CAEStreamThread::GetTrackLengthMs() { return 60000; }
long int CAEStreamThread::GetTrackPlayTime() { return mockPlayTimeMs; }
int CAEStreamThread::GetPlayingTrackID() { return mockActiveTrackId; }
void CAEStreamThread::Stop() {}
void CAEStreamThread::Start() {}
void CAEStreamThread::PlayTrack(unsigned int, int, unsigned int, char, bool, bool) {}
void CAEStreamThread::StopTrack() {}

CAEStaticChannel::CAEStaticChannel(IDirectSound *ds, UInt16 ch, Bool8 hw, UInt32 freq, UInt16 bits)
    : CAEAudioChannel(ds, ch, freq, bits)
{
    (void)hw;
}
CAEStaticChannel::~CAEStaticChannel() {}
void CAEStaticChannel::Service() {}
Bool8 CAEStaticChannel::IsSoundPlaying() { return false; }
long int CAEStaticChannel::GetPlayTime() { return -1; }
long int CAEStaticChannel::GetLength() { return 0; }
void CAEStaticChannel::Play(Int16, Int8, float) {}
void CAEStaticChannel::SynchPlayback() {}
void CAEStaticChannel::Stop() {}
Bool8 CAEStaticChannel::SetAudioData(void *, UInt32, UInt16, Int16, Int16, UInt16) { return false; }

CAEStreamingChannel::CAEStreamingChannel(IDirectSound *ds, UInt16 ch) : CAEAudioChannel(ds, ch, 48000, 16) {}
CAEStreamingChannel::~CAEStreamingChannel() {}
void CAEStreamingChannel::Service() {}
void CAEStreamingChannel::Play(Int16, Int8, float) {}
void CAEStreamingChannel::SetFrequencyScalingFactor(float) {}
long CAEStreamingChannel::GetLength() { return 0; }
long CAEStreamingChannel::GetPlayTime() { return -1; }
Bool8 CAEStreamingChannel::IsSoundPlaying() { return false; }
bool CAEStreamingChannel::Initialise() { return true; }
void CAEStreamingChannel::SetBassEQ(Int8, float) {}
void CAEStreamingChannel::Stop(bool) {}

CSprite2d::CSprite2d() {}
CSprite2d::~CSprite2d() {}
CMenuManager::CMenuManager() {}
CMenuManager::~CMenuManager() {}
CUserTracksStuff::CUserTracksStuff() {}
CUserTracksStuff::~CUserTracksStuff() {}
bool CUserTracksStuff::InitializeUtrax() { return true; }
bool CUserTracksStuff::startUtraxThread() { return true; }
void CAEAudioEnvironment::GetReverbEnvironmentAndDepth(Int8 *env, Int32 *depth)
{
    *env = 0;
    *depth = 0;
}

CAESmoothFadeThread::CAESmoothFadeThread() {}
CAESmoothFadeThread::~CAESmoothFadeThread() {}
bool CAESmoothFadeThread::Initialise() { return true; }
void CAESmoothFadeThread::WaitForExit() {}
void CAESmoothFadeThread::Stop() {}
void CAESmoothFadeThread::Start() {}

int main()
{
    // Initialise sets up m_pTrackLoader before DirectSoundCreate8 returns E_FAIL
    CHECK(!AEAudioHardware.Initialise());
    CHECK(trackLoaderInstances == 1);

    tBeatInfo info;
    memset(&info, 0, sizeof(info));

    // Repeated calls on the same active track read the header once
    mockActiveTrackId = 10;
    mockPlayTimeMs = 100;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 1 && lastReadTrackId == 10);
    CHECK(info.bBeatInfoPresent);
    CHECK(info.BeatWindow[BEAT_WINDOW_HALF].Type == 1);
    CHECK(info.BeatWindow[BEAT_WINDOW_HALF].Time == 410);

    for (int i = 0; i < 4; i++) {
        mockPlayTimeMs = 200 + i * 50;
        AEAudioHardware.GetBeatInfo(&info);
    }
    CHECK(readHeaderCalls == 1);
    CHECK(info.bBeatInfoPresent);
    CHECK(info.BeatWindow[BEAT_WINDOW_HALF].Type == 1);

    // Track switch invalidates cache and reads the new header once
    mockActiveTrackId = 20;
    mockPlayTimeMs = 100;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 2 && lastReadTrackId == 20);
    CHECK(info.bBeatInfoPresent);
    CHECK(info.BeatWindow[BEAT_WINDOW_HALF].Type == 2);

    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 2);

    // Stopping track (-1) clears the cache so resuming re-reads
    mockActiveTrackId = -1;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 2);

    mockActiveTrackId = 20;
    mockPlayTimeMs = 100;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 3 && lastReadTrackId == 20);
    CHECK(info.bBeatInfoPresent);

    // NULL header does not crash and marks beat info absent
    returnNullHeader = true;
    mockActiveTrackId = 30;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 4 && lastReadTrackId == 30);
    CHECK(!info.bBeatInfoPresent);
    returnNullHeader = false;

    // Populate cache then Terminate and re-Initialise: same track ID must re-read
    mockActiveTrackId = 10;
    mockPlayTimeMs = 100;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 5);
    CHECK(info.bBeatInfoPresent);

    AEAudioHardware.Terminate();
    CHECK(trackLoaderInstances == 0);

    CHECK(!AEAudioHardware.Initialise());
    CHECK(trackLoaderInstances == 1);
    mockActiveTrackId = 10;
    mockPlayTimeMs = 100;
    AEAudioHardware.GetBeatInfo(&info);
    CHECK(readHeaderCalls == 6 && lastReadTrackId == 10);
    CHECK(info.bBeatInfoPresent);

    AEAudioHardware.Terminate();
    CHECK(trackLoaderInstances == 0);

    // Post-Terminate calls from world teardown must return safely without crashing.
    CHECK(!AEAudioHardware.IsSoundBankLoaded(0, 0));
    CHECK(AEAudioHardware.GetSoundBankLoadingStatus(0, 0) == 0);
    CHECK(AEAudioHardware.GetSoundHeadroom(0, 0) == 0.0f);
    CHECK(!AEAudioHardware.IsSoundLoaded(0, 0, 0));
    CHECK(AEAudioHardware.GetSoundLoadingStatus(0, 0, 0) == 0);
    CHECK(!AEAudioHardware.IsStreamingFromDVD());
    CHECK(AEAudioHardware.GetDVDDriveLetter() == 0);
    CHECK(!AEAudioHardware.CheckDVD());
    AEAudioHardware.LoadSoundBank(0, 0);
    AEAudioHardware.LoadSound(0, 0, 0);
    AEAudioHardware.PlaySound(0, 0, 0, 0, 0, 0, 1.0f);
    AEAudioHardware.PlayTrack(0, -1, 0, 0, false, false);
    AEAudioHardware.StartTrackPlayback();
    AEAudioHardware.StopTrack();
    AEAudioHardware.SetBassSetting(0, 0.0f);
    AEAudioHardware.DisableBassEq();
    AEAudioHardware.EnableBassEq();
    AEAudioHardware.Service();
    AEAudioHardware.PauseAllSounds();

    if (failures)
        return 1;
    printf("beat cache ok\n");
    return 0;
}
