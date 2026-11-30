"""Check FIFA switch routing against the developer's own game executable."""
import argparse
import re
import struct
import subprocess
import tempfile
from pathlib import Path
from typing import NamedTuple

PORT = Path(__file__).resolve().parents[1]
GAME = PORT.parents[1] / 'game/FIFA 12/Game/fifa.exe'


class Switch(NamedTuple):
    function: int
    compare: int
    jump: int
    default: int
    entries: int
    index: str


# Instruction addresses and unsigned bounds from the original x86 code.
SWITCHES = (
    Switch(0x4C4450, 0x4C4486, 0x4C4491, 0x4C54EE, 27, 'eax'),
    Switch(0x696A20, 0x696A85, 0x696A89, 0x696AB6, 6, 'edx'),
    Switch(0x7BEF50, 0x7BEF7E, 0x7BEF92, 0x7BF133, 7, 'edx'),
    Switch(0xB1E490, 0xB1E9CF, 0xB1E9D3, 0xB1EA33, 5, 'eax'),
    Switch(0xBA3E00, 0xBA3E69, 0xBA3E6D, 0xBA3E74, 5, 'eax'),
    Switch(0xFEA800, 0xFEB240, 0xFEB24F, 0xFEB591, 4, 'stack'),
)


def text_section(image):
    pe = struct.unpack_from('<I', image, 60)[0]
    base = struct.unpack_from('<I', image, pe + 52)[0]
    sections = struct.unpack_from('<H', image, pe + 6)[0]
    start = pe + 24 + struct.unpack_from('<H', image, pe + 20)[0]
    for i in range(sections):
        section = start + 40 * i
        if image[section:section + 8].rstrip(b'\0') == b'.text':
            rva, size, offset = struct.unpack_from('<III', image, section + 12)
            return base + rva, image[offset:offset + size]
    raise ValueError('Missing .text section in fifa.exe')


def read_table(code, base, switch):
    offset = switch.jump - base
    if code[offset:offset + 2] != b'\xff\x24':
        raise ValueError(f'Unexpected jump instruction at {switch.jump:08X}')
    address = struct.unpack_from('<I', code, offset + 3)[0]
    targets = struct.unpack_from(f'<{switch.entries}I', code, address - base)
    return address, targets


def instrument(source, switch, targets):
    # Run the actual emitted compare and jump. Stop at the first landed label
    # so the test does not require game state or call unrelated functions.
    declaration = f'void f_{switch.function:08X}(::recomp::Ctx& c) {{'
    prologue = source[:re.search(r'^void f_\w+\(::recomp::Ctx& c\) \{', source, re.M).start()]
    body = declaration + source.split(declaration, 1)[1].split('\n}', 1)[0]
    guard = f'  {{ // {switch.compare:08X} cmp'
    if guard not in body or '  LIFT_ENTER' not in body:
        raise ValueError(f'Cannot instrument compare at {switch.compare:08X}')
    body = body.replace('  LIFT_ENTER', '  LIFT_ENTER\n  goto test_guard;', 1)
    body = body.replace(guard, 'test_guard:\n' + guard, 1)
    for target in set(targets) | {switch.default}:
        label = f'L_{target:08X}:'
        body = body.replace(label, label + f' landed = 0x{target:X}; return;')
    return prologue + body + '\n}\n}\n'


def cases(switch, address, targets):
    bound = switch.entries - 1
    lines = ['{ recomp::Ctx c{}; c.esp = 0x800;',
             f'c.ebx = {bound}; c.edi = {bound}; c.ecx = 1;']
    for i, target in enumerate(targets):
        lines.append(f'recomp::lift::Wr<uint32_t>(recomp::g_guest_base, {address + 4*i}u, {target}u);')
    inputs = list(enumerate(targets)) + [(bound + 1, switch.default), (0xffffffff, switch.default)]
    for index, expected in inputs:
        if switch.index == 'stack':
            lines.append(f'recomp::lift::Wr<uint32_t>(recomp::g_guest_base, c.esp + 0x2cu, {index}u);')
        else:
            lines.append(f'c.{switch.index} = {index}u;')
        lines.append(f'check(c, recomp::gen::f_{switch.function:08X}, {switch.jump}, {index}u, {expected});')
    if switch.jump == 0x7BEF92:
        lines.append(f'c.edx = 6; c.ecx = 0; check(c, recomp::gen::f_007BEF50, {switch.jump}, 6, {targets[0]});')
    return '\n'.join(lines + ['}'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lifter', type=Path)
    parser.add_argument('--compiler', default='clang++')
    parser.add_argument('--manifest', type=Path, default=PORT / 'manifest/fifa.manifest')
    parser.add_argument('--gap-report', type=Path, help='Check a full multi-module translation for new FIFA gaps')
    args = parser.parse_args()
    base, code = text_section(GAME.read_bytes())
    if args.gap_report:
        for row in args.gap_report.read_text().splitlines():
            if row and not row.startswith('#') and base <= int(row.split()[1], 16) < base + len(code):
                raise SystemExit('Unresolved FIFA switch: ' + row)
        return
    if not args.lifter:
        parser.error('--lifter is required for the native branch test')
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        generated = work / 'generated'
        subprocess.run([args.lifter, '--exe', GAME, '--symbols', PORT / 'symbols/fifa',
                        '--manifest', args.manifest, '--only', ','.join(f'{s.function:X}' for s in SWITCHES),
                        '--out', generated], check=True)
        sources = [p.read_text() for p in generated.glob('gen_*.cpp')]
        probe = ['#include "x86/lifted.h"\n#include <cstdio>\n#include <vector>',
                 'static unsigned landed; namespace recomp { uint8_t* g_guest_base;',
                 'void Dispatch(Ctx&, uint32_t, uint32_t) { landed = 0; } }']
        tests = []
        memory_size = 0
        for switch in SWITCHES:
            address, targets = read_table(code, base, switch)
            definition = f'void f_{switch.function:08X}(::recomp::Ctx& c) {{'
            source, = (s for s in sources if definition in s)
            probe.append(instrument(source, switch, targets))
            tests.append(cases(switch, address, targets))
            memory_size = max(memory_size, address + 4 * len(targets))
        probe.append("""
static int failures, checks;
static void check(recomp::Ctx& c, recomp::GuestFn fn, unsigned site, unsigned index, unsigned expected) {
    landed = 0;
    fn(c);
    ++checks;
    if (landed != expected) {
        std::fprintf(stderr, "jump %08X index %u: expected %08X, reached %08X\\n", site, index, expected, landed);
        ++failures;
    }
}
int main() {
""")
        probe.append(f'std::vector<uint8_t> memory({memory_size}); recomp::g_guest_base = memory.data();')
        probe.extend(tests)
        probe.append('std::printf("%d/%d switch checks passed\\n", checks-failures, checks); return failures != 0; }')
        source = work / 'probe.cpp'
        source.write_text('\n'.join(probe))
        subprocess.run([args.compiler, '-std=c++20', '-O2', '-I', PORT.parent / 'x86recomp/src',
                        source, '-o', work / 'probe'], check=True)
        subprocess.run([work / 'probe'], check=True)


if __name__ == '__main__':
    main()
