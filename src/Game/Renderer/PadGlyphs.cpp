// The pads' own button glyphs in the prompts (#5634): PadGlyphs.h says what and why. Not PC's code.
#include "PadGlyphs.h"

#include <rwcore.h>
#include <stdio.h>
#include <stdlib.h>

#include "sprite2d.h"
#include "../Core/Pad.h"
#include "../Maths/Rect.h"
#include "../RwStuff/TxdStore.h"
#include "../win/win.h"
#include "../../../port/linux/platform/pads.h"

namespace
{
// each family's texture in models/padbtns.txd (tools/pad-glyphs.py's FAMILIES), by PortPadFamily
const char *const familyTextures[PORT_PAD_FAMILIES] = {
    NULL, "generic", "xbox360", "xboxone", "ps3", "ps4", "ps5", "switch", "joycon",
};
const int TEXTURE_COLUMNS = 8;  // a family's texture: 8 x 4 cells of 64 x 64 pixels, 512 x 256
const int TEXTURE_ROWS = 4;

CSprite2d familySprites[PORT_PAD_FAMILIES];
bool loaded;

// the controller diagrams (#5680, tools/pad-glyphs.py's DIAGRAMS): one per kind of pad, by family
enum
{
    DIAGRAM_PLAYSTATION,
    DIAGRAM_XBOX,
    DIAGRAM_SWITCH,
    DIAGRAM_GENERIC,
    NUM_DIAGRAMS
};
const char *const diagramTextures[NUM_DIAGRAMS] = {"diag_playstation", "diag_xbox", "diag_switch", "diag_generic"};
CSprite2d diagramSprites[NUM_DIAGRAMS];
Int32 txdSlot = -1;

bool padPrompts;                            // a pad was used last, not the keyboard or mouse
Int32 lastFamily = PORT_PAD_FAMILY_NONE;    // the family of the pad last used

// the family the glyphs are drawn from: the pad last used, else the first pad's, else the generic set
Int32 DrawFamily()
{
    if (lastFamily != PORT_PAD_FAMILY_NONE)
        return lastFamily;
    Int32 family = PortPadFamily(0);
    return family != PORT_PAD_FAMILY_NONE ? family : PORT_PAD_FAMILY_GENERIC;
}

void MakeToken(Int32 Glyph, char *pToken)
{
    pToken[0] = '~';
    pToken[1] = (char)(PAD_GLYPH_TOKEN_FIRST + Glyph);
    pToken[2] = '~';
    pToken[3] = 0;
}

// the glyph of the first pad's joypad button (1 to 16), or -1
Int32 GlyphOfJoyButton(Int32 JoyButton)
{
    if (JoyButton == NO_JOYBUTTONS)
        return -1;
    // PortPadButton's first 16 are the glyphs' first 16, in the same order
    Int32 button = PortPadButtonOf(0, JoyButton - 1);
    return button == PORT_PAD_BUTTON_NONE ? -1 : button;
}

// The moves that are a pad's sticks rather than its buttons: PC's joypad bindings have none for them (the sticks
// aren't bindable), so their key tokens named the keyboard's keys whatever the pad
Int32 StickGlyphOfAction(e_ControllerAction Action)
{
    switch (Action)
    {
    case GO_FORWARD:
    case VEHICLE_STEER_UP:  // a plane's or bike's nose down: the left stick forward
        return PAD_GLYPH_LSTICK_UP;
    case GO_BACK:
    case VEHICLE_STEER_DOWN:
        return PAD_GLYPH_LSTICK_DOWN;
    case GO_LEFT:
    case VEHICLE_STEER_LEFT:
        return PAD_GLYPH_LSTICK_LEFT;
    case GO_RIGHT:
    case VEHICLE_STEER_RIGHT:
        return PAD_GLYPH_LSTICK_RIGHT;
    // the turret (the Rhino's, the fire truck's water cannon) and the first-person look are the right stick's
    case VEHICLE_TURRETLEFT:
    case PED_1RST_PERSON_LOOK_LEFT:
        return PAD_GLYPH_RSTICK_LEFT;
    case VEHICLE_TURRETRIGHT:
    case PED_1RST_PERSON_LOOK_RIGHT:
        return PAD_GLYPH_RSTICK_RIGHT;
    case VEHICLE_TURRETUP:
    case PED_1RST_PERSON_LOOK_UP:
        return PAD_GLYPH_RSTICK_UP;
    case VEHICLE_TURRETDOWN:
    case PED_1RST_PERSON_LOOK_DOWN:
        return PAD_GLYPH_RSTICK_DOWN;
    default:
        return -1;
    }
}

// a pad axis pushed past half its travel this frame (CapturePad's DIJOYSTATE2, -JOYSTICK_AXIS_RANGE to +)
bool AxisPushed(LONG Now, LONG Before)
{
    const LONG half = JOYSTICK_AXIS_RANGE / 2;
    return (Now > half || Now < -half) && !(Before > half || Before < -half);
}
}  // namespace

