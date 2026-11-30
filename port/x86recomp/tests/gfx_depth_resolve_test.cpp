// Every sample holds a different depth. A depth/stencil-tested draw exposes
// the resolved values as pixels, including whether the destination was stale.
#include <SDL3/SDL.h>

#include <cstdio>
#include "runtime/gfx/device.h"

using namespace recomp;

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO)) return 77;
  auto dev = gfx::CreateGpuDevice(nullptr);
  if (!dev) return 77;
  constexpr int size = 8;
  dev->ResetSwapChain(size, size, false);
  hlsl::Program vs;
  vs.inputs.resize(1);
  vs.glsl = "void main() { gl_Position = r_fetch(0); }";
  hlsl::Program writer;
  writer.stage = hlsl::Stage::Pixel;
  writer.glsl = R"(
    layout(location=0) out vec4 color;
    void main() {
      gl_FragDepth = (gl_FragCoord.x < 4.0 ? 0.2 : 0.55) + 0.13 * float(gl_SampleID);
      color = vec4(0);
    }
  )";
  hlsl::Program probe;
  probe.stage = hlsl::Stage::Pixel;
  probe.glsl = "layout(location=0) out vec4 color; void main() { color = vec4(1); }";
  auto source_ps = dev->CreateShader(writer);
  auto probe_ps = dev->CreateShader(probe);
  auto color = dev->CreateTexture(size, size, 1, gfx::Format::A8R8G8B8, true);
  auto state = gfx::DefaultFfState();
  state.viewport = {0, 0, size, size, 0, 1};
  state.rs[22] = 1;  // no culling
  state.rs[7] = 1;   // depth test
  const float pos[][4] = {{-1,-1,.25f,1}, {3,-1,.25f,1}, {-1,3,.25f,1}};
  gfx::VertexInput input{0, 0, 3};
  gfx::ShaderDraw draw{};
  draw.vs = dev->CreateShader(vs);
  draw.state = &state;
  draw.streams[0] = {reinterpret_cast<const uint8_t*>(pos), sizeof(pos), sizeof(pos[0])};
  draw.inputs = &input;
  draw.input_count = 1;
  draw.prim = 4;
  draw.primitives = 1;

  for (int samples : {2, 4}) {
    gfx::ImageDesc ms;
    ms.w = ms.h = size;
    ms.fmt = gfx::Format::A8R8G8B8;
    ms.color_target = true;
    ms.samples = samples;
    auto mscolor = dev->CreateImage(ms);
    for (auto format : {gfx::Format::D32, gfx::Format::D24S8}) {
      auto src = dev->CreateDepthMs(size, size, format, samples);
      auto dst = dev->CreateDepth(size, size, format);
      if (!mscolor || !src || !dst) return 1;
      bool stencil = format == gfx::Format::D24S8;
      dev->SetRenderTarget(mscolor, src);
      dev->ClearDepth(src, 1, stencil ? 41 : -1, 0);
      state.rs[52] = 0;  // disable stencil test
      state.rs[14] = 1;  // enable depth write
      state.rs[23] = 8;  // ALWAYS
      draw.ps = source_ps;
      dev->DrawShader(draw);
      // Two copies must preserve the source and populate a fresh destination.
      for (int repeat = 0; repeat < 2; ++repeat) {
        dev->ClearDepth(dst, 1, stencil ? 7 : -1, 0);
        if (!dev->CopyDepth(src, dst)) return 1;
        dev->SetRenderTarget(color, dst);
        dev->Clear(0, nullptr, 1, 0xff000000, 1, 0);
        state.rs[14] = 0;
        state.rs[23] = 5;  // GREATER: .25 passes only over .20
        state.rs[52] = stencil;
        state.rs[56] = 3;  // stencil EQUAL
        state.rs[57] = 41;
        state.rs[58] = 255;
        draw.ps = probe_ps;
        dev->DrawShader(draw);
        uint32_t pixels[size][size]{};
        dev->ReadBack({0, 0, size, size}, pixels, size * 4, gfx::Format::A8R8G8B8);
        if (pixels[4][2] != 0xffffffff || pixels[4][6] != 0xff000000) {
          std::fprintf(stderr, "%dx fmt %u iteration %d left=%08x right=%08x\n",
                       samples, unsigned(format), repeat, pixels[4][2], pixels[4][6]);
          return 1;
        }
      }
      dev->SetRenderTarget(color, 0);
      dev->DestroyDepth(dst);
      dev->DestroyDepth(src);
    }
    dev->DestroyTexture(mscolor);
  }
  return 0;
}
