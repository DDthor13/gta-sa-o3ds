#include "AESmoothFadeThread.h"
#include "AEAudioUtility.h"
#include "../Maths/Maths.h"
#include <dsound.h>

#include "AEAudioChannel.h"
#ifdef PLATFORM_3DS
#include <3ds.h>
#include "suspend_3ds.h"
#include "threads_3ds.h"

static LightLock s_fadeRequestsLock;
static volatile bool s_fadePaused = false;
static UInt32 s_fadePausedAt = 0;
static bool s_fadeHasServiced = false;
static UInt32 s_fadeLastServiceMs = 0;
static CAESmoothFadeThread *s_fadeInstance = NULL;
static const UInt32 FADE_TICK_INTERVAL_MS = 10;

static inline void InitFadeRequestsLock()
{
    LightLock_Init(&s_fadeRequestsLock);
}

static inline void LockFadeRequests()
{
    LightLock_Lock(&s_fadeRequestsLock);
}

static inline bool TryLockFadeRequests()
{
#ifdef __3DS__
    return LightLock_TryLock(&s_fadeRequestsLock) == 0;
#else
    LightLock_Lock(&s_fadeRequestsLock);
    return true;
#endif
}

static inline void UnlockFadeRequests()
{
    LightLock_Unlock(&s_fadeRequestsLock);
}

static void SmoothFadeMixerTick(void *context)
{
    if (context)
        static_cast<CAESmoothFadeThread *>(context)->PortTickFromMixer();
}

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
#ifndef PLATFORM_3DS
static CRITICAL_SECTION FadeRequestsLock;

static inline void InitFadeRequestsLock()
{
    InitializeCriticalSection(&FadeRequestsLock);
}

static inline void LockFadeRequests()
{
    EnterCriticalSection(&FadeRequestsLock);
}

static inline void UnlockFadeRequests()
{
    LeaveCriticalSection(&FadeRequestsLock);
}
#endif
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
#if defined(PLATFORM_LINUX) && !defined(PLATFORM_3DS)
      , m_wakeSemaphore(NULL)
#endif
{
    m_currentTime = 0;
    m_nSmoothFades = 0;
    InitFadeRequestsLock();
    sActiveFadeMask = 0;
    sNonIdleFadeMask = 0;
    StoreFadeCount(&sActiveFadeCount, 0);
    StoreFadeCount(&sNonIdleFadeCount, 0);
}

CAESmoothFadeThread::~CAESmoothFadeThread()
{
#ifdef PLATFORM_3DS
    if (s_fadeInstance == this)
    {
        PortAudioSetMixerTickCallback(NULL, NULL);
        s_fadeInstance = NULL;
    }
#elif defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
}

void CAESmoothFadeThread::InitialiseRequestSlots()
{
    LockFadeRequests();
    for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
    {
        m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
        m_fadeRequests[i].oalSource = NULL;
    }
    sActiveFadeMask = 0;
    sNonIdleFadeMask = 0;
    StoreFadeCount(&sActiveFadeCount, 0);
    StoreFadeCount(&sNonIdleFadeCount, 0);
    UnlockFadeRequests();
}

void CAESmoothFadeThread::Start()
{
    StoreFadeActive(&m_bActive, true);
#ifdef PLATFORM_3DS
    s_fadeInstance = this;
    s_fadeHasServiced = false;
    PortAudioSetMixerTickCallback(SmoothFadeMixerTick, this);
#else
    ResumeThread(m_Thread);
#endif
}