void CPadGlyphs::Initialise()
{
    // Not there: PC's text names, as before (CTxdStore::LoadTxd by name waits for the file forever)
    RwStream *pStream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "MODELS\\PADBTNS.TXD");
    if (pStream == NULL)
    {
        fprintf(stderr, "pad glyphs: no models/padbtns.txd (the release's data files have it): the pads' buttons are "
                        "named as PC names them\n");
        return;
    }
    txdSlot = CTxdStore::AddTxdSlot("padbtns");
    bool read = CTxdStore::LoadTxd(txdSlot, pStream);
    RwStreamClose(pStream, NULL);
    if (!read)
    {
        fprintf(stderr, "pad glyphs: models/padbtns.txd couldn't be read: the pads' buttons are named as PC names them\n");
        CTxdStore::RemoveTxdSlot(txdSlot);
        txdSlot = -1;
        return;
    }
    CTxdStore::AddRef(txdSlot);
    CTxdStore::PushCurrentTxd();
    CTxdStore::SetCurrentTxd(txdSlot);
    loaded = true;
    for (Int32 family = PORT_PAD_FAMILY_GENERIC; family < PORT_PAD_FAMILIES; family++)
    {
        familySprites[family].SetTexture((char *)familyTextures[family]);
        if (familySprites[family].mpTexture == NULL)
        {
            fprintf(stderr, "pad glyphs: models/padbtns.txd has no texture %s\n", familyTextures[family]);
            loaded = false;
        }
    }
    // the diagrams: a padbtns.txd from before #5680 has none, and the Controller page then has no picture
    for (Int32 diagram = 0; diagram < NUM_DIAGRAMS; diagram++)
        diagramSprites[diagram].SetTexture((char *)diagramTextures[diagram]);
    CTxdStore::PopCurrentTxd();
}

void CPadGlyphs::Shutdown()
{
    for (Int32 family = 0; family < PORT_PAD_FAMILIES; family++)
        familySprites[family].Delete();
    for (Int32 diagram = 0; diagram < NUM_DIAGRAMS; diagram++)
        diagramSprites[diagram].Delete();
    if (txdSlot != -1)
        CTxdStore::RemoveTxdSlot(txdSlot);
    txdSlot = -1;
    loaded = false;
}

