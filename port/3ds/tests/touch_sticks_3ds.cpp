#include "touch_sticks_3ds.h"

#include <math.h>
#include <stdio.h>

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void CheckOwnership()
{
    CHECK(PortTouchStickAt(PORT_TOUCH_STICK_LEFT_CENTER_X, PORT_TOUCH_STICK_CENTER_Y) == PORT_TOUCH_STICK_LEFT);
    CHECK(PortTouchStickAt(PORT_TOUCH_STICK_RIGHT_CENTER_X, PORT_TOUCH_STICK_CENTER_Y) == PORT_TOUCH_STICK_RIGHT);
    CHECK(PortTouchStickAt(0, 239) == PORT_TOUCH_STICK_LEFT);
    CHECK(PortTouchStickAt(319, 120) == PORT_TOUCH_STICK_RIGHT);
    CHECK(PortTouchStickAt(60, 119) == PORT_TOUCH_STICK_NONE);
    CHECK(PortTouchStickAt(117, 180) == PORT_TOUCH_STICK_LEFT);
    CHECK(PortTouchStickAt(118, 180) == PORT_TOUCH_STICK_NONE);
    CHECK(PortTouchStickAt(201, 180) == PORT_TOUCH_STICK_NONE);
    CHECK(PortTouchStickAt(202, 180) == PORT_TOUCH_STICK_RIGHT);
    CHECK(PortTouchStickAt(-1, 180) == PORT_TOUCH_STICK_NONE);
    CHECK(PortTouchStickAt(60, 240) == PORT_TOUCH_STICK_NONE);
    // Each base circle fits inside its own zone and the lower half.
    CHECK(PORT_TOUCH_STICK_LEFT_CENTER_X - PORT_TOUCH_STICK_BASE_RADIUS >= 0);
    CHECK(PORT_TOUCH_STICK_LEFT_CENTER_X + PORT_TOUCH_STICK_BASE_RADIUS <= PORT_TOUCH_STICK_ZONE_WIDTH);
    CHECK(PORT_TOUCH_STICK_RIGHT_CENTER_X - PORT_TOUCH_STICK_BASE_RADIUS >= 320 - PORT_TOUCH_STICK_ZONE_WIDTH);
    CHECK(PORT_TOUCH_STICK_CENTER_Y - PORT_TOUCH_STICK_BASE_RADIUS >= PORT_TOUCH_STICK_TOP);
    CHECK(PORT_TOUCH_STICK_CENTER_Y + PORT_TOUCH_STICK_BASE_RADIUS <= 240);
}

void CheckVector()
{
    const int cx = PORT_TOUCH_STICK_LEFT_CENTER_X;
    const int cy = PORT_TOUCH_STICK_CENTER_Y;
    int x, y;
    PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx, cy, &x, &y);
    CHECK(x == 0 && y == 0);
    PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx + PORT_TOUCH_STICK_DEAD_CENTER, cy, &x, &y);
    CHECK(x == 0 && y == 0);
    PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx, cy - PORT_TOUCH_STICK_TRAVEL, &x, &y);
    CHECK(x == 0 && y == PORT_TOUCH_STICK_RAW_MAX);
    PortTouchStickVector(PORT_TOUCH_STICK_RIGHT, PORT_TOUCH_STICK_RIGHT_CENTER_X - 200, cy, &x, &y);
    CHECK(x == -PORT_TOUCH_STICK_RAW_MAX && y == 0);
    // Halfway between the dead centre and full travel gives half deflection.
    PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx + 22, cy, &x, &y);
    CHECK(x == PORT_TOUCH_STICK_RAW_MAX / 2 && y == 0);
    PortTouchStickVector(PORT_TOUCH_STICK_NONE, 0, 0, &x, &y);
    CHECK(x == 0 && y == 0);

    // Deflection grows without steps, and diagonals stay inside the circle.
    int previous = 0;
    for (int d = 0; d <= PORT_TOUCH_STICK_TRAVEL; d++) {
        PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx + d, cy, &x, &y);
        CHECK(x >= previous && x - previous <= 5);
        previous = x;
    }
    PortTouchStickVector(PORT_TOUCH_STICK_LEFT, cx + 50, cy + 50, &x, &y);
    CHECK(x > 0 && y == -x);
    CHECK(fabsf(sqrtf((float)(x * x + y * y)) - (float)PORT_TOUCH_STICK_RAW_MAX) <= 1.0f);
}

void CheckKnob()
{
    int dx, dy;
    PortTouchStickKnob(PORT_TOUCH_STICK_LEFT, PORT_TOUCH_STICK_LEFT_CENTER_X + 10, PORT_TOUCH_STICK_CENTER_Y - 5, &dx,
                       &dy);
    CHECK(dx == 10 && dy == -5);
    PortTouchStickKnob(PORT_TOUCH_STICK_RIGHT, 0, PORT_TOUCH_STICK_CENTER_Y, &dx, &dy);
    CHECK(dx == -PORT_TOUCH_STICK_TRAVEL && dy == 0);
    PortTouchStickKnob(PORT_TOUCH_STICK_NONE, 0, 0, &dx, &dy);
    CHECK(dx == 0 && dy == 0);
}

void CheckMerge()
{
    int x = 0, y = 0;
    PortTouchStickMerge(100, -20, &x, &y);
    CHECK(x == 100 && y == -20);
    // A further pushed physical stick keeps both of its axes.
    x = -150;
    y = 10;
    PortTouchStickMerge(100, -20, &x, &y);
    CHECK(x == -150 && y == 10);
    // Circle Pad noise at rest gives way to a deliberate touch.
    x = 3;
    y = -4;
    PortTouchStickMerge(0, 60, &x, &y);
    CHECK(x == 0 && y == 60);
    PortTouchStickMerge(0, 0, &x, &y);
    CHECK(x == 0 && y == 60);
}

}  // namespace

int main()
{
    CheckOwnership();
    CheckVector();
    CheckKnob();
    CheckMerge();
    if (failures) {
        printf("%d touch stick check(s) failed\n", failures);
        return 1;
    }
    printf("touch stick checks passed\n");
    return 0;
}
