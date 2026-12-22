#include <3ds.h>
#include <rwcore.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bottom_pickers_3ds.h"
#include "bottom_ui_3ds.h"
#include "cheat_keyboard_3ds.h"
#include "frontend_3ds.h"
#include "pool_ui_3ds.h"
#include "render_3ds.h"
#include "ui_typography_3ds.h"
#include "updater_3ds.h"

#include "Animation/CutsceneMgr.h"
#include "Audio/AECutsceneTrackManager.h"
#include "Audio/AEUserRadioTrackManager.h"
#include "Audio/AEVehicleAudioEntity.h"
#include "Audio/AudioEngine.h"
#include "Audio/PC/GameAudioEvents.h"
#include "Audio/RadioStations.h"
#include "Control/darkel.h"
#include "Control/replay.h"
#include "Control/script.h"
#include "Core/Camera.h"
#include "Core/Clock.h"
#include "Core/Game.h"
#include "Core/KeyGen.h"
#include "Core/ModelIds.h"
#include "Core/Pad.h"
#include "Core/Stats.h"
#include "Core/Timer.h"
#include "Core/Wanted.h"
#include "Core/World.h"
#include "Core/player.h"
#include "Core/zones.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Menus.h"
#include "FrontEnd/Radar.h"
#include "FrontEnd/hud.h"
#include "FrontEnd/hud_colour.h"
#include "ModelInfo/ModelInfo.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Peds/PedIntelligence.h"
#include "Peds/PlayerPed.h"
#include "Renderer/Sprite.h"
#include "Renderer/font.h"
#include "Renderer/sprite2d.h"
#include "RwStuff/TxdStore.h"
#include "RwStuff/handy.h"
#include "Text/text.h"
#include "Vehicles/Planes.h"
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
const CRGBA COL_BALL_REACH(206, 206, 200, 255);
const CRGBA COL_OXYGEN(172, 203, 241, 255);
const CRGBA COL_MENU_HEADER_BG(22, 24, 28, 255);
const CRGBA COL_MENU_CARD_BG(24, 24, 22, 255);
const CRGBA COL_PICKER_ACTIVE_BG(44, 38, 22, 255);
const CRGBA COL_MENU_STEEL(74, 90, 107, 255);
const CRGBA COL_MENU_LIGHTBLUE(172, 203, 241, 255);
const CRGBA COL_BADGE_RESTART_BG(92, 40, 28, 255);
const CRGBA COL_BADGE_RESTART_EDGE(215, 110, 75, 255);
const CRGBA COL_BADGE_RESTART_TXT(255, 220, 200, 255);
const CRGBA COL_BADGE_20FPS_BG(88, 66, 20, 255);
const CRGBA COL_BADGE_20FPS_EDGE(226, 192, 99, 255);
const CRGBA COL_BADGE_20FPS_TXT(255, 236, 175, 255);
const CRGBA COL_BADGE_2D_BG(28, 56, 82, 255);
const CRGBA COL_BADGE_2D_EDGE(118, 178, 232, 255);
const CRGBA COL_BADGE_2D_TXT(210, 235, 255, 255);
const CRGBA COL_WARN_BG(56, 36, 12, 255);
const CRGBA COL_WARN_EDGE(234, 174, 62, 255);
const CRGBA COL_WARN_TXT(255, 228, 168, 255);
const CRGBA COL_MAP_SCRIM_BG(14, 14, 16, 185);
const CRGBA COL_MAP_SCRIM_BORDER(64, 58, 48, 210);
const CRGBA COL_INTERIOR_BADGE_BG(22, 22, 20, 220);
const CRGBA COL_HORIZON_SKY(30, 74, 122, 225);
const CRGBA COL_HORIZON_GROUND(92, 62, 34, 225);
const CRGBA COL_HORIZON_LINE(240, 240, 240, 255);
const CRGBA COL_HORIZON_TICK(215, 225, 235, 175);
const CRGBA COL_ALTIMETER_TRACK(28, 28, 30, 225);
const CRGBA COL_ALTIMETER_FILL_LO(172, 203, 241, 210);
const CRGBA COL_ALTIMETER_FILL_HI(226, 192, 99, 220);
const CRGBA COL_ALTIMETER_TICK(145, 145, 150, 200);
const CRGBA COL_GEAR_DN_BG(30, 68, 32, 230);
const CRGBA COL_GEAR_DN_EDGE(92, 184, 88, 255);
const CRGBA COL_GEAR_DN_TXT(184, 242, 176, 255);
const CRGBA COL_GEAR_TR_BG(76, 54, 16, 230);
const CRGBA COL_GEAR_TR_TXT(255, 236, 170, 255);
const CRGBA COL_GEAR_UP_BG(28, 28, 30, 220);
const CRGBA COL_KB_WELL_BG(11, 12, 14, 255);
const CRGBA COL_KB_CHAR_FILL(38, 41, 46, 255);
const CRGBA COL_KB_CHAR_LIGHT(64, 69, 78, 255);
const CRGBA COL_KB_CHAR_SHADE(22, 24, 28, 255);
const CRGBA COL_KB_EDGE(8, 9, 10, 255);
const CRGBA COL_KB_ACTION_FILL(30, 34, 40, 255);
const CRGBA COL_KB_ACTION_LIGHT(54, 60, 70, 255);
const CRGBA COL_KB_ACTION_FADED(23, 25, 28, 255);
const CRGBA COL_KB_PRIMARY_FILL(186, 150, 62, 255);
const CRGBA COL_KB_PRIMARY_LIGHT(232, 200, 110, 255);
const CRGBA COL_KB_PRIMARY_SHADE(132, 104, 38, 255);
const CRGBA COL_KB_PRIMARY_IDLE(58, 48, 24, 255);
const CRGBA COL_KB_HELD_LIGHT(248, 224, 152, 255);
const CRGBA COL_KB_HELD_SHADE(164, 132, 54, 255);
const CRGBA COL_KB_BADGE_FILL(20, 22, 26, 255);
const CRGBA COL_KB_BADGE_RIM(92, 100, 112, 255);
const CRGBA COL_KB_OK_BG(24, 46, 28, 255);
const CRGBA COL_KB_OK_EDGE(92, 184, 88, 255);
const CRGBA COL_KB_OK_TXT(176, 244, 168, 255);
const CRGBA COL_KB_ERR_BG(56, 22, 22, 255);
const CRGBA COL_KB_ERR_EDGE(215, 92, 92, 255);
const CRGBA COL_KB_ERR_TXT(255, 174, 174, 255);

struct AircraftTelemetry {
    PortBottomAircraftTelemetryMode mode;
    float altitudeM;
    float maxAltitudeM;
    float pitchDeg;
    float rollDeg;
    float airspeedKmh;
    PortBottomLandingGearState landingGearState;
};

struct HorizonPt {
    float x;
    float y;
};

PortBottomUiState g_uiState;
bool g_initialized = false;
int8 g_radioTargetStation = RS_OFF;
bool g_radioPendingTarget = false;
PortBottomThrottleState g_bottomThrottle;
PortBottomUiView g_lastRenderedView = PORT_BOTTOM_VIEW_NONE;
u64 g_lastRenderTick = 0;

PortBottomMenuItemId ResolveActiveMenuItem(const char **outFallbackScreen);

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
    PortBottomThrottleReset(g_bottomThrottle);
    g_lastRenderTick = 0;
    g_initialized = true;
}

bool IsPlayerInInterior(CPlayerPed *ped)
{
    return (CGame::currArea != AREA_MAIN_MAP) || (ped && ped->GetAreaCode() != AREA_MAIN_MAP);
}

void SampleAircraftTelemetry(CPlayerPed *ped, AircraftTelemetry *out)
{
    memset(out, 0, sizeof(*out));
    out->mode = PORT_AIRCRAFT_TELEMETRY_NONE;
    out->maxAltitudeM = HUD_ALTIMETER_LOW_RANGE;
    out->landingGearState = PORT_LANDING_GEAR_NONE;

    if (!ped || IsPlayerInInterior(ped))
        return;

    CVehicle *veh = FindPlayerVehicle();
    if (veh &&
        (veh->GetVehicleType() == VEHICLE_TYPE_PLANE || veh->GetVehicleType() == VEHICLE_TYPE_HELI) &&
        veh->GetModelIndex() != MODEL_VORTEX) {
        out->mode = PORT_AIRCRAFT_TELEMETRY_FULL;
        const float rawZ = veh->GetPosition().z;
        out->altitudeM = rawZ > 0.0f ? rawZ : 0.0f;
        out->maxAltitudeM =
            (out->altitudeM > HUD_ALTIMETER_LOW_RANGE) ? HUD_ALTIMETER_HIGH_RANGE : HUD_ALTIMETER_LOW_RANGE;

        const CVector fwd = veh->GetForward();
        const CVector right = veh->GetRight();
        const CVector up = veh->GetUp();
        float fwdZ = fwd.z;
        if (fwdZ < -1.0f)
            fwdZ = -1.0f;
        if (fwdZ > 1.0f)
            fwdZ = 1.0f;
        const float radToDeg = 180.0f / 3.14159265f;
        out->pitchDeg = asinf(fwdZ) * radToDeg;
        if (right.z * right.z + up.z * up.z > 1e-6f)
            out->rollDeg = atan2f(-right.z, up.z) * radToDeg;

        // Convert velocity from meters per 1/50 second tick into kilometers per hour.
        float kmh = veh->GetMoveSpeed().Magnitude() * 180.0f;
        if (kmh < 0.0f)
            kmh = 0.0f;
        if (kmh > 999.0f)
            kmh = 999.0f;
        out->airspeedKmh = kmh;

        if (veh->GetVehicleType() == VEHICLE_TYPE_PLANE && veh->GetModelIndex() != MODEL_RCBARON &&
            veh->pFlyingHandling && veh->pFlyingHandling->fGearUpResMult < 1.0f) {
            const CPlane *plane = (const CPlane *)veh;
            const float gearAngle = plane->m_fLGearAngle;
            if (fabsf(gearAngle) <= 0.001f)
                out->landingGearState = PORT_LANDING_GEAR_DOWN;
            else if (gearAngle >= 0.999f)
                out->landingGearState = PORT_LANDING_GEAR_UP;
            else
                out->landingGearState = PORT_LANDING_GEAR_TRANSIT;
        }
        return;
    }

    if (!veh && ped->GetWeapon() && ped->GetWeapon()->GetWeaponType() == WEAPONTYPE_PARACHUTE) {
        out->mode = PORT_AIRCRAFT_TELEMETRY_ALTITUDE_ONLY;
        const float rawZ = ped->GetPosition().z;
        out->altitudeM = rawZ > 0.0f ? rawZ : 0.0f;
        out->maxAltitudeM =
            (out->altitudeM > HUD_ALTIMETER_LOW_RANGE) ? HUD_ALTIMETER_HIGH_RANGE : HUD_ALTIMETER_LOW_RANGE;
    }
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
        PortBottomSetLiveOrigin(g_uiState, pos.x, pos.y);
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

bool IsPlayerRadioTunable()
{
    CPlayerPed *ped = FindPlayerPed();
    CVehicle *veh = ped ? FindPlayerVehicle() : NULL;
    if (!veh)
        return false;
    tVehicleAudioSettings *settings = CAEVehicleAudioEntity::StaticGetPlayerVehicleAudioSettingsForRadio();
    if (!settings || settings->RadioType != AE_RADIO)
        return false;
    // Allow live radio tuning only during active gameplay with unlocked controls.
    return !CPad::GetPad(0)->DisablePlayerControls && AudioEngine.IsVehicleRadioActive() &&
           AudioEngine.GetCutsceneTrackStatus() == CUTSCENE_TRACK_STOPPED &&
           CReplay::Mode != REPLAY_MODE_PLAYBACK;
}

void SyncLiveInteractionFlags()
{
    g_uiState.waypointActive = FrontEndMenuManager.m_field2c != 0;
    g_uiState.poolActive = PortPoolUiSync();

    CPlayerPed *ped = FindPlayerPed();
    uint16_t carriedMask = (uint16_t)(1u << WEAPONSLOT_TYPE_UNARMED);
    int activeSlot = WEAPONSLOT_TYPE_UNARMED;
    if (ped) {
        for (int s = WEAPONSLOT_TYPE_MELEE; s <= WEAPONSLOP_TYPE_DETONATOR; s++) {
            if (ped->m_WeaponSlots[s].m_eWeaponType != WEAPONTYPE_UNARMED &&
                ped->m_WeaponSlots[s].HasWeaponAmmoToBeUsed()) {
                carriedMask |= (uint16_t)(1u << s);
            }
        }
        const int cur = (int)ped->m_nCurrentWeapon;
        if (cur >= WEAPONSLOT_TYPE_UNARMED && cur <= WEAPONSLOP_TYPE_DETONATOR)
            activeSlot = cur;
    }
    g_uiState.carriedWeaponMask = carriedMask;
    g_uiState.activeWeaponSlot = activeSlot;

    const bool tunable = IsPlayerRadioTunable();
    int activeStation = RS_OFF;
    if (tunable) {
        if (!AudioEngine.IsRadioRetuneInProgress())
            g_radioPendingTarget = false;
        activeStation = (int)(g_radioPendingTarget ? g_radioTargetStation : AudioEngine.GetCurrentRadioStationID());
    } else {
        g_radioPendingTarget = false;
    }
    g_uiState.radioTunable = tunable;
    g_uiState.activeRadioStation = activeStation;
    g_uiState.hasUserTracks = userTracksStuff.HasTracks();
    PortBottomSanitizeOverlay(g_uiState);
}

PortBottomRenderFingerprint BuildRenderFingerprint(PortBottomUiView view, CPlayerPed *ped, bool stereoActive)
{
    PortBottomRenderFingerprint fp;
    memset(&fp, 0, sizeof(fp));
    fp.stereoActive = stereoActive;
    fp.screenMode = g_uiState.screenMode;
    fp.view = (int)view;
    fp.bottomOutputActive = PortRenderBottomActive();
    fp.diagCompiled = g_uiState.diagCompiled;
    fp.hasPlayerPed = ped != NULL;
    fp.pointerDown = g_uiState.pointerDown;
    fp.touchActionCounter = g_uiState.touchActionCounter;
    fp.followPlayer = g_uiState.followPlayer;
    fp.rotateWithCamera = g_uiState.rotateWithCamera;
    fp.waypointActive = FrontEndMenuManager.m_field2c != 0;
    fp.topHudMode = g_uiState.topHudMode;
    fp.mapRangeMeters = (int)(g_uiState.mapRange + 0.5f);
    fp.radioTunable = g_uiState.radioTunable;
    fp.carriedWeaponMask = g_uiState.carriedWeaponMask;
    fp.activeWeaponSlot = g_uiState.activeWeaponSlot;
    fp.activeRadioStation = g_uiState.activeRadioStation;
    fp.hasUserTracks = g_uiState.hasUserTracks;

    const PortBottomOverlayMode activeOverlay = PortBottomResolveOverlay(g_uiState);
    fp.overlayMode = (int)activeOverlay;
    fp.pressedPickerValue = -1;
    if (activeOverlay != PORT_BOTTOM_OVERLAY_NONE) {
        if (g_uiState.pointerDown) {
            PortBottomPickerLayout picker;
            if (PortBottomBuildActivePickerLayout(g_uiState, &picker)) {
                int hoverVal = -1;
                const PortBottomPickerHitKind hoverHit =
                    PortBottomHitTestPicker(picker, g_uiState.lastX, g_uiState.lastY, &hoverVal);
                if (g_uiState.pressedHit == PORT_BOTTOM_HIT_PICKER_CLOSE &&
                    hoverHit == PORT_BOTTOM_PICKER_HIT_CLOSE) {
                    fp.pressedPickerValue = -2;
                } else if (g_uiState.pressedHit == PORT_BOTTOM_HIT_PICKER_TILE &&
                           hoverHit == PORT_BOTTOM_PICKER_HIT_TILE && hoverVal == g_uiState.pressedPickerValue) {
                    fp.pressedPickerValue = hoverVal;
                }
            }
        }
        if (activeOverlay == PORT_BOTTOM_OVERLAY_WEAPONS && ped) {
            uint32_t invHash = 2166136261u;
            for (int s = 0; s < PORT_BOTTOM_WEAPON_SLOT_COUNT; s++) {
                if ((g_uiState.carriedWeaponMask & (uint16_t)(1u << s)) != 0) {
                    invHash ^= (uint32_t)ped->m_WeaponSlots[s].m_eWeaponType;
                    invHash *= 16777619u;
                    invHash ^= (uint32_t)ped->m_WeaponSlots[s].m_nAmmoTotal;
                    invHash *= 16777619u;
                    invHash ^= (uint32_t)ped->m_WeaponSlots[s].GetWeaponAmmoInClip();
                    invHash *= 16777619u;
                }
            }
            fp.weaponInventoryHash = invHash;
        }
        return fp;
    }

    fp.diagButtonActive = g_uiState.diagCompiled && g_uiState.pointerDown &&
                          g_uiState.pressedHit == PORT_BOTTOM_HIT_DIAG &&
                          PortBottomHitTest(view, g_uiState.diagCompiled, fp.waypointActive, g_uiState.radioTunable,
                                            g_uiState.lastX, g_uiState.lastY) == PORT_BOTTOM_HIT_DIAG;

    if (view == PORT_BOTTOM_VIEW_POOL) {
        fp.poolHash = PortPoolRenderHash(PortPoolUiState());
        return fp;
    }

    if (view == PORT_BOTTOM_VIEW_MENU) {
        fp.menuScreen = (int)FrontEndMenuManager.PortCurrentScreen();
        fp.menuOption = (int)FrontEndMenuManager.CurrentOption;
        fp.menuMain = FrontEndMenuManager.m_MainMenu != 0;
        fp.menuItemId = (int)ResolveActiveMenuItem(NULL);

        if (fp.menuScreen == SCR_3DS_CHEATS) {
            const PortCheatKbState &kb = PortCheatsKeyboardState();
            const uint32_t nowMs = (uint32_t)CTimer::GetCurrentTimeInPauseMode();
            const bool caretVisible = ((nowMs / 500u) & 1u) == 0u;
            const bool statusVisible = PortCheatKbStatusVisible(kb, nowMs);
            fp.updateTextHash = PortCheatKbRenderHash(kb, caretVisible, statusVisible);
            return fp;
        }

        PortUpdateStatus updateStatus;
        PortUpdateGetStatus(&updateStatus);
        fp.updateState = (int)updateStatus.state;
        fp.updateCustom = updateStatus.customBranding;
        fp.updateIsCia = updateStatus.isCia;
        fp.updateProgress = updateStatus.bytesDone ^ (updateStatus.bytesTotal * 2654435761u);
        uint32_t textHash = HashGxtText(updateStatus.currentVersion);
        textHash ^= HashGxtText(updateStatus.latestVersion) * 16777619u;
        textHash ^= HashGxtText(updateStatus.detail) * 2166136261u;
        textHash = (textHash ^ HashGxtText(updateStatus.releaseNotes)) * 16777619u;
        fp.updateTextHash = textHash;
        return fp;
    }

    if (PortBottomViewHasMap(view)) {
        fp.inInterior = IsPlayerInInterior(ped);
        float ox = 0.0f;
        float oy = 0.0f;
        GetLiveOrigin(&ox, &oy);
        fp.mapOriginXQ = PortBottomQuantizeMapCoord(ox, stereoActive);
        fp.mapOriginYQ = PortBottomQuantizeMapCoord(oy, stereoActive);
        float heading = g_uiState.rotateWithCamera ? TheCamera.GetHeading() : 0.0f;
        fp.headingQ = PortBottomQuantizeHeading(heading, g_uiState.rotateWithCamera, stereoActive);
        fp.playerHeadingQ = ped ? PortBottomQuantizeHeading(FindPlayerHeading(0), true, stereoActive) : 0;

        if (view == PORT_BOTTOM_VIEW_FULL_MAP || PortBottomViewHasHud(view))
            fp.zoneNameHash = HashGxtText(GetActiveZoneName());

        AircraftTelemetry telemetry;
        SampleAircraftTelemetry(ped, &telemetry);
        fp.aircraftTelemetryMode = (int)telemetry.mode;
        if (telemetry.mode != PORT_AIRCRAFT_TELEMETRY_NONE)
            fp.altitudeQ = PortBottomQuantizeAltitude(telemetry.altitudeM, stereoActive);
        if (telemetry.mode == PORT_AIRCRAFT_TELEMETRY_FULL) {
            fp.pitchQ = PortBottomQuantizeAttitudeDeg(telemetry.pitchDeg, stereoActive);
            fp.rollQ = PortBottomQuantizeAttitudeDeg(telemetry.rollDeg, stereoActive);
            fp.airspeedQ = PortBottomQuantizeAirspeed(telemetry.airspeedKmh, stereoActive);
            fp.landingGearState = (int)telemetry.landingGearState;
        }
    }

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
    if (color.alpha < 255) {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    } else {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    }
    CSprite2d::DrawRect(CRect((float)x0, (float)y0, (float)x1, (float)y1), color);
}

void DrawBorderedRect(int x0, int y0, int x1, int y1, const CRGBA &fill, const CRGBA &border)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    if (x1 - x0 > 2 && y1 - y0 > 2)
        DrawSolidRect(x0 + 1, y0 + 1, x1 - 1, y1 - 1, fill);
    else
        DrawSolidRect(x0, y0, x1, y1, fill);
    DrawSolidRect(x0, y0, x1, y0 + 1, border);
    DrawSolidRect(x0, y1 - 1, x1, y1, border);
    DrawSolidRect(x0, y0 + 1, x0 + 1, y1 - 1, border);
    DrawSolidRect(x1 - 1, y0 + 1, x1, y1 - 1, border);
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

// Render pixel-exact bitmap text for picker labels without falling back below tier zero.
void PrintPickerAscii(int x, int y, float scaleX, float scaleY, uint8 orientation, const CRGBA &color,
                      const char *asciiText, int maxWidth)
{
    if (!asciiText || !asciiText[0])
        return;

    char clipped[64];
    char gxtBuf[64];
    int len = 0;
    while (asciiText[len] && len < (int)sizeof(clipped) - 1) {
        clipped[len] = asciiText[len];
        len++;
    }
    clipped[len] = '\0';
    AsciiToGxtChar(clipped, gxtBuf);

    float sx = scaleX;
    float sy = scaleY;
    ConfigureFont(sx, sy, FO_FONT_STYLE_STANDARD, orientation, true, 0, color);
    if (maxWidth > 0) {
        float measured = CFont::GetStringWidth(gxtBuf, true, false);
        if (measured > (float)maxWidth && sy > PORT_PICKER_FONT_CLOSE_SY) {
            sx = PORT_PICKER_FONT_TILE_COMPACT_SX;
            sy = PORT_PICKER_FONT_TILE_COMPACT_SY;
            CFont::SetScale(sx, sy);
            measured = CFont::GetStringWidth(gxtBuf, true, false);
        }
        while (measured > (float)maxWidth && len > 1) {
            len--;
            clipped[len] = '\0';
            AsciiToGxtChar(clipped, gxtBuf);
            measured = CFont::GetStringWidth(gxtBuf, true, false);
        }
    }
    CFont::PrintString((float)x, (float)y, gxtBuf);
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
    if (opaqueBacking)
        DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, COL_BG_WARM_BLACK, COL_TRACK_DIVIDER);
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
    if (!IsPlayerRadioTunable())
        return;

    if (!AudioEngine.IsRadioRetuneInProgress() && !g_radioPendingTarget)
        g_radioTargetStation = AudioEngine.GetCurrentRadioStationID();
    if (g_radioTargetStation < RS_CLASSIC_HIP_HOP || g_radioTargetStation > RS_OFF)
        g_radioTargetStation = AudioEngine.GetCurrentRadioStationID();

    int next = (int)g_radioTargetStation + 1;
    if (next == RS_MP3 && !userTracksStuff.HasTracks())
        next = RS_OFF;
    if (next >= NUM_RADIO_STATIONS || next < RS_CLASSIC_HIP_HOP)
        next = RS_CLASSIC_HIP_HOP;

    g_radioTargetStation = (int8)next;
    g_radioPendingTarget = true;
    AudioEngine.RetuneRadio(g_radioTargetStation);
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
}

