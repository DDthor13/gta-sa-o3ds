// Pre-RenderWare top-screen error card renderer for fatal boot failures:
// - fallback only for low-memory grant halt and missing data directory
// - draws an SA-styled dark framed card on GFX_TOP (400x240 BGR8)

#include "early_screen_3ds.h"

#include <3ds.h>

#include <string.h>

extern "C" {
extern const u8 default_font_bin[];
}

namespace {

const int TOP_W = 400;
const int TOP_H = 240;
const int BPP = 3;

void PlotRgb(u8 *frame, int x, int y, u8 r, u8 g, u8 b)
{
    if (x < 0 || x >= TOP_W || y < 0 || y >= TOP_H)
        return;
    // Column-major, origin bottom-left, BGR8
    u8 *p = frame + (x * TOP_H + (TOP_H - 1 - y)) * BPP;
    p[0] = b;
    p[1] = g;
    p[2] = r;
}

void FillRect(u8 *frame, int x0, int y0, int x1, int y1, u8 r, u8 g, u8 b)
{
    for (int x = x0; x < x1; x++)
        for (int y = y0; y < y1; y++)
            PlotRgb(frame, x, y, r, g, b);
}

void DrawGlyphs(u8 *frame, int x0, int y0, int scaleX, int scaleY, int maxRight, const char *text, u8 r, u8 g, u8 b)
{
    if (!text || scaleX <= 0 || scaleY <= 0)
        return;
    const int stepX = 8 * scaleX;
    for (int col = 0; text[col] && x0 + col * stepX + stepX <= maxRight; col++) {
        const u8 *glyph = default_font_bin + 8 * (u8)text[col];
        for (int gy = 0; gy < 8; gy++) {
            u8 bits = glyph[gy];
            for (int gx = 0; gx < 8; gx++) {
                if (!(bits & (0x80 >> gx)))
                    continue;
                for (int sx = 0; sx < scaleX; sx++) {
                    for (int sy = 0; sy < scaleY; sy++)
                        PlotRgb(frame, x0 + col * stepX + gx * scaleX + sx, y0 + gy * scaleY + sy, r, g, b);
                }
            }
        }
    }
}

struct EarlyAptState {
    bool needsRedraw;
};

void EarlyAptHook(APT_HookType type, void *param)
{
    EarlyAptState *state = (EarlyAptState *)param;
    if (!state)
        return;
    if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP)
        __atomic_store_n(&state->needsRedraw, true, __ATOMIC_RELEASE);
}

int WrapTextLines(const char *text, int maxChars, char outLines[][64], int maxLines)
{
    if (!text || maxChars <= 0 || maxLines <= 0)
        return 0;
    int count = 0;
    const char *p = text;
    while (*p && count < maxLines) {
        int len = (int)strlen(p);
        int take = len <= maxChars ? len : maxChars;
        if (len > maxChars) {
            int lastSpace = -1;
            for (int i = 0; i <= maxChars; i++) {
                if (p[i] == ' ')
                    lastSpace = i;
            }
            if (lastSpace > 0)
                take = lastSpace;
        }
        int copyLen = take < 63 ? take : 63;
        memcpy(outLines[count], p, (size_t)copyLen);
        outLines[count][copyLen] = '\0';
        while (copyLen > 0 && outLines[count][copyLen - 1] == ' ')
            outLines[count][--copyLen] = '\0';
        if (copyLen > 0)
            count++;
        p += take;
        while (*p == ' ')
            p++;
    }
    return count;
}

