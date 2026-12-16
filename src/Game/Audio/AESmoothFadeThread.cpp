#include "AESmoothFadeThread.h"
#include "AEAudioUtility.h"
#include "../Maths/Maths.h"
#include <dsound.h>

#include "AEAudioChannel.h"
#ifdef PLATFORM_3DS
#include <3ds.h>
#include "suspend_3ds.h"
extern "C" HANDLE PortCreateThreadCore2Fallback(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                                                DWORD flags, LPDWORD id, int core2Priority, int core0Priority);
static LightEvent s_fadePausedEvent;
static LightEvent s_fadeResumeEvent;
static bool s_fadeEventsReady = false;
static volatile bool s_fadePauseRequested = false;
static volatile uint32_t s_fadePauseEpoch = 0;
static volatile uint32_t s_fadePausedEpoch = 0;
static volatile bool s_fadeRunning = false;
static HANDLE s_fadeWakeSemaphore = NULL;

static inline void IncrementSoundChannelsUsed()
{
    __atomic_fetch_add(&g_numSoundChannelsUsed, 1, __ATOMIC_RELAXED);
}

static inline void DecrementSoundChannelsUsed()
{
    __atomic_fetch_sub(&g_numSoundChannelsUsed, 1, __ATOMIC_RELAXED);
}
#else
static inline void IncrementSoundChannelsUsed() { g_numSoundChannelsUsed++; }
static inline void DecrementSoundChannelsUsed() { g_numSoundChannelsUsed--; }
#endif

// The numbers left bare in this file (#4452), PC's own (Android's fades are OpenAL's): DirectSound's volumes in
// hundredths of a dB (* 0.01f, * 100.0f), the 0.01 dB that counts as there, and the decibel conversions (10 to the dB
// / 20, 20 log10)

#if defined(__GNUC__)
// the ports (#4427, armA): the game's thread (RequestFade) and the fade thread (SmoothFadeProc's Service) share
// m_fadeRequests with no lock. A request's fields are stored, then its state; the other thread tests the state, then
// reads the fields. x86 makes stores visible to another core in program order and doesn't reorder loads with loads,
// so PC's thread never sees a state before the fields it guards. arm64 (Apple Silicon: the macOS port, the aarch64
// Linux port) does both unless told not to, so a new ACTIVE could be read with the slot's last request's duration,
// time and finishing volume (and finish at once, stopping the new source if that one stopped its own), and the slot's
// NULL source, stored before its IDLE, could land after the next request's source (the slot then never ends, and its
// AddRef and channel count leak). These fences give the stores and loads PC's order. The game's other threads hand
// over under locks (the stream thread's critical section, the CD stream's mutex)
#define AE_FADE_RELEASE() __atomic_thread_fence(__ATOMIC_RELEASE)
#define AE_FADE_ACQUIRE() __atomic_thread_fence(__ATOMIC_ACQUIRE)
#endif

// A fix of PC's own race (#4427, tsanA). PC's fade thread ends and steps requests while the game's thread and the
// stream thread make, change and cancel them (RequestFade, SetBufferVolume, CancelFade), with no lock between any of
// the three:
// - a request moved on to a stop (RequestFade on a slot already fading that buffer) while the fade thread was ending it
//   lost the stop, as the thread had read the old shouldStop; if its ACTIVE landed after the thread's IDLE, the slot
//   stayed ACTIVE with a NULL source for good;
// - a cancel landing while the thread ended a stopping request let that Stop come after the caller's own Stop and Play
//   (CAEStreamingChannel::Play restarting a stopping stream), stopping the new track;
// - a step's SetVolume could land after SetBufferVolume's;
// - two threads' requests could take the same free slot, one overwriting the other (its AddRef leaked).
// The fade thread's pass and every look at the requests now hold this lock, taken for microseconds. It's set up with
// the object, as SetBufferVolume is called before Initialise
static CRITICAL_SECTION FadeRequestsLock;
static int sActiveFadeCount;
static int sNonIdleFadeCount;
static uint64_t sActiveFadeMask;
static uint64_t sNonIdleFadeMask;

