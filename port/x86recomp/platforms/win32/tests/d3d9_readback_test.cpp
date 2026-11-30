// Exercise GetRenderTargetData through the registered Win32 import.
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>

#include "win32/d3d9_impl.h"
#include "win32/kernel32_state.h"
#include "x86/hle.h"

using namespace recomp;
using namespace recomp::d3d9;

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO)) return 77;
  auto device = std::make_shared<Device>();
  device->gfx = gfx::CreateGpuDevice(nullptr);
  if (!device->gfx) return 77;

  // The Win32 heap survives until process teardown, as in RunProcess.
  g_proc = new Process;
  g_win32 = new Win32Process;
  if (!g_proc->mem.Reserve(32) || !g_proc->mem.Commit(kPebVa, 4096, Prot::RW)) return 1;
  g_proc->vm.Init(&g_proc->mem, 0x10000, kThunkBase);
  InitKernel32State();
  const uint32_t self = com::Publish(device, 0);
  constexpr int size = 8;
  device->gfx->ResetSwapChain(size, size, false);
  auto surface = [&](Surface::Kind kind, uint32_t samples) {
    bool offscreen = kind == Surface::Kind::Offscreen;
    return NewSurface(*device, self, kind, size, size, D3DFMT_A8R8G8B8,
                      offscreen ? 0 : D3DUSAGE_RENDERTARGET,
                      offscreen ? D3DPOOL_SYSTEMMEM : D3DPOOL_DEFAULT, nullptr, samples);
  };
  auto sys = surface(Surface::Kind::Offscreen, 0);
  auto single = surface(Surface::Kind::RenderTarget, 0);
  auto* pixels = G<uint32_t>(com::As<Surface>(sys)->mem);
  const auto stack = HeapAllocProcess(16, true);
  const auto method = hle::ThunkFor("d3d9.dll", "IDirect3DDevice9::GetRenderTargetData");
  auto read = [&](uint32_t src) {
    Ctx c{};
    c.esp = uint32_t(stack);
    Wr32(stack + 4, self);
    Wr32(stack + 8, src);
    Wr32(stack + 12, sys);
    hle::CallThunk(c, method);
    return c.eax;
  };
  constexpr uint32_t sentinel = 0xff112233, color = 0xff4080c0;
  auto all_pixels = [&](uint32_t expected) {
    return std::all_of(pixels, pixels + size * size, [=](uint32_t p) { return p == expected; });
  };
  int failures = 0;
  for (uint32_t samples : {2u, 4u}) {
    auto multi = surface(Surface::Kind::RenderTarget, samples);
    auto ms = com::As<Surface>(multi)->tex;
    auto resolved = com::As<Surface>(single)->tex;
    device->gfx->SetRenderTarget(ms, 0);
    device->gfx->Clear(0, nullptr, 1, color, 1, 0);
    std::fill_n(pixels, size * size, sentinel);
    if (read(multi) != D3DERR_INVALIDCALL || !all_pixels(sentinel)) {
      std::fprintf(stderr, "%ux direct read did not reject and preserve destination\n", samples);
      ++failures;
    }
    gfx::Rect rect{0, 0, size, size};
    device->gfx->StretchRect({ms, 0}, rect, {resolved, 0}, rect, false);
    if (read(single) != D3D_OK || !all_pixels(color)) {
      std::fprintf(stderr, "%ux resolved readback failed\n", samples);
      ++failures;
    }
    device->gfx->SetRenderTarget(0, 0);
    com::Release(multi);
  }
  HeapFreeProcess(stack);
  com::Release(single);
  com::Release(sys);
  com::Release(self);
  return failures ? 1 : 0;
}