void DrawCard(u8 *frame, const char *title, const char *const *lines, int lineCount, const char *prompt)
{
    // Vertical charcoal gradient backdrop
    for (int y = 0; y < TOP_H; y++) {
        u8 r = (u8)(22 - (14 * y) / TOP_H);
        u8 g = (u8)(27 - (17 * y) / TOP_H);
        u8 b = (u8)(36 - (22 * y) / TOP_H);
        for (int x = 0; x < TOP_W; x++)
            PlotRgb(frame, x, y, r, g, b);
    }

    const int cardLeft = 20;
    const int cardTop = 18;
    const int cardRight = 380;
    const int cardBottom = 222;
    const int innerLeft = 36;
    const int innerRight = 364;
    const int headerBottom = 54;
    const int maxChars = (innerRight - innerLeft) / 8;

    // Outer black border + SA light-blue trim + dark interior
    FillRect(frame, cardLeft - 2, cardTop - 2, cardRight + 2, cardBottom + 2, 0, 0, 0);
    FillRect(frame, cardLeft, cardTop, cardRight, cardBottom, 172, 203, 241);
    FillRect(frame, cardLeft + 1, cardTop + 1, cardRight - 1, cardBottom - 1, 12, 14, 18);
    // Header accent strip + divider
    FillRect(frame, cardLeft + 1, cardTop + 1, cardRight - 1, headerBottom, 20, 27, 38);
    FillRect(frame, innerLeft, headerBottom, innerRight, headerBottom + 1, 172, 203, 241);

    if (title && title[0]) {
        const int contentW = innerRight - innerLeft;
        const int titleChars = (int)strlen(title);
        const int scale = titleChars * 16 <= contentW ? 2 : 1;
        const int titleY = scale == 2 ? 29 : 33;
        DrawGlyphs(frame, innerLeft, titleY, scale, scale, innerRight, title, 172, 203, 241);
    }

    // Wrap prompts beforehand so long messages reserve room without clipping past innerRight.
    char promptLines[3][64];
    int promptCount = (prompt && prompt[0]) ? WrapTextLines(prompt, maxChars, promptLines, 3) : 0;
    int bodyYMax = cardBottom - 10;
    int dividerY = 0;
    int promptStartY = 0;
    if (promptCount > 0) {
        const int promptBlockH = promptCount * 12 - 4;
        const int bottomPad = promptCount >= 3 ? 8 : (promptCount == 2 ? 10 : 11);
        promptStartY = cardBottom - bottomPad - promptBlockH;
        dividerY = promptCount == 1 ? 192 : promptStartY - 8;
        bodyYMax = dividerY - 4;
    }

    int y = 66;
    for (int i = 0; i < lineCount && y + 8 <= bodyYMax; i++) {
        if (!lines[i] || !lines[i][0]) {
            y += 8;
            continue;
        }
        char wrapped[8][64];
        int wrappedCount = WrapTextLines(lines[i], maxChars, wrapped, 8);
        if (wrappedCount <= 0)
            continue;
        if (y + wrappedCount * 12 - 4 > bodyYMax)
            break;
        for (int k = 0; k < wrappedCount; k++) {
            DrawGlyphs(frame, innerLeft, y, 1, 1, innerRight, wrapped[k], 240, 242, 245);
            y += 12;
        }
    }

    if (promptCount > 0) {
        FillRect(frame, innerLeft, dividerY, innerRight, dividerY + 1, 110, 134, 164);
        for (int k = 0; k < promptCount; k++) {
            int textW = (int)strlen(promptLines[k]) * 8;
            int px = (TOP_W - textW) / 2;
            if (px < innerLeft)
                px = innerLeft;
            DrawGlyphs(frame, px, promptStartY + k * 12, 1, 1, innerRight, promptLines[k], 226, 192, 99);
        }
    }
}

void PresentTop(const char *title, const char *const *lines, int lineCount, const char *prompt)
{
    if (!gspHasGpuRight())
        return;
    u16 w = 0, h = 0;
    u8 *frame = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!frame || w != TOP_H || h != TOP_W)
        return;
    DrawCard(frame, title, lines, lineCount, prompt);
    GSPGPU_FlushDataCache(frame, (u32)TOP_W * TOP_H * BPP);
    gfxScreenSwapBuffers(GFX_TOP, false);
}

void ClearBottomBuffers()
{
#ifndef GTASA_3DS_DIAGNOSTICS_SCREEN
    if (!gspHasGpuRight())
        return;
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    for (int i = 0; i < 2; i++) {
        u16 w = 0, h = 0;
        u8 *frame = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
        if (frame && w > 0 && h > 0) {
            u32 bytes = (u32)w * (u32)h * gspGetBytesPerPixel(gfxGetScreenFormat(GFX_BOTTOM));
            memset(frame, 0, bytes);
            GSPGPU_FlushDataCache(frame, bytes);
        }
        gfxScreenSwapBuffers(GFX_BOTTOM, false);
        if (i == 0)
            gspWaitForVBlank();
    }
#endif
}

void PresentAll(const char *title, const char *const *lines, int lineCount, const char *prompt)
{
    if (!gspHasGpuRight())
        return;
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    PresentTop(title, lines, lineCount, prompt);
    gspWaitForVBlank();
    PresentTop(title, lines, lineCount, prompt);
    ClearBottomBuffers();
}

}  // namespace

void PortEarlyErrorScreen(const char *title, const char *const *lines, int lineCount,
                          const char *prompt, uint64_t timeoutMs)
{
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();

    EarlyAptState aptState = {false};
    aptHookCookie cookie;
    aptHook(&cookie, EarlyAptHook, &aptState);

    PresentAll(title, lines, lineCount, prompt);

    // Release launch button first, then wait for press or timeout
    while (aptMainLoop()) {
        if (__atomic_exchange_n(&aptState.needsRedraw, false, __ATOMIC_ACQ_REL))
            PresentAll(title, lines, lineCount, prompt);
        hidScanInput();
        if (!hidKeysHeld())
            break;
        gspWaitForVBlank();
    }

    u64 start = osGetTime();
    while (aptMainLoop()) {
        if (__atomic_exchange_n(&aptState.needsRedraw, false, __ATOMIC_ACQ_REL))
            PresentAll(title, lines, lineCount, prompt);
        hidScanInput();
        if (hidKeysDown())
            break;
        if (timeoutMs && osGetTime() - start >= timeoutMs)
            break;
        gspWaitForVBlank();
    }

    aptUnhook(&cookie);
}
