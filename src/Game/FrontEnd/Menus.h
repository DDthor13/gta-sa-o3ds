// The menu screens' table (aScreens, 0x8ce008): 0xe2 bytes a screen, twelve entries of 0x12 bytes from 0xa, as
// Android's Menus.h lays it out (the member names are Android's, which are its own guesses).
#pragma once

#include "../Core/dma.h"

// the menu screens, aScreens's indices. PC's follow Android's up to SCR_QUITTING_TO_OS, less Android's SCR_GAMEOPT
// after SCR_QUIT
enum
{
    SCR_STATS,
    SCR_GAME,
    SCR_BRIEF,
    SCR_AUDIO,
    SCR_DISPLAY,
    SCR_MAP,
    SCR_NEWGAME,
    SCR_MISSIONPACKLIST,
    SCR_LOADMISSION,
    SCR_LOADGAME,
    SCR_DELETEGAME,
    SCR_SURETOLOAD,
    SCR_SURETODELETE,
    SCR_LOAD_WARNING,
    SCR_DELETE_WARNING,
    SCR_DELETE_SUCCESS,
    SCR_SAVEGAMELIST,
    SCR_SAVEGAMEPROCEED,
    SCR_SAVE_WARNING_SCR,
    SCR_SAVE_SUCCESS,
    SCR_LOAD_INFO,
    SCR_SAVE_INFO,
    SCR_SAVE_AND_CHEAT_SCR,
    SCR_DEFAULT_DISPLAY,
    SCR_DEFAULT_AUDIO,
    SCR_DEFAULT_CONTROLS,
    SCR_AUDIO_MP3,
    SCR_DISPLAY_ADVANCED,
    SCR_LANGUAGE,
    SCR_ERRORDELETING,
    SCR_ERRORSAVE_PC,
    SCR_ERRORLOAD_PC,
    SCR_ERROR_LOAD_CORRUPT,
    SCR_OPTIONS,
    SCR_MAINMENU,
    SCR_QUIT,
    SCR_CONTROLLER_CONFIG_PC,
    SCR_REDEFINE_CHOICE,  // on foot or in a car (Android's name; aScreens's entry 37)
    SCR_CONTROLLER_REDEFINE,
    SCR_CONTROLLER_MOUSESETTINGS,
    SCR_CONTROLLER_JOYPADSETTINGS,
    SCR_PAUSEMENU,
    SCR_MAIN,
    SCR_QUITTING_TO_OS,
    // not PC's: the PlayStation 2 menu style's Controller page (#5680; the PS2's screen 24, FEH_CON), which PC's
    // table leaves empty
    SCR_PS2_CONTROLS,
    // not PC's: Display's pages (#5683; the user's layout, 2026-12-14). Display (SCR_DISPLAY) leads to Screen, Graphics
    // (PC's Advanced screen, SCR_DISPLAY_ADVANCED), Interface and Other, each with its own Restore Defaults (Screen's is
    // PC's SCR_DEFAULT_DISPLAY)
    SCR_DISPLAY_SCREEN,
    SCR_DISPLAY_INTERFACE,
    SCR_DISPLAY_OTHER,
    SCR_DEFAULT_GRAPHICS,
    SCR_DEFAULT_INTERFACE,
    SCR_DEFAULT_OTHER,
    // not PC's: Display's HUD page (HUD Aspect and HUD Scale; the user's request, 2026-12-14), between Interface and
    // Other, and its Restore Defaults
    SCR_DISPLAY_HUD,
    SCR_DEFAULT_HUD,
    // not PC's: Display > Interface's Subtitles page (the subtitles' switch, size, colour and background), and its
    // Restore Defaults
    SCR_DISPLAY_SUBTITLES,
    SCR_DEFAULT_SUBTITLES,
#ifdef PLATFORM_3DS
    SCR_UPDATE,
    SCR_3DS_EFFECTS,
    SCR_3DS_STICK_MAP,
    SCR_3DS_BUTTON_MAP,
    SCR_3DS_CHEATS,
#endif
    NUM_MENU_SCREENS,  // real name unknown: the tables' size
};

// a menu screen's entries, and the length of a screen's title and an entry's GXT key (JumpToGenericMessageScreen
// copies them with strncpy). Real names unknown: Android has the literals
#define NUM_MENU_ENTRIES 12  // real name unknown
#define MENU_TEXT_KEY_LENGTH 8  // real name unknown

// an entry's alignment (sMenuEntry's m_Unknown10[0]): DrawStandardMenus draws it left-aligned, right-aligned or, for
// anything else, centred (the table's centred entries have 3). Real names unknown: Android has the literals
#define MENU_ALIGN_LEFT 1  // real name unknown
#define MENU_ALIGN_RIGHT 2  // real name unknown
#define MENU_ALIGN_CENTRE 3  // real name unknown

