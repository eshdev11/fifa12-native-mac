#!/bin/bash
# Developer-side build. Run from a checkout that already builds and runs FIFA.
set -euo pipefail
cd "$(dirname "$0")/../.."
release=port/fifa12/out/cli27
deps="$PWD/port/fifa12/out/build/_deps"
cmake -S port/fifa12 -B "$release" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=27.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DRECOMP_HOST=ON -DRECOMP_PLATFORM_WIN32=ON -DRECOMP_X86=ON -DRECOMP_PPC=OFF \
  -DRECOMP_A64=OFF -DRECOMP_PLATFORM_XBOX360=OFF -DRECOMP_PLATFORM_ORBIS=OFF \
  -DFETCHCONTENT_SOURCE_DIR_SDL3="$deps/sdl3-src" -DFETCHCONTENT_SOURCE_DIR_ZYDIS="$deps/zydis-src" \
  -DFETCHCONTENT_SOURCE_DIR_COREMATH="$deps/coremath-src" -DFETCHCONTENT_SOURCE_DIR_SOFTFLOAT="$deps/softfloat-src"
cmake --build "$release" --target recomp_d3d9 recomp_dsound recomp_dinput8 recomp_xinput recomp_dbghelp \
  recomp_d3d7 recomp_audio recomp_win32 recomp_x86 recomp_x87 recomp_pe recomp_base recomp_gfx recomp_hlsl \
  recomp_log recomp_lift check_fifa_switches CMakeFiles/fifa12.dir/src/main.cpp.o -j 8

# Validate a fresh full translation with the release lifter before packaging.
(
  audit=$(mktemp -d)
  trap 'rm -rf "$audit"' EXIT
  bash port/fifa12/tools/lift.sh "$PWD/$release/swarc/tools/lifter_x86/recomp_lift" "$audit/generated"
  cp "$audit/generated/switch_review.txt" "$release/switch_review.txt"
)

# recomp_add_lifted normally links this registration unit along with the
# generated files. Keep both pieces of startup code in the kit's launcher object.
/usr/bin/clang++ -arch arm64 -mmacosx-version-min=27.0 -std=gnu++20 -O2 -Iport/x86recomp/src \
  -c port/x86recomp/src/x86/lifted_table.cpp -o "$release/registration.o"
/usr/bin/ld -r -arch arm64 -platform_version macos 27.0 "$(xcrun --sdk macosx --show-sdk-version)" \
  "$release/CMakeFiles/fifa12.dir/src/main.cpp.o" "$release/registration.o" -o "$release/launcher.o"

# The host's 27.2 bottles have a higher minimum OS than the release. Use the
# same library versions built for an earlier Darwin ABI, in the release tree.
compatible="$release/compatible"
mkdir -p "$compatible"
bottle() {
  local name="$1" digest="$2" archive="$compatible/$1.tgz"
  if ! shasum -a 256 "$archive" 2>/dev/null | cut -d' ' -f1 | grep -qx "$digest"; then
    curl --fail --location --retry 2 --header 'Authorization: Bearer QQ==' \
      "https://ghcr.io/v2/homebrew/core/$name/blobs/sha256:$digest" --output "$archive"
  fi
  echo "$digest  $archive" | shasum -a 256 -c -
  /usr/bin/tar -xf "$archive" -C "$compatible"
}
bottle dav1d b6d59d5f336a5f3b053e5e4de4aecd17c0d6c2a6e38e116fa5803241f7af1019
bottle svt-av1 8e980b08d0073e24fcd7ce255745020719396cc96f6ce83dee146722e210a5e2
seven="$compatible/7zip-26.06"
mkdir -p "$seven"
archive="$seven/mac.tar.xz"
digest=b6f17920b4240940461dac8ef4009891881ac44d2a5ead625ede2ec8472185dd
if ! echo "$digest  $archive" | shasum -a 256 -c - >/dev/null 2>&1; then
  curl -fL --retry 2 https://github.com/ip7z/7zip/releases/download/26.06/7z2606-mac.tar.xz -o "$archive"
fi
echo "$digest  $archive" | shasum -a 256 -c -
/usr/bin/tar -xf "$archive" -C "$seven"
exec python3 tools/macos/package-cli.py "${1:?Pass a new output .zip filename}"
