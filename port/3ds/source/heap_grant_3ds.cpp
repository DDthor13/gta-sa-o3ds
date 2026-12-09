#include <3ds.h>
#include <3ds/allocator/mappable.h>

#include <stdio.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "heap_split_3ds.h"

extern "C" {
extern char *fake_heap_start;
extern char *fake_heap_end;
extern u32 __ctru_heap;
extern u32 __ctru_heap_size;
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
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

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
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
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}
#endif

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

bool PortHeapGrantReport()
{
    char detail[240];
    snprintf(detail, sizeof(detail),
             "limit=%lu KiB used=%lu KiB granted=%lu KiB memtype=%lu region=%lu KiB mode=%s required=%lu KiB "
             "heap=%lu KiB linear=%lu KiB forced=%lu KiB",
             Kib(grant.limit), Kib(grant.current), Kib(grant.granted), (unsigned long)osGetApplicationMemType(),
             Kib(osGetMemRegionSize(MEMREGION_APPLICATION)), PortHeapModeName(grant.split.mode),
             Kib(grant.split.required), Kib(__ctru_heap_size), Kib(__ctru_linear_heap_size), Kib(grant.forced));
    PortDiagEvent("memory grant", detail);

    char line[128];
    snprintf(line, sizeof(line), "grant %lu of %lu KiB (%s)\nheap %lu KiB, linear %lu KiB\nmemtype %lu, region %lu KiB",
             Kib(grant.granted), Kib(grant.limit), PortHeapModeName(grant.split.mode), Kib(__ctru_heap_size),
             Kib(__ctru_linear_heap_size), (unsigned long)osGetApplicationMemType(),
             Kib(osGetMemRegionSize(MEMREGION_APPLICATION)));
    PortDiagScreenGrant(line);
    return grant.split.mode == PORT_HEAP_FULL || grant.split.mode == PORT_HEAP_REDUCED;
}

void PortHeapGrantHalt()
{
#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
    consoleClear();
    iprintf("Not enough memory to start.\n\n");
    iprintf("granted:  %lu KiB\n", Kib(grant.granted));
    iprintf("required: %lu KiB\n\n", Kib(grant.split.required));
    iprintf("Launch the installed title.\n");
    iprintf("The .3dsx start has too little\nmemory.\n\n");
    iprintf("Press any button to exit.\n");
    gfxFlushBuffers();
    gfxSwapBuffers();
    PortDiagEvent("memory grant halt", "waiting for a button");
    WaitForButton();
    PortDiagEvent("memory grant halt", "button pressed");
    gfxExit();
#else
    PortDiagEvent("memory grant halt", "no screen in this build");
#endif
}