static bool LoadFadeActive(const bool *active)
{
#if defined(__GNUC__)
    return __atomic_load_n(active, __ATOMIC_ACQUIRE);
#else
    return *active;
#endif
}

static void StoreFadeActive(bool *active, bool value)
{
#if defined(__GNUC__)
    __atomic_store_n(active, value, __ATOMIC_RELEASE);
#else
    *active = value;
#endif
}

static int LoadFadeCount(const int *count)
{
#if defined(__GNUC__)
    return __atomic_load_n(count, __ATOMIC_ACQUIRE);
#else
    return *count;
#endif
}

static void StoreFadeCount(int *count, int value)
{
#if defined(__GNUC__)
    __atomic_store_n(count, value, __ATOMIC_RELEASE);
#else
    *count = value;
#endif
}

static inline int FirstSetFadeBit(uint64_t mask)
{
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll((unsigned long long)mask);
#else
    int bit = 0;
    while (!(mask & 1ULL))
    {
        mask >>= 1;
        bit++;
    }
    return bit;
#endif
}

CAESmoothFadeThread::CAESmoothFadeThread()
    : m_Thread(INVALID_HANDLE_VALUE),
      unk_4(0),
      m_bInitialised(false),
      m_bActive(false),
      m_numRequests(0),
      m_lastRequest(0)
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
      , m_wakeSemaphore(NULL)
#endif
{
    m_currentTime = 0;
    m_nSmoothFades = 0;
    InitializeCriticalSection(&FadeRequestsLock);
    sActiveFadeMask = 0;
    sNonIdleFadeMask = 0;
    StoreFadeCount(&sActiveFadeCount, 0);
    StoreFadeCount(&sNonIdleFadeCount, 0);
}

CAESmoothFadeThread::~CAESmoothFadeThread()
{
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadeWakeSemaphore, (HANDLE)NULL, __ATOMIC_RELEASE);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
}

void CAESmoothFadeThread::InitialiseRequestSlots()
{
    EnterCriticalSection(&FadeRequestsLock);
    for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
    {
        m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
        m_fadeRequests[i].oalSource = NULL;
    }
    sActiveFadeMask = 0;
    sNonIdleFadeMask = 0;
    StoreFadeCount(&sActiveFadeCount, 0);
    StoreFadeCount(&sNonIdleFadeCount, 0);
    LeaveCriticalSection(&FadeRequestsLock);
}

void CAESmoothFadeThread::Start()
{
    StoreFadeActive(&m_bActive, true);
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadeRunning, true, __ATOMIC_RELEASE);
#endif
    ResumeThread(m_Thread);
}

void CAESmoothFadeThread::Stop()
{
    StoreFadeActive(&m_bActive, false);
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadePauseRequested, false, __ATOMIC_RELEASE);
    if (s_fadeEventsReady)
        LightEvent_Signal(&s_fadeResumeEvent);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif
}

void CAESmoothFadeThread::WaitForExit()
{
    if (m_Thread && m_Thread != INVALID_HANDLE_VALUE)
    {
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = INVALID_HANDLE_VALUE;
    }
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadeRunning, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_fadeWakeSemaphore, (HANDLE)NULL, __ATOMIC_RELEASE);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
    m_bInitialised = false;
}

void CAESmoothFadeThread::CancelFade(IDirectSoundBuffer *oalSource)
{
    if (m_bSmoothFadesDisabled)
        return;

    EnterCriticalSection(&FadeRequestsLock);
    uint64_t active = sActiveFadeMask;
    while (active)
    {
        int i = FirstSetFadeBit(active);
        active &= active - 1;
        if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE && m_fadeRequests[i].oalSource == oalSource)
        {
            m_fadeRequests[i].state = AE_FADE_STATE_CANCELLED;
            sActiveFadeMask &= ~(1ULL << i);
            StoreFadeCount(&sActiveFadeCount, sActiveFadeCount - 1);
        }
    }
    LeaveCriticalSection(&FadeRequestsLock);
}

