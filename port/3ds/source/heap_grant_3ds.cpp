#include <3ds.h>
#include <3ds/allocator/mappable.h>

#include <stdio.h>
#include <string.h>

#include "ctru_abi_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "heap_split_3ds.h"

// task-5.11: port sources use 32-bit enums
PORT_ABI_CHECK(port_enum_view, __ARM_SIZEOF_MINIMAL_ENUM == 4);

extern "C" {
extern char *fake_heap_start;
extern char *fake_heap_end;
extern u32 __ctru_heap;
extern u32 __ctru_heap_size;
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
// 8x8 font, one byte per row.
extern const u8 default_font_bin[];
}

namespace {

struct GrantRecord {
    u32 limit;
    u32 current;
    u32 granted;
    u32 forced;
    PortHeapSplit split;
};

GrantRecord grant;

unsigned long Kib(u32 bytes)
{
    return (unsigned long)(bytes / 1024);
}

const int BOTTOM_WIDTH = 320;
const int BOTTOM_HEIGHT = 240;
const int HALT_BYTES_PER_PIXEL = 3;

void DrawText(u8 *frame, int row, const char *text)
{
    // Frame is column-major, origin bottom-left, BGR8.
    for (int column = 0; text[column]; ++column) {
        const u8 *glyph = default_font_bin + 8 * (u8)text[column];
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                if (!(glyph[y] & (0x80 >> x)))
                    continue;
                int px = column * 8 + x;
                int py = row * 8 + y;
                u8 *pixel = frame + (px * BOTTOM_HEIGHT + (BOTTOM_HEIGHT - 1 - py)) * HALT_BYTES_PER_PIXEL;
                pixel[0] = pixel[1] = pixel[2] = 0xFF;
            }
        }
    }
}

void WaitForButton()
{
    // Release the launch button, then wait for a press.
    do {
        hidScanInput();
        gspWaitForVBlank();
    } while (aptMainLoop() && hidKeysHeld());
#ifdef GTASA_3DS_TEST_GRANT_BYTES
    // Test builds act as if a button was pressed.
    u64 start = osGetTime();
#endif
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown())
            break;
#ifdef GTASA_3DS_TEST_GRANT_BYTES
        if (osGetTime() - start > 8000)
            break;
#endif
        gspWaitForVBlank();
    }
}

}  // namespace

// Replaces libctru's weak split, which panics on a small grant.
extern "C" void __system_allocateHeaps(void)
{
    Handle limitHandle = 0;
    if (R_FAILED(svcGetResourceLimit(&limitHandle, CUR_PROCESS_HANDLE)))
        svcBreak(USERBREAK_PANIC);

    s64 maxCommit = 0, currentCommit = 0;
    ResourceLimitType commitName = RESLIMIT_COMMIT;
    svcGetResourceLimitLimitValues(&maxCommit, limitHandle, &commitName, 1);
    svcGetResourceLimitCurrentValues(&currentCommit, limitHandle, &commitName, 1);
    svcCloseHandle(limitHandle);

    grant.limit = (u32)maxCommit;
    grant.current = (u32)currentCommit;
    u32 granted = maxCommit > currentCommit ? (u32)(maxCommit - currentCommit) : 0;
#ifdef GTASA_3DS_TEST_GRANT_BYTES
    // Test builds pretend the grant is smaller.
    if (granted > GTASA_3DS_TEST_GRANT_BYTES) {
        grant.forced = GTASA_3DS_TEST_GRANT_BYTES;
        granted = GTASA_3DS_TEST_GRANT_BYTES;
    }
#endif
    grant.split = PortHeapSplitForGrant(granted);
    grant.granted = grant.split.granted;
    if (grant.split.mode == PORT_HEAP_TOO_SMALL)
        svcBreak(USERBREAK_PANIC);

    __ctru_heap_size = grant.split.heap;
    __ctru_linear_heap_size = grant.split.linear;
    if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0x0, __ctru_heap_size, MEMOP_ALLOC,
                                  (MemPerm)(MEMPERM_READ | MEMPERM_WRITE))))
        svcBreak(USERBREAK_PANIC);
    if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0x0, 0x0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR,
                                  (MemPerm)(MEMPERM_READ | MEMPERM_WRITE))))
        svcBreak(USERBREAK_PANIC);

    mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
    fake_heap_start = (char *)__ctru_heap;
    fake_heap_end = fake_heap_start + __ctru_heap_size;
}

int PortReadMemoryCapsFile(char *text, unsigned size);

