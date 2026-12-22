#!/bin/bash
# Builds the Mac version on GitHub and checks it on that Mac
cd "$(dirname "$0")"
note() { cat "$3"; echo "::$1 title=$2::$(tail -c 6000 "$3" | sed 's/%/%25/g' | awk '{printf "%s%%0A",$0}')"; }
bash build.sh > /tmp/build.log 2>&1 || { note error build /tmp/build.log; exit 1; }
mkdir -p /tmp/check ../dist
# Plays GitHub for the update check: the DMG made above is the new version, a copy of the app with number 4.0 the old one
update_server() {
  rm -rf /tmp/old /tmp/www && mkdir -p /tmp/old /tmp/www && cp FrameDuplicate.dmg /tmp/www/
  cp -R build/FrameDuplicate.app /tmp/old/
  plutil -replace CFBundleShortVersionString -string 4.0 /tmp/old/FrameDuplicate.app/Contents/Info.plist
  codesign --force --sign - /tmp/old/FrameDuplicate.app
  local size sum v; size=$(stat -f %z FrameDuplicate.dmg); sum=$(shasum -a 256 FrameDuplicate.dmg | cut -d' ' -f1); v="$(cat ../VERSION)"
  answer() { echo "{\"tag_name\":\"v$2\",\"assets\":[{\"name\":\"FrameDuplicate-Mac.dmg\",\"size\":$size,\"digest\":$3,\"browser_download_url\":\"http://127.0.0.1:8123/FrameDuplicate.dmg\"}]}" > "/tmp/www/$1"; }
  answer good "$v" "\"sha256:$sum\""
  answer damaged "$v" "\"sha256:0000\""
  answer nodigest "$v" null
  answer wrongversion 99.0 "\"sha256:$sum\""
  python3 -m http.server 8123 --bind 127.0.0.1 --directory /tmp/www >/dev/null 2>&1 &
  curl -s -o /dev/null --max-time 60 --retry 30 --retry-connrefused --retry-delay 1 http://127.0.0.1:8123/good   # wait until it answers
}
{ xcrun swiftc -O -swift-version 5 -module-name Check $(ls Sources/*.swift | grep -v /main.swift) Tests/main.swift -o /tmp/check/check \
  && update_server && /tmp/check/check Resources/Shaders.metal http://127.0.0.1:8123 /tmp/old/FrameDuplicate.app "$(cat ../VERSION)" \
  && codesign --verify --deep --strict /tmp/old/FrameDuplicate.app; } > /tmp/check.log 2>&1 || { note error check /tmp/check.log; exit 1; }
note notice check /tmp/check.log
build/FrameDuplicate.app/Contents/MacOS/FrameDuplicate > /tmp/app.log 2>&1 & P=$!
sleep 6
kill -0 $P 2>/dev/null || { note error app /tmp/app.log; exit 1; }
kill $P
cp FrameDuplicate.dmg ../dist/FrameDuplicate-Mac.dmg
