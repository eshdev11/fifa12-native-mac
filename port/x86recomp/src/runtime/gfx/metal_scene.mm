#include "runtime/gfx/metal_scene.h"
#include "runtime/log.h"
#import <Metal/Metal.h>

extern "C" {
id<MTLCommandBuffer> FifaMetalCommand(SDL_GPUCommandBuffer*);
id<MTLTexture> FifaMetalTexture(SDL_GPUCommandBuffer*, SDL_GPUTexture*);
id<MTLBuffer> FifaMetalBuffer(SDL_GPUCommandBuffer*, SDL_GPUBuffer*);
id<MTLSamplerState> FifaMetalSampler(SDL_GPUSampler*);
MTLPrimitiveType FifaMetalBindPipeline(id<MTLRenderCommandEncoder>, SDL_GPUGraphicsPipeline*);
}

namespace recomp::gfx {

void EncodeMetalScene(SDL_GPUCommandBuffer* cmd,
                      const SDL_GPUColorTargetInfo* colors, int color_count,
                      const SDL_GPUDepthStencilTargetInfo* depth, bool stencil,
                      SDL_GPUBuffer* vertices, SDL_GPUBuffer* indices,
                      const MetalSceneDraw* draws, size_t draw_count) {
  @autoreleasepool {
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    for (int i = 0; i < color_count; ++i) {
      const auto& c = colors[i];
      auto a = pass.colorAttachments[i];
      a.texture = FifaMetalTexture(cmd, c.texture);
      a.level = c.mip_level;
      a.loadAction = c.load_op == SDL_GPU_LOADOP_CLEAR ? MTLLoadActionClear : MTLLoadActionLoad;
      a.storeAction = MTLStoreActionStore;
      a.clearColor = MTLClearColorMake(c.clear_color.r, c.clear_color.g, c.clear_color.b, c.clear_color.a);
    }
    if (depth) {
      auto a = pass.depthAttachment;
      a.texture = FifaMetalTexture(cmd, depth->texture);
      a.slice = depth->layer;
      a.loadAction = depth->load_op == SDL_GPU_LOADOP_CLEAR ? MTLLoadActionClear : MTLLoadActionLoad;
      a.storeAction = MTLStoreActionStore;
      a.clearDepth = depth->clear_depth;
      if (stencil) {
        auto s = pass.stencilAttachment;
        s.texture = a.texture;
        s.slice = depth->layer;
        s.loadAction = depth->stencil_load_op == SDL_GPU_LOADOP_CLEAR ? MTLLoadActionClear : MTLLoadActionLoad;
        s.storeAction = MTLStoreActionStore;
        s.clearStencil = depth->clear_stencil;
      }
    }
    auto command = FifaMetalCommand(cmd);
    auto encoder = [command renderCommandEncoderWithDescriptor:pass];
    if (!encoder) FatalF("gfx: failed to begin native Metal scene pass");
    encoder.label = @"FIFA D3D scene";
    id<MTLBuffer> vb = vertices ? FifaMetalBuffer(cmd, vertices) : nil;
    id<MTLBuffer> ib = indices ? FifaMetalBuffer(cmd, indices) : nil;
    SDL_GPUGraphicsPipeline* bound = nullptr;
    MTLPrimitiveType primitive = MTLPrimitiveTypeTriangle;
    SDL_GPUTextureSamplerBinding sampled[2][16]{};
    MetalSceneDraw::Uniform constants[2][3]{};
    Uint32 storage_slot = ~0u;
    for (size_t n = 0; n < draw_count; ++n) {
      const auto& d = draws[n];
      if (bound != d.pipeline) {
        primitive = FifaMetalBindPipeline(encoder, d.pipeline);
        bound = d.pipeline;
      }
      const auto& v = d.viewport;
      [encoder setViewport:MTLViewport{v.x, v.y, v.w, v.h, v.min_depth, v.max_depth}];
      const auto& s = d.scissor;
      [encoder setScissorRect:MTLScissorRect{NSUInteger(s.x), NSUInteger(s.y), NSUInteger(s.w), NSUInteger(s.h)}];
      [encoder setStencilReferenceValue:d.stencil];
      [encoder setBlendColorRed:d.blend.r green:d.blend.g blue:d.blend.b alpha:d.blend.a];
      // SPIRV-Cross places the vertex-pulling buffer after the uniform slots.
      if (storage_slot != d.uniform_count[0]) {
        storage_slot = d.uniform_count[0];
        [encoder setVertexBuffer:vb offset:0 atIndex:storage_slot];
        if (storage_slot < 3) constants[0][storage_slot] = {};
      }
      for (int stage = 0; stage < 2; ++stage) {
        for (Uint32 i = 0; i < d.uniform_count[stage]; ++i) {
          const auto& u = d.uniforms[stage][i];
          auto& last = constants[stage][i];
          if (last.data == u.data && last.size == u.size) continue;
          last = u;
          if (u.size <= 4096) {
            if (stage) [encoder setFragmentBytes:u.data length:u.size atIndex:i];
            else [encoder setVertexBytes:u.data length:u.size atIndex:i];
          } else {
            auto buffer = [command.device newBufferWithBytes:u.data length:u.size options:MTLResourceStorageModeShared];
            if (!buffer) FatalF("gfx: could not allocate Metal shader constants");
            if (stage) [encoder setFragmentBuffer:buffer offset:0 atIndex:i];
            else [encoder setVertexBuffer:buffer offset:0 atIndex:i];
          }
        }
        for (Uint32 i = 0; i < d.sampler_count[stage]; ++i) {
          const auto& binding = d.samplers[stage][i];
          auto& last = sampled[stage][i];
          if (binding.texture == last.texture && binding.sampler == last.sampler) continue;
          last = binding;
          auto tex = FifaMetalTexture(cmd, binding.texture);
          auto smp = FifaMetalSampler(binding.sampler);
          if (stage) {
            [encoder setFragmentTexture:tex atIndex:i];
            [encoder setFragmentSamplerState:smp atIndex:i];
          } else {
            [encoder setVertexTexture:tex atIndex:i];
            [encoder setVertexSamplerState:smp atIndex:i];
          }
        }
      }
      if (d.indexed) {
        [encoder drawIndexedPrimitives:primitive indexCount:d.count indexType:MTLIndexTypeUInt32
                           indexBuffer:ib indexBufferOffset:NSUInteger(d.first) * sizeof(Uint32)
                         instanceCount:1 baseVertex:d.base baseInstance:0];
      } else {
        [encoder drawPrimitives:primitive vertexStart:d.first vertexCount:d.count];
      }
    }
    [encoder endEncoding];
  }
}

}  // namespace recomp::gfx