void CPadGlyphs::UpdatePromptDevice()
{
    const DIJOYSTATE2 &now = ControlsManager.m_NewJoyState;
    const DIJOYSTATE2 &before = ControlsManager.m_OldJoyState;
    bool pad = false;
    for (int button = 0; button < (int)(sizeof(now.rgbButtons) / sizeof(now.rgbButtons[0])); button++)
    {
        if ((now.rgbButtons[button] & PAD_DI_BUTTON_DOWN) && !(before.rgbButtons[button] & PAD_DI_BUTTON_DOWN))
            pad = true;
    }
    if (AxisPushed(now.lX, before.lX) || AxisPushed(now.lY, before.lY) || AxisPushed(now.lZ, before.lZ) ||
        AxisPushed(now.lRz, before.lRz) || AxisPushed(now.lRx, before.lRx) || AxisPushed(now.lRy, before.lRy))
        pad = true;
    if (now.rgdwPOV[0] != before.rgdwPOV[0] && (now.rgdwPOV[0] & 0xffff) != 0xffff)
        pad = true;

    bool keyboardMouse = false;
    const Int16 *newKeys = (const Int16 *)&CPad::NewKeyState;
    const Int16 *oldKeys = (const Int16 *)&CPad::OldKeyState;
    for (size_t i = 0; i < sizeof(CKeyboardState) / sizeof(Int16); i++)
    {
        if (newKeys[i] && !oldKeys[i])
            keyboardMouse = true;
    }
    const CMouseControllerState &mouse = CPad::NewMouseControllerState;
    const CMouseControllerState &mouseBefore = CPad::OldMouseControllerState;
    if ((mouse.m_bLeftButton && !mouseBefore.m_bLeftButton) || (mouse.m_bRightButton && !mouseBefore.m_bRightButton) ||
        (mouse.m_bMiddleButton && !mouseBefore.m_bMiddleButton) || mouse.m_bWheelMovedUp || mouse.m_bWheelMovedDown ||
        mouse.m_bMsFirstXButton || mouse.m_bMsSecondXButton)
        keyboardMouse = true;
    // the mouse moved, by more than a hand resting on it moves it
    if (abs((int)mouse.m_AmountMoved.x) + abs((int)mouse.m_AmountMoved.y) > 3)
        keyboardMouse = true;

    if (pad)
    {
        Int32 family = PortPadFamily(0);
        bool prompts = family != PORT_PAD_FAMILY_NONE;
        if (prompts && (!padPrompts || family != lastFamily))
            fprintf(stderr, "pad glyphs: prompts for the pad (%s)\n", familyTextures[family]);
        if (prompts)
            lastFamily = family;
        padPrompts = prompts;
    }
    else if (keyboardMouse && padPrompts)
    {
        fprintf(stderr, "pad glyphs: prompts for the keyboard and mouse\n");
        padPrompts = false;
    }
}

bool CPadGlyphs::GetPromptToken(e_ControllerAction Action, char *pToken)
{
    if (!loaded || !padPrompts || PortPadFamily(0) == PORT_PAD_FAMILY_NONE)
        return false;
    Int32 glyph = GlyphOfJoyButton(ControlsManager.ConfigurationForAction[Action][JOY_STICK].m_uiActionInitiator);
    if (glyph < 0)
        glyph = StickGlyphOfAction(Action);
    if (glyph < 0)
        return false;
    MakeToken(glyph, pToken);
    return true;
}

bool CPadGlyphs::GetJoyButtonToken(Int32 JoyButton, char *pToken)
{
    if (!loaded)
        return false;
    Int32 glyph = GlyphOfJoyButton(JoyButton);
    if (glyph < 0)
        return false;
    MakeToken(glyph, pToken);
    return true;
}

bool CPadGlyphs::PadPromptsActive() { return loaded && padPrompts && PortPadFamily(0) != PORT_PAD_FAMILY_NONE; }

void CPadGlyphs::GetGlyphToken(Int32 Glyph, char *pToken) { MakeToken(Glyph, pToken); }

Int32 CPadGlyphs::GlyphOfToken(UInt8 Character)
{
    if (!loaded || Character < PAD_GLYPH_TOKEN_FIRST || Character >= PAD_GLYPH_TOKEN_FIRST + NUM_PAD_GLYPHS)
        return -1;
    return Character - PAD_GLYPH_TOKEN_FIRST;
}

float CPadGlyphs::Width(float ScaleY)
{
    const float PAD_GLYPH_SIZE = 17.0f;  // CFont's BUTTON_SPRITE_BOTTOM - BUTTON_SPRITE_TOP
    // narrowed by the x scale over the y scale (HUD Scale scales both alike), so square on the screen
    return ScaleY * PAD_GLYPH_SIZE * CSprite2d::ms_fScreenYScale / CSprite2d::ms_fScreenXScale;
}

