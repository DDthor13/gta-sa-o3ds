// Top-screen GTA SA progress and modal notice UI (task-56)
// - renders on GFX_TOP (400x240) via RenderWare, CSprite2d and CFont
// - streams at most one 512x512 splash from loadscs.txd
// - zero dependency on diagnostics_screen_3ds and never touches GFX_BOTTOM

#include <3ds.h>

#include <rwcore.h>

#include <stdio.h>
#include <string.h>

#include "progress_screen_3ds.h"
#include "repeatable_3ds.h"
#include "texcache_3ds.h"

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
const float CARD_LEFT = 24.0f;
const float CARD_TOP = 16.0f;
const float CARD_RIGHT = 376.0f;
const float CARD_BOTTOM = 224.0f;
const float INNER_LEFT = 38.0f;
const float INNER_RIGHT = 362.0f;
const float CONTENT_W = INNER_RIGHT - INNER_LEFT;

// Effective 1:1 pixel scales matching GTA SA 4:3 font proportions
const float SCALE_X_UNIT = 0.5f;
const float SCALE_Y_UNIT = 240.0f / 448.0f;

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

void DrawBackdropAndCard()
{
    RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEGOURAUD);
    if (splashSprite.mpTexture) {
        RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
        // Crop vertical UVs slightly for natural 5:3 framing
        splashSprite.Draw(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H), CRGBA(255, 255, 255, 255),
                          0.0f, 0.08f, 1.0f, 0.08f, 0.0f, 0.88f, 1.0f, 0.88f);
        // Dark translucent scrim over splash art
        CSprite2d::DrawRectXLU(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H),
                               CRGBA(6, 8, 12, 152), CRGBA(6, 8, 12, 152),
                               CRGBA(6, 8, 12, 108), CRGBA(6, 8, 12, 108));
    } else {
        // Vertical dark charcoal GTA SA fallback gradient
        CSprite2d::DrawRectXLU(CRect(0.0f, 0.0f, SCREEN_W, SCREEN_H),
                               CRGBA(8, 10, 14, 255), CRGBA(8, 10, 14, 255),
                               CRGBA(22, 27, 36, 255), CRGBA(22, 27, 36, 255));
    }

    // Framed dark card: 2 px black border + 1 px light-blue trim
    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
    CSprite2d::DrawRect(CRect(CARD_LEFT - 2.0f, CARD_TOP - 2.0f, CARD_RIGHT + 2.0f, CARD_BOTTOM + 2.0f),
                        CRGBA(0, 0, 0, 245));
    CSprite2d::DrawRect(CRect(CARD_LEFT, CARD_TOP, CARD_RIGHT, CARD_BOTTOM),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 215));
    CSprite2d::DrawRect(CRect(CARD_LEFT + 1.0f, CARD_TOP + 1.0f, CARD_RIGHT - 1.0f, CARD_BOTTOM - 1.0f),
                        CRGBA(12, 14, 18, 224));
    // Subtle header tint band
    CSprite2d::DrawRect(CRect(CARD_LEFT + 1.0f, CARD_TOP + 1.0f, CARD_RIGHT - 1.0f, 54.0f),
                        CRGBA(20, 27, 38, 196));
    // Header divider rule
    CSprite2d::DrawRect(CRect(INNER_LEFT, 54.0f, INNER_RIGHT, 55.0f),
                        CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 130));
}

void ResetCommonFont()
{
    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetJustify(false);
    CFont::SetSlant(0.0f);
    CFont::SetAlphaFade(255.0f);
    CFont::SetDropShadowPosition(0);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetWrapx(INNER_RIGHT);
    CFont::SetRightJustifyWrap(INNER_LEFT);
    CFont::SetCentreSize(CONTENT_W);
}

void DrawTitle(const char *title)
{
    if (!title || !title[0])
        return;
    char gxt[96];
    FormatFontString(title, gxt, sizeof(gxt));
    if (!gxt[0])
        return;

    ResetCommonFont();
    CFont::SetOrientation(FO_LEFT);
    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    float sx = 1.02f * SCALE_X_UNIT;
    float sy = 1.78f * SCALE_Y_UNIT;
    CFont::SetScale(sx, sy);
    float width = CFont::GetStringWidth(gxt, true, false);
    if (width > CONTENT_W && width > 1.0f) {
        float shrink = CONTENT_W / width;
        sx *= shrink;
        if (shrink < 0.85f)
            sy *= (0.85f + 0.15f * shrink);
        CFont::SetScale(sx, sy);
    }
    CFont::SetEdge(1);
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE));
    CFont::PrintString(INNER_LEFT, 24.0f, gxt);
}

