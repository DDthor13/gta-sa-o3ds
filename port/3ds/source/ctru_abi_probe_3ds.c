// ABI layout probe compiled under both -fshort-enums and -fno-short-enums and compared bytewise:
// - bit-fields cannot be verified using compile-time offsetof checks
// - identical emitted section bytes confirm matching bit-field placement
#include <3ds.h>
#include <citro3d.h>

#define PROBE __attribute__((section(".abiprobe"), used))

PROBE const C3D_TexInitParams probe_tex_init = {
    .width = 0x1234, .height = 0x2345, .maxLevel = 5, .format = GPU_ETC1A4, .type = GPU_TEX_CUBE_MAP, .onVram = 1};

PROBE const C3D_Tex probe_tex = {.data = 0,
                                 .fmt = GPU_ETC1A4,
                                 .size = 0x0ABCDEF,
                                 .dim = 0x11223344,
                                 .param = 0x55667788,
                                 .border = 0x99AABBCC,
                                 .lodParam = 0x0D0E0F10};
