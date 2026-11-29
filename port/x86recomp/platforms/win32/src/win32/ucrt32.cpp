// ucrtbase for 32-bit guests that bring their own msvcr90.dll (FIFA 12 with
// Wine's d3dx9_41.dll): imports msvcr90 also exports bind to msvcr90's own
// code (process.cpp, BindStaticOrHle); these are the UCRT-only ones.
// cdecl; doubles are two stack slots, float and double results go in st0.

#include <cmath>
#include <cstring>
#include <string>

#include "runtime/log.h"
#include "win32/hle.h"
#include "win32/kernel32_state.h"
#include "win32/process.h"
#include "x86/x87.h"

namespace recomp::hle {
namespace {

double D(const Ctx& c, int slot) {
  uint64_t b = uint64_t(Arg(c, slot + 1)) << 32 | uint32_t(Arg(c, slot));
  double v;
  std::memcpy(&v, &b, 8);
  return v;
}
float F(const Ctx& c, int slot) {
  uint32_t b = uint32_t(Arg(c, slot));
  float v;
  std::memcpy(&v, &b, 4);
  return v;
}
uint64_t St0(Ctx& c, double v) {
  uint64_t b;
  std::memcpy(&b, &v, 8);
  x87::LoadF64(c.fpu, b);
  return 0;
}

// An export of the game's msvcr90.dll (a static-import lifted DLL).
gaddr Msvcr90(const char* name) {
  for (const Module& m : g_win32->modules)
    if (m.name == "msvcr90.dll")
      for (const PeExport& e : m.img.exports)
        if (e.name == name) return e.va;
  FatalF("ucrt32: msvcr90.dll!%s not found", name);
}

uint64_t Class(double v) {
  switch (std::fpclassify(v)) {
    case FP_INFINITE: return 1;
    case FP_NAN: return 2;
    case FP_NORMAL: return uint32_t(-1);
    case FP_SUBNORMAL: return uint32_t(-2);
    default: return 0;
  }
}

}  // namespace

// stdin, stdout, stderr: msvcr90's _iob entries (32-byte FILEs).
HLE("ucrtbase.dll", __acrt_iob_func, kCdecl) {
  static const gaddr iob = Msvcr90("_iob");
  return iob + 32 * (Arg(c, 0) & 3);
}

// __stdio_common_vsprintf(u64 options, buf, count, fmt, locale, va_list):
// msvcr90's _vscprintf and _vsnprintf. With
// _CRT_INTERNAL_PRINTF_STANDARD_SNPRINTF_BEHAVIOR (bit 1) a truncated
// result returns the full length, as C99 snprintf; otherwise -1.
HLE("ucrtbase.dll", __stdio_common_vsprintf, kCdecl) {
  const uint32_t options = uint32_t(Arg(c, 0));
  const gaddr buf = Arg(c, 2), fmt = Arg(c, 4), va = Arg(c, 6);
  const uint32_t count = uint32_t(Arg(c, 3));
  static const gaddr vscprintf = Msvcr90("_vscprintf");
  static const gaddr vsnprintf = Msvcr90("_vsnprintf");
  const int32_t n = int32_t(CallGuest(c, vscprintf, {fmt, va}));
  if (n < 0) return uint32_t(n);
  if (buf && count) {
    CallGuest(c, vsnprintf, {buf, count, fmt, va});
    Wr8(buf + std::min<uint32_t>(uint32_t(n), count - 1), 0);
  }
  if (uint32_t(n) < count || (options & 2)) return uint32_t(n);
  return buf ? 0xFFFFFFFFu : uint32_t(n);
}

HLE("ucrtbase.dll", _dclass, kCdecl) { return Class(D(c, 0)); }
HLE("ucrtbase.dll", _fdclass, kCdecl) { return Class(F(c, 0)); }
HLE("ucrtbase.dll", fmax, kCdecl) { return St0(c, std::fmax(D(c, 0), D(c, 2))); }
HLE("ucrtbase.dll", fmin, kCdecl) { return St0(c, std::fmin(D(c, 0), D(c, 2))); }
HLE("ucrtbase.dll", log2, kCdecl) { return St0(c, std::log2(D(c, 0))); }
HLE("ucrtbase.dll", rintf, kCdecl) { return St0(c, double(std::rint(F(c, 0)))); }
HLE("ucrtbase.dll", lrint, kCdecl) { return uint32_t(int32_t(std::lrint(D(c, 0)))); }

}  // namespace recomp::hle
