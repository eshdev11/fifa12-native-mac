// Read back the same D3D9 pixel shader with changing address modes and mip levels.
#include <SDL3/SDL.h>

#include <cstdio>
#include "runtime/gfx/device.h"

using namespace recomp;

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO)) return 77;
  auto device = gfx::CreateGpuDevice(nullptr);
  if (!device) return 77;
  device->ResetSwapChain(8, 8, false);
  auto target = device->CreateTexture(8, 8, 1, gfx::Format::A8R8G8B8, true);
  device->SetRenderTarget(target, 0);

  hlsl::Program vs;
  vs.inputs.resize(1);
  vs.glsl = "void main() { gl_Position = r_fetch(0); }";
  hlsl::Program ps;
  ps.stage = hlsl::Stage::Pixel;
  ps.samplers.push_back({9, hlsl::ParamType::Sampler2D});
  ps.float_regs = 1;
  ps.glsl = R"(
    layout(R_FLOAT_BINDING) uniform Constants { vec4 probe; };
    layout(R_SAMPLER_BINDING(9)) uniform sampler2D digit;
    layout(location=0) out vec4 pixel;
    // ReadBack returns opaque pixels. Carry sampled alpha in blue.
    void main() { pixel = vec4(textureLod(digit, probe.xy, probe.z).rga, 1.0); }
  )";

  auto texture = device->CreateTexture(2, 2, 2, gfx::Format::A8R8G8B8, false);
  uint32_t top[] = {0xff00ff00, 0xff00ffff, 0xff00ff00, 0xff00ffff};
  uint32_t small = 0xffff0000;
  device->UpdateTexture(texture, 0, {0, 0, 2, 2}, top, 8);
  device->UpdateTexture(texture, 1, {0, 0, 1, 1}, &small, 4);
  auto state = gfx::DefaultFfState();
  state.viewport = {0, 0, 8, 8, 0, 1};
  state.rs[22] = 1;
  state.rs[7] = 0;
  state.rs[168] = 15;
  const float pos[][4] = {{-1,-1,0,1}, {3,-1,0,1}, {-1,3,0,1}};
  gfx::VertexInput input{0, 0, 3};
  uint32_t samplers[20][14]{};
  auto& s = samplers[9];
  s[1] = s[3] = 3;
  s[5] = s[6] = s[7] = 2;
  gfx::ShaderDraw draw{};
  draw.vs = device->CreateShader(vs);
  draw.ps = device->CreateShader(ps);
  draw.state = &state;
  draw.streams[0] = {reinterpret_cast<const uint8_t*>(pos), sizeof(pos), sizeof(pos[0])};
  draw.inputs = &input;
  draw.input_count = 1;
  draw.prim = 4;
  draw.primitives = 1;
  draw.textures[9] = texture;
  draw.sampler_states = samplers;
  int failures = 0;
  auto probe = [&](uint32_t mode, uint32_t border, float u, float v, float lod, uint32_t expected) {
    s[2] = mode;
    s[4] = border;
    float constants[][4] = {{u, v, lod, 0}};
    draw.ps_float = constants;
    device->Clear(0, nullptr, 1, 0xff112233, 1, 0);
    device->DrawShader(draw);
    uint32_t pixel = 0;
    device->ReadBack({4, 4, 5, 5}, &pixel, 4, gfx::Format::A8R8G8B8);
    if (pixel != expected) {
      std::fprintf(stderr, "mode %u border %08x uv %.2f %.2f mip %.1f: got %08x, expected %08x\n",
                   mode, border, u, v, lod, pixel, expected);
      ++failures;
    }
  };
  probe(3, 0, .5f, 4, 1, 0xffff00ff);  // CLAMP stretches the last row
  probe(4, 0, .5f, 4, 1, 0xff000000);
  probe(4, 0, .5f, 1, 1, 0xff800080);  // half edge, half transparent border
  probe(4, 0, 4, .5f, 0, 0xff00ffff);  // U still clamps
  probe(4, 0, .5f, .5f, .5f, 0xff8080ff);  // trilinear between the two levels
  probe(4, 0xffffffff, .5f, 4, 1, 0xffffffff);
  probe(4, 0xff000000, .5f, 4, 1, 0xff0000ff);
  probe(3, 0, .5f, 4, 1, 0xffff00ff);
  device->DestroyShader(draw.ps);
  device->DestroyShader(draw.vs);
  return failures ? 1 : 0;
}
