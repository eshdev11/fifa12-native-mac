#pragma once
// GLSL to the SDL_GPU backend's shader code at run time: SPIR-V (glslang)
// for Vulkan, and on macOS MSL source from that SPIR-V (SPIRV-Cross, with
// the binding numbers as Metal indices, as the build does for the
// fixed-function shaders).

#include <compare>
#include <cstdint>
#include <string>
#include <vector>

namespace recomp::gfx {

enum class ShaderStage { Vertex, Fragment, Compute };

// False with the compiler's messages in *log.
bool GlslToSpirv(const std::string& glsl, ShaderStage stage, std::vector<uint32_t>* spirv,
                 std::string* log);

// SDL_GPU has no border address mode. Bake these samplers into the Metal
// shader so the hardware applies the border to every filtered mip tap.
struct MetalBorderSampler {
  uint32_t reg, u, v, w, min_filter, mag_filter, mip_filter, anisotropy, min_lod, color;
  auto operator<=>(const MetalBorderSampler&) const = default;
};

#if defined(__APPLE__)
bool SpirvToMsl(const std::vector<uint32_t>& spirv, std::string* msl, std::string* log,
                const std::vector<MetalBorderSampler>& borders = {});
#endif

}  // namespace recomp::gfx
