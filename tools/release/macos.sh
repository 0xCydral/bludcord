#!/bin/sh
# Puts what build.sh made on a Mac into an app: tools/release/macos.sh VERSION. Leaves dist/krew.app.
# It is signed for this machine only (“ad hoc”): others have to allow it once.
set -eu
cd "$(dirname "$0")/../.."
app=dist/krew.app/Contents
rm -rf dist/krew.app
mkdir -p "$app/MacOS" "$app/Resources"
cp build/krew "$app/MacOS/"
[ ! -f build/krew-sticker ] || cp build/krew-sticker "$app/MacOS/"
cp -R assets/fonts "$app/Resources/fonts"
cp -R build/licenses "$app/Resources/licenses"
cp assets/icon/krew.icns "$app/Resources/"
cat > "$app/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>org.krew.krew</string>
  <key>CFBundleName</key><string>Krew</string>
  <key>CFBundleExecutable</key><string>krew</string>
  <key>CFBundleIconFile</key><string>krew</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$1</string>
  <key>CFBundleVersion</key><string>$1</string>
  <key>LSMinimumSystemVersion</key><string>15.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.social-networking</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
codesign --force --sign - "$app/MacOS/krew-sticker" 2>/dev/null || true
codesign --force --sign - dist/krew.app
codesign --verify --strict dist/krew.app