void CPadGlyphs::Draw(Int32 Glyph, const CRect &Rect, UInt8 Alpha)
{
    CSprite2d &sprite = familySprites[DrawFamily()];
    if (!loaded || sprite.mpTexture == NULL || Glyph < 0 || Glyph >= NUM_PAD_GLYPHS)
        return;
    // the text drawn so far first, so that it doesn't land over the glyph (it's buffered, the glyph isn't)
    CSprite2d::RenderVertexBuffer();
    float u0 = (float)(Glyph % TEXTURE_COLUMNS) / TEXTURE_COLUMNS;
    float v0 = (float)(Glyph / TEXTURE_COLUMNS) / TEXTURE_ROWS;
    float u1 = u0 + 1.0f / TEXTURE_COLUMNS;
    float v1 = v0 + 1.0f / TEXTURE_ROWS;
    // the texture's mips, so that the menus' small text gets a clean glyph too
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEARMIPLINEAR);
    sprite.Draw(Rect, CRGBA(255, 255, 255, Alpha), u0, v0, u1, v0, u0, v1, u1, v1);
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
}

bool CPadGlyphs::DrawDiagram(const CRect &Rect, UInt8 Alpha)
{
    Int32 diagram;
    switch (DrawFamily())
    {
    case PORT_PAD_FAMILY_PS3:
    case PORT_PAD_FAMILY_PS4:
    case PORT_PAD_FAMILY_PS5:
        diagram = DIAGRAM_PLAYSTATION;
        break;
    case PORT_PAD_FAMILY_XBOX360:
    case PORT_PAD_FAMILY_XBOXONE:
        diagram = DIAGRAM_XBOX;
        break;
    case PORT_PAD_FAMILY_SWITCH:
    case PORT_PAD_FAMILY_JOYCON:
        diagram = DIAGRAM_SWITCH;
        break;
    default:
        diagram = DIAGRAM_GENERIC;
        break;
    }
    CSprite2d &sprite = diagramSprites[diagram];
    if (!loaded || sprite.mpTexture == NULL)
        return false;
    CSprite2d::RenderVertexBuffer();
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEARMIPLINEAR);
    sprite.Draw(Rect, CRGBA(255, 255, 255, Alpha));
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
    return true;
}

Int32 CPadGlyphs::JoyButtonOfGlyph(Int32 Glyph)
{
    for (Int32 joy = JOYBUTTON_ONE; joy <= JOYBUTTON_SIXTEEN; joy++)
    {
        if (GlyphOfJoyButton(joy) == Glyph)
            return joy;
    }
    // no game controller: pads_sdl2.cpp's table, JOY1 to JOY16 (B, A, X, Y, the triggers, the shoulders, Back, the
    // sticks pressed, Start, the d-pad up, right, down and left)
    static const Int32 Defaults[] = {PAD_GLYPH_FACE_B,     PAD_GLYPH_FACE_A,     PAD_GLYPH_FACE_X,
                                     PAD_GLYPH_FACE_Y,     PAD_GLYPH_LTRIGGER,   PAD_GLYPH_RTRIGGER,
                                     PAD_GLYPH_LSHOULDER,  PAD_GLYPH_RSHOULDER,  PAD_GLYPH_BACK,
                                     PAD_GLYPH_LSTICK_PRESS, PAD_GLYPH_RSTICK_PRESS, PAD_GLYPH_START,
                                     PAD_GLYPH_DPAD_UP,    PAD_GLYPH_DPAD_RIGHT, PAD_GLYPH_DPAD_DOWN,
                                     PAD_GLYPH_DPAD_LEFT};
    if (PortPadFamily(0) == PORT_PAD_FAMILY_NONE)
    {
        for (Int32 i = 0; i < 16; i++)
        {
            if (Defaults[i] == Glyph)
                return JOYBUTTON_ONE + i;
        }
    }
    return NO_JOYBUTTONS;
}