// volDiff's difference is bracketed: without the brackets cl stores it right after the switch's first compare, where
// the original keeps it until currentVol and startVol are stored
bool CAESmoothFadeThread::RequestFade(IDirectSoundBuffer *oalSource, float finishVolume, Int16 duration, bool shouldStop)
{
    bool foundSlot;
    float currentVol;
    int slot;
    DWORD status;
    LONG volume;

    foundSlot = false;

    if (!m_bInitialised || m_bSmoothFadesDisabled)
        return false;

    oalSource->GetStatus(&status);
    if (!(status & DSBSTATUS_PLAYING))
        return false;

    oalSource->GetVolume(&volume);
    currentVol = volume * 0.01f;

    if (currentVol == finishVolume || CMaths::Eq(currentVol, finishVolume, 0.01f))
    {
        if (shouldStop)
            oalSource->Stop();

        return true;
    }

    EnterCriticalSection(&FadeRequestsLock);
    // Refresh timestamp when waking from idle so new fades keep full duration.
    if (!sActiveFadeMask)
        m_currentTime = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();

    int limit = m_nSmoothFades;
    if (limit > MAX_SMOOTH_FADE_REQUESTS)
        limit = MAX_SMOOTH_FADE_REQUESTS;

    uint64_t active = sActiveFadeMask;
    while (active)
    {
        int i = FirstSetFadeBit(active);
        active &= active - 1;
        if (i >= limit)
            break;
        if (m_fadeRequests[i].oalSource == oalSource &&
            duration - (m_currentTime - m_fadeRequests[i].timeRequested) > 1)
        {
            slot = i;
            foundSlot = true;
            break;
        }
    }

    if (!foundSlot && limit > 0)
    {
        uint64_t idle = ~sNonIdleFadeMask;
        if (idle)
        {
            int i = FirstSetFadeBit(idle);
            if (i < limit)
            {
                slot = i;
                foundSlot = true;
            }
        }
    }

    if (foundSlot)
    {
#if defined(__GNUC__)
        AE_FADE_ACQUIRE();  // the slot's IDLE read above, before its source is stored
#endif
        bool wasIdle = (m_fadeRequests[slot].state != AE_FADE_STATE_ACTIVE);
        if (!wasIdle)
        {
            if (m_fadeRequests[slot].shouldStop)
            {
                LeaveCriticalSection(&FadeRequestsLock);
                return true;
            }
        }
        else
        {
            IncrementSoundChannelsUsed();
            oalSource->AddRef();
            m_fadeRequests[slot].oalSource = oalSource;
        }

        m_fadeRequests[slot].currentVol = currentVol;
        m_fadeRequests[slot].startVol = currentVol;
        m_fadeRequests[slot].finishVol = finishVolume;
        m_fadeRequests[slot].volDiff = (finishVolume - currentVol);
        m_fadeRequests[slot].shouldStop = shouldStop;

        switch (duration)
        {
        case -1:
            if ((status & DSBSTATUS_LOCHARDWARE) == DSBSTATUS_LOCHARDWARE)
                duration = SMOOTH_FADE_HARDWARE_TIME;
            else
                duration = SMOOTH_FADE_DOWN_TIME;
            break;
        case -2:
            if ((status & DSBSTATUS_LOCHARDWARE) == DSBSTATUS_LOCHARDWARE)
                duration = SMOOTH_FADE_HARDWARE_TIME;
            else
                duration = SMOOTH_FADE_UP_TIME;
            break;
        }

        m_fadeRequests[slot].duration = duration;
        m_fadeRequests[slot].timeRequested = m_currentTime;
#if defined(__GNUC__)
        AE_FADE_RELEASE();  // the request's fields before its ACTIVE
#endif
        m_fadeRequests[slot].state = AE_FADE_STATE_ACTIVE;
        if (wasIdle)
        {
            uint64_t bit = 1ULL << slot;
            sActiveFadeMask |= bit;
            sNonIdleFadeMask |= bit;
            StoreFadeCount(&sActiveFadeCount, sActiveFadeCount + 1);
            StoreFadeCount(&sNonIdleFadeCount, sNonIdleFadeCount + 1);
        }
    }

    LeaveCriticalSection(&FadeRequestsLock);
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (foundSlot && m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif
    return foundSlot;
}

void CAESmoothFadeThread::SetBufferVolume(IDirectSoundBuffer *oalSource, float volume)
{
    EnterCriticalSection(&FadeRequestsLock);
    if (!m_bSmoothFadesDisabled && sActiveFadeMask)
    {
        uint64_t active = sActiveFadeMask;
        while (active)
        {
            int i = FirstSetFadeBit(active);
            active &= active - 1;
            if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE && m_fadeRequests[i].oalSource == oalSource)
            {
                if (m_fadeRequests[i].shouldStop || volume == m_fadeRequests[i].finishVol ||
                    CMaths::Eq(m_fadeRequests[i].finishVol, volume, 0.01f))
                {
                    LeaveCriticalSection(&FadeRequestsLock);
                    return;
                }

                m_fadeRequests[i].state = AE_FADE_STATE_CANCELLED;
                sActiveFadeMask &= ~(1ULL << i);
                StoreFadeCount(&sActiveFadeCount, sActiveFadeCount - 1);
                break;
            }
        }
    }

    oalSource->SetVolume((LONG)(volume * 100.0f));
    LeaveCriticalSection(&FadeRequestsLock);
}

