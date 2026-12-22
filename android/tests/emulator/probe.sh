#!/bin/bash
# Which kind of graphics gives the emulator OpenGL ES 3.1?
S=$ANDROID_HOME; P=$S/cmdline-tools/latest/bin; I="system-images;android-35;google_apis;x86_64"
yes | $P/sdkmanager --licenses > /dev/null 2>&1; $P/sdkmanager emulator platform-tools "$I" > /dev/null 2>&1
export ANDROID_AVD_HOME=$HOME/avd; mkdir -p $ANDROID_AVD_HOME
echo no | $P/avdmanager create avd -f -n probe -k "$I" -d pixel_6 > /tmp/avd.log 2>&1 || tail -3 /tmp/avd.log
Xvfb :9 -screen 0 1280x1024x24 +extension GLX > /dev/null 2>&1 & export PATH=$S/platform-tools:$PATH
out="$($S/emulator/emulator -version 2>&1 | head -1)%0A$(ls $S/emulator/lib64 | tr '\n' ' ')"
try() {
  local d="$1"; shift
  DISPLAY=$d timeout 150 $S/emulator/emulator -avd probe -noaudio -no-snapshot -no-boot-anim -camera-back none "$@" > /tmp/emu.log 2>&1 &
  local pid=$!; for i in $(seq 45); do sleep 3; kill -0 $pid 2>/dev/null || break; [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; done
  out="$out%0A== $* : boot $((i * 3)) s, $(adb shell getprop ro.opengles.version | tr -d '\r'), $(adb shell dumpsys SurfaceFlinger 2>/dev/null | grep '^GLES' | tr -d '\r' | cut -c1-200) egl=$(adb shell getprop ro.hardware.egl)"
  out="$out%0A$(grep -i 'gles\|angle\|error\|vulkan' /tmp/emu.log | tail -4 | cut -c1-200 | tr '\n' ' ')"
  adb emu kill > /dev/null 2>&1; sleep 5; kill $pid 2>/dev/null; sleep 2; pkill -9 -f 'avd probe'; sleep 2
}
out="$out%0A$($S/emulator/emulator -help-gpu 2>&1 | head -40 | sed ':a;N;$!ba;s/\n/%0A/g')"
F="-feature GLESDynamicVersion"
try "" -no-window -gpu swangle_indirect $F
try "" -no-window -gpu llvmpipe $F
try "" -no-window -gpu lavapipe $F
try :9 -gpu host $F
echo "::notice::PROBE $out"
exit 0
