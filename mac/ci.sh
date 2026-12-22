#!/bin/bash
# Builds the Mac version on GitHub and checks it on that Mac
cd "$(dirname "$0")"
note() { cat "$3"; echo "::$1 title=$2::$(tail -c 3500 "$3" | sed 's/%/%25/g' | awk '{printf "%s%%0A",$0}')"; }
bash build.sh > /tmp/build.log 2>&1 || { note error build /tmp/build.log; exit 1; }
mkdir -p /tmp/check ../dist
{ xcrun swiftc -O -swift-version 5 -module-name Check $(ls Sources/*.swift | grep -v /main.swift) Tests/main.swift -o /tmp/check/check \
  && /tmp/check/check Resources/Shaders.metal; } > /tmp/check.log 2>&1 || { note error check /tmp/check.log; exit 1; }
note notice check /tmp/check.log
build/FrameDuplicate.app/Contents/MacOS/FrameDuplicate > /tmp/app.log 2>&1 & P=$!
sleep 6
kill -0 $P 2>/dev/null || { note error app /tmp/app.log; exit 1; }
kill $P
cp FrameDuplicate.dmg ../dist/FrameDuplicate-Mac.dmg