bool CAESmoothFadeThread::Service()
{
    float currentVol;
    LONG volume = 0;

    if (LoadFadeCount(&sNonIdleFadeCount) == 0)
        return false;

    EnterCriticalSection(&FadeRequestsLock);
    if (!sNonIdleFadeMask)
    {
        LeaveCriticalSection(&FadeRequestsLock);
        return false;
    }

    m_currentTime = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();

    uint64_t pending = sNonIdleFadeMask;
    while (pending)
    {
        int i = FirstSetFadeBit(pending);
        pending &= pending - 1;

        if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE && m_fadeRequests[i].oalSource)
        {
#if defined(__GNUC__)
            AE_FADE_ACQUIRE();  // the ACTIVE read, before the request's fields
#endif
            if (m_currentTime >= m_fadeRequests[i].timeRequested)
            {
                if (m_currentTime - m_fadeRequests[i].timeRequested >= m_fadeRequests[i].duration)
                {
                    m_fadeRequests[i].oalSource->GetVolume(&volume);
                    currentVol = volume * 0.01f;

                    if (m_fadeRequests[i].shouldStop || currentVol == m_fadeRequests[i].currentVol ||
                        CMaths::Eq(currentVol, m_fadeRequests[i].currentVol, 0.01f))
                    {
                        m_fadeRequests[i].oalSource->SetVolume((LONG)(m_fadeRequests[i].finishVol * 100.0f));

                        if (m_fadeRequests[i].shouldStop)
                            m_fadeRequests[i].oalSource->Stop();
                    }

                    DecrementSoundChannelsUsed();

                    if (m_fadeRequests[i].oalSource)
                        m_fadeRequests[i].oalSource->Release();

                    m_fadeRequests[i].oalSource = NULL;
#if defined(__GNUC__)
                    AE_FADE_RELEASE();  // the NULL source before the IDLE
#endif
                    m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
                    uint64_t bit = 1ULL << i;
                    sActiveFadeMask &= ~bit;
                    sNonIdleFadeMask &= ~bit;
                    StoreFadeCount(&sActiveFadeCount, sActiveFadeCount - 1);
                    StoreFadeCount(&sNonIdleFadeCount, sNonIdleFadeCount - 1);
                }
                else
                {
                    float LinearVolDiff = CMaths::Pow(10.0f, m_fadeRequests[i].volDiff / 20.0f) - 1.0f;

                    currentVol =
                        (float)(m_currentTime - m_fadeRequests[i].timeRequested) / m_fadeRequests[i].duration;
                    m_fadeRequests[i].currentVol =
                        m_fadeRequests[i].startVol + CMaths::Log10(currentVol * LinearVolDiff + 1.0f) * 20.0f;
                    m_fadeRequests[i].oalSource->SetVolume((LONG)(m_fadeRequests[i].currentVol * 100.0f));
                }
            }
        }
        else if (m_fadeRequests[i].state == AE_FADE_STATE_CANCELLED)
        {
#if defined(__GNUC__)
            AE_FADE_ACQUIRE();  // the CANCELLED read (stored after the request's ACTIVE), before its source
#endif
            DecrementSoundChannelsUsed();

            if (m_fadeRequests[i].oalSource)
                m_fadeRequests[i].oalSource->Release();

            m_fadeRequests[i].oalSource = NULL;
#if defined(__GNUC__)
            AE_FADE_RELEASE();  // the NULL source before the IDLE
#endif
            m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
            sNonIdleFadeMask &= ~(1ULL << i);
            StoreFadeCount(&sNonIdleFadeCount, sNonIdleFadeCount - 1);
        }
    }
    bool hasActive = (sActiveFadeMask != 0);
    LeaveCriticalSection(&FadeRequestsLock);
    return hasActive;
}

