#include <3ds.h>
#include <rwcore.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bottom_ui_3ds.h"
#include "render_3ds.h"
#include "ui_typography_3ds.h"

#include "Animation/CutsceneMgr.h"
#include "Audio/AEVehicleAudioEntity.h"
#include "Audio/AudioEngine.h"
#include "Audio/PC/GameAudioEvents.h"
#include "Audio/RadioStations.h"
#include "Control/darkel.h"
#include "Control/script.h"
#include "Core/Camera.h"
#include "Core/Clock.h"
#include "Core/Game.h"
#include "Core/KeyGen.h"
#include "Core/Pad.h"
#include "Core/Stats.h"
#include "Core/Timer.h"
#include "Core/Wanted.h"
#include "Core/World.h"
#include "Core/player.h"
#include "Core/zones.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Radar.h"
#include "FrontEnd/hud.h"
#include "FrontEnd/hud_colour.h"
#include "ModelInfo/ModelInfo.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Renderer/Sprite.h"
#include "Renderer/font.h"
#include "Renderer/sprite2d.h"
#include "RwStuff/TxdStore.h"
#include "RwStuff/handy.h"
#include "Text/text.h"
#include "Vehicles/Vehicle.h"
#include "Weapons/WeaponInfo.h"
#include "win/GameState.h"

extern uint32 gGameState;

namespace {

const CRGBA COL_BG_WARM_BLACK(16, 16, 14, 255);
const CRGBA COL_PRESSED_FILL(40, 36, 28, 255);
const CRGBA COL_TRACK_DIVIDER(64, 58, 48, 255);
const CRGBA COL_TEXT_PRIMARY(225, 225, 225, 255);
const CRGBA COL_TEXT_MUTED(150, 150, 150, 255);
const CRGBA COL_GOLD(226, 192, 99, 255);
const CRGBA COL_PAROLE(144, 98, 16, 255);
const CRGBA COL_CASH_POS(54, 104, 44, 255);
const CRGBA COL_HEALTH_NEG(180, 25, 29, 255);
const CRGBA COL_BLACK(0, 0, 0, 255);
const CRGBA COL_OXYGEN(172, 203, 241, 255);

PortBottomUiState g_uiState;
bool g_initialized = false;
int8 g_radioTargetStation = RS_OFF;
bool g_radioPendingTarget = false;
PortBottomStereoThrottleState g_stereoThrottle;

void EnsureInitialized()
{
    if (g_initialized)
        return;
#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
    const bool diagCompiled = true;
#else
    const bool diagCompiled = false;
#endif
    PortBottomStateInit(g_uiState, diagCompiled);
    PortBottomStereoThrottleReset(g_stereoThrottle);
    g_initialized = true;
}

void GetHeadingSinCos(bool rotateWithCamera, float *outSin, float *outCos)
{
    if (!rotateWithCamera) {
        *outSin = 0.0f;
        *outCos = 1.0f;
        return;
    }
    float heading = TheCamera.GetHeading();
    *outSin = CMaths::Sin(heading);
    *outCos = CMaths::Cos(heading);
}

void GetLiveOrigin(float *outX, float *outY)
{
    if (g_uiState.followPlayer && FindPlayerPed()) {
        CVector pos = FindPlayerCentreOfWorldForMap(0);
        g_uiState.mapOriginX = PortBottomClampWorldCoord(pos.x);
        g_uiState.mapOriginY = PortBottomClampWorldCoord(pos.y);
    }
    if (outX)
        *outX = g_uiState.mapOriginX;
    if (outY)
        *outY = g_uiState.mapOriginY;
}

const char *GetActiveZoneName()
{
    const char *zoneName = CHud::m_ZoneToPrint;
    if ((!zoneName || !zoneName[0]) && FindPlayerPed()) {
        CVector playerPos = FindPlayerCoors();
        CZone *zone = CTheZones::FindSmallestZoneForPosition(&playerPos, true);
        if (zone)
            zoneName = (const char *)zone->GetTranslatedName();
    }
    return zoneName;
}

uint32_t HashGxtText(const char *text)
{
    if (!text)
        return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; text[i]; i++) {
        h ^= (uint8_t)text[i];
        h *= 16777619u;
    }
    return h;
}

void SyncLiveInteractionFlags()
{
    g_uiState.waypointActive = FrontEndMenuManager.m_field2c != 0;
    bool tunable = false;
    CVehicle *veh = FindPlayerPed() ? FindPlayerVehicle() : NULL;
    if (veh) {
        tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
        tunable = settings && settings->RadioType == AE_RADIO;
    }
    g_uiState.radioTunable = tunable;
}

