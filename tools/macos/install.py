"""Interactive FIFA 12 ARM64 application installer. Requires Apple's developer tools."""
import argparse
import ctypes
import datetime
import fcntl
import hashlib
import json
import os
import platform
import plistlib
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

KIT = Path(__file__).resolve().parent / 'kit'
ARCHIVE_SHA256 = 'd19be62cd783f36cdcac013a25a4165cb113de6a02bab42eace67fdf6030f4f4'
IDENTIFIER = 'local.fifa12.native'
MODULE_ORDER = ['fifa', 'msvcr90', 'msvcp90', 'd3dx9_41', 'FootballCompEngzf',
                'CardsDLLzf', 'eurodllzf', 'powdllzf']
BASES = dict(d3dx9_41='14000000', FootballCompEngzf='10000000', CardsDLLzf='11000000',
             eurodllzf='12000000', powdllzf='13000000')


class Progress:
    def __init__(self, log):
        self.log = log
        self.start = time.monotonic()

    def say(self, message):
        seconds = int(time.monotonic() - self.start)
        line = f'[{seconds // 60:02d}:{seconds % 60:02d}] {message}'
        print(line, flush=True)
        print(line, file=self.log, flush=True)

    def run(self, args, cwd=None, status=None):
        print('$', ' '.join(shlex.quote(str(a)) for a in args), file=self.log, flush=True)
        proc = subprocess.Popen(args, cwd=cwd, stdout=self.log, stderr=subprocess.STDOUT,
                                start_new_session=True)
        try:
            while True:
                try:
                    code = proc.wait(timeout=8)
                    break
                except subprocess.TimeoutExpired:
                    detail = status() if status else f'{Path(args[0]).name} running'
                    # make and clang delegate work. Count the whole child process group.
                    snapshot = subprocess.run(['/bin/ps', '-A', '-o', 'pgid=,pcpu='],
                                              text=True, capture_output=True)
                    cores = sum(float(row[1]) for row in
                                (line.split() for line in snapshot.stdout.splitlines())
                                if len(row) == 2 and row[0] == str(proc.pid)) / 100
                    self.say(f'{detail} (PID {proc.pid}, {cores:.1f} CPU cores in use)')
            if code:
                raise ValueError(f'{Path(args[0]).name} exited with status {code}. See the log for details.')
        except BaseException:
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGTERM)
                proc.wait()
            raise


def drop_path(raw):
    raw = raw.strip()
    if Path(raw).expanduser().exists():
        return Path(raw).expanduser()
    parts = shlex.split(raw)
    if len(parts) != 1:
        raise ValueError('Drop one archive or game folder, then press Return.')
    return Path(parts[0]).expanduser()


def verify_archive(path, report):
    digest = hashlib.sha256()
    size = path.stat().st_size
    done = 0
    last = time.monotonic()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(4 << 20), b''):
            digest.update(chunk)
            done += len(chunk)
            if time.monotonic() - last >= 4:
                report.say(f'Checking archive: {done / 1e9:.2f}/{size / 1e9:.2f} GB ({done * 100 // size}%)')
                last = time.monotonic()
    if digest.hexdigest() != ARCHIVE_SHA256:
        raise ValueError('This archive differs from the supported FIFA 12.7z. For a repacked copy, select its extracted game folder.')


def copied_size(folder):
    return sum(f.stat().st_size for f in folder.rglob('*') if f.is_file()) / 1e9


def wait_for_game_to_quit(dest, report, gui):
    binary = (dest / 'Contents/MacOS/fifa12').resolve()
    libproc = ctypes.CDLL('/usr/lib/libproc.dylib')
    path = ctypes.create_string_buffer(4096)  # PROC_PIDPATHINFO_MAXSIZE
    while binary.exists():
        pids = subprocess.check_output(['/bin/ps', '-A', '-o', 'pid=']).split()
        if not any(libproc.proc_pidpath(int(pid), path, len(path)) > 0
                   and os.path.realpath(os.fsdecode(path.value)) == str(binary)
                   for pid in pids):
            return
        report.say('Save your game and quit FIFA 12 to continue.')
        if gui:
            print('FIFA12_SETUP_WAIT_FOR_QUIT', flush=True)
        else:
            print('Press Return to retry, or type cancel to stop.', flush=True)
        reply = sys.stdin.readline()
        if not reply or reply.strip().lower() not in ('', 'retry'):
            raise KeyboardInterrupt


