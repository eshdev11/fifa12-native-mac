#!/bin/bash
# Translate the user's own FIFA 12 binaries to C++ (generated/).
#
#   tools/lift.sh [recomp_lift binary] [output directory]
#
# Inputs: ../../game/FIFA 12/Game (fifa.exe, msvcr90.dll, msvcp90.dll, dlc\*zf.dll)
# and the Ghidra exports in ../../analysis/exports/<module>/.
set -euo pipefail

HERE="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GAME="$ROOT/game/FIFA 12/Game"
EXPORTS="$ROOT/analysis/exports"
SYMS="$HERE/symbols"
LIFT="${1:-$HERE/out/build/swarc/recomp_lift}"
[ -x "$LIFT" ] || LIFT="$(find "$HERE/out" -name recomp_lift -type f -perm -u+x | head -1)"
[ -x "$LIFT" ] || { echo "recomp_lift not built yet"; exit 1; }

# module name | image path | Ghidra export dir | --base (empty: preferred)
MODULES=(
  "fifa|$GAME/fifa.exe|$EXPORTS/fifa|"
  "msvcr90|$GAME/msvcr90.dll|$EXPORTS/msvcr90|"
  "msvcp90|$GAME/msvcp90.dll|$EXPORTS/msvcp90|"
  "d3dx9_41|$GAME/d3dx9_41.dll|$EXPORTS/d3dx9_41|14000000"
  "FootballCompEngzf|$GAME/dlc/dlc_FootballCompEng/dlc/FootballCompEng/FootballCompEngzf.dll|$EXPORTS/FootballCompEngzf|10000000"
  "CardsDLLzf|$GAME/dlc/dlc_CardsDLL/dlc/CardsDLLzf.dll|$EXPORTS/CardsDLLzf|11000000"
  "eurodllzf|$GAME/dlc/dlc_eurodll/dlc/eurodll/eurodllzf.dll|$EXPORTS/eurodllzf|12000000"
  "powdllzf|$GAME/dlc/dlc_powdll/dlc/powdll/powdllzf.dll|$EXPORTS/powdllzf|13000000"
)

args=()
for row in "${MODULES[@]}"; do
  IFS='|' read -r name img exp base <<<"$row"
  mkdir -p "$SYMS/$name"
  cp "$exp/functions.tsv" "$SYMS/$name/functions.tsv"
  cp "$exp/jumptables.tsv" "$SYMS/$name/jumptables.tsv"
  python3 -I "$ROOT/tools/make_exports.py" "$img" "$SYMS/$name/exports.tsv"
  manifest=()
  [ -f "$HERE/manifest/$name.manifest" ] && manifest=(--manifest "$HERE/manifest/$name.manifest")
  if [ "$name" = fifa ]; then
    args+=(--exe "$img" --symbols "$SYMS/$name" ${manifest[@]+"${manifest[@]}"})
  else
    args+=(--module "$img" --symbols "$SYMS/$name" ${manifest[@]+"${manifest[@]}"})
    [ -n "$base" ] && args+=(--base "$base")
  fi
done

generated="${2:-$HERE/generated}"
mkdir -p "$generated"
time "$LIFT" "${args[@]}" --out "$generated"
python3 -I "$HERE/tests/jump_tables.py" --gap-report "$generated/../jumptable_gaps.txt"
python3 -I "$HERE/tests/jump_tables.py" --audit "$generated"
