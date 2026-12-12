// Display Setup > Advanced's Smooth Gradients (#5614): not PC's, a port's setting, on by default. On, the back buffer
// and the camera textures are 16 bits a channel (unorm, so they clamp at every write as PC's 8-bit ones do) where the
// device has such targets, and the swap's pass, which takes the back buffer through PC's gamma ramp to the window,
// reads the ramp at 16 bits, between its entries, and dithers its 8-bit output by up to a level (triangular noise, the
// same for the three channels, so it doesn't tint). Off, the swap's pass is the 8-bit one, unchanged. rwmbr_gl.cpp's
// swap (GLSL ES 1.00) and rq/vulkan's present shader (GLSL 450, which Metal's swap compiles to MSL too) use this.
//
// A source defines TABLE_TEX(uv), the ramp's table at uv (nearest), before it: a 256x2 RGBA8 texture, each entry's
// 16-bit value's high byte in its first row and its low byte in its second (rwmbr_os.cpp's
// PortRendererGetGammaRamp16), which every device samples. PortSmoothOutput takes the scene's colour and the pixel's
// window position, and gives what's written.
#pragma once

#define PORT_SMOOTH_GLSL \
    "vec3 PortRampEntry(float i)\n" \
    "{\n" \
    "    float u = (i + 0.5) / 256.0;\n" \
    "    vec3 high = floor(TABLE_TEX(vec2(u, 0.25)).rgb * 255.0 + 0.5);\n" \
    "    vec3 low = floor(TABLE_TEX(vec2(u, 0.75)).rgb * 255.0 + 0.5);\n" \
    "    return (high * 256.0 + low) / 65535.0;\n" \
    "}\n" \
    "vec3 PortRamp(vec3 c)\n" \
    "{\n" \
    "    vec3 x = clamp(c, 0.0, 1.0) * 255.0;\n" \
    "    vec3 i = floor(x);\n" \
    "    vec3 f = x - i;\n" \
    "    vec3 j = min(i + 1.0, vec3(255.0));\n" \
    "    vec3 r;\n" \
    "    r.r = mix(PortRampEntry(i.r).r, PortRampEntry(j.r).r, f.r);\n" \
    "    r.g = mix(PortRampEntry(i.g).g, PortRampEntry(j.g).g, f.g);\n" \
    "    r.b = mix(PortRampEntry(i.b).b, PortRampEntry(j.b).b, f.b);\n" \
    "    return r;\n" \
    "}\n" \
    "float PortDitherNoise(vec2 p)\n" \
    "{\n" \
    "    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));\n" \
    "}\n" \
    "vec3 PortSmoothOutput(vec3 c, vec2 position)\n" \
    "{\n" \
    "    float n = PortDitherNoise(position) + PortDitherNoise(position + vec2(47.0, 17.0)) - 1.0;\n" \
    "    return PortRamp(c) + n / 255.0;\n" \
    "}\n"
