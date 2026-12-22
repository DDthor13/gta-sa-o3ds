#include "crosshair_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// Cells around the aim cell, which sits in the middle of the grid.
static const int kGrid = 41;
static const int kMiddle = kGrid / 2;
static const float kAimX = 211.99998f;
static const float kAimY = 96.0f;

struct Picture {
    int count;
    int ringCount;
    PortCrosshairRect rects[PORT_CROSSHAIR_MAX_RECTS];
    // Ring rectangles covering each cell.
    int ring[kGrid][kGrid];
    bool mark[kGrid][kGrid];
};

static bool Whole(float value)
{
    return value == floorf(value);
}

static void Lay(float halfX, float halfY, Picture *picture)
{
    picture->ringCount = -1;
    picture->count = PortCrosshairLayout(kAimX, kAimY, halfX, halfY, picture->rects, &picture->ringCount);
    for (int y = 0; y < kGrid; y++)
        for (int x = 0; x < kGrid; x++) {
            picture->ring[y][x] = 0;
            picture->mark[y][x] = false;
        }
    for (int i = 0; i < picture->count; i++) {
        const PortCrosshairRect &rect = picture->rects[i];
        CHECK(Whole(rect.left) && Whole(rect.top) && Whole(rect.right) && Whole(rect.bottom));
        CHECK(rect.left < rect.right && rect.top < rect.bottom);
        for (int y = (int)rect.top; y < (int)rect.bottom; y++)
            for (int x = (int)rect.left; x < (int)rect.right; x++) {
                int column = x - 211 + kMiddle;
                int row = y - 96 + kMiddle;
                bool inside = column >= 0 && column < kGrid && row >= 0 && row < kGrid;
                CHECK(inside);
                if (!inside)
                    continue;
                if (i < picture->ringCount)
                    picture->ring[row][column]++;
                else
                    picture->mark[row][column] = true;
            }
    }
}

// Whether the cells the ring leaves open around the aim cell stay inside it.
static bool Closed(const Picture &picture)
{
    static bool seen[kGrid][kGrid];
    static int stack[kGrid * kGrid];
    for (int y = 0; y < kGrid; y++)
        for (int x = 0; x < kGrid; x++)
            seen[y][x] = false;
    int depth = 0;
    seen[kMiddle][kMiddle] = true;
    stack[depth++] = kMiddle * kGrid + kMiddle;
    while (depth > 0) {
        int cell = stack[--depth];
        int x = cell % kGrid;
        int y = cell / kGrid;
        if (x == 0 || y == 0 || x == kGrid - 1 || y == kGrid - 1)
            return false;
        static const int stepX[4] = {1, -1, 0, 0};
        static const int stepY[4] = {0, 0, 1, -1};
        for (int side = 0; side < 4; side++) {
            int nextX = x + stepX[side];
            int nextY = y + stepY[side];
            if (seen[nextY][nextX] || picture.ring[nextY][nextX])
                continue;
            seen[nextY][nextX] = true;
            stack[depth++] = nextY * kGrid + nextX;
        }
    }
    return true;
}

static void CheckShape(const Picture &picture)
{
    CHECK(picture.count > PORT_CROSSHAIR_MARKS);
    CHECK(picture.count <= PORT_CROSSHAIR_MAX_RECTS);
    CHECK(picture.ringCount == picture.count - PORT_CROSSHAIR_MARKS);
    bool single = true;
    bool mirrored = true;
    for (int y = 0; y < kGrid; y++)
        for (int x = 0; x < kGrid; x++) {
            // A cell blended twice would be darker than the rest of the ring.
            if (picture.ring[y][x] > 1)
                single = false;
            if (picture.ring[y][x] != picture.ring[kGrid - 1 - y][x] ||
                picture.ring[y][x] != picture.ring[y][kGrid - 1 - x] ||
                picture.mark[y][x] != picture.mark[kGrid - 1 - y][x] ||
                picture.mark[y][x] != picture.mark[y][kGrid - 1 - x])
                mirrored = false;
        }
    CHECK(single);
    CHECK(mirrored);
    CHECK(picture.mark[kMiddle][kMiddle]);
    CHECK(!picture.ring[kMiddle][kMiddle]);
}

// The pistol's three skill levels on the 400x240 screen.
static void CheckPistolSizes()
{
    static const float radius[3] = {1.0f / 3.0f, 0.5f * 15.0f / 35.0f, 0.2f};
    static const int reach[3] = {5, 3, 3};
    for (int skill = 0; skill < 3; skill++) {
        Picture picture;
        Lay(64.0f * 0.5f * radius[skill] * 0.5f, 64.0f * (240.0f / 448.0f) * radius[skill] * 0.5f, &picture);
        CheckShape(picture);
        CHECK(Closed(picture));
        // The ring crosses both axes under a white tick, as the sight's does.
        CHECK(picture.ring[kMiddle - reach[skill]][kMiddle] == 1);
        CHECK(picture.ring[kMiddle][kMiddle + reach[skill]] == 1);
        CHECK(picture.mark[kMiddle - reach[skill]][kMiddle]);
        CHECK(picture.mark[kMiddle + reach[skill]][kMiddle]);
        CHECK(picture.mark[kMiddle][kMiddle - reach[skill]]);
        CHECK(picture.mark[kMiddle][kMiddle + reach[skill]]);
        // Nothing white lies between the dot and the ticks.
        for (int step = 1; step < reach[skill]; step++) {
            CHECK(!picture.mark[kMiddle - step][kMiddle]);
            CHECK(!picture.mark[kMiddle][kMiddle + step]);
        }
    }
}

// Every size the cells stand in for keeps the ring whole.
static void CheckAllSizes()
{
    for (float half = 3.0f; half < PORT_CROSSHAIR_SPRITE_HALF; half += 0.03125f) {
        float tall = half * (640.0f / 448.0f) * 0.75f;
        Picture picture;
        Lay(half, tall < PORT_CROSSHAIR_SPRITE_HALF ? tall : half, &picture);
        CheckShape(picture);
        CHECK(Closed(picture));
        Lay(half, half, &picture);
        CheckShape(picture);
        CHECK(Closed(picture));
    }
}

static void CheckSpriteSizes()
{
    Picture picture;
    Lay(PORT_CROSSHAIR_SPRITE_HALF, 12.0f, &picture);
    CHECK(picture.count == 0 && picture.ringCount == 0);
    Lay(12.0f, PORT_CROSSHAIR_SPRITE_HALF, &picture);
    CHECK(picture.count == 0 && picture.ringCount == 0);
    Lay(40.0f, 42.0f, &picture);
    CHECK(picture.count == 0 && picture.ringCount == 0);
    Lay(0.0f, 0.0f, &picture);
    CHECK(picture.count == 0 && picture.ringCount == 0);
}

// The aim cell is the one the aim point lies in.
static void CheckAimCell()
{
    PortCrosshairRect rects[PORT_CROSSHAIR_MAX_RECTS];
    int ringCount = 0;
    int count = PortCrosshairLayout(212.25f, 96.75f, 5.0f, 5.0f, rects, &ringCount);
    CHECK(count > 0);
    if (count > 0) {
        const PortCrosshairRect &dot = rects[count - 1];
        CHECK(dot.left == 212.0f && dot.right == 213.0f && dot.top == 96.0f && dot.bottom == 97.0f);
    }
}

int main()
{
    CheckPistolSizes();
    CheckAllSizes();
    CheckSpriteSizes();
    CheckAimCell();
    if (failures) {
        fprintf(stderr, "%d crosshair check(s) failed\n", failures);
        return 1;
    }
    printf("crosshair checks passed\n");
    return 0;
}
