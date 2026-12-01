#pragma once

#include <SDL3/SDL.h>

namespace recomp::gfx {

// Scene passes use FIFA's existing D3D pipeline and vertex-pulling layouts.
// All borrowed pointers stay valid through the enclosing GPU flush.
struct MetalSceneDraw {
  SDL_GPUGraphicsPipeline* pipeline;
  SDL_GPUViewport viewport;
  SDL_Rect scissor;
  SDL_FColor blend;
  Uint32 stencil, first, count;
  Sint32 base;
  bool indexed;
  struct Uniform { const void* data; Uint32 size; };
  Uniform uniforms[2][3];
  Uint32 uniform_count[2];
  SDL_GPUTextureSamplerBinding samplers[2][16];
  Uint32 sampler_count[2];
};

struct MetalPresenter;
MetalPresenter* CreateMetalPresenter(SDL_Window* window);
void DestroyMetalPresenter(MetalPresenter* presenter);
void PresentMetalFrame(MetalPresenter& presenter, SDL_GPUCommandBuffer* cmd,
                       SDL_Window* window, SDL_GPUTexture* front, int width, int height);

void EncodeMetalScene(SDL_GPUCommandBuffer* cmd,
                      const SDL_GPUColorTargetInfo* colors, int color_count,
                      const SDL_GPUDepthStencilTargetInfo* depth, bool stencil,
                      SDL_GPUBuffer* vertices, SDL_GPUBuffer* indices,
                      const MetalSceneDraw* draws, size_t draw_count);

}  // namespace recomp::gfx
