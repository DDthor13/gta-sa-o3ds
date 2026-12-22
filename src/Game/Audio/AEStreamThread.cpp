#include "AEStreamThread.h"
#include "AEAudioUtility.h"
#include "AEStreamingChannel.h"
#include "AETrackLoader.h"
#include "AEStreamingDecoder.h"
#include "AEVorbisDecoder.h"
#include <stdlib.h>
#include <string.h>
#ifdef PLATFORM_3DS
#include <3ds.h>
#include "../Core/Timer.h"
#include "audio_stats_3ds.h"
#include "memory_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"
#include "win32_threads_3ds.h"
#ifdef __3DS__

namespace {
class PortAudioStreamReadScope
{
    bool m_active;

public:
    PortAudioStreamReadScope() : m_active(true) { PortAudioStreamReadEnter(); }
    void Release()
    {
        if (m_active)
        {
            m_active = false;
            PortAudioStreamReadLeave();
        }
    }
    ~PortAudioStreamReadScope() { Release(); }
};
}
#endif
#else
#define PORT_AUDIO_WAIT_BEGIN(name)
#define PORT_AUDIO_WAIT_END(name, place)
#endif

#include "AEUserRadioTrackManager.h"

// IsForeground (Android's has IsForegroundApp in its place)
#include "../win/osw.h"

// The numbers left bare in this file (#4452): the thread's 5 ms service period and its 100 ms sleep a loop

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
// Reusable pre-decode staging buffer allocated once to avoid heap churn on track switches.
static char *s_streamStaging = NULL;
#endif
#ifdef PLATFORM_3DS
static LightEvent s_streamPausedEvent;
static LightEvent s_streamResumeEvent;
static bool s_streamEventsReady = false;
static volatile bool s_streamPauseRequested = false;
static volatile uint32_t s_streamPauseEpoch = 0;
static volatile uint32_t s_streamPausedEpoch = 0;
static volatile bool s_streamRunning = false;
static HANDLE s_streamWakeSemaphore = NULL;
static LightLock s_userTrackAccessLock;
static volatile int s_userTrackLockReady = 0;
static volatile int s_streamPhase2Active = 0;

static void EnsureUserTrackAccessLock()
{
    if (!__atomic_load_n(&s_userTrackLockReady, __ATOMIC_ACQUIRE))
    {
        if (__atomic_exchange_n(&s_userTrackLockReady, 1, __ATOMIC_ACQ_REL) == 0)
            LightLock_Init(&s_userTrackAccessLock);
    }
}

namespace {
class PortStreamPhase2Scope
{
    bool m_active;

public:
    PortStreamPhase2Scope() : m_active(true)
    {
        __atomic_add_fetch(&s_streamPhase2Active, 1, __ATOMIC_ACQ_REL);
    }
    void Release()
    {
        if (m_active)
        {
            m_active = false;
            __atomic_sub_fetch(&s_streamPhase2Active, 1, __ATOMIC_ACQ_REL);
        }
    }
    ~PortStreamPhase2Scope() { Release(); }
};
}
#endif

static bool LoadStreamActive(const bool *active)
{
#if defined(__GNUC__)
    return __atomic_load_n(active, __ATOMIC_ACQUIRE);
#else
    return *active;
#endif
}

static void StoreStreamActive(bool *active, bool value)
{
#if defined(__GNUC__)
    __atomic_store_n(active, value, __ATOMIC_RELEASE);
#else
    *active = value;
#endif
}

static int LoadStreamInt(const int *value)
{
#if defined(__GNUC__)
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
#else
    return *value;
#endif
}

static void StoreStreamInt(int *target, int value)
{
#if defined(__GNUC__)
    __atomic_store_n(target, value, __ATOMIC_RELEASE);
#else
    *target = value;
#endif
}

CAEStreamThread::CAEStreamThread()
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    : m_thread(NULL),
      m_pStreamingChannel(NULL),
      m_pTrackLoader(NULL),
      m_bInitialised(false),
      m_bActive(false),
      m_bNeedService(false),
      m_bInvalidTrack(false),
      m_bShouldStop(false),
      m_requestGen(0),
      m_wakeSemaphore(NULL)
#endif
{
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    memset(&m_mutex, 0, sizeof(m_mutex));
#endif
}

