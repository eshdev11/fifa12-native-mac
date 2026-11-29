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
