// Direct3D 9 draws. The device's state goes with each draw to gfx::Device
// (DrawState: render states, viewport, scissor; the targets are bound).
// Draws with
// shaders (translated from D3DXCompileShader's HLSL or from bytecode)
// become gfx::ShaderDraw: the vertex declaration (or FVF) is matched to the
// vertex shader's input semantics, and the streams, indices, constant
// registers and samplers are passed as they are. Draws without shaders
// use gfx::Device's fixed-function pipeline (D3D7 semantics) with the
// D3D9 state in its terms: sampler states at D3D7's texture-stage
// positions, D3D9's transform numbers mapped. Mixing a shader with the
// fixed-function pipeline and fixed-function draws with a vertex
// declaration (no FVF) are not supported yet (fatal, named).

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <string>
#include <set>
#include <cstring>
#include <vector>

#include "runtime/log.h"
#include "win32/d3d9_impl.h"
#include "win32/hle.h"
#include "win32/kernel32_state.h"

namespace recomp::d3d9 {

namespace {

// D3DDECLTYPE, D3DDECLUSAGE
enum : uint8_t {
  FLOAT1 = 0, FLOAT2 = 1, FLOAT3 = 2, FLOAT4 = 3, D3DCOLOR = 4, UBYTE4 = 5, UNUSED = 17,
};
enum : uint8_t {
  USAGE_POSITION = 0, USAGE_BLENDWEIGHT = 1, USAGE_BLENDINDICES = 2, USAGE_NORMAL = 3,
  USAGE_PSIZE = 4, USAGE_TEXCOORD = 5, USAGE_POSITIONT = 9, USAGE_COLOR = 10,
};

// The vertex declaration D3D9 makes for an FVF.
std::vector<guest::D3DVERTEXELEMENT9> FvfElements(uint32_t fvf) {
  std::vector<guest::D3DVERTEXELEMENT9> e;
  uint16_t off = 0;
  auto add = [&](uint8_t type, uint8_t usage, uint8_t index, uint16_t size) {
    e.push_back({0, off, type, 0, usage, index});
    off = uint16_t(off + size);
  };
  uint32_t pos = fvf & 0x400E;
  if (pos == 0x004) {  // XYZRHW
    add(FLOAT4, USAGE_POSITIONT, 0, 16);
  } else if (pos == 0x4002) {  // XYZW
    add(FLOAT4, USAGE_POSITION, 0, 16);
  } else if (pos >= 0x002 && pos <= 0x00E) {
    add(FLOAT3, USAGE_POSITION, 0, 12);
    // XYZB1-5: blend weights; with LASTBETA_UBYTE4 / _D3DCOLOR the last
    // one is the blend indices.
    int betas = pos == 0x002 ? 0 : int((pos - 4) / 2);
    bool indices = fvf & (0x1000 | 0x8000);
    int weights = betas - (indices ? 1 : 0);
    if (weights > 0) add(uint8_t(FLOAT1 + weights - 1), USAGE_BLENDWEIGHT, 0, uint16_t(4 * weights));
    if (indices) add((fvf & 0x8000) ? D3DCOLOR : UBYTE4, USAGE_BLENDINDICES, 0, 4);
  }
  if (fvf & 0x010) add(FLOAT3, USAGE_NORMAL, 0, 12);
  if (fvf & 0x020) add(FLOAT1, USAGE_PSIZE, 0, 4);
  if (fvf & 0x040) add(D3DCOLOR, USAGE_COLOR, 0, 4);
  if (fvf & 0x080) add(D3DCOLOR, USAGE_COLOR, 1, 4);
  uint32_t ntex = (fvf >> 8) & 0xF;
  for (uint32_t i = 0; i < ntex && i < 8; i++) {
    static const uint8_t kTypes[4] = {FLOAT2, FLOAT3, FLOAT4, FLOAT1};
    uint8_t t = kTypes[(fvf >> (16 + 2 * i)) & 3];
    add(t, USAGE_TEXCOORD, uint8_t(i), uint16_t(4 * (t - FLOAT1 + 1)));
  }
  e.push_back({0xFF, 0, UNUSED, 0, 0, 0});  // D3DDECL_END
  return e;
}

// Vertices (or indices) a draw of `count` primitives uses; 0 for an
// unknown type or more than 32 bits count.
uint32_t VerticesFor(uint32_t prim, uint32_t count) {
  uint64_t n;
  switch (prim) {
    case 1: n = count; break;                     // POINTLIST
    case 2: n = uint64_t(count) * 2; break;       // LINELIST
    case 3: n = uint64_t(count) + 1; break;       // LINESTRIP
    case 4: n = uint64_t(count) * 3; break;       // TRIANGLELIST
    case 5: case 6: n = uint64_t(count) + 2; break;  // TRIANGLESTRIP, TRIANGLEFAN
    default: return 0;
  }
  return n > UINT32_MAX ? 0 : uint32_t(n);
}

// A draw's state in gfx::Device's (D3D7's) terms: the render states, the
// viewport and the scissor, and for a fixed-function draw the texture
// stages (sampler states at D3D7's texture-stage positions), their
// textures and the transforms (D3D9's numbers mapped).
gfx::FfState DrawState(const Device& d, bool fixed) {
  gfx::FfState f = gfx::DefaultFfState();
  std::memcpy(f.rs, d.rs, sizeof f.rs);
  const guest::D3DVIEWPORT9& v = d.viewport;
  f.viewport = {v.X, v.Y, v.Width, v.Height, v.MinZ, v.MaxZ};
  const guest::D3DRECT& r = d.scissor;
  f.scissor = {r.x1, r.y1, r.x2, r.y2};
  if (!fixed) return f;
  // Stages from the first with COLOROP DISABLE (1) on are unused.
  bool active = true;
  for (uint32_t s = 0; s < 8; s++) {
    active = active && d.tss[s][1] != 1;
    for (uint32_t t = 1; t < 33; t++)
      if (t < 13 || t > 21) f.tss[s][t] = d.tss[s][t];
    // D3D9 moved these to sampler states. Filters: D3DTEXF (NONE 0, POINT
    // 1, LINEAR 2, ANISOTROPIC 3) to D3D7's magnification (anisotropic 5)
    // and mip (NONE 1, POINT 2, LINEAR 3) values.
    const uint32_t* ss = d.ss[s];
    f.tss[s][13] = ss[1];                     // ADDRESSU
    f.tss[s][14] = ss[2];                     // ADDRESSV
    f.tss[s][15] = ss[4];                     // BORDERCOLOR
    f.tss[s][16] = ss[5] == 3 ? 5 : ss[5];    // MAGFILTER
    f.tss[s][17] = ss[6];                     // MINFILTER
    f.tss[s][18] = ss[7] + 1;                 // MIPFILTER
    f.tss[s][19] = ss[8];                     // MIPMAPLODBIAS
    f.tss[s][20] = ss[9];                     // MAXMIPLEVEL
    f.tss[s][21] = ss[10];                    // MAXANISOTROPY
    auto* t = active ? com::As<Texture>(d.textures[s]) : nullptr;
    if (t && t->cube) FatalF("d3d9: fixed-function stage %u with a cube texture", s);
    f.textures[s] = t ? t->tex : 0;
  }
  // D3DTS_VIEW 2, PROJECTION 3 and TEXTURE0-7 16-23 are D3D7's numbers;
  // WORLD-WORLD3 are 256-259 (D3D7: 1, 4-6).
  static const std::pair<uint32_t, uint32_t> kTransforms[] = {
      {2, 2}, {3, 3}, {256, 1}, {257, 4}, {258, 5}, {259, 6}, {16, 16}, {17, 17}, {18, 18},
      {19, 19}, {20, 20}, {21, 21}, {22, 22}, {23, 23},
  };
  for (const auto& [d3d9, d3d7] : kTransforms) {
    auto it = d.transforms.find(d3d9);
    if (it != d.transforms.end()) std::memcpy(gfx::FfTransform(f, d3d7), it->second.data(), 64);
  }
  return f;
}

// A draw without shaders: stream 0 with the FVF.
void DrawFixed(Device& d, gfx::ShaderDraw& sd, const char* what) {
  if (com::As<VertexDecl>(d.decl) || !d.fvf)
    FatalF("d3d9: fixed-function %s with a vertex declaration (only FVFs are supported)", what);
  if (!sd.streams[0].data) {
    const Device::Stream& st = d.streams[0];
    auto* b = com::As<Buffer>(st.buffer);
    if (!b || st.offset >= b->length) return;
    sd.streams[0] = {static_cast<const uint8_t*>(GPtr(b->mem)) + st.offset, b->length - st.offset,
                     st.stride};
  }
  const gfx::VertexStream& vs = sd.streams[0];
  // Vertex (indexed draws: index) v is the stream's base_vertex + v, which
  // may be negative; the draw reads those from min_index (0 unindexed) on.
  uint32_t from = sd.indices ? sd.min_index : 0;
  int64_t lo = int64_t(sd.base_vertex) + from;
  if (!vs.stride || lo < 0 || uint64_t(lo + sd.vertex_count) * vs.stride > vs.size)
    FatalF("d3d9: fixed-function %s reads past its vertex buffer", what);
  gfx::FfDraw fd = gfx::FfInterleaved(
      sd.prim, d.fvf, vs.data + ptrdiff_t(sd.base_vertex) * ptrdiff_t(vs.stride), vs.stride);
  fd.first_vertex = from;
  fd.vertex_count = sd.vertex_count;
  if (sd.indices) {
    fd.indices = sd.indices;
    fd.index_count = VerticesFor(sd.prim, sd.primitives);
    fd.index_size = sd.index_size;
  }
  const gfx::FfState state = DrawState(d, true);
  BindTargets(d);
  d.gfx->DrawFf(state, fd);
}

// Completes `sd` (primitive, counts, and any streams already given) from
// the device's bindings and draws it.
// <ID>_TRACE_KIT=<16 hex digits>: every distinct draw (shaders and the
// states below) that samples the texture whose level 0 hashes so
// (MaybeHashUpload) is logged once, with its pixel shader constants.
static void TraceKitDraw(Device& d, Shader* vs, Shader* ps) {
  // A comma-separated list of hashes.
  static const std::vector<uint64_t> want = [] {
    std::vector<uint64_t> v;
    const char* e = Env("TRACE_KIT");
    for (char* p = const_cast<char*>(e); p && *p;) {
      v.push_back(std::strtoull(p, &p, 16));
      while (*p == ',') p++;
    }
    return v;
  }();
  if (want.empty()) return;
  // "kit" (any value matching no hash works too): FIFA 12's kits, a 512x512
  // DXT1 texture bound together with its 256x512 A8R8G8B8 mask.
  int stage = -1, mask = -1;
  for (int i = 0; i < 16; i++) {
    Texture* t = com::As<Texture>(d.textures[i]);
    if (!t) continue;
    if (std::find(want.begin(), want.end(), t->trace_hash) != want.end()) stage = i;
    if (t->width == 512 && t->height == 512 && t->format == 0x31545844 && stage < 0) stage = i;
    if (t->width == 256 && t->height == 512 && t->format == 21) mask = i;
  }
  if (mask < 0) return;
  if (stage < 0) return;
  auto fnv = [](const std::vector<uint32_t>& v) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t t : v)
      for (int i = 0; i < 4; i++) h = (h ^ ((t >> (8 * i)) & 0xFF)) * 1099511628211ull;
    return h;
  };
  const uint64_t vh = vs ? fnv(vs->tokens) : 0, ph = ps ? fnv(ps->tokens) : 0;
  std::string sig = std::to_string(vh) + "/" + std::to_string(ph);
  for (int i = 0; i < 16; i++)
    if (d.textures[i])
      for (int k : {1, 2, 5, 6, 7, 8, 9, 11}) sig += "," + std::to_string(d.ss[i][k]);
  for (int r : {15, 19, 20, 27, 28, 168, 194, 206}) sig += ";" + std::to_string(d.rs[r]);
  static std::set<std::string> seen;
  if (seen.size() > 40 || !seen.insert(sig).second) return;
  WarnF("kit draw: kit at s%d, vs %016llx ps %016llx\n", stage, (unsigned long long)vh,
        (unsigned long long)ph);
  for (int i = 0; i < 16; i++) {
    Texture* t = com::As<Texture>(d.textures[i]);
    if (!d.textures[i]) continue;
    WarnF("  s%-2d %s %ux%u fmt %08X lv %u | addr %u/%u mag %u min %u mip %u lodbias %08X "
          "maxmip %u srgb %u\n",
          i, t ? (t->cube ? "cube" : t->volume ? "vol " : "2d  ") : "?   ", t ? t->width : 0,
          t ? t->height : 0, t ? t->format : 0, t ? t->levels : 0, d.ss[i][1], d.ss[i][2],
          d.ss[i][5], d.ss[i][6], d.ss[i][7], d.ss[i][8], d.ss[i][9], d.ss[i][11]);
  }
  WarnF("  rs: alphatest %u blend %u src %u dst %u fog %u colorwrite %X srgbwrite %u "
        "sepalpha %u\n",
        d.rs[15], d.rs[27], d.rs[19], d.rs[20], d.rs[28], d.rs[168], d.rs[194], d.rs[206]);
  for (int i = 0; i < 32; i++)
    WarnF("  c%-2d %10.4f %10.4f %10.4f %10.4f\n", i, d.ps_f[i][0], d.ps_f[i][1], d.ps_f[i][2],
          d.ps_f[i][3]);
}

