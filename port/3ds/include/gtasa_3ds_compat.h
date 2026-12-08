#ifndef GTASA_3DS_COMPAT_H
#define GTASA_3DS_COMPAT_H

#include <gtasa_linux_compat.h>

#if !defined(__arm__) || defined(__aarch64__)
#error "The 3DS port requires 32-bit ARM"
#endif
#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "The 3DS port requires little-endian ARM"
#endif
#if __SIZEOF_POINTER__ != 4 || __SIZEOF_INT__ != 4 || __SIZEOF_LONG__ != 4
#error "The 3DS port requires the ILP32 ABI"
#endif

#endif
