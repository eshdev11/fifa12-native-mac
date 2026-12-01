// Reference pixels for batched D3D9 draw transitions and independent MRT masks.
#include <SDL3/SDL.h>
#include <cstdio>
#include "runtime/gfx/device.h"

using namespace recomp;

static bool pixel(gfx::Device& dev, int x, uint32_t expected) {
  uint32_t actual = 0;
  dev.ReadBack({x, 4, x + 1, 5}, &actual, 4, gfx::Format::A8R8G8B8);
  if (actual == expected) return true;
  std::fprintf(stderr, "x=%d got %08x expected %08x\n", x, actual, expected);
  return false;
}

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
  auto dev = gfx::CreateGpuDevice(nullptr);
  if (!dev) return 1;
  dev->ResetSwapChain(12, 8, false);
  const auto a = dev->CreateTexture(12, 8, 1, gfx::Format::A8R8G8B8, true);
  const auto b = dev->CreateTexture(12, 8, 1, gfx::Format::A8R8G8B8, true);
  if (!a || !b || a == b) return 1;
  dev->SetRenderTarget(a, 0);
  dev->Clear(0, nullptr, 1, 0xff000000, 1, 0);

  auto state = gfx::DefaultFfState();
  state.viewport = {0, 0, 12, 8, 0, 1};
  state.rs[7] = 0;    // depth test
  state.rs[22] = 1;   // no culling
  state.rs[174] = 1;  // scissor
  state.rs[137] = 0;  // lighting
  hlsl::Program vs;
  vs.inputs.resize(1);
  vs.glsl = "void main() { gl_Position = r_fetch(0); }";
  hlsl::Program ps;
  ps.stage = hlsl::Stage::Pixel;
  ps.float_regs = 1;
  ps.glsl = R"(
    layout(R_FLOAT_BINDING) uniform Constants { vec4 tint; };
    layout(location=0) out vec4 color;
    void main() { color = tint; })";
  const float positions[][4] = {{-1,-1,0,1}, {3,-1,0,1}, {-1,3,0,1}};
  gfx::VertexInput input{0, 0, 3};
  gfx::ShaderDraw draw{};
  draw.vs = dev->CreateShader(vs);
  draw.ps = dev->CreateShader(ps);
  draw.state = &state;
  draw.inputs = &input;
  draw.input_count = 1;
  draw.streams[0] = {reinterpret_cast<const uint8_t*>(positions), sizeof positions, sizeof positions[0]};
  draw.prim = 4;
  draw.primitives = 1;
  float tint[][4] = {{1, 0, 0, 1}};
  draw.ps_float = tint;
  state.scissor = {0, 0, 4, 8};
  dev->DrawShader(draw);

  struct Vertex { float x, y, z, rhw; uint32_t diffuse; };
  const Vertex triangle[] = {{0,0,0,1,0xff00ff00}, {32,0,0,1,0xff00ff00}, {0,32,0,1,0xff00ff00}};
  auto fixed = gfx::FfInterleaved(4, 0x044, triangle, sizeof(Vertex)); // XYZRHW | DIFFUSE
  fixed.vertex_count = 3;
  state.tss[0][1] = 2; // SELECTARG1
  state.tss[0][2] = 0; // DIFFUSE
  state.scissor = {4, 0, 8, 8};
  dev->DrawFf(state, fixed);

  state.scissor = {8, 0, 12, 8};
  tint[0][0] = 0;
  tint[0][2] = 1;
  dev->DrawShader(draw);
  if (!pixel(*dev, 2, 0xffff0000) || !pixel(*dev, 6, 0xff00ff00) ||
      !pixel(*dev, 10, 0xff0000ff)) return 1;

  gfx::ColorTarget targets[4]{{a}, {b}};
  dev->SetRenderTargets(targets, 0);
  dev->Clear(0, nullptr, 1, 0xff000000, 1, 0);
  dev->DestroyShader(draw.ps);
  ps.float_regs = 0;
  ps.glsl = R"(
    layout(location=0) out vec4 first;
    layout(location=1) out vec4 second;
    void main() { first = vec4(1,0,1,1); second = vec4(0,1,1,1); })";
  draw.ps = dev->CreateShader(ps);
  state.scissor = {0, 0, 12, 8};
  state.rs[168] = 1; // write red on target 0
  state.rs[190] = 2; // write green on target 1
  dev->DrawShader(draw);
  dev->SetRenderTarget(a, 0);
  if (!pixel(*dev, 6, 0xffff0000)) return 1;
  dev->SetRenderTarget(b, 0);
  if (!pixel(*dev, 6, 0xff00ff00)) return 1;
  dev->SetRenderTarget(0, 0);
  dev->DestroyShader(draw.ps);
  dev->DestroyShader(draw.vs);
  dev->DestroyTexture(a);
  dev->DestroyTexture(b);
  return 0;
}
