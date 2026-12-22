#!/bin/bash
# Runs the Android frame engine on this Linux computer (needs a JDK, gcc, libegl-dev, libgles-dev and Mesa).
#   run.sh STEP [portrait|logic] pictures.raw...     STEP: 0-4 or an analysis height
set -euo pipefail
cd "$(dirname "$0")"
OUT="${OUT:-/tmp/frameduplicate-engine}"
A=../../src/app/frameduplicate/android
if [ ! -f "$OUT/done" ] || [ -n "$(find . $A -newer "$OUT/done" \( -name '*.java' -o -name '*.c' \))" ]; then
  mkdir -p "$OUT/classes"
  JH="$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")/include"
  gcc -shared -fPIC -O2 -w -I"$JH" -I"$JH/linux" gles.c -o "$OUT/libgles.so" -lEGL -lGLESv2
  javac -nowarn -d "$OUT/classes" stub/android/opengl/*.java "$A"/Gl*.java "$A/Pacer.java" java/app/frameduplicate/android/*.java
  touch "$OUT/done"
fi
EGL_PLATFORM=surfaceless java -Djava.library.path="$OUT" -cp "$OUT/classes" app.frameduplicate.android.EngineTest ../../assets "$@"
