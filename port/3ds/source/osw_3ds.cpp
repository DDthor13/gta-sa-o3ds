#include <3ds.h>

#include <windows.h>
#include <d3d9.h>
#include <prerelease/dinput.h>

#include <rwcore.h>
#include <rwplcore.h>

#include <stdio.h>
#include <string.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "persistence_3ds.h"
#include "Audio/AudioEngine.h"
#include "Audio/AEStreamingChannel.h"
#include "Control/cheat.h"
#include "Control/replay.h"
#include "Core/FileMgr.h"
#include "Core/Game.h"
#include "Core/Main.h"
#include "Core/Pad.h"
#include "Core/Timer.h"
#include "Core/controllerconfig.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/loadingscreen.h"
#include "Renderer/PostEffects.h"
#include "RwStuff/MemoryMgr.h"
#include "RwStuff/setup.h"
#include "SaveLoad/pcsave.h"
#include "Text/text.h"
#include "skeleton/platform.h"
#include "skeleton/skeleton.h"
#include "win/GameState.h"
#include "win/osw.h"
#include "win/win.h"

psGlobalType PsGlobal;
CJoySticks AllValidWinJoys;
CGamma gamma;
bool8 bGammaSaved;
int32 PC_Scratch[4096];
uint32 gGameState;
RwBool dontCreateVideoPlayer = TRUE;

extern "C" {
D3DGAMMARAMP savedGamma;
}

void PortMakeUserDirectories();

namespace {

RwMemoryFunctions memoryFunctions = {CMemoryMgr::Malloc, CMemoryMgr::Free, CMemoryMgr::Realloc, CMemoryMgr::Calloc};
char dataPath[] = "sdmc:/3ds/gtasa";
char userPath[64];
char modeName[] = "400 X 240 X 32";
char *videoModes[] = {modeName};
int nullWindow;
const char *exitReason;

}  // namespace

CGamma::CGamma() {}
CGamma::~CGamma() {}
void CGamma::init() { m_field0 = 0; }
void CGamma::setGamma(float, bool) {}

CJoySticks::CJoySticks()
{
    for (int i = 0; i < 2; i++)
        ClearJoyInfo(i);
}

void CJoySticks::ClearJoyInfo(int index)
{
    JoyStickNum[index].wDeviceID = 0;
    JoyStickNum[index].bJoyAttachedToPort = false;
    JoyStickNum[index].bZAxisPresent = false;
    JoyStickNum[index].bZRotPresent = false;
}

char *InitUserDirectories()
{
    snprintf(userPath, sizeof(userPath), "%s", PortGameUserDirectory());
    PortMakeUserDirectories();
    PortPersistRecoverUserFiles();
    return userPath;
}

char *getDvdGamePath()
{
    return dataPath;
}

// task-7.3: superseded non-persistent registry stubs.
// LONG ReadRegistryValue(const char *, void *, DWORD *, DWORD) { return -1; }
// LONG WriteRegistryString(const char *, const char *) { return -1; }
LONG ReadRegistryValue(const char *name, void *data, DWORD *type, DWORD size)
{
    if (!PortSettingsGetString("GTA:San Andreas", name, (char *)data, size))
        return -1;
    if (type)
        *type = 1;
    return 0;
}

LONG WriteRegistryString(const char *name, const char *value)
{
    PortSettingsSetString("GTA:San Andreas", name, value);
    return 0;
}

LONG WriteRegistryDword(const char *name, DWORD value)
{
    PortSettingsSetInt("GTA:San Andreas", name, (int)value);
    return 0;
}

RwUInt32 psTimer()
{
    return GetTickCount();
}

RwImage *psGrabScreen(RwCamera *)
{
    return NULL;
}

void psMouseSetVisibility(RwBool) {}
void psMouseSetPos(RwV2d *pos)
{
    if (pos)
        PSGLOBAL(lastMousePos) = *pos;
}

