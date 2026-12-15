#include "RwStuff/MemoryMgr.h"

#include <windows.h>
#include <d3d9.h>
#include <prerelease/dinput.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <rwcore.h>

#include "bottom_brightness_3ds.h"
#include "platform/platform.h"
#include "Audio/AEStreamingChannel.h"
#include "IOP/cdstream/CdStream.h"
#include "skeleton/platform.h"
#include "skeleton/skeleton.h"
#include "win/osw.h"
#include "win/win.h"

psGlobalType PsGlobal;
CJoySticks AllValidWinJoys;
CGamma gamma;
bool8 bGammaSaved;
int32 PC_Scratch[4096];
uint32 gGameState;

extern "C" {
D3DGAMMARAMP savedGamma;
const IID IID_IUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
const IID IID_IStream = {0x0000000c, 0x0000, 0x0000, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
}

namespace {
RwMemoryFunctions memoryFunctions = {CMemoryMgr::Malloc, CMemoryMgr::Free, CMemoryMgr::Realloc, CMemoryMgr::Calloc};
char emptyPath[] = "";
char *noVideoModes[1] = {NULL};
int bottomBrightnessLevel = PORT_BOTTOM_BRIGHTNESS_DEFAULT;
}

CGamma::CGamma() {}
CGamma::~CGamma() {}
void CGamma::init() { m_field0 = 0; }
void CGamma::setGamma(float, bool) {}

extern "C" void PortBottomBrightnessSet(int level, bool)
{
    if (level < PORT_BOTTOM_BRIGHTNESS_MIN)
        level = PORT_BOTTOM_BRIGHTNESS_MIN;
    else if (level > PORT_BOTTOM_BRIGHTNESS_MAX)
        level = PORT_BOTTOM_BRIGHTNESS_MAX;
    bottomBrightnessLevel = level;
}

extern "C" int PortBottomBrightnessGet(void) { return bottomBrightnessLevel; }

CJoySticks::CJoySticks()
{
    for (int i = 0; i < 2; i++)
        ClearJoyInfo(i);
}

void CJoySticks::ClearJoyInfo(int index)
{
    JoyStickNum[index].wDeviceID = 0;
    JoyStickNum[index].bJoyAttachedToPort = false;
    JoyStickNum[index].bZAxisPresent = false;
    JoyStickNum[index].bZRotPresent = false;
}

RwUInt32 psTimer() { return 0; }
RwImage *psGrabScreen(RwCamera *) { return NULL; }
void psMouseSetVisibility(RwBool) {}
RwBool psSelectDevice() { return FALSE; }
RwBool psInstallFileSystem() { return FALSE; }
RwBool psNativeTextureSupport() { return FALSE; }
RwMemoryFunctions *psGetMemoryFunctions() { return &memoryFunctions; }
RwBool psInitialize()
{
    RsGlobal.ps = &PsGlobal;
    return FALSE;
}
void psTerminate() {}
void psErrorMessage(const RwChar *) {}
void psWarningMessage(const RwChar *) {}
RwChar psPathGetSeparator() { return '\\'; }
void psCameraShowRaster(RwCamera *) {}
RwBool psCameraBeginUpdate(RwCamera *) { return FALSE; }
RwBool psAlwaysOnTop(RwBool) { return FALSE; }
void psPathnameDestroy(RwChar *buffer) { CMemoryMgr::Free(buffer); }
RwChar *psPathnameCreate(const RwChar *source)
{
    if (!source)
        return NULL;
    size_t size = strlen(source) + 1;
    RwChar *copy = (RwChar *)CMemoryMgr::Malloc(size, 0);
    if (copy)
        memcpy(copy, source, size);
    return copy;
}
void psWindowSetText(const RwChar *) {}
void psMouseSetPos(RwV2d *) {}

char *InitUserDirectories() { return emptyPath; }
RwInt32 j__RwEngineGetNumVideoModes() { return RwEngineGetNumVideoModes(); }
extern "C" char **GetVideoModeStringArray_() { return noVideoModes; }
extern "C" void CSettings__SetCurrentVideoMode(RwInt32) {}
RwUInt8 isCurrentModeFullscreen() { return 0; }
bool IsForeground() { return false; }
bool isForegroundWindow() { return false; }
void MessageLoop() {}
long DInput_InitMouseDevice(bool) { return 1; }
int CapturePad(unsigned int) { return 0; }
long DInput8_GetMouseState(DIMOUSESTATE2 *state)
{
    if (state)
        memset(state, 0, sizeof(*state));
    return 1;
}
char *getDvdGamePath() { return emptyPath; }
extern "C" void gtaTranslateShiftKey(RsKeyCodes *, int) {}

LONG ReadRegistryValue(const char *, void *, DWORD *, DWORD) { return -1; }
LONG WriteRegistryString(const char *, const char *) { return -1; }

int PortWindowGetVideoModes(PortVideoMode *, int) { return 0; }
void PortWindowSetVideoMode(const PortVideoMode &) {}
void PortWindowSwap(bool) {}
bool PortWindowIsHeadless() { return true; }
void PortDescribeAddress(const void *, char *text, unsigned size)
{
    if (size)
        text[0] = '\0';
}

char gCdImageNames[MAX_CDIMAGES][64];
int32 GetGTA3ImgSize() { return 0; }
void CdStreamInit(int) {}
void CdStreamShutdown() {}
int CdStreamOpen(const char *, bool) { return -1; }
int CdStreamRead(int, void *, unsigned int, unsigned int) { return 0; }
int CdStreamGetStatus(int) { return CDSTREAM_STATUS_READ_ERROR; }
int CdStreamGetLastPosn() { return 0; }
int CdStreamSync(int) { return CDSTREAM_STATUS_READ_ERROR; }
void CdStreamRemoveImages() {}

void CAEStreamingChannel::Stop(bool) {}

extern "C" {

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *count)
{
    if (count)
        count->QuadPart = 0;
    return FALSE;
}

BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    if (frequency)
        frequency->QuadPart = 0;
    return FALSE;
}