PortBottomStereoFingerprint BuildStereoFingerprint(PortBottomUiView view, CPlayerPed *ped)
{
    PortBottomStereoFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.screenMode = g_uiState.screenMode;
    fp.view = (int)view;
    fp.bottomOutputActive = PortRenderBottomActive();
    fp.hasPlayerPed = ped != NULL;
    fp.pointerDown = g_uiState.pointerDown;
    fp.touchActionCounter = g_uiState.touchActionCounter;
    fp.followPlayer = g_uiState.followPlayer;
    fp.rotateWithCamera = g_uiState.rotateWithCamera;
    fp.waypointActive = FrontEndMenuManager.m_field2c != 0;
    fp.topHudMode = g_uiState.topHudMode;
    fp.mapRangeMeters = (int)(g_uiState.mapRange + 0.5f);

    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);
    fp.mapOriginX4m = PortBottomQuantizeMapCoord4m(ox);
    fp.mapOriginY4m = PortBottomQuantizeMapCoord4m(oy);
    float heading = g_uiState.rotateWithCamera ? TheCamera.GetHeading() : 0.0f;
    fp.heading3Deg = PortBottomQuantizeHeading3Deg(heading, g_uiState.rotateWithCamera);

    if (view == PORT_BOTTOM_VIEW_FULL_MAP || PortBottomViewHasHud(view))
        fp.zoneNameHash = HashGxtText(GetActiveZoneName());

    if (PortBottomViewHasHud(view) && ped) {
        CWeapon *weapon = ped->GetWeapon();
        fp.weaponType = (int)weapon->GetWeaponType() | (CDarkel::FrenzyOnGoing() ? 0x10000 : 0);
        fp.ammoTotal = (int)weapon->m_nAmmoTotal;
        fp.ammoInClip = (int)weapon->GetWeaponAmmoInClip();

        fp.health = (int)(ped->m_nHealth + 0.5f);
        bool showArmour = CWorld::Players[CWorld::PlayerInFocus].MaxArmour > 0 && ped->m_nArmour > 0.0f;
        if (showArmour) {
            int roundedArmour = (int)(ped->m_nArmour + 0.5f);
            fp.armour = roundedArmour > 0 ? roundedArmour : 1;
        }
        bool flashHp = (CHud::m_ItemToFlash == HUD_FLASH_HEALTH) ||
                       ((Int16)ped->m_nHealth < HUD_HEALTH_FLASH_LEVEL);
        int flashState = flashHp ? (FLASH_EVERY_N_FRAME(8) ? 2 : 1) : 0;
        if (showArmour && CHud::m_ItemToFlash == HUD_FLASH_ARMOUR)
            flashState |= (FLASH_EVERY_N_FRAME(8) ? 8 : 4);

        float maxBreath = CStats::GetFatAndMuscleModifier(STAT_MODIFIER_BREATH_UNDERWATER);
        bool breathInWater = ped->GetPedIntelligence()->GetTaskSwim() != NULL ||
                             (ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle &&
                              ped->m_pMyVehicle->m_nPhysicalFlags.bIsInWater &&
                              ped->m_pMyVehicle->m_nVehicleFlags.bIsDrowning);
        bool showBreath = breathInWater || (maxBreath > 0.0f && ped->GetPlayerData()->m_fBreath < maxBreath) ||
                          (CTimer::GetTimeInMilliseconds() - CHud::m_LastBreathTime < HUD_BREATH_LINGER_TIME);
        if (showBreath && maxBreath > 0.0f) {
            float breathPct = ped->GetPlayerData()->m_fBreath / maxBreath;
            if (breathPct < 0.0f)
                breathPct = 0.0f;
            if (breathPct > 1.0f)
                breathPct = 1.0f;
            fp.breathScaled = 0x1000 | (int)(breathPct * 100.0f + 0.5f);
            if (CHud::m_ItemToFlash == HUD_FLASH_BREATH)
                flashState |= (FLASH_EVERY_N_FRAME(8) ? 32 : 16);
        }
        fp.lowHealthFlash = flashState;

        fp.cash = (int)CWorld::Players[CWorld::PlayerInFocus].DisplayScore;
        fp.clockMinutePacked = ((int)CClock::GetGameClockHours() << 8) | (int)CClock::GetGameClockMinutes();

        CWanted *wantedObj = FindPlayerWanted();
        Int32 wanted = wantedObj ? wantedObj->m_WantedLevel : 0;
        Int32 parole = wantedObj ? wantedObj->m_WantedLevelBeforeParole : 0;
        bool flashWanted =
            wantedObj &&
            (CTimer::GetTimeInMilliseconds() - wantedObj->m_LastTimeWantedLevelChanged <= HUD_WANTED_FLASH_TIME);
        fp.wantedLevelPacked = ((int)wanted << 8) | ((int)parole & 0xff);
        fp.wantedFlash = ((wanted > 0 && flashWanted) || parole > 0) ? (FLASH_EVERY_N_FRAME(4) ? 2 : 1) : 0;

        CVehicle *veh = FindPlayerVehicle();
        if (veh) {
            tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
            bool tunable = settings && settings->RadioType == AE_RADIO;
            bool retuning = tunable && AudioEngine.IsRadioRetuneInProgress();
            int station = tunable
                              ? (int)(g_radioPendingTarget && retuning ? g_radioTargetStation
                                                                       : AudioEngine.GetCurrentRadioStationID())
                              : (settings ? (int)settings->RadioType : -1);
            fp.radioStatePacked = (1 << 16) | ((tunable ? 1 : 0) << 15) | ((retuning ? 1 : 0) << 14) |
                                  (station & 0x3fff);
        }
    }
    return fp;
}

void DrawSolidRect(int x0, int y0, int x1, int y1, const CRGBA &color)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, color.alpha < 255 ? (void *)TRUE : (void *)FALSE);
    CSprite2d::DrawRect(CRect((float)x0, (float)y0, (float)x1, (float)y1), color);
}

void DrawPressedFill(const PortBottomRect &r)
{
    DrawSolidRect(r.x0 + 4, r.y0 + 4, r.x1 - 4, r.y1 - 4, COL_PRESSED_FILL);
}

bool IsHitPressed(PortBottomHitId id, const PortBottomRect &r)
{
    return g_uiState.pointerDown && g_uiState.pressedHit == id &&
           PortBottomRectContains(r, g_uiState.lastX, g_uiState.lastY);
}

void ConfigureFont(float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional, int8 edge,
                   const CRGBA &color)
{
    CFont::SetBackground(false, false);
    CFont::SetProportional(proportional ? true : false);
    CFont::SetFontStyle(style);
    CFont::SetOrientation(orientation);
    CFont::SetScale(scaleX, scaleY);
    CFont::SetSlant(0.0f);
    CFont::SetJustify(false);
    CFont::SetAlphaFade(255.0f);
    CFont::SetWrapx((float)PORT_BOTTOM_SCREEN_WIDTH);
    CFont::SetRightJustifyWrap(0.0f);
    CFont::SetCentreSize((float)PORT_BOTTOM_SCREEN_WIDTH);
    CFont::SetDropShadowPosition(0);
    CFont::SetEdge(edge);
    CFont::SetDropColor(COL_BLACK);
    CFont::SetColor(color);
}

