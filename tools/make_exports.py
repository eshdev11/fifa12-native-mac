"""Write a PE32 image's export table as the lifter's exports.tsv.

    python3 -I make_exports.py <image.dll|exe> <out.tsv>

Columns: va (hex, at the preferred base), kind (func if it points into an
executable section, else data), ordinal, name (empty if by ordinal only).
Forwarded exports (RVA inside the export directory) are left out.
"""
import struct
import sys


def main(path, out):
    b = open(path, 'rb').read()
    pe = struct.unpack_from('<I', b, 0x3C)[0]
    nsec = struct.unpack_from('<H', b, pe + 6)[0]
    optsz = struct.unpack_from('<H', b, pe + 20)[0]
    opt = pe + 24
    base = struct.unpack_from('<I', b, opt + 28)[0]
    exp_rva, exp_size = struct.unpack_from('<II', b, opt + 96)
    secs = []
    so = opt + optsz
    for _ in range(nsec):
        vsz, va, rsz, raw = struct.unpack_from('<IIII', b, so + 8)
        ch = struct.unpack_from('<I', b, so + 36)[0]
        secs.append((va, max(vsz, rsz), raw, bool(ch & 0x20000000)))
        so += 40

    def off(rva):
        for va, size, raw, _ in secs:
            if va <= rva < va + size:
                return rva - va + raw
        raise ValueError(hex(rva))

    def is_code(rva):
        return any(va <= rva < va + size and x for va, size, _, x in secs)

    rows = []
    if exp_rva:
        d = off(exp_rva)
        ord_base, nfun, nnames, afun, anames, aords = struct.unpack_from('<IIIIII', b, d + 16)
        names = {}
        for i in range(nnames):
            nrva = struct.unpack_from('<I', b, off(anames) + 4 * i)[0]
            idx = struct.unpack_from('<H', b, off(aords) + 2 * i)[0]
            s = off(nrva)
            names[idx] = b[s:b.index(b'\0', s)].decode('latin1')
        for i in range(nfun):
            rva = struct.unpack_from('<I', b, off(afun) + 4 * i)[0]
            if not rva or exp_rva <= rva < exp_rva + exp_size:
                continue  # unused slot or forwarder
            kind = 'func' if is_code(rva) else 'data'
            rows.append(f'{base + rva:08X}\t{kind}\t{ord_base + i}\t{names.get(i, "")}')
    with open(out, 'w') as f:
        f.write('va\tkind\tordinal\tname\n')
        f.write('\n'.join(rows) + ('\n' if rows else ''))
    print(f'{path.split("/")[-1]}: {len(rows)} exports -> {out}')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
