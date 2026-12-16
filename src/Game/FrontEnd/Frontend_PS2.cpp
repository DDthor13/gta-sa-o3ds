// The PlayStation 2 menu style (#5680; the user's request, 2026-12-13): not PC's. The PS2's front end, from the user's
// own PS2 decompilation (Almamu/gtasa-ps2-matching's src/Game/FrontEnd/Frontend.cpp, Menus.cpp), on PC's: its pages as
// tabs (Game, Brief, Map, Stats / Controller, Audio, Display), the PS2's backgrounds, titles, radio icons, controller
// page and helper text, and its navigation. Display's Menu Style row switches between it and PC's menu; the PS2's is
// the default (the user's choice, 2026-12-13).
//
// What's shared and what's switched:
// - the screens: aScreens points at PC's table (Menus.cpp) or the PS2 one here, which is PC's with the PS2's pages in
//   place of PC's screens of the same index (their titles, rows and places, with PC's actions) and the PS2's
//   Controller page as a screen of its own (SCR_PS2_CONTROLS). Every other screen is PC's, so PC's options stay
//   reachable from the pages: Display's Screen, Graphics, Interface and Other pages (#5683, drawn as the Display
//   tab's, PS2IsSubPage), Interface's Language, the Game page's Quit Game, Audio's User Track Options, the Controller page's Controller
//   Setup (the keys, the mouse, the joypad). PC's actions (ProcessMenuOptions, ProcessPCMenuOptions), saves and
//   settings are the same in both styles.
// - the drawing of a page (PS2DrawPage) and the input on the tabs and for leaving a page (PS2UserInput); a page's rows
//   take PC's input, keys, pad and mouse.
// - not taken: the PS2's memory card screens (PC saves to files), its Gallery page (photos on the card; PC has none),
//   its mission packs on the card, its Screen Position row (it moves the TV picture) and Audio's Output row (PC has
//   none), and its no-controller messages.
// - PC's start-up menu, which the PS2 has none of (it starts a game at boot): in the PS2 style it's the tabs too, with
//   the pages that need no game (Game, Controller, Audio, Display).
// - the PS2's controller page has a picture of the pad (CONTROLLER_PS2, in the PS2's FRONTEN1.TXD only): here it's
//   the project's own, drawn from shapes with the pad glyphs (#5634) by tools/pad-glyphs.py into models/padbtns.txd,
//   one for each kind of pad (PlayStation, Xbox, Switch, generic), the one in use shown (the user's choice,
//   2026-12-14).
#include "../Core/Pad.h"
#include "Frontend.h"
#include "Menus.h"
#include "menusystem.h"
#include "hud_colour.h"
#include "../Audio/AudioEngine.h"
#include "../Audio/PC/GameAudioEvents.h"
#include "../Control/script.h"
#include "../Core/Timer.h"
#include "../Renderer/Draw.h"
#include "../Renderer/PadGlyphs.h"
#include "../Renderer/font.h"
#include "../Renderer/sprite2d.h"
#include "../Text/messages.h"
#include "../Text/text.h"
#include "../skeleton/skeleton.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

bool ReadRegistryNumber(const char *name, int32 *value);  // osw.cpp's (osw_linux.cpp's): a REG_SZ or a REG_DWORD
LONG WriteRegistryString(const char *name, const char *value);
bool PadStartJustDownForMenu();  // Frontend.cpp's: the pad's Start, as PC's pause menu takes it (#5547)
// Frontend_PC.cpp's: Controller Setup's lists of actions, on foot or in a vehicle, and each action's text there
const int *GetRedefineActions(bool8 bOnFoot, Int32 *pCount);
const char *GetControllerActionTextKey(Int32 Action, bool8 bOnFoot);
Int32 GetControllerActionOfRow(Int32 Row, bool8 bOnFoot);

// The setting: sa.ini's [Display] MenuStyle (UserSettings.cpp, docs/settings.md; ReadRegistryNumber's "MenuStyle",
// which an older registry or settings.ini value was imported from), 1 for the PS2's, 0 for PC's, anything else or none
// for the PS2's (the default); a file without it gets "1" written, so the choice is there to find. Read once
#ifndef PLATFORM_3DS
static int8 ChosenMenuStyle = -1;
#endif

bool8 GetMenuStylePS2()
{
#ifdef PLATFORM_3DS
    return false;
#else
    if (ChosenMenuStyle < 0)
    {
        int32 value;
        ChosenMenuStyle = 1;
        if (!ReadRegistryNumber("MenuStyle", &value))
            WriteRegistryString("MenuStyle", "1");
        else if (value == 0)
            ChosenMenuStyle = 0;
    }
    return ChosenMenuStyle != 0;
#endif
}

void SetMenuStylePS2(bool8 bPS2)
{
#ifdef PLATFORM_3DS
    (void)bPS2;
#else
    ChosenMenuStyle = bPS2 ? 1 : 0;
    WriteRegistryString("MenuStyle", bPS2 ? "1" : "0");
    UseMenuStyleTable();
#endif
}

// The PS2's pages, as screens of PC's table (PC's actions; the PS2's titles, rows and places, Menus.cpp's numbers
// there: its screens 0-5 and 24), with PC's rows the PS2 doesn't have where PC's options need them. A row at 0, 0 goes
// below the one before it (DrawStandardMenus)
struct PS2Page
{
    int8 Screen;
    sMenuScreen Page;
};

