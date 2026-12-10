#ifndef GTASA_3DS_ETC1_FAST_H
#define GTASA_3DS_ETC1_FAST_H

// Fast ETC1 block encoder (task-6.86).
// - Call shape of rg_etc1::pack_etc1_block.
// - In: 16 RGBA pixels, row by row.
// - Out: 8 bytes, in rg_etc1's ETC1 byte order.
// - Integers only: the same bytes on every platform.
// - Alpha ignored; ETC1A4 alpha is quantised separately.

namespace TexCache {

// Refinement: squared block error above which
// - the base colours are refined once
// - 48 samples a block
const unsigned int ETC1_FAST_REFINE_ALL = 0;
// RMS 8 per sample: the worst blocks only
const unsigned int ETC1_FAST_REFINE_WORST = 48 * 8 * 8;
const unsigned int ETC1_FAST_REFINE_NONE = 0xffffffffu;

// Returns the block's squared RGB error
unsigned int PackEtc1Fast(void *block, const unsigned int *pixels,
                          unsigned int refineAbove = ETC1_FAST_REFINE_WORST);

}  // namespace TexCache

#endif