namespace {

// task-6.49: test switch, "TEXTURE STREAMING" in MiB
// - each 1 to 64; otherwise the built-in caps
void ApplyMemoryCaps()
{
    char text[32];
    unsigned texture = 0, streaming = 0;
    if (PortReadMemoryCapsFile(text, sizeof(text)) < 0)
        return;
    if (sscanf(text, "%u %u", &texture, &streaming) != 2 || texture < 1 || texture > 64 || streaming < 1 ||
        streaming > 64) {
        PortDiagEvent("test switch", "memory caps ignored");
        return;
    }
    PortHeapSplitSetCaps(&grant.split, texture * 1024 * 1024, streaming * 1024 * 1024);
    char detail[64];
    snprintf(detail, sizeof(detail), "memory caps texture=%u MiB streaming=%u MiB", texture, streaming);
    PortDiagEvent("test switch", detail);
}

}  // namespace

bool PortHeapGrantReport()
{
    ApplyMemoryCaps();
    // task-6.28: pools follow the split
    if (grant.split.mode == PORT_HEAP_FULL || grant.split.mode == PORT_HEAP_REDUCED)
        PortMemorySetBudgets(grant.split.texture, grant.split.streaming);
    // task-6.28: superseded, room for the pools
    // char detail[240];
    char detail[320];
    snprintf(detail, sizeof(detail),
             "limit=%lu KiB used=%lu KiB granted=%lu KiB memtype=%lu region=%lu KiB mode=%s required=%lu KiB "
             "heap=%lu KiB linear=%lu KiB forced=%lu KiB texturePool=%lu KiB streaming=%lu KiB",
             Kib(grant.limit), Kib(grant.current), Kib(grant.granted), (unsigned long)osGetApplicationMemType(),
             Kib(osGetMemRegionSize(MEMREGION_APPLICATION)), PortHeapModeName(grant.split.mode),
             Kib(grant.split.required), Kib(__ctru_heap_size), Kib(__ctru_linear_heap_size), Kib(grant.forced),
             Kib(grant.split.texture), Kib(grant.split.streaming));
    PortDiagEvent("memory grant", detail);

    char line[128];
    snprintf(line, sizeof(line), "grant %lu of %lu KiB (%s)\nheap %lu KiB, linear %lu KiB\nmemtype %lu, region %lu KiB",
             Kib(grant.granted), Kib(grant.limit), PortHeapModeName(grant.split.mode), Kib(__ctru_heap_size),
             Kib(__ctru_linear_heap_size), (unsigned long)osGetApplicationMemType(),
             Kib(osGetMemRegionSize(MEMREGION_APPLICATION)));
    PortDiagScreenGrant(line);
    return grant.split.mode == PORT_HEAP_FULL || grant.split.mode == PORT_HEAP_REDUCED;
}

// task-5.9: superseded, needed the diagnostics console.
// void PortHeapGrantHalt()
// {
// #ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
//     consoleClear();
//     iprintf("Not enough memory to start.\n\n");
//     ...
//     WaitForButton();
//     gfxExit();
// #endif
// }

void PortHeapGrantHalt()
{
    // Own drawing keeps the console out of every build.
    char granted[48], required[48];
    snprintf(granted, sizeof(granted), "granted:  %lu KiB", Kib(grant.granted));
    snprintf(required, sizeof(required), "required: %lu KiB", Kib(grant.split.required));
    const char *lines[] = {"Not enough memory to start.",
                           "",
                           granted,
                           required,
                           "",
                           "Launch the installed title.",
                           "The .3dsx start has too little",
                           "memory.",
                           "",
                           "Press any button to exit."};

    // The diagnostics console may have set another format.
    // task-5.15: superseded, BGR8 shown under the console's picture
    // gfxInitDefault();
    // task-5.15: the new format shows with the drawn picture
    // - drawn into the back buffers, then presented
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    u16 width = 0, height = 0;
    u8 *top = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &width, &height);
    memset(top, 0, (u32)width * height * HALT_BYTES_PER_PIXEL);
    GSPGPU_FlushDataCache(top, (u32)width * height * HALT_BYTES_PER_PIXEL);
    gfxScreenSwapBuffers(GFX_TOP, false);

    u8 *bottom = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    memset(bottom, 0, (u32)BOTTOM_WIDTH * BOTTOM_HEIGHT * HALT_BYTES_PER_PIXEL);
    for (unsigned int row = 0; row < sizeof(lines) / sizeof(lines[0]); ++row)
        DrawText(bottom, (int)row, lines[row]);
    GSPGPU_FlushDataCache(bottom, (u32)BOTTOM_WIDTH * BOTTOM_HEIGHT * HALT_BYTES_PER_PIXEL);
    gfxScreenSwapBuffers(GFX_BOTTOM, false);

    PortDiagEvent("memory grant halt", "waiting for a button");
    WaitForButton();
    PortDiagEvent("memory grant halt", "button pressed");
    gfxExit();
}
