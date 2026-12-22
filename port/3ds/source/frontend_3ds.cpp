#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>

#include "bottom_brightness_3ds.h"
#include "bottom_ui_3ds.h"
#include "cheat_keyboard_3ds.h"
#include "control_map_3ds.h"
#include "decoded_tex_3ds.h"
#include "diag_hooks_3ds.h"
#include "frame_limit_3ds.h"
#include "frontend_3ds.h"
#include "gyro_3ds.h"
#include "input_3ds.h"
#include "memory_3ds.h"
#include "paths_public_3ds.h"
#include "registry_3ds.h"
#include "render_3ds.h"
#include "ui_typography_3ds.h"
#include "updater_3ds.h"
#include "vfx_settings_3ds.h"

#include "Animation/CutsceneMgr.h"
#include "Audio/AudioEngine.h"
#include "Audio/PC/GameAudioEvents.h"
#include "Audio/RadioStations.h"
#include "Control/cheat.h"
#include "Control/replay.h"
#include "Core/Camera.h"
#include "Core/Debug.h"
#include "Core/FileMgr.h"
#include "Core/Main.h"
#include "Core/Pad.h"
#include "Core/Renderer.h"
#include "Core/Timer.h"
#include "Core/World.h"
#include "Effects/fx.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Menus.h"
#include "FrontEnd/hud_colour.h"
#include "Maths/Maths.h"
#include "Maths/Rect.h"
#include "Renderer/Streaming.h"
#include "Renderer/font.h"
#include "Renderer/sprite2d.h"
#include "Text/text.h"
#include "skeleton/skeleton.h"
#include "win/osw.h"

