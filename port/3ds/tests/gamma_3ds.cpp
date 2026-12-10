#include <stdio.h>
#include <stdlib.h>

#include "gamma_table_3ds.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static bool Near(float a, float b) { return fabsf(a - b) < 0.0005f; }

int main()
{
    // The PC's values: default 256, limits 0 and 384
    CHECK(Near(PortGammaExponent(256 / 512.0f), 0.85f));
    CHECK(Near(PortGammaExponent(0.0f), 1.2f));
    CHECK(Near(PortGammaExponent(384 / 512.0f), 0.675f));

    float exponents[] = {1.2f, 1.0f, 0.85f, 0.675f};
    for (unsigned e = 0; e < sizeof(exponents) / sizeof(exponents[0]); e++) {
        int last = -1;
        for (int i = 0; i < 256; i++) {
            int entry = PortGammaEntry(i, exponents[e]);
            CHECK(entry >= 0 && entry <= 255);
            // Never falling
            CHECK(entry >= last);
            last = entry;
        }
        // White stays white
        CHECK(PortGammaEntry(255, exponents[e]) == 255);
    }
    // Exponent 1 changes no level by more than one
    for (int i = 0; i < 256; i++)
        CHECK(abs(PortGammaEntry(i, 1.0f) - i) <= 1);
    // The default lifts the middle: 128/256 to the power 0.85
    CHECK(PortGammaEntry(127, 0.85f) == 141 || PortGammaEntry(127, 0.85f) == 142);
    // The top of the slider lifts it further
    CHECK(PortGammaEntry(127, 0.675f) > PortGammaEntry(127, 0.85f));
    // A dark level gains the most
    CHECK(PortGammaEntry(25, 0.675f) >= 2 * 25);
    printf("gamma_3ds: ok\n");
    return 0;
}