void HandleRadioSelect(int stationId)
{
    if (!IsPlayerRadioTunable())
        return;
    if (!PortBottomIsValidRadioPickerStation(stationId, userTracksStuff.HasTracks()))
        return;

    g_radioTargetStation = (int8)stationId;
    g_radioPendingTarget = true;
    g_uiState.activeRadioStation = stationId;
    AudioEngine.RetuneRadio(g_radioTargetStation);
    AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
}

void ExecuteAction(PortBottomAction action)
{
    if (action == PORT_BOTTOM_ACT_NONE)
        return;

    const int selectedValue = g_uiState.pendingSelectionValue;
    if (PortBottomApplyStateAction(g_uiState, action)) {
        if (action == PORT_BOTTOM_ACT_OPEN_DIAG || action == PORT_BOTTOM_ACT_EXIT_DIAG)
            PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
        if (action == PORT_BOTTOM_ACT_SELECT_WEAPON_SLOT) {
            CPad::PortQueueTouchWeaponSlot(selectedValue);
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        } else if (action == PORT_BOTTOM_ACT_SELECT_RADIO_STATION) {
            HandleRadioSelect(selectedValue);
        } else if (action == PORT_BOTTOM_ACT_CLOSE_PICKER) {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        } else {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        }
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

bool DrawWeaponIconSprite(eWeaponType weaponType, float x0, float y0, float x1, float y1)
{
    CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weaponType, WEAPONSKILL_STD);
    bool drewIcon = false;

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
            CSprite2d::SetVertices(CRect(x0, y0, x1, y1), CRGBA(255, 255, 255, 255), CRGBA(255, 255, 255, 255),
                                   CRGBA(255, 255, 255, 255), CRGBA(255, 255, 255, 255));
            RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPETRIFAN, CSprite2d::maVertices, 4);
            drewIcon = true;
        }
    } else if (weaponType == WEAPONTYPE_UNARMED && CHud::Sprites[HUD_FIST].mpTexture) {
        CHud::Sprites[HUD_FIST].Draw(CRect(x0, y0, x1, y1), CRGBA(255, 255, 255, 255));
        drewIcon = true;
    }

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    return drewIcon;
}

void FormatWeaponAmmoString(CPlayerPed *ped, CWeapon *weapon, char *outBuf, size_t outSize)
{
    if (!outBuf || outSize == 0)
        return;
    outBuf[0] = '\0';
    if (!ped || !weapon)
        return;

    const eWeaponType weaponType = weapon->GetWeaponType();
    CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weaponType, WEAPONSKILL_STD);
    const bool showAmmo = weaponType != WEAPONTYPE_UNARMED && weaponType != WEAPONTYPE_DETONATOR &&
                          (weaponType < WEAPONTYPE_DILDO1 || weaponType >= WEAPONTYPE_GRENADE) &&
                          weaponType != WEAPONTYPE_PARACHUTE && info && info->GetWeaponFireType() != FIRETYPE_USE &&
                          info->m_nWeaponSlot > WEAPONSLOT_TYPE_MELEE && !CDarkel::FrenzyOnGoing();
    if (!showAmmo)
        return;

    const Int32 nAmmo = weapon->m_nAmmoTotal;
    CWeaponInfo *skillInfo = CWeaponInfo::GetWeaponInfo(weaponType, ped->GetWeaponSkill(weaponType));
    const Int32 nClipSize = skillInfo ? skillInfo->m_nAmmo : 0;
    const Int32 spare = nAmmo - weapon->GetWeaponAmmoInClip();
    if (spare >= HUD_MAX_AMMO_SHOWN || nAmmo >= HUD_MAX_AMMO_SHOWN) {
        snprintf(outBuf, outSize, "INF");
    } else if (nClipSize > 1 && nClipSize < HUD_NO_CLIP_SIZE) {
        if (weaponType == WEAPONTYPE_FLAMETHROWER)
            snprintf(outBuf, outSize, "%d-%d", (int)(spare / HUD_FLAMETHROWER_AMMO_SCALE),
                     (int)(weapon->GetWeaponAmmoInClip() / HUD_FLAMETHROWER_AMMO_SCALE));
        else
            snprintf(outBuf, outSize, "%d-%d", (int)spare, (int)weapon->GetWeaponAmmoInClip());
    } else {
        snprintf(outBuf, outSize, "%d", (int)nAmmo);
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
    PrintAsciiFit(0.5f * (float)(prevRect.x0 + prevRect.x1), 0.5f * (float)(prevRect.y0 + prevRect.y1) - 10.0f, 0.32f, 0.60f,
                  FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, prevCol, "<", 24.0f);
    PrintAsciiFit(0.5f * (float)(nextRect.x0 + nextRect.x1), 0.5f * (float)(nextRect.y0 + nextRect.y1) - 10.0f, 0.32f, 0.60f,
                  FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, nextCol, ">", 24.0f);

    const eWeaponType weaponType = ped->GetWeapon()->GetWeaponType();
    const float ix0 = (float)layout.weaponIconRect.x0;
    const float iy0 = (float)layout.weaponIconRect.y0;
    const float ix1 = (float)layout.weaponIconRect.x1;
    const float iy1 = (float)layout.weaponIconRect.y1;
    const bool drewIcon = DrawWeaponIconSprite(weaponType, ix0, iy0, ix1, iy1);

    const float iconCenterX = 0.5f * (float)(iconHit.x0 + iconHit.x1);
    if (!drewIcon) {
        PrintAsciiFit(iconCenterX, 0.5f * (iy0 + iy1) - 6.0f, 0.32f, 0.60f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true,
                      0, COL_TEXT_PRIMARY, PortBottomWeaponTypeShortName((int)weaponType),
                      (float)(iconHit.x1 - iconHit.x0));
    }

    char ammoText[24];
    FormatWeaponAmmoString(ped, ped->GetWeapon(), ammoText, sizeof(ammoText));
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
    const float cashSx = 0.40f;
    const float cashSy = 0.80f;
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
        const int rowY = layout.starY + i / layout.starsPerRow * layout.starRowStep;
        PrintAsciiFit((float)layout.starCenterX[i], (float)rowY, 0.36f, 0.70f, FO_FONT_STYLE_BANK, FO_CENTRE,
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
                    FO_CENTRE, true, 0, color, line1, maxW);
        PrintGxtFit((float)layout.radioLine2X, (float)layout.radioLine2Y, scaleX, scaleY, FO_FONT_STYLE_SPACEAGE,
                    FO_CENTRE, true, 0, color, line2, maxW);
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
    bool hasRadio = settings && settings->RadioType == AE_RADIO;
    if (hasRadio) {
        if (g_uiState.radioTunable && IsHitPressed(PORT_BOTTOM_HIT_RADIO_CARD, layout.radioRect))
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

float MeasureGxtWidth(const char *gxtText, float scaleX, float scaleY, uint8 style)
{
    if (!gxtText || !gxtText[0])
        return 0.0f;
    char buf[96];
    int i = 0;
    while (gxtText[i] && i < (int)sizeof(buf) - 1) {
        buf[i] = gxtText[i];
        i++;
    }
    buf[i] = '\0';
    ConfigureFont(scaleX, scaleY, style, FO_LEFT, true, 1, COL_TEXT_PRIMARY);
    return CFont::GetStringWidth(buf, true, false);
}

float MeasureAsciiWidth(const char *asciiText, float scaleX, float scaleY, uint8 style)
{
    if (!asciiText || !asciiText[0])
        return 0.0f;
    char clipped[96];
    char gxtBuf[96];
    int i = 0;
    while (asciiText[i] && i < (int)sizeof(clipped) - 1) {
        clipped[i] = asciiText[i];
        i++;
    }
    clipped[i] = '\0';
    AsciiToGxtChar(clipped, gxtBuf);
    return MeasureGxtWidth(gxtBuf, scaleX, scaleY, style);
}

PortBottomRect ComputeFullMapScrimRect(const PortBottomLayout &layout)
{
    const char *zoneName = GetActiveZoneName();
    float zoneW = (zoneName && zoneName[0])
                      ? MeasureGxtWidth(zoneName, 0.50f, 0.90f, FO_FONT_STYLE_BANK)
                      : MeasureAsciiWidth("SAN ANDREAS", 0.50f, 0.90f, FO_FONT_STYLE_BANK);
    if (zoneW > (float)layout.districtMaxWidth)
        zoneW = (float)layout.districtMaxWidth;

    char zoomText[16];
    sprintf(zoomText, "%dm", (int)(g_uiState.mapRange + 0.5f));
    float rangeW = MeasureAsciiWidth(zoomText, 0.28f, 0.55f, FO_FONT_STYLE_STANDARD);
    if (rangeW > (float)layout.rangeMaxWidth)
        rangeW = (float)layout.rangeMaxWidth;

    float contentW = zoneW > rangeW ? zoneW : rangeW;
    if (contentW < 56.0f)
        contentW = 56.0f;

    const int maxRight = layout.districtX + layout.districtMaxWidth + 8;
    int x1 = layout.districtX + (int)(contentW + 0.5f) + 8;
    if (x1 > maxRight)
        x1 = maxRight;

    PortBottomRect scrim;
    scrim.x0 = 11;
    scrim.y0 = 10;
    scrim.x1 = x1;
    scrim.y1 = layout.rangeY + 14;
    return scrim;
}

PortBottomRect ComputeExpandedRangeScrimRect(const PortBottomLayout &layout)
{
    char zoomText[16];
    sprintf(zoomText, "%dm", (int)(g_uiState.mapRange + 0.5f));
    float rangeW = MeasureAsciiWidth(zoomText, 0.28f, 0.55f, FO_FONT_STYLE_STANDARD);
    if (rangeW > (float)layout.rangeMaxWidth)
        rangeW = (float)layout.rangeMaxWidth;
    if (rangeW < 34.0f)
        rangeW = 34.0f;

    PortBottomRect scrim;
    scrim.x0 = 11;
    scrim.y0 = 10;
    scrim.x1 = layout.rangeX + (int)(rangeW + 0.5f) + 6;
    scrim.y1 = layout.rangeY + 14;
    return scrim;
}

PortBottomRect ComputeInteriorBadgeRect(const PortBottomLayout &layout)
{
    const int badgeW = 66;
    const int badgeH = 18;
    PortBottomRect r;
    r.x1 = layout.mapViewport.x1 - 6;
    r.x0 = r.x1 - badgeW;
    r.y1 = (layout.view == PORT_BOTTOM_VIEW_FULL_MAP) ? 231 : (layout.mapViewport.y1 - 6);
    r.y0 = r.y1 - badgeH;
    return r;
}

void DrawInteriorBadge(const PortBottomLayout &layout, bool inInterior)
{
    if (!inInterior || !layout.hasMap)
        return;
    const PortBottomRect r = ComputeInteriorBadgeRect(layout);
    DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, COL_INTERIOR_BADGE_BG, COL_TRACK_DIVIDER);
    PrintAsciiFit(0.5f * (float)(r.x0 + r.x1), (float)(r.y0 + 4), 0.25f, 0.50f, FO_FONT_STYLE_STANDARD, FO_CENTRE,
                  true, 0, COL_TEXT_MUTED, "INTERIOR", (float)(r.x1 - r.x0 - 8));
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

void DrawSplitFooter(const PortBottomLayout &layout, bool inInterior)
{
    const CRGBA &zoomCol = inInterior ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "MAP", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawRadioSlot(layout);
}

const int kMaxPolyPoints = 24;

void DrawConvexPoly2D(const HorizonPt *pts, int count, const CRGBA &color)
{
    if (!pts || count < 3 || count > kMaxPolyPoints)
        return;
    RwIm2DVertex verts[kMaxPolyPoints];
    const float z = CSprite2d::NearScreenZ;
    const float rhw = CSprite2d::RecipNearClip;
    for (int i = 0; i < count; i++) {
        RwIm2DVertexSetScreenX(&verts[i], CSprite2d::ScreenX(pts[i].x));
        RwIm2DVertexSetScreenY(&verts[i], pts[i].y);
        RwIm2DVertexSetScreenZ(&verts[i], z);
        RwIm2DVertexSetRecipCameraZ(&verts[i], rhw);
        RwIm2DVertexSetU(&verts[i], 0.0f, rhw);
        RwIm2DVertexSetV(&verts[i], 0.0f, rhw);
        RwIm2DVertexSetIntRGBA(&verts[i], color.red, color.green, color.blue, color.alpha);
    }
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
    if (color.alpha < 255) {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    } else {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    }
    RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPETRIFAN, verts, count);
}

bool ClipSegmentToRect(float x0, float y0, float x1, float y1, float rx0, float ry0, float rx1, float ry1,
                       float *outX0, float *outY0, float *outX1, float *outY1)
{
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    float t0 = 0.0f;
    float t1 = 1.0f;
    const float p[4] = {-dx, dx, -dy, dy};
    const float q[4] = {x0 - rx0, rx1 - x0, y0 - ry0, ry1 - y0};
    for (int i = 0; i < 4; i++) {
        if (fabsf(p[i]) < 1e-6f) {
            if (q[i] < 0.0f)
                return false;
        } else {
            const float r = q[i] / p[i];
            if (p[i] < 0.0f) {
                if (r > t1)
                    return false;
                if (r > t0)
                    t0 = r;
            } else {
                if (r < t0)
                    return false;
                if (r < t1)
                    t1 = r;
            }
        }
    }
    *outX0 = x0 + t0 * dx;
    *outY0 = y0 + t0 * dy;
    *outX1 = x0 + t1 * dx;
    *outY1 = y0 + t1 * dy;
    return true;
}

void DrawThickLine2D(float x0, float y0, float x1, float y1, float halfWidth, const CRGBA &color)
{
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-4f)
        return;
    const float invLen = 1.0f / sqrtf(lenSq);
    const float px = -dy * invLen * halfWidth;
    const float py = dx * invLen * halfWidth;
    HorizonPt quad[4];
    quad[0].x = x0 + px;
    quad[0].y = y0 + py;
    quad[1].x = x1 + px;
    quad[1].y = y1 + py;
    quad[2].x = x1 - px;
    quad[2].y = y1 - py;
    quad[3].x = x0 - px;
    quad[3].y = y0 - py;
    DrawConvexPoly2D(quad, 4, color);
}

