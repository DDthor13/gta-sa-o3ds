#include "gamma_3ds.h"

#include <3ds.h>
#include <stdio.h>

#include "diagnostics_3ds.h"
#include "gamma_table_3ds.h"
#include "suspend_3ds.h"

namespace {

// Hardware GSP gamma table register offsets for top (PDC0) and bottom (PDC1):
// - index selects one of 256 entries
// - element holds its 24-bit colour value
const u32 TOP_TABLE_INDEX = 0x400480;
const u32 TOP_TABLE_ELEMENT = 0x400484;
const u32 BOTTOM_TABLE_INDEX = 0x400580;
const u32 BOTTOM_TABLE_ELEMENT = 0x400584;
const u32 COLOUR_BITS = 0x00FFFFFF;
const int ENTRIES = 256;
const int LCD_REOPEN_MAX_ATTEMPTS = 8;

u32 foundTable[ENTRIES];
u32 ownTable[ENTRIES];
u32 bottomFoundTable[ENTRIES];
u32 bottomOwnTable[ENTRIES];
bool started;
bool hookRegistered;
bool haveFound;
bool wanted;
bool loaded;
bool reloadPending;
float wantedExponent;
bool bottomHaveFound;
bool bottomWanted;
bool bottomLutLoaded;
bool bottomSynced;
bool bottomReloadPending;
bool bottomForceReload;
int bottomWantedLevel = PORT_BOTTOM_BRIGHTNESS_DEFAULT;
bool lcdInitialized;
bool lcdHaveSaved;
bool lcdReopenPending;
int lcdReopenAttempts;
bool bottomBacklightModified;
u32 savedBottomBacklight;
aptHookCookie hookCookie;

// Write the LUT index register before each element read or write.
Result SelectEntry(u32 indexReg, int index)
{
    u32 at = (u32)index;
    return GSPGPU_WriteHWRegs(indexReg, &at, 4);
}

Result ReadTable(u32 indexReg, u32 elementReg, u32 *table)
{
    for (int i = 0; i < ENTRIES; i++) {
        Result result = SelectEntry(indexReg, i);
        if (R_SUCCEEDED(result))
            result = GSPGPU_ReadHWRegs(elementReg, &table[i], 4);
        if (R_FAILED(result))
            return result;
    }
    return 0;
}

Result WriteTable(u32 indexReg, u32 elementReg, const u32 *table)
{
    for (int i = 0; i < ENTRIES; i++) {
        Result result = SelectEntry(indexReg, i);
        if (R_SUCCEEDED(result))
            result = GSPGPU_WriteHWRegs(elementReg, &table[i], 4);
        if (R_FAILED(result))
            return result;
    }
    return 0;
}

// Count LUT entries whose 24-bit colours match the written table.
int CountHeld(u32 indexReg, u32 elementReg, const u32 *table)
{
    u32 held[ENTRIES];
    if (R_FAILED(ReadTable(indexReg, elementReg, held)))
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
    // Index through the initial table so external colour filters remain intact.
    for (int i = 0; i < ENTRIES; i++)
        ownTable[i] = foundTable[PortGammaEntry(i, wantedExponent)];
    Result result = WriteTable(TOP_TABLE_INDEX, TOP_TABLE_ELEMENT, ownTable);
    loaded = R_SUCCEEDED(result);
    if (loaded)
        reloadPending = false;
#ifdef GTASA_3DS_RUN_REPORTS
    if (!verifyHeld)
        return;
    char detail[96];
    snprintf(detail, sizeof(detail), "exponent=%.3f result=%08lx held=%d/%d", wantedExponent, (unsigned long)result,
             loaded ? CountHeld(TOP_TABLE_INDEX, TOP_TABLE_ELEMENT, ownTable) : 0, ENTRIES);
    PortDiagReport("gamma", detail);
#else
    (void)verifyHeld;
#endif
}

void Restore()
{
    if (!started || !haveFound || !loaded)
        return;
    if (!gspHasGpuRight())
        return;
    WriteTable(TOP_TABLE_INDEX, TOP_TABLE_ELEMENT, foundTable);
    loaded = false;
}

// Reopen gsp::Lcd across a few frames after wakeup to tolerate transient brightness readback failures.
bool TryReopenLcd()
{
    if (!started || !lcdReopenPending || lcdInitialized)
        return false;
    if (R_SUCCEEDED(gspLcdInit())) {
        u32 current = 0;
        if (R_SUCCEEDED(GSPLCD_GetBrightness(GSPLCD_SCREEN_BOTTOM, &current)) && current > 0) {
            lcdInitialized = true;
            lcdHaveSaved = true;
            savedBottomBacklight = current;
            lcdReopenPending = false;
            lcdReopenAttempts = 0;
            return true;
        }
        gspLcdExit();
    }
    lcdHaveSaved = false;
    savedBottomBacklight = 0;
    if (++lcdReopenAttempts >= LCD_REOPEN_MAX_ATTEMPTS)
        lcdReopenPending = false;
    return false;
}

// Refresh the unmodified bottom LCD backlight reading before dimming from stock brightness.
void RefreshSavedBottomBacklight()
{
    if (!lcdInitialized || bottomBacklightModified)
        return;
    u32 current = 0;
    Result result = GSPLCD_GetBrightness(GSPLCD_SCREEN_BOTTOM, &current);
    if (R_SUCCEEDED(result) && current > 0) {
        savedBottomBacklight = current;
        lcdHaveSaved = true;
    }
}

void LoadBottom(bool verifyHeld, bool forceReload)
{
    if (!started || !bottomWanted)
        return;

    const bool stockLevel = (bottomWantedLevel >= PORT_BOTTOM_BRIGHTNESS_MAX);
    bool lutReady = true;
    bool lutWritten = false;
    Result lutResult = 0;

    if (bottomHaveFound && (!stockLevel || bottomLutLoaded || forceReload)) {
        if (!gspHasGpuRight()) {
            bottomReloadPending = true;
            if (forceReload)
                bottomForceReload = true;
            lutReady = false;
        } else {
            for (int i = 0; i < ENTRIES; i++)
                bottomOwnTable[i] = PortBottomGammaColor(bottomFoundTable[i], bottomWantedLevel);
            lutResult = WriteTable(BOTTOM_TABLE_INDEX, BOTTOM_TABLE_ELEMENT, bottomOwnTable);
            if (R_SUCCEEDED(lutResult)) {
                bottomLutLoaded = !stockLevel;
                lutWritten = true;
            } else {
                lutReady = false;
            }
        }
    }

    bool lcdReady = true;
    bool lcdTouched = false;
    Result lcdResult = 0;
    u32 appliedBacklight = savedBottomBacklight;

    // Touch physical bottom backlight only when dimming below stock or restoring saved brightness.
    if (lcdInitialized) {
        if (stockLevel) {
            if (bottomBacklightModified && lcdHaveSaved) {
                lcdResult = GSPLCD_SetBrightnessRaw(GSPLCD_SCREEN_BOTTOM, savedBottomBacklight);
                lcdTouched = true;
                if (R_SUCCEEDED(lcdResult)) {
                    bottomBacklightModified = false;
                    appliedBacklight = savedBottomBacklight;
                } else {
                    lcdReady = false;
                }
            }
        } else {
            if (!bottomBacklightModified)
                RefreshSavedBottomBacklight();
            if (lcdHaveSaved) {
                u32 target = PortBottomBacklightTarget(savedBottomBacklight, bottomWantedLevel);
                lcdResult = GSPLCD_SetBrightnessRaw(GSPLCD_SCREEN_BOTTOM, target);
                lcdTouched = true;
                if (R_SUCCEEDED(lcdResult)) {
                    bottomBacklightModified = true;
                    appliedBacklight = target;
                } else {
                    lcdReady = false;
                }
            }
        }
    }

    bottomSynced = lutReady && lcdReady;
    if (bottomSynced) {
        bottomReloadPending = false;
        bottomForceReload = false;
    }

#ifdef GTASA_3DS_RUN_REPORTS
    if (!verifyHeld || (!lutWritten && !lcdTouched))
        return;
    char detail[128];
    snprintf(detail, sizeof(detail), "level=%d lut=%08lx held=%d/%d lcd=%08lx bl=%lu/%lu", bottomWantedLevel,
             (unsigned long)lutResult,
             lutWritten ? CountHeld(BOTTOM_TABLE_INDEX, BOTTOM_TABLE_ELEMENT, bottomOwnTable) : 0, ENTRIES,
             (unsigned long)lcdResult, (unsigned long)appliedBacklight, (unsigned long)savedBottomBacklight);
    PortDiagReport("bottom_brightness", detail);
#else
    (void)verifyHeld;
#endif
}

void RestoreBottom()
{
    if (!started)
        return;
    if (bottomHaveFound && bottomLutLoaded && gspHasGpuRight()) {
        WriteTable(BOTTOM_TABLE_INDEX, BOTTOM_TABLE_ELEMENT, bottomFoundTable);
        bottomLutLoaded = false;
    }
    if (lcdInitialized && lcdHaveSaved && bottomBacklightModified) {
        GSPLCD_SetBrightnessRaw(GSPLCD_SCREEN_BOTTOM, savedBottomBacklight);
        bottomBacklightModified = false;
    }
    bottomSynced = false;
}

// Restore initial hardware LUTs and backlight before yielding to system software.
void Hook(APT_HookType type, void *)
{
    switch (type) {
    case APTHOOK_ONSUSPEND:
    case APTHOOK_ONSLEEP:
        PortGammaSuspend();
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        // Avoid GSP IPC inside the hook until aptMainLoop completes restore.
        if (started && haveFound && wanted && !loaded)
            reloadPending = true;
        if (started && bottomWanted && bottomWantedLevel < PORT_BOTTOM_BRIGHTNESS_MAX && !bottomSynced)
            bottomReloadPending = true;
        break;
    case APTHOOK_ONEXIT:
        reloadPending = false;
        bottomReloadPending = false;
        bottomForceReload = false;
        lcdReopenPending = false;
        lcdReopenAttempts = 0;
        Restore();
        RestoreBottom();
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
    bottomReloadPending = false;
    bottomLutLoaded = false;
    bottomBacklightModified = false;
    bottomSynced = false;

    Result result = ReadTable(TOP_TABLE_INDEX, TOP_TABLE_ELEMENT, foundTable);
    haveFound = R_SUCCEEDED(result);
    if (!haveFound) {
        char detail[48];
        snprintf(detail, sizeof(detail), "table read result=%08lx", (unsigned long)result);
        PortDiagEvent("gamma", detail);
    }

    Result bottomResult = ReadTable(BOTTOM_TABLE_INDEX, BOTTOM_TABLE_ELEMENT, bottomFoundTable);
    bottomHaveFound = R_SUCCEEDED(bottomResult);
    if (!bottomHaveFound) {
        char detail[56];
        snprintf(detail, sizeof(detail), "bottom table read result=%08lx", (unsigned long)bottomResult);
        PortDiagEvent("bottom_brightness", detail);
    }

    lcdInitialized = false;
    lcdHaveSaved = false;
    lcdReopenPending = false;
    lcdReopenAttempts = 0;
    savedBottomBacklight = 0;
    Result lcdResult = gspLcdInit();
    if (R_SUCCEEDED(lcdResult)) {
        u32 current = 0;
        Result getResult = GSPLCD_GetBrightness(GSPLCD_SCREEN_BOTTOM, &current);
        if (R_SUCCEEDED(getResult) && current > 0) {
            lcdInitialized = true;
            lcdHaveSaved = true;
            savedBottomBacklight = current;
        } else {
            // Release the unused gsp::Lcd handle when hardware brightness readback is unavailable.
            gspLcdExit();
            char detail[64];
            snprintf(detail, sizeof(detail), "lcd get result=%08lx value=%lu", (unsigned long)getResult,
                     (unsigned long)current);
            PortDiagEvent("bottom_brightness", detail);
        }
    } else {
        char detail[48];
        snprintf(detail, sizeof(detail), "lcd init result=%08lx", (unsigned long)lcdResult);
        PortDiagEvent("bottom_brightness", detail);
    }

    Load(true);
    const bool forceBottom = bottomForceReload;
    bottomForceReload = false;
    LoadBottom(true, forceBottom);
}

void PortGammaStop()
{
    if (started) {
        Restore();
        RestoreBottom();
        if (lcdInitialized) {
            gspLcdExit();
            lcdInitialized = false;
        }
        lcdHaveSaved = false;
        lcdReopenPending = false;
        lcdReopenAttempts = 0;
        savedBottomBacklight = 0;
        started = false;
        haveFound = false;
        bottomHaveFound = false;
        bottomLutLoaded = false;
        bottomBacklightModified = false;
        bottomSynced = false;
    }
    reloadPending = false;
    bottomReloadPending = false;
    bottomForceReload = false;
    if (hookRegistered) {
        aptUnhook(&hookCookie);
        hookRegistered = false;
    }
}

void PortGammaSuspend()
{
    if (!started)
        return;
    if (loaded) {
        Restore();
        reloadPending = true;
    }
    if (bottomLutLoaded || bottomBacklightModified) {
        RestoreBottom();
        bottomReloadPending = true;
    }
    if (lcdInitialized) {
        // Release gsp::Lcd across HOME Menu so system brightness never contends.
        gspLcdExit();
        lcdInitialized = false;
        lcdHaveSaved = false;
        savedBottomBacklight = 0;
        lcdReopenPending = true;
        lcdReopenAttempts = 0;
    } else if (lcdReopenPending) {
        lcdHaveSaved = false;
        savedBottomBacklight = 0;
        lcdReopenAttempts = 0;
    }
}

void PortGammaOnResumeFrame()
{
    if (!started || PortSuspendActive())
        return;
    if (lcdReopenPending && !lcdInitialized) {
        if (TryReopenLcd() && bottomWanted && bottomWantedLevel < PORT_BOTTOM_BRIGHTNESS_MAX)
            bottomReloadPending = true;
    }
    if (reloadPending) {
        reloadPending = false;
        Load(false);
    }
    if (bottomReloadPending) {
        const bool forceBottom = bottomForceReload;
        bottomReloadPending = false;
        bottomForceReload = false;
        LoadBottom(false, forceBottom);
        if (lcdReopenPending && bottomWanted && bottomWantedLevel < PORT_BOTTOM_BRIGHTNESS_MAX)
            bottomReloadPending = true;
    }
}

void PortGammaSet(float gamma, bool apply)
{
    if (started && lcdReopenPending && !lcdInitialized && !PortSuspendActive()) {
        if (TryReopenLcd() && bottomWanted && bottomWantedLevel < PORT_BOTTOM_BRIGHTNESS_MAX) {
            const bool forceBottom = bottomForceReload;
            bottomReloadPending = false;
            bottomForceReload = false;
            LoadBottom(false, forceBottom);
        }
    }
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

extern "C" void PortBottomBrightnessSet(int level, bool apply)
{
    const int clamped = PortBottomBrightnessClamp(level);
    if (bottomWanted && bottomSynced && clamped == bottomWantedLevel && !apply)
        return;
    bottomWanted = true;
    bottomWantedLevel = clamped;
    bottomSynced = false;
    if (!started) {
        if (apply)
            bottomForceReload = true;
        return;
    }
    if (PortSuspendActive() || !gspHasGpuRight()) {
        bottomReloadPending = true;
        if (apply)
            bottomForceReload = true;
        return;
    }
    if (lcdReopenPending && !lcdInitialized)
        TryReopenLcd();
    LoadBottom(true, apply);
}

extern "C" int PortBottomBrightnessGet(void) { return bottomWantedLevel; }
