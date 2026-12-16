// Partial: declarations are added as decompiled units need them.
#pragma once

#include "../Core/dma.h"
#include <windows.h>

// Android's OALSource. Here the calls go through IDirectSoundBuffer's vtable slots (GetStatus, GetVolume, SetVolume,
// Stop, AddRef, Release), with its volumes in hundredths of a decibel
struct IDirectSoundBuffer;

// real name unknown: named from its use in CAESmoothFadeThread (m_fadeRequests' size and the loops over it; was 64)
#define MAX_SMOOTH_FADE_REQUESTS 64
// RequestFade's fade times (ms) for a duration of -1 (a fade down) or -2 (up): a hardware buffer's either way, and a
// software buffer's down and up. Real names unknown: PC only
#define SMOOTH_FADE_HARDWARE_TIME 20  // real name unknown
#define SMOOTH_FADE_DOWN_TIME 30  // real name unknown
#define SMOOTH_FADE_UP_TIME 28  // real name unknown

enum AE_FADE_STATE
{
    AE_FADE_STATE_IDLE,
    AE_FADE_STATE_ACTIVE,
    AE_FADE_STATE_CANCELLED,
};

typedef struct
{
    IDirectSoundBuffer *oalSource;
    float startVol;
    float finishVol;
    float volDiff;
    float currentVol;
    bool shouldStop;
    uint16 duration;
    AE_FADE_STATE state;
    uint32 timeRequested;
} FadeRequest;

class CAESmoothFadeThread
{
    HANDLE m_Thread;
    DWORD unk_4;  // the thread's id, from CreateThread; not in Android
    FadeRequest m_fadeRequests[MAX_SMOOTH_FADE_REQUESTS];
    bool m_bInitialised;
    bool m_bActive;
    uint16 m_numRequests;
    uint16 m_lastRequest;
    uint16 m_oldestRequest;
    UInt32 m_currentTime;
    bool m_bSmoothFadesDisabled;
    int m_nSmoothFades;
#if defined(PLATFORM_LINUX) && !defined(PLATFORM_3DS)
    HANDLE m_wakeSemaphore;
#endif

public:
    CAESmoothFadeThread();
    ~CAESmoothFadeThread();
    bool Initialise();
    void WaitForExit();
    void Start();
    void Stop();
    bool RequestFade(IDirectSoundBuffer *oalSource, float finishVolume, Int16 duration, bool shouldStop);
    void CancelFade(IDirectSoundBuffer *oalSource);
    void SetBufferVolume(IDirectSoundBuffer *oalSource, float volume);
    void Enable();
    void Disable();
    void SetSmoothFadeLimit(int nSmoothFades) { m_nSmoothFades = nSmoothFades; }
    // libGTASA's DWARF declares this (AESmoothFadeThread.h:88); no libGTASA unit defines it
    uint64 GetTimeInMilliseconds();
#ifdef PLATFORM_3DS
    void PortTickFromMixer();
    void PortShiftActiveFadeTimes(UInt32 pauseDelta, UInt32 resumedAt);
#endif

private:
    void InitialiseRequestSlots();
#ifndef PLATFORM_3DS
    static DWORD SmoothFadeProc(LPVOID param);
#endif
    bool Service();
    bool ServiceLocked();
};

extern CAESmoothFadeThread AESmoothFadeThread;