void AppendAircraftTelemetryOverlays(const PortBottomLayout &layout, const AircraftTelemetry &telemetry,
                                     PortBottomRect *overlays, int *ioCount)
{
    if (telemetry.mode == PORT_AIRCRAFT_TELEMETRY_NONE || !overlays || !ioCount)
        return;
    PortBottomRect altRect;
    PortBottomRect horizonRect;
    if (!PortBottomGetAircraftCardRects(layout.view, g_uiState.diagCompiled, &altRect, &horizonRect))
        return;
    // Register the wider horizon card before the tall altimeter so north clears both.
    if (telemetry.mode == PORT_AIRCRAFT_TELEMETRY_FULL && *ioCount < PORT_BOTTOM_MAX_MAP_OVERLAYS)
        overlays[(*ioCount)++] = horizonRect;
    if (*ioCount < PORT_BOTTOM_MAX_MAP_OVERLAYS)
        overlays[(*ioCount)++] = altRect;
}

void DrawAltimeterCard(const PortBottomRect &r, const AircraftTelemetry &telemetry)
{
    DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, COL_MAP_SCRIM_BG, COL_MAP_SCRIM_BORDER);

    const bool highRange = telemetry.maxAltitudeM > HUD_ALTIMETER_LOW_RANGE + 1.0f;
    const float cx = 0.5f * (float)(r.x0 + r.x1);
    const float maxTextW = (float)(r.x1 - r.x0 - 4);

    PrintAsciiFit(cx, (float)(r.y0 + 2), 0.21f, 0.42f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0,
                  highRange ? COL_GOLD : COL_TEXT_MUTED, highRange ? "HI" : "ALT", maxTextW);

    const int trackY0 = r.y0 + 14;
    const int trackY1 = r.y1 - 15;
    const int barX0 = r.x0 + 4;
    const int barX1 = r.x0 + 11;
    if (trackY1 > trackY0 + 4) {
        DrawBorderedRect(barX0, trackY0, barX1, trackY1, COL_ALTIMETER_TRACK, COL_TRACK_DIVIDER);

        const int tickSpan = trackY1 - trackY0 - 2;
        for (int k = 0; k <= 4; k++) {
            const int ty = trackY1 - 1 - (tickSpan * k) / 4;
            const int tickRight = (k == 0 || k == 2 || k == 4) ? (r.x1 - 3) : (r.x1 - 5);
            if (tickRight > barX1 + 1)
                DrawSolidRect(barX1 + 1, ty, tickRight, ty + 1, COL_ALTIMETER_TICK);
        }

        float ratio = telemetry.maxAltitudeM > 0.0f ? (telemetry.altitudeM / telemetry.maxAltitudeM) : 0.0f;
        if (ratio < 0.0f)
            ratio = 0.0f;
        if (ratio > 1.0f)
            ratio = 1.0f;

        const int innerTop = trackY0 + 1;
        const int innerBot = trackY1 - 1;
        const int fillH = (int)(ratio * (float)(innerBot - innerTop) + 0.5f);
        int needleY = innerBot - fillH;
        if (fillH > 0) {
            DrawSolidRect(barX0 + 1, needleY, barX1 - 1, innerBot,
                          highRange ? COL_ALTIMETER_FILL_HI : COL_ALTIMETER_FILL_LO);
        }
        if (needleY < innerTop)
            needleY = innerTop;
        if (needleY > innerBot - 1)
            needleY = innerBot - 1;
        DrawSolidRect(r.x0 + 2, needleY - 1, r.x1 - 2, needleY + 2, COL_BLACK);
        DrawSolidRect(r.x0 + 3, needleY, r.x1 - 3, needleY + 1, COL_HORIZON_LINE);
    }

    char altText[16];
    sprintf(altText, "%dm", (int)(telemetry.altitudeM + 0.5f));
    PrintAsciiFit(cx, (float)(r.y1 - 12), 0.23f, 0.45f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0, COL_TEXT_PRIMARY,
                  altText, maxTextW);
}

void DrawHorizonAndFlightCard(const PortBottomRect &r, const AircraftTelemetry &telemetry)
{
    DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, COL_MAP_SCRIM_BG, COL_MAP_SCRIM_BORDER);

    const int ix0 = r.x0 + 3;
    const int ix1 = r.x1 - 3;
    const int iy0 = r.y0 + 3;
    const int iy1 = r.y1 - 3;
    if (ix1 <= ix0 + 8 || iy1 <= iy0 + 16)
        return;

    const bool hasGear = telemetry.landingGearState != PORT_LANDING_GEAR_NONE;
    const int spdY = hasGear ? (iy1 - 22) : (iy1 - 12);
    const int hx0 = ix0;
    const int hy0 = iy0;
    const int hx1 = ix1;
    const int hy1 = spdY - 2;

    if (hy1 > hy0 + 8) {
        const float boxX0 = (float)(hx0 + 1);
        const float boxY0 = (float)(hy0 + 1);
        const float boxX1 = (float)(hx1 - 1);
        const float boxY1 = (float)(hy1 - 1);
        const float cx = 0.5f * (boxX0 + boxX1);
        const float cy = 0.5f * (boxY0 + boxY1);
        const float halfH = 0.5f * (boxY1 - boxY0);

        DrawSolidRect(hx0 + 1, hy0 + 1, hx1 - 1, hy1 - 1, COL_HORIZON_SKY);

        const float rollRad = telemetry.rollDeg * (3.14159265f / 180.0f);
        const float cosR = cosf(rollRad);
        const float sinR = sinf(rollRad);
        const float dxH = cosR;
        const float dyH = -sinR;
        const float nx = sinR;
        const float ny = cosR;
        const float pitchPx = (telemetry.pitchDeg / 45.0f) * halfH;

        // Clip the horizon box against the ground half-plane without nested scissor state.
        HorizonPt rectPts[4];
        rectPts[0].x = boxX0;
        rectPts[0].y = boxY0;
        rectPts[1].x = boxX1;
        rectPts[1].y = boxY0;
        rectPts[2].x = boxX1;
        rectPts[2].y = boxY1;
        rectPts[3].x = boxX0;
        rectPts[3].y = boxY1;

        HorizonPt groundPoly[6];
        int groundCount = 0;
        for (int i = 0; i < 4; i++) {
            const HorizonPt &a = rectPts[i];
            const HorizonPt &b = rectPts[(i + 1) & 3];
            const float da = (a.x - cx) * nx + (a.y - cy) * ny - pitchPx;
            const float db = (b.x - cx) * nx + (b.y - cy) * ny - pitchPx;
            if (da >= 0.0f && groundCount < 6)
                groundPoly[groundCount++] = a;
            if ((da >= 0.0f) != (db >= 0.0f) && groundCount < 6) {
                const float t = da / (da - db);
                groundPoly[groundCount].x = a.x + t * (b.x - a.x);
                groundPoly[groundCount].y = a.y + t * (b.y - a.y);
                groundCount++;
            }
        }
        if (groundCount >= 3)
            DrawConvexPoly2D(groundPoly, groundCount, COL_HORIZON_GROUND);

        static const float PITCH_TICKS[4] = {-30.0f, -15.0f, 15.0f, 30.0f};
        for (int i = 0; i < 4; i++) {
            const float tickDeg = PITCH_TICKS[i];
            const float offset = pitchPx - (tickDeg / 45.0f) * halfH;
            const float halfLen = (fabsf(tickDeg) < 20.0f) ? 7.0f : 4.5f;
            const float tx = cx + offset * nx;
            const float ty = cy + offset * ny;
            float cx0 = 0.0f;
            float cy0 = 0.0f;
            float cx1 = 0.0f;
            float cy1 = 0.0f;
            if (ClipSegmentToRect(tx - halfLen * dxH, ty - halfLen * dyH, tx + halfLen * dxH, ty + halfLen * dyH,
                                  boxX0 + 1.0f, boxY0 + 1.0f, boxX1 - 1.0f, boxY1 - 1.0f, &cx0, &cy0, &cx1, &cy1)) {
                DrawThickLine2D(cx0, cy0, cx1, cy1, 0.55f, COL_HORIZON_TICK);
            }
        }

        const float span = (boxX1 - boxX0) + (boxY1 - boxY0);
        const float mx = cx + pitchPx * nx;
        const float my = cy + pitchPx * ny;
        float lx0 = 0.0f;
        float ly0 = 0.0f;
        float lx1 = 0.0f;
        float ly1 = 0.0f;
        if (ClipSegmentToRect(mx - span * dxH, my - span * dyH, mx + span * dxH, my + span * dyH, boxX0 + 0.5f,
                              boxY0 + 0.5f, boxX1 - 0.5f, boxY1 - 0.5f, &lx0, &ly0, &lx1, &ly1)) {
            DrawThickLine2D(lx0, ly0, lx1, ly1, 0.75f, COL_HORIZON_LINE);
        }

        const int icx = (hx0 + hx1) / 2;
        const int icy = (hy0 + hy1) / 2;
        DrawSolidRect(icx - 13, icy - 2, icx - 3, icy + 3, COL_BLACK);
        DrawSolidRect(icx + 3, icy - 2, icx + 13, icy + 3, COL_BLACK);
        DrawSolidRect(icx - 2, icy - 2, icx + 2, icy + 2, COL_BLACK);
        DrawSolidRect(icx - 12, icy - 1, icx - 4, icy + 1, COL_GOLD);
        DrawSolidRect(icx - 5, icy + 1, icx - 4, icy + 3, COL_GOLD);
        DrawSolidRect(icx + 4, icy - 1, icx + 12, icy + 1, COL_GOLD);
        DrawSolidRect(icx + 4, icy + 1, icx + 5, icy + 3, COL_GOLD);
        DrawSolidRect(icx - 1, icy - 1, icx + 1, icy + 1, COL_GOLD);

        DrawSolidRect(hx0, hy0, hx1, hy0 + 1, COL_TRACK_DIVIDER);
        DrawSolidRect(hx0, hy1 - 1, hx1, hy1, COL_TRACK_DIVIDER);
        DrawSolidRect(hx0, hy0 + 1, hx0 + 1, hy1 - 1, COL_TRACK_DIVIDER);
        DrawSolidRect(hx1 - 1, hy0 + 1, hx1, hy1 - 1, COL_TRACK_DIVIDER);
    }

    const float innerW = (float)(ix1 - ix0);
    char spdBuf[12];
    sprintf(spdBuf, "%d", (int)(telemetry.airspeedKmh + 0.5f));
    PrintAsciiFit((float)(ix0 + 2), (float)spdY, 0.27f, 0.52f, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0,
                  COL_TEXT_PRIMARY, spdBuf, innerW * 0.52f);
    PrintAsciiFit((float)(ix1 - 2), (float)(spdY + 1), 0.21f, 0.44f, FO_FONT_STYLE_STANDARD, FO_RIGHT, true, 0,
                  COL_TEXT_MUTED, "KMH", innerW * 0.44f);

    if (hasGear) {
        const int gearY0 = iy1 - 11;
        CRGBA bg = COL_GEAR_UP_BG;
        CRGBA edge = COL_TRACK_DIVIDER;
        CRGBA txt = COL_TEXT_MUTED;
        const char *label = "GEAR UP";
        if (telemetry.landingGearState == PORT_LANDING_GEAR_DOWN) {
            bg = COL_GEAR_DN_BG;
            edge = COL_GEAR_DN_EDGE;
            txt = COL_GEAR_DN_TXT;
            label = "GEAR DN";
        } else if (telemetry.landingGearState == PORT_LANDING_GEAR_TRANSIT) {
            bg = COL_GEAR_TR_BG;
            edge = COL_GOLD;
            txt = COL_GEAR_TR_TXT;
            label = "GEAR ...";
        }
        DrawBorderedRect(ix0, gearY0, ix1, iy1, bg, edge);
        PrintAsciiFit(0.5f * (float)(ix0 + ix1), (float)(gearY0 + 1), 0.21f, 0.42f, FO_FONT_STYLE_STANDARD, FO_CENTRE,
                      true, 0, txt, label, innerW - 6.0f);
    }
}

void DrawAircraftTelemetry(const PortBottomLayout &layout, const AircraftTelemetry &telemetry)
{
    if (telemetry.mode == PORT_AIRCRAFT_TELEMETRY_NONE || !layout.hasMap)
        return;
    PortBottomRect altRect;
    PortBottomRect horizonRect;
    if (!PortBottomGetAircraftCardRects(layout.view, g_uiState.diagCompiled, &altRect, &horizonRect))
        return;
    DrawAltimeterCard(altRect, telemetry);
    if (telemetry.mode == PORT_AIRCRAFT_TELEMETRY_FULL)
        DrawHorizonAndFlightCard(horizonRect, telemetry);
}

