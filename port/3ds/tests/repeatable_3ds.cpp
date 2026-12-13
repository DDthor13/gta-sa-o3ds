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

    // Verify entity repeatable keys depend on model and position, not address
    CHECK(PortRepeatableKey(10.0f, 20.0f, 3.0f, 700) == PortRepeatableKey(10.0f, 20.0f, 3.0f, 700));
    CHECK(PortRepeatableKey(10.0f, 20.0f, 3.0f, 700) != PortRepeatableKey(10.0f, 20.0f, 3.0f, 701));
    CHECK(PortRepeatableKey(10.0f, 20.0f, 3.0f, 700) != PortRepeatableKey(10.5f, 20.0f, 3.0f, 700));
    CHECK(PortRepeatableKey(10.0f, 20.0f, 3.0f, 700) != PortRepeatableKey(10.0f, 21.0f, 3.0f, 700));
    CHECK(PortRepeatableKey(10.0f, 20.0f, 3.0f, 700) != PortRepeatableKey(10.0f, 20.0f, 4.0f, 700));

    // Verify address keys increment sequentially by first-seen pointer order
    char things[4];
    CHECK(PortRepeatableAddressKey(&things[2]) == PortRepeatableSeed(1));
    CHECK(PortRepeatableAddressKey(&things[0]) == PortRepeatableSeed(2));
    CHECK(PortRepeatableAddressKey(&things[2]) == PortRepeatableSeed(1));
    CHECK(PortRepeatableAddressKey(&things[3]) == PortRepeatableSeed(3));
    CHECK(PortRepeatableAddressKey(&things[0]) == PortRepeatableSeed(2));

    CHECK(PORT_REPEATABLE_FPS == 30);
    return failures ? 1 : 0;
}
