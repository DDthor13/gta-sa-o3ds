#include <3ds.h>
#include <rwcore.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bottom_ui_3ds.h"
#include "render_3ds.h"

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

const CRGBA COL_CARD_BG(18, 22, 30, 255);
const CRGBA COL_SUBCARD_BG(26, 32, 44, 255);
const CRGBA COL_BTN_BG(32, 42, 58, 255);
const CRGBA COL_BTN_ACTIVE_BG(36, 74, 114, 255);
const CRGBA COL_BTN_PRESSED_BG(66, 122, 184, 255);
const CRGBA COL_BORDER_ACCENT(114, 172, 224, 255);
const CRGBA COL_BORDER_SUBTLE(62, 82, 108, 255);
const CRGBA COL_TEXT_PRIMARY(238, 242, 248, 255);
const CRGBA COL_TEXT_MUTED(156, 170, 192, 255);
const CRGBA COL_TEXT_ACCENT(142, 198, 248, 255);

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

void GetLiveOrigin(float *outX, float *outY);

PortBottomStereoFingerprint BuildStereoFingerprint(PortBottomUiView view, CPlayerPed *ped)
{
    PortBottomStereoFingerprint fp;
    memset(&fp, 0, sizeof(fp));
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

    if (view == PORT_BOTTOM_VIEW_SPLIT && ped) {
        CWeapon *weapon = ped->GetWeapon();
        fp.weaponType = (int)weapon->GetWeaponType() | (CDarkel::FrenzyOnGoing() ? 0x10000 : 0);
        fp.ammoTotal = (int)weapon->m_nAmmoTotal;
        fp.ammoInClip = (int)weapon->GetWeaponAmmoInClip();

        fp.health = (int)(ped->m_nHealth + 0.5f);
        fp.armour = (int)(ped->m_nArmour + 0.5f);
        fp.lowHealthFlash = ((Int16)ped->m_nHealth < HUD_HEALTH_FLASH_LEVEL) ? (FLASH_EVERY_N_FRAME(8) ? 2 : 1) : 0;

        float maxBreath = CStats::GetFatAndMuscleModifier(STAT_MODIFIER_BREATH_UNDERWATER);
        bool breathInWater = ped->GetPedIntelligence()->GetTaskSwim() != NULL ||
                             (ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle &&
                              ped->m_pMyVehicle->m_nPhysicalFlags.bIsInWater &&
                              ped->m_pMyVehicle->m_nVehicleFlags.bIsDrowning);
        bool showBreath = breathInWater || (maxBreath > 0.0f && ped->GetPlayerData()->m_fBreath < maxBreath) ||
                          (CTimer::GetTimeInMilliseconds() - CHud::m_LastBreathTime < HUD_BREATH_LINGER_TIME);
        float breathPct = (showBreath && maxBreath > 0.0f) ? (ped->GetPlayerData()->m_fBreath / maxBreath) : 0.0f;
        fp.breathScaled = (int)(breathPct * 100.0f + 0.5f);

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
        } else {
            fp.radioStatePacked = (int)CClock::CurrentDay & 0xff;
        }
    }
    return fp;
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

void DrawSolidRect(int x0, int y0, int x1, int y1, const CRGBA &color)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, color.alpha < 255 ? (void *)TRUE : (void *)FALSE);
    CSprite2d::DrawRect(CRect((float)x0, (float)y0, (float)x1, (float)y1), color);
}

void DrawBorder(const PortBottomRect &r, const CRGBA &border)
{
    DrawSolidRect(r.x0, r.y0, r.x1, r.y0 + 1, border);
    DrawSolidRect(r.x0, r.y1 - 1, r.x1, r.y1, border);
    DrawSolidRect(r.x0, r.y0 + 1, r.x0 + 1, r.y1 - 1, border);
    DrawSolidRect(r.x1 - 1, r.y0 + 1, r.x1, r.y1 - 1, border);
}

void DrawPanel(const PortBottomRect &r, const CRGBA &fill, const CRGBA &border)
{
    DrawSolidRect(r.x0, r.y0, r.x1, r.y1, fill);
    DrawBorder(r, border);
}