void PrintGxtFit(float x, float y, float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional,
                 int8 edge, const CRGBA &color, const char *gxtText, float maxWidth)
{
    if (!gxtText || !gxtText[0])
        return;
    ConfigureFont(scaleX, scaleY, style, orientation, proportional, edge, color);
    char buf[96];
    int i = 0;
    while (gxtText[i] && i < (int)sizeof(buf) - 1) {
        buf[i] = gxtText[i];
        i++;
    }
    buf[i] = '\0';
    if (maxWidth > 0.0f) {
        // Scale uniformly to fit maxWidth so numbers and captions are never truncated.
        float measured = CFont::GetStringWidth(buf, true, false);
        if (measured > maxWidth) {
            PortUiFitScaleUniform(maxWidth, measured, &scaleX, &scaleY);
            CFont::SetScale(scaleX, scaleY);
        }
    }
    CFont::PrintString(x, y, buf);
}

void PrintAsciiFit(float x, float y, float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional,
                   int8 edge, const CRGBA &color, const char *asciiText, float maxWidth)
{
    if (!asciiText || !asciiText[0])
        return;
    char gxtBuf[96];
    char clipped[96];
    int i = 0;
    while (asciiText[i] && i < (int)sizeof(clipped) - 1) {
        clipped[i] = asciiText[i];
        i++;
    }
    clipped[i] = '\0';
    AsciiToGxtChar(clipped, gxtBuf);
    PrintGxtFit(x, y, scaleX, scaleY, style, orientation, proportional, edge, color, gxtBuf, maxWidth);
}

void DrawUnboxedButton(const PortBottomLayout &layout, PortBottomHitId id, const char *label, const CRGBA &textColor,
                       float scaleX, float scaleY, int8 edge, bool drawFollowUnderline, bool mutedDisabled)
{
    PortBottomRect r;
    if (!PortBottomFindButtonRect(layout, id, &r))
        return;

    bool pressed = !mutedDisabled && IsHitPressed(id, r);
    if (pressed)
        DrawPressedFill(r);

    float cx = 0.5f * (float)(r.x0 + r.x1);
    int height = r.y1 - r.y0;
    float textY = (float)r.y0 + (height >= 32 ? 10.0f : 8.0f);
    if (id == PORT_BOTTOM_HIT_DIAG)
        textY = (float)r.y0 + 9.0f;
    float maxW = (float)(r.x1 - r.x0 - 4);
    PrintAsciiFit(cx, textY, scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, edge, textColor, label, maxW);

    if (drawFollowUnderline) {
        int ux0 = r.x0 + ((r.x1 - r.x0) - 48) / 2;
        int ux1 = ux0 + 48;
        int uy0 = r.y1 - 4;
        DrawSolidRect(ux0, uy0, ux1, uy0 + 2, COL_GOLD);
    }
}

void DrawDiagButton(const PortBottomLayout &layout, bool opaqueBacking)
{
#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN
    PortBottomRect r;
    if (!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_DIAG, &r))
        return;
    if (opaqueBacking) {
        DrawSolidRect(r.x0, r.y0, r.x1, r.y1, COL_BG_WARM_BLACK);
        DrawSolidRect(r.x0, r.y0, r.x1, r.y0 + 1, COL_TRACK_DIVIDER);
        DrawSolidRect(r.x0, r.y1 - 1, r.x1, r.y1, COL_TRACK_DIVIDER);
        DrawSolidRect(r.x0, r.y0 + 1, r.x0 + 1, r.y1 - 1, COL_TRACK_DIVIDER);
        DrawSolidRect(r.x1 - 1, r.y0 + 1, r.x1, r.y1 - 1, COL_TRACK_DIVIDER);
    }
    bool pressed = IsHitPressed(PORT_BOTTOM_HIT_DIAG, r);
    const CRGBA &col = pressed ? COL_TEXT_PRIMARY : COL_TEXT_MUTED;
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_DIAG, "DIAG", col, 0.28f, 0.55f, 0, false, false);
#else
    (void)layout;
    (void)opaqueBacking;
#endif
}

void DrawStatusBar(const PortBottomRect &r, float value01, const CRGBA &fillColor, bool flash)
{
    if (value01 < 0.0f)
        value01 = 0.0f;
    if (value01 > 1.0f)
        value01 = 1.0f;

    DrawSolidRect(r.x0, r.y0, r.x1, r.y1, COL_BLACK);
    const int innerX0 = r.x0 + 2;
    const int innerY0 = r.y0 + 2;
    const int innerX1 = r.x1 - 2;
    const int innerY1 = r.y1 - 2;
    if (innerX1 <= innerX0 || innerY1 <= innerY0)
        return;

    DrawSolidRect(innerX0, innerY0, innerX1, innerY1, COL_TRACK_DIVIDER);
    if (!flash || FLASH_EVERY_N_FRAME(8)) {
        int innerW = innerX1 - innerX0;
        int fillW = (int)((float)innerW * value01 + 0.5f);
        if (fillW > 0)
            DrawSolidRect(innerX0, innerY0, innerX0 + fillW, innerY1, fillColor);
    }
}

