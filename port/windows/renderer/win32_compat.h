// Forced ahead of every unit of RWMBR's renderer (port/linux/renderer) in the Windows exes (ide/vs2025's rwmbr,
// rq_gles2 and rq_vulkan projects' forced includes, #4688): what those units take from a POSIX C library or from gcc and clang (their atomics and attributes) that MSVC
// has under other names or not at all. Nothing of the game's sees it.
#pragma once

// EGL's and Khronos' headers ask for intptr_t and the fixed-width types
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// C99's snprintf and vsnprintf, which always terminate the string and return the length the whole text would have
// had (old C runtimes' _vsnprintf leaves it unterminated when it doesn't fit and returns -1)
static __inline int port_vsnprintf(char *buffer, size_t size, const char *format, va_list args)
{
    int length;
    va_list copy;
    va_copy(copy, args);
    length = _vscprintf(format, copy);
    if (size)
    {
        int written = _vsnprintf(buffer, size, format, args);
        if (written < 0 || (size_t)written >= size)
            buffer[size - 1] = '\0';
    }
    return length;
}

static __inline int port_snprintf(char *buffer, size_t size, const char *format, ...)
{
    int length;
    va_list args;
    va_start(args, format);
    length = port_vsnprintf(buffer, size, format, args);
    va_end(args);
    return length;
}

#define snprintf port_snprintf
#define vsnprintf port_vsnprintf
#define strcasecmp _stricmp
#define strncasecmp _strnicmp

#ifdef __cplusplus
}
#endif

#if defined(_MSC_VER) && !defined(__clang__) && defined(__cplusplus)
// gcc's and clang's atomics as RWMBR's units call them (__atomic_*_n, __sync_fetch_and_*), on MSVC's interlocked
// intrinsics: every one is sequentially consistent, as the units ask for (__ATOMIC_SEQ_CST)
#include <intrin.h>
#include <string.h>

#define __ATOMIC_ACQ_REL 4
#define __ATOMIC_SEQ_CST 5
// and their attributes (format checks) mean nothing to MSVC
#define __attribute__(x)

template <size_t Size> struct PortAtomic;
template <> struct PortAtomic<1>
{
    typedef char Word;
    static Word Exchange(volatile void *p, Word v) { return _InterlockedExchange8((volatile char *)p, v); }
    static Word Add(volatile void *p, Word v) { return _InterlockedExchangeAdd8((volatile char *)p, v); }
    static Word Load(volatile void *p) { return _InterlockedCompareExchange8((volatile char *)p, 0, 0); }
};
template <> struct PortAtomic<4>
{
    typedef long Word;
    static Word Exchange(volatile void *p, Word v) { return _InterlockedExchange((volatile long *)p, v); }
    static Word Add(volatile void *p, Word v) { return _InterlockedExchangeAdd((volatile long *)p, v); }
    static Word Load(volatile void *p) { return _InterlockedCompareExchange((volatile long *)p, 0, 0); }
};
template <> struct PortAtomic<8>
{
    typedef __int64 Word;
    static Word Load(volatile void *p) { return _InterlockedCompareExchange64((volatile __int64 *)p, 0, 0); }
    static Word Exchange(volatile void *p, Word v)
    {
        Word old;
        do
            old = Load(p);
        while (_InterlockedCompareExchange64((volatile __int64 *)p, v, old) != old);
        return old;
    }
    static Word Add(volatile void *p, Word v)
    {
        Word old;
        do
            old = Load(p);
        while (_InterlockedCompareExchange64((volatile __int64 *)p, old + v, old) != old);
        return old;
    }
};

template <typename T> static inline T PortAtomicValue(typename PortAtomic<sizeof(T)>::Word word)
{
    T value;
    memcpy(&value, &word, sizeof(value));
    return value;
}
template <typename T> static inline typename PortAtomic<sizeof(T)>::Word PortAtomicWord(T value)
{
    typename PortAtomic<sizeof(T)>::Word word = 0;
    memcpy(&word, &value, sizeof(value));
    return word;
}

template <typename T> static inline T __atomic_load_n(T *p, int)
{
    return PortAtomicValue<T>(PortAtomic<sizeof(T)>::Load(p));
}
template <typename T, typename U> static inline void __atomic_store_n(T *p, U v, int)
{
    PortAtomic<sizeof(T)>::Exchange(p, PortAtomicWord<T>((T)v));
}
template <typename T, typename U> static inline T __atomic_exchange_n(T *p, U v, int)
{
    return PortAtomicValue<T>(PortAtomic<sizeof(T)>::Exchange(p, PortAtomicWord<T>((T)v)));
}
template <typename T, typename U> static inline T __atomic_add_fetch(T *p, U v, int)
{
    return (T)(PortAtomic<sizeof(T)>::Add(p, (typename PortAtomic<sizeof(T)>::Word)v) + v);
}
template <typename T, typename U> static inline T __atomic_sub_fetch(T *p, U v, int)
{
    return (T)(PortAtomic<sizeof(T)>::Add(p, -(typename PortAtomic<sizeof(T)>::Word)v) - v);
}
template <typename T, typename U> static inline T __sync_fetch_and_add(T *p, U v)
{
    return (T)PortAtomic<sizeof(T)>::Add(p, (typename PortAtomic<sizeof(T)>::Word)v);
}
template <typename T, typename U> static inline T __sync_fetch_and_sub(T *p, U v)
{
    return (T)PortAtomic<sizeof(T)>::Add(p, -(typename PortAtomic<sizeof(T)>::Word)v);
}
#endif
