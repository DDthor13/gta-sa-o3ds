#ifndef GTASA_3DS_WIN32_THREADS_H
#define GTASA_3DS_WIN32_THREADS_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// Create Win32-emulated worker threads targeting specific New 3DS CPU cores.
HANDLE PortCreateThreadOnCore(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags, LPDWORD id,
                              int priority, int core);
HANDLE PortCreateThreadCore2(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags, LPDWORD id,
                             int priority, int which);
HANDLE PortCreateThreadCore2Fallback(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
                                     LPDWORD id, int core2Priority, int core0Priority);

#ifdef __cplusplus
}
#endif

#endif