void HandleMapTap()
{
    if (CTheScripts::HideAllFrontEndMapBlips || CTheScripts::bPlayerIsOffTheMap)
        return;

    PortBottomUiView view = PortBottomResolveView(g_uiState);
    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, g_uiState.waypointActive, g_uiState.radioTunable, &layout);
    if (!layout.hasMap)
        return;

    float ox = 0.0f;
    float oy = 0.0f;
    float sinH = 0.0f;
    float cosH = 1.0f;
    GetLiveOrigin(&ox, &oy);
    GetHeadingSinCos(g_uiState.rotateWithCamera, &sinH, &cosH);

    if (FrontEndMenuManager.m_field2c != 0) {
        int32 wpIdx = CRadar::GetActualBlipArrayIndex(FrontEndMenuManager.m_field2c);
        if (wpIdx >= 0 && CRadar::ms_RadarTrace[wpIdx].bTrackingBlip) {
            float wpSx = 0.0f;
            float wpSy = 0.0f;
            PortBottomWorldToScreen(layout.mapViewport, ox, oy, g_uiState.mapRange, sinH, cosH,
                                    CRadar::ms_RadarTrace[wpIdx].position.x, CRadar::ms_RadarTrace[wpIdx].position.y,
                                    &wpSx, &wpSy);
            float dx = wpSx - (float)g_uiState.releaseX;
            float dy = wpSy - (float)g_uiState.releaseY;
            if (dx * dx + dy * dy <= (float)PORT_BOTTOM_WAYPOINT_HIT_RADIUS_SQ) {
                CRadar::ClearBlip(FrontEndMenuManager.m_field2c);
                FrontEndMenuManager.m_field2c = 0;
                SyncLiveInteractionFlags();
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
                return;
            }
        }
        CRadar::ClearBlip(FrontEndMenuManager.m_field2c);
        FrontEndMenuManager.m_field2c = 0;
    }

    float wx = 0.0f;
    float wy = 0.0f;
    PortBottomScreenToWorld(layout.mapViewport, ox, oy, g_uiState.mapRange, sinH, cosH, (float)g_uiState.releaseX,
                            (float)g_uiState.releaseY, &wx, &wy);
    FrontEndMenuManager.m_field2c =
        CRadar::SetCoordBlip(BLIPTYPE_COORDS, CVector(wx, wy, 0.0f), 0, BLIPDISPLAY_BLIPONLY, (Char *)"CODEWAY");
    if (FrontEndMenuManager.m_field2c != 0)
        CRadar::SetBlipSprite(FrontEndMenuManager.m_field2c, RADAR_SPRITE_WAYPOINT);
    SyncLiveInteractionFlags();
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
}

void HandleClearWaypoint()
{
    if (FrontEndMenuManager.m_field2c == 0)
        return;
    CRadar::ClearBlip(FrontEndMenuManager.m_field2c);
    FrontEndMenuManager.m_field2c = 0;
    SyncLiveInteractionFlags();
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
}

void HandleRadioCycle()
{
    if (!FindPlayerPed() || !FindPlayerVehicle())
        return;
    tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
    if (!settings || settings->RadioType != AE_RADIO)
        return;

    if (!AudioEngine.IsRadioRetuneInProgress() && !g_radioPendingTarget)
        g_radioTargetStation = AudioEngine.GetCurrentRadioStationID();
    if (g_radioTargetStation < RS_CLASSIC_HIP_HOP || g_radioTargetStation > RS_OFF)
        g_radioTargetStation = AudioEngine.GetCurrentRadioStationID();

    int next = (int)g_radioTargetStation + 1;
    if (next == RS_MP3)
        next = RS_OFF;
    if (next >= NUM_RADIO_STATIONS || next < RS_CLASSIC_HIP_HOP)
        next = RS_CLASSIC_HIP_HOP;

    g_radioTargetStation = (int8)next;
    g_radioPendingTarget = true;
    AudioEngine.RetuneRadio(g_radioTargetStation);
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
}

void ExecuteAction(PortBottomAction action)
{
    if (action == PORT_BOTTOM_ACT_NONE)
        return;

    if (PortBottomApplyStateAction(g_uiState, action)) {
        if (action == PORT_BOTTOM_ACT_OPEN_DIAG || action == PORT_BOTTOM_ACT_EXIT_DIAG)
            PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        return;
    }

    switch (action) {
    case PORT_BOTTOM_ACT_MAP_TAP:
        HandleMapTap();
        break;
    case PORT_BOTTOM_ACT_CLEAR_WP:
        HandleClearWaypoint();
        break;
    case PORT_BOTTOM_ACT_WEAPON_PREV:
        CPad::PortQueueTouchWeaponCycle(-1);
        break;
    case PORT_BOTTOM_ACT_WEAPON_NEXT:
        CPad::PortQueueTouchWeaponCycle(1);
        break;
    case PORT_BOTTOM_ACT_RADIO_NEXT:
        HandleRadioCycle();
        break;
    default:
        break;
    }
}