void Draw(Device& d, gfx::ShaderDraw& sd, const char* what) {
  Shader* vs = com::As<Shader>(d.vs);
  Shader* ps = com::As<Shader>(d.ps);
  TraceKitDraw(d, vs, ps);
  if (!vs && !ps) {
    DrawFixed(d, sd, what);
    return;
  }
  if (!vs || !ps)
    FatalF("d3d9: %s with a %s shader and the fixed-function %s stage is not supported yet",
           what, vs ? "vertex" : "pixel", vs ? "pixel" : "vertex");

  std::vector<guest::D3DVERTEXELEMENT9> from_fvf;
  const std::vector<guest::D3DVERTEXELEMENT9>* elements = nullptr;
  if (auto* decl = com::As<VertexDecl>(d.decl)) {
    elements = &decl->elements;
  } else if (d.fvf) {
    from_fvf = FvfElements(d.fvf);
    elements = &from_fvf;
  } else {
    FatalF("d3d9: %s without a vertex declaration or FVF", what);
  }
  const auto& sem = vs->program->inputs;
  std::vector<gfx::VertexInput> inputs(sem.size());
  for (size_t i = 0; i < sem.size(); i++) {
    for (const auto& e : *elements) {
      if (e.Stream == 0xFF) break;
      if (e.Usage == sem[i].usage && e.UsageIndex == sem[i].index) {
        inputs[i] = {e.Stream, e.Offset, e.Type};
        break;
      }
    }
  }
  sd.inputs = inputs.data();
  sd.input_count = uint32_t(inputs.size());

  for (int s = 0; s < 16; s++) {
    const Device::Stream& st = d.streams[s];
    if (st.freq != 1 && st.buffer)
      FatalF("d3d9: %s with stream %d frequency %08X (instancing is not supported yet)", what, s,
             st.freq);
    if (sd.streams[s].data) continue;  // given by the caller (UP draws)
    auto* b = com::As<Buffer>(st.buffer);
    if (!b || st.offset >= b->length) continue;
    sd.streams[s] = {static_cast<const uint8_t*>(GPtr(b->mem)) + st.offset, b->length - st.offset,
                     st.stride};
  }

  sd.vs = vs->id;
  sd.ps = ps->id;
  sd.vs_float = d.vs_f;
  sd.vs_int = d.vs_i;
  sd.vs_bool = reinterpret_cast<const uint32_t*>(d.vs_b);
  sd.ps_float = d.ps_f;
  sd.ps_int = d.ps_i;
  sd.ps_bool = reinterpret_cast<const uint32_t*>(d.ps_b);
  for (int i = 0; i < 20; i++) {
    auto* t = com::As<Texture>(d.textures[i]);
    sd.textures[i] = t ? t->tex : 0;
  }
  sd.sampler_states = d.ss;
  const gfx::FfState state = DrawState(d, false);
  sd.state = &state;
  BindTargets(d);
  d.gfx->DrawShader(sd);
}

}  // namespace
}  // namespace recomp::d3d9