RwMemoryFunctions *psGetMemoryFunctions()
{
    return &memoryFunctions;
}

RwBool psInstallFileSystem()
{
    return TRUE;
}

RwBool psNativeTextureSupport()
{
    return RwD3D9DeviceSupportsDXTTexture();
}

RwBool psInitialize()
{
    memset(&PsGlobal, 0, sizeof(PsGlobal));
    PsGlobal.m_field0 = &nullWindow;
    RsGlobal.ps = &PsGlobal;
    CFileMgr::Initialise();
    C_PcSave::SetSaveDirectory(InitUserDirectories());
    FrontEndMenuManager.OS_Language = LANG_ENGLISH;
    FrontEndMenuManager.m_PrefsKeyboardLanguage = LANGUAGE_ENGLISH;
    InitialiseLanguages(LANGUAGE_ENGLISH);
    TheText.Unload(false);
    TheText.Load(false);
    gGameState = GS_START_UP;
    FrontEndMenuManager.LoadSettings();
    TheText.Unload(false);
    return TRUE;
}

void psTerminate() {}
void psErrorMessage(const RwChar *) {}
void psWarningMessage(const RwChar *) {}
void psWindowSetText(const RwChar *) {}

RwChar psPathGetSeparator()
{
    return '\\';
}

RwChar *psPathnameCreate(const RwChar *source)
{
    if (!source)
        return NULL;
    size_t size = strlen(source) + 1;
    RwChar *copy = (RwChar *)CMemoryMgr::Malloc(size, 0);
    if (!copy)
        return NULL;
    memcpy(copy, source, size);
    for (RwChar *c = copy; *c; c++)
        if (*c == '/')
            *c = '\\';
    return copy;
}

void psPathnameDestroy(RwChar *buffer)
{
    CMemoryMgr::Free(buffer);
}

RwBool psSelectDevice()
{
    if (!RwEngineGetNumSubSystems() || !RwEngineSetSubSystem(0) || !RwEngineSetVideoMode(0))
        return FALSE;
    RsGlobal.screenWidth = 400;
    RsGlobal.screenHeight = 240;
    PsGlobal.fullScreen = TRUE;
    FrontEndMenuManager.m_PrefsResolution = 0;
    FrontEndMenuManager.m_PrefsResolutionDisp = 0;
    FrontEndMenuManager.CurrentOption = 0;
    return TRUE;
}

RwInt32 j__RwEngineGetNumVideoModes()
{
    return RwEngineGetNumVideoModes();
}

extern "C" char **GetVideoModeStringArray_()
{
    return videoModes;
}

extern "C" void CSettings__SetCurrentVideoMode(RwInt32 mode)
{
    if (mode != 0)
        return;
    RwD3D9ChangeVideoMode(0);
    RsGlobal.screenWidth = 400;
    RsGlobal.screenHeight = 240;
    RwRect rect = {0, 0, 400, 240};
    RsEventHandler(rsCAMERASIZE, &rect);
    CPostEffects::m_HeatHazeFXTypeLast = -1;
    CPostEffects::SetupBackBufferVertex();
}

RwUInt8 isCurrentModeFullscreen()
{
    return 1;
}

RwBool psAlwaysOnTop(RwBool)
{
    return TRUE;
}

RwBool psCameraBeginUpdate(RwCamera *camera)
{
    if (RwCameraBeginUpdate(camera))
        return TRUE;
    RsEventHandler(rsACTIVATE, (void *)FALSE);
    return FALSE;
}

void psCameraShowRaster(RwCamera *camera)
{
    RwCameraShowRaster(camera, PsGlobal.m_field0, rwRASTERFLIPWAITVSYNC);
}

bool IsForeground()
{
    return aptIsActive();
}

bool isForegroundWindow()
{
    return IsForeground();
}

