// Host unit tests for per-slot save metadata caching and invalidation behavior
#include "save_slot_cache_3ds.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckHitAndMissByStat()
{
    PortSaveSlotCache cache;
    PortSaveSlotCacheInit(&cache);

    CHECK(!PortSaveSlotCacheMatches(&cache, 0, true, 202752ULL, 1700000000LL));

    PortSaveSlotCacheStore(&cache, 0, true, 202752ULL, 1700000000LL, 0, "Big Smoke", "12 Dec 2026 10:15:30");

    // Matching file existence, size, and mtime produces a cache hit.
    CHECK(PortSaveSlotCacheMatches(&cache, 0, true, 202752ULL, 1700000000LL));

    int slotState = -1;
    char slotName[PORT_SAVE_SLOT_MAX_NAME_LEN];
    char slotDate[PORT_SAVE_SLOT_MAX_DATE_LEN];
    memset(slotName, 0x5A, sizeof(slotName));
    memset(slotDate, 0x5A, sizeof(slotDate));
    CHECK(PortSaveSlotCacheLoad(&cache, 0, &slotState, slotName, sizeof(slotName), slotDate, sizeof(slotDate)));
    CHECK(slotState == 0);
    CHECK(strcmp(slotName, "Big Smoke") == 0);
    CHECK(strcmp(slotDate, "12 Dec 2026 10:15:30") == 0);

    // Changed file size or mtime or missing file triggers a cache miss.
    CHECK(!PortSaveSlotCacheMatches(&cache, 0, true, 202753ULL, 1700000000LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, 0, true, 202752ULL, 1700000001LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, 0, false, 202752ULL, 1700000000LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, 1, true, 202752ULL, 1700000000LL));
}

static void CheckInvalidationOnSaveAndDelete()
{
    PortSaveSlotCache cache;
    PortSaveSlotCacheInit(&cache);

    PortSaveSlotCacheStore(&cache, 2, true, 198656ULL, 1700000100LL, 0, "Sweet & Kendl", "13 Dec 2026 09:00:00");
    PortSaveSlotCacheStore(&cache, 5, true, 198656ULL, 1700000200LL, 0, "Tagging Up Turf", "13 Dec 2026 09:05:00");

    CHECK(PortSaveSlotCacheMatches(&cache, 2, true, 198656ULL, 1700000100LL));
    CHECK(PortSaveSlotCacheMatches(&cache, 5, true, 198656ULL, 1700000200LL));

    // Invalidating slot 2 leaves slot 5 intact while forcing slot 2 refresh.
    PortSaveSlotCacheInvalidate(&cache, 2);
    CHECK(!PortSaveSlotCacheMatches(&cache, 2, true, 198656ULL, 1700000100LL));
    CHECK(PortSaveSlotCacheMatches(&cache, 5, true, 198656ULL, 1700000200LL));

    int slotState = -1;
    char slotName[PORT_SAVE_SLOT_MAX_NAME_LEN];
    char slotDate[PORT_SAVE_SLOT_MAX_DATE_LEN];
    CHECK(!PortSaveSlotCacheLoad(&cache, 2, &slotState, slotName, sizeof(slotName), slotDate, sizeof(slotDate)));
    CHECK(PortSaveSlotCacheLoad(&cache, 5, &slotState, slotName, sizeof(slotName), slotDate, sizeof(slotDate)));

    // Invalidating all slots clears every remaining valid cache entry.
    PortSaveSlotCacheInvalidateAll(&cache);
    CHECK(!PortSaveSlotCacheMatches(&cache, 5, true, 198656ULL, 1700000200LL));
    CHECK(!PortSaveSlotCacheLoad(&cache, 5, &slotState, slotName, sizeof(slotName), slotDate, sizeof(slotDate)));
}

static void CheckBoundsAndBufferClamping()
{
    PortSaveSlotCache cache;
    PortSaveSlotCacheInit(&cache);

    // Out-of-bounds slots and null cache pointers never crash or read memory.
    PortSaveSlotCacheInit(NULL);
    PortSaveSlotCacheInvalidate(NULL, 0);
    PortSaveSlotCacheInvalidate(&cache, -1);
    PortSaveSlotCacheInvalidate(&cache, PORT_SAVE_SLOT_MAX_SLOTS);
    PortSaveSlotCacheInvalidateAll(NULL);
    PortSaveSlotCacheStore(NULL, 0, true, 10ULL, 20LL, 0, "A", "B");
    PortSaveSlotCacheStore(&cache, -1, true, 10ULL, 20LL, 0, "A", "B");
    PortSaveSlotCacheStore(&cache, PORT_SAVE_SLOT_MAX_SLOTS, true, 10ULL, 20LL, 0, "A", "B");
    CHECK(!PortSaveSlotCacheMatches(NULL, 0, true, 10ULL, 20LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, -1, true, 10ULL, 20LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, PORT_SAVE_SLOT_MAX_SLOTS, true, 10ULL, 20LL));

    int slotState = -1;
    char smallName[8];
    char smallDate[8];
    CHECK(!PortSaveSlotCacheLoad(NULL, 0, &slotState, smallName, sizeof(smallName), smallDate, sizeof(smallDate)));
    CHECK(!PortSaveSlotCacheLoad(&cache, -1, &slotState, smallName, sizeof(smallName), smallDate, sizeof(smallDate)));
    CHECK(!PortSaveSlotCacheLoad(&cache, PORT_SAVE_SLOT_MAX_SLOTS, &slotState, smallName, sizeof(smallName), smallDate,
                                 sizeof(smallDate)));

    // Oversized inputs and short caller buffers remain NUL-terminated without overflow.
    char longName[PORT_SAVE_SLOT_MAX_NAME_LEN + 32];
    char longDate[PORT_SAVE_SLOT_MAX_DATE_LEN + 32];
    memset(longName, 'N', sizeof(longName) - 1);
    longName[sizeof(longName) - 1] = '\0';
    memset(longDate, 'D', sizeof(longDate) - 1);
    longDate[sizeof(longDate) - 1] = '\0';

    PortSaveSlotCacheStore(&cache, 7, true, 4096ULL, 99LL, 2, longName, longDate);
    CHECK(PortSaveSlotCacheMatches(&cache, 7, true, 4096ULL, 99LL));
    CHECK(PortSaveSlotCacheLoad(&cache, 7, &slotState, smallName, sizeof(smallName), smallDate, sizeof(smallDate)));
    CHECK(slotState == 2);
    CHECK(strcmp(smallName, "NNNNNNN") == 0);
    CHECK(strcmp(smallDate, "DDDDDDD") == 0);

    // Missing-slot entry matches only when queried with exists set to false.
    PortSaveSlotCacheStore(&cache, 3, false, 999ULL, 888LL, 1, NULL, NULL);
    CHECK(PortSaveSlotCacheMatches(&cache, 3, false, 0ULL, 0LL));
    CHECK(!PortSaveSlotCacheMatches(&cache, 3, true, 0ULL, 0LL));
}

int main()
{
    CheckHitAndMissByStat();
    CheckInvalidationOnSaveAndDelete();
    CheckBoundsAndBufferClamping();
    return failures != 0 ? 1 : 0;
}
