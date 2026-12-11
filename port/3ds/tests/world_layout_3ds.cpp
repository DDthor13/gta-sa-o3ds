#include "world_layout_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                            \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

int main()
{
    uint32_t permutation, config;
    PortWorldComponentLayout(true, &permutation, &config);
    CHECK(permutation == 0x4320u);
    CHECK(config == ((32u << 16) | (4u << 28)));
    PortWorldComponentLayout(false, &permutation, &config);
    CHECK(permutation == 0x43210u);
    CHECK(config == ((32u << 16) | (5u << 28)));

    // task-6.126: f32tof24(127) is 0x45fc00
    const uint32_t normal[4] = {0, 0, 0x45fc00u, 0};
    uint32_t packed[3];
    PortWorldPackFixed(normal, packed);
    CHECK(packed[0] == 0x00000045u);
    CHECK(packed[1] == 0xfc000000u);
    CHECK(packed[2] == 0x00000000u);

    printf("world_layout_3ds: ok\n");
    return 0;
}