void DrawProgressBar(float barY, float fraction)
{
    const float barX = INNER_LEFT;
    const uint16 barW = 264;
    const uint8 barH = 12;
    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);

    if (fraction >= 0.0f) {
        float clamped = fraction > 1.0f ? 1.0f : fraction;
        CSprite2d::DrawBarChart(barX, barY, barW, barH, clamped * 100.0f, 0, false, true,
                                lightBlue, CRGBA(0, 0, 0, 0));

        unsigned pct = (unsigned)(clamped * 100.0f + 0.5f);
        if (pct > 100)
            pct = 100;
        char pctText[16];
        snprintf(pctText, sizeof(pctText), "%u%%", pct);

        ResetCommonFont();
        CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
        CFont::SetScale(0.68f * SCALE_X_UNIT, 1.48f * SCALE_Y_UNIT);
        CFont::SetOrientation(FO_RIGHT);
        CFont::SetRightJustifyWrap(barX + barW + 4.0f);
        CFont::SetColor(lightBlue);
        CFont::PrintString(INNER_RIGHT, barY - 2.0f, pctText);
    } else {
        // Indeterminate animated block inside native bordered bar track
        CSprite2d::DrawBarChart(barX, barY, barW, barH, 0.0f, 0, false, true,
                                lightBlue, CRGBA(0, 0, 0, 0));
        const float trackLeft = barX + 2.0f;
        const float trackRight = barX + barW - 2.0f;
        const float blockW = 58.0f;
        const float span = trackRight - trackLeft - blockW;
        u64 phaseMs = osGetTime() % 1400u;
        float t = (float)phaseMs / 700.0f;
        if (t > 1.0f)
            t = 2.0f - t;
        float bx = trackLeft + span * t;
        CSprite2d::DrawRect(CRect(bx, barY + 2.0f, bx + blockW, barY + barH - 2.0f), lightBlue);

        char waitText[8];
        snprintf(waitText, sizeof(waitText), "...");
        ResetCommonFont();
        CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
        CFont::SetScale(0.68f * SCALE_X_UNIT, 1.48f * SCALE_Y_UNIT);
        CFont::SetOrientation(FO_RIGHT);
        CFont::SetRightJustifyWrap(barX + barW + 4.0f);
        CFont::SetColor(lightBlue);
        CFont::PrintString(INNER_RIGHT, barY - 2.0f, waitText);
    }
}

bool BeginFrame()
{
    if (!Scene.camera)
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

    DrawBackdropAndCard();
    DrawTitle(title);

    ResetCommonFont();
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetOrientation(FO_LEFT);
    CFont::SetScale(0.50f * SCALE_X_UNIT, 1.24f * SCALE_Y_UNIT);
    CFont::SetWrapx(INNER_RIGHT);
    CFont::SetColor(CRGBA(232, 236, 242, 255));

    float y = 62.0f;
    const float lineStep = CFont::GetHeight();
    for (int i = 0; i < lineCount && y < 190.0f; i++) {
        if (!lines[i] || !lines[i][0]) {
            y += 6.0f;
            continue;
        }
        char gxt[160];
        FormatFontString(lines[i], gxt, sizeof(gxt));
        if (!gxt[0]) {
            y += 6.0f;
            continue;
        }
        Int16 wrapped = CFont::GetNumberLines(INNER_LEFT, y, gxt);
        CFont::PrintString(INNER_LEFT, y, gxt);
        y += (wrapped > 0 ? wrapped : 1) * lineStep + 1.0f;
    }

    if (prompt && prompt[0]) {
        CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
        CSprite2d::DrawRect(CRect(INNER_LEFT, 194.0f, INNER_RIGHT, 195.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 90));
        char gxt[128];
        FormatFontString(prompt, gxt, sizeof(gxt));
        ResetCommonFont();
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        CFont::SetOrientation(FO_CENTRE);
        CFont::SetCentreSize(CONTENT_W);
        CFont::SetScale(0.48f * SCALE_X_UNIT, 1.20f * SCALE_Y_UNIT);
        CFont::SetColor(lightBlue);
        CFont::PrintString(SCREEN_W * 0.5f, 200.0f, gxt);
    }

    EndFrame();
    CFont::SetDetails(savedFont);
}

