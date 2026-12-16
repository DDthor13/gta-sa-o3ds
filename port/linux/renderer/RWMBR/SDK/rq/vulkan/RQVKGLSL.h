// PC: the Vulkan backend's shader sources (#4687, #4724), apart from Vulkan itself: the ES2 builder's GLSL ES turned
// into Vulkan GLSL 4.50 (RQVKGLSL.cpp), the swap's pass's sources, and the key of a source's SPIR-V. Nothing here
// includes vulkan.h, so tools/vkspirv.py's host program (port/windows/tools/spirv-sources.cpp) makes the same sources
// at build time, for the SPIR-V table the Windows exes and the Linux builds look their shaders up in (#4724, #5663:
// neither needs shaderc).
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

// a uniform of a shader's block
struct VKUniform
{
    std::string name;
    std::string type;  // float, vec2, vec3, vec4, mat3, mat4 (others are kept but not set)
    unsigned arraySize;  // 0 for none
    unsigned offset;  // in the std140 block
};

// a shader's two stages as Vulkan GLSL, and what the draws need to know of them
struct VKGLSL
{
    std::string vertex, pixel;
    std::vector<VKUniform> uniforms;  // both stages', in one std140 block (binding 0)
    unsigned blockSize;  // the block's end, unpadded
    unsigned attributeMask;  // the VAT_ locations the vertex shader reads
    unsigned samplerMask;  // the texture slots the pixel shader samples
};

namespace vk {

// pCode and vCode, the ES2 builder's GLSL ES 1.00 (RQES2ShaderBuilder.cpp, or a custom shader's), as Vulkan GLSL
void TranslateGLSL(const char *pCode, const char *vCode, VKGLSL &out);

// the swap's pass: a triangle over the viewport, the back buffer through the gamma ramp's table
extern const char presentVertex[];
extern const char presentPixel[];
extern const char presentFxaaPixel[];  // with the port's FXAA (docs/linux-port.md#antialiasing)
extern const char presentSmoothPixel[];  // Smooth Gradients' (#5614, smooth_glsl.h)
extern const char presentSmoothFxaaPixel[];  // the same with the port's FXAA

// a source's SPIR-V's key: a hash of the source, its stage and how it's compiled (the cache on disk's file name, the
// precompiled table's key)
uint64_t SPIRVKey(const std::string &source, bool vertex);

// the precompiled SPIR-V (GTASA_VULKAN_SPIRV_TABLE: written by tools/vkspirv.py), sorted by key: each module is
// `words` words at `offset` in the modules' stream, which spirvPacked holds compressed (#4728): tokens of a word each,
// a literal run (the token's bit 0 clear: token >> 1 words follow as they are) or a copy (bit 0 set: token >> 1 words
// from the next word's distance back in the stream)
struct SPIRVEntry
{
    uint64_t key;
    unsigned offset;
    unsigned words;
};
extern const SPIRVEntry spirvTable[];
extern const unsigned spirvTableSize;
extern const uint32_t spirvPacked[];
extern const unsigned spirvPackedWords;
extern const unsigned spirvStreamWords;

}  // namespace vk