void WINAPI GetLocalTime(LPSYSTEMTIME result)
{
    if (result)
        memset(result, 0, sizeof(*result));
}

void WINAPI Sleep(DWORD) {}
DWORD WINAPI GetLastError() { return 50; }
void WINAPI SetLastError(DWORD) {}

HANDLE WINAPI CreateFileA(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE)
{
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI ReadFile(HANDLE, LPVOID, DWORD, LPDWORD read, LPOVERLAPPED)
{
    if (read)
        *read = 0;
    return FALSE;
}

BOOL WINAPI WriteFile(HANDLE, LPCVOID, DWORD, LPDWORD written, LPOVERLAPPED)
{
    if (written)
        *written = 0;
    return FALSE;
}

DWORD WINAPI SetFilePointer(HANDLE, LONG, LONG *, DWORD) { return INVALID_FILE_SIZE; }
DWORD WINAPI GetFileSize(HANDLE, LPDWORD) { return INVALID_FILE_SIZE; }
BOOL WINAPI DeleteFileA(LPCSTR) { return FALSE; }
BOOL WINAPI MoveFileExA(LPCSTR, LPCSTR, DWORD) { return FALSE; }
BOOL WINAPI CloseHandle(HANDLE) { return FALSE; }

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD)
{
    return NULL;
}

DWORD WINAPI ResumeThread(HANDLE) { return (DWORD)-1; }
BOOL WINAPI SetThreadPriority(HANDLE, int) { return FALSE; }
HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG, LONG, LPCSTR) { return NULL; }
BOOL WINAPI ReleaseSemaphore(HANDLE, LONG, LONG *) { return FALSE; }
DWORD WINAPI WaitForSingleObject(HANDLE, DWORD) { return WAIT_TIMEOUT; }
void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI EnterCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
LONG WINAPI InterlockedIncrement(LONG volatile *value) { return __sync_add_and_fetch(value, 1); }
LONG WINAPI InterlockedDecrement(LONG volatile *value) { return __sync_sub_and_fetch(value, 1); }
DWORD WINAPI SuspendThread(HANDLE) { return (DWORD)-1; }
BOOL WINAPI TerminateThread(HANDLE, DWORD) { return FALSE; }

BOOL WINAPI ClientToScreen(HWND, LPPOINT) { return FALSE; }
BOOL WINAPI SetCursorPos(int, int) { return FALSE; }
LPSTR WINAPI lstrcpyA(LPSTR destination, LPCSTR source) { return strcpy(destination, source); }
LPSTR WINAPI lstrcatA(LPSTR destination, LPCSTR source) { return strcat(destination, source); }
int WINAPI lstrlenA(LPCSTR string) { return (int)strlen(string); }
void WINAPI OutputDebugStringA(LPCSTR) {}
char *_strdate(char *buffer) { return strcpy(buffer, "01/01/70"); }

FILE *gtasa_fopen(const char *, const char *)
{
    errno = ENOSYS;
    return NULL;
}

int gtasa_chdir(const char *)
{
    errno = ENOSYS;
    return -1;
}

char *gtasa_getcwd(char *, size_t)
{
    errno = ENOSYS;
    return NULL;
}

}