namespace recomp::hle {
namespace {

using namespace d3d9;

Device* Dev(Ctx& c) { return DeviceOf(Arg(c, 0)); }

// (PrimitiveType, StartVertex, PrimitiveCount)
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::DrawPrimitive", D3DDev9_DrawPrimitive, 4) {
  gfx::ShaderDraw sd;
  sd.prim = Arg(c, 1);
  sd.primitives = Arg(c, 3);
  sd.base_vertex = int32_t(Arg(c, 2));
  sd.vertex_count = VerticesFor(sd.prim, sd.primitives);
  if (!sd.vertex_count) return D3DERR_INVALIDCALL;
  Draw(*Dev(c), sd, "DrawPrimitive");
  return D3D_OK;
}

// (Type, BaseVertexIndex, MinVertexIndex, NumVertices, startIndex, primCount)
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::DrawIndexedPrimitive", D3DDev9_DrawIndexedPrimitive, 7) {
  Device* d = Dev(c);
  auto* ib = com::As<Buffer>(d->indices);
  gfx::ShaderDraw sd;
  sd.prim = Arg(c, 1);
  sd.primitives = Arg(c, 6);
  uint32_t n = VerticesFor(sd.prim, sd.primitives);
  if (!ib || !n) return D3DERR_INVALIDCALL;
  sd.index_size = ib->fvf_or_format == D3DFMT_INDEX32 ? 4 : 2;
  uint64_t start = uint64_t(Arg(c, 5)) * sd.index_size;
  if (start + uint64_t(n) * sd.index_size > ib->length) return D3DERR_INVALIDCALL;
  sd.indices = static_cast<const uint8_t*>(GPtr(ib->mem)) + start;
  sd.base_vertex = int32_t(Arg(c, 2));
  sd.min_index = Arg(c, 3);
  sd.vertex_count = Arg(c, 4);
  Draw(*d, sd, "DrawIndexedPrimitive");
  return D3D_OK;
}

