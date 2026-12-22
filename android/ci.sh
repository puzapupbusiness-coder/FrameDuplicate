#!/bin/bash
# Automatic check on GitHub.
#   ci.sh            builds the app, runs the tests that need no phone, builds what the emulator test needs
#   ci.sh emulator   runs tests/emulator/run.py in the emulator that is already started
# Results are printed as annotations, because those can be read without downloading anything.
set -euo pipefail
cd "$(dirname "$0")"
if [ "${1:-}" = emulator ]; then exec python3 -I tests/emulator/run.py; fi

exec 3>&1       # the real output, also where a block below writes into the log
say() { echo "::$1::$(sed ':a;N;$!ba;s/%/%25/g;s/\r//g;s/\n/%0A/g')" >&3; }
trap 'tail -c 3500 build/log | say error' ERR
mkdir -p build
{
  bash build.sh
  apksigner verify --verbose out/FrameDuplicate-Android.apk
  # The released app must not have the test's doors
  if [ "$(unzip -p out/FrameDuplicate-Android.apk classes.dex | grep -ac 'TestDoor\|FDTEST' || true)" != 0 ]; then echo "test code in the release"; false; fi
} > build/log 2>&1

mkdir -p build/unit
{
  P=build/android-34.jar
  javac -nowarn -encoding UTF-8 -cp "build/release/classes:$P" -d build/unit tests/emulator/unit/ShellTest.java
  java -cp "build/unit:build/release/classes:$P" app.frameduplicate.android.ShellTest
} > build/log 2>&1
grep '^ok\|^FAIL' build/log | say notice

{
  FD_TEST=1 bash build.sh
  FD_TEST=1 FD_VERSION=9.9 bash build.sh
  # The same new version, signed by somebody else
  [ -f build/stranger.jks ] || keytool -genkeypair -storetype PKCS12 -keystore build/stranger.jks -storepass stranger -alias s -keyalg RSA -keysize 2048 -validity 3650 -dname CN=Stranger
  cp out/FrameDuplicate-Test-9.9.apk build/right.apk
  FD_TEST=1 FD_VERSION=9.9 FD_KEYSTORE=build/stranger.jks FD_KEYSTORE_PASS=stranger bash build.sh
  mv out/FrameDuplicate-Test-9.9.apk build/stranger.apk
  mv build/right.apk out/FrameDuplicate-Test-9.9.apk
  PLATFORM=build/android-34.jar
  . ./package.sh
  game() {   # id label file
    rm -rf "build/$3"; mkdir -p "build/$3/src"
    sed "s/PACKAGE/$1/; s/LABEL/$2/" tests/emulator/game/AndroidManifest.xml > "build/$3/AndroidManifest.xml"
    cp tests/emulator/game/Game.java "build/$3/src/"
    package "build/$3"
  }
  game app.fdtest.game "Test Game" game
  game app.frameboost.old "Older FrameBoost" old
  rm -rf build/eyes; mkdir -p build/eyes/src
  cp tests/emulator/eyes/AndroidManifest.xml build/eyes/
  cp tests/emulator/eyes/Eyes.java build/eyes/src/
  package build/eyes
} > build/log 2>&1
echo "built: $(ls out)"
