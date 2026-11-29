// Runs x86-32 code the guest writes at run time (no lifted counterpart).
//
// Ported from NFSU2Recomp's runtime/genexec.c (TalhaMudo/NFSU2Recomp). EA's
// engine builds small object-setup routines in heap memory and calls them
// through registered callback lists, e.g. FIFA 12:
//
//     push esi; mov esi,[esp+8]; push esi; call <.text>; add esi,0x14; ...
//
// Their calls go to lifted functions, so the interpreter hands each call to
// Dispatch and resumes at the return address. Anything it does not know
// stops the program with a report instead of running on silently.

#include <cstdint>
#include <cstdio>

#include "runtime/log.h"
#include "x86/runtime.h"

namespace recomp {

namespace {

struct GFlags {
  bool cf = false, pf = false, zf = false, sf = false, of = false;
};

inline bool Parity8(uint32_t v) { return !__builtin_parity(v & 0xFFu); }

struct Interp {
  Ctx& c;
  uint32_t* R[8];
  GFlags f;
  explicit Interp(Ctx& cx)
      : c(cx), R{&cx.eax, &cx.ecx, &cx.edx, &cx.ebx, &cx.esp, &cx.ebp, &cx.esi, &cx.edi} {
    LoadFlags();
  }
  void LoadFlags() {
    f.cf = c.eflags & 1;
    f.pf = c.eflags & 4;
    f.zf = c.eflags & 0x40;
    f.sf = c.eflags & 0x80;
    f.of = c.eflags & 0x800;
  }
  void SaveFlags() {
    c.eflags = (c.eflags & ~0x8C5u) | (f.cf ? 1u : 0) | (f.pf ? 4u : 0) | (f.zf ? 0x40u : 0) |
               (f.sf ? 0x80u : 0) | (f.of ? 0x800u : 0);
  }

  bool Ok(uint32_t a, uint32_t n) const {
    return g_proc->mem.IsCommitted(a) && g_proc->mem.IsCommitted(a + n - 1);
  }
  uint8_t M8(uint32_t a) { return g_proc->mem.read<uint8_t>(a); }
  uint16_t M16(uint32_t a) { return g_proc->mem.read<uint16_t>(a); }
  uint32_t M32(uint32_t a) { return g_proc->mem.read<uint32_t>(a); }
  void W8(uint32_t a, uint8_t v) { g_proc->mem.write<uint8_t>(a, v); }
  void W16(uint32_t a, uint16_t v) { g_proc->mem.write<uint16_t>(a, v); }
  void W32(uint32_t a, uint32_t v) { g_proc->mem.write<uint32_t>(a, v); }
  void Push(uint32_t v) {
    c.esp -= 4;
    W32(c.esp, v);
  }
  uint32_t Pop() {
    uint32_t v = M32(c.esp);
    c.esp += 4;
    return v;
  }

  uint32_t Get8(int r) { return r < 4 ? (*R[r] & 0xFF) : ((*R[r - 4] >> 8) & 0xFF); }
  void Set8(int r, uint32_t v) {
    if (r < 4) *R[r] = (*R[r] & ~0xFFu) | (v & 0xFF);
    else *R[r - 4] = (*R[r - 4] & ~0xFF00u) | ((v & 0xFF) << 8);
  }

  void Logic(uint32_t r) {
    f.cf = f.of = false;
    f.zf = r == 0;
    f.sf = r >> 31;
    f.pf = Parity8(r);
  }
  void Add(uint32_t a, uint32_t b, uint32_t r, uint32_t ci) {
    f.cf = (uint64_t(a) + b + ci) >> 32;
    f.of = (~(a ^ b) & (a ^ r)) >> 31;
    f.zf = r == 0;
    f.sf = r >> 31;
    f.pf = Parity8(r);
  }
  void Sub(uint32_t a, uint32_t b, uint32_t r, uint32_t bi) {
    f.cf = uint64_t(a) < uint64_t(b) + bi;
    f.of = ((a ^ b) & (a ^ r)) >> 31;
    f.zf = r == 0;
    f.sf = r >> 31;
    f.pf = Parity8(r);
  }
  bool Cond(int cc) {
    switch (cc & 0xF) {
      case 0x0: return f.of;
      case 0x1: return !f.of;
      case 0x2: return f.cf;
      case 0x3: return !f.cf;
      case 0x4: return f.zf;
      case 0x5: return !f.zf;
      case 0x6: return f.cf || f.zf;
      case 0x7: return !f.cf && !f.zf;
      case 0x8: return f.sf;
      case 0x9: return !f.sf;
      case 0xA: return f.pf;
      case 0xB: return !f.pf;
      case 0xC: return f.sf != f.of;
      case 0xD: return f.sf == f.of;
      case 0xE: return f.zf || f.sf != f.of;
      default: return !f.zf && f.sf == f.of;
    }
  }