void DrawMapViewport(const PortBottomLayout &layout, float blipHalfSize)
{
    float ox = 0.0f;
    float oy = 0.0f;
    GetLiveOrigin(&ox, &oy);
    float insetPx = 0.0f;
    float radiusPx = 0.0f;
    PortBottomGetMapBezelMetrics(layout.view, &insetPx, &radiusPx);
    PortBottomSetMapFrameStyle(insetPx, radiusPx);
    CRect mapRect((float)layout.mapViewport.x0, (float)layout.mapViewport.y0, (float)layout.mapViewport.x1,
                  (float)layout.mapViewport.y1);
    CRadar::PortRenderBottomMap(mapRect, CVector2D(ox, oy), g_uiState.mapRange, g_uiState.rotateWithCamera,
                                 blipHalfSize);
    PortBottomSetMapFrameStyle(0.0f, 0.0f);
}

void DrawMapQuickPickerPills(const PortBottomLayout &layout)
{
    PortBottomRect radRect;
    if (PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_RADIO, &radRect)) {
        const bool pressed = IsHitPressed(PORT_BOTTOM_HIT_QUICK_RADIO, radRect);
        DrawBorderedRect(radRect.x0, radRect.y0, radRect.x1, radRect.y1,
                         pressed ? COL_PRESSED_FILL : COL_MAP_SCRIM_BG, pressed ? COL_GOLD : COL_MAP_SCRIM_BORDER);
        PrintPickerAscii((radRect.x0 + radRect.x1) / 2, radRect.y0 + 8, PORT_PICKER_FONT_PILL_SX,
                         PORT_PICKER_FONT_PILL_SY, FO_CENTRE, pressed ? COL_GOLD : COL_TEXT_PRIMARY, "RAD",
                         radRect.x1 - radRect.x0 - 4);
    }

    PortBottomRect wpnRect;
    if (PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_QUICK_WEAPONS, &wpnRect)) {
        const bool pressed = IsHitPressed(PORT_BOTTOM_HIT_QUICK_WEAPONS, wpnRect);
        DrawBorderedRect(wpnRect.x0, wpnRect.y0, wpnRect.x1, wpnRect.y1,
                         pressed ? COL_PRESSED_FILL : COL_MAP_SCRIM_BG, pressed ? COL_GOLD : COL_MAP_SCRIM_BORDER);
        PrintPickerAscii((wpnRect.x0 + wpnRect.x1) / 2, wpnRect.y0 + 8, PORT_PICKER_FONT_PILL_SX,
                         PORT_PICKER_FONT_PILL_SY, FO_CENTRE, pressed ? COL_GOLD : COL_TEXT_PRIMARY, "WPN",
                         wpnRect.x1 - wpnRect.x0 - 4);
    }
}

void DrawPickerHeader(const PortBottomPickerLayout &picker, const char *title, const char *centerLabel,
                      const CRGBA &centerColor)
{
    DrawSolidRect(picker.headerRect.x0, picker.headerRect.y0, picker.headerRect.x1, picker.headerRect.y1,
                  COL_MENU_HEADER_BG);
    DrawSolidRect(0, picker.headerRect.y1, PORT_BOTTOM_SCREEN_WIDTH, picker.headerRect.y1 + 1, COL_TRACK_DIVIDER);

    PrintPickerAscii(10, 7, PORT_PICKER_FONT_HEADER_SX, PORT_PICKER_FONT_HEADER_SY, FO_LEFT, COL_GOLD, title, 76);
    if (centerLabel && centerLabel[0]) {
        PrintPickerAscii(170, 7, PORT_PICKER_FONT_SUBHEADER_SX, PORT_PICKER_FONT_SUBHEADER_SY, FO_CENTRE, centerColor,
                         centerLabel, 158);
    }

    const PortBottomRect &c = picker.closeRect;
    const bool closePressed = g_uiState.pointerDown && g_uiState.pressedHit == PORT_BOTTOM_HIT_PICKER_CLOSE &&
                              PortBottomRectContains(picker.headerRect, g_uiState.lastX, g_uiState.lastY);
    DrawBorderedRect(c.x0, c.y0, c.x1, c.y1, closePressed ? COL_PRESSED_FILL : COL_MENU_CARD_BG,
                     closePressed ? COL_GOLD : COL_TRACK_DIVIDER);
    PrintPickerAscii((c.x0 + c.x1) / 2, c.y0 + 5, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE,
                     closePressed ? COL_GOLD : COL_TEXT_PRIMARY, "CLOSE", c.x1 - c.x0 - 6);
}

void DrawWeaponPickerOverlay(CPlayerPed *ped)
{
    PortBottomPickerLayout picker;
    PortBottomBuildWeaponPickerLayout(g_uiState.carriedWeaponMask, g_uiState.activeWeaponSlot, &picker);

    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT, COL_BG_WARM_BLACK);

    eWeaponType activeType = WEAPONTYPE_UNARMED;
    if (ped && g_uiState.activeWeaponSlot >= 0 && g_uiState.activeWeaponSlot <= WEAPONSLOP_TYPE_DETONATOR)
        activeType = ped->m_WeaponSlots[g_uiState.activeWeaponSlot].m_eWeaponType;
    DrawPickerHeader(picker, "WEAPONS", PortBottomWeaponTypeShortName((int)activeType), COL_TEXT_PRIMARY);

    for (int i = 0; i < picker.tileCount; i++) {
        const PortBottomPickerTile &tile = picker.tiles[i];
        const PortBottomRect &r = tile.rect;
        const int slot = tile.value;
        const bool active = tile.active;
        const bool pressed = g_uiState.pointerDown && g_uiState.pressedHit == PORT_BOTTOM_HIT_PICKER_TILE &&
                             g_uiState.pressedPickerValue == slot &&
                             PortBottomRectContains(r, g_uiState.lastX, g_uiState.lastY);

        const CRGBA &fill = pressed ? COL_PRESSED_FILL : (active ? COL_PICKER_ACTIVE_BG : COL_MENU_CARD_BG);
        const CRGBA &border = (active || pressed) ? COL_GOLD : COL_TRACK_DIVIDER;
        DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, fill, border);
        if (active)
            DrawSolidRect(r.x0 + 1, r.y0 + 1, r.x1 - 1, r.y0 + 3, COL_GOLD);

        CWeapon *slotWeapon = (ped && slot >= 0 && slot <= WEAPONSLOP_TYPE_DETONATOR) ? &ped->m_WeaponSlots[slot] : NULL;
        const eWeaponType wType = slotWeapon ? slotWeapon->GetWeaponType() : WEAPONTYPE_UNARMED;
        const char *wName = PortBottomWeaponTypeShortName((int)wType);
        char ammoText[24];
        FormatWeaponAmmoString(ped, slotWeapon, ammoText, sizeof(ammoText));

        const int tileW = r.x1 - r.x0;
        const int tileH = r.y1 - r.y0;
        const int cx = (r.x0 + r.x1) / 2;
        const int maxTextW = tileW - 8;
        const CRGBA &nameCol = active ? COL_GOLD : COL_TEXT_PRIMARY;

        if (tileH >= 90) {
            const int iconSize = 48;
            const int ix0 = cx - iconSize / 2;
            const int iy0 = r.y0 + 10;
            const bool drewIcon =
                DrawWeaponIconSprite(wType, (float)ix0, (float)iy0, (float)(ix0 + iconSize), (float)(iy0 + iconSize));
            if (drewIcon) {
                PrintPickerAscii(cx, r.y0 + 64, PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY, FO_CENTRE, nameCol,
                                 wName, maxTextW);
                if (ammoText[0]) {
                    PrintPickerAscii(cx, r.y0 + 80, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE,
                                     COL_OXYGEN, ammoText, maxTextW);
                }
            } else {
                PrintPickerAscii(cx, r.y0 + 38, PORT_PICKER_FONT_HEADER_SX, PORT_PICKER_FONT_HEADER_SY, FO_CENTRE,
                                 nameCol, wName, maxTextW);
                if (ammoText[0]) {
                    PrintPickerAscii(cx, r.y0 + 58, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE,
                                     COL_OXYGEN, ammoText, maxTextW);
                }
            }
        } else if (tileH >= 60) {
            const int iconSize = 32;
            const int ix0 = cx - iconSize / 2;
            const int iy0 = r.y0 + 4;
            const bool drewIcon =
                DrawWeaponIconSprite(wType, (float)ix0, (float)iy0, (float)(ix0 + iconSize), (float)(iy0 + iconSize));
            if (drewIcon) {
                PrintPickerAscii(cx, r.y0 + 38, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                 FO_CENTRE, nameCol, wName, maxTextW);
                if (ammoText[0]) {
                    PrintPickerAscii(cx, r.y0 + 50, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                     FO_CENTRE, COL_OXYGEN, ammoText, maxTextW);
                }
            } else {
                PrintPickerAscii(cx, r.y0 + 20, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE,
                                 nameCol, wName, maxTextW);
                if (ammoText[0]) {
                    PrintPickerAscii(cx, r.y0 + 36, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                     FO_CENTRE, COL_OXYGEN, ammoText, maxTextW);
                }
            }
        } else {
            const int iconSize = 22;
            const int ix0 = ammoText[0] ? (r.x0 + 6) : (cx - iconSize / 2);
            const int iy0 = r.y0 + 5;
            const bool drewIcon =
                DrawWeaponIconSprite(wType, (float)ix0, (float)iy0, (float)(ix0 + iconSize), (float)(iy0 + iconSize));
            if (drewIcon) {
                if (ammoText[0]) {
                    PrintPickerAscii(r.x1 - 5, r.y0 + 11, PORT_PICKER_FONT_TILE_COMPACT_SX,
                                     PORT_PICKER_FONT_TILE_COMPACT_SY, FO_RIGHT, COL_OXYGEN, ammoText, tileW - 34);
                }
                PrintPickerAscii(cx, r.y0 + 31, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                 FO_CENTRE, nameCol, wName, maxTextW);
            } else {
                PrintPickerAscii(cx, ammoText[0] ? (r.y0 + 12) : (r.y0 + 19), PORT_PICKER_FONT_TILE_COMPACT_SX,
                                 PORT_PICKER_FONT_TILE_COMPACT_SY, FO_CENTRE, nameCol, wName, maxTextW);
                if (ammoText[0]) {
                    PrintPickerAscii(cx, r.y0 + 27, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                                     FO_CENTRE, COL_OXYGEN, ammoText, maxTextW);
                }
            }
        }
    }
}

void DrawRadioPickerOverlay()
{
    PortBottomPickerLayout picker;
    PortBottomBuildRadioPickerLayout(g_uiState.activeRadioStation, g_uiState.hasUserTracks, &picker);

    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT, COL_BG_WARM_BLACK);

    const PortBottomRadioStationInfo *curInfo = PortBottomGetRadioStationInfo(g_uiState.activeRadioStation);
    const char *curName = curInfo ? curInfo->fullName : "RADIO OFF";
    const CRGBA &curCol = (g_uiState.activeRadioStation == RS_OFF) ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
    DrawPickerHeader(picker, "RADIO", curName, curCol);

    for (int i = 0; i < picker.tileCount; i++) {
        const PortBottomPickerTile &tile = picker.tiles[i];
        const PortBottomRect &r = tile.rect;
        const int stationId = tile.value;
        const PortBottomRadioStationInfo *info = PortBottomGetRadioStationInfo(stationId);
        if (!info)
            continue;

        const bool active = tile.active;
        const bool pressed = g_uiState.pointerDown && g_uiState.pressedHit == PORT_BOTTOM_HIT_PICKER_TILE &&
                             g_uiState.pressedPickerValue == stationId &&
                             PortBottomRectContains(r, g_uiState.lastX, g_uiState.lastY);

        const CRGBA &fill = pressed ? COL_PRESSED_FILL : (active ? COL_PICKER_ACTIVE_BG : COL_MENU_CARD_BG);
        const CRGBA &border = (active || pressed) ? COL_GOLD : COL_TRACK_DIVIDER;
        DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, fill, border);

        const CRGBA accent(info->accentR, info->accentG, info->accentB, 255);
        DrawSolidRect(r.x0 + 1, r.y0 + 1, r.x0 + 5, r.y1 - 1, accent);

        const int textCx = (r.x0 + 6 + r.x1 - 2) / 2;
        const int maxTextW = (r.x1 - r.x0) - 10;
        const int tileH = r.y1 - r.y0;
        const bool compact = tileH <= 38;
        const CRGBA &nameCol = (stationId == RS_OFF && !active) ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
        const bool twoLine = info->line2 && info->line2[0] != '\0';

        if (!twoLine) {
            if (active) {
                PrintPickerAscii(textCx, r.y0 + (compact ? 4 : 8), PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY,
                                 FO_CENTRE, nameCol, info->line1, maxTextW);
                PrintPickerAscii(textCx, r.y0 + (compact ? 21 : 27), PORT_PICKER_FONT_TILE_COMPACT_SX,
                                 PORT_PICKER_FONT_TILE_COMPACT_SY, FO_CENTRE, COL_GOLD,
                                 (stationId == RS_OFF) ? "MUTED" : "ON AIR", maxTextW);
            } else {
                PrintPickerAscii(textCx, r.y0 + (compact ? 11 : 16), PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY,
                                 FO_CENTRE, nameCol, info->line1, maxTextW);
            }
        } else {
            if (active) {
                PrintPickerAscii(textCx, r.y0 + (compact ? 2 : 4), PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY,
                                 FO_CENTRE, nameCol, info->line1, maxTextW);
                PrintPickerAscii(textCx, r.y0 + (compact ? 13 : 16), PORT_PICKER_FONT_CLOSE_SX,
                                 PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE, nameCol, info->line2, maxTextW);
                PrintPickerAscii(textCx, r.y0 + (compact ? 24 : 30), PORT_PICKER_FONT_TILE_COMPACT_SX,
                                 PORT_PICKER_FONT_TILE_COMPACT_SY, FO_CENTRE, COL_GOLD, "ON AIR", maxTextW);
            } else {
                PrintPickerAscii(textCx, r.y0 + (compact ? 6 : 9), PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY,
                                 FO_CENTRE, nameCol, info->line1, maxTextW);
                PrintPickerAscii(textCx, r.y0 + (compact ? 19 : 23), PORT_PICKER_FONT_CLOSE_SX,
                                 PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE, nameCol, info->line2, maxTextW);
            }
        }
    }
}

void DrawFullMapView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    const bool inInterior = IsPlayerInInterior(ped);
    AircraftTelemetry telemetry;
    SampleAircraftTelemetry(ped, &telemetry);
    const PortBottomRect scrim = ComputeFullMapScrimRect(layout);
    PortBottomRect overlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
    int overlayCount = 0;
    overlays[overlayCount++] = scrim;
    overlays[overlayCount++] = layout.footerRect;
    PortBottomRect diagRect;
    if (PortBottomFindButtonRect(layout, PORT_BOTTOM_HIT_DIAG, &diagRect))
        overlays[overlayCount++] = diagRect;
    PortBottomRect pickerClearance;
    if (PortBottomComputeMapPickerClearance(layout, &pickerClearance))
        overlays[overlayCount++] = pickerClearance;
    if (inInterior && overlayCount < PORT_BOTTOM_MAX_MAP_OVERLAYS)
        overlays[overlayCount++] = ComputeInteriorBadgeRect(layout);
    AppendAircraftTelemetryOverlays(layout, telemetry, overlays, &overlayCount);

    PortBottomSetMapOverlayClearance(overlayCount, overlays);
    DrawMapViewport(layout, 6.0f);
    PortBottomSetMapOverlayClearance(0, NULL);

    DrawBorderedRect(scrim.x0, scrim.y0, scrim.x1, scrim.y1, COL_MAP_SCRIM_BG, COL_MAP_SCRIM_BORDER);
    DrawDistrictAndRange(layout, COL_TEXT_PRIMARY, 1, true);

    const PortBottomRect &pill = layout.footerRect;
    DrawBorderedRect(pill.x0, pill.y0, pill.x1, pill.y1, COL_BG_WARM_BLACK, COL_TRACK_DIVIDER);

    const CRGBA &zoomCol = inInterior ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    if (g_uiState.waypointActive)
        DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CLEAR_WP, "CLEAR", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
    DrawDiagButton(layout, true);
    DrawMapQuickPickerPills(layout);
    DrawInteriorBadge(layout, inInterior);
    DrawAircraftTelemetry(layout, telemetry);
}

