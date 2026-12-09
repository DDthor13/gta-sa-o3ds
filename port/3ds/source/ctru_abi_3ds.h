#ifndef GTASA_3DS_CTRU_ABI_H
#define GTASA_3DS_CTRU_ABI_H

#include <3ds.h>

// libctru structs, read with libctru's enum sizes
// - port code builds with 32-bit enums
// - DVLE_s holds enums, so its size differs
#ifdef __cplusplus
extern "C" {
#endif

DVLE_s *PortShaderEntry(DVLB_s *dvlb, unsigned index);

#ifdef __cplusplus
}
#endif

#endif
