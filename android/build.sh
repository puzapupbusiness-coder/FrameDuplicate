#!/bin/bash
# Builds the Android app without Android Studio or the Android SDK. Needs Java 17 or newer and, on Ubuntu 24.04:
#   sudo apt install aapt zipalign apksigner dalvik-exchange
# FD_KEYSTORE, FD_KEYSTORE_PASS   signing key and its password; without them a throwaway key is made
#                                 (Android refuses to update an app that was signed with another key)
# FD_TEST=1                       test build for tests/emulator, with extra doors that the released app does not have
# FD_VERSION=9.9                  another version number (test build only)
set -euo pipefail
cd "$(dirname "$0")"
APK=FrameDuplicate-Android.apk; B=build/release; V="$(cat ../VERSION)"
if [ "${FD_TEST:-}" = 1 ]; then V="${FD_VERSION:-$V}"; B="build/test-$V"; APK="FrameDuplicate-Test-$V.apk"; fi

# Android's own classes and resources
PLATFORM="${FD_PLATFORM:-build/android-34.jar}"
SUM=6be2218c6a53fe3c57bc22ebdc723edcb7270a8a6f187545708aa5c0ed813977
mkdir -p build
if ! echo "$SUM  $PLATFORM" | sha256sum -c --quiet 2>/dev/null; then
  F=org/robolectric/android-all/14-robolectric-10818077/android-all-14-robolectric-10818077.jar
  # Google's mirror of the same files first: Maven Central turns busy build machines away. The checksum decides.
  curl -sSfL --retry 3 -o "$PLATFORM" https://maven-central.storage-download.googleapis.com/maven2/$F ||
    curl -sSfL --retry 5 --retry-delay 10 -o "$PLATFORM" https://repo1.maven.org/maven2/$F
  echo "$SUM  $PLATFORM" | sha256sum -c --quiet
fi

# package SOURCE_DIRS... : compiles the program in $B with the manifest $B/AndroidManifest.xml into $B/app.apk
. ./package.sh

rm -rf "$B"; mkdir -p "$B/src" out
MAJOR="${V%%.*}"; MINOR="${V#*.}"
sed "s|<manifest |<manifest android:versionCode=\"$((MAJOR * 1000 + ${MINOR%%.*}))\" android:versionName=\"$V\" |" AndroidManifest.xml > "$B/AndroidManifest.xml"
cp -r src/. "$B/src/"
if [ "${FD_TEST:-}" = 1 ]; then
  cp tests/emulator/variant/*.java "$B/src/app/frameduplicate/android/"
  sed -i -e 's|<application|<application android:debuggable="true" android:usesCleartextTraffic="true"|' \
         -e 's|<!-- test only -->|<receiver android:name=".TestDoor" android:exported="true" />|' "$B/AndroidManifest.xml"
fi
package "$B" res assets
cp "$B/app.apk" "out/$APK"
ls -la "out/$APK"
