#include "runtime/gfx/shader_compile.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <mutex>

#if defined(__APPLE__)
#include <spirv_cross/spirv_msl.hpp>
#endif

namespace recomp::gfx {

bool GlslToSpirv(const std::string& glsl, ShaderStage stage, std::vector<uint32_t>* spirv,
                 std::string* log) {
  static std::once_flag once;
  std::call_once(once, [] { glslang::InitializeProcess(); });
  const EShLanguage lang = stage == ShaderStage::Vertex   ? EShLangVertex
                           : stage == ShaderStage::Compute ? EShLangCompute
                                                           : EShLangFragment;
  glslang::TShader sh(lang);
  const char* src = glsl.c_str();
  sh.setStrings(&src, 1);
  sh.setEnvInput(glslang::EShSourceGlsl, lang, glslang::EShClientVulkan, 100);
  // Vulkan 1.1 (the device asks for it): subgroup operations.
  sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
  sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
  const EShMessages msg = EShMessages(EShMsgSpvRules | EShMsgVulkanRules);
  if (!sh.parse(GetDefaultResources(), 450, false, msg)) {
    *log = sh.getInfoLog();
    return false;
  }
  glslang::TProgram prog;
  prog.addShader(&sh);
  if (!prog.link(msg)) {
    *log = prog.getInfoLog();
    return false;
  }
  spirv->clear();
  glslang::GlslangToSpv(*prog.getIntermediate(lang), *spirv);
  return true;
}

#if defined(__APPLE__)
bool SpirvToMsl(const std::vector<uint32_t>& spirv, std::string* msl, std::string* log,
                const std::vector<MetalBorderSampler>& borders) {
  try {
    spirv_cross::CompilerMSL c(spirv);
    spirv_cross::CompilerMSL::Options o = c.get_msl_options();
    o.set_msl_version(2, 1);
    o.enable_decoration_binding = true;
    o.enable_clip_distance_user_varying = false;
    c.set_msl_options(o);
    using namespace spirv_cross;
    auto address = [](uint32_t mode) {
      switch (mode) {
        case 2: case 5: return MSL_SAMPLER_ADDRESS_MIRRORED_REPEAT;
        case 3: return MSL_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        case 4: return MSL_SAMPLER_ADDRESS_CLAMP_TO_BORDER;
        default: return MSL_SAMPLER_ADDRESS_REPEAT;
      }
    };
    for (const auto& b : borders) {
      MSLConstexprSampler sampler;
      sampler.s_address = address(b.u);
      sampler.t_address = address(b.v);
      sampler.r_address = address(b.w);
      sampler.min_filter = b.min_filter >= 2 ? MSL_SAMPLER_FILTER_LINEAR : MSL_SAMPLER_FILTER_NEAREST;
      sampler.mag_filter = b.mag_filter >= 2 ? MSL_SAMPLER_FILTER_LINEAR : MSL_SAMPLER_FILTER_NEAREST;
      sampler.mip_filter = b.mip_filter >= 2 ? MSL_SAMPLER_MIP_FILTER_LINEAR
                           : b.mip_filter == 1 || b.min_lod ? MSL_SAMPLER_MIP_FILTER_NEAREST
                                                            : MSL_SAMPLER_MIP_FILTER_NONE;
      sampler.lod_clamp_enable = b.min_lod != 0;
      sampler.lod_clamp_min = float(b.min_lod);
      sampler.lod_clamp_max = b.mip_filter ? 1000.0f : float(b.min_lod);
      sampler.anisotropy_enable = b.anisotropy > 1;
      sampler.max_anisotropy = int(b.anisotropy);
      sampler.border_color = b.color == 0xffffffff ? MSL_SAMPLER_BORDER_COLOR_OPAQUE_WHITE
                             : b.color == 0xff000000 ? MSL_SAMPLER_BORDER_COLOR_OPAQUE_BLACK
                                                     : MSL_SAMPLER_BORDER_COLOR_TRANSPARENT_BLACK;
      c.remap_constexpr_sampler_by_binding(0, b.reg, sampler);
    }
    *msl = c.compile();
  } catch (const std::exception& e) {
    *log = e.what();
    return false;
  }
  return true;
}
#endif

}  // namespace recomp::gfx
