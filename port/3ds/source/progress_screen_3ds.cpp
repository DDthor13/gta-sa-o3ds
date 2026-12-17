// Top-screen progress bar and modal notice UI renderer:
// - renders on GFX_TOP (400x240) via RenderWare, CSprite2d and CFont
// - streams at most one 512x512 splash from loadscs.txd
// - zero dependency on diagnostics_screen_3ds and never touches GFX_BOTTOM

#include <3ds.h>

#include <rwcore.h>

#include <stdio.h>
#include <string.h>

#include "progress_screen_3ds.h"
#include "repeatable_3ds.h"
#include "suspend_3ds.h"
#include "texcache_3ds.h"
#include "ui_typography_3ds.h"

#include "FrontEnd/hud_colour.h"
#include "Maths/Rect.h"
#include "Renderer/color.h"
#include "Renderer/font.h"
#include "Renderer/sprite2d.h"
#include "RwStuff/handy.h"
#include "RwStuff/setup.h"
#include "skeleton/skeleton.h"

// Defined in src/Game/RwStuff/TxdLoad.cpp
RwTexture *RwTextureGtaStreamRead(RwStream *stream);

namespace {

const char LOADSCS_PATH[] = "sdmc:/3ds/gtasa/models/txd/loadscs.txd";

const float SCREEN_W = 400.0f;
const float SCREEN_H = 240.0f;

// Progress mode layout: slim top header and bottom telemetry card over bright splash art.
const float HEADER_TOP = 8.0f;
const float HEADER_BOTTOM = 34.0f;
const float HEADER_PAD_X = 14.0f;

const float TELE_LEFT = 12.0f;
const float TELE_TOP = 136.0f;
const float COMPACT_TOP = 186.0f;
const float TELE_RIGHT = 388.0f;
const float TELE_BOTTOM = 232.0f;
const float TELE_INNER_LEFT = 22.0f;
const float TELE_INNER_RIGHT = 378.0f;
const float TELE_CONTENT_W = TELE_INNER_RIGHT - TELE_INNER_LEFT;
const float TELE_COL0_RIGHT = 196.0f;
const float TELE_COL1_LEFT = 210.0f;

// High-contrast palette for crisp edge-free text on dark translucent cards.
const CRGBA COL_TEXT_VALUE(240, 242, 245, 255);
const CRGBA COL_TEXT_LABEL(165, 175, 188, 255);
const CRGBA COL_TEXT_FOOTER(182, 190, 202, 255);
const CRGBA COL_GOLD(226, 192, 99, 255);
const CRGBA COL_BAR_TRACK(20, 24, 32, 255);
const CRGBA COL_BAR_BORDER(74, 90, 107, 255);
const CRGBA COL_BAR_HIGHLIGHT(206, 226, 250, 255);

// Modal notice layout: compact centered card keeping body and countdown prompt clear.
const float NOTICE_LEFT = 28.0f;
const float NOTICE_TOP = 30.0f;
const float NOTICE_RIGHT = 372.0f;
const float NOTICE_BOTTOM = 210.0f;
const float NOTICE_INNER_LEFT = 42.0f;
const float NOTICE_INNER_RIGHT = 358.0f;
const float NOTICE_CONTENT_W = NOTICE_INNER_RIGHT - NOTICE_INNER_LEFT;

// Loading progress throttle and chunk count
const u64 LOAD_DRAW_MS = 120;
const int LOAD_TOTAL_CHUNKS = 136;
const int LOAD_PRE_COL_CHUNKS = 63;
const int LOAD_IPL_END_CHUNKS = 114;

bool screenActive;
CSprite2d splashSprite;
unsigned splashSeedCounter;

// Game-load tracking state
bool loadActive;
int loadChunksDone;
float loadMaxFraction;
u64 loadStartMs;
u64 loadLastDrawMs;
bool loadColCacheSeen;
char loadLastStage[64];

// Sanitize ASCII for CFont (strip trailing spaces, avoid tokens)
void FormatFontString(const char *src, char *dst, size_t cap)
{
    if (!cap)
        return;
    dst[0] = '\0';
    if (!src)
        return;
    size_t len = 0;
    while (src[len] && len + 1 < cap) {
        unsigned char c = (unsigned char)src[len];
        if (c == '~')
            c = '-';
        else if (c < 0x20 || c >= 0x7f)
            c = ' ';
        dst[len++] = (char)c;
    }
    while (len > 0 && dst[len - 1] == ' ')
        len--;
    dst[len] = '\0';
    if (dst[0] == '*')
        dst[0] = ' ';
}

void FormatElapsed(char *out, size_t size, u64 ms)
{
    u64 seconds = ms / 1000;
    if (seconds >= 3600)
        snprintf(out, size, "%lu h %02lu min", (unsigned long)(seconds / 3600),
                 (unsigned long)((seconds / 60) % 60));
    else
        snprintf(out, size, "%lu min %02lu s", (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
}

// Stream exactly one 512x512 loadscN texture from loadscs.txd
RwTexture *LoadSingleSplashTexture()
{
    RwStream *stream = PortTexCacheOpenTxd(LOADSCS_PATH);
    if (!stream)
        return NULL;

    RwTexture *texture = NULL;
    RwUInt32 structSize = 0;
    if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, NULL, NULL) &&
        RwStreamFindChunk(stream, rwID_STRUCT, &structSize, NULL) && structSize >= 4) {
        RwUInt16 header[2] = {0, 0};
        if (RwStreamRead(stream, header, sizeof(header)) == sizeof(header)) {
            if (structSize > sizeof(header))
                RwStreamSkip(stream, structSize - sizeof(header));
            unsigned numTextures = header[0];
            if (numTextures > 0) {
                // Entries 0..3 are vendor logos and 1024x1024 title art
                unsigned firstSplash = numTextures > 4 ? 4 : 0;
                unsigned splashCount = numTextures - firstSplash;
                unsigned pick = 0;
                if (!PortRepeatable() && splashCount > 1)
                    pick = (unsigned)((osGetTime() / 17u + splashSeedCounter++) % splashCount);
                unsigned target = firstSplash + pick;

                bool ok = true;
                for (unsigned i = 0; i < target && ok; i++) {
                    RwUInt32 chunkSize = 0;
                    if (!RwStreamFindChunk(stream, rwID_TEXTURENATIVE, &chunkSize, NULL) ||
                        !RwStreamSkip(stream, chunkSize))
                        ok = false;
                }
                if (ok)
                    texture = RwTextureGtaStreamRead(stream);
            }
        }
    }

    RwStreamClose(stream, NULL);
    if (texture)
        RwTextureSetAddressing(texture, rwTEXTUREADDRESSCLAMP);
    return texture;
}

// Ellipsize single-line GXT text in place to fit within maxWidth pixels.
void EllipsizeToWidth(char *text, size_t cap, float maxWidth)
{
    if (!text || !text[0] || maxWidth <= 0.0f)
        return;
    if (CFont::GetStringWidth(text, true, false) <= maxWidth)
        return;

    size_t len = strlen(text);
    const char ellipsis[] = "...";
    while (len > 0) {
        len--;
        while (len > 0 && text[len - 1] == ' ')
            len--;
        if (len + sizeof(ellipsis) <= cap) {
            memcpy(text + len, ellipsis, sizeof(ellipsis));
            if (CFont::GetStringWidth(text, true, false) <= maxWidth)
                return;
        }
        text[len] = '\0';
    }
    if (cap >= sizeof(ellipsis)) {
        memcpy(text, ellipsis, sizeof(ellipsis));
        if (CFont::GetStringWidth(text, true, false) <= maxWidth)
            return;
    }
    text[0] = '\0';
}

void DrawSplashBackdrop(bool modalMode, bool compactMode)
{
    RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEGOURAUD);
    if (splashSprite.mpTexture) {
        RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
        // Crop vertical UVs slightly for natural 5:3 framing
        splashSprite.Draw(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H), CRGBA(255, 255, 255, 255),
                          0.0f, 0.08f, 1.0f, 0.08f, 0.0f, 0.88f, 1.0f, 0.88f);
        if (modalMode) {
            CSprite2d::DrawRectXLU(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H),
                                   CRGBA(6, 8, 12, 156), CRGBA(6, 8, 12, 156),
                                   CRGBA(6, 8, 12, 118), CRGBA(6, 8, 12, 118));
        } else {
            // Keep upper splash art bright and darken only behind the active bottom card.
            const float splitY = compactMode ? 176.0f : 124.0f;
            CSprite2d::DrawRectXLU(CRect(0.0f, 0.0f, SCREEN_W, splitY),
                                   CRGBA(6, 8, 12, 36), CRGBA(6, 8, 12, 36),
                                   CRGBA(6, 8, 12, 20), CRGBA(6, 8, 12, 20));
            CSprite2d::DrawRectXLU(CRect(0.0f, splitY, SCREEN_W, SCREEN_H),
                                   CRGBA(6, 8, 12, 24), CRGBA(6, 8, 12, 24),
                                   CRGBA(6, 8, 12, 148), CRGBA(6, 8, 12, 148));
        }
    } else {
        // Vertical dark charcoal GTA SA fallback gradient
        CSprite2d::DrawRectXLU(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H),
                               CRGBA(8, 10, 14, 255), CRGBA(8, 10, 14, 255),
                               CRGBA(22, 27, 36, 255), CRGBA(22, 27, 36, 255));
    }
}