// (PrimitiveType, PrimitiveCount, pVertexStreamZeroData, VertexStreamZeroStride).
// Stream 0 is unbound afterwards, as in D3D9.
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::DrawPrimitiveUP", D3DDev9_DrawPrimitiveUP, 5) {
  Device* d = Dev(c);
  gfx::ShaderDraw sd;
  sd.prim = Arg(c, 1);
  sd.primitives = Arg(c, 2);
  uint32_t stride = Arg(c, 4);
  sd.vertex_count = VerticesFor(sd.prim, sd.primitives);
  uint64_t bytes = uint64_t(sd.vertex_count) * stride;
  if (!sd.vertex_count || bytes > UINT32_MAX || !EnsureReadable(c, Arg(c, 3), uint32_t(bytes)))
    return D3DERR_INVALIDCALL;
  sd.streams[0] = {static_cast<const uint8_t*>(GPtr(Arg(c, 3))), uint32_t(bytes), stride};
  Draw(*d, sd, "DrawPrimitiveUP");
  Bind(&d->streams[0].buffer, 0);
  d->streams[0].offset = d->streams[0].stride = 0;
  return D3D_OK;
}

// (PrimitiveType, MinVertexIndex, NumVertices, PrimitiveCount, pIndexData,
// IndexDataFormat, pVertexStreamZeroData, VertexStreamZeroStride). Stream 0
// and the indices are unbound afterwards, as in D3D9.
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::DrawIndexedPrimitiveUP", D3DDev9_DrawIndexedPrimitiveUP, 9) {
  Device* d = Dev(c);
  gfx::ShaderDraw sd;
  sd.prim = Arg(c, 1);
  sd.min_index = Arg(c, 2);
  sd.vertex_count = Arg(c, 3);
  sd.primitives = Arg(c, 4);
  sd.index_size = Arg(c, 6) == D3DFMT_INDEX32 ? 4 : 2;
  uint32_t n = VerticesFor(sd.prim, sd.primitives), stride = Arg(c, 8);
  uint64_t ibytes = uint64_t(n) * sd.index_size,
           vbytes = (uint64_t(sd.min_index) + sd.vertex_count) * stride;
  if (!n || ibytes > UINT32_MAX || vbytes > UINT32_MAX ||
      !EnsureReadable(c, Arg(c, 5), uint32_t(ibytes)) ||
      !EnsureReadable(c, Arg(c, 7), uint32_t(vbytes)))
    return D3DERR_INVALIDCALL;
  sd.indices = GPtr(Arg(c, 5));
  sd.streams[0] = {static_cast<const uint8_t*>(GPtr(Arg(c, 7))), uint32_t(vbytes), stride};
  Draw(*d, sd, "DrawIndexedPrimitiveUP");
  Bind(&d->streams[0].buffer, 0);
  d->streams[0].offset = d->streams[0].stride = 0;
  Bind(&d->indices, 0);
  return D3D_OK;
}