void DrawWeaponBlock(const PortBottomLayout &layout, CPlayerPed *ped)
{
    PortBottomRect prevRect;
    PortBottomRect iconHit;
    PortBottomRect nextRect;
    if (!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_PREV, &prevRect) ||
        !PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_ICON, &iconHit) ||
        !PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_NEXT, &nextRect)) {
        return;
    }

    if (IsHitPressed(PORT_BOTTOM_HIT_WEAPON_PREV, prevRect))
        DrawPressedFill(prevRect);
    if (IsHitPressed(PORT_BOTTOM_HIT_WEAPON_ICON, iconHit))
        DrawPressedFill(iconHit);
    if (IsHitPressed(PORT_BOTTOM_HIT_WEAPON_NEXT, nextRect))
        DrawPressedFill(nextRect);

    const CRGBA &prevCol = IsHitPressed(PORT_BOTTOM_HIT_WEAPON_PREV, prevRect) ? COL_TEXT_PRIMARY : COL_TEXT_MUTED;
    const CRGBA &nextCol = IsHitPressed(PORT_BOTTOM_HIT_WEAPON_NEXT, nextRect) ? COL_TEXT_PRIMARY : COL_TEXT_MUTED;
    PrintAsciiFit(0.5f * (float)(prevRect.x0 + prevRect.x1), (float)(prevRect.y0 + 18), 0.32f, 0.60f,
                  FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, prevCol, "<", 24.0f);
    PrintAsciiFit(0.5f * (float)(nextRect.x0 + nextRect.x1), (float)(nextRect.y0 + 18), 0.32f, 0.60f,
                  FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, nextCol, ">", 24.0f);

    eWeaponType weaponType = ped->GetWeapon()->GetWeaponType();
    CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weaponType, WEAPONSKILL_STD);
    bool drewIcon = false;
    const float ix0 = (float)layout.weaponIconRect.x0;
    const float iy0 = (float)layout.weaponIconRect.y0;
    const float ix1 = (float)layout.weaponIconRect.x1;
    const float iy1 = (float)layout.weaponIconRect.y1;

    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);

    if (info && info->m_modelId > 0) {
        CBaseModelInfo *modelInfo = CModelInfo::GetModelInfo(info->m_modelId);
        RwTexDictionary *txd = modelInfo ? CTxdStore::GetTxd(modelInfo->GetTexDictionary()) : NULL;
        RwTexture *tex =
            txd ? RwTexDictionaryFindHashNamedTexture(txd, CKeyGen::AppendStringToKey(modelInfo->GetHashKey(), "ICON"))
                : NULL;
        if (tex && RwTextureGetRaster(tex)) {
            RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(tex));
            CSprite2d::SetVertices(CRect(ix0, iy0, ix1, iy1), CRGBA(255, 255, 255, 255), CRGBA(255, 255, 255, 255),
                                   CRGBA(255, 255, 255, 255), CRGBA(255, 255, 255, 255));
            RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPETRIFAN, CSprite2d::maVertices, 4);
            drewIcon = true;
        }
    } else if (CHud::Sprites[HUD_FIST].mpTexture) {
        CHud::Sprites[HUD_FIST].Draw(CRect(ix0, iy0, ix1, iy1), CRGBA(255, 255, 255, 255));
        drewIcon = true;
    }

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    const float iconCenterX = 0.5f * (float)(iconHit.x0 + iconHit.x1);
    if (!drewIcon) {
        PrintAsciiFit(iconCenterX, 0.5f * (iy0 + iy1) - 6.0f, 0.32f, 0.60f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true,
                      0, COL_TEXT_PRIMARY, "FIST", (float)(iconHit.x1 - iconHit.x0));
    }

    Int32 nAmmo = ped->GetWeapon()->m_nAmmoTotal;
    CWeaponInfo *skillInfo = CWeaponInfo::GetWeaponInfo(weaponType, ped->GetWeaponSkill());
    Int32 nClipSize = skillInfo ? skillInfo->m_nAmmo : 0;
    char ammoText[24];
    ammoText[0] = '\0';

    bool showAmmo = weaponType != WEAPONTYPE_UNARMED && weaponType != WEAPONTYPE_DETONATOR &&
                    (weaponType < WEAPONTYPE_DILDO1 || weaponType >= WEAPONTYPE_GRENADE) &&
                    weaponType != WEAPONTYPE_PARACHUTE && info && info->GetWeaponFireType() != FIRETYPE_USE &&
                    info->m_nWeaponSlot > WEAPONSLOT_TYPE_MELEE && !CDarkel::FrenzyOnGoing();
    if (showAmmo) {
        Int32 spare = nAmmo - ped->GetWeapon()->GetWeaponAmmoInClip();
        if (spare >= HUD_MAX_AMMO_SHOWN || nAmmo >= HUD_MAX_AMMO_SHOWN) {
            strcpy(ammoText, "INF");
        } else if (nClipSize > 1 && nClipSize < HUD_NO_CLIP_SIZE) {
            if (weaponType == WEAPONTYPE_FLAMETHROWER)
                sprintf(ammoText, "%d-%d", spare / HUD_FLAMETHROWER_AMMO_SCALE,
                        ped->GetWeapon()->GetWeaponAmmoInClip() / HUD_FLAMETHROWER_AMMO_SCALE);
            else
                sprintf(ammoText, "%d-%d", spare, ped->GetWeapon()->GetWeaponAmmoInClip());
        } else {
            sprintf(ammoText, "%d", (int)nAmmo);
        }
    }

    if (ammoText[0]) {
        PrintAsciiFit(iconCenterX, (float)layout.weaponIconRect.y1, 0.32f, 0.60f, FO_FONT_STYLE_STANDARD, FO_CENTRE,
                      true, 0, COL_OXYGEN, ammoText, (float)(iconHit.x1 - iconHit.x0));
    }
}