void ConfigureFont(float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional, const CRGBA &color)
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
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(color);
}

void PrintGxtFit(float x, float y, float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional,
                 const CRGBA &color, const char *gxtText, float maxWidth)
{
    if (!gxtText || !gxtText[0])
        return;
    ConfigureFont(scaleX, scaleY, style, orientation, proportional, color);
    char buf[96];
    int i = 0;
    while (gxtText[i] && i < (int)sizeof(buf) - 1) {
        buf[i] = gxtText[i];
        i++;
    }
    buf[i] = '\0';
    if (maxWidth > 0.0f) {
        while (i > 1 && CFont::GetStringWidth(buf, proportional ? true : false, false) > maxWidth)
            buf[--i] = '\0';
    }
    CFont::PrintString(x, y, buf);
}

void PrintAsciiFit(float x, float y, float scaleX, float scaleY, uint8 style, uint8 orientation, bool proportional,
                   const CRGBA &color, const char *asciiText, float maxWidth)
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
    PrintGxtFit(x, y, scaleX, scaleY, style, orientation, proportional, color, gxtBuf, maxWidth);
}

void DrawButton(const PortBottomLayout &layout, PortBottomHitId id, const char *label, bool activeToggle)
{
    PortBottomRect r;
    if (!PortBottomFindButtonRect(layout, id, &r))
        return;
    bool pressed = g_uiState.pointerDown && g_uiState.pressedHit == id &&
                   PortBottomRectContains(r, g_uiState.lastX, g_uiState.lastY);
    const CRGBA &bg = pressed ? COL_BTN_PRESSED_BG : (activeToggle ? COL_BTN_ACTIVE_BG : COL_BTN_BG);
    const CRGBA &border = (pressed || activeToggle) ? COL_BORDER_ACCENT : COL_BORDER_SUBTLE;
    DrawPanel(r, bg, border);

    float cx = 0.5f * (float)(r.x0 + r.x1);
    float ty = (float)r.y0 + 5.0f;
    float maxW = (float)(r.x1 - r.x0 - 4);
    PrintAsciiFit(cx, ty, 0.27f, 0.50f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, COL_TEXT_PRIMARY, label, maxW);
}

void DrawBarRow(int x, int y, int w, int h, const char *label, float value01, const CRGBA &fillColor, bool flashLow)
{
    if (value01 < 0.0f)
        value01 = 0.0f;
    if (value01 > 1.0f)
        value01 = 1.0f;

    PrintAsciiFit((float)x, (float)(y + 1), 0.24f, 0.44f, FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_MUTED,
                  label, 28.0f);

    const int barX = x + 30;
    const int barW = w - 30;
    const int barY = y + 2;
    const int barH = h - 4;
    if (barW <= 4 || barH <= 3)
        return;

    CRGBA border(0, 0, 0, 255);
    DrawSolidRect(barX, barY, barX + barW, barY + barH, border);
    int innerW = barW - 2;
    int innerH = barH - 2;
    CRGBA trackColor((uint8)(fillColor.red / 4), (uint8)(fillColor.green / 4), (uint8)(fillColor.blue / 4), 255);
    DrawSolidRect(barX + 1, barY + 1, barX + 1 + innerW, barY + 1 + innerH, trackColor);

    if (!flashLow || FLASH_EVERY_N_FRAME(8)) {
        int fillW = (int)((float)innerW * value01 + 0.5f);
        if (fillW > 0)
            DrawSolidRect(barX + 1, barY + 1, barX + 1 + fillW, barY + 1 + innerH, fillColor);
    }
}

void HandleMapTap()
{
    if (CTheScripts::HideAllFrontEndMapBlips || CTheScripts::bPlayerIsOffTheMap)
        return;

    PortBottomUiView view = PortBottomResolveView(g_uiState);
    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, &layout);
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
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
}