// The gfx colour target behind a surface for StretchRect (tex 0: the back
// buffer); fatal for the kinds it does not support.
gfx::ColorTarget StretchTarget(Surface* s, const char* which) {
  switch (s->kind) {
    case Surface::Kind::BackBuffer:
      return {};
    case Surface::Kind::RenderTarget:
      return {s->tex, 0};
    case Surface::Kind::TextureLevel:
      if (!s->texture->cube && (s->texture->usage & D3DUSAGE_RENDERTARGET))
        return {s->texture->tex, int(s->level)};
      break;
    default:
      break;
  }
  FatalF("d3d9: StretchRect %s is not a colour target (kind %d, level %d)", which, int(s->kind),
         s->level);
}

gfx::Rect SurfaceRect(Surface* s, uint32_t rect) {
  if (!rect) return {0, 0, int32_t(s->desc.Width), int32_t(s->desc.Height)};
  const auto* r = G<guest::RECT>(rect);
  return {r->left, r->top, r->right, r->bottom};
}

// (pSourceSurface, pSourceRect, pDestSurface, pDestRect, Filter)
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::StretchRect", D3DDev9_StretchRect, 6) {
  Device* d = Dev(c);
  auto* src = com::As<Surface>(Arg(c, 1));
  auto* dst = com::As<Surface>(Arg(c, 3));
  if (!src || !dst || src == dst) return D3DERR_INVALIDCALL;
  // Whole depth surfaces only. A successful call must update the destination.
  if (src->kind == Surface::Kind::DepthStencil || dst->kind == Surface::Kind::DepthStencil) {
    if (src->kind != dst->kind) return D3DERR_INVALIDCALL;
    auto full = [](Surface* surface, uint32_t rect) {
      auto r = SurfaceRect(surface, rect);
      return r.left == 0 && r.top == 0 && r.right == int32_t(surface->desc.Width) &&
             r.bottom == int32_t(surface->desc.Height);
    };
    // With identical extents there is no spatial filtering. FIFA may
    // supply explicit whole-surface rectangles or a point/linear filter.
    if (!full(src, Arg(c, 2)) || !full(dst, Arg(c, 4)) || Arg(c, 5) > 2)
      return D3DERR_INVALIDCALL;
    if (!d->gfx->CopyDepth(src->depth, dst->depth)) return D3DERR_INVALIDCALL;
    if (src->desc.MultiSampleType > 1) {
      static std::once_flag report;
      std::call_once(report, [&] {
        std::fprintf(stderr, "d3d9: resolved %ux%u %ux MSAA depth\n",
                     src->desc.Width, src->desc.Height, src->desc.MultiSampleType);
      });
    }
    return D3D_OK;
  }
  gfx::ColorTarget s = StretchTarget(src, "source"), t = StretchTarget(dst, "destination");
  // D3DTEXF_LINEAR (2) filters; NONE and POINT take the nearest texel.
  d->gfx->StretchRect(s, SurfaceRect(src, Arg(c, 2)), t, SurfaceRect(dst, Arg(c, 4)),
                      Arg(c, 5) >= 2);
  return D3D_OK;
}