static const PS2Page PS2Pages[] = {
    // the PS2's 0: the stats' categories
    {SCR_STATS,
     {"FEP_STA",
      SCR_MAIN,
      0,
      {
          {MENUOPT_SCROLL_STATS, "FES_PLA", TI_OPTION, 0, 0, 57, 120, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_MON", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_WEA", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_CRI", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_GAN", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_ACH", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_MIS", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SCROLL_STATS, "FES_MSC", TI_OPTION, 0, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
      }}},
    // the PS2's 1: load, start and delete a game (PC's screens for each: the save files), and PC's Quit Game
    {SCR_GAME,
     {"FEH_LOA",
      SCR_MAIN,
      1,
      {
          {MENUOPT_JUMP, "FES_LOA", TI_ENTER, SCR_LOADGAME, 0, 57, 150, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_CHOOSE_NEWGAME, "FES_NGA", TI_ENTER, SCR_NEWGAME, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FES_DEL", TI_ENTER, SCR_DELETEGAME, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FEP_QUI", TI_ENTER, SCR_QUIT, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
      }}},
    // the PS2's 2 and 5: no rows
    {SCR_BRIEF, {"FEH_BRI", SCR_MAIN, 2}},
    {SCR_MAP, {"FEH_MAP", SCR_MAIN, 3}},
    // the PS2's 3, less its Output row (PC has none), with PC's User Track Options above the radio's row. The sliders
    // are where PC draws them (SLIDER_MUSIC_Y, SLIDER_Y), on their rows
    {SCR_AUDIO,
     {"FEH_AUD",
      SCR_MAIN,
      5,
      {
          {MENUOPT_SLIDER_MUSICVOLUME, "FEA_MUS", TI_OPTION, SCR_AUDIO, 0, 57, 95, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_SLIDER_SFXVOLUME, "FEA_SFX", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_BASS, "FEA_BAS", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_AUTO_RETUNE, "FEA_ART", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FEA_TIT", TI_ENTER, SCR_AUDIO_MP3, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_CHANNEL, "FEA_RSS", TI_OPTION, SCR_AUDIO, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
      }}},
    // the PS2's 4: Display. Its rows (Brightness, Subtitles, Radar, HUD and Language; its Widescreen, always on here
    // (#5554), and Screen Position aren't taken) are on Display's pages since #5683 (the user's layout, 2026-12-14),
    // which the page leads to as PC's Display Setup does: Screen, Graphics, Interface (Language too), HUD (HUD Mode,
    // Radar Mode, HUD Aspect and HUD Scale; not PC's page) and Other, drawn as this tab's (PS2IsSubPage)
    {SCR_DISPLAY,
     {"FEH_DIS",
      SCR_MAIN,
      6,
      {
          {MENUOPT_JUMP, "FED_SCN", TI_ENTER, SCR_DISPLAY_SCREEN, 0, 57, 130, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FED_GFX", TI_ENTER, SCR_DISPLAY_ADVANCED, 0, 57, 160, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FED_IFC", TI_ENTER, SCR_DISPLAY_INTERFACE, 0, 57, 190, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FED_HPG", TI_ENTER, SCR_DISPLAY_HUD, 0, 57, 220, {MENU_ALIGN_LEFT, 0}},  // HUD (not PC's)
          {MENUOPT_JUMP, "FED_BL4", TI_ENTER, SCR_DISPLAY_OTHER, 0, 57, 250, {MENU_ALIGN_LEFT, 0}},
      }}},
    // the PS2's 24: controller display (on foot or in a vehicle), Vibration and Invert Look, and PC's Controller Setup
    // below the controller's texts (PS2PrintController)
    {SCR_PS2_CONTROLS,
     {"FEH_CON",
      SCR_MAIN,
      4,
      {
          {MENUOPT_ONOFF_CONTDISPLAY, "FEC_CDP", TI_OPTION, SCR_PS2_CONTROLS, 0, 57, 95, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_VIBRATION, "FEC_VIB", TI_OPTION, SCR_PS2_CONTROLS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_ONOFF_INVERT_CONTROLS, "FEC_ILU", TI_OPTION, SCR_PS2_CONTROLS, 0, 0, 0, {MENU_ALIGN_LEFT, 0}},
          {MENUOPT_JUMP, "FEO_CON", TI_ENTER, SCR_CONTROLLER_CONFIG_PC, 0, 57, 352, {MENU_ALIGN_LEFT, 0}},
      }}},
};

// the PS2 style's table: built from PC's the first time it's used
static sMenuScreen aScreensPS2[NUM_MENU_SCREENS];
static bool8 bScreensPS2Built;

// Display's pages and their Restore Defaults (#5683): PC's screens, drawn as the Display tab's page (PS2IsSubPage)
static const int8 PS2SubPages[] = {SCR_DISPLAY_SCREEN,  SCR_DISPLAY_ADVANCED, SCR_DISPLAY_INTERFACE, SCR_DISPLAY_OTHER,
                                   SCR_DEFAULT_DISPLAY, SCR_DEFAULT_GRAPHICS, SCR_DEFAULT_INTERFACE, SCR_DEFAULT_OTHER,
                                   SCR_DISPLAY_HUD,     SCR_DEFAULT_HUD,      SCR_DISPLAY_SUBTITLES, SCR_DEFAULT_SUBTITLES};

// a Display page's rows in the PS2's places: its settings 25 apart from 130, as the Display page's were, then Restore
// Defaults and Back below them (PC's are 30 apart from 127, with Back at 360, where the PS2's tabs are). Restore
// Defaults' question is PC's
static void PS2Respace(int8 Screen)
{
    sMenuEntry *pEntries = aScreensPS2[Screen].m_aEntries;
    int16 y = 130;
    bool8 bGap = false;
    if (pEntries[0].m_nAction == MENU_SUBTITLE)
        return;  // a Restore Defaults question: PC's places
    for (Int32 i = 0; i < NUM_MENU_ENTRIES && pEntries[i].m_nAction != MENUOPT_NONE; i++)
    {
        // the page's own rows (left-aligned, Language's jump among them), then the centred Restore Defaults and Back
        if (pEntries[i].m_Unknown10[0] == MENU_ALIGN_LEFT)
        {
            pEntries[i].m_nX = 57;
            pEntries[i].m_nY = y;
        }
        else
        {
            if (!bGap)
                y += 15;
            bGap = true;
            pEntries[i].m_nX = 320;
            pEntries[i].m_nY = y;
        }
        y += 25;
    }
}

// PC's screens reached from the pages, which go back to them: their row on the page
static void SetParent(int8 Screen, int8 Parent, int8 Option)
{
    aScreensPS2[Screen].m_nParentScreen = Parent;
    aScreensPS2[Screen].m_nParentOption = Option;
}

static void BuildScreensPS2()
{
    memcpy(aScreensPS2, aScreensPC, sizeof(aScreensPS2));
    for (uint32 i = 0; i < sizeof(PS2Pages) / sizeof(PS2Pages[0]); i++)
        aScreensPS2[PS2Pages[i].Screen] = PS2Pages[i].Page;
    SetParent(SCR_LOADGAME, SCR_GAME, 0);
    SetParent(SCR_NEWGAME, SCR_GAME, 1);
    SetParent(SCR_DELETEGAME, SCR_GAME, 2);
    SetParent(SCR_QUIT, SCR_GAME, 3);
    SetParent(SCR_AUDIO_MP3, SCR_AUDIO, 4);
    SetParent(SCR_CONTROLLER_CONFIG_PC, SCR_PS2_CONTROLS, 3);
    // Display's pages (#5683) go back to the Display page's rows, as PC's go back to Display Setup's
    for (Int32 i = 0; i < (Int32)(sizeof(PS2SubPages) / sizeof(PS2SubPages[0])); i++)
        PS2Respace(PS2SubPages[i]);

    // Vibration is the Controller page's own row here (the PS2's, the same switch: m_PrefsUseVibration and the
    // registry's "Vibration"), so Controller Setup has none, as PC's before #5638: its row is taken out and Restore
    // Defaults goes back to PC's place (the user's choice, 2026-12-14: one Vibration row in each style)
    sMenuEntry *pEntries = aScreensPS2[SCR_CONTROLLER_CONFIG_PC].m_aEntries;
    for (Int32 i = 0; i < NUM_MENU_ENTRIES; i++)
    {
        if (pEntries[i].m_nAction != MENUOPT_ONOFF_VIBRATION)
            continue;
        memmove(&pEntries[i], &pEntries[i + 1], (NUM_MENU_ENTRIES - 1 - i) * sizeof(sMenuEntry));
        memset(&pEntries[NUM_MENU_ENTRIES - 1], 0, sizeof(sMenuEntry));
        if (pEntries[i].m_nAction == MENUOPT_JUMP && pEntries[i].m_nTargetMenu == SCR_DEFAULT_CONTROLS)
            pEntries[i].m_nY = 275;
        break;
    }
    bScreensPS2Built = true;
}

bool8 UseMenuStyleTable()
{
    if (!GetMenuStylePS2())
    {
        aScreens = aScreensPC;
        return false;
    }
    if (!bScreensPS2Built)
        BuildScreensPS2();
    aScreens = aScreensPS2;
    return true;
}

// The tabs, in the PS2's two rows (RenderHeadingOptionsMenu, 0x2420F0): Game, Brief, Map and Stats, then Controller,
// Audio and Display (the PS2's Gallery, between Audio and Display, isn't taken). Before a game, PC's start-up menu, the
// pages that need none, in one row
#define PS2_TAB_ROWS 2
#define PS2_TABS_IN_ROW 4
static const int8 PS2TabsInGame[PS2_TAB_ROWS][PS2_TABS_IN_ROW] = {
    {SCR_GAME, SCR_BRIEF, SCR_MAP, SCR_STATS},
    {SCR_PS2_CONTROLS, SCR_AUDIO, SCR_DISPLAY, -1},
};
static const int8 PS2TabsStartUp[PS2_TAB_ROWS][PS2_TABS_IN_ROW] = {
    {SCR_GAME, SCR_PS2_CONTROLS, SCR_AUDIO, SCR_DISPLAY},
    {-1, -1, -1, -1},
};

static const int8 (*PS2Tabs(bool8 bMainMenu))[PS2_TABS_IN_ROW]
{
    return bMainMenu ? PS2TabsStartUp : PS2TabsInGame;
}

// a tab's text: the page's heading (the PS2's FEH_ keys)
static const char *PS2TabText(int8 Screen)
{
    switch (Screen)
    {
    case SCR_GAME:
        return "FEH_LOA";
    case SCR_BRIEF:
        return "FEH_BRI";
    case SCR_MAP:
        return "FEH_MAP";
    case SCR_STATS:
        return "FEH_STA";
    case SCR_PS2_CONTROLS:
        return "FEH_CON";
    case SCR_AUDIO:
        return "FEH_AUD";
    default:
        return "FEH_DIS";
    }
}

bool8 CMenuManager::PS2IsPage(int8 Screen)
{
    if (aScreens != aScreensPS2 || m_fieldf4)
        return false;
    const int8(*tabs)[PS2_TABS_IN_ROW] = PS2Tabs(m_MainMenu);
    for (int32 row = 0; row < PS2_TAB_ROWS; row++)
    {
        for (int32 i = 0; i < PS2_TABS_IN_ROW; i++)
        {
            if (tabs[row][i] >= 0 && tabs[row][i] == Screen)
                return true;
        }
    }
    return false;
}

// Display's pages (#5683): drawn as the Display tab's page, its tab lit, with PC's rows and their input; Escape goes
// back to the Display page (PC's input: their parent)
bool8 CMenuManager::PS2IsSubPage(int8 Screen)
{
    if (aScreens != aScreensPS2 || m_fieldf4)
        return false;
    for (uint32 i = 0; i < sizeof(PS2SubPages) / sizeof(PS2SubPages[0]); i++)
    {
        if (PS2SubPages[i] == Screen)
            return PS2IsPage(SCR_DISPLAY);
    }
    return false;
}

// the tab a screen is drawn under: its own, or for Display's pages the Display tab's
static int8 PS2TabOf(CMenuManager *pMenu, int8 Screen)
{
    return pMenu->PS2IsSubPage(Screen) ? (int8)SCR_DISPLAY : Screen;
}

void CMenuManager::PS2ResolveMainScreen()
{
    if (m_fieldf4)
        return;
    // PC's SCR_MAIN (the menu opened, or a screen gone back to it), and PC's own pause and main menus, which the PS2
    // style has none of
    if (CurrentScreen == SCR_MAIN || CurrentScreen == SCR_PAUSEMENU || CurrentScreen == SCR_MAINMENU ||
        CurrentScreen == SCR_OPTIONS)
    {
        if (!PS2IsPage(m_nPS2Page))
            m_nPS2Page = m_MainMenu ? SCR_GAME : SCR_MAP;
        CurrentScreen = m_nPS2Page;
        CurrentOption = 0;
        m_bPS2TabLevel = true;
    }
    if (PS2IsPage(CurrentScreen))
    {
        m_nPS2Page = CurrentScreen;
        InOptionsMenu = !m_bPS2TabLevel;
    }
    else
        m_bPS2TabLevel = false;
}

void CMenuManager::PS2SwitchToPage(int8 Screen, bool8 bEnter)
{
    if (Screen != CurrentScreen)
    {
        // SwitchToNewScreen's 0 is "the current row's screen", so Stats (screen 0) is gone to as the PS2's UserInput
        // does (0x23F3A4): through a page other than Audio (whose radio SwitchToNewScreen starts), then set
        SwitchToNewScreen(Screen == SCR_STATS ? (Int8)SCR_BRIEF : Screen);
        CurrentScreen = Screen;
    }
    m_nPS2Page = Screen;
    m_bPS2TabLevel = !bEnter;
    InOptionsMenu = bEnter;
    CurrentOption = aScreens[CurrentScreen].m_aEntries[0].m_nAction == MENU_SUBTITLE ? 1 : 0;
    m_field4 = STATS_SCROLL_SPEED_NORMAL;
    if (bEnter && Screen == SCR_MAP)
    {
        // the full map, after its wait (PrintMap's FEM_PWT), as the PS2's UserInput (0x23EE48)
        m_field5a = true;
        m_field5b = false;
    }
}

void CMenuManager::PS2MenuStyleSwitched()
{
    UseMenuStyleTable();
    // the row it was switched with, on the screen it's on in the other table: the Interface page's (#5683), which both
    // styles have (the PS2's draws it as its Display tab's). A screen the other style has none of (PC's Options) goes
    // to its main screen
    if (GetMenuStylePS2())
    {
        PS2ResolveMainScreen();
        if (CurrentScreen == SCR_DISPLAY)
        {
            m_bPS2TabLevel = false;
            InOptionsMenu = true;
        }
    }
    else
    {
        InOptionsMenu = true;
        m_bPS2TabLevel = false;
        if (CurrentScreen == SCR_PS2_CONTROLS)
            CurrentScreen = SCR_CONTROLLER_CONFIG_PC;
    }
    for (Int32 i = 0; i < NUM_MENU_ENTRIES; i++)
    {
        if (aScreens[CurrentScreen].m_aEntries[i].m_nAction == MENUOPT_MENU_STYLE)
            CurrentOption = i;
    }
}

// the tab under the mouse, or -1
static int32 PS2TabAt(CMenuManager *pMenu, Int32 x, Int32 y)
{
    for (int32 i = 0; i < pMenu->m_nPS2Tabs; i++)
    {
        const CRect &box = pMenu->m_aPS2TabBox[i];
        if (x >= box.left && x <= box.right && y >= box.bottom && y <= box.top)  // CRect's y: bottom, then top
            return i;
    }
    return -1;
}

bool8 CMenuManager::PS2UserInput()
{
    PS2ResolveMainScreen();
    // Display's pages (#5683) take the tabs' mouse and the pad's Start here, and PC's input for the rest
    const bool8 bSubPage = PS2IsSubPage(CurrentScreen);
    if (!PS2IsPage(CurrentScreen) && !bSubPage)
        return false;

    // Start leaves the menu from anywhere in a game (the PS2's SwitchMenuOnAndOff): PC's own test only takes it on its
    // pause menu
    if (!m_MainMenu && PadStartJustDownForMenu())
    {
        m_field32 = true;
        return true;
    }

    // the mouse, as PC's UserInput has it: shown once it moves, on PC's 640-wide layout in the 4:3 box (#5554)
    Int32 lastX = MousePosX, lastY = MousePosY;
    MousePosX = WinMousePosX;
    MousePosY = WinMousePosY;
    if (CDraw::GetWideScreenScale() > 1.0f)
        MousePosX = (Int32)((WinMousePosX - RsGlobal.screenWidth * (1.0f - 1.0f / CDraw::GetWideScreenScale()) * 0.5f) *
                            CDraw::GetWideScreenScale());
    bool8 bMouseMoved = oldMousePosX && oldMousePosY && (lastX != MousePosX || lastY != MousePosY);
    if (bMouseMoved)
        DisplayTheMouse = true;

    // the tabs take the mouse, on the tabs or in a page: one under the pointer is chosen, and a click enters it
    int32 tab = DisplayTheMouse ? PS2TabAt(this, MousePosX, MousePosY) : -1;
    if (tab >= 0 && CPad::GetPad(0)->GetLeftMouseButtonJustUp())
    {
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
        PS2SwitchToPage(m_aPS2TabScreen[tab], true);
        oldMousePosX = MousePosX;
        oldMousePosY = MousePosY;
        return true;
    }
    if (bSubPage)
    {
        MousePosX = lastX;
        MousePosY = lastY;
        return false;
    }

    if (m_bPS2TabLevel)
    {
        if (tab >= 0 && bMouseMoved && m_aPS2TabScreen[tab] != CurrentScreen)
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
            PS2SwitchToPage(m_aPS2TabScreen[tab], false);
        }
        oldMousePosX = MousePosX;
        oldMousePosY = MousePosY;

        // the tab's place, and the one the arrows go to: along its row, wrapping, or to the other row's in its column
        // (the last one there if the row is shorter), as the PS2's UserInput's (0x23EF90)
        const int8(*tabs)[PS2_TABS_IN_ROW] = PS2Tabs(m_MainMenu);
        int32 row = 0, column = 0;
        for (int32 r = 0; r < PS2_TAB_ROWS; r++)
        {
            for (int32 i = 0; i < PS2_TABS_IN_ROW; i++)
            {
                if (tabs[r][i] == CurrentScreen)
                {
                    row = r;
                    column = i;
                }
            }
        }
        int32 rowLength[PS2_TAB_ROWS];
        for (int32 r = 0; r < PS2_TAB_ROWS; r++)
        {
            rowLength[r] = 0;
            while (rowLength[r] < PS2_TABS_IN_ROW && tabs[r][rowLength[r]] >= 0)
                rowLength[r]++;
        }
        int32 newRow = row, newColumn = column;
        if (CheckFrontEndLeftInput())
            newColumn = (column + rowLength[row] - 1) % rowLength[row];
        else if (CheckFrontEndRightInput())
            newColumn = (column + 1) % rowLength[row];
        else if ((CheckFrontEndUpInput() || CheckFrontEndDownInput()) && rowLength[1 - row] > 0)
        {
            newRow = 1 - row;
            newColumn = column < rowLength[newRow] ? column : rowLength[newRow] - 1;
        }
        if (newRow != row || newColumn != column)
        {
            DisplayTheMouse = false;
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_HIGHLIGHT, 0.0f, 1.0f);
            PS2SwitchToPage(tabs[newRow][newColumn], false);
            return true;
        }

        // Cross (the pad's A), Return or a click in the page enters it, as the PS2's: the map when its blips may be
        // shown, the brief when it has more than a page, any other page
        if ((CPad::GetPad(0)->GetReturnJustDown() && m_field30 < 0) || CPad::GetPad(0)->ButtonCrossJustDown() ||
            (DisplayTheMouse && CPad::GetPad(0)->GetLeftMouseButtonJustUp()))
        {
            bool8 bEnter = true;
            if (CurrentScreen == SCR_MAP)
                bEnter = !CTheScripts::HideAllFrontEndMapBlips && !CTheScripts::bPlayerIsOffTheMap;
            else if (CurrentScreen == SCR_BRIEF)
                bEnter = (BriefDisplay < BRIEF_DISPLAY_MAX && CMessages::PreviousBriefs[BriefDisplay + 1].pMessage) ||
                         BriefDisplay > NUM_BRIEFS_SHOWN - 1;
            if (bEnter)
            {
                DisplayTheMouse = false;
                AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_SELECT, 0.0f, 1.0f);
                PS2SwitchToPage(CurrentScreen, true);
            }
            return true;
        }

        // Escape or Triangle (the pad's Y) on the tabs leaves the menu in a game, as the PS2's Start and PC's Escape
        // on its pause menu; at start-up there's nothing to go back to
        if ((CPad::GetPad(0)->GetEscapeJustDown() || CPad::GetPad(0)->ButtonTriangleJustDown()) && !m_MainMenu)
            m_field32 = true;
        return true;
    }

    // in a page: Escape or Triangle goes back to the tabs, closing the map's blip menu if it's open (the PS2's)
    if (CPad::GetPad(0)->GetEscapeJustDown() || CPad::GetPad(0)->ButtonTriangleJustDown())
    {
        if (AudioEngine.IsRadioRetuneInProgress())
        {
            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_ERROR, 0.0f, 1.0f);
            return true;
        }
        if (m_field30 >= 0)
        {
            CMenuSystem::SwitchOffMenu(m_field30);
            m_field30 = MENU_NONE;
        }
        AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_BACK, 0.0f, 1.0f);
        DisplayTheMouse = false;
        PS2SwitchToPage(CurrentScreen, false);
        return true;
    }
    MousePosX = lastX;
    MousePosY = lastY;
    return false;
}