CAEStreamThread::~CAEStreamThread()
{
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_streamWakeSemaphore, (HANDLE)NULL, __ATOMIC_RELEASE);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    free(s_streamStaging);
    s_streamStaging = NULL;
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
    DeleteCriticalSection(&m_mutex);
}

// unlike Android's, it doesn't test for the streaming channel, and it starts the thread suspended
bool CAEStreamThread::Initialise(CAEStreamingChannel *pStreamingChannel)
{
    m_bInitialised = true;
    m_bActive = false;
    m_bNeedService = false;
    StoreStreamActive(&m_bInvalidTrack, false);
    m_bShouldStop = false;

    StoreStreamInt(&m_playingTrackID, pStreamingChannel->GetPlayingTrackID());
    m_playTime = pStreamingChannel->GetPlayTime();
    StoreStreamInt(&m_activeTrackID, pStreamingChannel->GetActiveTrackID());
    StoreStreamInt(&m_trackLengthMs, pStreamingChannel->GetLength());

    InitializeCriticalSection(&m_mutex);
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    m_requestGen = 0;
    m_wakeSemaphore = CreateSemaphoreA(NULL, 0, 1, NULL);
    if (!s_streamStaging)
        s_streamStaging = (char *)malloc(STREAM_SLOT_SIZE * STREAM_NUM_SLOTS);
#endif
#ifdef PLATFORM_3DS
    if (!s_streamEventsReady)
    {
        LightEvent_Init(&s_streamPausedEvent, RESET_ONESHOT);
        LightEvent_Init(&s_streamResumeEvent, RESET_ONESHOT);
        s_streamEventsReady = true;
    }
    __atomic_store_n(&s_streamPauseRequested, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_streamPauseEpoch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&s_streamPausedEpoch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&s_streamRunning, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_streamWakeSemaphore, m_wakeSemaphore, __ATOMIC_RELEASE);
    EnsureUserTrackAccessLock();
    __atomic_store_n(&s_streamPhase2Active, 0, __ATOMIC_RELEASE);
#endif

    m_pStreamingChannel = pStreamingChannel;

    m_pTrackLoader = new CAETrackLoader;
    m_pTrackLoader->Initialise();

#ifdef PLATFORM_3DS
    const SIZE_T stackSize = GTASA_3DS_DECODER_STACK_SIZE;
    // Run stream decoding on Core 1 above CD reads, falling back to Core 2.
    m_thread = PortCreateThreadCore2(stackSize, MainLoop, this, CREATE_SUSPENDED, &field_4, 0x2e, PORT_THREAD_STREAM);
#else
    const SIZE_T stackSize = 0;
    m_thread = CreateThread(NULL, stackSize, MainLoop, this, CREATE_SUSPENDED, &field_4);
    SetThreadPriority(m_thread, THREAD_PRIORITY_NORMAL);
#endif

    return m_bInitialised;
}

void CAEStreamThread::Start()
{
    StoreStreamActive(&m_bActive, true);
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_streamRunning, true, __ATOMIC_RELEASE);
#endif
    ResumeThread(m_thread);
}

// unlike Android's, it doesn't close the thread
void CAEStreamThread::Stop()
{
    StoreStreamActive(&m_bActive, false);
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_streamPauseRequested, false, __ATOMIC_RELEASE);
    if (s_streamEventsReady)
        LightEvent_Signal(&s_streamResumeEvent);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif

    // A fix of PC's own bug (#4427): PC deleted the track loader here, and CAEAudioHardware::Terminate waited for the
    // thread only after. A game quit while a track was loading (Service's GetDataStream, on this thread) read the
    // deleted loader and its freed tables. The thread ends at its loop's next turn, so it's waited for first
    WaitForExit();

    // delete tests the pointer itself: an explicit test, as Android has, saves edi after the branch
    if (m_bInitialised)
        delete m_pTrackLoader;
    m_pTrackLoader = NULL;
    m_pStreamingChannel = NULL;
    StoreStreamActive(&m_bInvalidTrack, true);
    StoreStreamInt(&m_activeTrackID, -1);
    StoreStreamInt(&m_playingTrackID, -1);
    m_bInitialised = false;
}

void CAEStreamThread::Pause()
{
    SuspendThread(m_thread);
}

void CAEStreamThread::Resume()
{
    ResumeThread(m_thread);
}