// (pRenderTarget, pDestSurface): a render target's pixels into system
// memory (an offscreen plain surface, or a level of a SYSTEMMEM texture),
// as the GPU holds them: B8G8R8A8 for the 32-bit formats and the float
// formats as they are, which are D3D9's layouts too. FIFA 12 uses it at its
// higher rendering qualities.
HLE_NAMED("d3d9.dll", "IDirect3DDevice9::GetRenderTargetData", D3DDev9_GetRenderTargetData, 3) {
  Device* d = Dev(c);
  auto* src = com::As<Surface>(Arg(c, 1));
  auto* dst = com::As<Surface>(Arg(c, 2));
  // Direct readback requires a single-sample source; the caller resolves it with StretchRect.
  if (!src || !dst || src->desc.MultiSampleType != 0) return D3DERR_INVALIDCALL;
  gfx::TextureId tex = 0;
  int level = 0;
  if (src->kind == Surface::Kind::RenderTarget) {
    tex = src->tex;
  } else if (src->kind == Surface::Kind::TextureLevel && !src->texture->cube) {
    tex = src->texture->tex;
    level = src->level;
  }
  uint32_t mem = 0, pitch = 0;
  if (dst->kind == Surface::Kind::Offscreen) {
    mem = dst->mem;
    pitch = dst->pitch;
  } else if (dst->kind == Surface::Kind::TextureLevel && !dst->texture->cube) {
    Texture::Level& l = dst->texture->At(0, uint32_t(dst->level));
    if (!l.mem) l.mem = HeapAllocProcess(l.size, true);
    mem = l.mem;
    pitch = l.pitch;
  }
  if (!tex || !mem || src->desc.Width != dst->desc.Width ||
      src->desc.Height != dst->desc.Height || src->desc.Format != dst->desc.Format) {
    static int warned = 0;
    if (warned++ < 4)
      WarnF("d3d9: GetRenderTargetData kinds %d -> %d, %ux%u fmt %u -> %ux%u fmt %u: not supported\n",
            int(src->kind), int(dst->kind), src->desc.Width, src->desc.Height,
            src->desc.Format, dst->desc.Width, dst->desc.Height, dst->desc.Format);
    return D3DERR_INVALIDCALL;
  }
  d->gfx->ReadImage(tex, level, 0,
                    gfx::Rect{0, 0, int32_t(src->desc.Width), int32_t(src->desc.Height)},
                    GPtr(mem), pitch);
  return D3D_OK;
}

}  // namespace
}  // namespace recomp::hle
