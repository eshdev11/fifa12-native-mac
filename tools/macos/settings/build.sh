#!/bin/bash
set -eu
cd "$(dirname "$0")"
app="${1:?Pass a new absolute .app destination}"
[[ "$app" = /*.app && ! -e "$app" ]]
mkdir -p "$(dirname "$app")"
stage=$(mktemp -d "$(dirname "$app")/.fifa-settings-XXXXXX")
trap 'rm -rf "$stage"' EXIT
bundle="$stage/FIFA 12 Settings.app"
mkdir -p "$bundle/Contents/MacOS" "$bundle/Contents/Resources"
cp ../icons/Settings.icns ../icons/Lucide-LICENSE "$bundle/Contents/Resources/"
xcrun swiftc -O -parse-as-library -target arm64-apple-macosx27.0 GraphicsINI.swift FIFASettings.swift -o "$bundle/Contents/MacOS/FIFA12Settings"
cat > "$bundle/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>local.fifa12.settings</string>
<key>CFBundleExecutable</key><string>FIFA12Settings</string>
<key>CFBundleName</key><string>FIFA 12 Settings</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleIconFile</key><string>Settings.icns</string>
<key>CFBundleVersion</key><string>2</string>
<key>LSMinimumSystemVersion</key><string>27.0</string>
</dict></plist>
PLIST
codesign --force --sign - "$bundle"
codesign --verify --strict "$bundle"
mv "$bundle" "$app"
