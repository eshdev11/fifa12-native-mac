import struct, sys, math, collections

def parse(path):
    b = open(path, 'rb').read()
    pe = struct.unpack_from('<I', b, 0x3C)[0]
    nsec = struct.unpack_from('<H', b, pe + 6)[0]
    optsz = struct.unpack_from('<H', b, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from('<H', b, opt)[0]
    entry = struct.unpack_from('<I', b, opt + 16)[0]
    imgbase = struct.unpack_from('<I', b, opt + 28)[0]
    ts = struct.unpack_from('<I', b, pe + 8)[0]
    linker = (b[opt + 2], b[opt + 3])
    dd = opt + 96
    dirs = [struct.unpack_from('<II', b, dd + 8 * i) for i in range(16)]
    secs = []
    so = opt + optsz
    for i in range(nsec):
        name = b[so:so + 8].rstrip(b'\0').decode('latin1')
        vsz, va, rsz, raw = struct.unpack_from('<IIII', b, so + 8)
        ch = struct.unpack_from('<I', b, so + 36)[0]
        data = b[raw:raw + rsz]
        ent = 0.0
        if data:
            c = collections.Counter(data)
            ent = -sum(v / len(data) * math.log2(v / len(data)) for v in c.values())
        secs.append((name, va, vsz, raw, rsz, ch, ent))
        so += 40

    def off(rva):
        for n, va, vsz, raw, rsz, ch, e in secs:
            if va <= rva < va + max(vsz, rsz):
                return rva - va + raw
        return None

    def cstr(o):
        e = b.index(b'\0', o)
        return b[o:e].decode('latin1')

    print(f'== {path.split("/")[-1]}  magic={hex(magic)} base={hex(imgbase)} entry={hex(entry)} '
          f'timestamp={ts} linker={linker[0]}.{linker[1]}')
    for s in secs:
        print(f'  section {s[0]:8} va={hex(s[1]):10} vsz={s[2]:>10} rawsz={s[4]:>10} entropy={s[6]:.2f}')
    entsec = [s[0] for s in secs if s[1] <= entry < s[1] + s[2]]
    print('  entry in section:', entsec)
    irva = dirs[1][0]
    o = off(irva)
    res = collections.OrderedDict()
    while o is not None:
        oft, _, _, nm, ft = struct.unpack_from('<IIIII', b, o)
        if nm == 0:
            break
        dll = cstr(off(nm))
        t = off(oft or ft)
        fns = []
        while True:
            v = struct.unpack_from('<I', b, t)[0]
            if v == 0:
                break
            if v & 0x80000000:
                fns.append(f'#{v & 0xffff}')
            else:
                fns.append(cstr(off(v) + 2))
            t += 4
        res[dll] = fns
        o += 20
    for dll, fns in res.items():
        print(f'  {dll} ({len(fns)}): {", ".join(fns)}')
    print('  total imports:', sum(len(f) for f in res.values()))
    print('  delay-import dir:', dirs[13], ' TLS dir:', dirs[9], ' CLR dir:', dirs[14])

for p in sys.argv[1:]:
    parse(p)
    print()
