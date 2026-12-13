#include "frame_limit_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckSanitizeFrameLimit()
{
    CHECK(Port3dsSanitizeFrameLimit(20) == 20);
    CHECK(Port3dsSanitizeFrameLimit(30) == 30);
    CHECK(Port3dsSanitizeFrameLimit(60) == 30);
    CHECK(Port3dsSanitizeFrameLimit(0) == 30);
    CHECK(Port3dsSanitizeFrameLimit(25) == 30);
    CHECK(Port3dsSanitizeFrameLimit(140) == 30);
    CHECK(Port3dsSanitizeFrameLimit(-1) == 30);
}

static void CheckCycleFrameLimit()
{
    int limit = 30;
    limit = Port3dsCycleFrameLimit(limit);
    CHECK(limit == 20);
    limit = Port3dsCycleFrameLimit(limit);
    CHECK(limit == 30);

    CHECK(Port3dsCycleFrameLimit(60) == 20);
    CHECK(Port3dsCycleFrameLimit(0) == 20);
}

static void CheckFrameLimitVBlanks()
{
    CHECK(Port3dsFrameLimitVBlanks(30, false) == 2u);
    CHECK(Port3dsFrameLimitVBlanks(20, false) == 3u);
    CHECK(Port3dsFrameLimitVBlanks(30, true) == 1u);
    CHECK(Port3dsFrameLimitVBlanks(20, true) == 1u);
    CHECK(Port3dsFrameLimitVBlanks(60, false) == 2u);
    CHECK(Port3dsFrameLimitVBlanks(0, true) == 1u);
}

int main()
{
    CheckSanitizeFrameLimit();
    CheckCycleFrameLimit();
    CheckFrameLimitVBlanks();
    if (failures)
        return 1;
    printf("frame limit 3ds ok\n");
    return 0;
}
