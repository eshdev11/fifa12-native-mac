#!/bin/bash
# Live status of the FIFA 12 port's translate / build / launch loop.
#   tools/status.sh        (Ctrl-C to stop)
A="$(cd "$(dirname "$0")/.." && pwd)/analysis"
while true; do
  clear
  echo "FIFA 12 port status  ($(date +%H:%M:%S))"
  echo "------------------------------------------------------------"
  if pgrep -f 'recomp_lift --' >/dev/null; then
    echo "STEP: translating (recomp_lift), ~2 min"
  elif pgrep -f 'ninja.*fifa12' >/dev/null; then
    b=$(ls -t "$A"/fifa12_build*.log 2>/dev/null | head -1)
    echo "STEP: building  $(grep -oE '^\[[0-9]+/[0-9]+\]' "$b" 2>/dev/null | tail -1)"
  elif pgrep -f 'out/build/fifa12 ' >/dev/null; then
    echo "STEP: FIFA 12 is running (window open)"
  elif pgrep -f 'analyzeHeadless' >/dev/null; then
    echo "STEP: Ghidra analysis"
  else
    echo "STEP: idle"
  fi
  r=$(ls -t "$A"/run*.log 2>/dev/null | head -1)
  if [ -n "$r" ]; then
    echo
    echo "latest run: $(basename "$r")"
    echo "  reached:  $(grep -E -- '----- (Begin|End) ' "$r" | tail -1)"
    echo "  last:     $(grep -E '^FATAL|^exit=' "$r" | head -1 | cut -c1-110)"
  fi
  sleep 2
done