void DrawSplitOrPanoramaView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    const bool inInterior = IsPlayerInInterior(ped);
    AircraftTelemetry telemetry;
    SampleAircraftTelemetry(ped, &telemetry);
    PortBottomRect overlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
    int overlayCount = 0;
    if (inInterior && overlayCount < PORT_BOTTOM_MAX_MAP_OVERLAYS)
        overlays[overlayCount++] = ComputeInteriorBadgeRect(layout);
    AppendAircraftTelemetryOverlays(layout, telemetry, overlays, &overlayCount);

    PortBottomSetMapOverlayClearance(overlayCount, overlays);
    DrawMapViewport(layout, 5.0f);
    PortBottomSetMapOverlayClearance(0, NULL);

    DrawSolidRect(0, 28, PORT_BOTTOM_SCREEN_WIDTH, 29, COL_TRACK_DIVIDER);
    if (layout.view == PORT_BOTTOM_VIEW_GROVE_SPLIT) {
        DrawSolidRect(192, 28, 193, 208, COL_TRACK_DIVIDER);
    } else {
        DrawSolidRect(layout.mapViewport.x0 - 1, 28, layout.mapViewport.x0, 208, COL_TRACK_DIVIDER);
        DrawSolidRect(layout.mapViewport.x1, 28, layout.mapViewport.x1 + 1, 208, COL_TRACK_DIVIDER);
    }
    DrawSolidRect(0, 208, PORT_BOTTOM_SCREEN_WIDTH, 209, COL_TRACK_DIVIDER);
    DrawSolidRect(192, 209, 193, PORT_BOTTOM_SCREEN_HEIGHT, COL_TRACK_DIVIDER);

    DrawInteriorBadge(layout, inInterior);
    DrawAircraftTelemetry(layout, telemetry);
    DrawDistrictAndRange(layout, COL_TEXT_MUTED, 0, true);
    DrawDiagButton(layout, false);
    DrawHudElements(layout, ped);
    DrawSplitFooter(layout, inInterior);
}

void DrawDisc(float centerX, float centerY, float radius, const CRGBA &color)
{
    HorizonPt pts[kMaxPolyPoints];
    for (int i = 0; i < kMaxPolyPoints; i++) {
        const float angle = (float)i * (6.2831853f / (float)kMaxPolyPoints);
        pts[i].x = centerX + radius * cosf(angle);
        pts[i].y = centerY + radius * sinf(angle);
    }
    DrawConvexPoly2D(pts, kMaxPolyPoints, color);
}

void DrawTouchStick(PortTouchStick stick, const char *label)
{
    const bool held = PortBottomActiveTouchStick(g_uiState) == stick;
    int dx = 0;
    int dy = 0;
    if (held)
        PortTouchStickKnob(stick, g_uiState.lastX, g_uiState.lastY, &dx, &dy);

    const float cx = (float)PortTouchStickCenterX(stick);
    const float cy = (float)PORT_TOUCH_STICK_CENTER_Y;
    const float base = (float)PORT_TOUCH_STICK_BASE_RADIUS;
    const float knob = (float)PORT_TOUCH_STICK_KNOB_RADIUS;
    DrawDisc(cx, cy, base, held ? COL_GOLD : COL_TRACK_DIVIDER);
    DrawDisc(cx, cy, base - 2.0f, COL_MENU_CARD_BG);
    DrawDisc(cx + (float)dx, cy + (float)dy, knob, held ? COL_GOLD : COL_TEXT_MUTED);
    DrawDisc(cx + (float)dx, cy + (float)dy, knob - 2.0f, COL_PRESSED_FILL);
    PrintAsciiFit(cx + (float)dx, cy + (float)dy - 7.0f, 0.32f, 0.60f, FO_FONT_STYLE_STANDARD, FO_CENTRE, true, 0,
                  held ? COL_GOLD : COL_TEXT_PRIMARY, label, 2.0f * knob);
}

void DrawTouchSticksView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    const bool inInterior = IsPlayerInInterior(ped);
    AircraftTelemetry telemetry;
    SampleAircraftTelemetry(ped, &telemetry);
    PortBottomRect overlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
    int overlayCount = 0;
    if (inInterior)
        overlays[overlayCount++] = ComputeInteriorBadgeRect(layout);
    AppendAircraftTelemetryOverlays(layout, telemetry, overlays, &overlayCount);

    PortBottomSetMapOverlayClearance(overlayCount, overlays);
    DrawMapViewport(layout, 5.0f);
    PortBottomSetMapOverlayClearance(0, NULL);

    DrawSolidRect(0, PORT_TOUCH_STICK_TOP, PORT_BOTTOM_SCREEN_WIDTH, PORT_TOUCH_STICK_TOP + 1, COL_TRACK_DIVIDER);
    DrawInteriorBadge(layout, inInterior);
    DrawAircraftTelemetry(layout, telemetry);
    DrawDistrictAndRange(layout, COL_TEXT_MUTED, 0, true);
    DrawDiagButton(layout, false);
    DrawHudElements(layout, ped);
    DrawSplitFooter(layout, inInterior);
    DrawTouchStick(PORT_TOUCH_STICK_LEFT, "L");
    DrawTouchStick(PORT_TOUCH_STICK_RIGHT, "R");
}

void DrawExpandedMapView(const PortBottomLayout &layout, CPlayerPed *ped)
{
    const bool inInterior = IsPlayerInInterior(ped);
    AircraftTelemetry telemetry;
    SampleAircraftTelemetry(ped, &telemetry);
    const PortBottomRect rangeScrim = ComputeExpandedRangeScrimRect(layout);
    PortBottomRect overlays[PORT_BOTTOM_MAX_MAP_OVERLAYS];
    int overlayCount = 0;
    overlays[overlayCount++] = rangeScrim;
    if (inInterior && overlayCount < PORT_BOTTOM_MAX_MAP_OVERLAYS)
        overlays[overlayCount++] = ComputeInteriorBadgeRect(layout);
    AppendAircraftTelemetryOverlays(layout, telemetry, overlays, &overlayCount);

    PortBottomSetMapOverlayClearance(overlayCount, overlays);
    DrawMapViewport(layout, 6.0f);
    PortBottomSetMapOverlayClearance(0, NULL);

    DrawBorderedRect(rangeScrim.x0, rangeScrim.y0, rangeScrim.x1, rangeScrim.y1, COL_MAP_SCRIM_BG,
                     COL_MAP_SCRIM_BORDER);
    DrawDistrictAndRange(layout, COL_TEXT_PRIMARY, 1, false);
    DrawDiagButton(layout, true);
    DrawMapQuickPickerPills(layout);
    DrawInteriorBadge(layout, inInterior);
    DrawAircraftTelemetry(layout, telemetry);

    DrawBorderedRect(layout.footerRect.x0, layout.footerRect.y0, layout.footerRect.x1, layout.footerRect.y1,
                     COL_BG_WARM_BLACK, COL_TRACK_DIVIDER);
    const CRGBA &zoomCol = inInterior ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_OUT, "-", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_ZOOM_IN, "+", zoomCol, 0.32f, 0.60f, 0, false, false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CENTER, "CENTER",
                      g_uiState.followPlayer ? COL_GOLD : COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, g_uiState.followPlayer,
                      false);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_CLEAR_WP, "CLEAR",
                      g_uiState.waypointActive ? COL_TEXT_PRIMARY : COL_TEXT_MUTED, 0.32f, 0.60f, 0, false,
                      !g_uiState.waypointActive);
    DrawUnboxedButton(layout, PORT_BOTTOM_HIT_FULL_TOGGLE, "SPLIT", COL_TEXT_PRIMARY, 0.32f, 0.60f, 0, false, false);
}

void DrawIdleView(const PortBottomLayout &layout)
{
    DrawDiagButton(layout, false);
}

// Wrap ASCII text by measured proportional width so lines never clip inside maxWidth.
float DrawWrappedAscii(float x, float y, float maxWidth, float maxY, float scaleX, float scaleY, float lineStep,
                       const CRGBA &color, const char *text)
{
    if (!text || !text[0] || maxWidth <= 8.0f)
        return y;

    ConfigureFont(scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, color);
    char lineBuf[128];
    char testBuf[128];
    char gxtBuf[128];

    const char *p = text;
    float curY = y;
    while (*p && curY + lineStep <= maxY + 2.0f) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        if (*p == '\n') {
            p++;
            curY += lineStep;
            continue;
        }

        lineBuf[0] = '\0';
        int lineLen = 0;
        while (*p && *p != '\n') {
            const char *wordStart = p;
            while (*p && *p != ' ' && *p != '\n')
                p++;
            int wordLen = (int)(p - wordStart);
            if (wordLen <= 0)
                break;

            int needSep = lineLen > 0 ? 1 : 0;
            if (lineLen + needSep + wordLen >= (int)sizeof(testBuf) - 1) {
                if (lineLen > 0) {
                    p = wordStart;
                    break;
                }
                wordLen = (int)sizeof(testBuf) - 2;
                p = wordStart + wordLen;
            }

            if (lineLen > 0)
                memcpy(testBuf, lineBuf, (size_t)lineLen);
            if (needSep)
                testBuf[lineLen] = ' ';
            memcpy(testBuf + lineLen + needSep, wordStart, (size_t)wordLen);
            testBuf[lineLen + needSep + wordLen] = '\0';

            AsciiToGxtChar(testBuf, gxtBuf);
            ConfigureFont(scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, color);
            float measured = CFont::GetStringWidth(gxtBuf, true, false);
            if (measured <= maxWidth || lineLen == 0) {
                memcpy(lineBuf, testBuf, (size_t)(lineLen + needSep + wordLen + 1));
                lineLen += needSep + wordLen;
                while (*p == ' ')
                    p++;
                if (measured > maxWidth)
                    break;
            } else {
                p = wordStart;
                break;
            }
        }
        if (*p == '\n')
            p++;

        if (lineLen > 0) {
            PrintAsciiFit(x, curY, scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, color, lineBuf, maxWidth);
            curY += lineStep;
        }
    }
    return curY;
}

void DrawBadgePill(int x, int y, PortBottomMenuBadge badge, int *outNextX)
{
    const char *label = PortBottomMenuBadgeLabel(badge);
    if (!label || !label[0])
        return;

    CRGBA fill = COL_BADGE_2D_BG;
    CRGBA edge = COL_BADGE_2D_EDGE;
    CRGBA txt = COL_BADGE_2D_TXT;
    if (badge == PORT_MENU_BADGE_RESTART) {
        fill = COL_BADGE_RESTART_BG;
        edge = COL_BADGE_RESTART_EDGE;
        txt = COL_BADGE_RESTART_TXT;
    } else if (badge == PORT_MENU_BADGE_20FPS) {
        fill = COL_BADGE_20FPS_BG;
        edge = COL_BADGE_20FPS_EDGE;
        txt = COL_BADGE_20FPS_TXT;
    } else if (badge == PORT_MENU_BADGE_CUSTOM_BUILD) {
        fill = COL_WARN_BG;
        edge = COL_WARN_EDGE;
        txt = COL_WARN_TXT;
    }

    const float scaleX = 0.25f;
    const float scaleY = 0.48f;
    char gxtBuf[48];
    AsciiToGxtChar(label, gxtBuf);
    ConfigureFont(scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, txt);
    int textW = (int)(CFont::GetStringWidth(gxtBuf, true, false) + 0.5f);
    int pillW = textW + 12;
    if (x + pillW > 298)
        pillW = 298 - x;
    if (pillW < 24)
        return;

    DrawBorderedRect(x, y, x + pillW, y + 16, fill, edge);
    PrintAsciiFit((float)(x + 6), (float)(y + 3), scaleX, scaleY, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, txt, label,
                  (float)(pillW - 10));
    if (outNextX)
        *outNextX = x + pillW + 6;
}

const char *ScreenHeaderFallback(int screen)
{
    switch (screen) {
    case SCR_MAINMENU:
        return "MAIN MENU";
    case SCR_PAUSEMENU:
        return "PAUSE MENU";
    case SCR_OPTIONS:
        return "OPTIONS";
    case SCR_DISPLAY:
        return "DISPLAY & HUD";
    case SCR_DISPLAY_ADVANCED:
        return "GRAPHICS";
    case SCR_3DS_EFFECTS:
        return "ADVANCED EFFECTS";
    case SCR_AUDIO:
        return "AUDIO";
    case SCR_CONTROLLER_CONFIG_PC:
        return "CONTROLLER SETUP";
    case SCR_REDEFINE_CHOICE:
    case SCR_CONTROLLER_REDEFINE:
        return "VIEW CONTROLS";
    case SCR_CONTROLLER_JOYPADSETTINGS:
        return "JOYPAD SETTINGS";
    case SCR_3DS_BUTTON_MAP:
        return "BUTTON MAPPING";
    case SCR_3DS_STICK_MAP:
        return "STICK MAPPING";
    case SCR_GAME:
        return "GAME";
    case SCR_LOADGAME:
        return "LOAD GAME";
    case SCR_DELETEGAME:
        return "DELETE GAME";
    case SCR_SAVEGAMELIST:
        return "SAVE GAME";
    case SCR_MAP:
        return "SAN ANDREAS MAP";
    case SCR_STATS:
        return "STATS";
    case SCR_BRIEF:
        return "BRIEF";
    case SCR_LANGUAGE:
        return "LANGUAGE";
    case SCR_UPDATE:
        return "UPDATES";
    case SCR_3DS_CHEATS:
        return "CHEATS";
    case SCR_QUITTING_TO_OS:
        return "";
    default:
        return "";
    }
}

