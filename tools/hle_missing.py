#!/usr/bin/env python3
"""Windows imports of FIFA 12's modules that the runtime does not implement.

After the GTA IV port's tools/hle_missing.py (wojackbro/recompiv): every import
of the game's modules, minus what x86recomp's HLE registers and what the
statically lifted DLLs (msvcr90, msvcp90, d3dx9_41) export. What is left
fails only when called, so this finds crashes before a game mode hits them.

Usage: python3 -I tools/hle_missing.py <game Game folder> <x86recomp dir>
"""
import collections
import os
import re
import struct
import sys

game, recomp = sys.argv[1], sys.argv[2]
modules = ["fifa.exe", "msvcr90.dll", "msvcp90.dll", "d3dx9_41.dll"]
for root, _, files in os.walk(os.path.join(game, "dlc")):
    modules += [os.path.relpath(os.path.join(root, f), game) for f in files if f.lower().endswith(".dll")]
static = {"msvcr90.dll", "msvcp90.dll", "d3dx9_41.dll"}
alias = {"wsock32.dll": "ws2_32.dll"}


def pe(path):
    d = open(path, "rb").read()
    o = struct.unpack_from("<I", d, 0x3C)[0]
    ns = struct.unpack_from("<H", d, o + 6)[0]
    opt = struct.unpack_from("<H", d, o + 20)[0]
    secs = [struct.unpack_from("<IIII", d, o + 24 + opt + 40 * i + 8) for i in range(ns)]

    def off(rva):
        for vs, va, rs, ro in secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + ro
        raise ValueError(hex(rva))

    def cstr(rva):
        p = off(rva)
        return d[p:d.index(b"\0", p)].decode("latin1")

    dd = o + 24 + 96
    imports, exports = [], set()
    irva = struct.unpack_from("<I", d, dd + 8)[0]
    if irva:
        p = off(irva)
        while True:
            ilt, _, _, name, iat = struct.unpack_from("<IIIII", d, p)
            if not name:
                break
            dll = cstr(name).lower()
            q = off(ilt or iat)
            while True:
                e = struct.unpack_from("<I", d, q)[0]
                if not e:
                    break
                imports.append((dll, "#%d" % (e & 0xFFFF) if e & 0x80000000 else cstr(e + 2)))
                q += 4
            p += 20
    erva = struct.unpack_from("<I", d, dd)[0]
    if erva:
        p = off(erva)
        n_names, names = struct.unpack_from("<I", d, p + 24)[0], struct.unpack_from("<I", d, p + 32)[0]
        for i in range(n_names):
            exports.add(cstr(struct.unpack_from("<I", d, off(names) + 4 * i)[0]))
    return imports, exports


src = ""
for root, _, files in os.walk(recomp):
    if "/tests" in root or "/tools" in root:
        continue
    for f in files:
        if f.endswith(".cpp"):
            src += open(os.path.join(root, f), errors="ignore").read()
have = set()
for m in re.finditer(r'\bHLE(?:64|32)?\(\s*"([^"]+)"\s*,\s*([A-Za-z_0-9]+)', src):
    have.add((m.group(1).lower(), m.group(2)))
for m in re.finditer(r'\bHLE_NAMED[A-Z0-9]*\(\s*"([^"]+)"\s*,\s*"([^"]+)"', src):
    have.add((m.group(1).lower(), m.group(2)))
for m in re.finditer(r'Registrar\s+\w+\s*[{(]\s*"([^"]+)"\s*,\s*"([^"]+)"', src):
    have.add((m.group(1).lower(), m.group(2)))
for m in re.finditer(r'RECOMP_WS2\w*\(\s*(?:\d+\s*,\s*)?([A-Za-z_][A-Za-z_0-9]*)', src):
    have.add(("ws2_32.dll", m.group(1)))

exports = {}
rows = []
for m in modules:
    imps, exps = pe(os.path.join(game, m))
    exports[os.path.basename(m).lower()] = exps
    rows += [(m, dll, fn) for dll, fn in imps]

miss = collections.defaultdict(lambda: collections.defaultdict(set))
for mod, dll, fn in rows:
    dll = alias.get(dll, dll)
    if dll in static and fn in exports.get(dll, ()):
        continue
    if dll.startswith("api-ms-") or (dll, fn) in have:
        continue
    if dll in ("ucrtbase.dll", "ntdll.dll") and fn in exports["msvcr90.dll"]:
        continue  # bound to msvcr90's export (BindStaticOrHle)
    miss[dll][fn].add(os.path.basename(mod))

total = sum(len(v) for v in miss.values())
print("HLE entries %d, imports %d, missing %d" % (len(have), len(rows), total))
for dll in sorted(miss, key=lambda k: -len(miss[k])):
    names = sorted(miss[dll])
    print("%-16s %3d" % (dll, len(names)))
    by = collections.defaultdict(list)
    for n in names:
        by[", ".join(sorted(miss[dll][n]))].append(n)
    for mods, ns in sorted(by.items()):
        print("    from %s: %s" % (mods, " ".join(ns)))