void MessageLoop()
{
    if (!aptMainLoop()) {
        exitReason = "Home";
        PortDiagEvent("exit requested", exitReason);
        RsGlobal.quit = TRUE;
        return;
    }
    hidScanInput();
    if (hidKeysDown() & KEY_START) {
        exitReason = "Start";
        PortDiagEvent("exit requested", exitReason);
        RsGlobal.quit = TRUE;
    }
}

long DInput_InitMouseDevice(bool)
{
    return 1;
}

long DInput8_GetMouseState(DIMOUSESTATE2 *state)
{
    if (state)
        memset(state, 0, sizeof(*state));
    return 1;
}

void DIReleaseMouse() {}
int CapturePad(unsigned int) { return 0; }
extern "C" void gtaTranslateShiftKey(RsKeyCodes *, int) {}

int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    if (maxModes <= 0)
        return 0;
    modes[0].width = 400;
    modes[0].height = 240;
    modes[0].depth = 32;
    modes[0].fullScreen = true;
    modes[0].refreshRate = 60;
    return 1;
}

void PortWindowSetVideoMode(const PortVideoMode &) {}
void PortWindowSwap(bool) {}
bool PortWindowIsHeadless() { return false; }

void PortDescribeAddress(const void *, char *text, unsigned size)
{
    if (size)
        text[0] = '\0';
}

extern "C" BOOL WINAPI ClientToScreen(HWND, LPPOINT)
{
    return TRUE;
}

extern "C" BOOL WINAPI SetCursorPos(int, int)
{
    return TRUE;
}

void CAEStreamingChannel::Stop(bool) {}

