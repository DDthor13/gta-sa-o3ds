#include "../source/dxt_3ds.h"

#include <stdio.h>

static int failures;

static void CheckPixel(const char *name, const unsigned char pixel[4], int red, int green, int blue, int alpha)
{
    if (pixel[0] != red || pixel[1] != green || pixel[2] != blue || pixel[3] != alpha) {
        fprintf(stderr, "%s: got %u,%u,%u,%u expected %d,%d,%d,%d\n", name, pixel[0], pixel[1], pixel[2], pixel[3], red,
                green, blue, alpha);
        failures++;
    }
}

static void CheckThreeColor(bool punchThrough)
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {255, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0xf800, false, punchThrough, colors);
    CheckPixel("three-color midpoint", colors[2], 131, 0, 0, 255);
    CheckPixel(punchThrough ? "punch-through index 3" : "opaque index 3", colors[3], 0, 0, 0,
               punchThrough ? 0 : 255);
}

static void CheckFourColorTruncation()
{
    unsigned char colors[4][4] = {
        {255, 0, 0, 255}, {8, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0xf800, 0x0800, false, false, colors);
    CheckPixel("four-color first interpolation", colors[2], 172, 0, 0, 255);
    CheckPixel("four-color second interpolation", colors[3], 90, 0, 0, 255);
}

static void CheckSharedFourColor()
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {255, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0xf800, true, false, colors);
    CheckPixel("shared four-color first interpolation", colors[2], 90, 0, 0, 255);
    CheckPixel("shared four-color second interpolation", colors[3], 172, 0, 0, 255);
}

static void CheckEqualEndpoints()
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {8, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0x0800, false, false, colors);
    CheckPixel("equal DXT1 midpoint", colors[2], 8, 0, 0, 255);
    CheckPixel("equal DXT1 index 3", colors[3], 0, 0, 0, 255);

    PortDxtInterpolate(0x0800, 0x0800, true, false, colors);
    CheckPixel("equal shared midpoint", colors[2], 8, 0, 0, 255);
    CheckPixel("equal shared index 3", colors[3], 8, 0, 0, 255);
}

int main()
{
    CheckThreeColor(false);
    CheckThreeColor(true);
    CheckFourColorTruncation();
    CheckSharedFourColor();
    CheckEqualEndpoints();
    if (failures)
        return 1;
    printf("dxt color ok\n");
    return 0;
}
