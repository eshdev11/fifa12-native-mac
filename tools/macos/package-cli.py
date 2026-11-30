#!/usr/bin/env python3
"""Assemble the installer's runtime kit from a working developer build."""
import argparse
import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT / 'port/fifa12'
DEV = PORT / 'out/build'
BUILD = PORT / 'out/cli27'
GAME = ROOT / 'game/FIFA 12/Game'
SCRIPTS = Path(__file__).resolve().parent


def output(*cmd):
    return subprocess.check_output(cmd, text=True)


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    dst.chmod(dst.stat().st_mode | 0o200)


def dependencies(path):
    names = [line.strip().split(' (compatibility version')[0]
             for line in output('otool', '-arch', 'arm64', '-L', path).splitlines()[1:]]
    return [n for n in names if not n.startswith(('/usr/lib/', '/System/Library/'))]


def bundle(kit):
    libs = kit / 'Frameworks'
    search = [BUILD / 'swarc', BUILD / 'swarc/platforms/win32', BUILD / '_deps/sdl3-build']
    sources = {}
    minimum = (27, 0)
    compat = BUILD / 'compatible'
    replacements = {p.name: p for p in [compat/'dav1d/1.5.5/lib/libdav1d.7.dylib',
                                         compat/'svt-av1/4.3.0/lib/libSvtAv1Enc.4.dylib']}
    seven = compat/'7zip-26.06'
    identity = os.environ.get('FIFA12_SIGN_IDENTITY')
    profile = os.environ.get('FIFA12_NOTARY_PROFILE')
    if bool(identity) != bool(profile):
        raise ValueError('Set both FIFA12_SIGN_IDENTITY and FIFA12_NOTARY_PROFILE for distribution')

    def relocate(src, dest, library=False):
        nonlocal minimum
        copy(src, dest)
        metadata = output('otool', '-arch', 'arm64', '-l', src)
        versions = re.findall(r'\bminos (\d+(?:\.\d+)+)', metadata)
        for version in versions:
            minimum = max(minimum, tuple(map(int, version.split('.'))))
        paths = re.findall(r'\bcmd LC_RPATH\s+cmdsize \d+\s+path (.*?) \(offset', metadata)
        args = []
        if library:
            args += ['-id', '@rpath/' + dest.name]
        for name in dependencies(src)[1 if library else 0:]:
            dep = resolve(name, src, paths)
            collect(dep, Path(name).name)
            args += ['-change', name, '@loader_path/' + ('' if library else '../Frameworks/') + Path(name).name]
        for path in dict.fromkeys(paths):
            args += ['-delete_rpath', path]
        if args:
            subprocess.run(['install_name_tool', *args, dest], check=True, stdout=subprocess.DEVNULL)
        sign_args = ['--options', 'runtime', '--timestamp'] if identity else []
        subprocess.run(['codesign', '-fs', identity or '-', *sign_args, dest], check=True, stdout=subprocess.DEVNULL)

    def resolve(name, src, paths):
        if Path(name).name in replacements:
            return replacements[Path(name).name]
        if name.startswith('@rpath/'):
            for folder in [*(Path(p.replace('@loader_path', str(src.parent))) for p in paths), *search]:
                candidate = folder / name[len('@rpath/'):]
                if candidate.is_file():
                    return candidate
        else:
            candidate = Path(name.replace('@loader_path', str(src.parent)))
            if candidate.is_file():
                return candidate
        raise ValueError(f'Cannot resolve {name} required by {src}')

    def collect(src, name):
        if name in sources:
            if sources[name] != src.resolve():
                raise ValueError(f'Conflicting library {name}: {sources[name]} and {src}')
            return
        sources[name] = src.resolve()
        relocate(src, libs / name, True)

    link = []
    for name in dependencies(DEV / 'fifa12'):
        collect(resolve(name, BUILD / 'fifa12', []), Path(name).name)
        link.append(Path(name).name)
    relocate(BUILD / 'swarc/tools/lifter_x86/recomp_lift', kit / 'bin/recomp_lift')
    relocate(seven/'7zz', kit/'bin/7zz')
    if minimum > (27, 0):
        raise ValueError(f'A dependency requires {minimum}, above the macOS 27.0 deployment target')
    (kit / 'link.json').write_text(json.dumps(dict(libs=link, minimum='.'.join(map(str, minimum)))))
    copy(BUILD / 'launcher.o', kit / 'main.o')
    shutil.copytree(PORT / 'symbols', kit / 'symbols')
    shutil.copytree(PORT / 'manifest', kit / 'manifest')
    for header in (ROOT / 'port/x86recomp/src').rglob('*.h'):
        copy(header, kit / 'include' / header.relative_to(ROOT / 'port/x86recomp/src'))
    wine_d3dx = GAME / 'd3dx9_41.dll'
    if hashlib.sha256(wine_d3dx.read_bytes()).hexdigest() != '26c01c63a6ddc7439d36580d995118fd5afa363366f46c7153df218710924def':
        raise ValueError('The support DLL must match the Wine Devel 11.21 version used by the port')
    copy(wine_d3dx, kit / 'support/d3dx9_41.dll')
    modules = []
    for manifest in sorted((kit / 'manifest').glob('*.manifest'), key=lambda p: (p.stem != 'fifa', p.name)):
        name = manifest.stem
        path = GAME / ('fifa.exe' if name == 'fifa' else name + '.dll')
        if not path.exists():
            path, = (GAME / 'dlc').rglob(name + '.dll')
        modules.append(dict(name=name, path=str(path.relative_to(GAME)), sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    (kit / 'modules.json').write_text(json.dumps(modules, indent=2))
    copy(SCRIPTS/'install.py', kit.parent/'install.py')
    copy(SCRIPTS/'Install FIFA 12.command', kit.parent/'start.sh')
    shutil.copytree(SCRIPTS / 'notices', kit / 'notices')
    copy(DEV / '_deps/zydis-src/dependencies/zycore/LICENSE', kit / 'notices/zycore/LICENSE')
    spirv_cross = Path(shutil.which('spirv-cross')).resolve().parents[1]
    copy(spirv_cross / 'LICENSE', kit / 'notices/spirv-cross/LICENSE')
    copy(ROOT / 'port/x86recomp/LICENSE', kit / 'notices/x86recomp-LICENSE')
    copy(ROOT / 'port/x86recomp/NOTICE', kit / 'notices/x86recomp-NOTICE')
    for project, license_name in [('sdl3', 'LICENSE.txt'), ('zydis', 'LICENSE'),
                                  ('coremath', 'LICENSE'), ('softfloat', 'COPYING.txt')]:
        copy(DEV / '_deps' / (project + '-src') / license_name, kit / 'notices' / project / license_name)
    copy(seven/'License.txt', kit/'notices/7zip/License.txt')
    for src in sources.values():
        if src.is_relative_to(compat):
            package, version = src.relative_to(compat).parts[:2]
            prefix = compat
        elif '/Cellar/' in str(src):
            prefix = Path(str(src).split('/Cellar/')[0]) / 'Cellar'
            package, version = src.relative_to(prefix).parts[:2]
        else:
            continue
        for license_file in (prefix/package/version).iterdir():
            if license_file.is_file() and license_file.name.upper().startswith(('COPYING','LICENSE','NOTICE')):
                copy(license_file, kit / 'notices' / package / license_file.name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New .zip path')
    dest = parser.parse_args().output.resolve()
    if dest.exists() or dest.suffix.lower() != '.zip':
        parser.error('Choose a new .zip filename')
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
        folder = Path(temp) / 'FIFA 12 Setup.app'
        contents = folder/'Contents'
        bundle(contents/'Resources/kit')
        copy(SCRIPTS/'icons/Setup.icns', contents/'Resources/Setup.icns')
        copy(SCRIPTS/'icons/Lucide-LICENSE', contents/'Resources/Lucide-LICENSE')
        executable = contents/'MacOS/FIFA12Setup'
        executable.parent.mkdir()
        subprocess.run(['xcrun', 'swiftc', '-O', '-parse-as-library', '-target', 'arm64-apple-macosx27.0',
                        SCRIPTS/'setup/FIFASetup.swift', '-o', executable], check=True)
        with (contents/'Info.plist').open('wb') as plist:
            plistlib.dump(dict(CFBundleIdentifier='local.fifa12.setup', CFBundleName='FIFA 12 Setup',
                               CFBundleExecutable='FIFA12Setup', CFBundleIconFile='Setup.icns',
                               CFBundleShortVersionString='5', CFBundleVersion='5.1',
                               CFBundlePackageType='APPL', LSMinimumSystemVersion='27.0'), plist)
        identity = os.environ.get('FIFA12_SIGN_IDENTITY')
        flags = ['--options', 'runtime', '--timestamp'] if identity else []
        subprocess.run(['codesign', '--force', '--sign', identity or '-', *flags, folder], check=True)
        subprocess.run(['codesign', '--verify', '--deep', '--strict', folder], check=True)
        archive = Path(temp) / 'setup.zip'
        subprocess.run(['/usr/bin/ditto','-c','-k','--norsrc','--noextattr','--keepParent',folder,archive], check=True)
        profile = os.environ.get('FIFA12_NOTARY_PROFILE')
        if profile:
            result = json.loads(output('xcrun', 'notarytool', 'submit', archive, '--keychain-profile',
                                       profile, '--wait', '--output-format', 'json'))
            if result.get('status') != 'Accepted':
                raise ValueError(f'Installer notarization failed: {result}')
        archive.rename(dest)
    print(dest)