void ResetCommonFont(float wrapLeft, float wrapRight, float centreSize, int8 edge = 0)
{
    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetJustify(false);
    CFont::SetSlant(0.0f);
    CFont::SetAlphaFade(255.0f);
    CFont::SetDropShadowPosition(0);
    CFont::SetEdge(edge);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetWrapx(wrapRight);
    CFont::SetRightJustifyWrap(wrapLeft);
    CFont::SetCentreSize(centreSize);
}

// Wrap a single paragraph into measured pixel-width lines before drawing.
int WrapNoticeLines(const char *src, float maxWidth, char outLines[][160], int maxLines)
{
    int count = 0;
    const char *p = src;
    while (*p == ' ')
        p++;
    while (*p && count < maxLines) {
        char line[160];
        char test[160];
        size_t lineLen = 0;
        line[0] = '\0';

        while (*p) {
            const char *wordStart = p;
            while (*p && *p != ' ')
                p++;
            size_t wordLen = (size_t)(p - wordStart);
            if (!wordLen)
                break;

            size_t sep = lineLen > 0 ? 1 : 0;
            if (lineLen + sep + wordLen >= sizeof(test)) {
                if (lineLen > 0) {
                    p = wordStart;
                    break;
                }
                wordLen = sizeof(test) - 1;
                p = wordStart + wordLen;
            }

            if (lineLen > 0)
                memcpy(test, line, lineLen);
            if (sep)
                test[lineLen] = ' ';
            memcpy(test + lineLen + sep, wordStart, wordLen);
            test[lineLen + sep + wordLen] = '\0';

            float measured = CFont::GetStringWidth(test, true, false);
            if (measured <= maxWidth || lineLen == 0) {
                memcpy(line, test, lineLen + sep + wordLen + 1);
                lineLen += sep + wordLen;
                while (*p == ' ')
                    p++;
                if (measured > maxWidth)
                    break;
            } else {
                p = wordStart;
                break;
            }
        }
        if (lineLen > 0) {
            memcpy(outLines[count], line, lineLen + 1);
            count++;
        }
    }
    return count;
}

