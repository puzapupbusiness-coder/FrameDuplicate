#!/bin/bash
# Builds FrameDuplicate.app and FrameDuplicate.dmg on a Mac (macOS 14 or newer).
# Needs only Apple's free Command Line Tools, not Xcode.
set -euo pipefail
cd "$(dirname "$0")"

[ "$(uname)" = Darwin ] || { echo "Bu betik yalnızca Mac'te çalışır. / This script runs on a Mac only."; exit 1; }
if ! xcode-select -p >/dev/null 2>&1; then
  echo "Apple'ın geliştirici araçları yüklenecek. Açılan pencerede Yükle'ye bas, bitince bu komutu yeniden çalıştır."
  xcode-select --install || true
  exit 1
fi

VERSION="$(cat ../VERSION)"
OUT=build
APP="$OUT/FrameDuplicate.app"
rm -rf "$OUT"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$OUT/dmg"

SDK="$(xcrun --sdk macosx --show-sdk-path)"
BINARIES=()
for ARCH in arm64 x86_64; do
  echo "Derleniyor / Compiling: $ARCH"
  xcrun swiftc -O -swift-version 5 -sdk "$SDK" -target "$ARCH-apple-macos14.0" \
    -module-name FrameDuplicate Sources/*.swift -o "$OUT/FrameDuplicate-$ARCH"
  BINARIES+=("$OUT/FrameDuplicate-$ARCH")
done
lipo -create "${BINARIES[@]}" -output "$APP/Contents/MacOS/FrameDuplicate"
rm -f "${BINARIES[@]}"

cp Resources/Shaders.metal Resources/AppIcon.icns "$APP/Contents/Resources/"
cp ../LICENSE "$APP/Contents/Resources/"
sed "s/@VERSION@/$VERSION/g" Resources/Info.plist > "$APP/Contents/Info.plist"
codesign --force --sign - "$APP"

cp -R "$APP" "$OUT/dmg/"
ln -s /Applications "$OUT/dmg/Applications"
hdiutil create -quiet -volname FrameDuplicate -srcfolder "$OUT/dmg" -ov -format UDZO FrameDuplicate.dmg
rm -rf "$OUT/dmg"
echo "Hazır / Done: $(pwd)/FrameDuplicate.dmg"
open -R FrameDuplicate.dmg || true
