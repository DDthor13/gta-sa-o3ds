#ifndef GTASA_3DS_DRAW_DISTANCE_H
#define GTASA_3DS_DRAW_DISTANCE_H

// task-8.7: optional run-time draw distance scale
// - 1.0 is the desktop behavior
// - read once at start-up from user/draw-distance
#define GTASA_3DS_DRAW_DISTANCE_MIN 0.3f
#define GTASA_3DS_DRAW_DISTANCE_MAX 1.0f
// task-6.116: default LOD distance factor
// - decision-24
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
    // task-6.100: set by a script step
    PORT_DRAW_DISTANCE_SCRIPT
};

// text is the file content, NULL when the file is absent
PortDrawDistanceSource PortDrawDistanceLoad(const char *text);
float PortDrawDistanceScale();
// Log and screen text, for example "0.700 file"
void PortDrawDistanceDescribe(char *text, unsigned size);
// task-6.40: the same number format, for other scale files
bool PortParseDecimal(const char *text, double *value);
// task-6.100: run-time scales for the GPU cost session
// - draw distance from a script, limited to the range
// - model detail: LOD switch distances alone
void PortDrawDistanceSet(float scale);
void PortModelDetailSet(float scale);
float PortModelDetailScale();

#endif