// Normalize engine loading stage labels into concise, non-redundant top-screen subtitles.
void FormatLoadSubtitle(const char *stage, char *out, size_t cap)
{
    if (!cap)
        return;
    if (!stage || !stage[0] || strcmp(stage, "Loading the Game") == 0 || strcmp(stage, "Starting Game") == 0) {
        snprintf(out, cap, "Loading San Andreas...");
        return;
    }
    if (strncmp(stage, "Preparing Los Santos", 20) == 0) {
        snprintf(out, cap, "Preparing San Andreas...");
        return;
    }
    if (strncmp(stage, "Loading ", 8) == 0 || strncmp(stage, "Initializing ", 13) == 0 ||
        strncmp(stage, "Preparing ", 10) == 0 || strncmp(stage, "Setting up ", 11) == 0 ||
        strncmp(stage, "Scanning ", 9) == 0 || strncmp(stage, "Indexing ", 9) == 0 ||
        strncmp(stage, "Saving ", 7) == 0) {
        snprintf(out, cap, "%s", stage);
        return;
    }
    if (strncmp(stage, "Load ", 5) == 0) {
        snprintf(out, cap, "Loading %s", stage + 5);
        return;
    }
    if (strncmp(stage, "Setup ", 6) == 0) {
        snprintf(out, cap, "Setting up %s", stage + 6);
        return;
    }
    if (strcmp(stage, "Add Particles") == 0) {
        snprintf(out, cap, "Loading particles");
        return;
    }
    if (strcmp(stage, "Ped Init") == 0) {
        snprintf(out, cap, "Initializing pedestrians");
        return;
    }
    if (strcmp(stage, "Start script") == 0) {
        snprintf(out, cap, "Starting game scripts");
        return;
    }
    snprintf(out, cap, "Loading %s", stage);
}