void HandleClearWaypoint()
{
    if (FrontEndMenuManager.m_field2c == 0)
        return;
    CRadar::ClearBlip(FrontEndMenuManager.m_field2c);
    FrontEndMenuManager.m_field2c = 0;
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
        if (action == PORT_BOTTOM_ACT_TOGGLE_TOP_HUD)
            SetTopHudMode(g_uiState.topHudMode);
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

void DrawWeaponCard(const PortBottomLayout &layout, CPlayerPed *ped)
{
    DrawPanel(layout.weaponCard, COL_SUBCARD_BG, COL_BORDER_SUBTLE);
    DrawButton(layout, PORT_BOTTOM_HIT_WEAPON_PREV, "<", false);
    DrawButton(layout, PORT_BOTTOM_HIT_WEAPON_NEXT, ">", false);

    PortBottomRect iconCard;
    if (!PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_WEAPON_ICON, &iconCard))
        return;
    bool pressed = g_uiState.pointerDown && g_uiState.pressedHit == PORT_BOTTOM_HIT_WEAPON_ICON &&
                   PortBottomRectContains(iconCard, g_uiState.lastX, g_uiState.lastY);
    if (pressed)
        DrawSolidRect(iconCard.x0 + 1, iconCard.y0 + 1, iconCard.x1 - 1, iconCard.y1 - 1, COL_BTN_PRESSED_BG);

    eWeaponType weaponType = ped->GetWeapon()->GetWeaponType();
    CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weaponType, WEAPONSKILL_STD);
    bool drewIcon = false;
    const float ix0 = 236.0f;
    const float iy0 = 10.0f;
    const float ix1 = 266.0f;
    const float iy1 = 40.0f;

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
    if (!drewIcon)
        PrintAsciiFit(251.0f, 19.0f, 0.28f, 0.52f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, COL_TEXT_PRIMARY, "FIST",
                      60.0f);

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
    } else if (weaponType == WEAPONTYPE_UNARMED) {
        strcpy(ammoText, "MELEE");
    }

    if (ammoText[0]) {
        PrintAsciiFit(251.0f, 41.0f, 0.25f, 0.45f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true,
                      HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE), ammoText, 62.0f);
    }
}