void DrawHudElements(const PortBottomLayout &layout, CPlayerPed *ped)
{
    DrawWeaponBlock(layout, ped);

    float maxHealth = CWorld::Players[CWorld::PlayerInFocus].MaxHealth;
    if (maxHealth < 1.0f)
        maxHealth = 100.0f;
    float healthPct = ped->m_nHealth / maxHealth;
    bool flashLowHealth =
        (CHud::m_ItemToFlash == HUD_FLASH_HEALTH) || ((Int16)ped->m_nHealth < HUD_HEALTH_FLASH_LEVEL);
    DrawStatusBar(layout.healthBar, healthPct, COL_HEALTH_NEG, flashLowHealth);

    float maxArmour = (float)CWorld::Players[CWorld::PlayerInFocus].MaxArmour;
    if (maxArmour > 0.0f && ped->m_nArmour > 0.0f) {
        float armourPct = ped->m_nArmour / maxArmour;
        DrawStatusBar(layout.armourBar, armourPct, COL_TEXT_PRIMARY, CHud::m_ItemToFlash == HUD_FLASH_ARMOUR);
    }

    float maxBreath = CStats::GetFatAndMuscleModifier(STAT_MODIFIER_BREATH_UNDERWATER);
    bool breathInWater = ped->GetPedIntelligence()->GetTaskSwim() != NULL ||
                         (ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle &&
                          ped->m_pMyVehicle->m_nPhysicalFlags.bIsInWater &&
                          ped->m_pMyVehicle->m_nVehicleFlags.bIsDrowning);
    bool showBreath = breathInWater || (maxBreath > 0.0f && ped->GetPlayerData()->m_fBreath < maxBreath) ||
                      (CTimer::GetTimeInMilliseconds() - CHud::m_LastBreathTime < HUD_BREATH_LINGER_TIME);
    if (showBreath && maxBreath > 0.0f) {
        float breathPct = ped->GetPlayerData()->m_fBreath / maxBreath;
        DrawStatusBar(layout.oxygenBar, breathPct, COL_OXYGEN, CHud::m_ItemToFlash == HUD_FLASH_BREATH);
    }

    char clockText[16];
    sprintf(clockText, "%02d:%02d", CClock::GetGameClockHours(), CClock::GetGameClockMinutes());
    PrintAsciiFit((float)layout.clockRect.x1, (float)layout.clockRect.y0, 0.45f, 0.90f, FO_FONT_STYLE_HEADING,
                  FO_RIGHT, false, 1, COL_TEXT_PRIMARY, clockText,
                  (float)(layout.clockRect.x1 - layout.clockRect.x0));

    char moneyText[24];
    Int32 cash = CWorld::Players[CWorld::PlayerInFocus].DisplayScore;
    CRGBA cashCol = cash >= 0 ? COL_CASH_POS : COL_HEALTH_NEG;
    if (cash >= 0)
        sprintf(moneyText, "$%08d", ABS(cash));
    else
        sprintf(moneyText, "-$%07d", ABS(cash));
    float cashSx = (layout.view == PORT_BOTTOM_VIEW_PANORAMA) ? 0.30f : 0.34f;
    float cashSy = (layout.view == PORT_BOTTOM_VIEW_PANORAMA) ? 0.80f : 0.90f;
    PrintAsciiFit((float)layout.cashRect.x1, (float)layout.cashRect.y0, cashSx, cashSy, FO_FONT_STYLE_HEADING,
                  FO_RIGHT, false, 1, cashCol, moneyText, (float)(layout.cashRect.x1 - layout.cashRect.x0));

    Int32 wanted = FindPlayerWanted() ? FindPlayerWanted()->m_WantedLevel : 0;
    Int32 parole = FindPlayerWanted() ? FindPlayerWanted()->m_WantedLevelBeforeParole : 0;
    bool flashWanted =
        FindPlayerWanted() &&
        (CTimer::GetTimeInMilliseconds() - FindPlayerWanted()->m_LastTimeWantedLevelChanged <= HUD_WANTED_FLASH_TIME);
    char starAscii[2] = {']', '\0'};
    for (int i = 0; i < PORT_BOTTOM_WANTED_STARS; i++) {
        int starSlot = PORT_BOTTOM_WANTED_STARS - 1 - i;
        CRGBA starColor = COL_TRACK_DIVIDER;
        if (wanted > starSlot) {
            if (!flashWanted || FLASH_EVERY_N_FRAME(4))
                starColor = COL_GOLD;
        } else if (parole > starSlot && FLASH_EVERY_N_FRAME(4)) {
            starColor = COL_PAROLE;
        }
        PrintAsciiFit((float)layout.starCenterX[i], (float)layout.starY, 0.36f, 0.70f, FO_FONT_STYLE_BANK, FO_CENTRE,
                      true, 1, starColor, starAscii, 20.0f);
    }
}

void DrawRadioStationText(const PortBottomLayout &layout, const char *gxtText, const CRGBA &color)
{
    if (!gxtText || !gxtText[0])
        return;

    const float scaleX = 0.30f;
    const float scaleY = 0.60f;
    ConfigureFont(scaleX, scaleY, FO_FONT_STYLE_SPACEAGE, FO_CENTRE, true, 0, color);
    char buf[96];
    int len = 0;
    while (gxtText[len] && len < (int)sizeof(buf) - 1) {
        buf[len] = gxtText[len];
        len++;
    }
    buf[len] = '\0';

    float maxW = (float)layout.radioMaxWidth;
    float singleWidth = CFont::GetStringWidth(buf, true, false);
    if (singleWidth <= maxW) {
        CFont::PrintString((float)layout.radioSingleCenterX, (float)layout.radioSingleY, buf);
        return;
    }

    // Wrap long station titles into two balanced lines before shrinking scale.
    int bestSplit = -1;
    int bestDist = len + 1;
    int mid = len / 2;
    for (int i = 1; i < len - 1; i++) {
        if (buf[i] == ' ') {
            int dist = i > mid ? i - mid : mid - i;
            if (dist < bestDist) {
                bestDist = dist;
                bestSplit = i;
            }
        }
    }

    if (bestSplit > 0) {
        buf[bestSplit] = '\0';
        const char *line1 = buf;
        const char *line2 = buf + bestSplit + 1;
        PrintGxtFit((float)layout.radioLine1X, (float)layout.radioLine1Y, scaleX, scaleY, FO_FONT_STYLE_SPACEAGE,
                    FO_LEFT, true, 0, color, line1, maxW);
        PrintGxtFit((float)layout.radioLine2X, (float)layout.radioLine2Y, scaleX, scaleY, FO_FONT_STYLE_SPACEAGE,
                    FO_LEFT, true, 0, color, line2, maxW);
        return;
    }

    PrintGxtFit((float)layout.radioSingleCenterX, (float)layout.radioSingleY, scaleX, scaleY, FO_FONT_STYLE_SPACEAGE,
                FO_CENTRE, true, 0, color, buf, maxW);
}

void DrawRadioSlot(const PortBottomLayout &layout)
{
    CVehicle *veh = FindPlayerPed() ? FindPlayerVehicle() : NULL;
    if (!veh) {
        g_radioPendingTarget = false;
        return;
    }

    tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
    bool tunable = settings && settings->RadioType == AE_RADIO;
    if (tunable) {
        if (IsHitPressed(PORT_BOTTOM_HIT_RADIO_CARD, layout.radioRect))
            DrawPressedFill(layout.radioRect);
        if (!AudioEngine.IsRadioRetuneInProgress())
            g_radioPendingTarget = false;
        int8 station = g_radioPendingTarget ? g_radioTargetStation : AudioEngine.GetCurrentRadioStationID();
        const char *stationName = (const char *)AudioEngine.GetRadioStationName(station);
        if (stationName && stationName[0]) {
            bool retuning = g_radioPendingTarget || AudioEngine.IsRadioRetuneInProgress();
            const CRGBA &col = (station == RS_OFF) ? COL_TEXT_MUTED : (retuning ? COL_GOLD : COL_TEXT_PRIMARY);
            DrawRadioStationText(layout, stationName, col);
        } else {
            char gxtBuf[24];
            AsciiToGxtChar("RADIO OFF", gxtBuf);
            DrawRadioStationText(layout, gxtBuf, COL_TEXT_MUTED);
        }
    } else {
        const char *msg = (settings && settings->RadioType == AE_RADIO_ES) ? "POLICE RADIO" : "NO RADIO";
        char gxtBuf[24];
        AsciiToGxtChar(msg, gxtBuf);
        DrawRadioStationText(layout, gxtBuf, COL_TEXT_MUTED);
    }
}