void CAESmoothFadeThread::Stop()
{
    StoreFadeActive(&m_bActive, false);
#ifdef PLATFORM_3DS
    __atomic_store_n(&s_fadePaused, false, __ATOMIC_RELEASE);
    PortAudioSetMixerTickCallback(NULL, NULL);
#elif defined(PLATFORM_LINUX)
    if (m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif
}

void CAESmoothFadeThread::WaitForExit()
{
#ifdef PLATFORM_3DS
    StoreFadeActive(&m_bActive, false);
    PortAudioSetMixerTickCallback(NULL, NULL);
    s_fadeInstance = NULL;
#else
    if (m_Thread && m_Thread != INVALID_HANDLE_VALUE)
    {
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = INVALID_HANDLE_VALUE;
    }
#ifdef PLATFORM_LINUX
    if (m_wakeSemaphore)
    {
        CloseHandle(m_wakeSemaphore);
        m_wakeSemaphore = NULL;
    }
#endif
#endif
    m_bInitialised = false;
}

void CAESmoothFadeThread::CancelFade(IDirectSoundBuffer *oalSource)
{
    if (m_bSmoothFadesDisabled)
        return;

    LockFadeRequests();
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
    UnlockFadeRequests();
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

    LockFadeRequests();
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
                UnlockFadeRequests();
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

    UnlockFadeRequests();
#if defined(PLATFORM_LINUX) && !defined(PLATFORM_3DS)
    if (foundSlot && m_wakeSemaphore)
        ReleaseSemaphore(m_wakeSemaphore, 1, NULL);
#endif
    return foundSlot;
}

void CAESmoothFadeThread::SetBufferVolume(IDirectSoundBuffer *oalSource, float volume)
{
    LockFadeRequests();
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
                    UnlockFadeRequests();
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
    UnlockFadeRequests();
}

bool CAESmoothFadeThread::ServiceLocked()
{
    float currentVol;
    LONG volume = 0;

    if (!sNonIdleFadeMask)
        return false;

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
    return (sActiveFadeMask != 0);
}

bool CAESmoothFadeThread::Service()
{
    if (LoadFadeCount(&sNonIdleFadeCount) == 0)
        return false;

    LockFadeRequests();
    bool hasActive = ServiceLocked();
    UnlockFadeRequests();
    return hasActive;
}

#ifdef PLATFORM_3DS
void CAESmoothFadeThread::PortTickFromMixer()
{
    if (!LoadFadeActive(&m_bActive) || __atomic_load_n(&s_fadePaused, __ATOMIC_ACQUIRE) || PortSuspendExiting())
        return;
    if (LoadFadeCount(&sNonIdleFadeCount) == 0)
    {
        s_fadeHasServiced = false;
        return;
    }
    UInt32 now = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
    if (s_fadeHasServiced && (UInt32)(now - s_fadeLastServiceMs) < FADE_TICK_INTERVAL_MS)
        return;
    // Skip this wake instead of stalling the high-priority audio mixer on contention.
    if (!TryLockFadeRequests())
        return;
    if (!LoadFadeActive(&m_bActive) || __atomic_load_n(&s_fadePaused, __ATOMIC_ACQUIRE) || PortSuspendExiting())
    {
        UnlockFadeRequests();
        return;
    }
    bool hasActive = ServiceLocked();
    UInt32 servicedAt = m_currentTime;
    UnlockFadeRequests();
    if (hasActive)
    {
        s_fadeLastServiceMs = servicedAt;
        s_fadeHasServiced = true;
    }
    else
    {
        s_fadeHasServiced = false;
    }
}

void CAESmoothFadeThread::PortShiftActiveFadeTimes(UInt32 pauseDelta, UInt32 resumedAt)
{
    uint64_t active = sActiveFadeMask;
    while (active)
    {
        int i = FirstSetFadeBit(active);
        active &= active - 1;
        if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE)
            m_fadeRequests[i].timeRequested += pauseDelta;
    }
    m_currentTime = resumedAt;
}
#else
DWORD CAESmoothFadeThread::SmoothFadeProc(LPVOID param)
{
    // the thread's parameter is the object (the DWARF's name for it)
    CAESmoothFadeThread *_this = (CAESmoothFadeThread *)param;

#ifdef PLATFORM_LINUX
    while (LoadFadeActive(&_this->m_bActive))
    {
        if (_this->m_wakeSemaphore)
        {
            while (WaitForSingleObject(_this->m_wakeSemaphore, 0) == WAIT_OBJECT_0)
            {
            }
        }
        if (!LoadFadeActive(&_this->m_bActive))
            break;
        bool hasActive = _this->Service();
        if (hasActive || !_this->m_wakeSemaphore)
            Sleep(8);
        else if (LoadFadeActive(&_this->m_bActive))
            WaitForSingleObject(_this->m_wakeSemaphore, INFINITE);
    }
#else
    while (LoadFadeActive(&_this->m_bActive))
    {
        _this->Service();
        Sleep(1);
    }
#endif

    return 0;
}
#endif

bool CAESmoothFadeThread::Initialise()
{
    InitialiseRequestSlots();

#ifdef PLATFORM_3DS
    m_Thread = INVALID_HANDLE_VALUE;
    s_fadeInstance = this;
    __atomic_store_n(&s_fadePaused, false, __ATOMIC_RELEASE);
    s_fadePausedAt = 0;
    s_fadeHasServiced = false;
    s_fadeLastServiceMs = 0;
    m_bSmoothFadesDisabled = false;
    m_bInitialised = true;
    return true;
#else
#ifdef PLATFORM_LINUX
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

    m_Thread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)SmoothFadeProc, this, CREATE_SUSPENDED, &unk_4);
    if (!m_Thread || m_Thread == INVALID_HANDLE_VALUE)
    {
        m_Thread = INVALID_HANDLE_VALUE;
#ifdef PLATFORM_LINUX
        if (m_wakeSemaphore)
        {
            CloseHandle(m_wakeSemaphore);
            m_wakeSemaphore = NULL;
        }
#endif
        m_bInitialised = false;
        return false;
    }

    SetThreadPriority(m_Thread, THREAD_PRIORITY_NORMAL);
    m_bSmoothFadesDisabled = false;
    m_bInitialised = true;
    return true;
#endif
}

#ifdef PLATFORM_3DS
void PortSmoothFadeSuspend()
{
    if (__atomic_load_n(&s_fadePaused, __ATOMIC_ACQUIRE))
        return;
    __atomic_store_n(&s_fadePaused, true, __ATOMIC_SEQ_CST);
    // Wait for any active mixer fade step to leave the lock before suspend continues.
    LockFadeRequests();
    s_fadePausedAt = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
    UnlockFadeRequests();
}

void PortSmoothFadeResume()
{
    LockFadeRequests();
    if (!__atomic_load_n(&s_fadePaused, __ATOMIC_RELAXED))
    {
        UnlockFadeRequests();
        return;
    }
    if (!PortSuspendExiting() && s_fadeInstance && sActiveFadeMask)
    {
        // Shift active fade start times forward so HOME pauses do not snap fades.
        UInt32 resumedAt = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();
        UInt32 pauseDelta = resumedAt - s_fadePausedAt;
        if (pauseDelta > 0)
            s_fadeInstance->PortShiftActiveFadeTimes(pauseDelta, resumedAt);
    }
    __atomic_store_n(&s_fadePaused, false, __ATOMIC_RELEASE);
    UnlockFadeRequests();
}
#endif
