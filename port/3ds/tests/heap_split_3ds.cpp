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
    // Default caps hold both texture and streaming pools at maximum
    CHECK(split.texture == 34 * MIB && split.streaming == 22 * MIB);
    // Custom caps above defaults still fit within the reserves
    PortHeapSplitSetCaps(&split, 42 * MIB, 26 * MIB);
    CHECK(split.texture == 42 * MIB && split.streaming == 26 * MIB);
    // Custom caps below defaults restrict both pools
    PortHeapSplitSetCaps(&split, 30 * MIB, 20 * MIB);
    CHECK(split.texture == 30 * MIB && split.streaming == 20 * MIB);
    // Room left after the reserves cuts a cap
    PortHeapSplitSetCaps(&split, 64 * MIB, 32 * MIB);
    CHECK(split.texture == 42 * MIB);
    CHECK(split.streaming == 58396672 - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE);

    // Reference budget: 124 MiB limit, 8 MiB committed.
    split = PortHeapSplitForGrant(116 * MIB);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == 56 * MIB && split.linear == 60 * MIB);
    CHECK(split.texture == 34 * MIB && split.streaming == 22 * MIB);

    // Real 114,968 KiB grant holds full 22 MiB streaming cap with extra heap headroom
    split = PortHeapSplitForGrant(114968 * 1024);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == 53528 * 1024 && split.linear == 60 * MIB);
    CHECK(split.texture == 34 * MIB);
    CHECK(split.streaming == 22 * MIB);
    // Raising streaming cap above available heap room clamps to heap minus reserves
    PortHeapSplitSetCaps(&split, 34 * MIB, 25 * MIB);
    CHECK(split.streaming == 24600 * 1024);
    CHECK(split.streaming == 53528 * 1024 - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE);

    // Smallest grant keeping streaming pool at full 22 MiB cap
    split = PortHeapSplitForGrant(GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE + 22 * MIB + 60 * MIB);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE + 22 * MIB && split.linear == 60 * MIB);
    CHECK(split.texture == 34 * MIB && split.streaming == 22 * MIB);
    split = PortHeapSplitForGrant(GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE + 22 * MIB + 60 * MIB - 0x1000);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.texture == 34 * MIB && split.streaming == 22 * MIB - 0x1000);

    // Smallest full grant clamps streaming to 21 MiB
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + 60 * MIB);
    CHECK(split.mode == PORT_HEAP_FULL);
    CHECK(split.heap == GTASA_3DS_HEAP_MIN && split.linear == 60 * MIB);
    CHECK(split.texture == 34 * MIB && split.streaming == 21 * MIB);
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
    // Reduced linear grant reserves fixed overhead and gives remainder to texture pool
    CHECK(split.texture == split.linear - GTASA_3DS_LINEAR_RESERVE);
    // Reduced mode leaves minimum heap, texture remainder, and 21 MiB streaming
    CHECK(split.heap == GTASA_3DS_HEAP_MIN);
    CHECK(split.texture == ((granted & ~0xFFFu) - GTASA_3DS_HEAP_MIN) - GTASA_3DS_LINEAR_RESERVE);
    CHECK(split.streaming == 21 * MIB);
    // Custom caps clamp to available linear and heap headroom
    PortHeapSplitSetCaps(&split, 12 * MIB, 20 * MIB);
    CHECK(split.texture == 12 * MIB && split.streaming == 20 * MIB);
    PortHeapSplitSetCaps(&split, 48 * MIB, 32 * MIB);
    CHECK(split.texture == ((granted & ~0xFFFu) - GTASA_3DS_HEAP_MIN) - GTASA_3DS_LINEAR_RESERVE && split.streaming == 21 * MIB);

    // One page below the full grant.
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + 60 * MIB - 0x1000);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    CHECK(split.linear == 60 * MIB - 0x1000);
    CHECK(split.texture == 34 * MIB && split.streaming == 21 * MIB);

    // Smallest grant keeping texture pool at full 34 MiB cap
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_RESERVE + 34 * MIB);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    CHECK(split.texture == 34 * MIB && split.streaming == 21 * MIB);
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_RESERVE + 34 * MIB - 0x1000);
    CHECK(split.texture == 34 * MIB - 0x1000 && split.streaming == 21 * MIB);

    // Exactly the required minimum.
    split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN);
    CHECK(split.mode == PORT_HEAP_REDUCED);
    // Minimum reduced split requires minimum heap and 19 MiB linear
    CHECK(split.heap == GTASA_3DS_HEAP_MIN && split.linear == 19 * MIB);
    CHECK(split.required == GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN);
    // Minimum split still preserves 1 MiB texture above reserve and 21 MiB streaming
    CHECK(split.texture == 1 * MIB && split.streaming == 21 * MIB);
}