void DrawDistrictAndRange(const PortBottomLayout &layout, const CRGBA &rangeColor, int8 rangeEdge, bool showDistrict)
{
    if (showDistrict) {
        const char *zoneName = GetActiveZoneName();
        if (zoneName && zoneName[0]) {
            PrintGxtFit((float)layout.districtX, (float)layout.districtY, 0.50f, 0.90f, FO_FONT_STYLE_BANK, FO_LEFT,
                        true, 1, COL_GOLD, zoneName, (float)layout.districtMaxWidth);
        } else {
            PrintAsciiFit((float)layout.districtX, (float)layout.districtY, 0.50f, 0.90f, FO_FONT_STYLE_BANK, FO_LEFT,
                          true, 1, COL_GOLD, "SAN ANDREAS", (float)layout.districtMaxWidth);
        }
    }

    char zoomText[16];
    sprintf(zoomText, "%dm", (int)(g_uiState.mapRange + 0.5f));
    uint8 align = layout.rangeRightAlign ? FO_RIGHT : FO_LEFT;
    PrintAsciiFit((float)layout.rangeX, (float)layout.rangeY, 0.28f, 0.55f, FO_FONT_STYLE_STANDARD, align, true,
                  rangeEdge, rangeColor, zoomText, (float)layout.rangeMaxWidth);
}

void DrawSplitFooter(const PortBottomLayout &layout)
{
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "MAP", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawRadioSlot(layout);
}

void DrawMapViewport(const PortBottomLayout &layout, float blipHalfSize)
{
    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);
    CRect mapRect((float)layout.mapViewport.x0, (float)layout.mapViewport.y0, (float)layout.mapViewport.x1,
                  (float)layout.mapViewport.y1);
    CRadar::PortRenderBottomMap(mapRect, CVector2D(ox, oy), g_uiState.mapRange, g_uiState.rotateWithCamera,
                                 blipHalfSize);
}

void DrawFullMapView(const PortBottomLayout &layout)
{
    DrawMapViewport(layout, 6.0f);
    DrawDistrictAndRange(layout, COL_TEXT_PRIMARY, 1, true);

    const PortBottomRect &pill = layout.footerRect;
    DrawSolidRect(pill.x0, pill.y0, pill.x1, pill.y1, COL_BG_WARM_BLACK);
    DrawSolidRect(pill.x0, pill.y0, pill.x1, pill.y0 + 1, COL_TRACK_DIVIDER);
    DrawSolidRect(pill.x1 - 1, pill.y0, pill.x1, pill.y1, COL_TRACK_DIVIDER);

    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    if (g_uiState.waypointActive)
        DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CLEAR_WP, "CLEAR", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawDiagButton(layout, true);
}

void DrawSplitOrPanoramaView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    DrawMapViewport(layout, 5.0f);
    DrawDistrictAndRange(layout, COL_TEXT_MUTED, 0, true);
    DrawDiagButton(layout, false);
    DrawHudElements(layout, ped);
    DrawSplitFooter(layout);
}

void DrawExpandedMapView(const PortBottomLayout &layout)
{
    DrawMapViewport(layout, 6.0f);
    DrawDistrictAndRange(layout, COL_TEXT_PRIMARY, 1, false);
    DrawDiagButton(layout, true);

    DrawSolidRect(layout.footerRect.x0, layout.footerRect.y0, layout.footerRect.x1, layout.footerRect.y1,
                  COL_BG_WARM_BLACK);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CLEAR_WP, "CLEAR",
                      g_uiState.waypointActive ? COL_TEXT_PRIMARY : COL_TEXT_MUTED, 0.32f, 0.60f, 0, false,
                      !g_uiState.waypointActive);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "SPLIT", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
}

void DrawPauseOrCutsceneView(const PortBottomLayout &layout)
{
    const char *title = "SAN ANDREAS";
    if (gGameState == GS_PLAYING_GAME) {
        if (FrontEndMenuManager.m_field5c)
            title = "PAUSED";
        else if (CCutsceneMgr::IsCutsceneProcessing() || TheCamera.m_WideScreenOn)
            title = "CUTSCENE";
        else
            title = "LOADING";
    }

    float cx = 0.5f * (float)(layout.statusPanel.x0 + layout.statusPanel.x1);
    PrintAsciiFit(cx, 102.0f, 0.48f, 0.90f, FO_FONT_STYLE_SPACEAGE, FO_CENTRE, true, 1, COL_GOLD, title, 280.0f);
    PrintAsciiFit(cx, 130.0f, 0.28f, 0.55f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, COL_TEXT_MUTED,
                  "TOUCH CONTROLS ACTIVE DURING GAMEPLAY", 280.0f);
    DrawDiagButton(layout, false);
}

}  // namespace

void PortBottomUiInit()
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, GetBottomScreenMode());
    PortBottomStateSetTopHudMode(g_uiState, GetTopHudMode());
    SyncLiveInteractionFlags();
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiSyncState(bool gameplayStarted, bool inGameplayScene, int screenMode, int topHudMode)
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, screenMode);
    PortBottomStateSetTopHudMode(g_uiState, topHudMode);
    g_uiState.gameplayStarted = gameplayStarted;
    g_uiState.inGameplayScene = inGameplayScene;
    SyncLiveInteractionFlags();
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiSetScreenMode(int mode)
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, mode);
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiSetTopHudMode(int mode)
{
    EnsureInitialized();
    PortBottomStateSetTopHudMode(g_uiState, mode);
}

