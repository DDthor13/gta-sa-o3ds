#include "gamma_3ds.h"

#include <3ds.h>
#include <stdio.h>

#include "diagnostics_3ds.h"
#include "gamma_table_3ds.h"
#include "suspend_3ds.h"

namespace {

// Hardware GSP gamma table register offsets for the top screen:
// - index selects one of 256 entries
// - element holds its red, green and blue
const u32 TABLE_INDEX = 0x400480;
const u32 TABLE_ELEMENT = 0x400484;
const u32 COLOUR_BITS = 0x00FFFFFF;
const int ENTRIES = 256;

u32 foundTable[ENTRIES];
u32 ownTable[ENTRIES];
bool started;
bool hookRegistered;
bool haveFound;
bool wanted;
bool loaded;
bool reloadPending;
float wantedExponent;
aptHookCookie hookCookie;

// The index is set for every entry
// - no reliance on the register's own step
Result SelectEntry(int index)
{
    u32 at = (u32)index;
    return GSPGPU_WriteHWRegs(TABLE_INDEX, &at, 4);
}

Result ReadTable(u32 *table)
{
    for (int i = 0; i < ENTRIES; i++) {
        Result result = SelectEntry(i);
        if (R_SUCCEEDED(result))
            result = GSPGPU_ReadHWRegs(TABLE_ELEMENT, &table[i], 4);
        if (R_FAILED(result))
            return result;
    }
    return 0;
}

Result WriteTable(const u32 *table)
{
    for (int i = 0; i < ENTRIES; i++) {
        Result result = SelectEntry(i);
        if (R_SUCCEEDED(result))
            result = GSPGPU_WriteHWRegs(TABLE_ELEMENT, &table[i], 4);
        if (R_FAILED(result))
            return result;
    }
    return 0;
}

// Entries the controller holds as written
int CountHeld(const u32 *table)
{
    u32 held[ENTRIES];
    if (R_FAILED(ReadTable(held)))
        return 0;
    int same = 0;
    for (int i = 0; i < ENTRIES; i++)
        if ((held[i] & COLOUR_BITS) == (table[i] & COLOUR_BITS))
            same++;
    return same;
}

void Load(bool verifyHeld)
{
    if (!started || !haveFound || !wanted)
        return;
    if (!gspHasGpuRight()) {
        reloadPending = true;
        return;
    }
    // Through the found table: a set filter stays
    for (int i = 0; i < ENTRIES; i++)
        ownTable[i] = foundTable[PortGammaEntry(i, wantedExponent)];
    Result result = WriteTable(ownTable);
    loaded = R_SUCCEEDED(result);
    if (loaded)
        reloadPending = false;
    if (!verifyHeld)
        return;
    char detail[96];
    snprintf(detail, sizeof(detail), "exponent=%.3f result=%08lx held=%d/%d", wantedExponent, (unsigned long)result,
             loaded ? CountHeld(ownTable) : 0, ENTRIES);
    PortDiagReport("gamma", detail);
}

void Restore()
{
    if (!started || !haveFound || !loaded)
        return;
    if (!gspHasGpuRight())
        return;
    WriteTable(foundTable);
    loaded = false;
}

// Other software sees the table it left
void Hook(APT_HookType type, void *)
{
    switch (type) {
    case APTHOOK_ONSUSPEND:
    case APTHOOK_ONSLEEP:
        if (loaded) {
            Restore();
            reloadPending = true;
        }
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        // Avoid GSP IPC inside the hook until aptMainLoop completes restore.
        if (started && haveFound && wanted && !loaded)
            reloadPending = true;
        break;
    case APTHOOK_ONEXIT:
        reloadPending = false;
        Restore();
        break;
    default:
        break;
    }
}

}  // namespace

void PortGammaRegisterHook()
{
    if (hookRegistered)
        return;
    aptHook(&hookCookie, Hook, NULL);
    hookRegistered = true;
}

void PortGammaStart()
{
    PortGammaRegisterHook();
    if (started)
        return;
    started = true;
    reloadPending = false;
    Result result = ReadTable(foundTable);
    haveFound = R_SUCCEEDED(result);
    if (!haveFound) {
        char detail[48];
        snprintf(detail, sizeof(detail), "table read result=%08lx", (unsigned long)result);
        PortDiagReport("gamma", detail);
    }
    Load(true);
}

void PortGammaStop()
{
    if (started) {
        Restore();
        started = false;
        haveFound = false;
    }
    reloadPending = false;
    if (hookRegistered) {
        aptUnhook(&hookCookie);
        hookRegistered = false;
    }
}

void PortGammaOnResumeFrame()
{
    if (!reloadPending)
        return;
    reloadPending = false;
    Load(false);
}

void PortGammaSet(float gamma, bool apply)
{
    float exponent = PortGammaExponent(gamma);
    // As on the PC: an equal value loads once
    if (wanted && loaded && exponent == wantedExponent && !apply)
        return;
    wanted = true;
    wantedExponent = exponent;
    if (PortSuspendActive() || !gspHasGpuRight()) {
        reloadPending = true;
        return;
    }
    Load(true);
}