void TestInsufficientGrant()
{
    // One page below the minimum.
    PortHeapSplit split = PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN - 0x1000);
    CHECK(split.mode == PORT_HEAP_INSUFFICIENT);
    CHECK(split.heap == GTASA_3DS_SCREEN_HEAP && split.linear == GTASA_3DS_SCREEN_LINEAR);
    CHECK(split.required == GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN);
    // Grants below minimum total are rejected as insufficient
    CHECK(PortHeapSplitForGrant(GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN - 1 * MIB).mode == PORT_HEAP_INSUFFICIENT);
    // Insufficient grants allocate zero bytes to texture and streaming pools
    CHECK(split.texture == 0 && split.streaming == 0);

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
            // Texture and streaming pools fit alongside their required fixed reserves
            CHECK(split.texture + GTASA_3DS_LINEAR_RESERVE <= split.linear);
            CHECK(split.texture >= GTASA_3DS_LINEAR_MIN - GTASA_3DS_LINEAR_RESERVE);
            CHECK(split.texture <= GTASA_3DS_TEXTURE_BUDGET);
            CHECK(split.streaming + GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE <= split.heap);
            CHECK(split.streaming >= GTASA_3DS_HEAP_MIN - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE);
            CHECK(split.streaming <= GTASA_3DS_STREAMING_MEMORY_BUDGET);
            const unsigned int linearRoom = split.linear - GTASA_3DS_LINEAR_RESERVE;
            const unsigned int heapRoom = split.heap - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE;
            CHECK(split.texture == (linearRoom < GTASA_3DS_TEXTURE_BUDGET ? linearRoom : GTASA_3DS_TEXTURE_BUDGET));
            CHECK(split.streaming ==
                  (heapRoom < GTASA_3DS_STREAMING_MEMORY_BUDGET ? heapRoom : GTASA_3DS_STREAMING_MEMORY_BUDGET));
        } else {
            CHECK(split.texture == 0 && split.streaming == 0);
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
    CHECK(GTASA_3DS_LINEAR_MIN >= measured);
    // Non-texture linear use at 20 MiB streaming:
    // 60 MiB less 40,909,184 free and 15,768,512 textures
    const unsigned int nonTexture = 60 * MIB - 40909184 - 15768512;
    CHECK(nonTexture == 6236864);
    CHECK(GTASA_3DS_LINEAR_RESERVE >= nonTexture + MIB);
    CHECK(GTASA_3DS_LINEAR_RESERVE >= 1612800 + 262144 +
                                          GTASA_3DS_AUDIO_OUTPUT_FRAMES * GTASA_3DS_AUDIO_OUTPUT_BUFFERS * 4 +
                                          256 * 1024);
    // Minimum heap reserves 21 MiB for streaming above stack and non-streaming heap
    CHECK(GTASA_3DS_HEAP_MIN - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE == 21 * MIB);
    CHECK(GTASA_3DS_HEAP_MIN - GTASA_3DS_MAIN_STACK_SIZE - GTASA_3DS_HEAP_RESERVE <=
          GTASA_3DS_STREAMING_MEMORY_BUDGET);
    // Full linear heap fits texture budget alongside linear reserve and spare floor
    CHECK(GTASA_3DS_LINEAR_RESERVE == 18 * MIB);
    CHECK(GTASA_3DS_LINEAR_HEAP_SIZE - GTASA_3DS_LINEAR_RESERVE >= GTASA_3DS_TEXTURE_BUDGET);
    CHECK(GTASA_3DS_LINEAR_HEAP_SIZE - GTASA_3DS_TEXTURE_BUDGET >= GTASA_3DS_LINEAR_SPARE);
    CHECK(GTASA_3DS_LINEAR_RESERVE + GTASA_3DS_TEXTURE_BUDGET + GTASA_3DS_LINEAR_SPARE <= GTASA_3DS_LINEAR_HEAP_SIZE);
    CHECK(GTASA_3DS_HEAP_MIN == GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE + MIB);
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
