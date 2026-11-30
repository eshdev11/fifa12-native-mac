#!/bin/bash
set -eu
cd "$(dirname "$0")"
if ! /usr/bin/xcode-select -p >/dev/null 2>&1; then
  echo "This one-time build needs Apple's Command Line Tools. Finish the installation, then open this file again."
  /usr/bin/xcode-select --install
  exit 1
fi
exec /usr/bin/python3 ./install.py "$@"