void DrawHudColumn(const PortBottomLayout &layout, CPlayerPed *ped)
{
    DrawPanel(layout.rightCard, COL_CARD_BG, COL_BORDER_ACCENT);
    DrawWeaponCard(layout, ped);

    // Health, Armor, and Breath bars
    const int x = layout.barsBlock.x0;
    const int w = layout.barsBlock.x1 - layout.barsBlock.x0;
    int y = layout.barsBlock.y0;
    float maxHealth = CWorld::Players[CWorld::PlayerInFocus].MaxHealth;
    if (maxHealth < 1.0f)
        maxHealth = 100.0f;
    float healthPct = ped->m_nHealth / maxHealth;
    DrawBarRow(x, y, w, 16, "HP", healthPct, HudColour.GetRGBA(HUD_COLOUR_RED),
               (Int16)ped->m_nHealth < HUD_HEALTH_FLASH_LEVEL);

    y += 17;
    float maxArmour = (float)CWorld::Players[CWorld::PlayerInFocus].MaxArmour;
    float armourPct = (maxArmour > 0.0f && ped->m_nArmour > 1.0f) ? (ped->m_nArmour / maxArmour) : 0.0f;
    DrawBarRow(x, y, w, 16, "ARM", armourPct, CRGBA(210, 218, 226, 255), false);

    y += 17;
    float maxBreath = CStats::GetFatAndMuscleModifier(STAT_MODIFIER_BREATH_UNDERWATER);
    bool breathInWater = ped->GetPedIntelligence()->GetTaskSwim() != NULL ||
                         (ped->m_nPedFlags.bInVehicle && ped->m_pMyVehicle &&
                          ped->m_pMyVehicle->m_nPhysicalFlags.bIsInWater &&
                          ped->m_pMyVehicle->m_nVehicleFlags.bIsDrowning);
    bool showBreath = breathInWater || (maxBreath > 0.0f && ped->GetPlayerData()->m_fBreath < maxBreath) ||
                      (CTimer::GetTimeInMilliseconds() - CHud::m_LastBreathTime < HUD_BREATH_LINGER_TIME);
    float breathPct = (showBreath && maxBreath > 0.0f) ? (ped->GetPlayerData()->m_fBreath / maxBreath) : 0.0f;
    DrawBarRow(x, y, w, 16, "AIR", breathPct, HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE), false);

    // Clock & Cash
    char clockText[16];
    sprintf(clockText, "%02d:%02d", CClock::GetGameClockHours(), CClock::GetGameClockMinutes());
    PrintAsciiFit((float)layout.clockCashBlock.x0 + 2.0f, (float)layout.clockCashBlock.y0 + 3.0f, 0.30f, 0.56f,
                  FO_FONT_STYLE_HEADING, FO_LEFT, false, HudColour.GetRGBA(HUD_COLOUR_WHITE), clockText, 44.0f);

    char moneyText[24];
    Int32 cash = CWorld::Players[CWorld::PlayerInFocus].DisplayScore;
    CRGBA cashCol = cash >= 0 ? HudColour.GetRGBA(HUD_COLOUR_GREEN) : HudColour.GetRGBA(HUD_COLOUR_RED);
    if (cash >= 0)
        sprintf(moneyText, "$%08d", ABS(cash));
    else
        sprintf(moneyText, "-$%07d", ABS(cash));
    PrintAsciiFit((float)layout.clockCashBlock.x1 - 2.0f, (float)layout.clockCashBlock.y0 + 3.0f, 0.30f, 0.56f,
                  FO_FONT_STYLE_HEADING, FO_RIGHT, false, cashCol, moneyText, 76.0f);

    // Wanted Stars (6 stars centered)
    Int32 wanted = FindPlayerWanted() ? FindPlayerWanted()->m_WantedLevel : 0;
    Int32 parole = FindPlayerWanted() ? FindPlayerWanted()->m_WantedLevelBeforeParole : 0;
    bool flashWanted =
        FindPlayerWanted() &&
        (CTimer::GetTimeInMilliseconds() - FindPlayerWanted()->m_LastTimeWantedLevelChanged <= HUD_WANTED_FLASH_TIME);
    char starAscii[2] = {']', '\0'};
    float starStartX = (float)layout.wantedBlock.x0 + 11.0f;
    for (int i = 0; i < HUD_NUM_WANTED_STARS; i++) {
        float sx = starStartX + (float)i * 20.0f;
        CRGBA starColor(52, 60, 74, 255);
        if (wanted > i) {
            if (!flashWanted || FLASH_EVERY_N_FRAME(4))
                starColor = HudColour.GetRGBA(HUD_COLOUR_YELLOW);
        } else if (parole > i && FLASH_EVERY_N_FRAME(4)) {
            starColor = CRGBA(180, 145, 30, 255);
        }
        PrintAsciiFit(sx, (float)layout.wantedBlock.y0 + 1.0f, 0.36f, 0.64f, FO_FONT_STYLE_BANK, FO_CENTRE, true,
                      starColor, starAscii, 18.0f);
    }

    // Radio tuner card (in vehicle) or Day & District summary (on foot)
    bool pressedRadio = g_uiState.pointerDown && g_uiState.pressedHit == PORT_BOTTOM_HIT_RADIO_CARD &&
                        PortBottomRectContains(layout.radioCard, g_uiState.lastX, g_uiState.lastY);
    CVehicle *veh = FindPlayerVehicle();
    if (veh) {
        tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
        bool tunable = settings && settings->RadioType == AE_RADIO;
        DrawPanel(layout.radioCard, pressedRadio && tunable ? COL_BTN_PRESSED_BG : COL_SUBCARD_BG,
                  tunable ? COL_BORDER_ACCENT : COL_BORDER_SUBTLE);
        PrintAsciiFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 2), 0.24f, 0.44f,
                      FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_ACCENT, tunable ? "RADIO (TAP)" : "RADIO",
                      112.0f);

        if (tunable) {
            if (!AudioEngine.IsRadioRetuneInProgress())
                g_radioPendingTarget = false;
            int8 station = g_radioPendingTarget ? g_radioTargetStation : AudioEngine.GetCurrentRadioStationID();
            const char *stationName = (const char *)AudioEngine.GetRadioStationName(station);
            if (stationName && stationName[0]) {
                PrintGxtFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 16), 0.27f, 0.50f,
                            FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_PRIMARY, stationName, 112.0f);
            } else {
                PrintAsciiFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 16), 0.27f, 0.50f,
                              FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_MUTED, "RADIO OFF", 112.0f);
            }
        } else {
            const char *msg = (settings && settings->RadioType == AE_RADIO_ES) ? "POLICE RADIO" : "NO RADIO";
            PrintAsciiFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 16), 0.27f, 0.50f,
                          FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_MUTED, msg, 112.0f);
        }
    } else {
        g_radioPendingTarget = false;
        DrawPanel(layout.radioCard, COL_SUBCARD_BG, COL_BORDER_SUBTLE);
        char dayKey[16];
        sprintf(dayKey, "DAY_%d", (int)CClock::CurrentDay);
        const char *dayName = TheText.Get(dayKey);
        PrintAsciiFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 2), 0.24f, 0.44f,
                      FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_MUTED, "ON FOOT", 112.0f);
        if (dayName && dayName[0]) {
            PrintGxtFit((float)(layout.radioCard.x0 + 5), (float)(layout.radioCard.y0 + 16), 0.27f, 0.50f,
                        FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_PRIMARY, dayName, 112.0f);
        }
    }

    const char *topHudLabel = (g_uiState.topHudMode == PORT_TOP_HUD_AUTO) ? "TOP:AUTO" : "TOP:ON";
    DrawButton(layout, PORT_BOTTOM_HIT_TOP_HUD_TOGGLE, topHudLabel, g_uiState.topHudMode == PORT_TOP_HUD_AUTO);
    DrawButton(layout, PORT_BOTTOM_HIT_DIAG, "DIAG", false);
}