struct sMenuEntry
{
    uint8 m_nAction;  // what selecting it does
    char m_szName[MENU_TEXT_KEY_LENGTH];  // GXT key of its text
    int8 m_nTextType;  // signed on PC: ProcessUserInput's slot test is a signed compare
    int8 m_nTargetMenu;  // the screen it leads to
    uint8 m_Unknown11;
    int16 m_nX;
    int16 m_nY;
    int8 m_Unknown10[2];
};

typedef struct
{
    char m_szTitle[MENU_TEXT_KEY_LENGTH];
    int8 m_nParentScreen;
    int8 m_nParentOption;
    sMenuEntry m_aEntries[NUM_MENU_ENTRIES];
} sMenuScreen;

// what a menu entry does (sMenuEntry's m_nAction): Android's, without its Russian, Japanese and Korean entries
// (ProcessPCMenuOptions's jump table), up to the last one PC's code shows
enum
{
    MENUOPT_NONE,
    MENU_SUBTITLE,
    MENUOPT_BACK,
    MENUOPT_YES,
    MENUOPT_NO,
    MENUOPT_JUMP,
    MENUOPT_SCAN,
    MENUOPT_JUMP_MOUSEJOYPAD,
    MENUOPT_JUMP_CONTROLS_FOOT,
    MENUOPT_JUMP_CONTROLS_CAR,
    MENUOPT_CHOOSE_NEWGAME,
    MENUOPT_CHOOSE_MISSIONPACK,
    MENUOPT_LOAD_MISSION,
    MENUOPT_SELECTGAMESLOT,
    MENUOPT_NEWGAME,
    MENUOPT_LEAVESAFEHOUSE,
    MENUOPT_SELECTLOADGAMES,
    MENUOPT_SELECTDELETEGAMES,
    MENUOPT_SELECTSAVESLOT,
    MENUOPT_SWITCHABLE_START,
    MENUOPT_SKIP,
    MENUOPT_SCROLL_STATS,
    MENUOPT_ONOFF_INVERT_CONTROLS,
    MENUOPT_ONOFF_CONTDISPLAY,
    MENUOPT_ONOFF_FRAME,
    MENUOPT_ONOFF_SUBTITLES,
    MENUOPT_ONOFF_WIDESCREEN,
    MENUOPT_SLIDER_BRIGHTNESS,
    MENUOPT_SLIDER_MUSICVOLUME,
    MENUOPT_SLIDER_SFXVOLUME,
    MENUOPT_ONOFF_BASS,
    MENUOPT_AUTO_RETUNE,
    MENUOPT_CHANNEL,
    MENUOPT_ONOFF_LEGEND,
    MENUOPT_RADAR_MODE,
    MENUOPT_HUD_MODE,
    MENUOPT_LANGUAGE,
    MENUOPT_LANGUAGE_ENGLISH,
    MENUOPT_LANGUAGE_FRENCH,
    MENUOPT_LANGUAGE_GERMAN,
    MENUOPT_LANGUAGE_ITALIAN,
    MENUOPT_LANGUAGE_SPANISH,
    MENUOPT_FX_QUALITY,
    MENUOPT_ONOFF_MIPMAP,
    MENUOPT_ANTIALIASING,
    MENUOPT_CONTROL_CONFIGURATOR,
    MENUOPT_ONOFF_MS_Y_INVERSION,
    MENUOPT_ONOFF_JOY_LEFT_X_INVERSION,
    MENUOPT_ONOFF_JOY_LEFT_Y_INVERSION,
    MENUOPT_ONOFF_JOY_RIGHT_X_INVERSION,
    MENUOPT_ONOFF_JOY_RIGHT_Y_INVERSION,
    MENUOPT_ONOFF_JOY_LEFT_AXIS_INVERSION,
    MENUOPT_ONOFF_JOY_RIGHT_AXIS_INVERSION,
    MENUOPT_QUITGAME,
    MENUOPT_RESUME,
    MENUOPT_NOSELECTED,
    MENUOPT_RESOLUTION,
    MENUOPT_DEFAULT,
    MENUOPT_CONTROLMETHOD,
    MENUOPT_MOUSE_STEERING,
    MENUOPT_MOUSE_FLYING,
    MENUOPT_SLIDER_LOD,
    MENUOPT_SLIDER_MS_SPD_HORIZONTAL,
    MENUOPT_PLAY_MODE,
    MENUOPT_ONOFF_MP3_MEDIA_SCAN,
    MENUOPT_ONOFF_GALLERY,
#ifdef PLATFORM_3DS
    MENUOPT_UPDATE_OPEN,
    MENUOPT_CHEATS_OPEN,
    MENUOPT_ONOFF_FPS_COUNTER,
    MENUOPT_ONOFF_STEREO_3D,
    MENUOPT_ONOFF_BLOOM,
    MENUOPT_ONOFF_SHADOWS,
    MENUOPT_ONOFF_RT_SHADOW,
    MENUOPT_ONOFF_FRAG_LIGHT,
    MENUOPT_ONOFF_STENCIL_SHADOW,
    MENUOPT_ONOFF_MATFX_ENV,
    MENUOPT_ONOFF_HQ_TEXTURES,
    MENUOPT_ONOFF_GPU_SKIN,
    MENUOPT_3DS_BOTTOM_SCREEN,
    MENUOPT_3DS_TOP_HUD,
    MENUOPT_3DS_TOP_2D,
    MENUOPT_3DS_BOTTOM_BRIGHTNESS,
    MENUOPT_SLIDER_CPAD_SENS,
    MENUOPT_SLIDER_CSTICK_SENS,
    MENUOPT_SLIDER_CSTICK_DEADZONE,
    MENUOPT_STICK_CURVE,
    MENUOPT_GYRO_AIM,
    MENUOPT_SLIDER_GYRO_SENS,
    MENUOPT_GYRO_LOCK_BREAK,
    MENUOPT_GYRO_CALIBRATE,
    MENUOPT_3DS_BUTTON_MAP,
    MENUOPT_3DS_STICK_PRESET,
    // One source row and one inversion row per game axis, in Port3dsGameAxis order.
    MENUOPT_3DS_AXIS_MOVE_X,
    MENUOPT_3DS_AXIS_MOVE_Y,
    MENUOPT_3DS_AXIS_CAMERA_X,
    MENUOPT_3DS_AXIS_CAMERA_Y,
    MENUOPT_3DS_INVERT_MOVE_X,
    MENUOPT_3DS_INVERT_MOVE_Y,
    MENUOPT_3DS_INVERT_CAMERA_X,
    MENUOPT_3DS_INVERT_CAMERA_Y,
    MENUOPT_3DS_STICK_DEFAULTS,
#endif
    MENUOPT_ONOFF_VSYNC,  // Display Setup's Vertical Sync row (Frontend_PC.cpp's GetVerticalSync), not PC's
    MENUOPT_ONOFF_DISCORD,  // Display Setup > Advanced's Discord Presence row (discord_presence.cpp), not PC's
    MENUOPT_ONOFF_SMOOTH_GRADIENTS,  // Display Setup > Advanced's Smooth Gradients row (Frontend_PC.cpp), not PC's
    MENUOPT_ONOFF_VIBRATION,  // Controller Setup's Vibration row: PC's m_PrefsUseVibration (Frontend_PC.cpp), not PC's row
    MENUOPT_MENU_STYLE,  // Display's Menu Style row, PS2 or PC (Frontend_PS2.cpp, #5680), not PC's
    // not PC's rows of Display's pages (#5683, Frontend_PC.cpp): Screen's Monitor and Frame Pacing, Other's Skip Intro
    MENUOPT_DISPLAY_MONITOR,
    MENUOPT_ONOFF_FRAME_PACING,
    MENUOPT_ONOFF_SKIP_INTRO,
    // not PC's rows of Display's HUD page (Frontend_PC.cpp, CSprite2d::SetHudAnchor): HUD Aspect and HUD Scale
    MENUOPT_HUD_ASPECT,
    MENUOPT_HUD_SCALE,
    // and the Subtitles page's (Frontend_PC.cpp's GetSubtitleSetting)
    MENUOPT_SUBTITLE_SIZE,
    MENUOPT_SUBTITLE_COLOUR,
    MENUOPT_SUBTITLE_BACKGROUND,
    MENUOPT_SUBTITLE_OPACITY,
    // Display's Screen page's Start-up Window row, Show or Skip (Frontend_PC.cpp's GetSkipDeviceWindow), not PC's
    MENUOPT_STARTUP_WINDOW,
};

// what a menu entry shows (sMenuEntry's m_nTextType): Android's up to the slots. PC has no SLOTAUTO and CP slots,
// so its TI_OPTION is 12 (ProcessUserInput)
enum
{
    TI_STRING,
    TI_SLOT1,
    TI_SLOT2,
    TI_SLOT3,
    TI_SLOT4,
    TI_SLOT5,
    TI_SLOT6,
    TI_SLOT7,
    TI_SLOT8,
    TI_MPACK,
    TI_MOUSEJOYPAD,
    TI_ENTER,
    TI_OPTION,
};

// The menus' screens: PC's table (Menus.cpp), or with the PlayStation 2 menu style (#5680) the PS2 one
// (Frontend_PS2.cpp), which is PC's with the PS2's pages in place of PC's. aScreens points at the one in use
extern "C" sMenuScreen aScreensPC[NUM_MENU_SCREENS];
extern "C" sMenuScreen *aScreens;
