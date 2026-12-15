#ifndef GTASA_LOCAL_LIGHTS_3DS_H
#define GTASA_LOCAL_LIGHTS_3DS_H

#include <math.h>
#include <string.h>

// Three local lights occupy nine uniform float4 vectors on GPU.
const int PORT_MAX_LOCALS = 3;

struct PortLocalLight {
    // Camera position, inverse radius
    float position[4];
    // Camera spot direction, cone scale
    float direction[4];
    // Diffuse colour, cone offset
    float color[4];
};

inline float PortLocalDot(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline void PortLocalCone(bool hard, float angle, float *scale, float *offset)
{
    if (angle == 0.0f) {
        *scale = 0.0f;
        *offset = 1.0f;
        return;
    }
    float cosine = cosf(angle);
    if (hard || cosine >= 0.999f) {
        *scale = 1000.0f;
        *offset = -1000.0f * cosine;
    } else {
        *scale = 1.0f / (1.0f - cosine);
        *offset = -cosine * *scale;
    }
}

// PC all-in-one arithmetic, with a finite zero-distance clamp
inline float PortLocalLightFactor(const PortLocalLight &light, const float vertex[3], const float normal[3])
{
    float delta[3];
    for (int i = 0; i < 3; i++)
        delta[i] = vertex[i] - light.position[i];
    float distanceSquared = PortLocalDot(delta, delta);
    if (distanceSquared < 0.000001f)
        distanceSquared = 0.000001f;
    float inverseDistance = 1.0f / sqrtf(distanceSquared);
    float range = inverseDistance - light.position[3];
    if (range < 0.0f)
        range = 0.0f;
    float diffuse = -PortLocalDot(normal, delta);
    if (diffuse < 0.0f)
        diffuse = 0.0f;
    float unit[3] = {delta[0] * inverseDistance, delta[1] * inverseDistance, delta[2] * inverseDistance};
    float cone = light.direction[3] * PortLocalDot(light.direction, unit) + light.color[3];
    if (cone < 0.0f)
        cone = 0.0f;
    return diffuse * range * cone;
}

inline void PortCameraVector(const float view[3][3], const float input[3], float output[3])
{
    float source[3] = {input[0], input[1], input[2]};
    for (int i = 0; i < 3; i++)
        output[i] = view[i][0] * source[0] + view[i][1] * source[1] + view[i][2] * source[2];
}

inline void PortCameraPoint(const float view[3][3], const float origin[3], const float input[3], float output[3])
{
    float relative[3] = {input[0] - origin[0], input[1] - origin[1], input[2] - origin[2]};
    PortCameraVector(view, relative, output);
}

inline void PortLocalCross(const float *a, const float *b, float *out)
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

// Rows of (view * model)^-T; identity for a singular matrix
inline void PortCameraNormalMatrix(const float view[3][3], const float model[3][3], float output[3][3])
{
    float a[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            a[i][j] = view[i][0] * model[0][j] + view[i][1] * model[1][j] + view[i][2] * model[2][j];
    float cross[3][3];
    PortLocalCross(a[1], a[2], cross[0]);
    PortLocalCross(a[2], a[0], cross[1]);
    PortLocalCross(a[0], a[1], cross[2]);
    float determinant = PortLocalDot(a[0], cross[0]);
    if (determinant == 0.0f) {
        memset(output, 0, 3 * sizeof(output[0]));
        for (int i = 0; i < 3; i++)
            output[i][i] = 1.0f;
        return;
    }
    float invDeterminant = 1.0f / determinant;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            output[i][j] = cross[i][j] * invDeterminant;
}

inline void PortAppendLocal(PortLocalLight *lights, int &count, int &dropped, const PortLocalLight &light)
{
    if (count < PORT_MAX_LOCALS)
        lights[count++] = light;
    else
        dropped++;
}

#endif
