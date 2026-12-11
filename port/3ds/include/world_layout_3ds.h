#ifndef GTASA_3DS_WORLD_LAYOUT_H
#define GTASA_3DS_WORLD_LAYOUT_H

#include <stdint.h>

// task-6.126: world buffer words, without 3DS types
inline void PortWorldComponentLayout(bool four, uint32_t *permutation, uint32_t *config)
{
    *permutation = four ? 0x4320u : 0x43210u;
    *config = (32u << 16) | ((four ? 4u : 5u) << 28);
}

// task-6.126: pack four float24 values as citro3d
inline void PortWorldPackFixed(const uint32_t values[4], uint32_t packed[3])
{
    for (int word = 0; word < 3; word++) {
        packed[word] = 0;
        for (int byte = 0; byte < 4; byte++) {
            int source = word * 4 + byte;
            packed[word] |= ((values[source / 3] >> (8 * (source % 3))) & 0xffu) << (8 * byte);
        }
    }
    uint32_t swap = packed[0];
    packed[0] = packed[2];
    packed[2] = swap;
}

#endif
