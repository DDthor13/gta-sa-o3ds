#include <stdio.h>
#include <string.h>

#include "heap_split_3ds.h"

namespace {

int failures;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

const unsigned int MIB = 1024 * 1024;

void TestFullGrant()
{
    // 124 MiB mode: the emulator measured 121,311,232 bytes granted.
    PortHeapSplit split = PortHeapSplitForGrant(121311232);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.linear == 60 * MIB);
    CHECK(split.heap == 121311232 - 60 * MIB);
    CHECK(split.heap == 58396672);
    CHECK(split.heap + split.linear == split.granted);

    // Reference budget: 124 MiB limit, 8 MiB committed.
    split = PortHeapSplitForGrant(116 * MIB);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == 56 * MIB && split.linear == 60 * MIB);

    // Smallest full grant.
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + 60 * MIB);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == GTASA_3DS_HEAP_MIN && split.linear == 60 * MIB);
}

void TestReducedGrant()
{
    // Luma grant from a HOME-menu launch: 61.7 MiB normal plus 23 MiB linear.
    unsigned int granted = 84 * MIB + 716800;
    PortHeapSplit split = PortHeapSplitForGrant(granted);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    CHECK(split.heap == GTASA_3DS_HEAP_MIN);
    CHECK(split.linear == (granted & ~0xFFFu) - GTASA_3DS_HEAP_MIN);
    CHECK(split.linear >= GTASA_3DS_LINEAR_MIN && split.linear < 60 * MIB);

    // One page below the full grant.
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + 60 * MIB - 0x1000);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    CHECK(split.linear == 60 * MIB - 0x1000);

    // Exactly the required minimum.
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    CHECK(split.heap == 49 * MIB && split.linear == 19 * MIB);
    CHECK(split.required == 68 * MIB);
}

void TestInsufficientGrant()
{
    // One page below the minimum.
    PortHeapSplit split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN - 0x1000);
    CHECK(split.mode == PORT_HEAP_INSUFFICIENT);
    CHECK(split.heap == GTASA_3DS_SCREEN_HEAP && split.linear == GTASA_3DS_SCREEN_LINEAR);
    CHECK(split.required == 68 * MIB);

    // Stale 64 MiB limit seen on a console: 43,480 KiB heap plus 8,192 KiB linear.
    split = PortHeapSplitForGrant((43480 + 8192) * 1024);
    CHECK(split.mode == PORT_HEAP_INSUFFICIENT);
    CHECK(split.granted == (43480 + 8192) * 1024);

    // 64 MiB application mode minus a 9 MiB image.
    split = PortHeapSplitForGrant(55 * MIB);
    CHECK(split.mode == PORT_HEAP_INSUFFICIENT);

    // Smallest grant that still shows the message.
    split = PortHeapSplitForGrant(GTASA_3DS_SCREEN_HEAP + GTASA_3DS_SCREEN_LINEAR);
    CHECK(split.mode == PORT_HEAP_INSUFFICIENT);
    CHECK(split.heap + split.linear == split.granted);

    // Too small to draw anything: no reservation, the caller stops.
    split = PortHeapSplitForGrant(GTASA_3DS_SCREEN_HEAP + GTASA_3DS_SCREEN_LINEAR - 0x1000);
    CHECK(split.mode == PORT_HEAP_TOO_SMALL);
    CHECK(split.heap == 0 && split.linear == 0);
    split = PortHeapSplitForGrant(0);
    CHECK(split.mode == PORT_HEAP_TOO_SMALL);
}

void TestInvariants()
{
    for (unsigned int granted = 0; granted <= 130 * MIB; granted += 0x1000 * 7 + 0x123) {
        PortHeapSplit split = PortHeapSplitForGrant(granted);
        CHECK(split.granted == (granted & ~0xFFFu));
        CHECK(split.heap % 0x1000 == 0 && split.linear % 0x1000 == 0);
        CHECK(split.heap + split.linear <= split.granted);
        if (split.mode == PORT_HEAP_FULL || split.mode == PORT_HEAP_REDUCED) {
            CHECK(split.heap + split.linear == split.granted);
            CHECK(split.heap >= GTASA_3DS_HEAP_MIN);
            CHECK(split.linear >= GTASA_3DS_LINEAR_MIN && split.linear <= 60 * MIB);
        }
    }
    CHECK(strcmp(PortHeapModeName(PORT_HEAP_FULL), "full") == 0);
    CHECK(strcmp(PortHeapModeName(PORT_HEAP_REDUCED), "reduced") == 0);
    CHECK(strcmp(PortHeapModeName(PORT_HEAP_INSUFFICIENT), "insufficient") == 0);
}

void TestMinimumDerivation()
{
    // Measured linear use at GS_PLAYING_GAME: textures, framebuffers, command buffer.
    const unsigned int measured = 16766976 + 1612800 + 262144;
    CHECK(measured == 18641920);
    CHECK(GTASA_3DS_LINEAR_MIN >= GTASA_3DS_TEXTURE_BUDGET + 1612800 + 262144 +
                                      GTASA_3DS_AUDIO_OUTPUT_FRAMES * GTASA_3DS_AUDIO_OUTPUT_BUFFERS * 4 + 256 * 1024);
    CHECK(GTASA_3DS_LINEAR_MIN >= measured);
    CHECK(GTASA_3DS_HEAP_MIN == GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE);
    CHECK(1612800 <= GTASA_3DS_SCREEN_LINEAR);
}

}  // namespace

int main()
{
    TestFullGrant();
    TestReducedGrant();
    TestInsufficientGrant();
    TestInvariants();
    TestMinimumDerivation();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all heap split checks passed\n");
    return 0;
}