DWORD CAESmoothFadeThread::SmoothFadeProc(LPVOID param)
{
    // the thread's parameter is the object (the DWARF's name for it)
    CAESmoothFadeThread *_this = (CAESmoothFadeThread *)param;

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    while (LoadFadeActive(&_this->m_bActive))
    {
#ifdef PLATFORM_3DS
        if (__atomic_load_n(&s_fadePauseRequested, __ATOMIC_ACQUIRE))
        {
            UInt32 pausedAt = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
            while (__atomic_load_n(&s_fadePauseRequested, __ATOMIC_ACQUIRE) &&
                   LoadFadeActive(&_this->m_bActive))
            {
                uint32_t epoch = __atomic_load_n(&s_fadePauseEpoch, __ATOMIC_ACQUIRE);
                if (__atomic_load_n(&s_fadePausedEpoch, __ATOMIC_RELAXED) != epoch)
                {
                    __atomic_store_n(&s_fadePausedEpoch, epoch, __ATOMIC_RELEASE);
                    LightEvent_Signal(&s_fadePausedEvent);
                }
                LightEvent_Wait(&s_fadeResumeEvent);
            }
            if (!LoadFadeActive(&_this->m_bActive))
                break;
            if (PortSuspendExiting())
                continue;
            if (__atomic_load_n(&s_fadePauseRequested, __ATOMIC_ACQUIRE))
                continue;
            // Shift active fade start times forward so HOME pauses do not snap fades.
            UInt32 resumedAt = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
            UInt32 pauseDelta = resumedAt - pausedAt;
            if (pauseDelta > 0 && LoadFadeCount(&sActiveFadeCount) > 0)
            {
                EnterCriticalSection(&FadeRequestsLock);
                uint64_t active = sActiveFadeMask;
                while (active)
                {
                    int i = FirstSetFadeBit(active);
                    active &= active - 1;
                    if (_this->m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE)
                        _this->m_fadeRequests[i].timeRequested += pauseDelta;
                }
                _this->m_currentTime = resumedAt;
                LeaveCriticalSection(&FadeRequestsLock);
            }
        }
#endif
        if (_this->m_wakeSemaphore)
        {
            while (WaitForSingleObject(_this->m_wakeSemaphore, 0) == WAIT_OBJECT_0)
            {
            }
        }
        if (!LoadFadeActive(&_this->m_bActive))
            break;
#ifdef PLATFORM_3DS
        if (__atomic_load_n(&s_fadePauseRequested, __ATOMIC_ACQUIRE))
            continue;
#endif
        bool hasActive = _this->Service();
        if (hasActive || !_this->m_wakeSemaphore)
            Sleep(8);
#ifdef PLATFORM_3DS
        else if (LoadFadeActive(&_this->m_bActive) && !__atomic_load_n(&s_fadePauseRequested, __ATOMIC_ACQUIRE))
            WaitForSingleObject(_this->m_wakeSemaphore, INFINITE);
#else
        else if (LoadFadeActive(&_this->m_bActive))
            WaitForSingleObject(_this->m_wakeSemaphore, INFINITE);
#endif
    }
#else
    while (LoadFadeActive(&_this->m_bActive))
    {
        _this->Service();
        Sleep(1);
    }
#endif

#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadeRunning, false, __ATOMIC_RELEASE);
    if (s_fadeEventsReady)
        LightEvent_Signal(&s_fadePausedEvent);
#endif
    return 0;
}

