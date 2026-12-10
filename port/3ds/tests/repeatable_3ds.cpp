#include "repeatable_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

int main()
{
    // off until main sets it
    CHECK(!PortRepeatable());
    PortRepeatableSet(true);
    CHECK(PortRepeatable());
    PortRepeatableSet(false);
    CHECK(!PortRepeatable());

    // a seed depends on its salt only
    CHECK(PortRepeatableSeed(0) == PortRepeatableSeed(0));
    CHECK(PortRepeatableSeed(1) == PortRepeatableSeed(1));
    CHECK(PortRepeatableSeed(0) != PortRepeatableSeed(1));
    CHECK(PortRepeatableSeed(1) != PortRepeatableSeed(2));

    CHECK(PORT_REPEATABLE_FPS == 30);
    return failures ? 1 : 0;
}