// The PS2's RenderHeadingOptionsMenu (0x2420F0: still assembly in gtasa-ps2-matching, decompiled from it for this),
// on PC's stretched layout: the tabs in two rows centred across the screen at 383 and 403, each row's headings 20
// apart, in the heading font at 0.5 x 0.9 with an edge of 2; the page's in white (225), the others in orange
// (144, 98, 16). The PS2 leaves them out on the full map (and its gallery's), and its Screen Position row's white
// frame round the screen isn't taken. A row's tabs are kept for the mouse (m_aPS2TabBox)
void CMenuManager::RenderHeadingOptionsMenu(bool8)
{
    m_nPS2Tabs = 0;
    if (CurrentScreen == SCR_MAP && InOptionsMenu)
        return;

    CFont::SetFontStyle(FO_FONT_STYLE_HEADING);
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetScaleLang(StretchX(0.5f), StretchY(0.9f));
    CFont::SetOrientation(FO_LEFT);

    const int8(*tabs)[PS2_TABS_IN_ROW] = PS2Tabs(m_MainMenu);
    for (int32 row = 0; row < PS2_TAB_ROWS; row++)
    {
        float width = 0.0f;
        int32 count = 0;
        for (int32 i = 0; i < PS2_TABS_IN_ROW && tabs[row][i] >= 0; i++, count++)
            width += CFont::GetStringWidth(TheText.Get(PS2TabText(tabs[row][i])), false, false);
        if (count == 0)
            continue;
        width += StretchX(20.0f) * (count - 1);

        float x = (RsGlobal.screenWidth - width) / 2.0f;
        float y = StretchY(row == 0 ? 383.0f : 403.0f);
        for (int32 i = 0; i < count; i++)
        {
            char *pText = TheText.Get(PS2TabText(tabs[row][i]));
            float w = CFont::GetStringWidth(pText, false, false);
            if (tabs[row][i] == PS2TabOf(this, CurrentScreen))
                CFont::SetColor(CRGBA(225, 225, 225, 255));
            else
                CFont::SetColor(CRGBA(144, 98, 16, 255));
            CFont::PrintString(x, y, pText);
            m_aPS2TabScreen[m_nPS2Tabs] = tabs[row][i];
            m_aPS2TabBox[m_nPS2Tabs] = CRect(x, y, x + w, y + StretchY(18.0f));
            m_nPS2Tabs++;
            x += w + StretchX(20.0f);
        }
    }
    CFont::SetEdge(0);
}