void DrawProgressHeader(const char *title, float fraction)
{
    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
    CSprite2d::DrawRect(CRect(0.0f, HEADER_TOP, SCREEN_W, HEADER_BOTTOM), CRGBA(10, 12, 16, 176));
    CSprite2d::DrawRect(CRect(0.0f, HEADER_BOTTOM, SCREEN_W, HEADER_BOTTOM + 1.0f),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 135));

    // Draw right-aligned percentage badge first so title shrinks cleanly against its width.
    char badgeGxt[16];
    if (fraction >= 0.0f) {
        float clamped = fraction > 1.0f ? 1.0f : fraction;
        unsigned pct = (unsigned)(clamped * 100.0f + 0.5f);
        if (pct > 100)
            pct = 100;
        snprintf(badgeGxt, sizeof(badgeGxt), "%u%%", pct);
    } else {
        snprintf(badgeGxt, sizeof(badgeGxt), "WAIT");
    }

    float badgeSx = 0.0f, badgeSy = 0.0f;
    PortUiDirectFontScale(false, 16.0f, 1.0f, &badgeSx, &badgeSy);
    ResetCommonFont(0.0f, SCREEN_W, SCREEN_W, 1);
    CFont::SetFontStyle(FO_FONT_STYLE_HEADING);
    CFont::SetScale(badgeSx, badgeSy);
    float badgeW = CFont::GetStringWidth(badgeGxt, true, false);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(0.0f);
    CFont::SetColor(fraction >= 0.0f ? lightBlue : COL_GOLD);
    CFont::PrintString(SCREEN_W - HEADER_PAD_X, HEADER_TOP + 5.0f, badgeGxt);

    if (!title || !title[0])
        return;
    char titleGxt[96];
    FormatFontString(title, titleGxt, sizeof(titleGxt));
    if (!titleGxt[0])
        return;

    float titleSx = 0.0f, titleSy = 0.0f;
    PortUiDirectFontScale(true, 20.0f, 0.95f, &titleSx, &titleSy);
    const float baseTitleSy = titleSy;
    ResetCommonFont(HEADER_PAD_X, SCREEN_W, SCREEN_W, 1);
    CFont::SetOrientation(FO_LEFT);
    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    CFont::SetScale(titleSx, titleSy);
    const float maxTitleW = (SCREEN_W - HEADER_PAD_X) - badgeW - HEADER_PAD_X - 12.0f;
    PortUiFitScaleUniform(maxTitleW, CFont::GetStringWidth(titleGxt, true, false), &titleSx, &titleSy);
    CFont::SetScale(titleSx, titleSy);
    const float heightShrink = baseTitleSy > 0.0f ? (titleSy / baseTitleSy) : 1.0f;
    const float titleY = HEADER_TOP + 3.0f + (1.0f - heightShrink) * 10.0f;
    CFont::SetColor(COL_TEXT_VALUE);
    CFont::PrintString(HEADER_PAD_X, titleY, titleGxt);
}

void DrawProgressBarFull(float barY, float fraction)
{
    const float barLeft = TELE_INNER_LEFT;
    const float barRight = TELE_INNER_RIGHT;
    const float barTop = (float)(int)(barY + 0.5f);
    const float barBottom = barTop + 10.0f;
    const float innerLeft = barLeft + 1.0f;
    const float innerTop = barTop + 1.0f;
    const float innerRight = barRight - 1.0f;
    const float innerBottom = barBottom - 1.0f;
    const float innerW = innerRight - innerLeft;
    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);

    // Draw integer-aligned steel border and dark track without fractional edge blur.
    CSprite2d::DrawRect(CRect(barLeft, barTop, barRight, barBottom), COL_BAR_BORDER);
    CSprite2d::DrawRect(CRect(innerLeft, innerTop, innerRight, innerBottom), COL_BAR_TRACK);

    if (fraction >= 0.0f) {
        float clamped = fraction > 1.0f ? 1.0f : fraction;
        int fillPx = (int)(clamped * innerW + 0.5f);
        if (clamped > 0.0f && fillPx < 1)
            fillPx = 1;
        if (fillPx > (int)innerW)
            fillPx = (int)innerW;
        if (fillPx > 0) {
            const float fillRight = innerLeft + (float)fillPx;
            CSprite2d::DrawRect(CRect(innerLeft, innerTop, fillRight, innerBottom), lightBlue);
            CSprite2d::DrawRect(CRect(innerLeft, innerTop, fillRight, innerTop + 1.0f), COL_BAR_HIGHLIGHT);
        }
    } else {
        const float blockW = 84.0f;
        const float span = innerW - blockW;
        u64 phaseMs = osGetTime() % 1400u;
        float t = (float)phaseMs / 700.0f;
        if (t > 1.0f)
            t = 2.0f - t;
        const float bx = innerLeft + (float)(int)(span * t + 0.5f);
        CSprite2d::DrawRect(CRect(bx, innerTop, bx + blockW, innerBottom), COL_GOLD);
    }
}

bool BeginFrame()
{
    if (!Scene.camera || PortSuspendActive() || PortSuspendExiting())
        return false;
    if (!RsCameraBeginUpdate(Scene.camera))
        return false;
    CSprite2d::InitPerFrame();
    CFont::InitPerFrame();
    DefinedState2d();
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
    return true;
}

void EndFrame()
{
    RenderFontBuffer();
    RwCameraEndUpdate(Scene.camera);
    RsCameraShowRaster(Scene.camera);
}

