// The PC keyboard isn't read on Android.
#include "PS2Keyboard.h"
#ifdef PLATFORM_3DS
#include "paths_public_3ds.h"
#endif

CPCKeyboard PS2Keyboard;

bool8 CPCKeyboard::GetKeyJustDown(uint16 key_code, uint8 use_mode, char *usage)
{
    return false;
}

bool8 CPCKeyboard::GetKeyDown(uint16 key_code, uint8 use_mode, char *usage)
{
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
    if (PortTestMissionKeyDown(key_code))
        return true;
#endif
    return false;
}

u_char CPCKeyboard::GetCurrentKeyPressed(uint8 use_mode)
{
    return 0;
}

u_char CPCKeyboard::KeyToAscii(u_char keyboardKey, int shift, int numLock)
{
    return 0;
}