// The PS2's button tokens in its menu texts (FE_HLP*, the Controller page's), each the PC pad button the menus read
// for that PS2 button: ControllerConfig.cpp's UpdateJoyInConfigMenus_ButtonDown makes JOY2 CPad's Cross (the menus'
// Select), JOY1 Circle, JOY3 Square, JOY4 Triangle (Back), JOY5/6 L2/R2, JOY7/8 L1/R1, JOY10/11 L3/R3 and JOY13-16 the
// d-pad. A token is put as the glyph of the pad's own button for that JOY (CPadGlyphs::GetJoyButtonToken, #5645's,
// through PortPadButtonOf, so it's the button the pad really has there, in its family's art), with no pad the
// glyph a game controller has there. With the keyboard and mouse, text only: PC's key names for Select and Back, the
// arrow keys' names for the d-pad, and nothing for the rest (no key does them); no sprite at all, neither PC's PS2
// symbols nor its pcbtns.txd arrows
static const struct
{
    char Token;  // lower case
    Int32 JoyButton;
    Int32 Glyph;  // a game controller's button there, when no pad says
    const char *pKeyName;  // with the keyboard, or NULL
} PS2Buttons[] = {
    {'x', JOYBUTTON_TWO, PAD_GLYPH_FACE_A, "ENTER"},
    {'o', JOYBUTTON_ONE, PAD_GLYPH_FACE_B, NULL},
    {'q', JOYBUTTON_THREE, PAD_GLYPH_FACE_X, NULL},
    {'t', JOYBUTTON_FOUR, PAD_GLYPH_FACE_Y, "ESC"},
    {'m', JOYBUTTON_FIVE, PAD_GLYPH_LTRIGGER, NULL},
    {'v', JOYBUTTON_SIX, PAD_GLYPH_RTRIGGER, NULL},
    {'k', JOYBUTTON_SEVEN, PAD_GLYPH_LSHOULDER, NULL},
    {'j', JOYBUTTON_EIGHT, PAD_GLYPH_RSHOULDER, NULL},
    {'a', JOYBUTTON_TEN, PAD_GLYPH_LSTICK_PRESS, NULL},
    {'c', JOYBUTTON_ELEVEN, PAD_GLYPH_RSTICK_PRESS, NULL},
    {'u', JOYBUTTON_THIRTEEN, PAD_GLYPH_DPAD_UP, NULL},
    {'>', JOYBUTTON_FOURTEEN, PAD_GLYPH_DPAD_RIGHT, NULL},
    {'d', JOYBUTTON_FIFTHTEEN, PAD_GLYPH_DPAD_DOWN, NULL},
    {'<', JOYBUTTON_SIXTEEN, PAD_GLYPH_DPAD_LEFT, NULL},
};