  struct Op {
    bool reg;
    int r;
    uint32_t ea;
    int len;
  };
  Op ModRM(uint32_t p, int* rf) {
    Op o{false, 0, 0, 0};
    uint8_t m = M8(p);
    int mod = m >> 6, rm = m & 7;
    *rf = (m >> 3) & 7;
    int len = 1;
    uint32_t base = 0;
    if (mod == 3) return {true, rm, 0, 1};
    if (rm == 4) {
      uint8_t sib = M8(p + 1);
      len++;
      int sc = sib >> 6, ix = (sib >> 3) & 7, bs = sib & 7;
      if (bs == 5 && mod == 0) {
        base = M32(p + len);
        len += 4;
      } else {
        base = *R[bs];
      }
      if (ix != 4) base += *R[ix] << sc;
    } else if (rm == 5 && mod == 0) {
      base = M32(p + 1);
      len += 4;
    } else {
      base = *R[rm];
    }
    if (mod == 1) {
      base += uint32_t(int32_t(int8_t(M8(p + len))));
      len += 1;
    } else if (mod == 2) {
      base += M32(p + len);
      len += 4;
    }
    o.ea = base;
    o.len = len;
    return o;
  }

  [[noreturn]] void Bail(uint32_t entry, uint32_t pc, const char* why) {
    uint8_t b[8] = {};
    for (int i = 0; i < 8; i++)
      if (g_proc->mem.IsCommitted(pc + i)) b[i] = M8(pc + i);
    FatalF("generated code at %08X (entered at %08X): %s; bytes %02X %02X %02X %02X %02X %02X "
           "%02X %02X",
           pc, entry, why, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
  }

  void Run(uint32_t entry);
};

void Interp::Run(uint32_t entry) {
  uint32_t pc = entry;
#define CHK(a, n) \
  (Ok((a), (n)) ? void() : Bail(entry, pc, "memory access to uncommitted page"))
#define RM32(o) ((o).reg ? *R[(o).r] : (CHK((o).ea, 4), M32((o).ea)))
  for (uint64_t budget = 0; budget < 50'000'000; budget++) {
    if (!Ok(pc, 1)) Bail(entry, pc, "pc not in committed memory");
    // Back in lifted code (a jmp to .text): finish there as a tail call.
    if (IsLifted(pc)) {
      SaveFlags();
      Dispatch(c, pc, pc);
      return;
    }
    uint8_t op = M8(pc);
    bool o16 = false;
    if (op == 0x66) {
      o16 = true;
      pc++;
      op = M8(pc);
    }
    int rf;
    Op o;
    uint32_t a, b, r;
    switch (op) {
      case 0x50: case 0x51: case 0x52: case 0x53:
      case 0x54: case 0x55: case 0x56: case 0x57:
        Push(*R[op - 0x50]);
        pc++;
        continue;
      case 0x58: case 0x59: case 0x5A: case 0x5B:
      case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        a = Pop();
        *R[op - 0x58] = a;
        pc++;
        continue;
      case 0x68: Push(M32(pc + 1)); pc += 5; continue;
      case 0x6A: Push(uint32_t(int32_t(int8_t(M8(pc + 1))))); pc += 2; continue;
      case 0x9C:
        SaveFlags();
        Push(c.eflags);
        pc++;
        continue;
      case 0x9D:
        c.eflags = Pop() | 2;
        LoadFlags();
        pc++;
        continue;

      case 0x8B:
        o = ModRM(pc + 1, &rf);
        if (o16) {
          a = o.reg ? *R[o.r] & 0xFFFF : (CHK(o.ea, 2), M16(o.ea));
          *R[rf] = (*R[rf] & 0xFFFF0000u) | a;
        } else {
          *R[rf] = RM32(o);
        }
        pc += 1 + o.len;
        continue;
      case 0x89:
        o = ModRM(pc + 1, &rf);
        if (o.reg) {
          if (o16) *R[o.r] = (*R[o.r] & 0xFFFF0000u) | (*R[rf] & 0xFFFF);
          else *R[o.r] = *R[rf];
        } else if (o16) {
          CHK(o.ea, 2);
          W16(o.ea, uint16_t(*R[rf]));
        } else {
          CHK(o.ea, 4);
          W32(o.ea, *R[rf]);
        }
        pc += 1 + o.len;
        continue;
      case 0x8A:
        o = ModRM(pc + 1, &rf);
        a = o.reg ? Get8(o.r) : (CHK(o.ea, 1), M8(o.ea));
        Set8(rf, a);
        pc += 1 + o.len;
        continue;
      case 0x88:
        o = ModRM(pc + 1, &rf);
        a = Get8(rf);
        if (o.reg) Set8(o.r, a);
        else {
          CHK(o.ea, 1);
          W8(o.ea, uint8_t(a));
        }
        pc += 1 + o.len;
        continue;
      case 0xB0: case 0xB1: case 0xB2: case 0xB3:
      case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        Set8(op - 0xB0, M8(pc + 1));
        pc += 2;
        continue;
      case 0xB8: case 0xB9: case 0xBA: case 0xBB:
      case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        if (o16) {
          *R[op - 0xB8] = (*R[op - 0xB8] & 0xFFFF0000u) | M16(pc + 1);
          pc += 3;
        } else {
          *R[op - 0xB8] = M32(pc + 1);
          pc += 5;
        }
        continue;
      case 0xC6:
        o = ModRM(pc + 1, &rf);
        if (rf) Bail(entry, pc, "C6 /r");
        a = M8(pc + 1 + o.len);
        if (o.reg) Set8(o.r, a);
        else {
          CHK(o.ea, 1);
          W8(o.ea, uint8_t(a));
        }
        pc += 2 + o.len;
        continue;
      case 0xC7:
        o = ModRM(pc + 1, &rf);
        if (rf) Bail(entry, pc, "C7 /r");
        if (o16) {
          a = M16(pc + 1 + o.len);
          if (o.reg) *R[o.r] = (*R[o.r] & 0xFFFF0000u) | a;
          else {
            CHK(o.ea, 2);
            W16(o.ea, uint16_t(a));
          }
          pc += 3 + o.len;
        } else {
          a = M32(pc + 1 + o.len);
          if (o.reg) *R[o.r] = a;
          else {
            CHK(o.ea, 4);
            W32(o.ea, a);
          }
          pc += 5 + o.len;
        }
        continue;
      case 0xA1: a = M32(pc + 1); CHK(a, 4); c.eax = M32(a); pc += 5; continue;
      case 0xA3: a = M32(pc + 1); CHK(a, 4); W32(a, c.eax); pc += 5; continue;
      case 0x8D:
        o = ModRM(pc + 1, &rf);
        if (o.reg) Bail(entry, pc, "lea reg");
        *R[rf] = o.ea;
        pc += 1 + o.len;
        continue;

      case 0x01: case 0x09: case 0x11: case 0x19:
      case 0x21: case 0x29: case 0x31: case 0x39:
      case 0x03: case 0x0B: case 0x13: case 0x1B:
      case 0x23: case 0x2B: case 0x33: case 0x3B:
      case 0x81: case 0x83: {
        bool grp = op >= 0x80;
        o = ModRM(pc + 1, &rf);
        int fn = grp ? rf : (op >> 3) & 7;
        int ilen = grp ? (op == 0x83 ? 1 : 4) : 0;
        bool dir = !grp && (op & 2);
        uint32_t rm = RM32(o);
        if (grp) {
          a = rm;
          b = op == 0x83 ? uint32_t(int32_t(int8_t(M8(pc + 1 + o.len)))) : M32(pc + 1 + o.len);
        } else {
          a = dir ? *R[rf] : rm;
          b = dir ? rm : *R[rf];
        }
        uint32_t ci = f.cf;
        switch (fn) {
          case 0: r = a + b; Add(a, b, r, 0); break;
          case 1: r = a | b; Logic(r); break;
          case 2: r = a + b + ci; Add(a, b, r, ci); break;
          case 3: r = a - b - ci; Sub(a, b, r, ci); break;
          case 4: r = a & b; Logic(r); break;
          case 5: r = a - b; Sub(a, b, r, 0); break;
          case 6: r = a ^ b; Logic(r); break;
          default: r = a - b; Sub(a, b, r, 0); break;
        }
        if (fn != 7) {
          if (dir) *R[rf] = r;
          else if (o.reg) *R[o.r] = r;
          else W32(o.ea, r);
        }
        pc += 1 + o.len + ilen;
        continue;
      }

      case 0x85:
        o = ModRM(pc + 1, &rf);
        Logic(RM32(o) & *R[rf]);
        pc += 1 + o.len;
        continue;
      case 0x84:
        o = ModRM(pc + 1, &rf);
        a = o.reg ? Get8(o.r) : (CHK(o.ea, 1), M8(o.ea));
        r = a & Get8(rf);
        Logic(r << 24);
        f.pf = Parity8(r);
        pc += 1 + o.len;
        continue;
      case 0xA9: Logic(c.eax & M32(pc + 1)); pc += 5; continue;
      case 0x40: case 0x41: case 0x42: case 0x43:
      case 0x44: case 0x45: case 0x46: case 0x47: {
        bool cf0 = f.cf;
        a = *R[op - 0x40];
        r = a + 1;
        Add(a, 1, r, 0);
        f.cf = cf0;
        *R[op - 0x40] = r;
        pc++;
        continue;
      }
      case 0x48: case 0x49: case 0x4A: case 0x4B:
      case 0x4C: case 0x4D: case 0x4E: case 0x4F: {
        bool cf0 = f.cf;
        a = *R[op - 0x48];
        r = a - 1;
        Sub(a, 1, r, 0);
        f.cf = cf0;
        *R[op - 0x48] = r;
        pc++;
        continue;
      }

      case 0xC1: case 0xD1: case 0xD3: {
        o = ModRM(pc + 1, &rf);
        int extra = op == 0xC1;
        uint32_t sh = op == 0xC1 ? (M8(pc + 1 + o.len) & 31u) : op == 0xD1 ? 1u : (c.ecx & 31u);
        a = RM32(o);
        switch (rf) {
          case 4: case 6: r = a << sh; if (sh) f.cf = (a >> (32 - sh)) & 1; break;
          case 5: r = a >> sh; if (sh) f.cf = (a >> (sh - 1)) & 1; break;
          case 7: r = uint32_t(int32_t(a) >> sh); if (sh) f.cf = (int32_t(a) >> (sh - 1)) & 1; break;
          default: Bail(entry, pc, "rotate");
        }
        if (sh) {
          f.zf = r == 0;
          f.sf = r >> 31;
          f.pf = Parity8(r);
        }
        if (o.reg) *R[o.r] = r;
        else W32(o.ea, r);
        pc += 1 + o.len + extra;
        continue;
      }

      case 0xF7: {
        o = ModRM(pc + 1, &rf);
        a = RM32(o);
        switch (rf) {
          case 0: Logic(a & M32(pc + 1 + o.len)); pc += 5 + o.len; continue;
          case 2: r = ~a; break;
          case 3: r = 0u - a; Sub(0, a, r, 0); break;
          case 4: {
            uint64_t p = uint64_t(c.eax) * a;
            c.eax = uint32_t(p);
            c.edx = uint32_t(p >> 32);
            f.cf = f.of = c.edx != 0;
            pc += 1 + o.len;
            continue;
          }
          case 5: {
            int64_t p = int64_t(int32_t(c.eax)) * int32_t(a);
            c.eax = uint32_t(p);
            c.edx = uint32_t(uint64_t(p) >> 32);
            f.cf = f.of = int64_t(int32_t(c.eax)) != p;
            pc += 1 + o.len;
            continue;
          }
          case 6: {
            if (!a) Bail(entry, pc, "divide by zero");
            uint64_t n = (uint64_t(c.edx) << 32) | c.eax;
            c.eax = uint32_t(n / a);
            c.edx = uint32_t(n % a);
            pc += 1 + o.len;
            continue;
          }
          case 7: {
            if (!a) Bail(entry, pc, "divide by zero");
            int64_t n = int64_t((uint64_t(c.edx) << 32) | c.eax);
            c.eax = uint32_t(n / int32_t(a));
            c.edx = uint32_t(n % int32_t(a));
            pc += 1 + o.len;
            continue;
          }
          default: Bail(entry, pc, "F7 /1");
        }
        if (o.reg) *R[o.r] = r;
        else W32(o.ea, r);
        pc += 1 + o.len;
        continue;
      }

      case 0x69: case 0x6B: {
        o = ModRM(pc + 1, &rf);
        a = RM32(o);
        b = op == 0x6B ? uint32_t(int32_t(int8_t(M8(pc + 1 + o.len)))) : M32(pc + 1 + o.len);
        int64_t p = int64_t(int32_t(a)) * int32_t(b);
        *R[rf] = uint32_t(p);
        f.cf = f.of = int64_t(int32_t(uint32_t(p))) != p;
        pc += 1 + o.len + (op == 0x6B ? 1 : 4);
        continue;
      }

      case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
      case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        uint32_t rel = uint32_t(int32_t(int8_t(M8(pc + 1))));
        pc += 2;
        if (Cond(op)) pc += rel;
        continue;
      }
      case 0xE9: pc += 5 + M32(pc + 1); continue;
      case 0xEB: pc += 2 + uint32_t(int32_t(int8_t(M8(pc + 1)))); continue;

      case 0x0F: {
        uint8_t o2 = M8(pc + 1);
        if (o2 >= 0x80 && o2 <= 0x8F) {
          uint32_t rel = M32(pc + 2);
          pc += 6;
          if (Cond(o2)) pc += rel;
          continue;
        }
        if (o2 >= 0x90 && o2 <= 0x9F) {
          o = ModRM(pc + 2, &rf);
          uint32_t t = Cond(o2);
          if (o.reg) Set8(o.r, t);
          else {
            CHK(o.ea, 1);
            W8(o.ea, uint8_t(t));
          }
          pc += 2 + o.len;
          continue;
        }
        if (o2 == 0xB6 || o2 == 0xB7 || o2 == 0xBE || o2 == 0xBF) {
          bool wide = o2 & 1, sx = o2 >= 0xBE;
          o = ModRM(pc + 2, &rf);
          if (o.reg) a = wide ? (*R[o.r] & 0xFFFF) : Get8(o.r);
          else {
            CHK(o.ea, wide ? 2 : 1);
            a = wide ? M16(o.ea) : M8(o.ea);
          }
          *R[rf] = sx ? (wide ? uint32_t(int32_t(int16_t(a))) : uint32_t(int32_t(int8_t(a)))) : a;
          pc += 2 + o.len;
          continue;
        }
        if (o2 == 0xAF) {
          o = ModRM(pc + 2, &rf);
          a = RM32(o);
          int64_t p = int64_t(int32_t(*R[rf])) * int32_t(a);
          *R[rf] = uint32_t(p);
          f.cf = f.of = int64_t(int32_t(uint32_t(p))) != p;
          pc += 2 + o.len;
          continue;
        }
        if (o2 == 0x1F) {
          o = ModRM(pc + 2, &rf);
          pc += 2 + o.len;
          continue;
        }
        Bail(entry, pc, "unknown 0F opcode");
      }

      case 0xFF: {
        o = ModRM(pc + 1, &rf);
        switch (rf) {
          case 0: case 1: {
            a = RM32(o);
            bool cf0 = f.cf;
            if (rf == 0) { r = a + 1; Add(a, 1, r, 0); }
            else { r = a - 1; Sub(a, 1, r, 0); }
            f.cf = cf0;
            if (o.reg) *R[o.r] = r;
            else W32(o.ea, r);
            pc += 1 + o.len;
            continue;
          }
          case 2: {
            uint32_t t = RM32(o), next = pc + 1 + o.len;
            Push(next);
            SaveFlags();
            Dispatch(c, t, pc);
            LoadFlags();
            pc = next;
            continue;
          }
          case 4: pc = RM32(o); continue;
          case 6: a = RM32(o); Push(a); pc += 1 + o.len; continue;
          default: Bail(entry, pc, "FF /r");
        }
      }
      case 0x8F: {
        o = ModRM(pc + 1, &rf);
        if (rf) Bail(entry, pc, "8F /r");
        uint32_t v = Pop();
        if (o.reg) *R[o.r] = v;
        else {
          CHK(o.ea, 4);
          W32(o.ea, v);
        }
        pc += 1 + o.len;
        continue;
      }

      case 0xE8: {
        uint32_t next = pc + 5, t = next + M32(pc + 1);
        Push(next);
        SaveFlags();
        Dispatch(c, t, pc);
        LoadFlags();
        pc = next;
        continue;
      }
      case 0xC3:
        c.esp += 4;  // the return address the caller pushed
        SaveFlags();
        return;
      case 0xC2:
        c.esp += 4 + M16(pc + 1);
        SaveFlags();
        return;
      case 0x90: pc++; continue;
      case 0xCC: Bail(entry, pc, "int3");
      default: Bail(entry, pc, "unknown opcode");
    }
  }
#undef RM32
#undef CHK
  Bail(entry, pc, "instruction budget exceeded");
}

}  // namespace

bool RunGenerated(Ctx& c, uint32_t target) {
  if (!g_proc->mem.IsCommitted(target)) return false;
  static uint64_t calls = 0;
  if (calls++ == 0) WarnF("running guest-generated code at %08X (interpreter)\n", target);
  Interp(c).Run(target);
  return true;
}

}  // namespace recomp