void CAEStreamThread::WaitForExit()
{
    if (m_thread && m_thread != INVALID_HANDLE_VALUE)
    {
        WaitForSingleObject(m_thread, INFINITE);
        CloseHandle(m_thread);
        m_thread = NULL;
    }
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_streamRunning, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_streamWakeSemaphore, (HANDLE)NULL, __ATOMIC_RELEASE);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    free(s_streamStaging);
    s_streamStaging = NULL;
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
}

// Android's Check is inlined here without its mutex, and the foreground flags it declares are used: the stream pauses
// while the game is in the background, and plays again when it comes back
DWORD WINAPI CAEStreamThread::MainLoop(void *pData)
{
    CAEStreamThread *_this = (CAEStreamThread *)pData;
    UInt32 lastTime, now;

    bool wasForeground = true, Foreground, wasPlaying = false;

    while (LoadStreamActive(&_this->m_bActive))
    {
#ifdef PLATFORM_3DS
        if (__atomic_load_n(&s_streamPauseRequested, __ATOMIC_ACQUIRE))
        {
            while (__atomic_load_n(&s_streamPauseRequested, __ATOMIC_ACQUIRE) &&
                   LoadStreamActive(&_this->m_bActive))
            {
                uint32_t epoch = __atomic_load_n(&s_streamPauseEpoch, __ATOMIC_ACQUIRE);
                if (__atomic_load_n(&s_streamPausedEpoch, __ATOMIC_RELAXED) != epoch)
                {
                    __atomic_store_n(&s_streamPausedEpoch, epoch, __ATOMIC_RELEASE);
                    LightEvent_Signal(&s_streamPausedEvent);
                }
                LightEvent_Wait(&s_streamResumeEvent);
            }
            if (!LoadStreamActive(&_this->m_bActive) || PortSuspendExiting())
                break;
            if (__atomic_load_n(&s_streamPauseRequested, __ATOMIC_ACQUIRE))
                continue;
        }
        if (PortSuspendExiting())
            break;
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
        if (_this->m_wakeSemaphore)
        {
            while (WaitForSingleObject(_this->m_wakeSemaphore, 0) == WAIT_OBJECT_0)
            {
            }
        }
        if (!LoadStreamActive(&_this->m_bActive))
            break;
#endif
        DWORD waitMs = 100;
        Foreground = IsForeground();

        if (Foreground)
        {
            if (!wasForeground && wasPlaying)
                _this->m_pStreamingChannel->Play(0, 0, 1.0f);

            lastTime = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
#ifdef PLATFORM_3DS
            unsigned long long busyStart = PortThreadsNow();
            // Refill the active audio slot before opening the next track to prevent stalls.
            _this->m_pStreamingChannel->Service();
            _this->Service();
            PortThreadsBusy(PORT_THREAD_STREAM, busyStart);
            now = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
            // Poll every 15 ms instead of 100 ms to cut slot detection latency.
            UInt32 elapsed = now - lastTime;
            waitMs = elapsed < 15 ? 15 - elapsed : 1;
#else
            _this->Service();
            _this->m_pStreamingChannel->Service();
            now = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();

            if (now - lastTime < 5)
                waitMs = 5 - (now - lastTime) + 100;
#endif
        }
        else if (wasForeground)
        {
            if (_this->m_pStreamingChannel->IsBufferPlaying())
            {
                _this->m_pStreamingChannel->Pause();
                wasPlaying = true;
            }
            else
                wasPlaying = false;
        }

        wasForeground = Foreground;
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
        if (_this->m_wakeSemaphore)
        {
#ifdef PLATFORM_3DS
            if (LoadStreamActive(&_this->m_bActive) && !__atomic_load_n(&s_streamPauseRequested, __ATOMIC_ACQUIRE))
                WaitForSingleObject(_this->m_wakeSemaphore, waitMs);
#else
            if (LoadStreamActive(&_this->m_bActive))
                WaitForSingleObject(_this->m_wakeSemaphore, waitMs);
#endif
        }
        else
            Sleep(waitMs);
#else
        Sleep(waitMs);
#endif
    }

#ifdef PLATFORM_3DS
    __atomic_store_n(&s_streamRunning, false, __ATOMIC_RELEASE);
    LightEvent_Signal(&s_streamPausedEvent);
#endif
    return 0;
}

