# FIFA 12 native Apple Silicon port (personal)

Static recompilation of FIFA 12 PC v1.5.0.0 (`fifa.exe`, 32-bit x86, D3D9) to arm64 + Metal.

| Folder | What |
|---|---|
| `game/FIFA 12/` | the extracted game (never committed) |
| `refs/` | reference recompiler projects (shallow clones) |
| `analysis/` | Ghidra project and exports (never committed) |
| `port/` | the port itself, built on x86recomp |
| `tools/` | small scripts: `peimports.py` (import table), `sweep.py` (instruction stats) |

Stack: x86recomp (translator, Win32, D3D9 -> Metal, DirectSound, XInput) + Microsoft's real
msvcr90/msvcp90 translated from the game's vcredist (Wine as fallback) + NFS MW's D3DX effects as reference.

Measured: 6.39M instructions, ~11 % SSE, 486 imports (80 % already named in the reference projects).

## macOS 27 CLI installer

From a working developer checkout with the supported binaries, populated symbols, and a built native port, run `tools/macos/build-kit.sh "/path/to/FIFA 12 Setup.zip"` to produce the installer kit. Use a new output filename. The kit includes the runtime and translation metadata. The user supplies their game archive.

On an Apple Silicon Mac running macOS 27.x, unzip the kit and open **Install FIFA 12.command**. Drop **FIFA 12.7z** into Terminal and press Return. The one-time native build uses Apple's Command Line Tools. Progress appears in Terminal and the full install log is saved under `~/Library/Logs/FIFA 12 Setup/`. Run the command with `--help` for an extracted folder, a custom destination, or an update.
