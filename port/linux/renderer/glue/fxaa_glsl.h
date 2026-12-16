// The port's FXAA (docs/linux-port.md#antialiasing): not PC's, which has none, but a port-only setting, off by default
// (sa.ini's FXAA, $GTASA_PORT_FXAA). Both backends run it in their swap's pass, as the back buffer goes to the
// window through PC's gamma ramp: rwmbr_gl.cpp's (GLSL ES 1.00) and rq/vulkan's present shader (GLSL 450).
//
// Timothy Lottes' FXAA in its compact form (the edge's direction from the luma of the four diagonal neighbours, two
// and four taps along it, the four's result kept unless it leaves the neighbourhood's luma range), with FXAA 3's
// local contrast test first, so flat areas and texture detail below it keep their pixels. A source defines
// FXAA_TEX(uv), the scene's colour at uv (bilinear), before it; Fxaa takes uv and the size of a texel in uv.
#pragma once

#define PORT_FXAA_GLSL \
    "vec3 Fxaa(vec2 uv, vec2 texel)\n" \
    "{\n" \
    "    vec3 m = FXAA_TEX(uv).rgb;\n" \
    "    vec3 nw = FXAA_TEX(uv + vec2(-1.0, -1.0) * texel).rgb;\n" \
    "    vec3 ne = FXAA_TEX(uv + vec2(1.0, -1.0) * texel).rgb;\n" \
    "    vec3 sw = FXAA_TEX(uv + vec2(-1.0, 1.0) * texel).rgb;\n" \
    "    vec3 se = FXAA_TEX(uv + vec2(1.0, 1.0) * texel).rgb;\n" \
    "    vec3 weights = vec3(0.299, 0.587, 0.114);\n" \
    "    float lm = dot(m, weights);\n" \
    "    float lnw = dot(nw, weights);\n" \
    "    float lne = dot(ne, weights);\n" \
    "    float lsw = dot(sw, weights);\n" \
    "    float lse = dot(se, weights);\n" \
    "    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));\n" \
    "    float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));\n" \
    "    if (lmax - lmin < max(0.0312, lmax * 0.125))\n" \
    "        return m;\n" \
    "    vec2 dir = vec2((lsw + lse) - (lnw + lne), (lnw + lsw) - (lne + lse));\n" \
    "    float reduce = max((lnw + lne + lsw + lse) * (0.25 / 8.0), 1.0 / 128.0);\n" \
    "    float scale = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);\n" \
    "    dir = clamp(dir * scale, vec2(-8.0), vec2(8.0)) * texel;\n" \
    "    vec3 a = 0.5 * (FXAA_TEX(uv + dir * (1.0 / 3.0 - 0.5)).rgb + FXAA_TEX(uv + dir * (2.0 / 3.0 - 0.5)).rgb);\n" \
    "    vec3 b = a * 0.5 + 0.25 * (FXAA_TEX(uv - dir * 0.5).rgb + FXAA_TEX(uv + dir * 0.5).rgb);\n" \
    "    float lb = dot(b, weights);\n" \
    "    if (lb < lmin || lb > lmax)\n" \
    "        return a;\n" \
    "    return b;\n" \
    "}\n"
