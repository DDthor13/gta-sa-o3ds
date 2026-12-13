#include "draw_distance_3ds.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool Near(float a, float b)
{
    float d = a - b;
    return d < 0.00001f && d > -0.00001f;
}

static PortDrawDistanceSource Load(const char *text, float expected)
{
    PortDrawDistanceSource source = PortDrawDistanceLoad(text);
    CHECK(Near(PortDrawDistanceScale(), expected));
    return source;
}

static void CheckDefaults()
{
    // before any load, and for an absent file, behavior is unchanged
    CHECK(PortDrawDistanceScale() == 1.0f);
    CHECK(Load(NULL, 1.0f) == PORT_DRAW_DISTANCE_DEFAULT);
}

static void CheckValues()
{
    CHECK(Load("0.7", 0.7f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("0.5\n", 0.5f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("  0.55 \r\n", 0.55f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("\t.6", 0.6f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("1", 1.0f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("1.", 1.0f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("1.0", 1.0f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("0.30", 0.3f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("0.725", 0.725f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("0.7000000000001", 0.7f) == PORT_DRAW_DISTANCE_FILE);
}

static void CheckRange()
{
    CHECK(Load("0.299", 0.3f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("0", 0.3f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("0.0", 0.3f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("1.001", 1.0f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("1.8", 1.0f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("25", 1.0f) == PORT_DRAW_DISTANCE_CLAMPED);
    CHECK(Load("99999999999999999999999", 1.0f) == PORT_DRAW_DISTANCE_CLAMPED);
}

static void CheckMalformed()
{
    const char *bad[] = {"",        " ",      "\n",     ".",       "abc",       "0.5x",   "0.5 0.6", "0.5\n0.6",
                         "-0.5",    "+0.5",   "1e-1",   "0x1",     "0,5",       "0.5.5",  "nan",     "inf",
                         "0.7 # x", "\xEF\xBB\xBF" "0.7", "- 0.5",   "0..5"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        PortDrawDistanceSource source = Load(bad[i], 1.0f);
        if (source != PORT_DRAW_DISTANCE_MALFORMED)
            fprintf(stderr, "case %u not malformed: '%s'\n", i, bad[i]);
        CHECK(source == PORT_DRAW_DISTANCE_MALFORMED);
    }
    // a bad file does not keep an earlier value
    CHECK(Load("0.5", 0.5f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load("fast", 1.0f) == PORT_DRAW_DISTANCE_MALFORMED);
    CHECK(Load("0.5", 0.5f) == PORT_DRAW_DISTANCE_FILE);
    CHECK(Load(NULL, 1.0f) == PORT_DRAW_DISTANCE_DEFAULT);
}

static void CheckDescription()
{
    char text[48];
    PortDrawDistanceLoad("0.7");
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "0.700 file") == 0);
    PortDrawDistanceLoad("0.725");
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "0.725 file") == 0);
    PortDrawDistanceLoad("0.1");
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "0.300 clamped") == 0);
    PortDrawDistanceLoad("2");
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "1.000 clamped") == 0);
    PortDrawDistanceLoad("x");
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "1.000 malformed") == 0);
    PortDrawDistanceLoad(NULL);
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "1.000 default") == 0);
    // a short buffer is cut, not overrun
    char small[6];
    memset(small, 'x', sizeof(small));
    PortDrawDistanceDescribe(small, 5);
    CHECK(small[4] == '\0' && small[5] == 'x');
}

// Verify script scale overrides clamp within valid draw distance range
static void CheckScriptScales()
{
    char text[32];
    PortDrawDistanceSet(0.5f);
    CHECK(Near(PortDrawDistanceScale(), 0.5f));
    PortDrawDistanceDescribe(text, sizeof(text));
    CHECK(strcmp(text, "0.500 script") == 0);
    PortDrawDistanceSet(0.1f);
    CHECK(Near(PortDrawDistanceScale(), GTASA_3DS_DRAW_DISTANCE_MIN));
    PortDrawDistanceSet(2.0f);
    CHECK(Near(PortDrawDistanceScale(), GTASA_3DS_DRAW_DISTANCE_MAX));
    // Verify model detail scale defaults to 0.65 and clamps cleanly
    CHECK(PortModelDetailScale() == GTASA_3DS_MODEL_DETAIL_DEFAULT);
    CHECK(Near(PortModelDetailScale(), 0.65f));
    PortModelDetailSet(0.4f);
    CHECK(Near(PortModelDetailScale(), 0.4f));
    PortModelDetailSet(0.0f);
    CHECK(Near(PortModelDetailScale(), GTASA_3DS_DRAW_DISTANCE_MIN));
    PortModelDetailSet(1.0f);
    CHECK(Load(NULL, 1.0f) == PORT_DRAW_DISTANCE_DEFAULT);
}

int main()
{
    CheckDefaults();
    CheckValues();
    CheckRange();
    CheckMalformed();
    CheckDescription();
    CheckScriptScales();
    if (failures)
        return 1;
    printf("draw distance parser ok\n");
    return 0;
}