PortBottomMenuItemId ResolveActiveMenuItem(const char **outFallbackScreen)
{
    int screen = (int)FrontEndMenuManager.PortCurrentScreen();
    if (screen == SCR_MAIN)
        screen = FrontEndMenuManager.m_MainMenu ? SCR_MAINMENU : SCR_PAUSEMENU;
    if (outFallbackScreen)
        *outFallbackScreen = ScreenHeaderFallback(screen);

    if (screen == SCR_QUITTING_TO_OS)
        return PORT_MENU_ITEM_NONE;
    if (screen == SCR_UPDATE)
        return PORT_MENU_ITEM_SCREEN_UPDATE;
    if (screen == SCR_MAP)
        return PORT_MENU_ITEM_SCREEN_MAP;
    if (screen == SCR_STATS)
        return PORT_MENU_ITEM_SCREEN_STATS;
    if (screen == SCR_BRIEF)
        return PORT_MENU_ITEM_SCREEN_BRIEF;
    if (screen == SCR_CONTROLLER_REDEFINE)
        return PORT_MENU_ITEM_CTRL_REDEFINE_LIST;
    if (screen == SCR_3DS_BUTTON_MAP)
        return PORT_MENU_ITEM_CTRL_BUTTON_ROW;

    if (screen == SCR_NEWGAME || screen == SCR_LOADMISSION || screen == SCR_SURETOLOAD || screen == SCR_SURETODELETE ||
        screen == SCR_SAVEGAMEPROCEED || screen == SCR_DEFAULT_DISPLAY || screen == SCR_DEFAULT_GRAPHICS ||
        screen == SCR_DEFAULT_AUDIO || screen == SCR_DEFAULT_CONTROLS || screen == SCR_QUIT) {
        return PORT_MENU_ITEM_CONFIRM_DIALOG;
    }

    int opt = (int)FrontEndMenuManager.CurrentOption;
    if (opt < 0 || opt >= NUM_MENU_ENTRIES)
        return PORT_MENU_ITEM_NONE;
    const sMenuEntry &entry = aScreens[screen].m_aEntries[opt];
    const uint8 action = entry.m_nAction;
    const int8 target = entry.m_nTargetMenu;

    if (action == MENUOPT_BACK || action == MENUOPT_LEAVESAFEHOUSE)
        return PORT_MENU_ITEM_BACK_GENERIC;

    if (screen == SCR_LOADGAME || screen == SCR_DELETEGAME || screen == SCR_SAVEGAMELIST)
        return PORT_MENU_ITEM_GAME_SLOTS;
    if (screen == SCR_LANGUAGE)
        return PORT_MENU_ITEM_SCREEN_LANGUAGE;

    switch (action) {
    case MENUOPT_RESUME:
        return PORT_MENU_ITEM_PAUSE_RESUME;
    case MENUOPT_UPDATE_OPEN:
        return (screen == SCR_MAINMENU) ? PORT_MENU_ITEM_MAIN_UPDATE_AVAILABLE : PORT_MENU_ITEM_OPT_CHECK_UPDATES;
    case MENUOPT_CHEATS_OPEN:
        return PORT_MENU_ITEM_PAUSE_CHEATS;
    case MENUOPT_SLIDER_BRIGHTNESS:
        return PORT_MENU_ITEM_DISPLAY_TOP_BRIGHTNESS;
    case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
        return PORT_MENU_ITEM_DISPLAY_BOTTOM_BRIGHTNESS;
    case MENUOPT_ONOFF_LEGEND:
        return PORT_MENU_ITEM_DISPLAY_LEGEND;
    case MENUOPT_RADAR_MODE:
        return PORT_MENU_ITEM_DISPLAY_RADAR_MODE;
    case MENUOPT_HUD_MODE:
        return PORT_MENU_ITEM_DISPLAY_HUD_MODE;
    case MENUOPT_ONOFF_SUBTITLES:
        return PORT_MENU_ITEM_DISPLAY_SUBTITLES;
    case MENUOPT_ONOFF_GALLERY:
        return PORT_MENU_ITEM_DISPLAY_GALLERY;
    case MENUOPT_SLIDER_LOD:
        return PORT_MENU_ITEM_ADV_DRAW_DISTANCE;
    case MENUOPT_ONOFF_FRAME:
        return PORT_MENU_ITEM_ADV_FRAME_LIMITER;
    case MENUOPT_FX_QUALITY:
        return PORT_MENU_ITEM_ADV_FX_QUALITY;
    case MENUOPT_ONOFF_STEREO_3D:
        return PORT_MENU_ITEM_ADV_STEREO_3D;
    case MENUOPT_ONOFF_FPS_COUNTER:
        return PORT_MENU_ITEM_ADV_FPS_COUNTER;
    case MENUOPT_ONOFF_BLOOM:
        return PORT_MENU_ITEM_VFX_BLOOM;
    case MENUOPT_ONOFF_SHADOWS:
        return PORT_MENU_ITEM_VFX_SHADOWS;
    case MENUOPT_ONOFF_RT_SHADOW:
        return PORT_MENU_ITEM_VFX_PLAYER_SHADOW;
    case MENUOPT_ONOFF_FRAG_LIGHT:
        return PORT_MENU_ITEM_VFX_PED_FRAG_LIGHT;
    case MENUOPT_ONOFF_STENCIL_SHADOW:
        return PORT_MENU_ITEM_VFX_STENCIL_SHADOWS;
    case MENUOPT_ONOFF_MATFX_ENV:
        return PORT_MENU_ITEM_VFX_WORLD_REFLECTIONS;
    case MENUOPT_ONOFF_HQ_TEXTURES:
        return PORT_MENU_ITEM_VFX_HQ_TEXTURES;
    case MENUOPT_ONOFF_GPU_SKIN:
        return PORT_MENU_ITEM_VFX_GPU_SKINNING;
    case MENUOPT_3DS_BOTTOM_SCREEN:
        return PORT_MENU_ITEM_VFX_BOTTOM_SCREEN;
    case MENUOPT_3DS_TOP_HUD:
        return PORT_MENU_ITEM_VFX_TOP_HUD;
    case MENUOPT_3DS_TOP_2D:
        return PORT_MENU_ITEM_VFX_TOP_2D_MODE;
    case MENUOPT_SLIDER_MUSICVOLUME:
        return PORT_MENU_ITEM_AUDIO_MUSIC_VOL;
    case MENUOPT_SLIDER_SFXVOLUME:
        return PORT_MENU_ITEM_AUDIO_SFX_VOL;
    case MENUOPT_ONOFF_BASS:
        return PORT_MENU_ITEM_AUDIO_RADIO_EQ;
    case MENUOPT_AUTO_RETUNE:
        return PORT_MENU_ITEM_AUDIO_AUTO_TUNE;
    case MENUOPT_CHANNEL:
        return PORT_MENU_ITEM_AUDIO_RADIO_STATION;
    case MENUOPT_PLAY_MODE:
        return PORT_MENU_ITEM_USER_PLAY_MODE;
    case MENUOPT_ONOFF_MP3_MEDIA_SCAN:
        return PORT_MENU_ITEM_USER_AUTO_SCAN;
    case MENUOPT_SCAN:
        return PORT_MENU_ITEM_USER_SCAN;
    case MENUOPT_CHOOSE_NEWGAME:
        return PORT_MENU_ITEM_GAME_NEW;
    case MENUOPT_JUMP_CONTROLS_FOOT:
        return PORT_MENU_ITEM_CTRL_REDEFINE_FOOT;
    case MENUOPT_JUMP_CONTROLS_CAR:
        return PORT_MENU_ITEM_CTRL_REDEFINE_CAR;
    case MENUOPT_SLIDER_CPAD_SENS:
        return PORT_MENU_ITEM_CTRL_CPAD_SENS;
    case MENUOPT_SLIDER_CSTICK_SENS:
        return PORT_MENU_ITEM_CTRL_CSTICK_SENS;
    case MENUOPT_SLIDER_CSTICK_DEADZONE:
        return PORT_MENU_ITEM_CTRL_CSTICK_DEADZONE;
    case MENUOPT_STICK_CURVE:
        return PORT_MENU_ITEM_CTRL_STICK_CURVE;
    case MENUOPT_GYRO_AIM:
        return PORT_MENU_ITEM_CTRL_GYRO_AIM;
    case MENUOPT_SLIDER_GYRO_SENS:
        return PORT_MENU_ITEM_CTRL_GYRO_SENS;
    case MENUOPT_GYRO_LOCK_BREAK:
        return PORT_MENU_ITEM_CTRL_GYRO_LOCK_BREAK;
    case MENUOPT_GYRO_CALIBRATE:
        return PORT_MENU_ITEM_CTRL_GYRO_CALIBRATE;
    case MENUOPT_3DS_BUTTON_MAP:
        return PORT_MENU_ITEM_CTRL_BUTTON_MAP;
    case MENUOPT_3DS_STICK_PRESET:
        return PORT_MENU_ITEM_CTRL_STICK_PRESET;
    case MENUOPT_3DS_AXIS_MOVE_X:
    case MENUOPT_3DS_AXIS_MOVE_Y:
    case MENUOPT_3DS_AXIS_CAMERA_X:
    case MENUOPT_3DS_AXIS_CAMERA_Y:
        return PORT_MENU_ITEM_CTRL_STICK_AXIS;
    case MENUOPT_3DS_INVERT_MOVE_X:
    case MENUOPT_3DS_INVERT_MOVE_Y:
    case MENUOPT_3DS_INVERT_CAMERA_X:
    case MENUOPT_3DS_INVERT_CAMERA_Y:
        return PORT_MENU_ITEM_CTRL_STICK_INVERT;
    case MENUOPT_3DS_STICK_DEFAULTS:
        return PORT_MENU_ITEM_CTRL_STICK_DEFAULTS;
    case MENUOPT_JUMP:
        if (screen == SCR_MAINMENU) {
            if (target == SCR_GAME)
                return PORT_MENU_ITEM_MAIN_START_GAME;
            if (target == SCR_OPTIONS)
                return PORT_MENU_ITEM_MAIN_OPTIONS;
            if (target == SCR_QUIT)
                return PORT_MENU_ITEM_MAIN_QUIT;
        } else if (screen == SCR_PAUSEMENU) {
            if (target == SCR_GAME)
                return PORT_MENU_ITEM_PAUSE_GAME;
            if (target == SCR_MAP)
                return PORT_MENU_ITEM_PAUSE_MAP;
            if (target == SCR_STATS)
                return PORT_MENU_ITEM_PAUSE_STATS;
            if (target == SCR_BRIEF)
                return PORT_MENU_ITEM_PAUSE_BRIEF;
            if (target == SCR_OPTIONS)
                return PORT_MENU_ITEM_PAUSE_OPTIONS;
            if (target == SCR_QUIT)
                return PORT_MENU_ITEM_PAUSE_QUIT;
        } else if (screen == SCR_OPTIONS) {
            if (target == SCR_CONTROLLER_CONFIG_PC)
                return PORT_MENU_ITEM_OPT_CONTROLS;
            if (target == SCR_AUDIO)
                return PORT_MENU_ITEM_OPT_AUDIO;
            if (target == SCR_DISPLAY)
                return PORT_MENU_ITEM_OPT_DISPLAY;
            if (target == SCR_DISPLAY_ADVANCED)
                return PORT_MENU_ITEM_OPT_GRAPHICS;
            if (target == SCR_LANGUAGE)
                return PORT_MENU_ITEM_OPT_LANGUAGE;
        } else if (screen == SCR_DISPLAY) {
            if (target == SCR_DEFAULT_DISPLAY)
                return PORT_MENU_ITEM_DISPLAY_DEFAULTS;
        } else if (screen == SCR_DISPLAY_ADVANCED) {
            if (target == SCR_3DS_EFFECTS)
                return PORT_MENU_ITEM_ADV_VISUAL_EFFECTS;
            if (target == SCR_DEFAULT_GRAPHICS)
                return PORT_MENU_ITEM_GRAPHICS_DEFAULTS;
        } else if (screen == SCR_AUDIO) {
            if (target == SCR_AUDIO_MP3)
                return PORT_MENU_ITEM_AUDIO_USER_TRACKS;
            if (target == SCR_DEFAULT_AUDIO)
                return PORT_MENU_ITEM_AUDIO_DEFAULTS;
        } else if (screen == SCR_CONTROLLER_CONFIG_PC) {
            if (target == SCR_REDEFINE_CHOICE)
                return PORT_MENU_ITEM_CTRL_VIEW;
            if (target == SCR_3DS_STICK_MAP)
                return PORT_MENU_ITEM_CTRL_STICK_MAP;
            if (target == SCR_CONTROLLER_JOYPADSETTINGS)
                return PORT_MENU_ITEM_CTRL_JOYPAD;
            if (target == SCR_DEFAULT_CONTROLS)
                return PORT_MENU_ITEM_CTRL_DEFAULTS;
        } else if (screen == SCR_GAME) {
            if (target == SCR_LOADGAME)
                return PORT_MENU_ITEM_GAME_LOAD;
            if (target == SCR_DELETEGAME)
                return PORT_MENU_ITEM_GAME_DELETE;
        }
        break;
    default:
        break;
    }
    return PORT_MENU_ITEM_NONE;
}

// Format Gothic headers in Title Case and expand ampersands missing from the font.
void FormatGothicHeader(const char *src, char *dst, size_t dstSize)
{
    if (!dst || dstSize == 0)
        return;
    size_t out = 0;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    bool startOfWord = true;
    for (size_t i = 0; src[i] != '\0' && out + 1 < dstSize; i++) {
        const unsigned char ch = (unsigned char)src[i];
        if (ch == '&') {
            static const char kAnd[] = "and";
            for (size_t k = 0; k < 3 && out + 1 < dstSize; k++)
                dst[out++] = kAnd[k];
            startOfWord = false;
            continue;
        }
        if (startOfWord && strncmp(&src[i], "HUD", 3) == 0 && (src[i + 3] == '\0' || src[i + 3] == ' ')) {
            for (size_t k = 0; k < 3 && out + 1 < dstSize; k++)
                dst[out++] = src[i + k];
            i += 2;
            startOfWord = false;
            continue;
        }
        if (ch == ' ' || ch == '/' || ch == '-') {
            dst[out++] = (char)ch;
            startOfWord = true;
            continue;
        }
        if (ch >= 'A' && ch <= 'Z')
            dst[out++] = startOfWord ? (char)ch : (char)(ch - 'A' + 'a');
        else
            dst[out++] = (char)ch;
        startOfWord = false;
    }
    dst[out] = '\0';
}

void DrawMenuDescriptionView(const PortBottomLayout &layout)
{
    const char *fallbackScreen = "";
    PortBottomMenuItemId itemId = ResolveActiveMenuItem(&fallbackScreen);

    PortUpdateStatus updateStatus;
    PortUpdateGetStatus(&updateStatus);

    PortBottomMenuDescription desc;
    PortBottomDescribeMenuOption(itemId, FrontEndMenuManager.m_MainMenu != 0, updateStatus.customBranding, &desc);

    PortControlMapCard mapCard;
    const bool stickCard = itemId == PORT_MENU_ITEM_CTRL_STICK_PRESET || itemId == PORT_MENU_ITEM_CTRL_STICK_AXIS ||
                           itemId == PORT_MENU_ITEM_CTRL_STICK_INVERT || itemId == PORT_MENU_ITEM_CTRL_STICK_DEFAULTS;
    if (itemId == PORT_MENU_ITEM_CTRL_BUTTON_ROW) {
        PortFrontendDescribeControlMap(FrontEndMenuManager.ListSelection, &mapCard);
        desc.optionTitle = mapCard.title;
        desc.body = mapCard.body;
        desc.warning = mapCard.warning;
    } else if (stickCard) {
        PortFrontendDescribeControlMap(-1, &mapCard);
    }

    const char *screenTitle = (desc.screenTitle && desc.screenTitle[0]) ? desc.screenTitle : fallbackScreen;
    if (!screenTitle || !screenTitle[0]) {
        DrawDiagButton(layout, false);
        return;
    }

    char headerTitle[64];
    FormatGothicHeader(screenTitle, headerTitle, sizeof(headerTitle));

    // Top screen-header strip matching top-screen Gothic blue title styling.
    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, 28, COL_MENU_HEADER_BG);
    DrawSolidRect(0, 28, PORT_BOTTOM_SCREEN_WIDTH, 29, COL_MENU_STEEL);
    const float headerMaxW = g_uiState.diagCompiled ? 244.0f : 296.0f;
    PrintAsciiFit(12.0f, 4.0f, 0.46f, 0.85f, FO_FONT_STYLE_BANK, FO_LEFT, true, 1, COL_MENU_LIGHTBLUE, headerTitle,
                  headerMaxW);
    DrawDiagButton(layout, false);

    if (!desc.hasContent)
        return;

    const bool hasWarning = desc.warning && desc.warning[0] != '\0';
    const bool hasCustomBadge = (desc.badges & PORT_MENU_BADGE_CUSTOM_BUILD) != 0;
    const CRGBA &accentCol = hasCustomBadge ? COL_WARN_EDGE : COL_GOLD;

    // Warm dark framed description card with gold or amber left accent bar.
    DrawBorderedRect(10, 36, 310, 230, COL_MENU_CARD_BG, COL_TRACK_DIVIDER);
    DrawSolidRect(10, 36, 13, 230, accentCol);

    float curY = 44.0f;
    const bool hasTitle = desc.optionTitle && desc.optionTitle[0] != '\0';
    if (hasTitle) {
        PrintAsciiFit(22.0f, curY, 0.40f, 0.78f, FO_FONT_STYLE_SPACEAGE, FO_LEFT, true, 1, COL_GOLD, desc.optionTitle,
                      278.0f);
        curY += 20.0f;
    }

    if (desc.badges != PORT_MENU_BADGE_NONE) {
        int pillX = 22;
        const int pillY = (int)curY + 1;
        const PortBottomMenuBadge order[4] = {
            PORT_MENU_BADGE_RESTART,
            PORT_MENU_BADGE_20FPS,
            PORT_MENU_BADGE_2D_ONLY,
            PORT_MENU_BADGE_CUSTOM_BUILD,
        };
        for (int i = 0; i < 4; i++) {
            if ((desc.badges & (uint32_t)order[i]) != 0)
                DrawBadgePill(pillX, pillY, order[i], &pillX);
        }
        curY += 22.0f;
    }

    if (hasTitle || desc.badges != PORT_MENU_BADGE_NONE) {
        DrawSolidRect(22, (int)curY, 298, (int)curY + 1, COL_TRACK_DIVIDER);
        curY += hasWarning ? 6.0f : 8.0f;
    } else {
        curY += 4.0f;
    }

    const bool isUpdaterItem = (itemId == PORT_MENU_ITEM_SCREEN_UPDATE || itemId == PORT_MENU_ITEM_OPT_CHECK_UPDATES ||
                                itemId == PORT_MENU_ITEM_MAIN_UPDATE_AVAILABLE);
    const bool hasReleaseNotes = isUpdaterItem && updateStatus.releaseNotes[0] != '\0';
    const float bodySx = hasWarning ? 0.30f : 0.32f;
    const float bodySy = hasWarning ? 0.58f : 0.62f;
    const float bodyStep = hasWarning ? 13.0f : 15.0f;
    const float bodyMaxY = hasWarning ? 136.0f : (isUpdaterItem ? 182.0f : 222.0f);
    if (!hasReleaseNotes)
        curY = DrawWrappedAscii(22.0f, curY, 276.0f, bodyMaxY, bodySx, bodySy, bodyStep, COL_TEXT_PRIMARY, desc.body);
    if (stickCard)
        DrawWrappedAscii(22.0f, curY + 6.0f, 276.0f, bodyMaxY, bodySx, bodySy, bodyStep, COL_MENU_LIGHTBLUE,
                         mapCard.body);

    if (isUpdaterItem) {
        char infoLine[128];
        const char *ver = updateStatus.currentVersion[0] ? updateStatus.currentVersion : "0.0.0";
        if (updateStatus.latestVersion[0])
            snprintf(infoLine, sizeof(infoLine), "Installed: v%s (CIA)  Latest: v%s", ver,
                     updateStatus.latestVersion);
        else
            snprintf(infoLine, sizeof(infoLine), "Installed: v%s (CIA)", ver);

        if (hasReleaseNotes) {
            const float notesMaxY = hasWarning ? 154.0f : 224.0f;
            float metaY = DrawWrappedAscii(22.0f, curY, 276.0f, curY + 28.0f, 0.29f, 0.56f, 14.0f, COL_MENU_LIGHTBLUE,
                                           infoLine);
            if (metaY + 14.0f <= notesMaxY) {
                DrawSolidRect(22, (int)metaY + 2, 298, (int)metaY + 3, COL_TRACK_DIVIDER);
                metaY += 6.0f;
                PrintAsciiFit(22.0f, metaY, 0.27f, 0.52f, FO_FONT_STYLE_SPACEAGE, FO_LEFT, true, 0, COL_GOLD,
                              "RELEASE NOTES", 276.0f);
                metaY += 13.0f;
                DrawWrappedAscii(22.0f, metaY, 276.0f, notesMaxY, 0.27f, 0.52f, 12.5f, COL_TEXT_PRIMARY,
                                 updateStatus.releaseNotes);
            }
        } else if (!hasWarning) {
            float metaY = curY + 4.0f;
            if (metaY < 186.0f) {
                metaY = DrawWrappedAscii(22.0f, metaY, 276.0f, 206.0f, 0.29f, 0.56f, 14.0f, COL_MENU_LIGHTBLUE,
                                         infoLine);
                if (itemId == PORT_MENU_ITEM_SCREEN_UPDATE && updateStatus.detail[0] && metaY < 210.0f) {
                    DrawWrappedAscii(22.0f, metaY + 2.0f, 276.0f, 224.0f, 0.28f, 0.54f, 13.5f, COL_TEXT_MUTED,
                                     updateStatus.detail);
                }
            }
        } else {
            const float infoY = curY + 5.0f;
            if (infoY + 11.0f <= 156.0f) {
                PrintAsciiFit(22.0f, infoY, 0.27f, 0.52f, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0,
                              COL_MENU_LIGHTBLUE, infoLine, 276.0f);
            }
        }
    }

    if (hasWarning) {
        DrawBorderedRect(18, 158, 302, 224, COL_WARN_BG, COL_WARN_EDGE);
        DrawWrappedAscii(24.0f, 163.0f, 272.0f, 222.0f, 0.28f, 0.54f, 13.0f, COL_WARN_TXT, desc.warning);
    }
}