// the glyph token for a PS2 button on the pad in use, false when the glyphs aren't loaded
static bool PS2ButtonToken(Int32 Button, char *pToken)
{
    if (CPadGlyphs::GetJoyButtonToken(PS2Buttons[Button].JoyButton, pToken))
        return true;
    if (CPadGlyphs::GlyphOfToken(PAD_GLYPH_TOKEN_FIRST + PS2Buttons[Button].Glyph) < 0)
        return false;
    CPadGlyphs::GetGlyphToken(PS2Buttons[Button].Glyph, pToken);
    return true;
}

// PC's Spanish, French and Italian texts name the PS2's buttons by PC actions instead of the PS2's tokens: their FE_HLP*
// have ~k~~PED_SPRINT~ for Cross, ~k~~VEHICLE_ENTER_EXIT~ for Triangle, ~k~~GROUP_CONTROL_FWD~/_BWD~ for the d-pad's up
// and down, ~k~~CONVERSATION_NO~/_YES~ for left and right, and the Controller page's ~k~~VEHICLE_HORN~ for L3, where the
// English and German ones have ~x~, ~t~, ~u~, ~d~, ~<~, ~>~ and ~A~. CFont doesn't put a menu text's key tokens (the
// help box's code does, CMessages::InsertPlayerControlKeysInString), so it drew ~k~ as PC's L1 symbol, a white square
// with no art, and took ~PED_SPRINT~ and ~GROUP_...~ for colour tokens (purple, green): the user's Spanish game,
// 2026-12-14. They're put back as the PS2's tokens here, which the menu then puts for the device in use, as English's
static const struct
{
    const char *pAction;
    char Token;
} PS2ActionTokens[] = {
    {"PED_SPRINT", 'x'},        {"VEHICLE_ENTER_EXIT", 't'}, {"GROUP_CONTROL_FWD", 'u'}, {"GROUP_CONTROL_BWD", 'd'},
    {"CONVERSATION_NO", '<'},   {"CONVERSATION_YES", '>'},   {"VEHICLE_HORN", 'a'},
};

static const char *NormalisePS2Tokens(const char *pText)
{
    static char buffer[256];
    Int32 out = 0;
    for (Int32 i = 0; pText[i] != '\0' && out < (Int32)sizeof(buffer) - 4; i++)
    {
        if (pText[i] == '~' && (pText[i + 1] == 'k' || pText[i + 1] == 'K') && pText[i + 2] == '~' && pText[i + 3] == '~')
        {
            const char *pName = &pText[i + 4];
            const char *pEnd = strchr(pName, '~');
            char token = 0;
            for (Int32 a = 0; pEnd && a < (Int32)(sizeof(PS2ActionTokens) / sizeof(PS2ActionTokens[0])); a++)
            {
                if ((size_t)(pEnd - pName) == strlen(PS2ActionTokens[a].pAction) &&
                    !strncmp(pName, PS2ActionTokens[a].pAction, pEnd - pName))
                    token = PS2ActionTokens[a].Token;
            }
            if (token)
            {
                buffer[out++] = '~';
                buffer[out++] = token;
                buffer[out++] = '~';
                i = (Int32)(pEnd - pText);
                continue;
            }
        }
        buffer[out++] = pText[i];
    }
    buffer[out] = '\0';
    return buffer;
}

