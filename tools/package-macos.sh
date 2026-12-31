#!/bin/sh
# Builds dist/Clickity.app on a Mac. usage: tools/package-macos.sh
# Set CODESIGN_IDENTITY to sign for other people's Macs. Without it the app is signed for this Mac
# only, and macOS asks for the Accessibility permission again after every build.
set -eu
cd "$(dirname "$0")/.."
app=dist/Clickity.app
version=$(sed -n 's/^ *version: "\(.*\)"/\1/p' package.blood)

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
BLOOD_CPU=generic blood build -o "$app/Contents/MacOS/clickity"
cp assets/app-icons/icon.icns "$app/Contents/Resources/"
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>clickity</string>
    <key>CFBundleIconFile</key><string>icon</string>
    <key>CFBundleIdentifier</key><string>com.clickity.desktop</string>
    <key>CFBundleName</key><string>Clickity</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.utilities</string>
    <key>LSMinimumSystemVersion</key><string>15.0</string>
    <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
codesign --force --options runtime --sign "${CODESIGN_IDENTITY:--}" "$app"
echo "Built $app"