namespace {

// Supported 3DS gameplay frame rate caps backed by two or three VBlank intervals.
const int32 kFrameLimits[] = {30, 20};
int32 gChosenFrameLimit = -1;

int8 gChosenFpsCounter = -1;
int8 gChosenStereo3D = -1;

int8 gChosenVfxBloom = -1;
int8 gChosenVfxShadows = -1;
int8 gChosenVfxRealTimeShadow = -1;
int8 gChosenVfxFragLighting = -1;
int8 gChosenVfxStencilShadows = -1;
int8 gChosenVfxMatFxEnv = -1;
int8 gChosenVfxHqTextures = -1;
int8 gChosenVfxGpuSkinning = -1;

int8 gChosenBottomScreenMode = -1;
int8 gChosenTopHudMode = -1;
int8 gChosenTop2DMode = -1;
int32 gChosenBottomBrightness = -1;

int32 gChosenCirclePadSensitivity = -1;
int32 gChosenCStickSensitivity = -1;
int32 gChosenCStickDeadzone = -1;
int8 gChosenStickCurve = -1;
int8 gChosenGyroAimMode = -1;
int32 gChosenGyroSensitivity = -1;
int8 gChosenGyroLockBreak = -1;

Port3dsControlMap gControlMap;
bool gControlMapLoaded = false;
bool gControlMapStored = false;
Port3dsAxisCycle gAxisCycle;

// Compact button list: one row per function and a restore row.
const int kButtonMapRows = PORT3DS_MAP_INPUTS + 1;
const int kButtonMapVisible = 12;
const float kButtonMapTop = 74.0f;
const float kButtonMapPitch = 28.0f;
int gButtonMapFirstRow = 0;
// Function that took the released input in the last assignment, or -1.
int gButtonMapExchanged = -1;
unsigned gHeldMapInputs = 0;
Port3dsCaptureState gButtonCapture;
// Ignore menu input until the captured button is released.
bool gButtonCaptureSettling = false;

// Horizontal start of sliders that also print a right-aligned numeric readout.
const float kLabeledSliderX = 384.0f;

// Label column width and scale for the scrollable controls screen.
const float kRedefineLabelScaleX = 0.78f;
const float kRedefineLabelWidth = 300.0f;
int gRedefineFirstRow = 0;

// Large frontend sheets exceed stock TXD size macros in the 3DS texture pool.
const size_t kFrontend2PoolBytes = 1024 * 1024;
const size_t kFrontend3PoolBytes = 256 * 1024;
const size_t kFrontend1ProbeBytes = 64 * 1024;
const size_t kFrontend2ProbeBytes = 128 * 1024;

struct PortTextOverride {
    const char *key;
    const char *label;
};

struct PortScreenOverride {
    int8 screen;
    sMenuScreen page;
};

// Full 3DS menu screen definitions applied onto aScreensPC before startup reads the table.
static const PortScreenOverride kScreenOverrides[] = {
    {SCR_AUDIO,
     {"FEH_AUD",
      SCR_OPTIONS,
      1,
      {
          {MENUOPT_SLIDER_MUSICVOLUME, "FEA_MUS", TI_OPTION, SCR_AUDIO, 0, 57, 84, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SLIDER_SFXVOLUME, "FEA_SFX", TI_OPTION, SCR_AUDIO, 0, 57, 112, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_BASS, "FEA_BAS", TI_OPTION, SCR_AUDIO, 0, 57, 140, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_AUTO_RETUNE, "FEA_ART", TI_OPTION, SCR_AUDIO, 0, 57, 168, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FEA_TIT", TI_ENTER, SCR_AUDIO_MP3, 0, 57, 196, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_CHANNEL, "FEA_RSS", TI_OPTION, SCR_AUDIO, 0, 57, 224, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_AUDIO, 0, 320, 344, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_MAIN, 0, 320, 378, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_AUDIO_MP3,
     {"FEA_TIT",
      SCR_AUDIO,
      4,
      {
          {MENU_SUBTITLE, "FEA_SUB", TI_STRING, 0, 0, 0, 0, {0, 0}},
          {MENUOPT_PLAY_MODE, "FEA_MPM", TI_OPTION, SCR_AUDIO_MP3, 0, 57, 190, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_MP3_MEDIA_SCAN, "FEA_AMS", TI_OPTION, SCR_AUDIO_MP3, 0, 57, 226, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCAN, "FEA_SCN", TI_ENTER, SCR_AUDIO_MP3, 0, 57, 262, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_AUDIO, 0, 320, 356, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_DISPLAY,
     {"3DS_DSH",
      SCR_OPTIONS,
      2,
      {
          {MENUOPT_SLIDER_BRIGHTNESS, "FED_BRI", TI_OPTION, SCR_DISPLAY, 0, 57, 82, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_BOTTOM_BRIGHTNESS, "3DS_BBR", TI_OPTION, SCR_DISPLAY, 0, 57, 110, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_BOTTOM_SCREEN, "3DS_BOT", TI_OPTION, SCR_DISPLAY, 0, 57, 138, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_TOP_HUD, "3DS_THU", TI_OPTION, SCR_DISPLAY, 0, 57, 166, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_RADAR_MODE, "FED_RDR", TI_OPTION, SCR_DISPLAY, 0, 57, 194, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_HUD_MODE, "FED_HUD", TI_OPTION, SCR_DISPLAY, 0, 57, 222, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_SUBTITLES, "FED_SUB", TI_OPTION, SCR_DISPLAY, 0, 57, 250, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_LEGEND, "MAP_LEG", TI_OPTION, SCR_DISPLAY, 0, 57, 278, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_GALLERY, "FED_GLS", TI_OPTION, SCR_DISPLAY, 0, 57, 306, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_DISPLAY, 0, 320, 348, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_OPTIONS, 0, 320, 382, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_DEFAULT_DISPLAY,
     {"3DS_DSH",
      SCR_DISPLAY,
      9,
      {
          {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
          {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY, 0, 320, 235, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY, 0, 320, 275, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_DISPLAY_ADVANCED,
     {"3DS_GFX",
      SCR_OPTIONS,
      3,
      {
          {MENUOPT_SLIDER_LOD, "FEM_LOD", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 57, 100, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_FRAME, "FEM_FRM", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_STEREO_3D, "3DS_S3D", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_TOP_2D, "3DS_T2D", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_FX_QUALITY, "FED_FXQ", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_FPS_COUNTER, "3DS_FPS", TI_OPTION, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "3DS_VFX", TI_ENTER, SCR_3DS_EFFECTS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_GRAPHICS, 0, 320, 336, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_OPTIONS, 0, 320, 374, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_OPTIONS,
     {"FET_OPT",
      SCR_MAIN,
      5,
      {
          {MENUOPT_JUMP, "FEO_CON", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 235, 140, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "FEO_AUD", TI_ENTER, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "3DS_DSH", TI_ENTER, SCR_DISPLAY, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "3DS_GFX", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "FEH_LAN", TI_ENTER, SCR_LANGUAGE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_UPDATE_OPEN, "3DS_UPD", TI_ENTER, SCR_UPDATE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 320, 382, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_CONTROLLER_CONFIG_PC,
     {"FET_CTL",
      SCR_OPTIONS,
      0,
      {
          {MENUOPT_JUMP, "3DS_VCT", TI_ENTER, SCR_REDEFINE_CHOICE, 0, 320, 140, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_3DS_BUTTON_MAP, "3DS_BTM", TI_ENTER, SCR_3DS_BUTTON_MAP, 0, 320, 174, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "3DS_STM", TI_ENTER, SCR_3DS_STICK_MAP, 0, 320, 208, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "FEJ_TIT", TI_ENTER, SCR_CONTROLLER_JOYPADSETTINGS, 0, 320, 242, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP, "FET_DEF", TI_ENTER, SCR_DEFAULT_CONTROLS, 0, 320, 292, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, 0, 0, 320, 334, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_REDEFINE_CHOICE,
     {"FET_CTL",
      SCR_CONTROLLER_CONFIG_PC,
      0,
      {
          {MENUOPT_JUMP_CONTROLS_FOOT, "FET_CFT", TI_ENTER, SCR_CONTROLLER_REDEFINE, 0, 320, 184, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_JUMP_CONTROLS_CAR, "FET_CCR", TI_ENTER, SCR_CONTROLLER_REDEFINE, 0, 320, 222, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 278, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_DEFAULT_GRAPHICS,
     {"3DS_GFX",
      SCR_DISPLAY_ADVANCED,
      7,
      {
          {MENU_SUBTITLE, "FED_RDP", TI_STRING, 0, 0, 0, 0, {0, 0}},
          {MENUOPT_JUMP, "FEM_NO", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 235, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_DEFAULT, "FEM_YES", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 275, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_UPDATE,
     {"3DS_UPT",
      SCR_OPTIONS,
      5,
      {
          {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
      }}},
    {SCR_3DS_EFFECTS,
     {"3DS_VFX",
      SCR_DISPLAY_ADVANCED,
      6,
      {
          {MENUOPT_ONOFF_SHADOWS, "3DS_SHD", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 90, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_RT_SHADOW, "3DS_RTS", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 120, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_STENCIL_SHADOW, "3DS_STS", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 150, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_BLOOM, "3DS_BLM", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 180, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_FRAG_LIGHT, "3DS_FGL", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 210, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_MATFX_ENV, "3DS_MFX", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 240, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_HQ_TEXTURES, "3DS_HQT", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 270, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_GPU_SKIN, "3DS_GSK", TI_OPTION, SCR_3DS_EFFECTS, 0, 57, 300, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 320, 360, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_CONTROLLER_JOYPADSETTINGS,
     {"FEJ_TIT",
      SCR_CONTROLLER_CONFIG_PC,
      1,
      {
          {MENUOPT_SLIDER_CPAD_SENS, "3DS_CPS", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 96, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SLIDER_CSTICK_SENS, "3DS_CSS", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 126, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SLIDER_CSTICK_DEADZONE, "3DS_CSD", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 156, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_STICK_CURVE, "3DS_SCV", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 186, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_GYRO_AIM, "3DS_GYR", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 216, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SLIDER_GYRO_SENS, "3DS_GYS", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 246, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_GYRO_LOCK_BREAK, "3DS_GYL", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 276, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_GYRO_CALIBRATE, "3DS_GYC", TI_OPTION, SCR_CONTROLLER_JOYPADSETTINGS, 0, 57, 306, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 360, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_3DS_STICK_MAP,
     {"3DS_STM",
      SCR_CONTROLLER_CONFIG_PC,
      2,
      {
          {MENUOPT_3DS_STICK_PRESET, "3DS_SPR", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 82, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_AXIS_MOVE_X, "3DS_AMX", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 110, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_AXIS_MOVE_Y, "3DS_AMY", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 138, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_AXIS_CAMERA_X, "3DS_ACX", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 166, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_AXIS_CAMERA_Y, "3DS_ACY", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 194, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_INVERT_MOVE_X, "3DS_IMX", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 222, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_INVERT_MOVE_Y, "3DS_IMY", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 250, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_INVERT_CAMERA_X, "3DS_ICX", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 278, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_INVERT_CAMERA_Y, "3DS_ICY", TI_OPTION, SCR_3DS_STICK_MAP, 0, 57, 306, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_3DS_STICK_DEFAULTS, "FET_DEF", TI_ENTER, SCR_3DS_STICK_MAP, 0, 320, 348, {MENU_ALIGN_CENTRE, 0}},
          {MENUOPT_BACK, "FEDS_TB", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 320, 382, {MENU_ALIGN_CENTRE, 0}},
      }}},
    {SCR_3DS_BUTTON_MAP,
     {"3DS_BTM",
      SCR_CONTROLLER_CONFIG_PC,
      1,
      {
          {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
      }}},
    {SCR_3DS_CHEATS,
     {"3DS_CHT",
      SCR_PAUSEMENU,
      6,
      {
          {MENUOPT_NONE, "", TI_ENTER, 0, 0, 0, 0, {0, 0}},
      }}},
};

bool gScreensInitialized = false;
PortCheatKbLayout gCheatKbLayout;
PortCheatKbState gCheatKbState;
bool gCheatKbInitialized = false;

void EnsureCheatKbInitialized()
{
    if (gCheatKbInitialized)
        return;
    PortCheatKbBuildLayout(&gCheatKbLayout);
    PortCheatKbInit(&gCheatKbState);
    gCheatKbInitialized = true;
}

void DrawTopSolidRect(float x0, float y0, float x1, float y1, const CRGBA &color)
{
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    if (color.alpha < 255)
    {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    }
    else
    {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    }
    CSprite2d::DrawRect(CRect(x0, y0, x1, y1), color);
}

void DrawTopBorderedBox(float x0, float y0, float x1, float y1, const CRGBA &fill, const CRGBA &border,
                        const CRGBA *leftAccent)
{
    DrawTopSolidRect(x0, y0, x1, y1, fill);
    DrawTopSolidRect(x0, y0, x1, y0 + 1.5f, border);
    DrawTopSolidRect(x0, y1 - 1.5f, x1, y1, border);
    DrawTopSolidRect(x0, y0, x0 + 1.5f, y1, border);
    DrawTopSolidRect(x1 - 1.5f, y0, x1, y1, border);
    if (leftAccent)
        DrawTopSolidRect(x0, y0, x0 + 4.0f, y1, *leftAccent);
}

void PlayCheatKbEventAudio(PortCheatKbEvent event)
{
    switch (event)
    {
    case PORT_CHEAT_KB_EVENT_TYPED:
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        break;
    case PORT_CHEAT_KB_EVENT_DELETED:
    case PORT_CHEAT_KB_EVENT_CLEARED:
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        break;
    case PORT_CHEAT_KB_EVENT_NOOP:
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
        break;
    default:
        break;
    }
}

bool8 ReadVfxSetting(int8 *cached, const char *key, void (*sync)(bool), bool8 defaultOn = false)
{
    if (*cached < 0)
    {
        int32 value = 0;
        *cached = defaultOn ? 1 : 0;
        if (ReadRegistryNumber(key, &value))
            *cached = value != 0 ? 1 : 0;
        sync(*cached != 0);
    }
    return *cached != 0;
}

void WriteVfxSetting(int8 *cached, const char *key, bool8 on, void (*sync)(bool))
{
    *cached = on ? 1 : 0;
    WriteRegistryString(key, on ? "1" : "0");
    sync(on != 0);
}

// Keep right-aligned footer hints on one line without colliding with the back label.
void PrintHelperFooter(char *text, float baseSx, float baseSy, float maxWidth, float x, float bottomY)
{
    float sx = baseSx;
    float sy = baseSy;
    CFont::SetScaleLang(sx, sy);
    float used = text ? CFont::GetStringWidth(text, true, false) : 0.0f;
    PortUiFitScaleUniform(maxWidth, used, &sx, &sy);
    CFont::SetScaleLang(sx, sy);
    CFont::PrintStringFromBottom(x, bottomY, text);
}

bool EvictFrontendModel(void *)
{
    return CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE);
}

bool ReleaseFrontendDeferred(void *)
{
    return PortRenderReleaseDeferred();
}

// Reserve texture-pool and contiguous linear headroom before loading loose frontend TXDs.
void ReserveFrontendTextureSpace(size_t bytes, size_t maxTextureBytes)
{
    bool cacheActive = PortTexCacheIsActive();
    size_t demand = PortDecodedTexPoolDemand((uint32_t)bytes, cacheActive);
    size_t needed = demand + GTASA_3DS_TEXTURE_POOL_RESERVE;
    bool evicted = false;
    while (PortMemoryTexturePoolFree() < needed)
    {
        if (!CStreaming::RemoveLeastUsedModel(STRFLAG_LOADSCENE))
            break;
        evicted = true;
    }
    if (evicted)
        PortRenderReleaseDeferred();

    size_t probeBytes = cacheActive ? maxTextureBytes : maxTextureBytes * 4;
    PortMemoryRecoverLinearSpace(needed, probeBytes, EvictFrontendModel, ReleaseFrontendDeferred, NULL);
}

enum UpdateUiAction {
    UPD_ACT_CHECK,
    UPD_ACT_INSTALL,
    UPD_ACT_CANCEL,
    UPD_ACT_RESTART,
    UPD_ACT_BACK
};

int PortUpdateActions(const PortUpdateStatus &status, UpdateUiAction actions[3], const char *labels[3])
{
    switch (status.state)
    {
    case PORT_UPDATE_CHECKING:
    case PORT_UPDATE_DOWNLOADING:
    case PORT_UPDATE_VERIFYING:
    case PORT_UPDATE_INSTALLING:
        actions[0] = UPD_ACT_CANCEL;
        labels[0] = "CANCEL";
        return 1;
    case PORT_UPDATE_AVAILABLE:
        actions[0] = UPD_ACT_INSTALL;
        labels[0] = "INSTALL UPDATE";
        actions[1] = UPD_ACT_CHECK;
        labels[1] = "CHECK AGAIN";
        actions[2] = UPD_ACT_BACK;
        labels[2] = "BACK";
        return 3;
    case PORT_UPDATE_READY_RESTART:
        actions[0] = UPD_ACT_RESTART;
        labels[0] = "RESTART NOW";
        actions[1] = UPD_ACT_BACK;
        labels[1] = "BACK";
        return 2;
    default:
        actions[0] = UPD_ACT_CHECK;
        labels[0] = "CHECK FOR UPDATES";
        actions[1] = UPD_ACT_BACK;
        labels[1] = "BACK";
        return 2;
    }
}

void PrintAsciiLine(float x, float y, const char *ascii)
{
    char gxt[160];
    AsciiToGxtChar(ascii, gxt);
    CFont::PrintString(x, y, gxt);
}

}  // namespace

void SetFrameLimit(int32 limit)
{
    gChosenFrameLimit = Port3dsSanitizeFrameLimit(limit);
    FrontEndMenuManager.m_PrefsFrameLimiter = gChosenFrameLimit == kFrameLimits[0];
    RsGlobal.maxFPS = gChosenFrameLimit;
    PortRenderSetFrameLimit(gChosenFrameLimit);
    char value[16];
    sprintf(value, "%d", (int)gChosenFrameLimit);
    WriteRegistryString("FrameLimit", value);
}

int32 GetFrameLimit()
{
    if (gChosenFrameLimit < 0)
    {
        int32 value = kFrameLimits[0];
        if (!ReadRegistryNumber("FrameLimit", &value))
            value = kFrameLimits[0];
        gChosenFrameLimit = Port3dsSanitizeFrameLimit(value);
    }
    return gChosenFrameLimit;
}

void PortFrontendChangeFrameLimit(int32 step)
{
    int32 limit = GetFrameLimit();
    int32 next = step == 0 ? limit : Port3dsCycleFrameLimit(limit);
    const int32 count = (int32)(sizeof(kFrameLimits) / sizeof(kFrameLimits[0]));
    for (int32 i = 0; i < count; i++)
    {
        if (kFrameLimits[i] == next)
        {
            SetFrameLimit(kFrameLimits[i]);
            return;
        }
    }
    SetFrameLimit(kFrameLimits[0]);
}

bool8 GetFpsCounter()
{
    if (gChosenFpsCounter < 0)
    {
        int32 value = 0;
        gChosenFpsCounter = 0;
        if (ReadRegistryNumber("FpsCounter", &value) && value != 0)
            gChosenFpsCounter = 1;
    }
    return gChosenFpsCounter != 0;
}

void SetFpsCounter(bool8 on)
{
    gChosenFpsCounter = on ? 1 : 0;
    WriteRegistryString("FpsCounter", on ? "1" : "0");
}

bool8 GetStereo3D()
{
    if (gChosenStereo3D < 0)
    {
        int32 value = 0;
        gChosenStereo3D = 0;
        if (ReadRegistryNumber("Stereo3D", &value) && value != 0)
            gChosenStereo3D = 1;
        PortRenderSetStereoEnabled(gChosenStereo3D != 0);
    }
    return gChosenStereo3D != 0;
}

void SetStereo3D(bool8 on)
{
    gChosenStereo3D = on ? 1 : 0;
    WriteRegistryString("Stereo3D", on ? "1" : "0");
    PortRenderSetStereoEnabled(on != 0);
}

bool8 GetVfxBloom() { return ReadVfxSetting(&gChosenVfxBloom, "Bloom", PortVfxSetBloom, true); }
void SetVfxBloom(bool8 on) { WriteVfxSetting(&gChosenVfxBloom, "Bloom", on, PortVfxSetBloom); }

bool8 GetVfxShadows() { return ReadVfxSetting(&gChosenVfxShadows, "Shadows", PortVfxSetShadows, true); }
void SetVfxShadows(bool8 on) { WriteVfxSetting(&gChosenVfxShadows, "Shadows", on, PortVfxSetShadows); }

bool8 GetVfxRealTimeShadow()
{
    return ReadVfxSetting(&gChosenVfxRealTimeShadow, "RealTimeShadow", PortVfxSetRealTimeShadow, true);
}
void SetVfxRealTimeShadow(bool8 on)
{
    WriteVfxSetting(&gChosenVfxRealTimeShadow, "RealTimeShadow", on, PortVfxSetRealTimeShadow);
}

bool8 GetVfxFragLighting()
{
    return ReadVfxSetting(&gChosenVfxFragLighting, "FragLighting", PortVfxSetFragLighting, true);
}
void SetVfxFragLighting(bool8 on)
{
    WriteVfxSetting(&gChosenVfxFragLighting, "FragLighting", on, PortVfxSetFragLighting);
}

bool8 GetVfxStencilShadows()
{
    return ReadVfxSetting(&gChosenVfxStencilShadows, "StencilShadows", PortVfxSetStencilShadows, false);
}
void SetVfxStencilShadows(bool8 on)
{
    WriteVfxSetting(&gChosenVfxStencilShadows, "StencilShadows", on, PortVfxSetStencilShadows);
}

bool8 GetVfxMatFxEnv() { return ReadVfxSetting(&gChosenVfxMatFxEnv, "MatFxEnv", PortVfxSetMatFxEnv, true); }
void SetVfxMatFxEnv(bool8 on) { WriteVfxSetting(&gChosenVfxMatFxEnv, "MatFxEnv", on, PortVfxSetMatFxEnv); }

bool8 GetVfxHqTextures() { return ReadVfxSetting(&gChosenVfxHqTextures, "HqTextures", PortVfxSetHqTextures, false); }
void SetVfxHqTextures(bool8 on) { WriteVfxSetting(&gChosenVfxHqTextures, "HqTextures", on, PortVfxSetHqTextures); }

bool8 GetVfxGpuSkinning()
{
    return ReadVfxSetting(&gChosenVfxGpuSkinning, "GpuSkinning", PortVfxSetGpuSkinning, true);
}
void SetVfxGpuSkinning(bool8 on)
{
    WriteVfxSetting(&gChosenVfxGpuSkinning, "GpuSkinning", on, PortVfxSetGpuSkinning);
}

int32 GetBottomScreenMode()
{
    if (gChosenBottomScreenMode < 0)
    {
        int32 value = 0;
        gChosenBottomScreenMode = 0;
        if (ReadRegistryNumber("BottomScreen", &value) && value >= 0 && value < PORT_BOTTOM_MODE_COUNT)
            gChosenBottomScreenMode = (int8)value;
        PortBottomUiSetScreenMode(gChosenBottomScreenMode);
    }
    return gChosenBottomScreenMode;
}

void SetBottomScreenMode(int32 mode)
{
    int32 cleanMode = (mode >= 0 && mode < PORT_BOTTOM_MODE_COUNT) ? mode : 0;
    gChosenBottomScreenMode = (int8)cleanMode;
    char value[16];
    sprintf(value, "%d", (int)cleanMode);
    WriteRegistryString("BottomScreen", value);
    PortBottomUiSetScreenMode(cleanMode);
}

int32 GetTopHudMode()
{
    if (gChosenTopHudMode < 0)
    {
        int32 value = 0;
        gChosenTopHudMode = 0;
        if (ReadRegistryNumber("TopHud", &value) && value >= 0 && value <= 2)
            gChosenTopHudMode = (int8)value;
        PortBottomUiSetTopHudMode(gChosenTopHudMode);
    }
    return gChosenTopHudMode;
}

void SetTopHudMode(int32 mode)
{
    int32 cleanMode = (mode >= 0 && mode <= 2) ? mode : 0;
    gChosenTopHudMode = (int8)cleanMode;
    char value[16];
    sprintf(value, "%d", (int)cleanMode);
    WriteRegistryString("TopHud", value);
    PortBottomUiSetTopHudMode(cleanMode);
}

int32 GetTop2DMode()
{
    if (gChosenTop2DMode < 0)
    {
        int32 value = 0;
        gChosenTop2DMode = 0;
        if (ReadRegistryNumber("Top2DMode", &value) && value >= 0 && value <= 2)
            gChosenTop2DMode = (int8)value;
        PortVfxSetTop2DMode(gChosenTop2DMode);
    }
    return gChosenTop2DMode;
}

void SetTop2DMode(int32 mode)
{
    int32 cleanMode = (mode >= 0 && mode <= 2) ? mode : 0;
    gChosenTop2DMode = (int8)cleanMode;
    char value[16];
    sprintf(value, "%d", (int)cleanMode);
    WriteRegistryString("Top2DMode", value);
    PortVfxSetTop2DMode(cleanMode);
}

int32 GetBottomBrightness()
{
    if (gChosenBottomBrightness < 0)
    {
        int32 value = PORT_BOTTOM_BRIGHTNESS_DEFAULT;
        if (ReadRegistryNumber("BottomBrightness", &value))
        {
            if (value < PORT_BOTTOM_BRIGHTNESS_MIN)
                value = PORT_BOTTOM_BRIGHTNESS_MIN;
            if (value > PORT_BOTTOM_BRIGHTNESS_MAX)
                value = PORT_BOTTOM_BRIGHTNESS_MAX;
        }
        else
        {
            value = PORT_BOTTOM_BRIGHTNESS_DEFAULT;
        }
        gChosenBottomBrightness = value;
        PortBottomBrightnessSet(gChosenBottomBrightness, true);
    }
    return gChosenBottomBrightness;
}

void SetBottomBrightness(int32 level)
{
    int32 clamped = level;
    if (clamped < PORT_BOTTOM_BRIGHTNESS_MIN)
        clamped = PORT_BOTTOM_BRIGHTNESS_MIN;
    if (clamped > PORT_BOTTOM_BRIGHTNESS_MAX)
        clamped = PORT_BOTTOM_BRIGHTNESS_MAX;
    gChosenBottomBrightness = clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("BottomBrightness", value);
    PortBottomBrightnessSet(clamped, false);
}

int32 GetCirclePadSensitivity()
{
    if (gChosenCirclePadSensitivity < 0)
    {
        int32 value = PORT_3DS_CPAD_SENS_DEFAULT;
        if (ReadRegistryNumber("CirclePadSensitivity", &value))
            value = Port3dsClampCirclePadSensitivity(value);
        else
            value = PORT_3DS_CPAD_SENS_DEFAULT;
        gChosenCirclePadSensitivity = value;
    }
    return gChosenCirclePadSensitivity;
}

void SetCirclePadSensitivity(int32 pct)
{
    int32 clamped = Port3dsClampCirclePadSensitivity(pct);
    gChosenCirclePadSensitivity = clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("CirclePadSensitivity", value);
}

int32 GetCStickSensitivity()
{
    if (gChosenCStickSensitivity < 0)
    {
        int32 value = PORT_3DS_CSTICK_SENS_DEFAULT;
        if (ReadRegistryNumber("CStickSensitivity", &value))
            value = Port3dsClampCStickSensitivity(value);
        else
            value = PORT_3DS_CSTICK_SENS_DEFAULT;
        gChosenCStickSensitivity = value;
    }
    return gChosenCStickSensitivity;
}

void SetCStickSensitivity(int32 pct)
{
    int32 clamped = Port3dsClampCStickSensitivity(pct);
    gChosenCStickSensitivity = clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("CStickSensitivity", value);
}

int32 GetCStickDeadzone()
{
    if (gChosenCStickDeadzone < 0)
    {
        int32 value = PORT_3DS_CSTICK_DEADZONE_DEFAULT;
        if (ReadRegistryNumber("CStickDeadzone", &value))
            value = Port3dsClampCStickDeadzone(value);
        else
            value = PORT_3DS_CSTICK_DEADZONE_DEFAULT;
        gChosenCStickDeadzone = value;
    }
    return gChosenCStickDeadzone;
}

void SetCStickDeadzone(int32 pct)
{
    int32 clamped = Port3dsClampCStickDeadzone(pct);
    gChosenCStickDeadzone = clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("CStickDeadzone", value);
}

int32 GetStickCurve()
{
    if (gChosenStickCurve < 0)
    {
        int32 value = PORT_3DS_STICK_CURVE_DEFAULT;
        if (ReadRegistryNumber("StickCurve", &value))
            value = Port3dsClampStickCurve(value);
        else
            value = PORT_3DS_STICK_CURVE_DEFAULT;
        gChosenStickCurve = (int8)value;
    }
    return gChosenStickCurve;
}

void SetStickCurve(int32 mode)
{
    int32 clamped = Port3dsClampStickCurve(mode);
    gChosenStickCurve = (int8)clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("StickCurve", value);
}

int32 GetGyroAimMode()
{
    if (gChosenGyroAimMode < 0)
    {
        int32 value = PORT_GYRO_OFF;
        if (ReadRegistryNumber("GyroAim", &value))
            value = PortGyroSanitizeMode(value);
        else
            value = PORT_GYRO_OFF;
        gChosenGyroAimMode = (int8)value;
        PortGyroSetMode(gChosenGyroAimMode);
    }
    return gChosenGyroAimMode;
}

void SetGyroAimMode(int32 mode)
{
    int32 cleanMode = PortGyroSanitizeMode(mode);
    gChosenGyroAimMode = (int8)cleanMode;
    char value[16];
    sprintf(value, "%d", (int)cleanMode);
    WriteRegistryString("GyroAim", value);
    PortGyroSetMode(cleanMode);
}

int32 GetGyroSensitivity()
{
    if (gChosenGyroSensitivity < 0)
    {
        int32 value = PORT_GYRO_SENS_DEFAULT;
        if (ReadRegistryNumber("GyroSensitivity", &value))
            value = PortGyroSanitizeSensitivity(value);
        else
            value = PORT_GYRO_SENS_DEFAULT;
        gChosenGyroSensitivity = value;
        PortGyroSetSensitivity(gChosenGyroSensitivity);
    }
    return gChosenGyroSensitivity;
}

void SetGyroSensitivity(int32 level)
{
    int32 clamped = PortGyroSanitizeSensitivity(level);
    gChosenGyroSensitivity = clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("GyroSensitivity", value);
    PortGyroSetSensitivity(clamped);
}

int32 GetGyroLockBreak()
{
    if (gChosenGyroLockBreak < 0)
    {
        int32 value = PORT_GYRO_LOCK_BREAK_DEFAULT;
        if (ReadRegistryNumber("GyroLockBreak", &value))
            value = PortGyroSanitizeLockBreak(value);
        else
            value = PORT_GYRO_LOCK_BREAK_DEFAULT;
        gChosenGyroLockBreak = (int8)value;
        PortGyroSetLockBreak(gChosenGyroLockBreak);
    }
    return gChosenGyroLockBreak;
}

void SetGyroLockBreak(int32 level)
{
    int32 clamped = PortGyroSanitizeLockBreak(level);
    gChosenGyroLockBreak = (int8)clamped;
    char value[16];
    sprintf(value, "%d", (int)clamped);
    WriteRegistryString("GyroLockBreak", value);
    PortGyroSetLockBreak(clamped);
}

// The bias belongs to the console, so restoring the default controls keeps it.
static void LoadGyroBias()
{
    char text[48];
    float bias[3];
    if (ReadRegistryValue("GyroBias", text, NULL, sizeof(text)) == 0 && PortGyroParseBias(text, bias))
        PortGyroSetStoredBias(bias);
}

void PortFrontendStoreGyroBias()
{
    float bias[3];
    if (!PortGyroTakeBiasToStore(bias))
        return;
    char text[48];
    PortGyroFormatBias(bias, text, sizeof(text));
    WriteRegistryString("GyroBias", text);
}

const Port3dsControlMap &PortControlMap()
{
    if (!gControlMapLoaded)
    {
        gControlMapLoaded = true;
        char text[64] = "";
        gControlMapStored = ReadRegistryValue("ControlMap", text, NULL, sizeof(text) - 1) == 0 && text[0] != '\0';
        const bool valid = Port3dsDecodeControlMap(gControlMapStored ? text : NULL, &gControlMap);
        if (gControlMapStored && !valid)
            PortDiagEvent("control map", "stored mapping is invalid, using defaults");
    }
    return gControlMap;
}

void PortSetControlMap(const Port3dsControlMap &map)
{
    char text[PORT3DS_CONTROL_MAP_TEXT];
    if (!Port3dsEncodeControlMap(map, text, sizeof(text)))
        return;
    gControlMap = map;
    gControlMapLoaded = true;
    gControlMapStored = true;
    WriteRegistryString("ControlMap", text);
    PortDiagEvent("control map", text);
    PortBottomUiMarkDirty();
}

void PortControlCaptureFeed(unsigned held, bool startHeld)
{
    gHeldMapInputs = held | (startHeld ? 1u << PORT3DS_MAP_INPUTS : 0u);
    Port3dsCaptureFeed(&gButtonCapture, held, startHeld);
}

// Move separately stored pad inversions into the control map, which replaces them.
static void ImportLegacyInversions(CMenuManager *menu)
{
    const bool flags[6] = {menu->m_PrefsJoyLeftXInvert,  menu->m_PrefsJoyLeftYInvert,
                           menu->m_PrefsJoyRightXInvert, menu->m_PrefsJoyRightYInvert,
                           menu->m_PrefsJoyLeftAxisInvert, menu->m_PrefsJoyRightAxisInvert};
    bool any = false;
    for (int i = 0; i < 6; i++)
        any = any || flags[i];

    Port3dsControlMap map = PortControlMap();
    if (any && !gControlMapStored)
    {
        Port3dsImportStickInversions(&map, flags);
        PortSetControlMap(map);
    }
    menu->m_PrefsJoyLeftXInvert = false;
    menu->m_PrefsJoyLeftYInvert = false;
    menu->m_PrefsJoyRightXInvert = false;
    menu->m_PrefsJoyRightYInvert = false;
    menu->m_PrefsJoyLeftAxisInvert = false;
    menu->m_PrefsJoyRightAxisInvert = false;
}

void PortFrontendDescribeControlMap(int selection, PortControlMapCard *card)
{
    const Port3dsControlMap &map = PortControlMap();
    card->title = NULL;
    card->body[0] = '\0';
    card->warning[0] = '\0';
    if (selection < 0)
    {
        size_t used = 0;
        static const char *const kAxes[PORT3DS_AXES] = {"Move X", "Move Y", "Camera X", "Camera Y"};
        for (int i = 0; i < PORT3DS_AXES && used < sizeof(card->body); i++)
            used += snprintf(card->body + used, sizeof(card->body) - used, "%s%s: %s%s", i ? ", " : "Active: ",
                             kAxes[i], Port3dsAxisSourceName(map.axes[i]), map.inverted[i] ? " inverted" : "");
        return;
    }
    if (selection >= PORT3DS_MAP_INPUTS)
    {
        card->title = "RESTORE DEFAULT BUTTONS";
        snprintf(card->body, sizeof(card->body),
                 "Returns every button and Select chord to its default function. Stick mapping is kept.");
        return;
    }

    const Port3dsFunctionInfo &info = Port3dsMapFunctionInfo(selection);
    const int input = map.buttons[selection];
    card->title = info.label;
    snprintf(card->body, sizeof(card->body), "Input: %s (default: %s). On foot: %s. In vehicle: %s.",
             Port3dsMapInputName(input), Port3dsMapInputName(selection), info.onFoot, info.inVehicle);
    if (gButtonCapture.active)
        snprintf(card->warning, sizeof(card->warning),
                 "Press the new button, or hold Select and press L, R, or D-Pad Up or Down. Start cancels.");
    else if (gButtonMapExchanged >= 0)
        snprintf(card->warning, sizeof(card->warning), "Exchanged: %s is now on %s.",
                 Port3dsMapFunctionInfo(gButtonMapExchanged).label,
                 Port3dsMapInputName(map.buttons[gButtonMapExchanged]));
    else if (input == PORT3DS_MAP_SELECT)
        snprintf(card->warning, sizeof(card->warning),
                 "Select acts as a short tap on release, because it also starts the chords. It cannot be held.");
}

void PortFrontendResetControlsDefaults()
{
    SetCirclePadSensitivity(PORT_3DS_CPAD_SENS_DEFAULT);
    SetCStickSensitivity(PORT_3DS_CSTICK_SENS_DEFAULT);
    SetCStickDeadzone(PORT_3DS_CSTICK_DEADZONE_DEFAULT);
    SetStickCurve(PORT_3DS_STICK_CURVE_DEFAULT);
    SetGyroAimMode(PORT_GYRO_OFF);
    SetGyroSensitivity(PORT_GYRO_SENS_DEFAULT);
    SetGyroLockBreak(PORT_GYRO_LOCK_BREAK_DEFAULT);
    PortSetControlMap(Port3dsDefaultControlMap());
}

void PortFrontendResetDisplayHudDefaults()
{
    SetBottomBrightness(PORT_BOTTOM_BRIGHTNESS_DEFAULT);
    PortBottomBrightnessSet(PORT_BOTTOM_BRIGHTNESS_DEFAULT, true);
    SetBottomScreenMode(0);
    SetTopHudMode(0);
}

void PortFrontendResetGraphicsDefaults()
{
    SetFrameLimit(30);
    SetFpsCounter(false);
    SetStereo3D(false);
    SetTop2DMode(0);
    SetVfxBloom(true);
    SetVfxShadows(true);
    SetVfxRealTimeShadow(true);
    SetVfxFragLighting(true);
    SetVfxStencilShadows(false);
    SetVfxMatFxEnv(true);
    SetVfxHqTextures(false);
    SetVfxGpuSkinning(true);
}

void PortFrontendInitScreens()
{
    if (gScreensInitialized)
        return;
    gScreensInitialized = true;

    for (size_t i = 0; i < sizeof(kScreenOverrides) / sizeof(kScreenOverrides[0]); i++)
        aScreensPC[kScreenOverrides[i].screen] = kScreenOverrides[i].page;

    static const int8 kSlotScreens[] = {SCR_LOADGAME, SCR_DELETEGAME, SCR_SAVEGAMELIST};
    for (size_t i = 0; i < sizeof(kSlotScreens) / sizeof(kSlotScreens[0]); i++)
    {
        sMenuScreen &screen = aScreensPC[kSlotScreens[i]];
        for (int j = 0; j < 8; j++)
            screen.m_aEntries[1 + j].m_nY = (int16)(140 + j * 26);
        screen.m_aEntries[9].m_nX = 320;
        screen.m_aEntries[9].m_nY = 382;
    }

    static const int8 kConfirmScreens[] = {
        SCR_NEWGAME,       SCR_LOADMISSION,  SCR_SURETOLOAD,       SCR_SURETODELETE,
        SCR_SAVEGAMEPROCEED, SCR_DEFAULT_AUDIO, SCR_DEFAULT_CONTROLS, SCR_QUIT,
    };
    for (size_t i = 0; i < sizeof(kConfirmScreens) / sizeof(kConfirmScreens[0]); i++)
    {
        sMenuScreen &screen = aScreensPC[kConfirmScreens[i]];
        screen.m_aEntries[1].m_nY = 235;
        screen.m_aEntries[2].m_nY = 275;
    }

    static const int8 kErrorScreens[] = {SCR_ERRORDELETING, SCR_ERRORSAVE_PC, SCR_ERROR_LOAD_CORRUPT};
    for (size_t i = 0; i < sizeof(kErrorScreens) / sizeof(kErrorScreens[0]); i++)
    {
        sMenuEntry &entry = aScreensPC[kErrorScreens[i]].m_aEntries[1];
        entry.m_nX = 320;
        entry.m_nY = 240;
        entry.m_Unknown10[0] = MENU_ALIGN_CENTRE;
    }

    aScreensPC[SCR_STATS].m_aEntries[8].m_nY = 382;
    aScreensPC[SCR_GAME].m_aEntries[3].m_nX = 320;
    aScreensPC[SCR_GAME].m_aEntries[3].m_nY = 382;
    aScreensPC[SCR_GAME].m_aEntries[3].m_Unknown10[0] = MENU_ALIGN_CENTRE;
    aScreensPC[SCR_BRIEF].m_aEntries[0].m_nY = 390;
    aScreensPC[SCR_MAP].m_aEntries[0].m_nY = 390;
    aScreensPC[SCR_MISSIONPACKLIST].m_aEntries[1].m_nY = 140;

    aScreensPC[SCR_DEFAULT_AUDIO].m_nParentOption = 6;
    aScreensPC[SCR_DEFAULT_CONTROLS].m_nParentOption = 4;

    aScreensPC[SCR_LANGUAGE].m_nParentScreen = SCR_OPTIONS;
    aScreensPC[SCR_LANGUAGE].m_nParentOption = 4;
    aScreensPC[SCR_LANGUAGE].m_aEntries[2].m_nX = 320;
    aScreensPC[SCR_LANGUAGE].m_aEntries[2].m_nY = 382;
    aScreensPC[SCR_LANGUAGE].m_aEntries[2].m_Unknown10[0] = MENU_ALIGN_CENTRE;

    static const sMenuEntry kMainMenuUpdateEntry = {
        MENUOPT_NONE, "3DS_UAV", TI_ENTER, SCR_UPDATE, 0, 0, 0, {MENU_ALIGN_CENTRE, 0},
    };
    aScreensPC[SCR_MAINMENU].m_aEntries[3] = kMainMenuUpdateEntry;
}

void PortFrontendOnLoadSettings(CMenuManager *menu)
{
    PortFrontendInitScreens();
    // Sync persisted frame limiter and stereoscopic 3D toggle to the renderer at startup.
    GetStereo3D();
    int32 frameLimit = GetFrameLimit();
    menu->m_PrefsFrameLimiter = frameLimit == 30;
    RsGlobal.maxFPS = frameLimit;
    PortRenderSetFrameLimit(frameLimit);
    // Sync persisted visual effects toggles before particle and vehicle TXDs load.
    GetVfxBloom();
    GetVfxShadows();
    GetVfxRealTimeShadow();
    GetVfxFragLighting();
    GetVfxStencilShadows();
    GetVfxMatFxEnv();
    GetVfxHqTextures();
    GetVfxGpuSkinning();
    GetBottomScreenMode();
    GetTopHudMode();
    GetTop2DMode();
    GetBottomBrightness();
    GetCirclePadSensitivity();
    GetCStickSensitivity();
    GetCStickDeadzone();
    GetStickCurve();
    PortGyroSetMode(GetGyroAimMode());
    PortGyroSetSensitivity(GetGyroSensitivity());
    PortGyroSetLockBreak(GetGyroLockBreak());
    LoadGyroBias();
    ImportLegacyInversions(menu);
}

bool PortFrontendHandleOption(CMenuManager *menu, uint8 action, int8 leftRight)
{
    switch (action)
    {
    case MENUOPT_ONOFF_FPS_COUNTER:
        SetFpsCounter(!GetFpsCounter());
        return true;
    case MENUOPT_ONOFF_STEREO_3D:
        SetStereo3D(!GetStereo3D());
        return true;
    case MENUOPT_ONOFF_BLOOM:
        SetVfxBloom(!GetVfxBloom());
        return true;
    case MENUOPT_ONOFF_SHADOWS:
        SetVfxShadows(!GetVfxShadows());
        return true;
    case MENUOPT_ONOFF_RT_SHADOW:
        SetVfxRealTimeShadow(!GetVfxRealTimeShadow());
        return true;
    case MENUOPT_ONOFF_FRAG_LIGHT:
        SetVfxFragLighting(!GetVfxFragLighting());
        return true;
    case MENUOPT_ONOFF_STENCIL_SHADOW:
        SetVfxStencilShadows(!GetVfxStencilShadows());
        return true;
    case MENUOPT_ONOFF_MATFX_ENV:
        SetVfxMatFxEnv(!GetVfxMatFxEnv());
        return true;
    case MENUOPT_ONOFF_HQ_TEXTURES:
        SetVfxHqTextures(!GetVfxHqTextures());
        return true;
    case MENUOPT_ONOFF_GPU_SKIN:
        SetVfxGpuSkinning(!GetVfxGpuSkinning());
        return true;
    case MENUOPT_3DS_BOTTOM_SCREEN:
        SetBottomScreenMode((GetBottomScreenMode() + (leftRight < 0 ? PORT_BOTTOM_MODE_COUNT - 1 : 1)) %
                            PORT_BOTTOM_MODE_COUNT);
        return true;
    case MENUOPT_3DS_TOP_HUD:
        SetTopHudMode((GetTopHudMode() + (leftRight < 0 ? 2 : 1)) % 3);
        return true;
    case MENUOPT_3DS_TOP_2D:
        SetTop2DMode((GetTop2DMode() + (leftRight < 0 ? 2 : 1)) % 3);
        return true;
    case MENUOPT_SLIDER_CPAD_SENS:
        if (leftRight == 0)
            return false;
        SetCirclePadSensitivity(GetCirclePadSensitivity() + leftRight * PORT_3DS_CPAD_SENS_STEP);
        return true;
    case MENUOPT_SLIDER_CSTICK_SENS:
        if (leftRight == 0)
            return false;
        SetCStickSensitivity(GetCStickSensitivity() + leftRight * PORT_3DS_CSTICK_SENS_STEP);
        return true;
    case MENUOPT_SLIDER_CSTICK_DEADZONE:
        if (leftRight == 0)
            return false;
        SetCStickDeadzone(GetCStickDeadzone() + leftRight * PORT_3DS_CSTICK_DEADZONE_STEP);
        return true;
    case MENUOPT_STICK_CURVE:
        SetStickCurve((GetStickCurve() + (leftRight < 0 ? PORT_3DS_STICK_CURVE_COUNT - 1 : 1)) %
                      PORT_3DS_STICK_CURVE_COUNT);
        return true;
    case MENUOPT_GYRO_AIM:
        SetGyroAimMode(GetGyroAimMode() == PORT_GYRO_AIMING ? PORT_GYRO_OFF : PORT_GYRO_AIMING);
        return true;
    case MENUOPT_SLIDER_GYRO_SENS:
        if (leftRight == 0)
            return false;
        SetGyroSensitivity(GetGyroSensitivity() + leftRight);
        return true;
    case MENUOPT_GYRO_LOCK_BREAK:
        SetGyroLockBreak((GetGyroLockBreak() + (leftRight < 0 ? PORT_GYRO_LOCK_BREAK_LARGE : 1)) %
                         (PORT_GYRO_LOCK_BREAK_LARGE + 1));
        return true;
    case MENUOPT_GYRO_CALIBRATE:
        if (leftRight != 0)
            return false;
        PortGyroCalibrateStart();
        return true;
    case MENUOPT_3DS_BUTTON_MAP:
        if (leftRight != 0)
            return true;
        menu->SwitchToNewScreen(SCR_3DS_BUTTON_MAP);
        menu->ListSelection = 0;
        gButtonMapFirstRow = 0;
        gButtonMapExchanged = -1;
        gButtonCaptureSettling = false;
        Port3dsCaptureCancel(&gButtonCapture);
        PortBottomUiMarkDirty();
        return true;
    case MENUOPT_3DS_STICK_PRESET:
    {
        Port3dsControlMap map = PortControlMap();
        Port3dsSetStickPreset(&map, Port3dsGetStickPreset(map) == PORT3DS_STICKS_DEFAULT ? PORT3DS_STICKS_SWAPPED
                                                                                         : PORT3DS_STICKS_DEFAULT);
        PortSetControlMap(map);
        return true;
    }
    case MENUOPT_3DS_AXIS_MOVE_X:
    case MENUOPT_3DS_AXIS_MOVE_Y:
    case MENUOPT_3DS_AXIS_CAMERA_X:
    case MENUOPT_3DS_AXIS_CAMERA_Y:
    {
        Port3dsControlMap map = PortControlMap();
        Port3dsCycleAxis(&gAxisCycle, &map, action - MENUOPT_3DS_AXIS_MOVE_X, leftRight < 0 ? -1 : 1);
        PortSetControlMap(map);
        return true;
    }
    case MENUOPT_3DS_INVERT_MOVE_X:
    case MENUOPT_3DS_INVERT_MOVE_Y:
    case MENUOPT_3DS_INVERT_CAMERA_X:
    case MENUOPT_3DS_INVERT_CAMERA_Y:
    {
        Port3dsControlMap map = PortControlMap();
        unsigned char &inverted = map.inverted[action - MENUOPT_3DS_INVERT_MOVE_X];
        inverted = inverted ? 0 : 1;
        PortSetControlMap(map);
        return true;
    }
    case MENUOPT_3DS_STICK_DEFAULTS:
        if (leftRight == 0)
        {
            Port3dsControlMap map = PortControlMap();
            Port3dsResetSticks(&map);
            PortSetControlMap(map);
            menu->SetHelperText(HELPER_DEFAULTS);
        }
        return true;
    case MENUOPT_UPDATE_OPEN:
        if (menu->m_MainMenu)
        {
            // Save calling screen and option so the update screen returns to its origin.
            aScreens[SCR_UPDATE].m_nParentScreen = menu->PortCurrentScreen();
            aScreens[SCR_UPDATE].m_nParentOption = menu->CurrentOption;
            menu->SwitchToNewScreen(SCR_UPDATE);
            PortUpdateStatus status;
            PortUpdateGetStatus(&status);
            if (status.state == PORT_UPDATE_IDLE)
                PortUpdateCheckNow();
        }
        return true;
    case MENUOPT_CHEATS_OPEN:
        if (!menu->m_MainMenu && !CCutsceneMgr::IsCutsceneRunning() && !CCutsceneMgr::IsCutsceneProcessing() &&
            CReplay::Mode != REPLAY_MODE_PLAYBACK &&
            CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING && FindPlayerPed() != NULL)
        {
            EnsureCheatKbInitialized();
            aScreens[SCR_3DS_CHEATS].m_nParentScreen = SCR_PAUSEMENU;
            aScreens[SCR_3DS_CHEATS].m_nParentOption = menu->CurrentOption;
            PortCheatKbResetOnOpen(&gCheatKbState);
            menu->SwitchToNewScreen(SCR_3DS_CHEATS);
            PortBottomUiMarkDirty();
        }
        return true;
    default:
        return false;
    }
}

bool PortFrontendDrawHelperText(CMenuManager *menu, char *passedHelper)
{
    char *pHelperString;
    static UInt32 lastFlash = 0;
    int fadeValue = 255;

    float hintSx = 0.0f;
    float hintSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_HINT_FOOTER, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &hintSx, &hintSy);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetScaleLang(hintSx, hintSy);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(menu->StretchX(24.0f));
    CFont::SetWrapx(RsGlobal.screenWidth - menu->StretchX(20.0f));
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));

    if (passedHelper)
    {
        const char *hintAscii = NULL;
        if (strcmp(passedHelper, "FEH_MPB") == 0)
            hintAscii = "D-PAD: SELECT   A: TOGGLE   B: BACK";
        else if (strcmp(passedHelper, "FEH_MPH") == 0)
            hintAscii = "C-PAD: PAN  ZL/ZR: ZOOM  B: WP  A/Y: BACK";
        else if (strcmp(passedHelper, "FEH_SSA") == 0 || strcmp(passedHelper, "FET_RIG") == 0 ||
                 strcmp(passedHelper, "FET_CIG") == 0 || strcmp(passedHelper, "FET_EIG") == 0)
            return true;

        if (hintAscii)
        {
            AsciiToGxtChar(hintAscii, gGxtString);
            pHelperString = gGxtString;
        }
        else
            pHelperString = TheText.Get(passedHelper);
        CFont::SetColor(CRGBA(172, 203, 241, 255));
        PrintHelperFooter(pHelperString, hintSx, hintSy, menu->StretchX(HELPER_TEXT_X - 30.0f),
                          menu->StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - menu->StretchY(HELPER_TEXT_BOTTOM));
        return true;
    }

    if (menu->CurrentHelperMessage != HELPER_NONE && menu->CurrentHelperMessage != HELPER_APPLY)
    {
        if (CTimer::IsNewStepSince(GETTIMEINMILLISECONDS(), lastFlash, HELPER_FADE_FRAME_MS))
        {
            lastFlash = GETTIMEINMILLISECONDS();
            menu->DefaultsFadeCounter -= HELPER_FADE_STEP;
        }

        if (menu->DefaultsFadeCounter < 1)
            menu->ResetHelperText();

        fadeValue = menu->DefaultsFadeCounter;
        if (fadeValue > 255)
            fadeValue = 255;
    }

    CFont::SetColor(CRGBA(255, 255, 255, fadeValue));
    CFont::SetDropColor(CRGBA(0, 0, 0, fadeValue));

    const float footerX = menu->StretchX(HELPER_TEXT_X);
    const float footerY = RsGlobal.screenHeight - menu->StretchY(HELPER_TEXT_BOTTOM);
    switch (menu->CurrentHelperMessage)
    {
    case HELPER_SCAN_SUCCESS:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FEA_SCS"));
        break;
    case HELPER_SCAN_FAILED:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FEA_SCF"));
        break;
    case HELPER_DEFAULTS:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FET_HRD"));
        break;
    case HELPER_ORIGINAL:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FET_RSO"));
        break;
    case HELPER_SAVED_STATS:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FET_STS"));
        break;
    case HELPER_SAVE_STATS_FAILED:
    {
        char *text = TheText.Get("FET_STF");
        if (!text || text[0] == '\0')
        {
            AsciiToGxtChar("FAILED TO SAVE STATS.", gGxtString);
            text = gGxtString;
        }
        CFont::PrintStringFromBottom(footerX, footerY, text);
        break;
    }
    case HELPER_APPLY:
        CFont::PrintStringFromBottom(footerX, footerY, TheText.Get("FET_APP"));
        break;
    default:
    {
        const char *hint = NULL;
        const Int8 currentScreen = menu->CurrentScreen;
        const uint8 action = aScreens[currentScreen].m_aEntries[menu->CurrentOption].m_nAction;
        if (currentScreen == SCR_3DS_EFFECTS)
        {
            hint = (action == MENUOPT_BACK) ? "A: SELECT   B: BACK" : "A: TOGGLE   B: BACK";
        }
        else if (currentScreen == SCR_STATS)
        {
            hint = (action == MENUOPT_SCROLL_STATS) ? "U/D: CATEGORY   L/R: SCROLL   B: BACK"
                                                    : "A: SELECT   B: BACK";
        }
        else if (currentScreen == SCR_AUDIO)
        {
            if (action == MENUOPT_CHANNEL)
                hint = "LEFT/RIGHT: STATION   B: BACK";
            else if (action == MENUOPT_SLIDER_MUSICVOLUME || action == MENUOPT_SLIDER_SFXVOLUME)
                hint = "LEFT/RIGHT: ADJUST   B: BACK";
            else if (action == MENUOPT_JUMP || action == MENUOPT_BACK)
                hint = "A: SELECT   B: BACK";
            else
                hint = "A/LEFT/RIGHT: TOGGLE   B: BACK";
        }
        else if (currentScreen == SCR_AUDIO_MP3)
        {
            if (action == MENUOPT_SCAN)
                hint = "A: SCAN TRACKS   B: BACK";
            else if (action == MENUOPT_BACK)
                hint = "A: SELECT   B: BACK";
            else if (action == MENUOPT_PLAY_MODE)
                hint = "A/LEFT/RIGHT: PLAY MODE   B: BACK";
            else
                hint = "A/LEFT/RIGHT: TOGGLE   B: BACK";
        }
        else
        {
            switch (action)
            {
            case MENUOPT_SLIDER_BRIGHTNESS:
            case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
            case MENUOPT_SLIDER_LOD:
            case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
            case MENUOPT_SLIDER_CPAD_SENS:
            case MENUOPT_SLIDER_CSTICK_SENS:
            case MENUOPT_SLIDER_CSTICK_DEADZONE:
            case MENUOPT_SLIDER_GYRO_SENS:
            case MENUOPT_CHANNEL:
                hint = "LEFT/RIGHT: ADJUST   B: BACK";
                break;
            case MENUOPT_3DS_BOTTOM_SCREEN:
                hint = "A/L/R: CYCLE LAYOUT   B: BACK";
                break;
            case MENUOPT_3DS_TOP_HUD:
                hint = "A/L/R: CYCLE TOP HUD   B: BACK";
                break;
            case MENUOPT_3DS_TOP_2D:
                hint = "A/L/R: CYCLE 2D MODE   B: BACK";
                break;
            case MENUOPT_GYRO_CALIBRATE:
                hint = "A: CALIBRATE AT REST   B: BACK";
                break;
            case MENUOPT_3DS_STICK_PRESET:
            case MENUOPT_3DS_AXIS_MOVE_X:
            case MENUOPT_3DS_AXIS_MOVE_Y:
            case MENUOPT_3DS_AXIS_CAMERA_X:
            case MENUOPT_3DS_AXIS_CAMERA_Y:
                hint = "A/LEFT/RIGHT: CHANGE   B: BACK";
                break;
            case MENUOPT_3DS_BUTTON_MAP:
            case MENUOPT_3DS_STICK_DEFAULTS:
            case MENUOPT_JUMP:
            case MENUOPT_JUMP_MOUSEJOYPAD:
            case MENUOPT_JUMP_CONTROLS_FOOT:
            case MENUOPT_JUMP_CONTROLS_CAR:
            case MENUOPT_BACK:
                hint = "A: SELECT   B: BACK";
                break;
            default:
                hint = "A/LEFT/RIGHT: TOGGLE   B: BACK";
                break;
            }
        }
        if (hint)
        {
            CFont::SetColor(CRGBA(172, 203, 241, 255));
            AsciiToGxtChar(hint, gGxtString);
            PrintHelperFooter(gGxtString, hintSx, hintSy, menu->StretchX(HELPER_TEXT_X - 30.0f), footerX, footerY);
        }
        break;
    }
    }
    return true;
}

bool8 PortFrontendScanMissionPacks(CMenuManager *menu)
{
    bool8 packFound = false;
    uint8 currentMissionPackNum = 0;
    char mpname[256];

    // Avoid scanning 25 mission pack paths when no MPACK folder exists.
    if (CFileMgr::SetDirMyDocuments())
    {
        struct stat mpackStat;
        if (PortStatPath("MPACK", &mpackStat) && S_ISDIR(mpackStat.st_mode))
        {
            for (uint8 d = 0; d < NUM_MISSION_PACKS; d++)
            {
                sprintf(gString, "MPACK//MPACK%d//MPACK.DAT", d);
                s_native fid = CFileMgr::OpenFile(gString, "rb");

                if (fid > 0)
                {
                    packFound = true;

                    int32 ends = CFileMgr::GetTotalSize(fid);
                    bool8 doingId = true;
                    char tempname;
                    uint8 count = 0;

                    for (int32 c = 0; c < ends; c++)
                    {
                        CFileMgr::Read(fid, &tempname, 1);

                        if (tempname == '#')
                        {
                            if (count > 0)
                            {
                                mpname[count] = '\0';

                                if (doingId)
                                    menu->MissionPack[currentMissionPackNum].id = atoi(mpname);
                                else
                                {
                                    strcpy(menu->MissionPack[currentMissionPackNum].name, mpname);
                                    currentMissionPackNum++;
                                }

                                doingId = !doingId;
                                count = 0;
                            }
                        }
                        else if (tempname != '\n' && tempname != '\r')
                        {
                            mpname[count] = tempname;
                            count++;
                        }
                    }

                    CFileMgr::CloseFile(fid);
                }
            }
        }
    }

    return packFound;
}

void PortFrontendDrawVersionLabel(CMenuManager *menu)
{
    char ascii[48];
    snprintf(ascii, sizeof(ascii), "v%s", PortUpdateCurrentVersion());

    float sx = 0.0f;
    float sy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_HINT_FOOTER, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight, &sx,
                            &sy);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetScaleLang(sx, sy);
    CFont::SetOrientation(FO_LEFT);
    CFont::SetWrapx((float)RsGlobal.screenWidth);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    AsciiToGxtChar(ascii, gGxtString);
    // Mirror the helper footer margin so both corners share one baseline.
    CFont::PrintStringFromBottom(menu->StretchX(640.0f - HELPER_TEXT_X),
                                 RsGlobal.screenHeight - menu->StretchY(HELPER_TEXT_BOTTOM), gGxtString);
}

int PortFrontendRedefineFirst(int selection, int rows)
{
    if (selection < gRedefineFirstRow)
        gRedefineFirstRow = selection;
    if (selection >= gRedefineFirstRow + PORT_REDEFINE_ROWS)
        gRedefineFirstRow = selection - PORT_REDEFINE_ROWS + 1;
    if (gRedefineFirstRow > rows - PORT_REDEFINE_ROWS)
        gRedefineFirstRow = rows - PORT_REDEFINE_ROWS;
    if (gRedefineFirstRow < 0)
        gRedefineFirstRow = 0;
    return gRedefineFirstRow;
}

void PortFrontendRedefineFit(char *text, float scaleX, float scaleY, float width)
{
    CFont::SetScale(scaleX, scaleY);
    float used = text ? CFont::GetStringWidth(text, true, false) : 0.0f;
    PortUiFitScaleUniform(width, used, &scaleX, &scaleY);
    CFont::SetScale(scaleX, scaleY);
}

bool PortFrontendDrawControllerSetupBody(CMenuManager *menu, char *const *controllerList, const int *actions,
                                         int maxAction)
{
    const int firstRow = PortFrontendRedefineFirst(menu->ListSelection, maxAction);
    const uint8 newLineSize = PORT_REDEFINE_LINE;

    for (uint8 i = 0; i < maxAction; i++)
    {
        CFont::SetColor(i == menu->ListSelection ? CRGBA(172, 203, 241, 255) : CRGBA(74, 90, 107, 255));
        CFont::SetScale(menu->StretchX(0.4f), menu->StretchY(0.6f));
        CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
        CFont::SetWrapx(RsGlobal.screenWidth + menu->StretchX(100.0f));

        char *label = controllerList[actions[i]];
        PortFrontendRedefineFit(label, menu->StretchX(kRedefineLabelScaleX), menu->StretchY(PORT_REDEFINE_SCALE_Y),
                                menu->StretchX(kRedefineLabelWidth));
        if (i >= firstRow && i < firstRow + PORT_REDEFINE_ROWS)
            CFont::PrintString(menu->StretchX(40.0f),
                               menu->StretchY((i - firstRow) * newLineSize + PORT_REDEFINE_LIST_Y), label);
    }

    if (maxAction > PORT_REDEFINE_ROWS)
    {
        float top = PORT_REDEFINE_LIST_Y + PORT_REDEFINE_BAR_TOP;
        float height = PORT_REDEFINE_ROWS * newLineSize;
        float thumbTop = top + height * firstRow / maxAction;
        float thumbHeight = height * PORT_REDEFINE_ROWS / maxAction;
        CSprite2d::DrawRect(CRect(menu->StretchX(PORT_REDEFINE_SCROLL_X), menu->StretchY(top),
                                  menu->StretchX(PORT_REDEFINE_SCROLL_X + 6.0f), menu->StretchY(top + height)),
                            CRGBA(74, 90, 107, 255));
        CSprite2d::DrawRect(CRect(menu->StretchX(PORT_REDEFINE_SCROLL_X), menu->StretchY(thumbTop),
                                  menu->StretchX(PORT_REDEFINE_SCROLL_X + 6.0f), menu->StretchY(thumbTop + thumbHeight)),
                            CRGBA(172, 203, 241, 255));
    }
    menu->DrawControllerBound(PORT_REDEFINE_LIST_Y, false);

    float compactSx = 0.0f;
    float compactSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_MENU_COMPACT, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &compactSx, &compactSy);
    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetScale(compactSx, compactSy);
    CFont::SetOrientation(FO_LEFT);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    CFont::PrintString(menu->StretchX(33.0f), RsGlobal.screenHeight - menu->StretchY(38.0f), TheText.Get("FEDS_TB"));

    float hintSx = 0.0f;
    float hintSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_HINT_FOOTER, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &hintSx, &hintSy);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetScaleLang(hintSx, hintSy);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(menu->StretchX(24.0f));
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    AsciiToGxtChar("UP/DOWN: SCROLL   B: BACK", gGxtString);
    CFont::PrintStringFromBottom(menu->StretchX(HELPER_TEXT_X),
                                 RsGlobal.screenHeight - menu->StretchY(HELPER_TEXT_BOTTOM), gGxtString);
    return true;
}

void PortFrontendHandleCancelButton(CMenuManager *menu, bool8 *goBackOneMenu)
{
    // Let B close menus or resume pause, except on map where it marks waypoints.
    if (!CPad::GetPad(0)->ButtonCircleJustDown())
        return;

    const Int8 screen = menu->PortCurrentScreen();
    if (screen == SCR_PAUSEMENU)
        menu->m_field32 = true;
    else if (screen != SCR_MAP && screen != SCR_MAINMENU && screen != SCR_SAVEGAMELIST &&
             screen != SCR_SAVE_AND_CHEAT_SCR && screen != SCR_SAVE_WARNING_SCR && screen != SCR_DELETE_WARNING &&
             screen != SCR_QUITTING_TO_OS)
    {
        menu->DisplayTheMouse = false;
        *goBackOneMenu = true;
    }
}

void PortFrontendReserveTxdSpace(PortFrontendTxdKind kind)
{
    switch (kind)
    {
    case PORT_FRONTEND_TXD_1:
        ReserveFrontendTextureSpace(FRONTEND1_TXD_SIZE, kFrontend1ProbeBytes);
        break;
    case PORT_FRONTEND_TXD_PC:
        ReserveFrontendTextureSpace(FRONTEND_PC_TXD_SIZE, FRONTEND_PC_TXD_SIZE);
        break;
    case PORT_FRONTEND_TXD_2:
        ReserveFrontendTextureSpace(kFrontend2PoolBytes, kFrontend2ProbeBytes);
        break;
    case PORT_FRONTEND_TXD_3:
        ReserveFrontendTextureSpace(kFrontend3PoolBytes, kFrontend2ProbeBytes);
        break;
    }
}

void PortSetMenuTierScale(PortUiFrontendTier tier, bool useLangScale)
{
    float sx = 0.0f;
    float sy = 0.0f;
    PortUiFrontendFontScale(tier, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight, &sx, &sy);
    if (useLangScale)
        CFont::SetScaleLang(sx, sy);
    else
        CFont::SetScale(sx, sy);
}

void PortPrintFitInBox(float x, float y, char *text, PortUiFrontendTier tier, float maxWidth)
{
    float sx = 0.0f;
    float sy = 0.0f;
    PortUiFrontendFontScale(tier, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight, &sx, &sy);
    CFont::SetScale(sx, sy);
    float width = text ? CFont::GetStringWidth(text, true, false) : 0.0f;
    PortUiFitScaleUniform(maxWidth, width, &sx, &sy);
    CFont::SetScale(sx, sy);
    CFont::PrintString(x, y, text);
}

char *PortFrontendGetScreenTitle(const char *titleKey)
{
    // Supply 3DS screen titles directly without modifying original PC GXT archives.
    static const PortTextOverride kScreenTitles[] = {
        {"3DS_DSH", "Display and HUD"},
        {"3DS_GFX", "Graphics"},
        {"3DS_VFX", "Advanced Effects"},
        {"3DS_STM", "Stick Mapping"},
        {"3DS_CHT", "Cheats"},
    };
    for (size_t i = 0; i < sizeof(kScreenTitles) / sizeof(kScreenTitles[0]); i++)
    {
        if (strcmp(titleKey, kScreenTitles[i].key) == 0)
        {
            AsciiToGxtChar(kScreenTitles[i].label, gGxtString);
            return gGxtString;
        }
    }
    return TheText.Get(titleKey);
}

char *PortFrontendGetTextOverride(const char *textKey)
{
    if (!textKey)
        return NULL;
    // Replace PC-specific User Track prompts with New 3DS SD path and button instructions.
    static const PortTextOverride kTextOverrides[] = {
        {"FEA_SUB", "Put OGG, MP3, or WAV files in /3ds/gtasa/user/User Tracks/"},
        {"FEA_SMP", "SCANNING USER TRACKS - PLEASE WAIT~n~~n~Press B to cancel"},
    };
    for (size_t i = 0; i < sizeof(kTextOverrides) / sizeof(kTextOverrides[0]); i++)
    {
        if (strcmp(textKey, kTextOverrides[i].key) == 0)
        {
            AsciiToGxtChar(kTextOverrides[i].label, gGxtString);
            return gGxtString;
        }
    }
    return NULL;
}

void PortFrontendSetEntryFont(Int8 screen, int8 textType, uint8 action)
{
    const bool isSlot = textType >= TI_SLOT1 && textType <= TI_SLOT8;
    const bool isCompact = isSlot || textType == TI_MPACK || (screen == SCR_STATS && action == MENUOPT_SCROLL_STATS);
    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    if (isCompact)
    {
        CFont::SetEdge(isSlot ? 1 : 2);
        PortSetMenuTierScale(PORT_UI_TIER_MENU_COMPACT, false);
    }
    else
    {
        PortSetMenuTierScale(PORT_UI_TIER_MENU_PRIMARY, false);
        CFont::SetEdge(2);
    }
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
}

bool PortFrontendGetEntryLabel(const CMenuManager *menu, Int32 optionIndex, char **outLabel)
{
    // Supply 3DS menu entry labels directly without modifying original PC GXT files.
    const char *name = aScreens[menu->PortCurrentScreen()].m_aEntries[optionIndex].m_szName;
    if (strcmp(name, "3DS_UPD") == 0)
    {
        AsciiToGxtChar("CHECK FOR UPDATES", gGxtString);
        *outLabel = gGxtString;
        if (!menu->m_MainMenu)
        {
            const bool isSelected = optionIndex == menu->CurrentOption && menu->InOptionsMenu;
            CFont::SetColor(isSelected ? CRGBA(108, 128, 148, 255) : CRGBA(54, 66, 80, 255));
        }
        return true;
    }
    if (strcmp(name, "3DS_UAV") == 0)
    {
        AsciiToGxtChar("UPDATE AVAILABLE", gGxtString);
        *outLabel = gGxtString;
        if (optionIndex != menu->CurrentOption)
            CFont::SetColor(CRGBA(214, 179, 98, 255));
        return true;
    }

    static const PortTextOverride kEntryLabels[] = {
        {"3DS_VCT", "VIEW CONTROLS"},
        {"3DS_CHT", "CHEATS"},
        {"3DS_FPS", "FPS COUNTER"},
        {"3DS_S3D", "STEREOSCOPIC 3D"},
        {"3DS_DSH", "DISPLAY & HUD"},
        {"3DS_GFX", "GRAPHICS"},
        {"3DS_VFX", "ADVANCED EFFECTS"},
        {"3DS_SHD", "SHADOWS"},
        {"3DS_BLM", "BLOOM / RADIOSITY"},
        {"3DS_RTS", "PLAYER SHADOW"},
        {"3DS_FGL", "PED FRAG LIGHTING"},
        {"3DS_STS", "STENCIL SHADOWS"},
        {"3DS_MFX", "WORLD REFLECTIONS"},
        {"3DS_HQT", "HQ VEHICLE / FX TEX"},
        {"3DS_GSK", "GPU SKINNING"},
        {"3DS_BOT", "BOTTOM SCREEN"},
        {"3DS_THU", "TOP HUD"},
        {"3DS_T2D", "TOP 2D MODE"},
        {"FED_BRI", "TOP BRIGHTNESS"},
        {"3DS_BBR", "BOTTOM BRIGHTNESS"},
        {"3DS_CPS", "CIRCLE PAD SENS"},
        {"3DS_CSS", "C-STICK SENS"},
        {"3DS_CSD", "C-STICK DEADZONE"},
        {"3DS_SCV", "STICK CURVE"},
        {"3DS_GYR", "GYRO AIM"},
        {"3DS_GYS", "GYRO SENSITIVITY"},
        {"3DS_GYL", "GYRO BREAKS LOCK"},
        {"3DS_GYC", "CALIBRATE GYRO"},
        {"3DS_BTM", "BUTTON MAPPING"},
        {"3DS_STM", "STICK MAPPING"},
        {"3DS_SPR", "STICK LAYOUT"},
        {"3DS_AMX", "MOVE / STEER X"},
        {"3DS_AMY", "MOVE / LEAN Y"},
        {"3DS_ACX", "CAMERA / AIM X"},
        {"3DS_ACY", "CAMERA / AIM Y"},
        {"3DS_IMX", "INVERT MOVE X"},
        {"3DS_IMY", "INVERT MOVE Y"},
        {"3DS_ICX", "INVERT CAMERA X"},
        {"3DS_ICY", "INVERT CAMERA Y"},
    };
    for (size_t i = 0; i < sizeof(kEntryLabels) / sizeof(kEntryLabels[0]); i++)
    {
        if (strcmp(name, kEntryLabels[i].key) == 0)
        {
            AsciiToGxtChar(kEntryLabels[i].label, gGxtString);
            *outLabel = gGxtString;
            if (!GetVfxShadows() && (strcmp(name, "3DS_RTS") == 0 || strcmp(name, "3DS_STS") == 0))
            {
                const bool isSelected = optionIndex == menu->CurrentOption && menu->InOptionsMenu;
                CFont::SetColor(isSelected ? CRGBA(108, 128, 148, 255) : CRGBA(54, 66, 80, 255));
            }
            return true;
        }
    }
    return false;
}

char *PortFrontendGetOptionValue(uint8 action, char *printBuf)
{
    switch (action)
    {
    case MENUOPT_ONOFF_FPS_COUNTER:
        return TheText.Get(GetFpsCounter() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_STEREO_3D:
        return TheText.Get(GetStereo3D() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_BLOOM:
        return TheText.Get(GetVfxBloom() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_SHADOWS:
        return TheText.Get(GetVfxShadows() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_RT_SHADOW:
        return TheText.Get(GetVfxRealTimeShadow() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_FRAG_LIGHT:
        return TheText.Get(GetVfxFragLighting() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_STENCIL_SHADOW:
        return TheText.Get(GetVfxStencilShadows() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_MATFX_ENV:
        return TheText.Get(GetVfxMatFxEnv() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_HQ_TEXTURES:
        return TheText.Get(GetVfxHqTextures() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_ONOFF_GPU_SKIN:
        return TheText.Get(GetVfxGpuSkinning() ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_3DS_BOTTOM_SCREEN:
    {
        static const char *const kModeLabels[PORT_BOTTOM_MODE_COUNT] = {"FULL MAP", "GROVE SPLIT", "PANORAMA", "OFF",
                                                                         "TOUCH STICKS"};
        int32 mode = GetBottomScreenMode();
        if (mode < 0 || mode >= PORT_BOTTOM_MODE_COUNT)
            mode = 0;
        AsciiToGxtChar(kModeLabels[mode], printBuf);
        return printBuf;
    }
    case MENUOPT_3DS_TOP_HUD:
    {
        static const char *const kTopHudLabels[3] = {"AUTO", "FULL", "MINIMAL"};
        int32 mode = GetTopHudMode();
        if (mode < 0 || mode > 2)
            mode = 0;
        AsciiToGxtChar(kTopHudLabels[mode], printBuf);
        return printBuf;
    }
    case MENUOPT_3DS_TOP_2D:
    {
        static const char *const kTop2dLabels[3] = {"400X240", "2X AA", "800X240"};
        int32 mode = GetTop2DMode();
        if (mode < 0 || mode > 2)
            mode = 0;
        AsciiToGxtChar(kTop2dLabels[mode], printBuf);
        return printBuf;
    }
    case MENUOPT_SLIDER_CPAD_SENS:
    {
        char text[16];
        sprintf(text, "%d%%", (int)GetCirclePadSensitivity());
        AsciiToGxtChar(text, printBuf);
        return printBuf;
    }
    case MENUOPT_SLIDER_CSTICK_SENS:
    {
        char text[16];
        sprintf(text, "%d%%", (int)GetCStickSensitivity());
        AsciiToGxtChar(text, printBuf);
        return printBuf;
    }
    case MENUOPT_SLIDER_CSTICK_DEADZONE:
    {
        char text[16];
        sprintf(text, "%d%%", (int)GetCStickDeadzone());
        AsciiToGxtChar(text, printBuf);
        return printBuf;
    }
    case MENUOPT_STICK_CURVE:
    {
        static const char *const kStickCurveLabels[PORT_3DS_STICK_CURVE_COUNT] = {"LINEAR", "SMOOTH", "FINE"};
        int32 mode = Port3dsClampStickCurve(GetStickCurve());
        AsciiToGxtChar(kStickCurveLabels[mode], printBuf);
        return printBuf;
    }
    case MENUOPT_3DS_STICK_PRESET:
    {
        static const char *const kPresetLabels[3] = {"DEFAULT", "SWAPPED", "CUSTOM"};
        AsciiToGxtChar(kPresetLabels[Port3dsGetStickPreset(PortControlMap())], printBuf);
        return printBuf;
    }
    case MENUOPT_3DS_AXIS_MOVE_X:
    case MENUOPT_3DS_AXIS_MOVE_Y:
    case MENUOPT_3DS_AXIS_CAMERA_X:
    case MENUOPT_3DS_AXIS_CAMERA_Y:
        AsciiToGxtChar(Port3dsAxisSourceName(PortControlMap().axes[action - MENUOPT_3DS_AXIS_MOVE_X]), printBuf);
        return printBuf;
    case MENUOPT_3DS_INVERT_MOVE_X:
    case MENUOPT_3DS_INVERT_MOVE_Y:
    case MENUOPT_3DS_INVERT_CAMERA_X:
    case MENUOPT_3DS_INVERT_CAMERA_Y:
        return TheText.Get(PortControlMap().inverted[action - MENUOPT_3DS_INVERT_MOVE_X] ? "FEM_ON" : "FEM_OFF");
    case MENUOPT_GYRO_AIM:
        AsciiToGxtChar(GetGyroAimMode() == PORT_GYRO_AIMING ? "AIMING" : "OFF", printBuf);
        return printBuf;
    case MENUOPT_SLIDER_GYRO_SENS:
    {
        char text[16];
        sprintf(text, "%d/10", (int)GetGyroSensitivity());
        AsciiToGxtChar(text, printBuf);
        return printBuf;
    }
    case MENUOPT_GYRO_LOCK_BREAK:
    {
        static const char *const kLockBreakLabels[4] = {"OFF", "SMALL", "MEDIUM", "LARGE"};
        AsciiToGxtChar(kLockBreakLabels[GetGyroLockBreak()], printBuf);
        return printBuf;
    }
    case MENUOPT_GYRO_CALIBRATE:
    {
        static const char *const kCalibrationLabels[5] = {"START", "KEEP STILL", "DONE", "MOVED", "NO SENSOR"};
        AsciiToGxtChar(kCalibrationLabels[PortGyroCalibrationResult()], printBuf);
        return printBuf;
    }
    default:
        return NULL;
    }
}

void PortFrontendDrawEntryStrings(CMenuManager *menu, const sMenuEntry &entry, char *mainStr, char *extraStr)
{
    float mainPrintedWidth = 0.0f;
    const uint8 entryAction = entry.m_nAction;
    const bool isLabeledSlider =
        entryAction == MENUOPT_SLIDER_CPAD_SENS || entryAction == MENUOPT_SLIDER_CSTICK_SENS ||
        entryAction == MENUOPT_SLIDER_CSTICK_DEADZONE || entryAction == MENUOPT_SLIDER_GYRO_SENS;
    const bool isSliderEntry =
        isLabeledSlider || entryAction == MENUOPT_SLIDER_BRIGHTNESS ||
        entryAction == MENUOPT_3DS_BOTTOM_BRIGHTNESS || entryAction == MENUOPT_SLIDER_MUSICVOLUME ||
        entryAction == MENUOPT_SLIDER_SFXVOLUME || entryAction == MENUOPT_SLIDER_LOD ||
        entryAction == MENUOPT_SLIDER_MS_SPD_HORIZONTAL;
    if (mainStr)
    {
        if (extraStr && entry.m_nTextType >= TI_SLOT1 && entry.m_nTextType <= TI_SLOT8)
        {
            CFont::SetScale(menu->StretchX(0.62f), menu->StretchY(1.05f));
            float extraWidth = CFont::GetStringWidth(extraStr, true, false);
            float sx = 0.0f;
            float sy = 0.0f;
            PortUiFrontendFontScale(PORT_UI_TIER_MENU_COMPACT, (float)RsGlobal.screenWidth,
                                    (float)RsGlobal.screenHeight, &sx, &sy);
            CFont::SetScale(sx, sy);
            float availNameWidth =
                RsGlobal.screenWidth - menu->StretchX(MENU_SLOT_X + MENU_VALUE_RIGHT_MARGIN + 16.0f) - extraWidth;
            float nameWidth = CFont::GetStringWidth(mainStr, true, false);
            PortUiFitScaleUniform(availNameWidth, nameWidth, &sx, &sy);
            CFont::SetScale(sx, sy);
        }
        else if (isLabeledSlider || (!extraStr && isSliderEntry))
        {
            float sx = 0.0f;
            float sy = 0.0f;
            PortUiFrontendFontScale(PORT_UI_TIER_MENU_PRIMARY, (float)RsGlobal.screenWidth,
                                    (float)RsGlobal.screenHeight, &sx, &sy);
            CFont::SetScale(sx, sy);
            const float sliderStartX = isLabeledSlider ? kLabeledSliderX : SLIDER_X;
            float availMainWidth = menu->StretchX(sliderStartX - (float)entry.m_nX - 16.0f);
            if (availMainWidth > 0.0f)
            {
                float mainWidth = CFont::GetStringWidth(mainStr, true, false);
                PortUiFitScaleUniform(availMainWidth, mainWidth, &sx, &sy);
                CFont::SetScale(sx, sy);
            }
        }
        mainPrintedWidth = CFont::GetStringWidth(mainStr, true, false);
        CFont::PrintString(menu->StretchX(entry.m_nX), menu->StretchY(entry.m_nY), mainStr);
    }

    if (extraStr)
    {
        CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
        CFont::SetEdge(1);
        CFont::SetOrientation(FO_RIGHT);
        if (entry.m_nTextType >= TI_SLOT1 && entry.m_nTextType <= TI_SLOT8)
            CFont::SetScale(menu->StretchX(0.62f), menu->StretchY(1.05f));
        else
        {
            PortUiFrontendTier tier = (entry.m_nAction == MENUOPT_CHANNEL || isLabeledSlider)
                                          ? PORT_UI_TIER_MENU_COMPACT
                                          : PORT_UI_TIER_MENU_PRIMARY;
            float sx = 0.0f;
            float sy = 0.0f;
            PortUiFrontendFontScale(tier, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight, &sx, &sy);
            CFont::SetScale(sx, sy);
            if (isLabeledSlider)
            {
                float availExtraWidth = RsGlobal.screenWidth - menu->StretchX(MENU_VALUE_RIGHT_MARGIN + 12.0f) -
                                        menu->StretchX(kLabeledSliderX + SLIDER_LENGTH);
                if (availExtraWidth > 0.0f)
                {
                    float extraWidth = CFont::GetStringWidth(extraStr, true, false);
                    PortUiFitScaleUniform(availExtraWidth, extraWidth, &sx, &sy);
                    CFont::SetScale(sx, sy);
                }
            }
            else if (mainStr && entry.m_Unknown10[0] == MENU_ALIGN_LEFT)
            {
                float availExtraWidth = RsGlobal.screenWidth - menu->StretchX(MENU_VALUE_RIGHT_MARGIN + 16.0f) -
                                        (menu->StretchX(entry.m_nX) + mainPrintedWidth);
                if (availExtraWidth > 0.0f)
                {
                    float extraWidth = CFont::GetStringWidth(extraStr, true, false);
                    PortUiFitScaleUniform(availExtraWidth, extraWidth, &sx, &sy);
                    CFont::SetScale(sx, sy);
                }
            }
        }
        CFont::PrintString(RsGlobal.screenWidth - menu->StretchX(MENU_VALUE_RIGHT_MARGIN), menu->StretchY(entry.m_nY),
                           extraStr);
    }
}

void PortFrontendDrawSlider(CMenuManager *menu, const sMenuEntry &entry)
{
    int32 yPos = entry.m_nY - 1;
    float sliderX = SLIDER_X;
    float value = 0.0f;
    switch (entry.m_nAction)
    {
    case MENUOPT_SLIDER_BRIGHTNESS:
        value = menu->m_field3c / BRIGHTNESS_MAX;
        break;
    case MENUOPT_3DS_BOTTOM_BRIGHTNESS:
        value = GetBottomBrightness() / (float)PORT_BOTTOM_BRIGHTNESS_MAX;
        break;
    case MENUOPT_SLIDER_MUSICVOLUME:
        value = menu->m_PrefsMusicVolume / (float)VOLUME_MAX;
        break;
    case MENUOPT_SLIDER_SFXVOLUME:
        value = menu->m_PrefsSfxVolume / (float)VOLUME_MAX;
        break;
    case MENUOPT_SLIDER_LOD:
        value = (menu->m_PrefsLOD - LOD_MIN) / LOD_RANGE;
        break;
    case MENUOPT_SLIDER_MS_SPD_HORIZONTAL:
    {
        yPos = SLIDER_Y;
        float pos = (MOUSE_ACCEL_SLIDER_POSITIONS - 1) +
                    MOUSE_ACCEL_STEPS_PER_DOUBLING *
                        CMaths::Log10(CCamera::m_fMouseAccelHorzntl / MAX_HORIZ_MOUSE_ACCEL) / CMaths::Log10(2.0f);
        value = (pos + 1.0f) / MOUSE_ACCEL_SLIDER_POSITIONS;
        break;
    }
    case MENUOPT_SLIDER_CPAD_SENS:
        sliderX = kLabeledSliderX;
        value = (GetCirclePadSensitivity() - PORT_3DS_CPAD_SENS_MIN) /
                (float)(PORT_3DS_CPAD_SENS_MAX - PORT_3DS_CPAD_SENS_MIN);
        break;
    case MENUOPT_SLIDER_CSTICK_SENS:
        sliderX = kLabeledSliderX;
        value = (GetCStickSensitivity() - PORT_3DS_CSTICK_SENS_MIN) /
                (float)(PORT_3DS_CSTICK_SENS_MAX - PORT_3DS_CSTICK_SENS_MIN);
        break;
    case MENUOPT_SLIDER_CSTICK_DEADZONE:
        sliderX = kLabeledSliderX;
        value = (GetCStickDeadzone() - PORT_3DS_CSTICK_DEADZONE_MIN) /
                (float)(PORT_3DS_CSTICK_DEADZONE_MAX - PORT_3DS_CSTICK_DEADZONE_MIN);
        break;
    case MENUOPT_SLIDER_GYRO_SENS:
        sliderX = kLabeledSliderX;
        value = GetGyroSensitivity() / (float)PORT_GYRO_SENS_MAX;
        break;
    default:
        return;
    }
    menu->DisplaySlider(menu->StretchX(sliderX), menu->StretchY(yPos), menu->StretchY(SLIDER_START_HEIGHT),
                        menu->StretchY(SLIDER_END_HEIGHT), menu->StretchX(SLIDER_LENGTH), value,
                        menu->StretchX(SLIDER_SEGMENT_WIDTH));
}

void PortFrontendPrintRadioStationList(CMenuManager *menu)
{
    // Center all 12 radio icons including User Track Player across the 640-wide canvas.
    for (uint8 c = RS_CLASSIC_HIP_HOP; c < RS_OFF; c++)
    {
        if (menu->m_PrefsRadioStation != c)
        {
            float centerX = 61.5f + (c - RS_CLASSIC_HIP_HOP) * 47.0f;
            menu->FrontEndSprites[c].Draw(menu->StretchX(centerX - 17.0f), menu->StretchY(266.0f),
                                          menu->StretchX(34.0f), menu->StretchY(32.0f), CRGBA(255, 255, 255, 30));
        }
    }
    if (menu->m_PrefsRadioStation >= RS_CLASSIC_HIP_HOP && menu->m_PrefsRadioStation < RS_OFF)
    {
        float centerX = 61.5f + (menu->m_PrefsRadioStation - RS_CLASSIC_HIP_HOP) * 47.0f;
        menu->FrontEndSprites[menu->m_PrefsRadioStation].Draw(menu->StretchX(centerX - 25.0f), menu->StretchY(259.0f),
                                                              menu->StretchX(50.0f), menu->StretchY(46.0f),
                                                              CRGBA(255, 255, 255, 255));
    }
}

void PortFrontendSetDefaultPreferences(CMenuManager *menu, int8 screenToDefault)
{
    switch (screenToDefault)
    {
    case SCR_DISPLAY:
        menu->m_field3c = BRIGHTNESS_DEFAULT;
        gamma.setGamma(GAMMA_DEFAULT, true);
        PortBottomBrightnessSet(PORT_BOTTOM_BRIGHTNESS_DEFAULT, true);
        menu->m_PrefsDisplayHud = true;
        menu->m_PrefsSavePhotosToGallery = true;
        menu->m_PrefsShowLegend = false;
        menu->m_field24 = 0;
        for (int32 i = 0; i < NUM_MAP_LEGEND_GROUPS; i++)
            menu->m_field45[i] = true;
        menu->m_PrefsShowSubtitles = false;
        break;
    case SCR_DISPLAY_ADVANCED:
        g_fx.SetFxQuality(FX_QUALITY_HIGH);
        menu->m_PrefsLOD = LOD_DEFAULT;
        CRenderer::SetLodDistanceScale(menu->m_PrefsLOD);
        menu->m_PrefsFrameLimiter = true;
        RsGlobal.maxFPS = 30;
        PortRenderSetFrameLimit(30);
        menu->m_PrefsMipMap = true;
        menu->m_PrefsAntiAliasing = 1;
        menu->m_PrefsAntiAliasingDisp = 1;
        menu->m_PrefsUseWideScreen = false;
        menu->m_PrefsResolutionDisp = menu->m_PrefsResolution;
        break;
    }
}

void CMenuManager::SyncMainMenuUpdateEntry()
{
    sMenuEntry &entry = aScreens[SCR_MAINMENU].m_aEntries[3];
    if (m_MainMenu && PortUpdateHasAvailable())
    {
        entry.m_nAction = MENUOPT_UPDATE_OPEN;
        strcpy(entry.m_szName, "3DS_UAV");
        entry.m_nX = 0;
        entry.m_nY = 0;
    }
    else
    {
        entry.m_nAction = MENUOPT_NONE;
        entry.m_szName[0] = '\0';
        if (CurrentScreen == SCR_MAINMENU && CurrentOption >= 3)
            CurrentOption = 0;
    }
}

void CMenuManager::DrawUpdateScreen()
{
    PortUpdateStatus status;
    PortUpdateGetStatus(&status);

    UpdateUiAction actions[3];
    const char *labels[3];
    int actionCount = PortUpdateActions(status, actions, labels);
    if (CurrentOption >= actionCount)
        CurrentOption = 0;

    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetWrapx(RsGlobal.screenWidth - StretchX(24.0f));
    CFont::SetRightJustifyWrap(StretchX(24.0f));
    CFont::SetCentreSize(StretchX(520.0f));

    // Title styling matching standard frontend menus.
    CFont::SetOrientation(FO_LEFT);
    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    PortSetMenuTierScale(PORT_UI_TIER_TITLE, false);
    CFont::SetEdge(1);
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE));
    CFont::SetDropColor(HudColour.GetRGBA(HUD_COLOUR_BLACK));
    PrintAsciiLine(StretchX(MENU_TITLE_X), StretchY(MENU_TITLE_Y), "Updates");

    // Centered version and transfer status block in subtitle body tier.
    CFont::SetOrientation(FO_CENTRE);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    PortSetMenuTierScale(PORT_UI_TIER_SUBTITLE_BODY, true);
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));

    char line[160];
    snprintf(line, sizeof(line), "Current: v%s (CIA)", status.currentVersion[0] ? status.currentVersion : "0.0.0");
    PrintAsciiLine(StretchX(320.0f), StretchY(112.0f), line);

    if (status.latestVersion[0])
        snprintf(line, sizeof(line), "Latest: v%s", status.latestVersion);
    else if (status.state == PORT_UPDATE_CHECKING)
        snprintf(line, sizeof(line), "Latest: Checking GitHub...");
    else
        snprintf(line, sizeof(line), "Latest: --");
    PrintAsciiLine(StretchX(320.0f), StretchY(142.0f), line);

    if (status.state == PORT_UPDATE_ERROR)
        CFont::SetColor(CRGBA(225, 110, 110, 255));
    else if (status.state == PORT_UPDATE_READY_RESTART)
        CFont::SetColor(CRGBA(115, 205, 120, 255));
    else
        CFont::SetColor(CRGBA(225, 225, 225, 255));

    const char *detail = status.detail[0] ? status.detail : "github.com/haritos90/gta-sa-3ds";
    char detailGxt[160];
    AsciiToGxtChar(detail, detailGxt);
    float detailSx = 0.0f;
    float detailSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_SUBTITLE_BODY, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &detailSx, &detailSy);
    CFont::SetScaleLang(detailSx, detailSy);
    float detailWidth = CFont::GetStringWidth(detailGxt, true, false);
    PortUiFitScaleUniform(StretchX(520.0f), detailWidth, &detailSx, &detailSy);
    CFont::SetScaleLang(detailSx, detailSy);
    CFont::SetCentreSize(StretchX(524.0f));
    Int16 detailLines = CFont::GetNumberLines(StretchX(320.0f), StretchY(172.0f), detailGxt);
    if (detailLines < 1)
        detailLines = 1;
    CFont::PrintString(StretchX(320.0f), StretchY(172.0f), detailGxt);

    float lineUnits = CFont::GetHeight() / (RsGlobal.screenHeight / DEFAULT_HUD_HEIGHT);
    float detailBottom = 172.0f + detailLines * lineUnits;
    PortSetMenuTierScale(PORT_UI_TIER_SUBTITLE_BODY, true);
    CFont::SetCentreSize(StretchX(520.0f));

    // Centered segmented progress slider with separate numeric readout below.
    bool showBar = (status.state == PORT_UPDATE_DOWNLOADING || status.state == PORT_UPDATE_VERIFYING ||
                    status.state == PORT_UPDATE_INSTALLING);
    float barY = detailBottom + 14.0f;
    if (showBar)
    {
        float fraction = 0.0f;
        if (status.state == PORT_UPDATE_VERIFYING)
            fraction = 1.0f;
        else if (status.bytesTotal > 0)
            fraction = (float)status.bytesDone / (float)status.bytesTotal;
        if (fraction < 0.0f)
            fraction = 0.0f;
        if (fraction > 1.0f)
            fraction = 1.0f;
        int segWidth = (int)StretchX(10.0f);
        if (segWidth < 4)
            segWidth = 4;
        DisplaySlider(StretchX(180.0f), StretchY(barY), StretchY(8.0f), StretchY(22.0f), StretchX(280.0f), fraction,
                      segWidth);

        unsigned pct = (unsigned)(fraction * 100.0f + 0.5f);
        if (status.bytesTotal > 0)
            snprintf(line, sizeof(line), "%u%% (%u/%u KB)", pct, (unsigned)(status.bytesDone / 1024u),
                     (unsigned)(status.bytesTotal / 1024u));
        else
            snprintf(line, sizeof(line), "%u%%", pct);
        CFont::SetColor(CRGBA(172, 203, 241, 255));
        PrintAsciiLine(StretchX(320.0f), StretchY(barY + 28.0f), line);
    }

    // Warn local custom-branded builds before installing stock GitHub release art.
    float contentBottom = showBar ? (barY + 56.0f) : detailBottom;
    if (status.customBranding && status.state != PORT_UPDATE_READY_RESTART)
    {
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        CFont::SetOrientation(FO_CENTRE);
        CFont::SetCentreSize(StretchX(560.0f));
        PortSetMenuTierScale(PORT_UI_TIER_HINT_FOOTER, true);
        CFont::SetEdge(1);
        CFont::SetDropColor(CRGBA(0, 0, 0, 255));
        CFont::SetColor(CRGBA(226, 192, 99, 255));
        char warnGxt[160];
        AsciiToGxtChar("Custom build: update replaces custom banner, icon, and tune", warnGxt);
        float warnY = contentBottom + (showBar ? 6.0f : 10.0f);
        Int16 warnLines = CFont::GetNumberLines(StretchX(320.0f), StretchY(warnY), warnGxt);
        if (warnLines < 1)
            warnLines = 1;
        CFont::PrintString(StretchX(320.0f), StretchY(warnY), warnGxt);
        float warnLineUnits = CFont::GetHeight() / (RsGlobal.screenHeight / DEFAULT_HUD_HEIGHT);
        contentBottom = warnY + warnLines * warnLineUnits;
    }

    // Selectable menu actions using unified primary tier.
    CFont::SetCentreSize(RsGlobal.screenWidth);
    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    PortSetMenuTierScale(PORT_UI_TIER_MENU_PRIMARY, false);
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetOrientation(FO_CENTRE);
    float baseY = showBar ? (contentBottom + 10.0f) : MAX(contentBottom + 18.0f, 250.0f);
    float maxBaseY = 368.0f - (float)(actionCount - 1) * 38.0f;
    if (baseY > maxBaseY)
        baseY = maxBaseY;
    for (int i = 0; i < actionCount; i++)
    {
        float itemY = baseY + i * 38.0f;
        char optGxt[64];
        AsciiToGxtChar(labels[i], optGxt);
        CFont::SetColor(i == CurrentOption ? CRGBA(172, 203, 241, 255) : CRGBA(74, 90, 107, 255));
        CFont::PrintString(StretchX(320.0f), StretchY(itemY), optGxt);
        if (i == CurrentOption)
        {
            float arrowX =
                StretchX(320.0f) - StretchX(MENU_ARROW_GAP) - CFont::GetStringWidth(optGxt, true, false) / 2.0f;
            FrontEndSprites[SPRITEI_MENU_ARROW].Draw(
                CRect(arrowX, StretchY(itemY) - StretchY(5.0f), StretchX(32.0f) + arrowX,
                      StretchY(itemY) + StretchY(47.0f)),
                CRGBA(255, 255, 255, 255));
        }
    }

    // Bottom helper prompt in hint footer tier.
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(StretchX(24.0f));
    PortSetMenuTierScale(PORT_UI_TIER_HINT_FOOTER, true);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    char helpGxt[96];
    AsciiToGxtChar("A: SELECT   B: BACK", helpGxt);
    CFont::PrintStringFromBottom(StretchX(HELPER_TEXT_X), RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM), helpGxt);
}

void CMenuManager::ProcessUpdateScreenInput(bool8 GoDownMenu, bool8 GoUpMenu, bool8 EnterMenuOption,
                                            bool8 GoBackOneMenu)
{
    PortUpdateStatus status;
    PortUpdateGetStatus(&status);

    if (status.state == PORT_UPDATE_READY_RESTART && PortUpdateAutoRestartReady())
    {
        PortUpdateRequestRestart();
        SwitchToNewScreen(SCR_QUITTING_TO_OS);
        return;
    }

    UpdateUiAction actions[3];
    const char *labels[3];
    int actionCount = PortUpdateActions(status, actions, labels);
    if (CurrentOption >= actionCount)
        CurrentOption = 0;

    if (actionCount > 1 && GoDownMenu)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        CurrentOption = (CurrentOption + 1) % actionCount;
    }
    if (actionCount > 1 && GoUpMenu)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        CurrentOption = CurrentOption > 0 ? CurrentOption - 1 : actionCount - 1;
    }
    if (EnterMenuOption)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        switch (actions[CurrentOption])
        {
        case UPD_ACT_CHECK:
            PortUpdateCheckNow();
            break;
        case UPD_ACT_INSTALL:
            PortUpdateStartInstall();
            break;
        case UPD_ACT_CANCEL:
            PortUpdateCancel();
            break;
        case UPD_ACT_RESTART:
            PortUpdateRequestRestart();
            SwitchToNewScreen(SCR_QUITTING_TO_OS);
            return;
        case UPD_ACT_BACK:
            PortUpdateCancel();
            SwitchToNewScreen(aScreens[SCR_UPDATE].m_nParentScreen);
            CurrentOption = aScreens[SCR_UPDATE].m_nParentOption;
            return;
        }
    }
    if (GoBackOneMenu)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        PortUpdateCancel();
        SwitchToNewScreen(aScreens[SCR_UPDATE].m_nParentScreen);
        CurrentOption = aScreens[SCR_UPDATE].m_nParentOption;
    }
}

const PortCheatKbLayout &PortCheatsKeyboardLayout()
{
    EnsureCheatKbInitialized();
    return gCheatKbLayout;
}

PortCheatKbState &PortCheatsKeyboardState()
{
    EnsureCheatKbInitialized();
    return gCheatKbState;
}

bool PortCheatsIsScreenActive()
{
    return FrontEndMenuManager.m_field5c != 0 && FrontEndMenuManager.PortCurrentScreen() == SCR_3DS_CHEATS;
}

void PortCheatsHandleTouchDown(int x, int y)
{
    EnsureCheatKbInitialized();
    PortCheatKbTouchDown(gCheatKbLayout, &gCheatKbState, x, y);
    PortBottomUiMarkDirty();
}

void PortCheatsHandleTouchMove(int x, int y)
{
    EnsureCheatKbInitialized();
    PortCheatKbTouchMove(gCheatKbLayout, &gCheatKbState, x, y);
    PortBottomUiMarkDirty();
}

void PortCheatsHandleTouchUp(int x, int y)
{
    EnsureCheatKbInitialized();
    const PortCheatKbEvent event = PortCheatKbTouchUp(gCheatKbLayout, &gCheatKbState, x, y);
    if (event == PORT_CHEAT_KB_EVENT_SUBMIT)
        gCheatKbState.pendingSubmit = true;
    else if (event == PORT_CHEAT_KB_EVENT_BACK)
        gCheatKbState.pendingBack = true;
    else
        PlayCheatKbEventAudio(event);
    PortBottomUiMarkDirty();
}

void PortCheatsHandleTouchCancel()
{
    EnsureCheatKbInitialized();
    PortCheatKbTouchCancel(&gCheatKbState);
    PortBottomUiMarkDirty();
}

void CMenuManager::SyncPauseMenuCheatsEntry()
{
    sMenuScreen &pause = aScreens[SCR_PAUSEMENU];
    const bool allowCheats = !m_MainMenu && !CCutsceneMgr::IsCutsceneRunning() &&
                             !CCutsceneMgr::IsCutsceneProcessing() && CReplay::Mode != REPLAY_MODE_PLAYBACK &&
                             CWorld::Players[0].PlayerState == CPlayerInfo::PLAYERSTATE_PLAYING &&
                             FindPlayerPed() != NULL;
    const bool currentlyShown = pause.m_aEntries[6].m_nAction == MENUOPT_CHEATS_OPEN;
    if (allowCheats != currentlyShown)
    {
        for (int i = 1; i <= 5; i++)
        {
            pause.m_aEntries[i].m_nX = 0;
            pause.m_aEntries[i].m_nY = 0;
        }
    }
    if (allowCheats)
    {
        pause.m_aEntries[0].m_nY = 124;
        if (!currentlyShown)
        {
            sMenuEntry cheatsEntry = {MENUOPT_CHEATS_OPEN, "3DS_CHT", TI_ENTER, SCR_3DS_CHEATS, 0, 0, 0,
                                      {MENU_ALIGN_CENTRE, 0}};
            sMenuEntry quitEntry = {MENUOPT_JUMP, "FEP_QUI", TI_ENTER, SCR_QUIT, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}};
            pause.m_aEntries[6] = cheatsEntry;
            pause.m_aEntries[7] = quitEntry;
            pause.m_aEntries[8].m_nAction = MENUOPT_NONE;
            pause.m_aEntries[8].m_szName[0] = '\0';
        }
        aScreens[SCR_QUIT].m_nParentOption = 7;
        aScreens[SCR_3DS_CHEATS].m_nParentOption = 6;
    }
    else
    {
        pause.m_aEntries[0].m_nY = 140;
        if (currentlyShown)
        {
            sMenuEntry quitEntry = {MENUOPT_JUMP, "FEP_QUI", TI_ENTER, SCR_QUIT, 0, 0, 0, {MENU_ALIGN_CENTRE, 0}};
            pause.m_aEntries[6] = quitEntry;
            pause.m_aEntries[7].m_nAction = MENUOPT_NONE;
            pause.m_aEntries[7].m_szName[0] = '\0';
        }
        aScreens[SCR_QUIT].m_nParentOption = 6;
        if (CurrentScreen == SCR_PAUSEMENU && CurrentOption >= 7)
            CurrentOption = 6;
    }
}

void CMenuManager::DrawCheatsScreen()
{
    EnsureCheatKbInitialized();
    const PortCheatKbState &state = gCheatKbState;
    const uint32_t nowMs = (uint32_t)GETTIMEINMILLISECONDS();
    const bool caretVisible = ((nowMs / 500u) & 1u) == 0u;

    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetWrapx(RsGlobal.screenWidth - StretchX(24.0f));
    CFont::SetRightJustifyWrap(StretchX(24.0f));
    CFont::SetCentreSize(StretchX(540.0f));

    // Title styling matching standard frontend menus.
    CFont::SetOrientation(FO_LEFT);
    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    PortSetMenuTierScale(PORT_UI_TIER_TITLE, false);
    CFont::SetEdge(1);
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE));
    CFont::SetDropColor(HudColour.GetRGBA(HUD_COLOUR_BLACK));
    PrintAsciiLine(StretchX(MENU_TITLE_X), StretchY(MENU_TITLE_Y), "Cheats");

    // Concise prompt above the code field.
    CFont::SetOrientation(FO_CENTRE);
    CFont::SetCentreSize(StretchX(580.0f));
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    PortSetMenuTierScale(PORT_UI_TIER_SUBTITLE_BODY, true);
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(210, 218, 228, 255));
    PrintAsciiLine(StretchX(320.0f), StretchY(108.0f), "Enter a PC cheat code below");

    // Recessed code display box showing typed characters and a blinking caret.
    const bool readyToSubmit = state.inputLen >= PORT_CHEAT_KB_MIN_CODE_LEN;
    const CRGBA inputBorder = readyToSubmit ? CRGBA(226, 192, 99, 255) : CRGBA(90, 108, 128, 255);
    DrawTopBorderedBox(StretchX(72.0f), StretchY(148.0f), StretchX(568.0f), StretchY(206.0f), CRGBA(18, 20, 24, 232),
                       inputBorder, NULL);

    CFont::SetOrientation(FO_CENTRE);
    CFont::SetCentreSize(StretchX(480.0f));
    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    if (state.inputLen > 0)
    {
        CFont::SetColor(CRGBA(245, 245, 240, 255));
        char codeGxt[64];
        AsciiToGxtChar(state.input, codeGxt);
        float sx = 0.0f;
        float sy = 0.0f;
        PortUiFrontendFontScale(PORT_UI_TIER_MENU_PRIMARY, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                                &sx, &sy);
        CFont::SetScale(sx, sy);
        const float maxW = StretchX(464.0f);
        float width = CFont::GetStringWidth(codeGxt, true, false);
        PortUiFitScaleUniform(maxW, width, &sx, &sy);
        CFont::SetScale(sx, sy);
        CFont::PrintString(StretchX(320.0f), StretchY(164.0f), codeGxt);
        if (caretVisible)
        {
            const float fittedW = CFont::GetStringWidth(codeGxt, true, false);
            const float caretX = StretchX(320.0f) + fittedW * 0.5f + StretchX(4.0f);
            if (caretX + StretchX(4.0f) < StretchX(560.0f))
                DrawTopSolidRect(caretX, StretchY(162.0f), caretX + StretchX(3.5f), StretchY(192.0f),
                                 CRGBA(226, 192, 99, 255));
        }
    }
    else
    {
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        PortSetMenuTierScale(PORT_UI_TIER_SUBTITLE_BODY, true);
        CFont::SetColor(CRGBA(130, 140, 152, 255));
        PrintAsciiLine(StretchX(320.0f), StretchY(165.0f), "TYPE CODE BELOW");
    }

    // PC-authentic activation/deactivation confirmation banner inside the Cheats menu.
    if (state.status != PORT_CHEAT_KB_STATUS_NONE)
    {
        CRGBA fill(24, 34, 26, 235);
        CRGBA edge(92, 184, 88, 255);
        CRGBA titleCol(168, 242, 160, 255);
        const char *gxtMessage = TheText.Get("CHEAT1");
        char fallbackGxt[64];

        if (state.status == PORT_CHEAT_KB_STATUS_DEACTIVATED)
        {
            fill = CRGBA(44, 34, 16, 235);
            edge = CRGBA(226, 192, 99, 255);
            titleCol = CRGBA(255, 228, 152, 255);
            gxtMessage = TheText.Get("CHEAT8");
        }
        else if (state.status == PORT_CHEAT_KB_STATUS_INVALID)
        {
            fill = CRGBA(48, 20, 20, 235);
            edge = CRGBA(215, 92, 92, 255);
            titleCol = CRGBA(255, 168, 168, 255);
            AsciiToGxtChar("Invalid cheat", fallbackGxt);
            gxtMessage = fallbackGxt;
        }
        else if (!gxtMessage || !gxtMessage[0])
        {
            AsciiToGxtChar("Cheat activated", fallbackGxt);
            gxtMessage = fallbackGxt;
        }

        DrawTopBorderedBox(StretchX(96.0f), StretchY(224.0f), StretchX(544.0f), StretchY(302.0f), fill, edge, &edge);

        CFont::SetOrientation(FO_CENTRE);
        CFont::SetCentreSize(StretchX(428.0f));
        CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
        PortSetMenuTierScale(PORT_UI_TIER_SUBTITLE_BODY, true);
        CFont::SetEdge(2);
        CFont::SetDropColor(CRGBA(0, 0, 0, 255));
        CFont::SetColor(titleCol);
        CFont::PrintString(StretchX(320.0f), StretchY(236.0f), (char *)gxtMessage);

        if (state.lastCode[0])
        {
            PortSetMenuTierScale(PORT_UI_TIER_HINT_FOOTER, true);
            CFont::SetEdge(1);
            CFont::SetColor(CRGBA(225, 225, 225, 255));
            char codeLine[64];
            snprintf(codeLine, sizeof(codeLine), "Code: %s", state.lastCode);
            PrintAsciiLine(StretchX(320.0f), StretchY(270.0f), codeLine);
        }
    }

    // Warn players about GTA SA's cheated-save flag matching FES_CHE.
    CFont::SetOrientation(FO_CENTRE);
    CFont::SetCentreSize(StretchX(592.0f));
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    PortSetMenuTierScale(PORT_UI_TIER_HINT_FOOTER, true);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CCheat::m_bHasPlayerCheated ? CRGBA(226, 192, 99, 255) : CRGBA(156, 168, 180, 255));
    PrintAsciiLine(StretchX(320.0f), StretchY(330.0f),
                   CCheat::m_bHasPlayerCheated ? "Cheats active - saving marks your save file"
                                               : "Saving after cheating marks your save file");

    // Bottom helper prompt fitted cleanly on one line.
    float hintSx = 0.0f;
    float hintSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_HINT_FOOTER, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &hintSx, &hintSy);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(StretchX(12.0f));
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    char helpGxt[128];
    AsciiToGxtChar("A: KEY  X: DEL  Y: CLEAR  START: ENTER  B: BACK", helpGxt);
    PrintHelperFooter(helpGxt, hintSx, hintSy, StretchX(HELPER_TEXT_X - 16.0f), StretchX(HELPER_TEXT_X),
                      RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM));
}

void CMenuManager::ProcessCheatsScreenInput(bool8 GoDownMenu, bool8 GoUpMenu, bool8 EnterMenuOption,
                                            bool8 GoBackOneMenu, Int8 LeftRight)
{
    EnsureCheatKbInitialized();
    bool doSubmit = gCheatKbState.pendingSubmit;
    bool doBack = gCheatKbState.pendingBack;
    gCheatKbState.pendingSubmit = false;
    gCheatKbState.pendingBack = false;

    if (GoDownMenu && PortCheatKbMoveFocus(gCheatKbLayout, &gCheatKbState, 1, 0))
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        PortBottomUiMarkDirty();
    }
    if (GoUpMenu && PortCheatKbMoveFocus(gCheatKbLayout, &gCheatKbState, -1, 0))
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        PortBottomUiMarkDirty();
    }
    if (LeftRight != 0 && PortCheatKbMoveFocus(gCheatKbLayout, &gCheatKbState, 0, LeftRight > 0 ? 1 : -1))
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        PortBottomUiMarkDirty();
    }

    if (EnterMenuOption)
    {
        const PortCheatKbEvent event = PortCheatKbActivateKey(gCheatKbLayout, &gCheatKbState, gCheatKbState.focusIndex);
        if (event == PORT_CHEAT_KB_EVENT_SUBMIT)
            doSubmit = true;
        else if (event == PORT_CHEAT_KB_EVENT_BACK)
            doBack = true;
        else
            PlayCheatKbEventAudio(event);
        PortBottomUiMarkDirty();
    }

    CPad *pad = CPad::GetPad(0);
    if (pad->ButtonSquareJustDown())
    {
        PlayCheatKbEventAudio(PortCheatKbBackspace(&gCheatKbState));
        PortBottomUiMarkDirty();
    }
    if (pad->ButtonTriangleJustDown())
    {
        PlayCheatKbEventAudio(PortCheatKbClear(&gCheatKbState));
        PortBottomUiMarkDirty();
    }
    extern bool PadStartJustDownForMenu();
    if (pad->GetEscapeJustDown() || PadStartJustDownForMenu())
        doSubmit = true;

    if (doSubmit)
    {
        if (gCheatKbState.inputLen > 0)
        {
            char submitted[PORT_CHEAT_KB_MAX_INPUT + 1];
            memcpy(submitted, gCheatKbState.input, (size_t)gCheatKbState.inputLen + 1);
            const uint32_t nowMs = (uint32_t)GETTIMEINMILLISECONDS();
            const CCheat::eCheatSubmitResult result = CCheat::SubmitCheatCode(submitted);
            if (result == CCheat::CHEAT_SUBMIT_ACTIVATED)
            {
                PortCheatKbSetStatus(&gCheatKbState, PORT_CHEAT_KB_STATUS_ACTIVATED, submitted, nowMs);
                PortCheatKbClear(&gCheatKbState);
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
            }
            else if (result == CCheat::CHEAT_SUBMIT_DEACTIVATED)
            {
                PortCheatKbSetStatus(&gCheatKbState, PORT_CHEAT_KB_STATUS_DEACTIVATED, submitted, nowMs);
                PortCheatKbClear(&gCheatKbState);
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
            }
            else
            {
                PortCheatKbSetStatus(&gCheatKbState, PORT_CHEAT_KB_STATUS_INVALID, submitted, nowMs);
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
            }
        }
        else
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
        }
        PortBottomUiMarkDirty();
    }

    if (GoBackOneMenu || doBack)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        PortCheatKbTouchCancel(&gCheatKbState);
        SwitchToNewScreen(aScreens[SCR_3DS_CHEATS].m_nParentScreen);
        CurrentOption = aScreens[SCR_3DS_CHEATS].m_nParentOption;
        PortBottomUiMarkDirty();
    }
}

void CMenuManager::DrawButtonMapScreen()
{
    const Port3dsControlMap &map = PortControlMap();
    const int selection = ListSelection;
    if (selection < gButtonMapFirstRow)
        gButtonMapFirstRow = selection;
    if (selection >= gButtonMapFirstRow + kButtonMapVisible)
        gButtonMapFirstRow = selection - kButtonMapVisible + 1;

    CFont::SetBackground(false, false);
    CFont::SetProportional(true);
    CFont::SetWrapx(RsGlobal.screenWidth);
    CFont::SetRightJustifyWrap(0.0f);
    CFont::SetCentreSize(RsGlobal.screenWidth);

    CFont::SetOrientation(FO_LEFT);
    CFont::SetFontStyle(FO_FONT_STYLE_BANK);
    PortSetMenuTierScale(PORT_UI_TIER_TITLE, false);
    CFont::SetEdge(1);
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_LIGHTBLUE));
    CFont::SetDropColor(HudColour.GetRGBA(HUD_COLOUR_BLACK));
    PrintAsciiLine(StretchX(MENU_TITLE_X), StretchY(MENU_TITLE_Y), "Button Mapping");

    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetEdge(1);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    for (int i = 0; i < kButtonMapVisible && gButtonMapFirstRow + i < kButtonMapRows; i++)
    {
        const int row = gButtonMapFirstRow + i;
        const bool selected = row == selection;
        const float y = kButtonMapTop + i * kButtonMapPitch;
        const CRGBA textColour = selected ? CRGBA(172, 203, 241, 255) : CRGBA(74, 90, 107, 255);
        if (selected)
            DrawTopSolidRect(StretchX(34.0f), StretchY(y - 2.0f), StretchX(600.0f),
                             StretchY(y + kButtonMapPitch - 3.0f), CRGBA(49, 101, 148, 100));

        char gxt[64];
        const bool restoreRow = row >= PORT3DS_MAP_INPUTS;
        AsciiToGxtChar(restoreRow ? "RESTORE DEFAULT BUTTONS" : Port3dsMapFunctionInfo(row).label, gxt);
        CFont::SetOrientation(FO_LEFT);
        CFont::SetColor(textColour);
        PortPrintFitInBox(StretchX(42.0f), StretchY(y), gxt, PORT_UI_TIER_MENU_COMPACT, StretchX(320.0f));
        if (restoreRow)
            continue;

        const bool capturing = selected && gButtonCapture.active;
        AsciiToGxtChar(capturing ? "PRESS A BUTTON" : Port3dsMapInputName(map.buttons[row]), gxt);
        CFont::SetOrientation(FO_RIGHT);
        // Gold marks the capture prompt and every binding that differs from the default.
        CFont::SetColor(capturing || map.buttons[row] != row ? CRGBA(226, 192, 99, 255) : textColour);
        PortPrintFitInBox(StretchX(594.0f), StretchY(y), gxt, PORT_UI_TIER_MENU_COMPACT, StretchX(220.0f));
    }

    const float height = kButtonMapVisible * kButtonMapPitch;
    const float thumbTop = kButtonMapTop + height * gButtonMapFirstRow / kButtonMapRows;
    DrawTopSolidRect(StretchX(PORT_REDEFINE_SCROLL_X), StretchY(kButtonMapTop), StretchX(PORT_REDEFINE_SCROLL_X + 6.0f),
                     StretchY(kButtonMapTop + height), CRGBA(74, 90, 107, 255));
    DrawTopSolidRect(StretchX(PORT_REDEFINE_SCROLL_X), StretchY(thumbTop), StretchX(PORT_REDEFINE_SCROLL_X + 6.0f),
                     StretchY(thumbTop + height * kButtonMapVisible / kButtonMapRows), CRGBA(172, 203, 241, 255));

    float hintSx = 0.0f;
    float hintSy = 0.0f;
    PortUiFrontendFontScale(PORT_UI_TIER_HINT_FOOTER, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight,
                            &hintSx, &hintSy);
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetOrientation(FO_RIGHT);
    CFont::SetRightJustifyWrap(StretchX(12.0f));
    CFont::SetColor(CRGBA(172, 203, 241, 255));
    char help[64];
    AsciiToGxtChar(gButtonCapture.active ? "START: CANCEL" : "U/D: SCROLL   A: SELECT   B: BACK", help);
    PrintHelperFooter(help, hintSx, hintSy, StretchX(HELPER_TEXT_X - 16.0f), StretchX(HELPER_TEXT_X),
                      RsGlobal.screenHeight - StretchY(HELPER_TEXT_BOTTOM));
}

void CMenuManager::ProcessButtonMapInput(bool8 GoDownMenu, bool8 GoUpMenu, bool8 EnterMenuOption, bool8 GoBackOneMenu)
{
    if (gButtonCaptureSettling)
    {
        gButtonCaptureSettling = gHeldMapInputs != 0;
        return;
    }
    const int captured = Port3dsCaptureTake(&gButtonCapture);
    if (captured == PORT3DS_CAPTURE_WAITING)
        return;
    if (captured != PORT3DS_CAPTURE_IDLE)
    {
        gButtonCaptureSettling = true;
        if (captured >= 0)
        {
            Port3dsControlMap map = PortControlMap();
            gButtonMapExchanged = Port3dsAssignButton(&map, ListSelection, captured);
            if (gButtonMapExchanged >= 0)
                PortSetControlMap(map);
        }
        AudioEngine.ReportFrontendAudioEvent(captured >= 0 ? AUDIO_EVENT_FRONTEND_SELECT : AUDIO_EVENT_FRONTEND_BACK,
                                             0.0f, 1.0f);
        PortBottomUiMarkDirty();
        return;
    }

    if (GoDownMenu || GoUpMenu)
    {
        ListSelection = (ListSelection + (GoDownMenu ? 1 : kButtonMapRows - 1)) % kButtonMapRows;
        gButtonMapExchanged = -1;
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
        PortBottomUiMarkDirty();
    }
    if (EnterMenuOption)
    {
        gButtonMapExchanged = -1;
        if (ListSelection < PORT3DS_MAP_INPUTS)
        {
            Port3dsCaptureBegin(&gButtonCapture);
        }
        else
        {
            Port3dsControlMap map = PortControlMap();
            Port3dsResetButtons(&map);
            PortSetControlMap(map);
        }
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        PortBottomUiMarkDirty();
    }
    else if (GoBackOneMenu)
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        SwitchToNewScreen(aScreens[SCR_3DS_BUTTON_MAP].m_nParentScreen);
        CurrentOption = aScreens[SCR_3DS_BUTTON_MAP].m_nParentOption;
        PortBottomUiMarkDirty();
    }
}