int main(int, char **)
{
    bool firstRun = true;
    RwV2d pos;

    PortDiagEvent("startup", "native citro3d");
    if (!PortSelectDataDirectory(NULL, NULL)) {
        PortDiagEvent("startup failed", "data directory");
        return 1;
    }
    if (RsEventHandler(rsINITIALIZE, NULL) == rsEVENTERROR) {
        PortDiagFailure("startup initialize", "rsINITIALIZE", 0);
        return 1;
    }

    ControlsManager.MakeControllerActionsBlank();
    ControlsManager.InitDefaultControlConfiguration();
    ControlsManager.InitDefaultControlConfigMouse(MousePointerStateHelper.GetMouseSetUp(),
                                                  FrontEndMenuManager.m_ControlMethod == 0);
    if (!RsEventHandler(rsRWINITIALIZE, PsGlobal.m_field0)) {
        PortDiagFailure("startup initialize", "rsRWINITIALIZE", 0);
        RsEventHandler(rsTERMINATE, NULL);
        return 1;
    }

    RwRect rect = {0, 0, RsGlobal.screenWidth, RsGlobal.screenHeight};
    RsEventHandler(rsCAMERASIZE, &rect);
    CFileMgr::SetDirMyDocuments();
    s_native file = CFileMgr::OpenFile("gta_sa.set", "rb");
    if (file) {
        if (!ControlsManager.LoadSettings(file))
            ControlsManager.ReinitControls();
        CFileMgr::CloseFile(file);
    }
    CFileMgr::SetDir("");

    for (;;) {
        pos.x = RsGlobal.screenWidth * 0.5f;
        pos.y = RsGlobal.screenHeight * 0.5f;
        RsMouseSetPos(&pos);
        gamma.init();

        while (!RsGlobal.quit && !FrontEndMenuManager.m_WantsToRestartGame) {
            MessageLoop();
            if (RsGlobal.quit)
                break;
            if (!IsForeground()) {
                Sleep(100);
                continue;
            }

            switch (gGameState) {
            case GS_START_UP:
                CLoadingScreen::LoadSplashes(true, false);
                CLoadingScreen::Init(true, true);
                CLoadingScreen::DoPCTitleFadeIn();
                CLoadingScreen::DoPCTitleFadeOut();
                CLoadingScreen::Shutdown(false);
                CLoadingScreen::LoadSplashes(true, true);
                CLoadingScreen::Init(true, true);
                CLoadingScreen::DoPCTitleFadeIn();
                CLoadingScreen::DoPCTitleFadeOut();
                CLoadingScreen::Shutdown(false);
                gGameState = GS_INIT_LOGO_MPEG;
                break;
            case GS_INIT_LOGO_MPEG:
                gGameState = GS_LOGO_MPEG;
                break;
            case GS_LOGO_MPEG:
                CPad::UpdatePads();
                gGameState = GS_INIT_INTRO_MPEG;
                break;
            case GS_INIT_INTRO_MPEG:
                gGameState = GS_INTRO_MPEG;
                break;
            case GS_INTRO_MPEG:
                CPad::UpdatePads();
                gGameState = GS_INIT_ONCE;
                break;
            case GS_INIT_ONCE:
                PortDiagEvent("state", "GS_INIT_ONCE");
                CLoadingScreen::Init(true, false);
                CLoadingScreen::DoPCTitleFadeIn();
                if (!CGame::InitialiseEssentialsAfterRW())
                    RsGlobal.quit = TRUE;
                CGame::InitialiseCoreDataAfterRW();
                gGameState = GS_INIT_FRONTEND;
                break;
            case GS_INIT_FRONTEND:
                FrontEndMenuManager.m_field33 = true;
                FrontEndMenuManager.m_MainMenu = true;
                gGameState = GS_FRONTEND;
                PortDiagEvent("state", "GS_FRONTEND");
                CLoadingScreen::DoPCTitleFadeOut();
                break;
            case GS_FRONTEND:
                RsEventHandler(rsFRONTENDIDLE, NULL);
                // task-6.1: superseded automatic frontend exit.
                // FrontEndMenuManager.m_field5c = false;
                // CTimer::EndUserPause();
                // gamma.setGamma(FrontEndMenuManager.m_field3c / BRIGHTNESS_GAMMA_SCALE, true);
                if (FrontEndMenuManager.m_field5c && !FrontEndMenuManager.WantsToLoad)
                    break;
                // gGameState = GS_INIT_PLAYING_GAME;
                if (FrontEndMenuManager.WantsToLoad)
                    gGameState = GS_INIT_PLAYING_GAME;
                else
                    break;
            case GS_INIT_PLAYING_GAME:
                AudioEngine.StartLoadingTune();
                InitialiseGame();
                gGameState = GS_PLAYING_GAME;
                PortDiagEvent("state", "GS_PLAYING_GAME");
                FrontEndMenuManager.m_MainMenu = false;
                AudioEngine.InitialisePostLoading();
                break;
            case GS_PLAYING_GAME:
                RsEventHandler(rsIDLE, (void *)TRUE);
                break;
            }
        }

        FrontEndMenuManager.UnloadTextures();
        if (!FrontEndMenuManager.m_WantsToRestartGame)
            break;
        CCheat::ResetCheats();
        CPad::StopPadsShaking();
        CTimer::Stop();
        if (FrontEndMenuManager.WantsToLoad) {
            CGame::ShutDownForRestart();
            CGame::InitialiseWhenRestarting();
            FrontEndMenuManager.WantsToLoad = false;
        } else if (firstRun) {
            gGameState = FrontEndMenuManager.m_field5e == 1 ? GS_INIT_FRONTEND : GS_INIT_PLAYING_GAME;
        } else {
            CGame::ShutDownForRestart();
            CGame::InitialiseWhenRestarting();
        }
        firstRun = false;
        FrontEndMenuManager.m_field5e = false;
        FrontEndMenuManager.m_WantsToRestartGame = false;
    }

    if (gGameState == GS_PLAYING_GAME)
        CGame::Shutdown();
    if (gGameState > GS_INIT_ONCE)
        AudioEngine.Shutdown();
    RsEventHandler(rsRWTERMINATE, NULL);
    RsEventHandler(rsTERMINATE, NULL);
    CMemoryMgr::Shutdown();
    PortDiagEvent(exitReason ? "clean exit" : "shutdown", exitReason ? exitReason : "game");
    return 0;
}