#import <QuartzCore/CAMetalLayer.h>
#include "runtime/gfx/device.h"
#include <atomic>
#include <memory>
extern "C" CAMetalLayer* FifaMetalWindowLayer(SDL_Window*);

namespace recomp::gfx {

struct MetalPresenter {
  id<MTLRenderPipelineState> pipeline;
  bool trace_timing = SDL_GetHintBoolean("FIFA12_PRESENT_TIMING", false);
  uint64_t frame_number = 0;
  std::shared_ptr<std::atomic_bool> shown = std::make_shared<std::atomic_bool>(false);
};

MetalPresenter* CreateMetalPresenter(SDL_Window* window) {
  @autoreleasepool {
    CAMetalLayer* layer = FifaMetalWindowLayer(window);
    if (!layer.device) return nullptr;
    NSString* source = @R"(
      #include <metal_stdlib>
      using namespace metal;
      struct Vertex { float4 position [[position]]; float2 uv; };
      vertex Vertex showVertex(uint i [[vertex_id]]) {
        float2 uv = float2((i << 1) & 2, i & 2);
        return {float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1), uv};
      }
      fragment float4 showFragment(Vertex v [[stage_in]], texture2d<float> front [[texture(0)]]) {
        constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::linear);
        return float4(front.sample(s, v.uv).rgb, 1);
      }
    )";
    NSError* error = nil;
    auto library = [layer.device newLibraryWithSource:source options:nil error:&error];
    if (!library) {
      WarnF("gfx: native present shader: %s", error.localizedDescription.UTF8String);
      return nullptr;
    }
    auto desc = [MTLRenderPipelineDescriptor new];
    desc.label = @"FIFA present";
    desc.vertexFunction = [library newFunctionWithName:@"showVertex"];
    desc.fragmentFunction = [library newFunctionWithName:@"showFragment"];
    desc.colorAttachments[0].pixelFormat = layer.pixelFormat;
    auto pipeline = [layer.device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!pipeline) {
      WarnF("gfx: native present pipeline: %s", error.localizedDescription.UTF8String);
      return nullptr;
    }
    return new MetalPresenter{pipeline};
  }
}

void DestroyMetalPresenter(MetalPresenter* presenter) { delete presenter; }

void PresentMetalFrame(MetalPresenter& presenter, SDL_GPUCommandBuffer* cmd,
                       SDL_Window* window, SDL_GPUTexture* front, int width, int height) {
  @autoreleasepool {
    if (SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED))
      return;
    auto layer = FifaMetalWindowLayer(window);
    if (layer.drawableSize.width < 1 || layer.drawableSize.height < 1) return;
    const bool trace = presenter.trace_timing;
    const double ready = trace ? CACurrentMediaTime() : 0;
    auto drawable = [layer nextDrawable];
    const double acquired = trace ? CACurrentMediaTime() : 0;
    if (!drawable) return;
    auto command = FifaMetalCommand(cmd);
    int w = int(drawable.texture.width), h = int(drawable.texture.height);
    const Rect r = FitRect(width, height, w, h);
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto target = pass.colorAttachments[0];
    target.texture = drawable.texture;
    target.loadAction = MTLLoadActionClear;
    target.storeAction = MTLStoreActionStore;
    target.clearColor = MTLClearColorMake(0, 0, 0, 1);
    auto enc = [command renderCommandEncoderWithDescriptor:pass];
    if (!enc) FatalF("gfx: could not encode native presentation");
    enc.label = @"FIFA present";
    [enc setRenderPipelineState:presenter.pipeline];
    [enc setViewport:MTLViewport{double(r.left), double(r.top), double(r.right-r.left), double(r.bottom-r.top), 0, 1}];
    [enc setFragmentTexture:FifaMetalTexture(cmd, front) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    if (trace || !presenter.shown->load()) {
      const auto frame = ++presenter.frame_number;
      const double encoded = trace ? CACurrentMediaTime() : 0;
      auto shown = presenter.shown;
      [drawable addPresentedHandler:^(id<MTLDrawable> d) {
        // All four times use the host clock. A zero shown time is a dropped
        // drawable. Capture scalars so callbacks may outlive the presenter.
        if (trace)
          std::fprintf(stderr, "metal-present %llu %.6f %.6f %.6f %.6f\n",
                       static_cast<unsigned long long>(frame), ready, acquired, encoded, d.presentedTime);
        if (d.presentedTime > 0 && !shown->exchange(true))
          std::fprintf(stderr, "gfx: first native Metal frame displayed (%dx%d -> %dx%d)\n", width, height, w, h);
      }];
    }
    [command presentDrawable:drawable];
    NotePresentation({width, height, w, h, r});
  }
}

}  // namespace recomp::gfx
