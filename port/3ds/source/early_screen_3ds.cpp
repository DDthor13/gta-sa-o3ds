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

void DrawGlyphs(u8 *frame, int x0, int y0, int scaleY, const char *text, u8 r, u8 g, u8 b)
{
    if (!text)
        return;
    for (int col = 0; text[col] && x0 + col * 8 + 8 <= TOP_W - 28; col++) {
        const u8 *glyph = default_font_bin + 8 * (u8)text[col];
        for (int gy = 0; gy < 8; gy++) {
            u8 bits = glyph[gy];
            for (int gx = 0; gx < 8; gx++) {
                if (!(bits & (0x80 >> gx)))
                    continue;
                for (int sy = 0; sy < scaleY; sy++)
                    PlotRgb(frame, x0 + col * 8 + gx, y0 + gy * scaleY + sy, r, g, b);
            }
        }
    }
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

    // Outer black border + SA light-blue trim + dark interior
    FillRect(frame, 22, 16, 378, 224, 0, 0, 0);
    FillRect(frame, 24, 18, 376, 222, 172, 203, 241);
    FillRect(frame, 25, 19, 375, 221, 12, 14, 18);
    // Header accent strip + divider
    FillRect(frame, 25, 19, 375, 50, 20, 27, 38);
    FillRect(frame, 36, 50, 364, 51, 172, 203, 241);

    if (title && title[0])
        DrawGlyphs(frame, 38, 27, 2, title, 172, 203, 241);

    int y = 62;
    for (int i = 0; i < lineCount && y < 188; i++) {
        if (!lines[i] || !lines[i][0]) {
            y += 8;
            continue;
        }
        DrawGlyphs(frame, 38, y, 1, lines[i], 232, 236, 242);
        y += 12;
    }

    if (prompt && prompt[0]) {
        FillRect(frame, 36, 194, 364, 195, 110, 134, 164);
        int textW = (int)strlen(prompt) * 8;
        int px = (TOP_W - textW) / 2;
        if (px < 36)
            px = 36;
        DrawGlyphs(frame, px, 202, 1, prompt, 172, 203, 241);
    }
}

void PresentTop(const char *title, const char *const *lines, int lineCount, const char *prompt)
{
    u16 w = 0, h = 0;
    u8 *frame = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!frame || w != TOP_H || h != TOP_W)
        return;
    DrawCard(frame, title, lines, lineCount, prompt);
    GSPGPU_FlushDataCache(frame, (u32)TOP_W * TOP_H * BPP);
    gfxScreenSwapBuffers(GFX_TOP, false);
}

}  // namespace

void PortEarlyErrorScreen(const char *title, const char *const *lines, int lineCount,
                          const char *prompt, uint64_t timeoutMs)
{
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    PresentTop(title, lines, lineCount, prompt);
    PresentTop(title, lines, lineCount, prompt);

    // Release launch button first, then wait for press or timeout
    do {
        hidScanInput();
        gspWaitForVBlank();
    } while (aptMainLoop() && hidKeysHeld());

    u64 start = osGetTime();
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown())
            break;
        if (timeoutMs && osGetTime() - start >= timeoutMs)
            break;
        gspWaitForVBlank();
    }
}