void DrawNoticeFrame(const char *title, const char *const *lines, int lineCount, const char *prompt)
{
    const CFontDetails savedFont = CFont::GetDetails();
    if (!BeginFrame())
        return;

    DrawSplashBackdrop(true, false);

    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
    CSprite2d::DrawRect(CRect(NOTICE_LEFT - 2.0f, NOTICE_TOP - 2.0f, NOTICE_RIGHT + 2.0f, NOTICE_BOTTOM + 2.0f),
                        CRGBA(0, 0, 0, 245));
    CSprite2d::DrawRect(CRect(NOTICE_LEFT, NOTICE_TOP, NOTICE_RIGHT, NOTICE_BOTTOM),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 215));
    CSprite2d::DrawRect(CRect(NOTICE_LEFT + 1.0f, NOTICE_TOP + 1.0f, NOTICE_RIGHT - 1.0f, NOTICE_BOTTOM - 1.0f),
                        CRGBA(12, 14, 18, 238));
    CSprite2d::DrawRect(CRect(NOTICE_LEFT + 1.0f, NOTICE_TOP + 1.0f, NOTICE_RIGHT - 1.0f, 61.0f),
                        CRGBA(20, 27, 38, 238));
    CSprite2d::DrawRect(CRect(NOTICE_INNER_LEFT, 61.0f, NOTICE_INNER_RIGHT, 62.0f),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 130));

    if (title && title[0]) {
        char titleGxt[96];
        FormatFontString(title, titleGxt, sizeof(titleGxt));
        if (titleGxt[0]) {
            float tsx = 0.0f, tsy = 0.0f;
            PortUiDirectFontScale(true, 19.0f, 1.0f, &tsx, &tsy);
            const float baseSy = tsy;
            ResetCommonFont(NOTICE_INNER_LEFT, SCREEN_W, NOTICE_CONTENT_W, 0);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetFontStyle(FO_FONT_STYLE_BANK);
            CFont::SetScale(tsx, tsy);
            PortUiFitScaleUniform(NOTICE_CONTENT_W, CFont::GetStringWidth(titleGxt, true, false), &tsx, &tsy);
            CFont::SetScale(tsx, tsy);
            const float titleY = 37.0f + (1.0f - (baseSy > 0.0f ? tsy / baseSy : 1.0f)) * 9.0f;
            CFont::SetColor(lightBlue);
            CFont::PrintString(NOTICE_INNER_LEFT, titleY, titleGxt);
        }
    }

    const float bodyGlyphH = 12.5f;
    float bsx = 0.0f, bsy = 0.0f;
    PortUiDirectFontScale(true, bodyGlyphH, 1.0f, &bsx, &bsy);
    const float bodyMaxY = 181.0f;
    const float lineStep = 15.0f;
    float y = 68.0f;
    for (int i = 0; i < lineCount && y + bodyGlyphH <= bodyMaxY; i++) {
        if (!lines[i] || !lines[i][0]) {
            y += 5.0f;
            continue;
        }
        char gxt[160];
        FormatFontString(lines[i], gxt, sizeof(gxt));
        if (!gxt[0]) {
            y += 5.0f;
            continue;
        }
        ResetCommonFont(NOTICE_INNER_LEFT, SCREEN_W, SCREEN_W, 0);
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        CFont::SetOrientation(FO_LEFT);
        CFont::SetScale(bsx, bsy);

        char wrapped[8][160];
        int wrappedCount = WrapNoticeLines(gxt, NOTICE_CONTENT_W, wrapped, 8);
        if (wrappedCount <= 0)
            continue;
        const float blockBottom = y + (float)(wrappedCount - 1) * lineStep + bodyGlyphH;
        if (blockBottom > bodyMaxY)
            break;

        const CRGBA lineColor = gxt[0] == '/' ? COL_GOLD : COL_TEXT_VALUE;
        for (int k = 0; k < wrappedCount; k++) {
            float lsx = bsx;
            float lsy = bsy;
            CFont::SetScale(lsx, lsy);
            float lineW = CFont::GetStringWidth(wrapped[k], true, false);
            if (lineW > NOTICE_CONTENT_W) {
                // Fit-scale long spaceless tokens such as paths, then ellipsize past the floor.
                PortUiFitScaleUniform(NOTICE_CONTENT_W, lineW, &lsx, &lsy);
                const float minSy = bsy * 0.72f;
                if (lsy < minSy) {
                    lsx = bsx * 0.72f;
                    lsy = minSy;
                    CFont::SetScale(lsx, lsy);
                    EllipsizeToWidth(wrapped[k], sizeof(wrapped[k]), NOTICE_CONTENT_W);
                } else {
                    CFont::SetScale(lsx, lsy);
                }
            }
            CFont::SetColor(lineColor);
            CFont::PrintString(NOTICE_INNER_LEFT, y, wrapped[k]);
            y += lineStep;
        }
    }

    if (prompt && prompt[0]) {
        CSprite2d::DrawRect(CRect(NOTICE_INNER_LEFT, 184.0f, NOTICE_INNER_RIGHT, 185.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 105));
        char gxt[128];
        FormatFontString(prompt, gxt, sizeof(gxt));
        if (gxt[0]) {
            float psx = 0.0f, psy = 0.0f;
            PortUiDirectFontScale(true, 13.0f, 1.0f, &psx, &psy);
            const float basePsy = psy;
            ResetCommonFont(0.0f, SCREEN_W, SCREEN_W, 0);
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_CENTRE);
            CFont::SetScale(psx, psy);
            PortUiFitScaleUniform(NOTICE_CONTENT_W, CFont::GetStringWidth(gxt, true, false), &psx, &psy);
            CFont::SetScale(psx, psy);
            CFont::SetCentreSize(SCREEN_W);
            const float promptY = 191.0f + (1.0f - (basePsy > 0.0f ? psy / basePsy : 1.0f)) * 6.0f;
            CFont::SetColor(COL_GOLD);
            CFont::PrintString(SCREEN_W * 0.5f, promptY, gxt);
        }
    }

    EndFrame();
    CFont::SetDetails(savedFont);
}