// A menu text with its PS2 button tokens put for the device in use (above): the pad's glyphs when a pad was used
// last, or always with bPad (the Controller page, which is the pad's). PC's key tokens (~k~~ACTION~) are kept for
// CFont, and any other token too
static char *PS2HelperString(const char *pKey, bool bPad = false)
{
    static char buffer[512];  // room for the key names InsertPlayerControlKeysInString puts
    static bool logged[128];
    const char *pText = NormalisePS2Tokens(TheText.Get(pKey));
    const bool pad = bPad || CPadGlyphs::PadPromptsActive();
    Int32 out = 0;
    for (Int32 i = 0; pText[i] != '\0' && out < (Int32)sizeof(buffer) - 8; i++)
    {
        // PC's key token, ~k~~ACTION~ (an action's name, more than a character: ~k~~j~ would be L1 then R1)
        const bool keyToken = (pText[i + 1] == 'k' || pText[i + 1] == 'K') && pText[i + 2] == '~' &&
                              pText[i + 3] == '~' && pText[i + 4] != '\0' && pText[i + 4] != '~' &&
                              pText[i + 5] != '\0' && pText[i + 5] != '~';
        if (pText[i] == '~' && pText[i + 1] != '\0' && pText[i + 2] == '~' && !keyToken)
        {
            const char token = (char)tolower((unsigned char)pText[i + 1]);
            Int32 button = -1;
            for (Int32 b = 0; b < (Int32)(sizeof(PS2Buttons) / sizeof(PS2Buttons[0])); b++)
            {
                if (PS2Buttons[b].Token == token)
                    button = b;
            }
            // a run of d-pad tokens (~u~~d~, ~<~~>~, all four) with a pad: one glyph with those arms lit, where a glyph
            // an arm would read as two or four alike crosses (the user, 2026-12-14: the prompts "don't show the right
            // button")
            if (button >= 0 && strchr("ud<>", token))
            {
                bool8 up = false, down = false, left = false, right = false;
                Int32 j = i;
                while (pText[j] == '~' && pText[j + 1] != '\0' && strchr("uUdD<>", pText[j + 1]) && pText[j + 2] == '~')
                {
                    const char arm = (char)tolower((unsigned char)pText[j + 1]);
                    up |= arm == 'u';
                    down |= arm == 'd';
                    left |= arm == '<';
                    right |= arm == '>';
                    j += 3;
                }
                Int32 glyph = up && down && left && right ? PAD_GLYPH_DPAD_ALL
                              : up && down && !left && !right ? PAD_GLYPH_DPAD_UPDOWN
                              : left && right && !up && !down ? PAD_GLYPH_DPAD_LEFTRIGHT
                                                              : -1;
                if (pad && glyph >= 0 && CPadGlyphs::GlyphOfToken(PAD_GLYPH_TOKEN_FIRST + glyph) >= 0)
                {
                    CPadGlyphs::GetGlyphToken(glyph, &buffer[out]);
                    out += 3;
                    i = j - 1;
                    continue;
                }
                if (!pad)
                {
                    // the keyboard: the arrow keys' names, text only (the user, 2026-12-14: no button art at all with
                    // the keyboard; PC's arrow sprites showed as white squares there)
                    const char *pName = up && down && left && right ? "ARROWS"
                                        : up && down && !left && !right ? "UP/DOWN"
                                        : left && right && !up && !down ? "LEFT/RIGHT"
                                        : up ? "UP" : down ? "DOWN" : left ? "LEFT" : "RIGHT";
                    for (Int32 c = 0; pName[c] != '\0' && out < (Int32)sizeof(buffer) - 8; c++)
                        buffer[out++] = pName[c];
                    i = j - 1;
                    continue;
                }
            }
            if (button >= 0)
            {
                i += 2;
                if (pad && PS2ButtonToken(button, &buffer[out]))
                {
                    out += 3;
                    continue;
                }
                if (PS2Buttons[button].pKeyName)
                {
                    for (Int32 c = 0; PS2Buttons[button].pKeyName[c] != '\0' && out < (Int32)sizeof(buffer) - 8; c++)
                        buffer[out++] = PS2Buttons[button].pKeyName[c];
                }
                else if (pad && !logged[(unsigned char)token & 127])
                {
                    logged[(unsigned char)token & 127] = true;
                    fprintf(stderr, "ps2 menu: no glyph for the button token ~%c~ in %s: left out\n", pText[i - 1], pKey);
                }
                continue;
            }
        }
        if (keyToken && pText[i] == '~')
        {
            // ~k~~ACTION~ as it is
            Int32 end = i + 4;
            while (pText[end] != '\0' && pText[end] != '~')
                end++;
            while (i <= end && pText[i] != '\0' && out < (Int32)sizeof(buffer) - 8)
                buffer[out++] = pText[i++];
            i--;
            continue;
        }
        buffer[out++] = pText[i];
    }
    buffer[out] = '\0';
    // any other key token (a text's own ~k~~ACTION~), as the help box puts it: the action's key, or the pad's glyph
    CMessages::InsertPlayerControlKeysInString(buffer);
    // $GTASA_PS2_MENU_TRACE: each prompt as it's made, when it changes, with its mode and the bytes past ASCII
    static const bool trace = getenv("GTASA_PS2_MENU_TRACE") != NULL;
    if (trace)
    {
        static char last[16][512];
        const Int32 slot = (Int32)(((uintptr_t)pKey >> 3) % 16);
        if (strcmp(last[slot], buffer) != 0)
        {
            strcpy(last[slot], buffer);
            fprintf(stderr, "ps2 menu trace: %s pad=%d \"", pKey, (int)pad);
            for (Int32 c = 0; buffer[c] != '\0'; c++)
            {
                if ((unsigned char)buffer[c] >= 0x80 || (unsigned char)buffer[c] < 0x20)
                    fprintf(stderr, "<%02x>", (unsigned char)buffer[c]);
                else
                    fputc(buffer[c], stderr);
            }
            fprintf(stderr, "\"\n");
        }
    }
    return buffer;
}

// A helper text ending at X: PC's CFont measures its PS2 symbols (the d-pad's arrows) as nothing, so its right
// justification would run them past X; here each is counted as wide as PrintChar draws it
static void PrintHelperRight(float x, float y, char *pText, float scaleY)
{
    Int32 symbols = 0;
    for (Int32 i = 0; pText[i] != '\0'; i++)
    {
        if (pText[i] == '~' && pText[i + 1] != '\0' && pText[i + 2] == '~' && strchr("uUdD<>", pText[i + 1]))
            symbols++;
    }
    float width = CFont::GetStringWidth(pText, true, false) + symbols * scaleY * 17.0f;  // font.cpp's sprite width
    CFont::SetOrientation(FO_LEFT);
    CFont::PrintString(x - width, y, pText);
}

// A helper text in the room beside the tabs (MAXWIDTH): narrowed to fit where it's longer, as Spanish's "ENTER
// SELECCIONAR" or Italian's "ENTER SELECT SELEZIONA" ran under the start-up tabs. RIGHT: it ends at X
static void PrintHelperFitted(float x, float y, char *pText, float maxWidth, bool right, float scaleX, float scaleY)
{
    float width = CFont::GetStringWidth(pText, true, false);
    if (maxWidth > 0.0f && width > maxWidth)
        CFont::SetScaleLang(scaleX * maxWidth / width, scaleY);
    if (right)
        PrintHelperRight(x, y, pText, scaleY);
    else
        CFont::PrintString(x, y, pText);
    CFont::SetScaleLang(scaleX, scaleY);
}

// The PS2's DisplayHelperTextPS2 (0x241290), on a page: what Cross, Triangle and the arrows do, small at the screen's
// bottom corners. Its gallery's and memory card's lines aren't taken; on the full map PC's own (FEH_MPH, PrintMap) is
// shown instead, as the map takes PC's keys and mouse
void CMenuManager::PS2DisplayHelperText()
{
    if (CurrentScreen == SCR_MAP && InOptionsMenu)
        return;

    CFont::SetFontStyle(FO_FONT_STYLE_SPACEAGE);
    CFont::SetScaleLang(StretchX(0.35f), StretchY(0.9f));
    CFont::SetEdge(1);
    CFont::SetWrapx(RsGlobal.screenWidth);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_GREY));
    CFont::SetOrientation(FO_LEFT);

    const float left = StretchX(40.0f), right = StretchX(600.0f);
    const float top = StretchY(378.0f), middle = StretchY(393.0f);
    const UInt8 action = aScreens[CurrentScreen].m_aEntries[CurrentOption].m_nAction;
    const bool8 bSlider = action == MENUOPT_SLIDER_BRIGHTNESS || action == MENUOPT_SLIDER_LOD;
    // the room each side of the tabs (RenderHeadingOptionsMenu's boxes, drawn first this frame)
    float tabsLeft = right, tabsRight = left;
    for (Int32 t = 0; t < m_nPS2Tabs; t++)
    {
        if (m_aPS2TabBox[t].left < tabsLeft)
            tabsLeft = m_aPS2TabBox[t].left;
        if (m_aPS2TabBox[t].right > tabsRight)
            tabsRight = m_aPS2TabBox[t].right;
    }
    const float roomLeft = tabsLeft - StretchX(8.0f) - left, roomRight = right - tabsRight - StretchX(8.0f);
    const float sx = StretchX(0.35f), sy = StretchY(0.9f);

    switch (CurrentScreen)
    {
    case SCR_MAP:
        if (!CTheScripts::HideAllFrontEndMapBlips && !CTheScripts::bPlayerIsOffTheMap)
            PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    case SCR_BRIEF:
        if (!InOptionsMenu && ((BriefDisplay < BRIEF_DISPLAY_MAX && CMessages::PreviousBriefs[BriefDisplay + 1].pMessage) ||
                               BriefDisplay > NUM_BRIEFS_SHOWN - 1))
            PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    case SCR_STATS:
        if (!InOptionsMenu)
            PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    case SCR_AUDIO:
        if (!InOptionsMenu || (action != MENUOPT_SLIDER_MUSICVOLUME && action != MENUOPT_SLIDER_SFXVOLUME))
            PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    case SCR_DISPLAY:
        if (!InOptionsMenu || action != MENUOPT_SLIDER_BRIGHTNESS)
            PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    default:
        // Display's pages (#5683): as the Display page, with Draw Distance's slider too
        if (PS2IsSubPage(CurrentScreen) && bSlider)
            break;
        PrintHelperFitted(left, top, PS2HelperString("FE_HLPH"), roomLeft, false, sx, sy);
        break;
    }

    // Back: in a page, and on the tabs in a game (it leaves the menu)
    if ((InOptionsMenu || !m_MainMenu) && !AudioEngine.IsRadioRetuneInProgress())
        PrintHelperFitted(left, middle, PS2HelperString("FE_HLPE"), roomLeft, false, sx, sy);

    // and on Display's pages (#5683); not on the Display page, whose rows lead to them
    if (InOptionsMenu && (CurrentScreen == SCR_PS2_CONTROLS || CurrentScreen == SCR_AUDIO || PS2IsSubPage(CurrentScreen)))
        PrintHelperFitted(right, middle, PS2HelperString("FE_HLPD"), roomRight, true, sx, sy);
    if (CurrentScreen == SCR_STATS && InOptionsMenu)
        PrintHelperFitted(right, middle, PS2HelperString("FE_HLPF"), roomRight, true, sx, sy);
    if (InOptionsMenu)
    {
        if (GetNumberOfMenuOptions() > 1)
            PrintHelperFitted(right, top, PS2HelperString("FE_HLPI"), roomRight, true, sx, sy);
    }
    else
        PrintHelperFitted(right, top, PS2HelperString("FE_HLPG"), roomRight, true, sx, sy);
}