// Draw a raised, chamfered keycap with top highlight and lower extrusion.
void DrawCheatRaisedKeycap(const PortBottomRect &face, const CRGBA &fill, const CRGBA &bevelLight,
                           const CRGBA &bevelShade, bool pressed, bool focused)
{
    const int x0 = face.x0;
    const int x1 = face.x1;
    const int y0 = face.y0 + (pressed ? 1 : 0);
    const int y1 = face.y1;
    const int lowerH = pressed ? 1 : PORT_CHEAT_KB_LOWER_EDGE;
    const int faceY1 = y1 - lowerH;

    if (x1 - x0 < 6 || faceY1 - y0 < 6)
        return;

    // Darker lower extrusion underneath the raised cap.
    DrawSolidRect(x0 + 1, faceY1 - 1, x1 - 1, y1, COL_KB_EDGE);
    DrawSolidRect(x0, faceY1 - 1, x1, y1 - 1, COL_KB_EDGE);

    // Chamfered main face body.
    DrawSolidRect(x0 + 1, y0, x1 - 1, faceY1, fill);
    DrawSolidRect(x0, y0 + 1, x1, faceY1 - 1, fill);

    // Top light bevel and bottom shade bevel.
    DrawSolidRect(x0 + 1, y0, x1 - 1, y0 + 1, bevelLight);
    DrawSolidRect(x0 + 1, faceY1 - 1, x1 - 1, faceY1, bevelShade);
    DrawSolidRect(x0, y0 + 1, x0 + 1, faceY1 - 1, bevelLight);
    DrawSolidRect(x1 - 1, y0 + 1, x1, faceY1 - 1, bevelShade);

    // Crisp gold outline showing D-Pad cursor focus without obscuring the face.
    if (focused && !pressed) {
        DrawSolidRect(x0 + 1, y0, x1 - 1, y0 + 1, COL_GOLD);
        DrawSolidRect(x0 + 1, faceY1 - 1, x1 - 1, faceY1, COL_GOLD);
        DrawSolidRect(x0, y0 + 1, x0 + 1, faceY1 - 1, COL_GOLD);
        DrawSolidRect(x1 - 1, y0 + 1, x1, faceY1 - 1, COL_GOLD);
    }
}

void DrawCheatKeyBadge(int x0, int y0, int w, int h, const char *badgeText, const CRGBA &fill, const CRGBA &rim,
                       const CRGBA &ink)
{
    DrawSolidRect(x0 + 1, y0, x0 + w - 1, y0 + h, rim);
    DrawSolidRect(x0, y0 + 1, x0 + w, y0 + h - 1, rim);
    if (w > 2 && h > 2)
        DrawSolidRect(x0 + 1, y0 + 1, x0 + w - 1, y0 + h - 1, fill);
    PrintPickerAscii(x0 + w / 2, y0 + 2, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                     FO_CENTRE, ink, badgeText, w - 2);
}

void DrawCheatsKeyboardView()
{
    const PortCheatKbLayout &layout = PortCheatsKeyboardLayout();
    const PortCheatKbState &state = PortCheatsKeyboardState();
    const uint32_t nowMs = (uint32_t)CTimer::GetCurrentTimeInPauseMode();
    const bool caretVisible = ((nowMs / 500u) & 1u) == 0u;
    const bool statusVisible = PortCheatKbStatusVisible(state, nowMs);
    const bool readyToSubmit = state.inputLen >= PORT_CHEAT_KB_MIN_CODE_LEN;

    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT, COL_BG_WARM_BLACK);

    // Top recessed input and feedback strip.
    const PortBottomRect &bar = layout.inputBar;
    const bool invalidStatus = statusVisible && state.status == PORT_CHEAT_KB_STATUS_INVALID;
    CRGBA wellBg = COL_KB_WELL_BG;
    CRGBA wellBorder = readyToSubmit ? COL_GOLD : COL_MENU_STEEL;
    if (invalidStatus) {
        wellBg = COL_KB_ERR_BG;
        wellBorder = COL_KB_ERR_EDGE;
    } else if (state.inputLen == 0 && statusVisible) {
        if (state.status == PORT_CHEAT_KB_STATUS_ACTIVATED) {
            wellBg = COL_KB_OK_BG;
            wellBorder = COL_KB_OK_EDGE;
        } else if (state.status == PORT_CHEAT_KB_STATUS_DEACTIVATED) {
            wellBg = COL_WARN_BG;
            wellBorder = COL_GOLD;
        }
    }
    DrawBorderedRect(bar.x0, bar.y0, bar.x1, bar.y1, wellBg, wellBorder);

    if (state.inputLen > 0 && invalidStatus) {
        PrintPickerAscii(bar.x1 - 7, bar.y0 + 11, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                         FO_RIGHT, COL_KB_ERR_TXT, "INVALID CHEAT", 92);
    } else {
        char countBuf[16];
        snprintf(countBuf, sizeof(countBuf), "%d/%d", state.inputLen, PORT_CHEAT_KB_MAX_INPUT);
        PrintPickerAscii(bar.x1 - 7, bar.y0 + 11, PORT_PICKER_FONT_TILE_COMPACT_SX, PORT_PICKER_FONT_TILE_COMPACT_SY,
                         FO_RIGHT, COL_TEXT_MUTED, countBuf, 44);
    }

    if (state.inputLen > 0) {
        float textSx = 0.36f;
        float textSy = 0.72f;
        const int rightReserve = invalidStatus ? 110 : 58;
        const int caretLimit = invalidStatus ? 98 : 46;
        const float maxCodeW = (float)(bar.x1 - bar.x0 - rightReserve);
        char codeGxt[64];
        AsciiToGxtChar(state.input, codeGxt);
        ConfigureFont(textSx, textSy, FO_FONT_STYLE_STANDARD, FO_LEFT, true, 0, COL_TEXT_PRIMARY);
        float measured = CFont::GetStringWidth(codeGxt, true, false);
        if (measured > maxCodeW) {
            PortUiFitScaleUniform(maxCodeW, measured, &textSx, &textSy);
            CFont::SetScale(textSx, textSy);
            measured = CFont::GetStringWidth(codeGxt, true, false);
        }
        CFont::PrintString((float)(bar.x0 + 8), (float)(bar.y0 + 9), codeGxt);
        if (caretVisible) {
            if (measured > maxCodeW)
                measured = maxCodeW;
            const int cx = bar.x0 + 10 + (int)(measured + 0.5f);
            if (cx + 2 < bar.x1 - caretLimit)
                DrawSolidRect(cx, bar.y0 + 9, cx + 2, bar.y0 + 23, COL_GOLD);
        }
    } else if (statusVisible) {
        const char *msg = "CHEAT ACTIVATED";
        CRGBA msgCol = COL_KB_OK_TXT;
        if (state.status == PORT_CHEAT_KB_STATUS_DEACTIVATED) {
            msg = "CHEAT DEACTIVATED";
            msgCol = COL_WARN_TXT;
        } else if (state.status == PORT_CHEAT_KB_STATUS_INVALID) {
            msg = "INVALID CHEAT";
            msgCol = COL_KB_ERR_TXT;
        }
        PrintPickerAscii(bar.x0 + 10, bar.y0 + 10, PORT_PICKER_FONT_SUBHEADER_SX, PORT_PICKER_FONT_SUBHEADER_SY,
                         FO_LEFT, msgCol, msg, bar.x1 - bar.x0 - 56);
    } else {
        PrintPickerAscii(bar.x0 + 10, bar.y0 + 10, PORT_PICKER_FONT_SUBHEADER_SX, PORT_PICKER_FONT_SUBHEADER_SY,
                         FO_LEFT, COL_TEXT_MUTED, "ENTER CHEAT CODE", bar.x1 - bar.x0 - 56);
    }

    // Render five bevelled keycap rows using a 40 px touch pitch.
    for (int i = 0; i < layout.keyCount; i++) {
        const PortCheatKbKey &key = layout.keys[i];
        const bool pressed = state.touchDown && state.pressedIndex == i;
        const bool focused = state.focusIndex == i;

        CRGBA fill = COL_KB_CHAR_FILL;
        CRGBA light = COL_KB_CHAR_LIGHT;
        CRGBA shade = COL_KB_CHAR_SHADE;
        CRGBA ink = COL_TEXT_PRIMARY;
        bool faded = false;

        if (pressed) {
            fill = COL_GOLD;
            light = COL_KB_HELD_LIGHT;
            shade = COL_KB_HELD_SHADE;
            ink = COL_BG_WARM_BLACK;
        } else if (key.kind == PORT_CHEAT_KB_ENTER) {
            if (readyToSubmit) {
                fill = COL_KB_PRIMARY_FILL;
                light = COL_KB_PRIMARY_LIGHT;
                shade = COL_KB_PRIMARY_SHADE;
                ink = COL_BG_WARM_BLACK;
            } else {
                fill = COL_KB_PRIMARY_IDLE;
                light = COL_TRACK_DIVIDER;
                shade = COL_KB_EDGE;
                ink = COL_GOLD;
            }
        } else if (key.kind == PORT_CHEAT_KB_BACKSPACE || key.kind == PORT_CHEAT_KB_CLEAR) {
            faded = state.inputLen == 0;
            fill = faded ? COL_KB_ACTION_FADED : COL_KB_ACTION_FILL;
            light = faded ? COL_TRACK_DIVIDER : COL_KB_ACTION_LIGHT;
            shade = COL_KB_CHAR_SHADE;
            ink = faded ? COL_TEXT_MUTED : COL_TEXT_PRIMARY;
        } else if (key.kind == PORT_CHEAT_KB_BACK) {
            fill = COL_KB_ACTION_FILL;
            light = COL_KB_ACTION_LIGHT;
            shade = COL_KB_CHAR_SHADE;
            ink = COL_MENU_LIGHTBLUE;
        }

        DrawCheatRaisedKeycap(key.face, fill, light, shade, pressed, focused);

        const int cx = (key.face.x0 + key.face.x1) / 2;
        const int faceH = (key.face.y1 - (pressed ? 1 : PORT_CHEAT_KB_LOWER_EDGE)) - (key.face.y0 + (pressed ? 1 : 0));
        const int faceTop = key.face.y0 + (pressed ? 1 : 0);

        if (key.kind == PORT_CHEAT_KB_CHAR) {
            PrintPickerAscii(cx, faceTop + (faceH - 15) / 2, 0.39f, 0.78f, FO_CENTRE, ink, key.label,
                             key.face.x1 - key.face.x0 - 4);
        } else {
            const int badgeH = 13;
            const int badgeW = (key.badge && strlen(key.badge) > 1) ? 38 : 15;
            const int labelW = (int)(MeasureAsciiWidth(key.label, PORT_PICKER_FONT_HEADER_SX,
                                                       PORT_PICKER_FONT_HEADER_SY, FO_FONT_STYLE_STANDARD) +
                                     0.5f);
            const int gap = 5;
            const int groupW = badgeW + gap + labelW;
            const int startX = cx - groupW / 2;
            const int badgeY = faceTop + (faceH - badgeH) / 2;

            CRGBA bFill = pressed ? COL_BG_WARM_BLACK : COL_KB_BADGE_FILL;
            CRGBA bRim = pressed ? COL_KB_HELD_SHADE : (faded ? COL_TRACK_DIVIDER : COL_KB_BADGE_RIM);
            CRGBA bInk = pressed ? COL_GOLD : (key.kind == PORT_CHEAT_KB_ENTER && readyToSubmit ? COL_GOLD : ink);
            if (key.badge)
                DrawCheatKeyBadge(startX, badgeY, badgeW, badgeH, key.badge, bFill, bRim, bInk);

            PrintPickerAscii(startX + badgeW + gap, faceTop + (faceH - 12) / 2, PORT_PICKER_FONT_HEADER_SX,
                             PORT_PICKER_FONT_HEADER_SY, FO_LEFT, ink, key.label,
                             key.face.x1 - (startX + badgeW + gap) - 3);
        }
    }
}

// Fill an ellipse from convex wedges that share its centre.
void DrawFilledEllipse(float cx, float cy, float rx, float ry, const CRGBA &color)
{
    const int WEDGES = 8;
    const int ARC_STEPS = 4;
    for (int w = 0; w < WEDGES; w++) {
        HorizonPt pts[ARC_STEPS + 2];
        pts[0].x = cx;
        pts[0].y = cy;
        for (int i = 0; i <= ARC_STEPS; i++) {
            const float angle = 2.0f * PI * (float)(w * ARC_STEPS + i) / (float)(WEDGES * ARC_STEPS);
            pts[i + 1].x = cx + cosf(angle) * rx;
            pts[i + 1].y = cy + sinf(angle) * ry;
        }
        DrawConvexPoly2D(pts, ARC_STEPS + 2, color);
    }
}

void DrawPoolCueBall(const PortPoolTouchState &pool)
{
    const float cx = (float)PORT_POOL_BALL_CX;
    const float cy = (float)PORT_POOL_BALL_CY;
    const float r = (float)PORT_POOL_BALL_R;
    DrawFilledEllipse(cx, cy, r, r, COL_TEXT_MUTED);
    DrawFilledEllipse(cx, cy, r - 1.5f, r - 1.5f, COL_TEXT_PRIMARY);

    // The inner area marks where the cue tip can reach.
    const float reachX = PORT_POOL_TIP_REACH * 2.0f / PORT_POOL_BALL_WIDTH * r;
    const float reachY = PORT_POOL_TIP_REACH * 2.0f / PORT_POOL_BALL_HEIGHT * r;
    DrawFilledEllipse(cx, cy, reachX, reachY, COL_TEXT_MUTED);
    DrawFilledEllipse(cx, cy, reachX - 1.0f, reachY - 1.0f, COL_BALL_REACH);
    DrawSolidRect(PORT_POOL_BALL_CX - 5, PORT_POOL_BALL_CY, PORT_POOL_BALL_CX + 6, PORT_POOL_BALL_CY + 1,
                  COL_TEXT_MUTED);
    DrawSolidRect(PORT_POOL_BALL_CX, PORT_POOL_BALL_CY - 5, PORT_POOL_BALL_CX + 1, PORT_POOL_BALL_CY + 6,
                  COL_TEXT_MUTED);

    float x = cx;
    float y = cy;
    PortPoolTipToScreen(pool.tipX, pool.tipY, &x, &y);
    DrawFilledEllipse(x, y, 8.0f, 8.0f, COL_BLACK);
    DrawFilledEllipse(x, y, 6.5f, 6.5f, COL_MENU_STEEL);
}

void DrawPoolStroke(const PortPoolTouchState &pool, const PortBottomRect &r)
{
    const bool held = pool.held == PORT_POOL_WIDGET_STROKE;
    const int cx = (r.x0 + r.x1) / 2;
    const int restY = held ? pool.strokeAnchorY : r.y0 + 92;
    int cueY = held ? pool.y : restY;
    if (cueY < r.y0 + 44)
        cueY = r.y0 + 44;
    if (cueY > r.y1 - 26)
        cueY = r.y1 - 26;

    PrintPickerAscii(cx, r.y0 + 6, PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY, FO_CENTRE, COL_GOLD, "SHOT",
                     r.x1 - r.x0 - 8);
    PrintPickerAscii(cx, r.y0 + 22, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE, COL_TEXT_PRIMARY,
                     "PUSH UP TO SHOOT", r.x1 - r.x0 - 8);
    PrintPickerAscii(cx, r.y1 - 18, PORT_PICKER_FONT_CLOSE_SX, PORT_PICKER_FONT_CLOSE_SY, FO_CENTRE, COL_TEXT_PRIMARY,
                     "PULL DOWN FIRST", r.x1 - r.x0 - 8);
    if (restY > r.y0 + 40 && restY < r.y1 - 22)
        DrawSolidRect(r.x0 + 14, restY, r.x1 - 14, restY + 1, COL_TRACK_DIVIDER);
    // Cue seen from above, with its tip toward the top.
    DrawSolidRect(cx - 5, cueY, cx + 5, r.y1 - 22, COL_PAROLE);
    DrawSolidRect(cx - 5, cueY, cx + 5, cueY + 4, COL_TEXT_PRIMARY);
    DrawSolidRect(cx - 5, cueY - 3, cx + 5, cueY, COL_MENU_STEEL);
}