void RenderGameLoad(const char *stage, int done, int total, float fraction, bool buildingColCache, bool force)
{
    if (!loadActive || !screenActive || RsGlobal.quit || PortSuspendExiting())
        return;
    // Pump APT during long world loads so HOME Menu and sleep respond promptly.
    if (!PortSuspendPumpApt()) {
        PortSuspendOnExit();
        RsGlobal.quit = TRUE;
        return;
    }
    if (PortSuspendOnResumeFrame())
        force = true;
    if (buildingColCache && !loadColCacheSeen) {
        loadColCacheSeen = true;
        force = true;
    }
    if (fraction > loadMaxFraction)
        loadMaxFraction = fraction;
    if (loadMaxFraction > 1.0f)
        loadMaxFraction = 1.0f;

    u64 now = osGetTime();
    if (!force && loadLastDrawMs && now - loadLastDrawMs < LOAD_DRAW_MS)
        return;
    loadLastDrawMs = now;

    if (stage && stage[0])
        FormatFontString(stage, loadLastStage, sizeof(loadLastStage));

    PortProgressState state;
    memset(&state, 0, sizeof(state));
    state.fraction = loadMaxFraction;

    if (buildingColCache) {
        char elapsed[32];
        FormatElapsed(elapsed, sizeof(elapsed), now - loadStartMs);

        char progressBuf[48];
        if (total > 0)
            snprintf(progressBuf, sizeof(progressBuf), "%d / %d", done, total);
        else
            snprintf(progressBuf, sizeof(progressBuf), "Step %d / %d", loadChunksDone, LOAD_TOTAL_CHUNKS);

        PortProgressRow rows[3];
        rows[0].label = "PROGRESS:";
        rows[0].value = progressBuf;
        rows[1].label = "ELAPSED:";
        rows[1].value = elapsed;
        rows[2].label = "STAGE:";
        rows[2].value = loadLastStage[0] ? loadLastStage : "Indexing world";

        state.title = "First-Run Setup";
        state.subtitle = "First launch only: indexing world collision data.";
        state.rows = rows;
        state.rowCount = 3;
        state.footer = "One-time cache saved to SD for faster future launches.";
        PortProgressScreenRender(state);
        return;
    }

    char loadSubtitle[96];
    FormatLoadSubtitle(loadLastStage, loadSubtitle, sizeof(loadSubtitle));

    state.title = "Loading San Andreas";
    state.subtitle = loadSubtitle;
    state.rows = NULL;
    state.rowCount = 0;
    state.footer = NULL;
    PortProgressScreenRender(state);
}

}  // namespace

void PortProgressScreenBegin(bool tryLoadSingleSplash)
{
    if (screenActive)
        PortProgressScreenEnd();
    screenActive = true;
    if (tryLoadSingleSplash) {
        RwTexture *tex = LoadSingleSplashTexture();
        if (tex)
            splashSprite.mpTexture = tex;
    }
}

void PortProgressScreenEnd()
{
    splashSprite.Delete();
    screenActive = false;
}

bool PortProgressScreenActive()
{
    return screenActive;
}