void DrawSplitView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    DrawPanel(layout.leftCard, COL_CARD_BG, COL_BORDER_ACCENT);

    // Map header: active zone name left, current range readout right
    CVector playerPos = FindPlayerCoors();
    CZone *zone = CTheZones::FindSmallestZoneForPosition(&playerPos, true);
    const char *zoneName = CHud::m_ZoneToPrint;
    if ((!zoneName || !zoneName[0]) && zone)
        zoneName = (const char *)zone->GetTranslatedName();

    if (zoneName && zoneName[0]) {
        PrintGxtFit((float)(layout.mapHeader.x0 + 2), (float)(layout.mapHeader.y0 + 3), 0.27f, 0.48f,
                    FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_PRIMARY, zoneName, 126.0f);
    } else {
        PrintAsciiFit((float)(layout.mapHeader.x0 + 2), (float)(layout.mapHeader.y0 + 3), 0.27f, 0.48f,
                      FO_FONT_STYLE_STANDARD, FO_LEFT, true, COL_TEXT_MUTED, "SAN ANDREAS", 126.0f);
    }

    char zoomText[16];
    sprintf(zoomText, "%dm", (int)(g_uiState.mapRange + 0.5f));
    PrintAsciiFit((float)(layout.mapHeader.x1 - 2), (float)(layout.mapHeader.y0 + 3), 0.25f, 0.48f,
                  FO_FONT_STYLE_STANDARD, FO_RIGHT, true, COL_TEXT_ACCENT, zoomText, 44.0f);

    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);
    CRect mapRect((float)layout.mapViewport.x0, (float)layout.mapViewport.y0, (float)layout.mapViewport.x1,
                  (float)layout.mapViewport.y1);
    CRadar::PortRenderBottomMap(mapRect, CVector2D(ox, oy), g_uiState.mapRange, g_uiState.rotateWithCamera, 5.0f);
    DrawBorder(layout.mapViewport, COL_BORDER_SUBTLE);

    DrawButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", false);
    DrawButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", false);
    DrawButton(layout, PORT_BOTTOM_HIT_CENTER, "CTR", g_uiState.followPlayer);
    DrawButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "FULL", false);

    DrawHudColumn(layout, ped);
}