void RenderGameLoad(const char *stage, int done, int total, float fraction, bool buildingColCache, bool force)
{
    if (!loadActive || !screenActive)
        return;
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

    char elapsed[32];
    FormatElapsed(elapsed, sizeof(elapsed), now - loadStartMs);

    char progressBuf[48];
    if (total > 0)
        snprintf(progressBuf, sizeof(progressBuf), "%d / %d", done, total);
    else
        snprintf(progressBuf, sizeof(progressBuf), "Step %d / %d", loadChunksDone, LOAD_TOTAL_CHUNKS);

    PortProgressRow rows[3];
    int rowCount = 0;
    if (buildingColCache) {
        rows[rowCount].label = "STAGE:";
        rows[rowCount].value = loadLastStage[0] ? loadLastStage : "Indexing world";
        rowCount++;
        rows[rowCount].label = "PROGRESS:";
        rows[rowCount].value = progressBuf;
        rowCount++;
        rows[rowCount].label = "ELAPSED:";
        rows[rowCount].value = elapsed;
        rowCount++;
    } else {
        rows[rowCount].label = "STAGE:";
        rows[rowCount].value = loadLastStage[0] ? loadLastStage : "Initializing";
        rowCount++;
        rows[rowCount].label = "PROGRESS:";
        rows[rowCount].value = progressBuf;
        rowCount++;
        rows[rowCount].label = "ELAPSED:";
        rows[rowCount].value = elapsed;
        rowCount++;
    }

    PortProgressState state;
    memset(&state, 0, sizeof(state));
    state.title = buildingColCache ? "Building Collision Cache" : "Loading San Andreas";
    state.subtitle = buildingColCache
                         ? "First launch: indexing map collision and IPL bounds once."
                         : "Preparing Los Santos, San Fierro and Las Venturas...";
    state.fraction = loadMaxFraction;
    state.rows = rows;
    state.rowCount = rowCount;
    state.footer = buildingColCache ? "This one-time cache speeds up every future game launch." : NULL;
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

    DrawBackdropAndCard();
    DrawTitle(state.title);

    float y = 61.0f;
    if (state.subtitle && state.subtitle[0]) {
        char gxt[160];
        FormatFontString(state.subtitle, gxt, sizeof(gxt));
        if (gxt[0]) {
            ResetCommonFont();
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetScale(0.50f * SCALE_X_UNIT, 1.24f * SCALE_Y_UNIT);
            CFont::SetWrapx(INNER_RIGHT);
            CFont::SetColor(CRGBA(236, 239, 244, 255));
            Int16 lines = CFont::GetNumberLines(INNER_LEFT, y, gxt);
            CFont::PrintString(INNER_LEFT, y, gxt);
            y += (lines > 0 ? lines : 1) * CFont::GetHeight() + 6.0f;
        }
    }
    if (y < 82.0f)
        y = 82.0f;

    DrawProgressBar(y, state.fraction);
    y += 20.0f;

    if (state.rows && state.rowCount > 0) {
        CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
        const float rowStep = 13.5f;
        for (int i = 0; i < state.rowCount && y < 168.0f; i++) {
            char labelGxt[64];
            char valueGxt[96];
            FormatFontString(state.rows[i].label, labelGxt, sizeof(labelGxt));
            FormatFontString(state.rows[i].value, valueGxt, sizeof(valueGxt));

            ResetCommonFont();
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetScale(0.48f * SCALE_X_UNIT, 1.18f * SCALE_Y_UNIT);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetWrapx(INNER_RIGHT);
            CFont::SetColor(lightBlue);
            if (labelGxt[0])
                CFont::PrintString(INNER_LEFT, y, labelGxt);

            CFont::SetOrientation(FO_RIGHT);
            CFont::SetRightJustifyWrap(INNER_LEFT + 96.0f);
            CFont::SetColor(CRGBA(235, 238, 242, 255));
            if (valueGxt[0])
                CFont::PrintString(INNER_RIGHT, y, valueGxt);

            y += rowStep;
        }
    }

    CRGBA lightBlue = HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE);
    if (state.footer && state.footer[0]) {
        float footerTop = y + 8.0f;
        if (footerTop < 176.0f)
            footerTop = 176.0f;
        if (footerTop > 184.0f)
            footerTop = 184.0f;
        CSprite2d::DrawRect(CRect(INNER_LEFT, footerTop - 5.0f, INNER_RIGHT, footerTop - 4.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 85));
        char gxt[256];
        FormatFontString(state.footer, gxt, sizeof(gxt));
        if (gxt[0]) {
            ResetCommonFont();
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_LEFT);
            CFont::SetScale(0.45f * SCALE_X_UNIT, 1.10f * SCALE_Y_UNIT);
            CFont::SetWrapx(INNER_RIGHT);
            CFont::SetColor(CRGBA(182, 188, 198, 255));
            CFont::PrintString(INNER_LEFT, footerTop, gxt);
        }
    } else if (state.prompt && state.prompt[0]) {
        const float promptTop = 198.0f;
        CSprite2d::DrawRect(CRect(INNER_LEFT, promptTop - 5.0f, INNER_RIGHT, promptTop - 4.0f),
                            CRGBA(lightBlue.red, lightBlue.green, lightBlue.blue, 90));
        char gxt[128];
        FormatFontString(state.prompt, gxt, sizeof(gxt));
        if (gxt[0]) {
            ResetCommonFont();
            CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
            CFont::SetOrientation(FO_CENTRE);
            CFont::SetCentreSize(CONTENT_W);
            CFont::SetScale(0.48f * SCALE_X_UNIT, 1.20f * SCALE_Y_UNIT);
            CFont::SetColor(lightBlue);
            CFont::PrintString(SCREEN_W * 0.5f, promptTop, gxt);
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

    while (aptMainLoop()) {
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
        if (sec != lastRedrawSec) {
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
