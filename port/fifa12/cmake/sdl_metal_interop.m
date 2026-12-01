// Build beside the pinned SDL Metal driver to access its private resource containers.
#include "gpu/metal/SDL_gpu_metal.m"

#ifdef SDL_GPU_METAL
// Narrow interop for FIFA's optional native scene encoder. SDL owns the
// command buffer and cycles allocations, so acquire and track the active
// resource on this submission, never cache its native handle between passes.
#define FIFA_INTEROP __attribute__((visibility("default")))
FIFA_INTEROP CAMetalLayer *FifaMetalWindowLayer(SDL_Window *window)
{
    MetalWindowData *data = METAL_INTERNAL_FetchWindowData(window);
    return data ? data->layer : nil;
}

FIFA_INTEROP id<MTLCommandBuffer> FifaMetalCommand(SDL_GPUCommandBuffer *cmd)
{
    return ((MetalCommandBuffer *)cmd)->handle;
}

FIFA_INTEROP id<MTLTexture> FifaMetalTexture(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture)
{
    MetalTexture *active = ((MetalTextureContainer *)texture)->activeTexture;
    METAL_INTERNAL_TrackTexture((MetalCommandBuffer *)cmd, active);
    return active->handle;
}

FIFA_INTEROP id<MTLBuffer> FifaMetalBuffer(SDL_GPUCommandBuffer *cmd, SDL_GPUBuffer *buffer)
{
    MetalBuffer *active = ((MetalBufferContainer *)buffer)->activeBuffer;
    METAL_INTERNAL_TrackBuffer((MetalCommandBuffer *)cmd, active);
    return active->handle;
}

FIFA_INTEROP id<MTLSamplerState> FifaMetalSampler(SDL_GPUSampler *sampler)
{
    return ((MetalSampler *)sampler)->handle;
}

FIFA_INTEROP MTLPrimitiveType FifaMetalBindPipeline(id<MTLRenderCommandEncoder> encoder,
                                                    SDL_GPUGraphicsPipeline *pipeline)
{
    MetalGraphicsPipeline *p = (MetalGraphicsPipeline *)pipeline;
    SDL_GPURasterizerState r = p->rasterizerState;
    [encoder setRenderPipelineState:p->handle];
    if (p->depth_stencil_state) {
        [encoder setDepthStencilState:p->depth_stencil_state];
    }
    [encoder setCullMode:SDLToMetal_CullMode[r.cull_mode]];
    [encoder setFrontFacingWinding:SDLToMetal_FrontFace[r.front_face]];
    [encoder setTriangleFillMode:SDLToMetal_PolygonMode[r.fill_mode]];
    [encoder setDepthClipMode:SDLToMetal_DepthClipMode(r.enable_depth_clip)];
    [encoder setDepthBias:r.enable_depth_bias ? r.depth_bias_constant_factor : 0
               slopeScale:r.enable_depth_bias ? r.depth_bias_slope_factor : 0
                    clamp:r.enable_depth_bias ? r.depth_bias_clamp : 0];
    return SDLToMetal_PrimitiveType[p->primitiveType];
}
#undef FIFA_INTEROP
#endif
