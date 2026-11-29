"""Linear-sweep x86 disassembly stats for a PE32 .text section (Capstone, lite mode)."""
import struct, sys, collections, time
import capstone

XMM = ('xmm',)
MM_REGS = tuple(f'mm{i}' for i in range(8))


def text_section(b):
    pe = struct.unpack_from('<I', b, 0x3C)[0]
    n = struct.unpack_from('<H', b, pe + 6)[0]
    base = struct.unpack_from('<I', b, pe + 24 + 28)[0]
    so = pe + 24 + struct.unpack_from('<H', b, pe + 20)[0]
    for _ in range(n):
        nm = b[so:so + 8].rstrip(b'\0')
        vsz, va, rsz, raw = struct.unpack_from('<IIII', b, so + 8)
        if nm == b'.text':
            return base + va, b[raw:raw + min(vsz, rsz)]
        so += 40
    raise SystemExit('no .text')


def classify(m, ops):
    if 'xmm' in ops:
        if m.endswith(('ss', 'sd')) and not m.startswith(('p', 'mov' + 'sd')) or m in (
                'comiss', 'ucomiss', 'comisd', 'ucomisd', 'cvtsi2ss', 'cvtsi2sd', 'cvttss2si', 'cvttsd2si',
                'cvtss2si', 'cvtsd2si', 'cvtss2sd', 'cvtsd2ss', 'movss', 'movsd'):
            return 'sse_scalar'
        if m.startswith('p') or m in ('movdqa', 'movdqu', 'movd', 'movq', 'cvtdq2ps', 'cvttps2dq', 'cvtps2dq'):
            return 'sse_int'
        return 'sse_packed'
    if any(r in ops.replace('xmm', '') for r in MM_REGS) and not m.startswith('f'):
        return 'mmx'
    if m.startswith('f') and m not in ('fwait',):
        return 'x87'
    return 'int'


def sweep(path):
    t0 = time.time()
    b = open(path, 'rb').read()
    va0, code = text_section(b)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    cats = collections.Counter()
    mnem = collections.Counter()
    sse_mnem = collections.Counter()
    calls = set()
    total = bad = 0
    off = 0
    end = va0 + len(code)
    while off < len(code):
        last = off
        for addr, size, m, ops in md.disasm_lite(code[off:], va0 + off):
            total += 1
            mnem[m] += 1
            c = classify(m, ops)
            cats[c] += 1
            if c.startswith('sse'):
                sse_mnem[m] += 1
            if m == 'call' and ops.startswith('0x'):
                t = int(ops, 16)
                if va0 <= t < end:
                    calls.add(t)
            last = addr - va0 + size
        if last == off:
            bad += 1
            off += 1
        else:
            off = last
    name = path.split('/')[-1]
    print(f'== {name}: .text {len(code) / 1e6:.1f} MB, {total:,} instructions, {len(mnem)} distinct mnemonics, '
          f'{bad} undecodable bytes, {time.time() - t0:.0f}s')
    print(f'   direct-call targets (lower bound on functions): {len(calls):,}')
    for k in ('int', 'x87', 'mmx', 'sse_scalar', 'sse_packed', 'sse_int'):
        print(f'   {k:11} {cats[k]:>10,}  {100 * cats[k] / max(total, 1):5.1f} %')
    print('   top SSE mnemonics:', ', '.join(f'{m} {n:,}' for m, n in sse_mnem.most_common(25)))
    print('   distinct SSE mnemonics:', len(sse_mnem))
    print()


for p in sys.argv[1:]:
    sweep(p)