bool CAESmoothFadeThread::Initialise()
{
    InitialiseRequestSlots();

#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
    if (!m_wakeSemaphore)
    {
        m_wakeSemaphore = CreateSemaphoreA(NULL, 0, 1, NULL);
        if (!m_wakeSemaphore)
        {
            m_bInitialised = false;
            return false;
        }
    }
#endif

#ifdef PLATFORM_3DS
    if (!s_fadeEventsReady)
    {
        LightEvent_Init(&s_fadePausedEvent, RESET_ONESHOT);
        LightEvent_Init(&s_fadeResumeEvent, RESET_ONESHOT);
        s_fadeEventsReady = true;
    }
    __atomic_store_n(&s_fadePauseRequested, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_fadePauseEpoch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&s_fadePausedEpoch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&s_fadeRunning, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_fadeWakeSemaphore, m_wakeSemaphore, __ATOMIC_RELEASE);
    // Run fades on Core 2 below skinning, with Core 0 fallback below main.
    m_Thread = PortCreateThreadCore2Fallback(16 * 1024, (LPTHREAD_START_ROUTINE)SmoothFadeProc, this, CREATE_SUSPENDED,
                                             &unk_4, 0x31, 0x31);
#else
    m_Thread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)SmoothFadeProc, this, CREATE_SUSPENDED, &unk_4);
#endif
    if (!m_Thread || m_Thread == INVALID_HANDLE_VALUE)
    {
        m_Thread = INVALID_HANDLE_VALUE;
#ifdef PLATFORM_3DS
        __atomic_store_n(&s_fadeWakeSemaphore, (HANDLE)NULL, __ATOMIC_RELEASE);
#endif
#if defined(PLATFORM_3DS) || defined(PLATFORM_LINUX)
        if (m_wakeSemaphore)
        {
            CloseHandle(m_wakeSemaphore);
            m_wakeSemaphore = NULL;
        }
#endif
        m_bInitialised = false;
        return false;
    }

#ifndef PLATFORM_3DS
    SetThreadPriority(m_Thread, THREAD_PRIORITY_NORMAL);
#endif
    m_bSmoothFadesDisabled = false;
    m_bInitialised = true;
    return true;
}

#ifdef PLATFORM_3DS
void PortSmoothFadeSuspend()
{
    if (!s_fadeEventsReady || !__atomic_load_n(&s_fadeRunning, __ATOMIC_ACQUIRE))
        return;
    uint32_t target = __atomic_add_fetch(&s_fadePauseEpoch, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&s_fadePauseRequested, true, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&s_fadePausedEpoch, __ATOMIC_ACQUIRE) != target &&
           __atomic_load_n(&s_fadeRunning, __ATOMIC_ACQUIRE))
    {
        LightEvent_Signal(&s_fadeResumeEvent);
        HANDLE wakeSem = __atomic_load_n(&s_fadeWakeSemaphore, __ATOMIC_ACQUIRE);
        if (wakeSem)
            ReleaseSemaphore(wakeSem, 1, NULL);
        LightEvent_WaitTimeout(&s_fadePausedEvent, 100000000LL);
    }
}

void PortSmoothFadeResume()
{
    if (!s_fadeEventsReady)
        return;
    __atomic_store_n(&s_fadePauseRequested, false, __ATOMIC_RELEASE);
    LightEvent_Signal(&s_fadeResumeEvent);
}
#endif