def install(source, dest, work, jobs, report, gui):
    info = json.loads((KIT / 'link.json').read_text())
    minimum = tuple(map(int, info['minimum'].split('.')))
    version = tuple(map(int, platform.mac_ver()[0].split('.')))
    if platform.machine() != 'arm64' or version[:1] != (27,) or version < minimum:
        raise ValueError('This kit supports Apple Silicon running macOS 27.x.')
    if shutil.disk_usage(work).free < 15 * 1024**3:
        raise ValueError('Allow at least 15 GiB of free staging space on the destination volume.')
    report.say('Checking build tools and installer helpers')
    report.run(['/usr/bin/make', '--version'])
    probe = work/'probe.cpp'
    probe.write_text('#include <vector>\nint main() { return std::vector<int>{}.size(); }\n')
    report.run(['/usr/bin/clang++', '-arch', 'arm64', '-std=c++20', '-flto=thin',
                '-mmacosx-version-min=27.0', probe, '-o', work/'probe'])
    report.run([KIT/'bin/7zz', 'i'])
    lift = subprocess.run([KIT/'bin/recomp_lift'], capture_output=True)
    if b'usage: recomp_lift' not in lift.stderr:
        raise ValueError('The bundled translator failed its startup check.')
    app = work / 'FIFA 12.app'
    contents = app / 'Contents'
    game = contents / 'Resources/Game'
    binary = contents / 'MacOS/fifa12'
    binary.parent.mkdir(parents=True)
    game.parent.mkdir(parents=True)
    report.say('[1/7] Checking source files')
    redist = Path('__Installer/vc/vc2008sp1/redist/vcredist_x86.exe')
    if source.is_file():
        verify_archive(source, report)
        report.say('[2/7] Extracting FIFA game data with 7-Zip')
        report.run([KIT/'bin/7zz', 'x', '-mmt=on', '-y', f'-o{work}', source,
                    'FIFA 12/Game', str(Path('FIFA 12') / redist)],
                   status=lambda: f'Extracting: {copied_size(work / "FIFA 12"):.2f} GB written')
        (work / 'FIFA 12/Game').rename(game)
        crt = work / 'FIFA 12' / redist
    elif source.is_dir():
        original = next((p for p in [source, source/'Game', source/'FIFA 12/Game'] if (p/'fifa.exe').is_file()), None)
        if not original:
            raise ValueError('Cannot find Game/fifa.exe in that folder.')
        if work.is_relative_to(original) or any(p.is_symlink() for p in original.rglob('*')):
            raise ValueError('Select an ordinary game directory without symlinks and a destination outside it.')
        report.say('[2/7] Copying the extracted game folder')
        report.run(['/usr/bin/ditto', original, game], status=lambda: f'Copying: {copied_size(game):.2f} GB written')
        crt = original.parent / redist
    else:
        raise ValueError(f'File or directory not found: {source}')
    report.say('[3/7] Preparing and checking the eight executable modules')
    if not all((game / n).is_file() for n in ('msvcp90.dll', 'msvcr90.dll')):
        if not crt.is_file():
            raise ValueError('Missing x86 Visual C++ runtime. Select the full FIFA archive or its original installation folder.')
        report.run(['/usr/bin/tar', '-xf', crt, '-C', work, 'vc_red.cab'])
        report.run([KIT/'bin/7zz', 'e', '-tCab', f'-o{work}', work/'vc_red.cab',
                    'nosxs_msvcp90.dll', 'nosxs_msvcr90.dll'])
        for name in ('msvcp90.dll', 'msvcr90.dll'):
            (work / ('nosxs_' + name)).replace(game / name)
    for index in range(7):
        for suffix in ('bh', 'big'):
            asset = game / f'data{index}.{suffix}'
            if not asset.is_file() or asset.stat().st_size == 0:
                raise ValueError(f'Missing game data: {asset.name}')
    shutil.copyfile(KIT / 'support/d3dx9_41.dll', game / 'd3dx9_41.dll')
    modules = {m['name']: m for m in json.loads((KIT / 'modules.json').read_text())}
    generated = work / 'build'
    generated.mkdir()
    args = [KIT / 'bin/recomp_lift']
    for name in MODULE_ORDER:
        m = modules[name]
        path = game / m['path']
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != m['sha256']:
            raise ValueError(f'Missing or incompatible module: {m["path"]}')
        args += ['--exe' if name == 'fifa' else '--module', path, '--symbols', KIT/'symbols'/name,
                 '--manifest', KIT/'manifest'/(name + '.manifest')]
        if name in BASES:
            args += ['--base', BASES[name]]
    report.say('[4/7] Translating game code to C++')
    report.run([*args, '--out', generated],
               status=lambda: f'Translator running; {sum(1 for _ in generated.glob("*.cpp"))} source files emitted')
    sources = sorted(generated.glob('*.cpp'))
    if not sources or not (generated/'table.cpp').is_file():
        raise ValueError('Translator did not generate the expected sources.')
    report.say(f'[5/7] Compiling {len(sources)} files with {jobs} workers')
    # Relative filenames keep the generated makefile independent of Finder paths.
    os.symlink(KIT/'include', generated/'include')
    makefile = generated/'Makefile'
    makefile.write_text('all: ' + ' '.join(p.stem+'.o' for p in sources) +
                        '\n%.o: %.cpp\n\t/usr/bin/clang++ -std=gnu++20 -arch arm64 -mmacosx-version-min=27.0 -mcpu=apple-m1 -Iinclude '
                        '-O2 -g0 -DNDEBUG -fno-strict-aliasing -fnon-call-exceptions -fno-stack-protector '
                        '-ffp-contract=off -fno-fast-math -fno-omit-frame-pointer -mno-omit-leaf-frame-pointer '
                        '-mno-red-zone -flto=thin -c $< -o $@\n')
    report.run(['/usr/bin/make', '-j', str(jobs)], cwd=generated,
               status=lambda: f'Compiling: {sum(1 for _ in generated.glob("*.o"))}/{len(sources)} objects written')
    report.say('[6/7] Linking the ARM64 executable and bundling its libraries')
    frameworks = contents/'Frameworks'
    shutil.copytree(KIT/'Frameworks', frameworks)
    shutil.copytree(KIT/'notices', contents/'Resources/Notices')
    report.run(['/usr/bin/clang++','-arch','arm64','-mmacosx-version-min=27.0','-flto=thin','-Wl,-export_dynamic',
                '-Wl,-rpath,@executable_path/../Frameworks','-o',binary,KIT/'main.o',
                *[p.with_suffix('.o') for p in sources], *[frameworks/n for n in info['libs']]])
    report.run(['/usr/bin/sips', '-s', 'format', 'icns', game/'fifapc.ico',
                '--out', contents/'Resources/FIFA12.icns'])
    with (contents/'Info.plist').open('wb') as f:
        plistlib.dump(dict(CFBundleIdentifier=IDENTIFIER, CFBundleExecutable='fifa12', CFBundleName='FIFA 12',
                           CFBundleIconFile='FIFA12.icns', CFBundlePackageType='APPL', CFBundleVersion='1', LSMinimumSystemVersion=info['minimum'],
                           LSEnvironment={'FIFA12_DIRECT_METAL': '1', 'FIFA12_METAL_PRESENT': '1'}, NSHighResolutionCapable=True), f)
    report.say('[7/7] Signing locally, verifying the app, and installing it')
    report.run(['/usr/bin/codesign','--force','--sign','-',app])
    report.run(['/usr/bin/codesign','--verify','--deep','--strict',app])
    if dest.exists():
        wait_for_game_to_quit(dest, report, gui)
        # Atomically exchange on the same volume. The old bundle is now in staging.
        swap = ctypes.CDLL(None, use_errno=True).renamex_np
        if swap(os.fsencode(app), os.fsencode(dest), 2):
            raise OSError(ctypes.get_errno(), 'Could not atomically replace the installed app')
    else:
        app.rename(dest)
    report.say(f'Installed {dest}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', nargs='?', help='FIFA 12.7z or extracted game folder')
    parser.add_argument('--applications', type=Path, help='Destination directory')
    parser.add_argument('--gui', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--replace', action='store_true', help='Replace an existing installation of this port')
    parser.add_argument('--jobs', type=int, default=min(os.cpu_count() or 1, 8))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    logs = Path.home()/'Library/Logs/FIFA 12 Setup'
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix=datetime.datetime.now().strftime('%Y%m%d-%H%M%S-'),
                                     suffix='.log', dir=logs, mode='w', delete=False) as log:
        report = Progress(log)
        report.say(f'Install log: {log.name}')
        try:
            source = Path(args.source).expanduser() if args.source else drop_path(input(
                'Drag FIFA 12.7z from Finder into this window, then press Return:\n> '))
            source = source.resolve(strict=True)
            apps = args.applications or (Path('/Applications') if os.access('/Applications', os.W_OK)
                                         else Path.home()/'Applications')
            apps = apps.expanduser().resolve()
            apps.mkdir(parents=True, exist_ok=True)
            dest = apps/'FIFA 12.app'
            report.say(f'Source: {source}\nDestination: {dest}')
            # Directory lock is automatically released on exit/cancellation.
            fd = os.open(apps, os.O_RDONLY)
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                if dest.is_symlink():
                    raise ValueError('Destination is a symlink; choose a different applications directory.')
                if dest.exists():
                    if not args.replace:
                        raise ValueError(f'{dest} exists. Use --replace to update it.')
                    with (dest/'Contents/Info.plist').open('rb') as plist:
                        if plistlib.load(plist).get('CFBundleIdentifier') != IDENTIFIER:
                            raise ValueError('The existing app is a different application.')
                    wait_for_game_to_quit(dest, report, args.gui)
                with tempfile.TemporaryDirectory(prefix='.fifa12-setup-', dir=apps) as staging:
                    install(source, dest, Path(staging), args.jobs, report, args.gui)
            finally:
                os.close(fd)
        except (OSError, subprocess.CalledProcessError, ValueError, KeyboardInterrupt, EOFError, plistlib.InvalidFileException) as err:
            reason = 'Cancelled by user' if isinstance(err, KeyboardInterrupt) else str(err) or type(err).__name__
            report.say(f'Installation stopped: {reason}  Log: {log.name}')
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
