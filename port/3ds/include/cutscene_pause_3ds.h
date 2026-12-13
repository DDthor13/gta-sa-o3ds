#ifndef GTASA_3DS_CUTSCENE_PAUSE_H
#define GTASA_3DS_CUTSCENE_PAUSE_H

// Latch preventing held A presses across unpause from skipping a cutscene.
struct Port3dsCutsceneSkipLatch {
    bool blockCrossUntilRelease;
};

// Return the shared cutscene skip latch across front-end and cutscene units.
inline Port3dsCutsceneSkipLatch *Port3dsCutsceneSkipState()
{
    static Port3dsCutsceneSkipLatch state = {false};
    return &state;
}

// Allow pause menu processing once cutscene assets finish loading or while open.
inline bool Port3dsCanProcessMenuInCutscene(bool cutsceneProcessing, bool cutsceneLoaded, bool menuActive,
                                            bool codePause)
{
    if (codePause)
        return false;
    if (!cutsceneProcessing)
        return true;
    return menuActive || cutsceneLoaded;
}

// Allow opening the pause menu during loaded cutscenes and permitted widescreen states.
inline bool Port3dsCanOpenMenuInWidescreen(bool wideScreenOn, bool pauseWhenInWidescreen, bool cutsceneLoaded)
{
    return !wideScreenOn || pauseWhenInWidescreen || cutsceneLoaded;
}

// Block A-button cutscene skipping until release after closing the pause menu.
inline void Port3dsCutsceneSkipArmOnMenuClose(Port3dsCutsceneSkipLatch *s)
{
    if (s)
        s->blockCrossUntilRelease = true;
}

// Clear the skip latch once gameplay resumes with A released outside menus.
inline void Port3dsCutsceneSkipSync(Port3dsCutsceneSkipLatch *s, bool menuActive, bool timerPaused, bool crossDown)
{
    if (!s)
        return;
    if (menuActive || timerPaused) {
        s->blockCrossUntilRelease = true;
        return;
    }
    if (s->blockCrossUntilRelease && !crossDown)
        s->blockCrossUntilRelease = false;
}

// Gate cutscene skip on pause state, post-resume A release, and skip inputs.
inline bool Port3dsCutsceneSkipAllowed(Port3dsCutsceneSkipLatch *s, bool menuActive, bool timerPaused,
                                       bool crossDown, bool crossJustDown, bool otherSkipInput,
                                       bool foregroundWindow)
{
    (void)foregroundWindow;
    if (menuActive || timerPaused) {
        if (s)
            s->blockCrossUntilRelease = true;
        return false;
    }
    if (s && s->blockCrossUntilRelease) {
        if (!crossDown)
            s->blockCrossUntilRelease = false;
        return false;
    }
    return crossJustDown || otherSkipInput;
}

#endif