// unlike Android's, it doesn't test IsRemovedTrack first
void CAEStreamThread::PlayTrack(unsigned int TrackID, int NextTrackID, unsigned int StartOffsetMs, char TrackFlags,
                                bool bUserTrack, bool bUserNextTrack)
{
    if (!m_bInitialised || !m_pStreamingChannel)
        return;

    PORT_AUDIO_WAIT_BEGIN(wait);
    EnterCriticalSection(&m_mutex);
    PORT_AUDIO_WAIT_END(wait, PORT_AUDIO_WAIT_REQUEST_LOCK);

    if (m_pStreamingChannel->GetPlayTime() == STREAM_STATUS_READY)
        m_pStreamingChannel->Stop();

    m_trackID = TrackID;
    m_nextTrackID = NextTrackID;
    m_startOffsetMs = StartOffsetMs;
    m_trackFlags = TrackFlags;
    m_bUserTrack = bUserTrack;
    m_bUserNextTrack = bUserNextTrack;

    m_bNeedService = true;
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    m_requestGen++;
#endif

    LeaveCriticalSection(&m_mutex);
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif
}

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
bool CAEStreamThread::IsRequestCancelled(unsigned int gen)
{
    EnterCriticalSection(&m_mutex);
    bool cancelled = (gen != m_requestGen) || m_bShouldStop || !LoadStreamActive(&m_bActive);
    LeaveCriticalSection(&m_mutex);
    return cancelled;
}
#endif