void PortProgressScreenRender(const PortProgressState &state)
{
    if (!screenActive)
        return;
    const CFontDetails savedFont = CFont::GetDetails();
    if (!BeginFrame())
        return;

    const bool compactMode = (!state.rows || state.rowCount <= 0) &&
                             (!state.footer || !state.footer[0]) &&
                             (!state.prompt || !state.prompt[0]);
    const float cardTop = compactMode ? COMPACT_TOP : TELE_TOP;
    const float subY = compactMode ? 193.0f : 141.0f;
    const float barY = compactMode ? 212.0f : 158.0f;

    DrawSplashBackdrop(false, compactMode);
    DrawProgressHeader(state.title, state.fraction);

    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
    // Bottom loading card: compact strip for normal loads, full card for setup telemetry.
    CSprite2d::DrawRect(CRect(TELE_LEFT - 1.0f, cardTop - 1.0f, TELE_RIGHT + 1.0f, TELE_BOTTOM + 1.0f),
                        CRGBA(0, 0, 0, 220));
    CSprite2d::DrawRect(CRect(TELE_LEFT, cardTop, TELE_RIGHT, TELE_BOTTOM), CRGBA(10, 12, 16, 232));
    CSprite2d::DrawRect(CRect(TELE_LEFT, cardTop, TELE_RIGHT, cardTop + 1.0f),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 215));

    if (state.subtitle && state.subtitle[0]) {
        char subGxt[160];
        FormatFontString(state.subtitle, subGxt, sizeof(subGxt));
        if (subGxt[0]) {
            float ssx = 0.0f, ssy = 0.0f;
            PortUiDirectFontScale(true, 12.5f, 1.0f, &ssx, &ssy);
            ResetCommonFont(TELE_INNER_LEFT, SCREEN_W, SCREEN_W, 0);
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetScale(ssx, ssy);
            EllipsizeToWidth(subGxt, sizeof(subGxt), TELE_CONTENT_W);
            CFont::SetColor(COL_TEXT_VALUE);
            CFont::PrintString(TELE_INNER_LEFT, subY, subGxt);
        }
    }

    DrawProgressBarFull(barY, state.fraction);

    if (state.rows && state.rowCount > 0) {
        float msx = 0.0f, msy = 0.0f;
        PortUiDirectFontScale(true, 12.0f, 1.0f, &msx, &msy);
        const int maxRows = state.rowCount < 4 ? state.rowCount : 4;
        const float rowY[2] = {173.0f, 189.0f};
        for (int i = 0; i < maxRows; i++) {
            const int gridRow = i / 2;
            const int gridCol = i % 2;
            const float colLeft = gridCol == 0 ? TELE_INNER_LEFT : TELE_COL1_LEFT;
            const bool spanBoth = (gridCol == 0) && (i + 1 >= maxRows);
            const float colRight = (gridCol == 0 && !spanBoth) ? TELE_COL0_RIGHT : TELE_INNER_RIGHT;
            const float y = rowY[gridRow];

            char labelGxt[64];
            char valueGxt[96];
            FormatFontString(state.rows[i].label, labelGxt, sizeof(labelGxt));
            FormatFontString(state.rows[i].value, valueGxt, sizeof(valueGxt));

            ResetCommonFont(0.0f, SCREEN_W, SCREEN_W, 0);
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetScale(msx, msy);
            float labelW = 0.0f;
            if (labelGxt[0]) {
                labelW = CFont::GetStringWidth(labelGxt, true, false);
                CFont::SetOrientation(FO_LEFT);
                CFont::SetColor(COL_TEXT_LABEL);
                CFont::PrintString(colLeft, y, labelGxt);
            }
            if (valueGxt[0]) {
                float maxValW = (colRight - colLeft) - labelW - 6.0f;
                if (maxValW < 24.0f)
                    maxValW = 24.0f;
                EllipsizeToWidth(valueGxt, sizeof(valueGxt), maxValW);
                CFont::SetOrientation(FO_RIGHT);
                CFont::SetRightJustifyWrap(0.0f);
                CFont::SetColor(COL_TEXT_VALUE);
                CFont::PrintString(colRight, y, valueGxt);
            }
        }
    }

    if (state.footer && state.footer[0]) {
        CSprite2d::DrawRect(CRect(TELE_INNER_LEFT, 207.0f, TELE_INNER_RIGHT, 208.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 90));
        char gxt[256];
        FormatFontString(state.footer, gxt, sizeof(gxt));
        if (gxt[0]) {
            float fsx = 0.0f, fsy = 0.0f;
            PortUiDirectFontScale(true, 11.0f, 1.0f, &fsx, &fsy);
            ResetCommonFont(TELE_INNER_LEFT, TELE_INNER_RIGHT, TELE_CONTENT_W, 0);
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetScale(fsx, fsy);
            CFont::SetWrapx(TELE_INNER_RIGHT);
            CFont::SetColor(COL_TEXT_FOOTER);
            Int16 lines = CFont::GetNumberLines(TELE_INNER_LEFT, 209.0f, gxt);
            const float footerY = lines <= 1 ? 214.0f : 209.0f;
            CFont::PrintString(TELE_INNER_LEFT, footerY, gxt);
        }
    } else if (state.prompt && state.prompt[0]) {
        CSprite2d::DrawRect(CRect(TELE_INNER_LEFT, 207.0f, TELE_INNER_RIGHT, 208.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 95));
        char gxt[128];
        FormatFontString(state.prompt, gxt, sizeof(gxt));
        if (gxt[0]) {
            float psx = 0.0f, psy = 0.0f;
            PortUiDirectFontScale(true, 12.0f, 1.0f, &psx, &psy);
            ResetCommonFont(0.0f, SCREEN_W, SCREEN_W, 0);
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_CENTRE);
            CFont::SetScale(psx, psy);
            PortUiFitScaleUniform(TELE_CONTENT_W, CFont::GetStringWidth(gxt, true, false), &psx, &psy);
            CFont::SetScale(psx, psy);
            CFont::SetCentreSize(SCREEN_W);
            CFont::SetColor(COL_GOLD);
            CFont::PrintString(SCREEN_W * 0.5f, 213.0f, gxt);
        }
    }

    EndFrame();
    CFont::SetDetails(savedFont);
}

