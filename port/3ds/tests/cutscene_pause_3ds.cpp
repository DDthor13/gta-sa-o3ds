#include "cutscene_pause_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckMenuProcessGating()
{
    // Normal gameplay allows menu processing unless code pause is active.
    CHECK(Port3dsCanProcessMenuInCutscene(false, false, false, false));
    CHECK(Port3dsCanProcessMenuInCutscene(false, false, true, false));
    CHECK(Port3dsCanProcessMenuInCutscene(false, true, false, false));
    CHECK(!Port3dsCanProcessMenuInCutscene(false, false, false, true));

    // Cutscene loading blocks opening the pause menu until loaded.
    CHECK(!Port3dsCanProcessMenuInCutscene(true, false, false, false));
    CHECK(Port3dsCanProcessMenuInCutscene(true, true, false, false));
    CHECK(Port3dsCanProcessMenuInCutscene(true, false, true, false));
    CHECK(Port3dsCanProcessMenuInCutscene(true, true, true, false));
    CHECK(!Port3dsCanProcessMenuInCutscene(true, true, true, true));
}

static void CheckWidescreenMenuGating()
{
    CHECK(Port3dsCanOpenMenuInWidescreen(false, false, false));
    CHECK(Port3dsCanOpenMenuInWidescreen(false, true, false));
    CHECK(Port3dsCanOpenMenuInWidescreen(false, false, true));
    CHECK(!Port3dsCanOpenMenuInWidescreen(true, false, false));
    CHECK(Port3dsCanOpenMenuInWidescreen(true, true, false));
    CHECK(Port3dsCanOpenMenuInWidescreen(true, false, true));
    CHECK(Port3dsCanOpenMenuInWidescreen(true, true, true));
}

static void CheckCutsceneSkipBlockingAndLatch()
{
    Port3dsCutsceneSkipLatch latch = {false};

    // Unpaused cutscene allows A and other explicit skip inputs.
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, false, false, false, true));
    CHECK(Port3dsCutsceneSkipAllowed(&latch, false, false, true, true, false, true));
    CHECK(Port3dsCutsceneSkipAllowed(&latch, false, false, false, false, true, true));

    // Focus loss on 3DS must never trigger a cutscene skip.
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, false, false, false, false));
    CHECK(Port3dsCutsceneSkipAllowed(&latch, false, false, true, true, false, false));

    // Pressing A inside the pause menu or while paused never skips.
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, true, false, true, true, false, true));
    CHECK(latch.blockCrossUntilRelease);
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, true, true, true, false, true));
    CHECK(latch.blockCrossUntilRelease);
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, true, true, false, false, true, true));

    // Release clears the latch before testing menu-close arming.
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, false, false, false, true));
    CHECK(!latch.blockCrossUntilRelease);

    // Closing the pause menu arms the latch so held A across unpause cannot skip.
    Port3dsCutsceneSkipArmOnMenuClose(&latch);
    CHECK(latch.blockCrossUntilRelease);
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, true, true, false, true));
    CHECK(latch.blockCrossUntilRelease);
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, true, false, false, true));
    CHECK(latch.blockCrossUntilRelease);

    // One unpaused frame with A released re-enables skipping on the next press.
    CHECK(!Port3dsCutsceneSkipAllowed(&latch, false, false, false, false, false, true));
    CHECK(!latch.blockCrossUntilRelease);
    CHECK(Port3dsCutsceneSkipAllowed(&latch, false, false, true, true, false, true));
}

static void CheckSharedStateAndSync()
{
    Port3dsCutsceneSkipLatch *shared = Port3dsCutsceneSkipState();
    CHECK(shared != NULL);
    CHECK(shared == Port3dsCutsceneSkipState());
    CHECK(!shared->blockCrossUntilRelease);

    Port3dsCutsceneSkipArmOnMenuClose(shared);
    CHECK(shared->blockCrossUntilRelease);

    // Sync keeps the latch armed while paused or while A stays held.
    Port3dsCutsceneSkipSync(shared, true, true, false);
    CHECK(shared->blockCrossUntilRelease);
    Port3dsCutsceneSkipSync(shared, false, false, true);
    CHECK(shared->blockCrossUntilRelease);

    // Sync clears the latch once unpaused gameplay observes A released.
    Port3dsCutsceneSkipSync(shared, false, false, false);
    CHECK(!shared->blockCrossUntilRelease);
}

int main()
{
    CheckMenuProcessGating();
    CheckWidescreenMenuGating();
    CheckCutsceneSkipBlockingAndLatch();
    CheckSharedStateAndSync();
    if (failures)
        return 1;
    printf("cutscene pause 3ds ok\n");
    return 0;
}