// unlike Android's, it decodes Ogg Vorbis or a user track, only holds the mutex while it services, and doesn't test
// IsSmallStream
void CAEStreamThread::Service()
{
    unsigned int TrackID, StartOffsetMs;
    int NextTrackID;
    char TrackFlags;
    bool bUserTrack, bUserNextTrack;
    CAEStreamingDecoder *nextTrack = NULL, *track = NULL;

    m_pStreamingChannel->UpdatePlayTime();

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    // Phase 1: snapshot pending request under m_mutex without holding it across I/O.
    EnterCriticalSection(&m_mutex);
    if (m_bShouldStop)
    {
        m_bShouldStop = false;
        m_pStreamingChannel->Stop();
    }

    if (!m_bNeedService)
    {
        if (!LoadStreamActive(&m_bInvalidTrack))
        {
            StoreStreamInt(&m_playingTrackID, m_pStreamingChannel->GetPlayingTrackID());
            m_playTime = m_pStreamingChannel->GetPlayTime();
            StoreStreamInt(&m_activeTrackID, m_pStreamingChannel->GetActiveTrackID());
            StoreStreamInt(&m_trackLengthMs, m_pStreamingChannel->GetLength());
        }
        LeaveCriticalSection(&m_mutex);
        return;
    }

    TrackID = m_trackID;
    NextTrackID = m_nextTrackID;
    bUserTrack = m_bUserTrack;
    bUserNextTrack = m_bUserNextTrack;
    TrackFlags = m_trackFlags;
    StartOffsetMs = m_startOffsetMs;
    unsigned int gen = m_requestGen;
    int playingID = m_pStreamingChannel->GetPlayingTrackID();
    bool concatenate = (NextTrackID != -1 && playingID >= 0 && (unsigned int)playingID == TrackID);

    m_bNeedService = false;
    LeaveCriticalSection(&m_mutex);

    // Phase 2: open decoders and pre-decode initial ring buffer off m_mutex.
#ifdef PLATFORM_3DS
    PortStreamPhase2Scope phase2Scope;
#endif
#if defined(PLATFORM_3DS) && defined(__3DS__)
    PortAudioStreamReadScope audioReadScope;
#endif
    if (NextTrackID != -1)
    {
        if (bUserNextTrack)
            nextTrack = userTracksStuff.CreateDecoder(NextTrackID);
        else
            nextTrack = new CAEVorbisDecoder(m_pTrackLoader->GetDataStream(NextTrackID), false);

        if (nextTrack && !nextTrack->Initialise())
        {
            delete nextTrack;
            nextTrack = NULL;
        }
    }

    CAEStreamingDecoder *activeTrack = NULL;
    CAEStreamingDecoder *queuedNext = NULL;
    char *staging = NULL;
    bool stagingOwned = false;
    unsigned long predecodedBytes = 0;
    long streamPlayTimeMs = 0;
    bool silenced = false;
    bool cancelled = IsRequestCancelled(gen);

    if (!cancelled && !concatenate)
    {
        if (bUserTrack)
            track = userTracksStuff.CreateDecoder(TrackID);
        else
            track = new CAEVorbisDecoder(m_pTrackLoader->GetDataStream(TrackID), false);

        if (track && track->Initialise())
        {
            long lengthMs = track->GetStreamLengthMs();
            track->SetCursor(lengthMs > 0 ? StartOffsetMs % (unsigned long)lengthMs : 0);
            activeTrack = track;
            queuedNext = nextTrack;
            track = NULL;
            nextTrack = NULL;
        }
        else
        {
            delete track;
            track = NULL;
            if (nextTrack)
            {
                activeTrack = nextTrack;
                queuedNext = NULL;
                nextTrack = NULL;
            }
        }

        if (activeTrack)
        {
            cancelled = IsRequestCancelled(gen);
            if (!cancelled)
            {
                const unsigned long stagingSize = STREAM_SLOT_SIZE * STREAM_NUM_SLOTS;
                if (s_streamStaging)
                    staging = s_streamStaging;
                else
                {
                    staging = (char *)malloc(stagingSize);
                    stagingOwned = staging != NULL;
                }
                if (staging)
                {
                    long got = activeTrack->FillBuffer(staging, stagingSize);
                    if (got > 0)
                        predecodedBytes = (unsigned long)got;
                    if (predecodedBytes < stagingSize)
                    {
                        if (TrackFlags & 0x1)
                        {
                            while (predecodedBytes < stagingSize)
                            {
                                activeTrack->SetCursor(1);
                                long more =
                                    activeTrack->FillBuffer(staging + predecodedBytes, stagingSize - predecodedBytes);
                                if (more <= 0)
                                    break;
                                predecodedBytes += (unsigned long)more;
                            }
                        }
                        else if (queuedNext)
                        {
                            if (activeTrack->GetSampleRate() == queuedNext->GetSampleRate())
                            {
                                delete activeTrack;
                                activeTrack = queuedNext;
                                queuedNext = NULL;
                                long more =
                                    activeTrack->FillBuffer(staging + predecodedBytes, stagingSize - predecodedBytes);
                                if (more > 0)
                                    predecodedBytes += (unsigned long)more;
                            }
                            else
                            {
                                memset(staging + predecodedBytes, 0, stagingSize - predecodedBytes);
                                predecodedBytes = stagingSize;
                                silenced = true;
                            }
                        }
                    }
                    streamPlayTimeMs = activeTrack->GetStreamPlayTimeMs();
                }
            }
        }
    }

#if defined(PLATFORM_3DS) && defined(__3DS__)
    audioReadScope.Release();
#endif
#ifdef PLATFORM_3DS
    phase2Scope.Release();
#endif

    // Phase 3: verify request generation and publish prepared stream under m_mutex.
    EnterCriticalSection(&m_mutex);
    if (cancelled || gen != m_requestGen || m_bShouldStop || !LoadStreamActive(&m_bActive))
    {
        if (m_bShouldStop)
        {
            m_bShouldStop = false;
            m_pStreamingChannel->Stop();
        }
        if (!LoadStreamActive(&m_bInvalidTrack))
        {
            StoreStreamInt(&m_playingTrackID, m_pStreamingChannel->GetPlayingTrackID());
            m_playTime = m_pStreamingChannel->GetPlayTime();
            StoreStreamInt(&m_activeTrackID, m_pStreamingChannel->GetActiveTrackID());
            StoreStreamInt(&m_trackLengthMs, m_pStreamingChannel->GetLength());
        }
        LeaveCriticalSection(&m_mutex);
        delete nextTrack;
        delete activeTrack;
        delete queuedNext;
        if (stagingOwned)
            free(staging);
        return;
    }

    if (concatenate)
    {
        if (nextTrack)
        {
            m_pStreamingChannel->SetNextStream(nextTrack);
            nextTrack = NULL;
        }
        m_pStreamingChannel->SetReady();
    }
    else if (activeTrack)
    {
        if (staging)
        {
            if (m_pStreamingChannel->PublishPreparedStream(activeTrack, queuedNext, staging, predecodedBytes,
                                                           streamPlayTimeMs, silenced, TrackFlags, true) < 0)
            {
                delete activeTrack;
                delete queuedNext;
                StoreStreamActive(&m_bInvalidTrack, true);
            }
            else
                StoreStreamActive(&m_bInvalidTrack, false);
        }
        else
        {
            m_pStreamingChannel->SetNextStream(queuedNext);
            m_pStreamingChannel->PrepareStream(activeTrack, TrackFlags, true);
            StoreStreamActive(&m_bInvalidTrack, false);
        }
        activeTrack = NULL;
        queuedNext = NULL;
    }
    else
    {
        m_pStreamingChannel->SetNextStream(NULL);
        StoreStreamActive(&m_bInvalidTrack, true);
    }

    if (!LoadStreamActive(&m_bInvalidTrack))
    {
        StoreStreamInt(&m_playingTrackID, m_pStreamingChannel->GetPlayingTrackID());
        m_playTime = m_pStreamingChannel->GetPlayTime();
        StoreStreamInt(&m_activeTrackID, m_pStreamingChannel->GetActiveTrackID());
        StoreStreamInt(&m_trackLengthMs, m_pStreamingChannel->GetLength());
    }
    else
    {
        if (NextTrackID == -1)
        {
            StoreStreamInt(&m_playingTrackID, TrackID);
            StoreStreamInt(&m_activeTrackID, TrackID);
        }
        else
        {
            StoreStreamInt(&m_playingTrackID, NextTrackID);
            StoreStreamInt(&m_activeTrackID, NextTrackID);
        }
    }

    LeaveCriticalSection(&m_mutex);
    if (stagingOwned)
        free(staging);
#else
    if (m_bShouldStop)
    {
        m_bShouldStop = false;
        m_pStreamingChannel->Stop();
    }

    if (!m_bNeedService)
    {
        if (!LoadStreamActive(&m_bInvalidTrack))
        {
            StoreStreamInt(&m_playingTrackID, m_pStreamingChannel->GetPlayingTrackID());
            m_playTime = m_pStreamingChannel->GetPlayTime();
            StoreStreamInt(&m_activeTrackID, m_pStreamingChannel->GetActiveTrackID());
            StoreStreamInt(&m_trackLengthMs, m_pStreamingChannel->GetLength());
        }
        return;
    }

    EnterCriticalSection(&m_mutex);

    TrackID = m_trackID;
    NextTrackID = m_nextTrackID;
    bUserTrack = m_bUserTrack;
    bUserNextTrack = m_bUserNextTrack;
    TrackFlags = m_trackFlags;
    StartOffsetMs = m_startOffsetMs;

    m_bNeedService = false;

    if (NextTrackID != -1)
    {
        if (bUserNextTrack)
            nextTrack = userTracksStuff.CreateDecoder(NextTrackID);
        else
            nextTrack = new CAEVorbisDecoder(m_pTrackLoader->GetDataStream(NextTrackID), false);

        if (nextTrack && !nextTrack->Initialise())
        {
            delete nextTrack;
            nextTrack = NULL;
        }
    }
    else
        m_pStreamingChannel->SetNextStream(NULL);

    if (NextTrackID != -1 && m_pStreamingChannel->GetPlayingTrackID() == TrackID)
    {
        if (nextTrack)
            m_pStreamingChannel->SetNextStream(nextTrack);

        m_pStreamingChannel->SetReady();
    }
    else
    {
        if (bUserTrack)
            track = userTracksStuff.CreateDecoder(TrackID);
        else
            track = new CAEVorbisDecoder(m_pTrackLoader->GetDataStream(TrackID), false);

        if (track && track->Initialise())
        {
            // A fix of PC's own bug (#5676). PC's seeks to StartOffsetMs % the track's length, and an integer division
            // by a length of 0 ms crashed the game on this thread. The Steam version's audio/streams keep each song it
            // removed (122 of them, 38 in Master Sounds 98.3's) as a 4429-byte Ogg Vorbis stream with its headers and
            // no audio, so ov_time_total is 0: on that data the game crashed when the radio started one of them. A
            // track with no length has nowhere to seek to, so it starts at its start, which is its end, and the channel
            // goes on to the track lined up after it (the radio's next one), as at any track's end
            long lengthMs = track->GetStreamLengthMs();
            track->SetCursor(lengthMs != 0 ? StartOffsetMs % lengthMs : 0);

            if (nextTrack)
                m_pStreamingChannel->SetNextStream(nextTrack);
            else
                m_pStreamingChannel->SetNextStream(NULL);

            m_pStreamingChannel->PrepareStream(track, TrackFlags, true);
            StoreStreamActive(&m_bInvalidTrack, false);
        }
        else
        {
            delete track;
            m_pStreamingChannel->SetNextStream(NULL);

            if (nextTrack)
            {
                m_pStreamingChannel->PrepareStream(nextTrack, TrackFlags, true);
                StoreStreamActive(&m_bInvalidTrack, false);
            }
            else
                StoreStreamActive(&m_bInvalidTrack, true);
        }
    }

    if (!LoadStreamActive(&m_bInvalidTrack))
    {
        StoreStreamInt(&m_playingTrackID, m_pStreamingChannel->GetPlayingTrackID());
        m_playTime = m_pStreamingChannel->GetPlayTime();
        StoreStreamInt(&m_activeTrackID, m_pStreamingChannel->GetActiveTrackID());
        StoreStreamInt(&m_trackLengthMs, m_pStreamingChannel->GetLength());
    }
    else
    {
        if (NextTrackID == -1)
        {
            StoreStreamInt(&m_playingTrackID, TrackID);
            StoreStreamInt(&m_activeTrackID, TrackID);
        }
        else
        {
            StoreStreamInt(&m_playingTrackID, NextTrackID);
            StoreStreamInt(&m_activeTrackID, NextTrackID);
        }
    }

    LeaveCriticalSection(&m_mutex);
#endif
}

