#include "AESmoothFadeThread.h"
#include "AEAudioUtility.h"
#include "../Maths/Maths.h"
#include <dsound.h>

#include "AEAudioChannel.h"
#ifdef PLATFORM_3DS
extern "C" HANDLE PortCreateThreadCore2Fallback(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                                                DWORD flags, LPDWORD id, int core2Priority, int core0Priority);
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
}

CAESmoothFadeThread::~CAESmoothFadeThread()
{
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
    for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
    {
        m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
        m_fadeRequests[i].oalSource = NULL;
    }
}

void CAESmoothFadeThread::Start()
{
    StoreFadeActive(&m_bActive, true);
    ResumeThread(m_Thread);
}

void CAESmoothFadeThread::Stop()
{
    StoreFadeActive(&m_bActive, false);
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
    for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
    {
        if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE && m_fadeRequests[i].oalSource == oalSource)
            m_fadeRequests[i].state = AE_FADE_STATE_CANCELLED;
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
    for (int i = 0; i < m_nSmoothFades; i++)
    {
        if (m_fadeRequests[i].state == AE_FADE_STATE_IDLE)
        {
            if (!foundSlot)
            {
                foundSlot = true;
                slot = i;
            }
        }
        else if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE)
        {
            if (m_fadeRequests[i].oalSource == oalSource &&
                duration - (m_currentTime - m_fadeRequests[i].timeRequested) > 1)
            {
                slot = i;
                foundSlot = true;
                break;
            }
        }
    }

    if (foundSlot)
    {
#if defined(__GNUC__)
        AE_FADE_ACQUIRE();  // the slot's IDLE read above, before its source is stored
#endif
        if (m_fadeRequests[slot].state == AE_FADE_STATE_ACTIVE)
        {
            if (m_fadeRequests[slot].shouldStop)
            {
                LeaveCriticalSection(&FadeRequestsLock);
                return true;
            }
        }
        else
        {
            g_numSoundChannelsUsed++;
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
    if (!m_bSmoothFadesDisabled)
    {
        for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
        {
            if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE && m_fadeRequests[i].oalSource == oalSource)
            {
                if (m_fadeRequests[i].shouldStop || volume == m_fadeRequests[i].finishVol ||
                    CMaths::Eq(m_fadeRequests[i].finishVol, volume, 0.01f))
                {
                    LeaveCriticalSection(&FadeRequestsLock);
                    return;
                }

                m_fadeRequests[i].state = AE_FADE_STATE_CANCELLED;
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
    bool hasActive = false;

    EnterCriticalSection(&FadeRequestsLock);
    m_currentTime = (UInt32)CAEAudioUtility::GetCurrentTimeInMilliseconds();

    for (int i = 0; i < MAX_SMOOTH_FADE_REQUESTS; i++)
    {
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

                    g_numSoundChannelsUsed--;

                    if (m_fadeRequests[i].oalSource)
                        m_fadeRequests[i].oalSource->Release();

                    m_fadeRequests[i].oalSource = NULL;
#if defined(__GNUC__)
                    AE_FADE_RELEASE();  // the NULL source before the IDLE
#endif
                    m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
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
            g_numSoundChannelsUsed--;

            if (m_fadeRequests[i].oalSource)
                m_fadeRequests[i].oalSource->Release();

            m_fadeRequests[i].oalSource = NULL;
#if defined(__GNUC__)
            AE_FADE_RELEASE();  // the NULL source before the IDLE
#endif
            m_fadeRequests[i].state = AE_FADE_STATE_IDLE;
        }

        if (m_fadeRequests[i].state == AE_FADE_STATE_ACTIVE)
            hasActive = true;
    }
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
    // Run fades on Core 2 below audio workers, with Core 0 fallback below main.
    m_Thread = PortCreateThreadCore2Fallback(16 * 1024, (LPTHREAD_START_ROUTINE)SmoothFadeProc, this, CREATE_SUSPENDED,
                                             &unk_4, 0x30, 0x31);
#else
    m_Thread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)SmoothFadeProc, this, CREATE_SUSPENDED, &unk_4);
#endif
    if (!m_Thread || m_Thread == INVALID_HANDLE_VALUE)
    {
        m_Thread = INVALID_HANDLE_VALUE;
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
