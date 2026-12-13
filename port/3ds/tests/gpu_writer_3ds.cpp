#include "gpu_writer_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

int main()
{
    uint32_t firstStorage[32] = {0};
    uint32_t secondStorage[32];
    for (unsigned i = 0; i < 32; i++)
        secondStorage[i] = 0xa5000000u + i;
    uint32_t *firstBuffer = firstStorage;
    uint32_t *secondBuffer = secondStorage;
    uint32_t firstOffset = 0, secondOffset = 7;
    uint32_t firstSize = 32, secondSize = 32;
    PortGpuWriter first = {&firstBuffer, &firstOffset, &firstSize, 4, NULL, NULL, false};
    PortGpuWriter second = {&secondBuffer, &secondOffset, &secondSize, 4, NULL, NULL, false};
    uint32_t secondBefore[32];
    memcpy(secondBefore, secondStorage, sizeof(secondBefore));

    CHECK(PortGpuWords(first) == 0);
    CHECK(PortGpuWords(second) == 7);
    PortGpuOpen(first);
    PortGpuOpen(second);
    CHECK(PortGpuWords(first) == 0);
    CHECK(PortGpuWords(second) == 7);

    PortGpuEmit(first, 0x123, 0x5, 0x89abcdefu);
    CHECK(PortGpuWords(first) == 2);
    CHECK(firstOffset == 0);
    CHECK(firstStorage[0] == 0x89abcdefu);
    CHECK(firstStorage[1] == PortGpuCommandHeader(0, 0x5, 0x123));

    const uint32_t odd[] = {0x11111111u, 0x22222222u, 0x33333333u};
    PortGpuEmitWrites(first, 0x200, true, odd, 3);
    CHECK(PortGpuWords(first) == 6);
    CHECK(firstOffset == 0);
    CHECK(firstStorage[2] == odd[0]);
    CHECK(firstStorage[3] == (PortGpuCommandHeader(1, 0xF, 0x200) | (2u << 20)));
    CHECK(firstStorage[4] == odd[1] && firstStorage[5] == odd[2]);

    const uint32_t even[] = {0x44444444u, 0x55555555u};
    PortGpuEmitWrites(first, 0x300, false, even, 2);
    CHECK(PortGpuWords(first) == 10);
    CHECK(firstOffset == 0);
    CHECK(firstStorage[6] == even[0]);
    CHECK(firstStorage[7] == (PortGpuCommandHeader(0, 0xF, 0x300) | (1u << 20)));
    CHECK(firstStorage[8] == even[1] && firstStorage[9] == 0);

    CHECK(PortGpuRoom(first, 18));
    CHECK(!PortGpuRoom(first, 19));
    CHECK(firstOffset == 0);
    CHECK(secondOffset == 7 && secondSize == 32 && secondBuffer == secondStorage);
    CHECK(PortGpuWords(second) == 7);
    CHECK(memcmp(secondBefore, secondStorage, sizeof(secondBefore)) == 0);

    PortGpuCommit(first);
    CHECK(firstOffset == 10);
    CHECK(PortGpuWords(first) == 10);
    CHECK(PortGpuWords(second) == 7 && secondOffset == 7);

    // Verify advancing one GPU command writer leaves other writers unchanged
    uint32_t firstBefore[32];
    memcpy(firstBefore, firstStorage, sizeof(firstBefore));
    PortGpuEmit(second, 0x456, 0x3, 0x10203040u);
    CHECK(PortGpuWords(second) == 9);
    CHECK(secondOffset == 7);
    CHECK(secondStorage[7] == 0x10203040u);
    CHECK(secondStorage[8] == PortGpuCommandHeader(0, 0x3, 0x456));
    CHECK(PortGpuWords(first) == 10 && firstOffset == 10);
    CHECK(memcmp(firstBefore, firstStorage, sizeof(firstBefore)) == 0);
    PortGpuCommit(second);
    CHECK(secondOffset == 9);
    CHECK(PortGpuWords(second) == 9);
    CHECK(PortGpuWords(first) == 10 && firstOffset == 10);

    printf("gpu_writer_3ds: ok\n");
    return 0;
}