// The PS2's PrintController (0x2400B0): what the pad's buttons do, on foot or in a vehicle (the page's first row),
// round a picture of the pad, paging every 2 s through the buttons with more than one use. The picture
// (CONTROLLER_PS2) is the PS2's only, so here it's the project's own drawing of the pad in use (models/padbtns.txd's
// diagrams, tools/pad-glyphs.py). The texts are the player's PC bindings (below), in the PS2's places
void CMenuManager::PS2PrintController()
{
    static uint8 ControllerPage;
    static UInt32 LastPageTime = CTimer::m_snTimeInMillisecondsPauseMode;

    // each text's place (the PS2's) and its button
    static const struct
    {
        float x, y;
        Int32 glyph;
    } Texts[19] = {
        {182.0f, 193.0f, PAD_GLYPH_LTRIGGER},     {182.0f, 204.0f, PAD_GLYPH_LSHOULDER},
        {182.0f, 288.0f, PAD_GLYPH_LSTICK},       {182.0f, 300.0f, PAD_GLYPH_LSTICK_PRESS},
        {182.0f, 228.0f, PAD_GLYPH_DPAD_RIGHT},   {182.0f, 244.0f, PAD_GLYPH_DPAD_UP},
        {182.0f, 259.0f, PAD_GLYPH_DPAD_LEFT},    {182.0f, 274.0f, PAD_GLYPH_DPAD_DOWN},
        {182.0f, 319.0f, PAD_GLYPH_BACK},         {458.0f, 193.0f, PAD_GLYPH_RTRIGGER},
        {458.0f, 204.0f, PAD_GLYPH_RSHOULDER},    {458.0f, 288.0f, PAD_GLYPH_RSTICK},
        {458.0f, 300.0f, PAD_GLYPH_RSTICK_PRESS}, {458.0f, 228.0f, PAD_GLYPH_FACE_X},
        {458.0f, 244.0f, PAD_GLYPH_FACE_Y},       {458.0f, 259.0f, PAD_GLYPH_FACE_B},
        {458.0f, 274.0f, PAD_GLYPH_FACE_A},       {458.0f, 319.0f, PAD_GLYPH_START},
        {320.0f, 187.0f, -1},
    };
    // the PS2's texts: each button's, up to four pages
    static const char *const OnFoot[19][4] = {
        {"FEC_CWL", "FEC_ZSO", "FEC_CWL", "FEC_ZSO"}, {"FEC_LOF", "FEC_VST", "FEC_FWT", "FEC_ANP"},
        {"FEC_MOV", "FEC_STR", "FEC_MOV", "FEC_STR"}, {"FEC_CR3", "FEC_DK3", "FEC_CR3", "FEC_DK3"},
        {"FEC_TKP"},                                  {"FEC_GAM"},
        {"FEC_TKN"},                                  {"FEC_GPM"},
        {"FEC_CAM"},                                  {"FEC_CWR", "FEC_ZSI", "FEC_CWR", "FEC_ZSI"},
        {"FEC_TAR"},                                  {"FEC_MCA", "FEC_MSC", "FEC_MCA", "FEC_MSC"},
        {"FEC_LB4"},                                  {"FEC_JUM", "FEC_CLB", "FEC_JUM", "FEC_CLB"},
        {"FEC_ENV", "FEC_PKU", "FEC_USE", "FEC_PKU"}, {"FEC_ATT", "FEC_FWE", "FEC_DUW", "FEC_FWE"},
        {"FEC_RUN", "FEC_RN2", "FEC_SWF", "FEC_RN2"}, {"FEC_PAU"},
        {NULL},
    };
    static const char *const InVehicle[19][4] = {
        {"FEC_LL", "FEC_RL"}, {"FEC_CAW"}, {"FEC_VES"}, {"FEC_HO3", "FEC_HOV"}, {"FEC_TSK"},
        {"FEC_RSC"},          {"FEC_NA"},  {"FEC_RSP"}, {"FEC_CAM"},             {"FEC_LR", "FEC_RR"},
        {"FEC_HAB"},          {"FEC_TUC", "FEC_MCA"}, {"FEC_SM3", "FEC_GER"}, {"FEC_BRA", "FEC_REV", "FEC_HCD"},
        {"FEC_EXV"},          {"FEC_CAW", "FEC_ALW"}, {"FEC_ACC", "FEC_HCA", "FEC_THR"}, {"FEC_PAU"},
        {"FEC_LBA"},
    };

    if (CTimer::m_snTimeInMillisecondsPauseMode - LastPageTime > 2000)
    {
        ControllerPage++;
        if (ControllerPage >= 24)  // every count of a button's actions (1-4, 6, 8) pages evenly
            ControllerPage = 0;
        LastPageTime = CTimer::m_snTimeInMillisecondsPauseMode;
    }

    CFont::SetWrapx(StretchX(630.0f));
    CFont::SetRightJustifyWrap(StretchX(10.0f));
    CFont::SetFontStyle(FO_FONT_STYLE_STANDARD);
    CFont::SetScaleLang(StretchX(0.4f), StretchY(0.7f));
    CFont::SetColor(HudColour.GetRGBA(HUD_COLOUR_GREY));
    CFont::SetDropShadowPosition(0);
    CFont::SetEdge(0);

    // the picture: the project's own pad (tools/pad-glyphs.py's diagrams, the user's choice, 2026-12-14) in the PS2's
    // picture's box, its callouts level with the texts. Without it (an older padbtns.txd), a glyph by each text
    const bool8 bDiagram = CPadGlyphs::DrawDiagram(
        CRect(StretchX(192.0f), StretchY(150.0f), StretchX(448.0f), StretchY(406.0f)), 255);

    // Each button's text is what the player's bindings do with it (the user's choice, 2026-12-14): the actions of
    // Controller Setup's list (on foot or in a vehicle, the page's first row) bound to the pad's button there
    // (CControllerConfigManager's JOY_STICK bindings), paging through them every 2 s as the PS2 paged its texts. The
    // sticks aren't bindable on PC, so theirs are the PS2's (moving, the camera); Start, with nothing bound, is the
    // menu (FEC_PAU)
    const char *const(*texts)[4] = m_DisplayControllerOnFoot ? OnFoot : InVehicle;
    Int32 numActions;
    const int *pActions = GetRedefineActions(m_DisplayControllerOnFoot, &numActions);
    const float scaleY = StretchY(0.7f);
    const float glyphWidth = CPadGlyphs::Width(scaleY);
    for (Int32 i = 0; i < 18; i++)
    {
        const char *pKey = NULL;
        if (Texts[i].glyph == PAD_GLYPH_LSTICK || Texts[i].glyph == PAD_GLYPH_RSTICK)
        {
            uint8 page = ControllerPage % 4;
            pKey = texts[i][page] ? texts[i][page] : texts[i][0];
        }
        else
        {
            const Int32 joy = CPadGlyphs::JoyButtonOfGlyph(Texts[i].glyph);
            const char *pBound[8];
            Int32 numBound = 0;
            // each row's binding is its action's (GetControllerActionOfRow: Controller Setup's rows aren't actions;
            // reading them as actions showed other actions' buttons, the user, 2026-12-14)
            for (Int32 a = 0; a < numActions && numBound < 8 && joy != NO_JOYBUTTONS; a++)
            {
                const Int32 action = GetControllerActionOfRow(pActions[a], m_DisplayControllerOnFoot);
                if (action >= 0 &&
                    ControlsManager.ConfigurationForAction[action][JOY_STICK].m_uiActionInitiator == (UInt32)joy &&
                    GetControllerActionTextKey(pActions[a], m_DisplayControllerOnFoot))
                    pBound[numBound++] = GetControllerActionTextKey(pActions[a], m_DisplayControllerOnFoot);
            }
            if (numBound)
            {
                // every action on the button at once, " / " between them (paging hid all but one at a time), the
                // line narrowed to the room beside the picture
                static char line[512];
                line[0] = '\0';
                for (Int32 b = 0; b < numBound; b++)
                {
                    if (b)
                        strncat(line, " / ", sizeof(line) - strlen(line) - 1);
                    strncat(line, PS2HelperString(pBound[b], true), sizeof(line) - strlen(line) - 1);
                }
                float x = StretchX(Texts[i].x), y = StretchY(Texts[i].y);
                const float room = StretchX(i < 9 ? Texts[i].x - 8.0f : 632.0f - Texts[i].x);
                const float width = CFont::GetStringWidth(line, true, false);
                if (width > room)
                    CFont::SetScaleLang(StretchX(0.4f) * room / width, StretchY(0.7f));
                CFont::SetOrientation(i < 9 ? FO_RIGHT : FO_LEFT);
                CFont::PrintString(x, y, line);
                CFont::SetScaleLang(StretchX(0.4f), StretchY(0.7f));
                continue;
            }
            if (Texts[i].glyph == PAD_GLYPH_START)
                pKey = "FEC_PAU";
        }
        float x = StretchX(Texts[i].x), y = StretchY(Texts[i].y);
        if (pKey)
        {
            CFont::SetOrientation(i < 9 ? FO_RIGHT : FO_LEFT);
            CFont::PrintString(x, y, PS2HelperString(pKey, true));
        }
        if (Texts[i].glyph >= 0 && !bDiagram)
        {
            float gx = i < 9 ? x + StretchX(6.0f) : x - StretchX(6.0f) - glyphWidth;
            CPadGlyphs::Draw(Texts[i].glyph, CRect(gx, y + scaleY * 2.0f, gx + glyphWidth, y + scaleY * 19.0f), 255);
        }
    }
    CFont::SetOrientation(FO_LEFT);
    CFont::SetWrapx(RsGlobal.screenWidth - StretchX(10.0f));
    CFont::SetRightJustifyWrap(StretchX(10.0f));
}

