#ifndef GTASA_3DS_DRAW_DISTANCE_H
#define GTASA_3DS_DRAW_DISTANCE_H

// Optional runtime draw distance scale loaded at startup:
// - 1.0 is the desktop behavior
// - read once at start-up from user/draw-distance
#define GTASA_3DS_DRAW_DISTANCE_MIN 0.3f
#define GTASA_3DS_DRAW_DISTANCE_MAX 1.0f
// Default LOD switch distance factor tuned for handheld resolution.
#define GTASA_3DS_MODEL_DETAIL_DEFAULT 0.65f

enum PortDrawDistanceSource {
    // no file, scale 1.0
    PORT_DRAW_DISTANCE_DEFAULT,
    // file value in range
    PORT_DRAW_DISTANCE_FILE,
    // file value outside the range, limited
    PORT_DRAW_DISTANCE_CLAMPED,
    // file not one decimal number, scale 1.0
    PORT_DRAW_DISTANCE_MALFORMED,
    // Set dynamically by a runtime test script.
    PORT_DRAW_DISTANCE_SCRIPT
};

// text is the file content, NULL when the file is absent
PortDrawDistanceSource PortDrawDistanceLoad(const char *text);
float PortDrawDistanceScale();
// Log and screen text, for example "0.700 file"
void PortDrawDistanceDescribe(char *text, unsigned size);
// Parse decimal scale value using the same format rules.
bool PortParseDecimal(const char *text, double *value);
// Adjust draw distance and model detail scales at runtime:
// - draw distance from a script, limited to the range
// - model detail: LOD switch distances alone
void PortDrawDistanceSet(float scale);
void PortModelDetailSet(float scale);
float PortModelDetailScale();

#endif