void DrawFullMapView(const PortBottomLayout &layout)
{
    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);
    CRect mapRect((float)layout.mapViewport.x0, (float)layout.mapViewport.y0, (float)layout.mapViewport.x1,
                  (float)layout.mapViewport.y1);
    CRadar::PortRenderBottomMap(mapRect, CVector2D(ox, oy), g_uiState.mapRange, g_uiState.rotateWithCamera, 6.0f);
    DrawBorder(layout.mapViewport, COL_BORDER_ACCENT);

    // Compact translucent zoom badge at top-right of full map
    DrawSolidRect(layout.mapViewport.x1 - 46, layout.mapViewport.y0 + 2, layout.mapViewport.x1 - 2,
                  layout.mapViewport.y0 + 18, CRGBA(14, 18, 26, 200));
    char zoomText[16];
    sprintf(zoomText, "%dm", (int)(g_uiState.mapRange + 0.5f));
    PrintAsciiFit((float)(layout.mapViewport.x1 - 5), (float)(layout.mapViewport.y0 + 4), 0.25f, 0.46f,
                  FO_FONT_STYLE_STANDARD, FO_RIGHT, true, COL_TEXT_ACCENT, zoomText, 40.0f);

    DrawButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", false);
    DrawButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", false);
    DrawButton(layout, PORT_BOTTOM_HIT_CLEAR_WP, "CLR WP", FrontEndMenuManager.m_field2c != 0);
    DrawButton(layout, PORT_BOTTOM_HIT_CENTER, "CTR", g_uiState.followPlayer);
    DrawButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "HUD", false);
    DrawButton(layout, PORT_BOTTOM_HIT_DIAG, "DIAG", false);
}

void DrawPauseOrCutsceneView(const PortBottomLayout &layout)
{
    DrawPanel(layout.statusPanel, COL_CARD_BG, COL_BORDER_ACCENT);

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
    PrintAsciiFit(cx, (float)(layout.statusPanel.y0 + 46), 0.48f, 0.90f, FO_FONT_STYLE_SPACEAGE, FO_CENTRE, true,
                  COL_TEXT_ACCENT, title, 260.0f);
    PrintAsciiFit(cx, (float)(layout.statusPanel.y0 + 88), 0.30f, 0.54f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true,
                  COL_TEXT_MUTED, "Touch controls active during gameplay", 272.0f);

    DrawButton(layout, PORT_BOTTOM_HIT_DIAG, "DIAG", false);
}

}  // namespace

void PortBottomUiInit()
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, GetBottomScreenMode());
    PortBottomStateSetTopHudMode(g_uiState, GetTopHudMode());
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiSyncState(bool gameplayStarted, bool inGameplayScene, int screenMode, int topHudMode)
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, screenMode);
    PortBottomStateSetTopHudMode(g_uiState, topHudMode);
    g_uiState.gameplayStarted = gameplayStarted;
    g_uiState.inGameplayScene = inGameplayScene;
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
    g_uiState.followPlayer = true;
    g_uiState.rotateWithCamera = true;
    g_uiState.mapRange = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    g_radioPendingTarget = false;
    PortBottomTouchCancel(g_uiState);
    PortBottomStereoThrottleReset(g_stereoThrottle);
}

bool PortBottomUiMapHudActive()
{
    EnsureInitialized();
    return PortRenderBottomActive() && PortBottomIsMapHudSplitActive(g_uiState);
}

bool PortHudTopDeclutterActive()
{
    EnsureInitialized();
    return g_uiState.topHudMode == PORT_TOP_HUD_AUTO && g_uiState.screenMode == PORT_BOTTOM_MODE_MAP_HUD &&
           PortBottomUiMapHudActive();
}

bool PortBottomUiGetMapStreamWindow(float *outOriginX, float *outOriginY, float *outRange, bool *outRotated,
                                    float *outAspectRatio)
{
    EnsureInitialized();
    PortBottomUiView view = PortBottomResolveView(g_uiState);
    if (view != PORT_BOTTOM_VIEW_SPLIT && view != PORT_BOTTOM_VIEW_FULL_MAP)
        return false;
    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);

    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, &layout);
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
    PortBottomGetLayout(view, g_uiState.diagCompiled, &layout);

    if (view == PORT_BOTTOM_VIEW_SPLIT && ped) {
        DrawSplitView(layout, ped);
    } else if (view == PORT_BOTTOM_VIEW_FULL_MAP && ped) {
        DrawFullMapView(layout);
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