void DrawPoolStickPad(const PortPoolTouchState &pool, const PortPoolWidget &widget)
{
    const PortBottomRect &r = widget.rect;
    const bool horizontal = widget.id == PORT_POOL_WIDGET_AIM;
    const bool held = pool.held == widget.id;
    const int cx = held ? pool.startX : (r.x0 + r.x1) / 2;
    const int cy = held && !horizontal ? pool.startY : (r.y0 + r.y1) / 2 + 8;
    PrintPickerAscii((r.x0 + r.x1) / 2, r.y0 + 6, PORT_PICKER_FONT_TILE_SX, PORT_PICKER_FONT_TILE_SY, FO_CENTRE,
                     held ? COL_GOLD : COL_TEXT_PRIMARY, widget.label, r.x1 - r.x0 - 8);
    DrawSolidRect(r.x0 + 14, cy, r.x1 - 14, cy + 1, COL_TRACK_DIVIDER);
    if (!horizontal)
        DrawSolidRect(cx, r.y0 + 24, cx + 1, r.y1 - 8, COL_TRACK_DIVIDER);
    float knobX = (float)(held ? pool.x : cx);
    float knobY = (float)(held && !horizontal ? pool.y : cy);
    if (knobX < (float)(r.x0 + 14))
        knobX = (float)(r.x0 + 14);
    if (knobX > (float)(r.x1 - 14))
        knobX = (float)(r.x1 - 14);
    if (knobY < (float)(r.y0 + 14))
        knobY = (float)(r.y0 + 14);
    if (knobY > (float)(r.y1 - 14))
        knobY = (float)(r.y1 - 14);
    DrawFilledEllipse(knobX, knobY, 12.0f, 12.0f, held ? COL_GOLD : COL_MENU_STEEL);
}

void DrawPoolView()
{
    const PortPoolTouchState &pool = PortPoolUiState();
    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, PORT_BOTTOM_SCREEN_HEIGHT, COL_BG_WARM_BLACK);
    DrawSolidRect(0, 0, PORT_BOTTOM_SCREEN_WIDTH, 27, COL_MENU_HEADER_BG);
    DrawSolidRect(0, 27, PORT_BOTTOM_SCREEN_WIDTH, 28, COL_TRACK_DIVIDER);
    PrintPickerAscii(10, 7, PORT_PICKER_FONT_HEADER_SX, PORT_PICKER_FONT_HEADER_SY, FO_LEFT, COL_GOLD, "POOL", 76);

    PortPoolLayout layout;
    PortPoolGetLayout(pool.phase, &layout);
    if (layout.count == 0) {
        PrintPickerAscii(PORT_BOTTOM_SCREEN_WIDTH / 2, 112, PORT_PICKER_FONT_HEADER_SX, PORT_PICKER_FONT_HEADER_SY,
                         FO_CENTRE, COL_TEXT_MUTED, PortPoolPhaseTitle(pool.phase), 280);
        return;
    }
    PrintPickerAscii(PORT_BOTTOM_SCREEN_WIDTH / 2, 7, PORT_PICKER_FONT_SUBHEADER_SX, PORT_PICKER_FONT_SUBHEADER_SY,
                     FO_CENTRE, COL_TEXT_PRIMARY, PortPoolPhaseTitle(pool.phase), 180);

    for (int i = 0; i < layout.count; i++) {
        const PortPoolWidget &widget = layout.widgets[i];
        const PortBottomRect &r = widget.rect;
        const bool held = pool.held == widget.id;
        const bool pressed = widget.button != 0 && PortPoolWidgetPressed(pool, widget.id);
        DrawBorderedRect(r.x0, r.y0, r.x1, r.y1, pressed ? COL_PRESSED_FILL : COL_MENU_CARD_BG,
                         pressed || (held && !widget.button) ? COL_GOLD : COL_TRACK_DIVIDER);
        if (widget.id == PORT_POOL_WIDGET_CUE_BALL)
            DrawPoolCueBall(pool);
        else if (widget.id == PORT_POOL_WIDGET_STROKE)
            DrawPoolStroke(pool, r);
        else if (!widget.button)
            DrawPoolStickPad(pool, widget);
        else
            PrintPickerAscii((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 - 6, PORT_PICKER_FONT_TILE_SX,
                             PORT_PICKER_FONT_TILE_SY, FO_CENTRE, pressed ? COL_GOLD : COL_TEXT_PRIMARY, widget.label,
                             r.x1 - r.x0 - 8);
    }
}

bool ComputeLiveGameplayFlag(bool inMenu)
{
    if (gGameState != GS_PLAYING_GAME || inMenu)
        return false;
    bool darkHold = TheCamera.GetScreenFadeStatus() == DARK_SCREEN && TheCamera.GetFadingDirection() != FADING_IN;
    return FindPlayerPed() != NULL && !darkHold && !CCutsceneMgr::IsCutsceneProcessing() && !TheCamera.m_WideScreenOn;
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

void PortBottomUiSyncState(bool uiReady, bool inMenu, bool inGameplayScene, int screenMode, int topHudMode)
{
    EnsureInitialized();
    PortBottomStateSetScreenMode(g_uiState, screenMode);
    PortBottomStateSetTopHudMode(g_uiState, topHudMode);
    g_uiState.gameplayStarted = uiReady;
    g_uiState.inMenu = inMenu;
    g_uiState.inGameplayScene = inGameplayScene;
    SyncLiveInteractionFlags();
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiOnMenuTransition(bool menuOpen)
{
    EnsureInitialized();
    if (menuOpen)
        PortBottomTouchCancel(g_uiState);
    g_uiState.gameplayStarted = true;
    g_uiState.inMenu = menuOpen;
    g_uiState.inGameplayScene = menuOpen ? false : ComputeLiveGameplayFlag(false);
    SyncLiveInteractionFlags();
    PortBottomThrottleForceDirty(g_bottomThrottle);
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiClearForTransition()
{
    EnsureInitialized();
    PortBottomThrottleForceDirty(g_bottomThrottle);
    if (!PortRenderBottomReady())
        return;

    CSprite2d::RenderVertexBuffer();
    CFont::RenderFontBuffer();
    CSprite::FlushSpriteBuffer();

    const float savedScaleX = CSprite2d::ms_fScreenXScale;
    const float savedOffsetX = CSprite2d::ms_fScreenXOffset;
    const float savedScaleY = CSprite2d::ms_fScreenYScale;
    const float savedOffsetY = CSprite2d::ms_fScreenYOffset;
    const bool savedCentred43 = CSprite2d::ms_bCentred43;
    CSprite2d::ms_fScreenXScale = 1.0f;
    CSprite2d::ms_fScreenXOffset = 0.0f;
    CSprite2d::ms_fScreenYScale = 1.0f;
    CSprite2d::ms_fScreenYOffset = 0.0f;
    CSprite2d::ms_bCentred43 = false;

    if (PortRenderBeginBottom())
        PortRenderEndBottom();

    CSprite2d::ms_fScreenXScale = savedScaleX;
    CSprite2d::ms_fScreenXOffset = savedOffsetX;
    CSprite2d::ms_fScreenYScale = savedScaleY;
    CSprite2d::ms_fScreenYOffset = savedOffsetY;
    CSprite2d::ms_bCentred43 = savedCentred43;
}

void PortBottomUiSetScreenMode(int mode)
{
    EnsureInitialized();
    const int prevMode = g_uiState.screenMode;
    PortBottomStateSetScreenMode(g_uiState, mode);
    if (g_uiState.screenMode != prevMode)
        PortBottomThrottleForceDirty(g_bottomThrottle);
    PortRenderSetBottomMode(PortBottomWantsGpuOutput(g_uiState), PortBottomWantsDiagConsole(g_uiState));
}

void PortBottomUiSetTopHudMode(int mode)
{
    EnsureInitialized();
    const int prevMode = g_uiState.topHudMode;
    PortBottomStateSetTopHudMode(g_uiState, mode);
    if (g_uiState.topHudMode != prevMode)
        PortBottomThrottleForceDirty(g_bottomThrottle);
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

bool PortBottomUiIsPoolViewActive()
{
    EnsureInitialized();
    return PortBottomResolveView(g_uiState) == PORT_BOTTOM_VIEW_POOL;
}

void PortBottomUiResetForMenu()
{
    EnsureInitialized();
    g_uiState.diagActive = false;
    g_uiState.fullMapOverride = false;
    g_uiState.overlayMode = PORT_BOTTOM_OVERLAY_NONE;
    g_uiState.pendingSelectionValue = -1;
    g_uiState.pressedPickerValue = -1;
    g_uiState.followPlayer = true;
    g_uiState.rotateWithCamera = true;
    g_uiState.mapRange = PORT_BOTTOM_MAP_DEFAULT_RANGE;
    g_radioPendingTarget = false;
    g_lastRenderedView = PORT_BOTTOM_VIEW_NONE;
    PortBottomTouchCancel(g_uiState);
    PortBottomThrottleReset(g_bottomThrottle);
}

void PortBottomUiMarkDirty(void)
{
    EnsureInitialized();
    PortBottomThrottleForceDirty(g_bottomThrottle);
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
    if (!g_uiState.diagActive && PortCheatsIsScreenActive()) {
        PortCheatsHandleTouchDown(x, y);
        return;
    }
    SyncLiveInteractionFlags();
    if (PortBottomUiIsPoolViewActive()) {
        PortBottomTouchCancel(g_uiState);
        PortPoolTouchDown(PortPoolUiState(), x, y);
        return;
    }
    float sinH = 0.0f;
    float cosH = 1.0f;
    GetHeadingSinCos(g_uiState.rotateWithCamera, &sinH, &cosH);
    PortBottomTouchDown(g_uiState, x, y, sinH, cosH);
}

void PortBottomUiTouchMove(int x, int y)
{
    EnsureInitialized();
    if (!g_uiState.diagActive && PortCheatsIsScreenActive()) {
        PortCheatsHandleTouchMove(x, y);
        return;
    }
    if (PortBottomUiIsPoolViewActive()) {
        PortPoolTouchMove(PortPoolUiState(), x, y);
        return;
    }
    float sinH = 0.0f;
    float cosH = 1.0f;
    GetHeadingSinCos(g_uiState.rotateWithCamera, &sinH, &cosH);
    PortBottomTouchMove(g_uiState, x, y, sinH, cosH);
}

void PortBottomUiTouchUp(int x, int y)
{
    EnsureInitialized();
    if (!g_uiState.diagActive && PortCheatsIsScreenActive()) {
        PortCheatsHandleTouchUp(x, y);
        return;
    }
    SyncLiveInteractionFlags();
    PortPoolTouchUp(PortPoolUiState());
    PortBottomAction action = PortBottomTouchUp(g_uiState, x, y);
    ExecuteAction(action);
    if (action != PORT_BOTTOM_ACT_NONE)
        g_uiState.touchActionCounter++;
}

void PortBottomUiTouchCancel()
{
    EnsureInitialized();
    if (!g_uiState.diagActive && PortCheatsIsScreenActive()) {
        PortCheatsHandleTouchCancel();
        return;
    }
    PortPoolTouchCancel(PortPoolUiState());
    PortBottomTouchCancel(g_uiState);
    PortBottomThrottleForceDirty(g_bottomThrottle);
}

void PortBottomUiMergeTouchSticks(int *ioLeftX, int *ioLeftY, int *ioRightX, int *ioRightY)
{
    EnsureInitialized();
    const PortTouchStick stick = PortBottomActiveTouchStick(g_uiState);
    if (stick == PORT_TOUCH_STICK_NONE)
        return;
    int x, y;
    PortTouchStickVector(stick, g_uiState.lastX, g_uiState.lastY, &x, &y);
    if (stick == PORT_TOUCH_STICK_LEFT)
        PortTouchStickMerge(x, y, ioLeftX, ioLeftY);
    else
        PortTouchStickMerge(x, y, ioRightX, ioRightY);
}

void PortBottomUiRender()
{
    EnsureInitialized();
    if (!PortRenderBottomReady()) {
        PortBottomThrottleReset(g_bottomThrottle);
        return;
    }

    SyncLiveInteractionFlags();
    // Refresh menu and gameplay flags live so pause transitions render on frame zero.
    if (gGameState == GS_FRONTEND) {
        g_uiState.gameplayStarted = true;
        g_uiState.inMenu = true;
        g_uiState.inGameplayScene = false;
    } else if (gGameState == GS_PLAYING_GAME) {
        const bool liveMenu = FrontEndMenuManager.m_field5c != 0;
        g_uiState.gameplayStarted = true;
        g_uiState.inMenu = liveMenu;
        g_uiState.inGameplayScene = ComputeLiveGameplayFlag(liveMenu);
    }
    PortBottomSanitizeOverlay(g_uiState);

    PortBottomUiView view = PortBottomResolveView(g_uiState);
    if (view != g_lastRenderedView) {
        PortBottomThrottleReset(g_bottomThrottle);
        g_lastRenderedView = view;
    }

    // Force a clean double-buffered redraw after sleep, HOME suspend, or blocking loads.
    const u64 nowTick = svcGetSystemTick();
    if (g_lastRenderTick != 0 && nowTick > g_lastRenderTick && (nowTick - g_lastRenderTick) > (SYSCLOCK_ARM11 / 2))
        PortBottomThrottleForceDirty(g_bottomThrottle);
    g_lastRenderTick = nowTick;

    CPlayerPed *ped = FindPlayerPed();
    const bool stereoActive = PortRenderStereoActive();
    PortBottomRenderFingerprint fp = BuildRenderFingerprint(view, ped, stereoActive);
    if (!PortBottomShouldRender(g_bottomThrottle, stereoActive, fp))
        return;

    // Flush any queued top-screen 2D work before switching projection to 320x240.
    CSprite2d::RenderVertexBuffer();
    CFont::RenderFontBuffer();
    CSprite::FlushSpriteBuffer();

    const float savedScaleX = CSprite2d::ms_fScreenXScale;
    const float savedOffsetX = CSprite2d::ms_fScreenXOffset;
    const float savedScaleY = CSprite2d::ms_fScreenYScale;
    const float savedOffsetY = CSprite2d::ms_fScreenYOffset;
    const bool savedCentred43 = CSprite2d::ms_bCentred43;
    CSprite2d::ms_fScreenXScale = 1.0f;
    CSprite2d::ms_fScreenXOffset = 0.0f;
    CSprite2d::ms_fScreenYScale = 1.0f;
    CSprite2d::ms_fScreenYOffset = 0.0f;
    CSprite2d::ms_bCentred43 = false;

    if (!PortRenderBeginBottom()) {
        PortBottomThrottleReset(g_bottomThrottle);
        CSprite2d::ms_fScreenXScale = savedScaleX;
        CSprite2d::ms_fScreenXOffset = savedOffsetX;
        CSprite2d::ms_fScreenYScale = savedScaleY;
        CSprite2d::ms_fScreenYOffset = savedOffsetY;
        CSprite2d::ms_bCentred43 = savedCentred43;
        return;
    }

    const CFontDetails savedFont = CFont::GetDetails();
    PortBottomLayout layout;
    PortBottomGetLayout(view, g_uiState.diagCompiled, g_uiState.waypointActive, g_uiState.radioTunable, &layout);

    const PortBottomOverlayMode activeOverlay = PortBottomResolveOverlay(g_uiState);
    if (activeOverlay == PORT_BOTTOM_OVERLAY_WEAPONS && ped) {
        DrawWeaponPickerOverlay(ped);
    } else if (activeOverlay == PORT_BOTTOM_OVERLAY_RADIO && ped) {
        DrawRadioPickerOverlay();
    } else if (view == PORT_BOTTOM_VIEW_MENU) {
        if (FrontEndMenuManager.PortCurrentScreen() == SCR_3DS_CHEATS)
            DrawCheatsKeyboardView();
        else
            DrawMenuDescriptionView(layout);
    } else if (view == PORT_BOTTOM_VIEW_FULL_MAP && ped) {
        DrawFullMapView(layout, ped);
    } else if ((view == PORT_BOTTOM_VIEW_GROVE_SPLIT || view == PORT_BOTTOM_VIEW_PANORAMA) && ped) {
        DrawSplitOrPanoramaView(layout, ped);
    } else if (view == PORT_BOTTOM_VIEW_EXPANDED_MAP && ped) {
        DrawExpandedMapView(layout, ped);
    } else if (view == PORT_BOTTOM_VIEW_TOUCH_STICKS && ped) {
        DrawTouchSticksView(layout, ped);
    } else if (view == PORT_BOTTOM_VIEW_POOL) {
        DrawPoolView();
    } else if (view != PORT_BOTTOM_VIEW_NONE) {
        DrawIdleView(layout);
    }

    CSprite2d::RenderVertexBuffer();
    CFont::RenderFontBuffer();
    CSprite::FlushSpriteBuffer();
    CFont::SetDetails(savedFont);

    PortRenderEndBottom();
    CSprite2d::ms_fScreenXScale = savedScaleX;
    CSprite2d::ms_fScreenXOffset = savedOffsetX;
    CSprite2d::ms_fScreenYScale = savedScaleY;
    CSprite2d::ms_fScreenYOffset = savedOffsetY;
    CSprite2d::ms_bCentred43 = savedCentred43;
}