// unlike Android's, it doesn't test for the streaming channel
long int CAEStreamThread::GetTrackPlayTime()
{
    if (!LoadStreamActive(&m_bInvalidTrack) && m_pStreamingChannel)
        return m_pStreamingChannel->GetPlayTime();
    return STREAM_STATUS_NO_TRACK;
}

int CAEStreamThread::GetTrackLengthMs()
{
    return LoadStreamInt(&m_trackLengthMs);
}

int CAEStreamThread::GetActiveTrackID()
{
    return LoadStreamInt(&m_activeTrackID);
}

int CAEStreamThread::GetPlayingTrackID()
{
    return LoadStreamInt(&m_playingTrackID);
}

void CAEStreamThread::StopTrack()
{
    if (!m_bInitialised)
        return;

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    PORT_AUDIO_WAIT_BEGIN(wait);
    EnterCriticalSection(&m_mutex);
    PORT_AUDIO_WAIT_END(wait, PORT_AUDIO_WAIT_REQUEST_LOCK);
    m_bShouldStop = true;
    m_bNeedService = false;
    m_requestGen++;
    LeaveCriticalSection(&m_mutex);
    if (m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#else
    m_bShouldStop = true;
#endif
}

#ifdef PLATFORM_3DS
void PortStreamThreadSuspend()
{
    if (!s_streamEventsReady || !__atomic_load_n(&s_streamRunning, __ATOMIC_ACQUIRE))
        return;
    uint32_t target = __atomic_add_fetch(&s_streamPauseEpoch, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&s_streamPauseRequested, true, __ATOMIC_SEQ_CST);
    const u64 startedMs = osGetTime();
    while (__atomic_load_n(&s_streamPausedEpoch, __ATOMIC_ACQUIRE) != target &&
           __atomic_load_n(&s_streamRunning, __ATOMIC_ACQUIRE))
    {
        if (osGetTime() - startedMs >= 500u)
            break;
        LightEvent_Signal(&s_streamResumeEvent);
        HANDLE wakeSem = __atomic_load_n(&s_streamWakeSemaphore, __ATOMIC_ACQUIRE);
        if (wakeSem)
            ReleaseSemaphore(wakeSem, 1, NULL);
        LightEvent_WaitTimeout(&s_streamPausedEvent, 50000000LL);
    }
}

void PortStreamThreadResume()
{
    if (!s_streamEventsReady)
        return;
    __atomic_store_n(&s_streamPauseRequested, false, __ATOMIC_RELEASE);
    LightEvent_Signal(&s_streamResumeEvent);
}

extern "C" void PortUserTrackStreamLock(void)
{
    EnsureUserTrackAccessLock();
    LightLock_Lock(&s_userTrackAccessLock);
}

extern "C" void PortUserTrackStreamUnlock(void)
{
    LightLock_Unlock(&s_userTrackAccessLock);
}

extern "C" void PortWaitStreamIdle(void)
{
    const u64 startedMs = osGetTime();
    // Drain any in-flight Phase 2 track open before mutating user-track metadata.
    while (__atomic_load_n(&s_streamPhase2Active, __ATOMIC_ACQUIRE) > 0)
    {
        if (osGetTime() - startedMs >= 5000u)
            break;
#ifdef __3DS__
        svcSleepThread(1000000LL);
#else
        Sleep(1);
#endif
    }
}
#endif