bool PortProgressScreenShowNotice(const char *title, const char *const *lines, int lineCount,
                                  const char *prompt, uint64_t timeoutMs)
{
    bool ownSession = !screenActive;
    if (ownSession)
        PortProgressScreenBegin(true);

    u64 start = osGetTime();
    u64 lastRedrawSec = ~(u64)0;
    bool released = false;
    bool result = false;

    for (;;) {
        if (!PortSuspendPumpApt()) {
            PortSuspendOnExit();
            break;
        }
        bool resumed = PortSuspendOnResumeFrame();
        hidScanInput();
        if (released && hidKeysDown()) {
            result = true;
            break;
        }
        released = released || !hidKeysHeld();

        u64 elapsed = osGetTime() - start;
        if (timeoutMs && elapsed >= timeoutMs) {
            result = true;
            break;
        }

        u64 sec = elapsed / 1000u;
        if (resumed || sec != lastRedrawSec) {
            lastRedrawSec = sec;
            if (timeoutMs) {
                u64 rem = (timeoutMs - elapsed + 999u) / 1000u;
                char countdown[128];
                snprintf(countdown, sizeof(countdown), "%s (%lus)",
                         prompt && prompt[0] ? prompt : "Press any button to continue", (unsigned long)rem);
                DrawNoticeFrame(title, lines, lineCount, countdown);
            } else {
                DrawNoticeFrame(title, lines, lineCount, prompt);
            }
        }
        gspWaitForVBlank();
    }

    if (ownSession)
        PortProgressScreenEnd();
    return result;
}

void PortLoadProgressBegin()
{
    loadActive = true;
    loadChunksDone = 0;
    loadMaxFraction = 0.0f;
    loadStartMs = osGetTime();
    loadLastDrawMs = 0;
    loadColCacheSeen = false;
    loadLastStage[0] = '\0';
    PortProgressScreenBegin(true);
    RenderGameLoad("Initializing game data...", 0, 0, 0.02f, false, true);
}

void PortLoadProgressEnd()
{
    loadActive = false;
    PortProgressScreenEnd();
}

void PortLoadProgressLoadingScreen(const char *msg, const char *msg2, bool buildingColCache)
{
    if (!loadActive)
        return;
    loadChunksDone++;
    const char *label = (msg2 && msg2[0]) ? msg2 : (msg && msg[0] ? msg : NULL);

    float fraction;
    if (buildingColCache) {
        if (loadChunksDone <= LOAD_PRE_COL_CHUNKS)
            fraction = 0.03f + 0.22f * ((float)loadChunksDone / (float)LOAD_PRE_COL_CHUNKS);
        else if (loadChunksDone <= LOAD_IPL_END_CHUNKS)
            fraction = 0.58f + 0.24f * ((float)(loadChunksDone - LOAD_PRE_COL_CHUNKS) /
                                        (float)(LOAD_IPL_END_CHUNKS - LOAD_PRE_COL_CHUNKS));
        else {
            int tail = loadChunksDone - LOAD_IPL_END_CHUNKS;
            int tailTotal = LOAD_TOTAL_CHUNKS - LOAD_IPL_END_CHUNKS;
            if (tail > tailTotal)
                tail = tailTotal;
            fraction = 0.92f + 0.07f * ((float)tail / (float)tailTotal);
        }
    } else {
        int clamped = loadChunksDone < LOAD_TOTAL_CHUNKS ? loadChunksDone : LOAD_TOTAL_CHUNKS;
        fraction = 0.03f + 0.95f * ((float)clamped / (float)LOAD_TOTAL_CHUNKS);
    }

    RenderGameLoad(label, 0, 0, fraction, buildingColCache, false);
}

void PortLoadProgressStep(const char *stage, int done, int total, bool buildingColCache)
{
    if (!loadActive)
        return;
    float sub = total > 0 ? (float)done / (float)total : 0.0f;
    if (sub < 0.0f)
        sub = 0.0f;
    if (sub > 1.0f)
        sub = 1.0f;

    float fraction = loadMaxFraction;
    if (stage && strncmp(stage, "Scanning collision", 18) == 0)
        fraction = 0.25f + 0.33f * sub;
    else if (stage && strncmp(stage, "Indexing map IPLs", 17) == 0)
        fraction = 0.58f + 0.24f * sub;
    else if (stage && strncmp(stage, "Indexing remaining", 18) == 0)
        fraction = 0.82f + 0.09f * sub;
    else
        fraction = 0.92f;

    RenderGameLoad(stage, done, total, fraction, buildingColCache, false);
}

void PortLoadProgressFlush(const char *stage, bool buildingColCache)
{
    if (!loadActive)
        return;
    RenderGameLoad(stage, 0, 0, 0.92f, buildingColCache, true);
}