// A page, the PS2's DrawBackground (0x233ED0): black, the page's picture in its box at the top right (Audio's in the
// middle), the map, the page's rows (PC's DrawStandardMenus, with the PS2's title), the controller's texts, the tabs
// and the helper text
bool8 CMenuManager::PS2DrawPage()
{
    // Display's pages (#5683) too, as the Display tab's page: its background and tabs, with the page's own rows
    const bool8 bSubPage = PS2IsSubPage(CurrentScreen);
    if (aScreens != aScreensPS2 || (!PS2IsPage(CurrentScreen) && !bSubPage))
        return false;

    InOptionsMenu = bSubPage || !m_bPS2TabLevel;

    const float width = RsGlobal.screenWidth;
    uint8 background = 0;
    CRect box;
    switch (PS2TabOf(this, CurrentScreen))
    {
    case SCR_BRIEF:
        background = SPRITEI_MENU_BACKGROUND2;
        box = CRect(width - StretchX(325.0f), 0.0f, width, StretchY(325.0f));
        break;
    case SCR_GAME:
        background = SPRITEI_MENU_BACKGROUND3;
        box = CRect(width - StretchX(309.0f), 0.0f, width, StretchY(309.0f));
        break;
    case SCR_STATS:
        background = SPRITEI_MENU_BACKGROUND4;
        box = CRect(width - StretchX(256.0f), 0.0f, width, StretchY(256.0f));
        break;
    case SCR_AUDIO:
        background = SPRITEI_MENU_BACKGROUND5;
        box = CRect(width / 2 - StretchX(128.0f), 0.0f, width / 2 + StretchX(128.0f), StretchY(256.0f));
        break;
    case SCR_PS2_CONTROLS:
        background = SPRITEI_MENU_BACKGROUND6;
        box = CRect(width - StretchX(256.0f), 0.0f, width, StretchY(256.0f));
        break;
    case SCR_DISPLAY:
        // the PS2's is a strip, 408 x 128 (its back7 is 256 x 128); PC's back7 is square, so it's PC's square, the
        // size PC draws it
        background = SPRITEI_MENU_BACKGROUND7;
        box = CRect(width - StretchX(256.0f), 0.0f, width, StretchY(256.0f));
        break;
    }

    CSprite2d::DrawRect(CRect(-5.0f, -5.0f, width + 5, RsGlobal.screenHeight + 5), CRGBA(0, 0, 0, 255));
    if (background)
        FrontEndSprites[background].Draw(box, CRGBA(255, 255, 255, 255));

    if (CurrentScreen == SCR_MAP)
    {
        // PrintMap moves the map: the menu keeps where it was. It also leaves InOptionsMenu set, for PC's menu
        float OldMapScale = NEW_MAP_SCALE;
        float OldMapOffsetX = MAP_OFFSET_X;
        float OldMapOffsetY = MAP_OFFSET_Y;
        PrintMap();
        NEW_MAP_SCALE = OldMapScale;
        MAP_OFFSET_X = OldMapOffsetX;
        MAP_OFFSET_Y = OldMapOffsetY;
        InOptionsMenu = !m_bPS2TabLevel;
    }

    DrawStandardMenus(true);
    if (CurrentScreen == SCR_PS2_CONTROLS)
        PS2PrintController();
    RenderHeadingOptionsMenu(true);
    PS2DisplayHelperText();
    return true;
}
