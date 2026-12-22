#ifndef GTASA_3DS_CROSSHAIR_H
#define GTASA_3DS_CROSSHAIR_H

#include <math.h>

// Free-aim crosshair on whole screen cells, in the proportions of the 64-texel sight quarter:
// - a ring 4 texels wide, 58 texels from the aim point
// - four ticks across the ring, between 51 and 64 texels out
// - a dot on the aim point
// It stands in for the sprite while the ring is thinner than one cell.
const float PORT_CROSSHAIR_SPRITE_HALF = 16.0f;
// Farthest ring cell from the middle cell below that size.
const int PORT_CROSSHAIR_REACH = 14;
const int PORT_CROSSHAIR_ROWS = PORT_CROSSHAIR_REACH * 2 + 1;
const int PORT_CROSSHAIR_MARKS = 5;
const int PORT_CROSSHAIR_MAX_RECTS = PORT_CROSSHAIR_ROWS * 2 + PORT_CROSSHAIR_MARKS;
// Opacity of the ring's black in the sight texture.
const int PORT_CROSSHAIR_RING_ALPHA = 136;

struct PortCrosshairRect {
    float left, top, right, bottom;
};

// Nearest whole cell to a distance from the middle cell.
inline int PortCrosshairCell(float distance)
{
    return (int)floorf(distance + 0.5f);
}

// Cells of one axis that a tick covers, the ring's own cell included.
inline void PortCrosshairTick(float half, int reach, int *first, int *last)
{
    *first = (int)ceilf(half * (51.0f / 64.0f));
    *last = (int)ceilf(half) - 1;
    if (*first > reach)
        *first = reach;
    if (*last < reach)
        *last = reach;
}

// Lay the crosshair out around an aim point for a halfX by halfY quarter.
// The first *ringCount rectangles are the ring, the rest the four ticks and the dot.
// Returns the rectangle count, or 0 when the sprite's own strokes are wide enough.
inline int PortCrosshairLayout(float aimX, float aimY, float halfX, float halfY, PortCrosshairRect *rects,
                               int *ringCount)
{
    const float ringMiddle = 58.0f / 64.0f;
    *ringCount = 0;
    if (halfX <= 0.0f || halfY <= 0.0f || halfX >= PORT_CROSSHAIR_SPRITE_HALF || halfY >= PORT_CROSSHAIR_SPRITE_HALF)
        return 0;
    float radiusX = halfX * ringMiddle;
    float radiusY = halfY * ringMiddle;
    int reachX = PortCrosshairCell(radiusX);
    int reachY = PortCrosshairCell(radiusY);

    // Each column's nearest row and each row's nearest column close a thin ring.
    unsigned rows[PORT_CROSSHAIR_ROWS];
    for (int row = 0; row < PORT_CROSSHAIR_ROWS; row++)
        rows[row] = 0;
    for (int pass = 0; pass < 2; pass++) {
        int reach = pass ? reachY : reachX;
        float along = pass ? radiusY : radiusX;
        float across = pass ? radiusX : radiusY;
        for (int step = 0; step <= reach; step++) {
            float rest = 1.0f - ((float)step / along) * ((float)step / along);
            int other = rest > 0.0f ? PortCrosshairCell(across * sqrtf(rest)) : 0;
            int column = pass ? other : step;
            int row = pass ? step : other;
            unsigned bits = (1u << (PORT_CROSSHAIR_REACH + column)) | (1u << (PORT_CROSSHAIR_REACH - column));
            rows[PORT_CROSSHAIR_REACH + row] |= bits;
            rows[PORT_CROSSHAIR_REACH - row] |= bits;
        }
    }

    float cellX = floorf(aimX);
    float cellY = floorf(aimY);
    int count = 0;
    for (int row = 0; row < PORT_CROSSHAIR_ROWS; row++) {
        float top = cellY + (float)(row - PORT_CROSSHAIR_REACH);
        for (int column = 0; column < PORT_CROSSHAIR_ROWS; column++) {
            if (!(rows[row] & (1u << column)))
                continue;
            int end = column;
            while (end + 1 < PORT_CROSSHAIR_ROWS && (rows[row] & (1u << (end + 1))))
                end++;
            float left = cellX + (float)(column - PORT_CROSSHAIR_REACH);
            float right = cellX + (float)(end - PORT_CROSSHAIR_REACH + 1);
            // A run under an equal run of the row above extends that rectangle.
            int same = -1;
            for (int i = 0; i < count; i++)
                if (rects[i].left == left && rects[i].right == right && rects[i].bottom == top)
                    same = i;
            if (same >= 0) {
                rects[same].bottom = top + 1.0f;
            } else if (count < PORT_CROSSHAIR_MAX_RECTS - PORT_CROSSHAIR_MARKS) {
                rects[count].left = left;
                rects[count].top = top;
                rects[count].right = right;
                rects[count].bottom = top + 1.0f;
                count++;
            }
            column = end;
        }
    }
    *ringCount = count;

    int first, last;
    PortCrosshairTick(halfY, reachY, &first, &last);
    for (int side = 0; side < 2; side++) {
        rects[count].left = cellX;
        rects[count].right = cellX + 1.0f;
        rects[count].top = cellY + (float)(side ? first : -last);
        rects[count].bottom = cellY + (float)(side ? last : -first) + 1.0f;
        count++;
    }
    PortCrosshairTick(halfX, reachX, &first, &last);
    for (int side = 0; side < 2; side++) {
        rects[count].left = cellX + (float)(side ? first : -last);
        rects[count].right = cellX + (float)(side ? last : -first) + 1.0f;
        rects[count].top = cellY;
        rects[count].bottom = cellY + 1.0f;
        count++;
    }
    rects[count].left = cellX;
    rects[count].top = cellY;
    rects[count].right = cellX + 1.0f;
    rects[count].bottom = cellY + 1.0f;
    return count + 1;
}

// Draw the cell crosshair around an aim point for a halfX by halfY quarter.
// Returns false, drawing nothing, when the sprite should be drawn instead.
bool PortHudDrawCrosshair(float aimX, float aimY, float halfX, float halfY);

#endif