int PortBottomUiGetScreenMode()
{
    EnsureInitialized();
    return g_uiState.screenMode;
}

int PortBottomUiGetTopHudMode()
{
    EnsureInitialized();
    return g_uiState.topHudMode;
}

bool PortBottomUiIsDiagActive()
{
    EnsureInitialized();
    return PortBottomWantsDiagConsole(g_uiState);
}

void PortBottomUiResetForMenu()
{
    EnsureInitialized();
    g_uiState.diagActive = false;
    g_uiState.fullMapOverride = false;
    g_uiState.followPlayer = true;
    g_uiState.rotateWithCamera = true;
    g_uiState.mapRange = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    g_radioPendingTarget = false;
    PortBottomTouchCancel(g_uiState);
    PortBottomStereoThrottleReset(g_stereoThrottle);
}

bool PortHudShouldHideTopRadar()
{
    EnsureInitialized();
    return PortRenderBottomActive() && PortBottomShouldHideTopRadar(g_uiState);
}

bool PortHudShouldHideTopStats()
{
    EnsureInitialized();
    return PortRenderBottomActive() && PortBottomShouldHideTopStats(g_uiState);
}

bool PortBottomUiGetMapStreamWindow(float *outOriginX, float *outOriginY, float *outRange, bool *outRotated,
                                    float *outAspectRatio)
{
    EnsureInitialized();
    PortBottomUiView view = PortBottomResolveView(g_uiState);
    if (!PortBottomViewHasMap(view))
        return false;
    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);

    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, g_uiState.waypointActive, g_uiState.radioTunable, &layout);
    int w = layout.mapViewport.x1 - layout.mapViewport.x0;
    int h = layout.mapViewport.y1 - layout.mapViewport.y0;
    if (outOriginX)
        *outOriginX = ox;
    if (outOriginY)
        *outOriginY = oy;
    if (outRange)
        *outRange = g_uiState.mapRange;
    if (outRotated)
        *outRotated = g_uiState.rotateWithCamera;
    if (outAspectRatio)
        *outAspectRatio = h > 0 ? (float)w / (float)h : 1.0f;
    return true;
}

void PortBottomUiTouchDown(int x, int y)
{
    EnsureInitialized();
    SyncLiveInteractionFlags();
    float sinH = 0.0f;
    float cosH = 1.0f;
    GetHeadingSinCos(g_uiState.rotateWithCamera, &sinH, &cosH);
    PortBottomTouchDown(g_uiState, x, y, sinH, cosH);
}

void PortBottomUiTouchMove(int x, int y)
{
    EnsureInitialized();
    float sinH = 0.0f;
    float cosH = 1.0f;
    GetHeadingSinCos(g_uiState.rotateWithCamera, &sinH, &cosH);
    PortBottomTouchMove(g_uiState, x, y, sinH, cosH);
}

void PortBottomUiTouchUp(int x, int y)
{
    EnsureInitialized();
    SyncLiveInteractionFlags();
    PortBottomAction action = PortBottomTouchUp(g_uiState, x, y);
    ExecuteAction(action);
    if (action != PORT_BOTTOM_ACT_NONE)
        g_uiState.touchActionCounter++;
}

void PortBottomUiTouchCancel()
{
    EnsureInitialized();
    PortBottomTouchCancel(g_uiState);
}

void PortBottomUiRender()
{
    EnsureInitialized();
    if (!PortRenderBottomReady()) {
        PortBottomStereoThrottleReset(g_stereoThrottle);
        return;
    }

    SyncLiveInteractionFlags();
    PortBottomUiView view = PortBottomResolveView(g_uiState);
    CPlayerPed *ped = FindPlayerPed();
    if (PortRenderStereoActive()) {
        PortBottomStereoFingerprint fp = BuildStereoFingerprint(view, ped);
        if (!PortBottomStereoShouldRender(g_stereoThrottle, true, fp))
            return;
    } else {
        PortBottomStereoThrottleReset(g_stereoThrottle);
    }

    // Flush any queued top-screen 2D work before switching projection to 320x240.
    CSprite2d::RenderVertexBuffer();
    CFont::RenderFontBuffer();
    CSprite::FlushSpriteBuffer();

    const float savedScaleX = CSprite2d::ms_fScreenXScale;
    const float savedOffsetX = CSprite2d::ms_fScreenXOffset;
    CSprite2d::ms_fScreenXScale = 1.0f;
    CSprite2d::ms_fScreenXOffset = 0.0f;

    if (!PortRenderBeginBottom()) {
        PortBottomStereoThrottleReset(g_stereoThrottle);
        CSprite2d::ms_fScreenXScale = savedScaleX;
        CSprite2d::ms_fScreenXOffset = savedOffsetX;
        return;
    }

    const CFontDetails savedFont = CFont::GetDetails();
    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, g_uiState.waypointActive, g_uiState.radioTunable, &layout);

    if (view == PORT_BOTTOM_VIEW_FULL_MAP && ped) {
        DrawFullMapView(layout);
    } else if ((view == PORT_BOTTOM_VIEW_GROVE_SPLIT || view == PORT_BOTTOM_VIEW_PANORAMA) && ped) {
        DrawSplitOrPanoramaView(layout, ped);
    } else if (view == PORT_BOTTOM_VIEW_EXPANDED_MAP && ped) {
        DrawExpandedMapView(layout);
    } else if (view != PORT_BOTTOM_VIEW_NONE) {
        DrawPauseOrCutsceneView(layout);
    }

    CSprite2d::RenderVertexBuffer();
    CFont::RenderFontBuffer();
    CSprite::FlushSpriteBuffer();
    CFont::SetDetails(savedFont);

    PortRenderEndBottom();
    CSprite2d::ms_fScreenXScale = savedScaleX;
    CSprite2d::ms_fScreenXOffset = savedOffsetX;
}
