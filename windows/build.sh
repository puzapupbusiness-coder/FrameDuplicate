#!/bin/sh
# Cross-compiles FrameDuplicate for Windows x64 with MinGW-w64.
set -e
cd "$(dirname "$0")"
VERSION="$(cat ../VERSION)"
CXX=x86_64-w64-mingw32-g++
IMGUI=deps/imgui; JSON=deps/json
python3 tools/gen_shaders.py build/generated
mkdir -p build/obj build/imgui out
FL="-std=c++20 -O2 -DNDEBUG -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -DFG_VERSION=\"0.5.3\" -DFB_VERSION=\"$VERSION\" -DIMGUI_USER_CONFIG=\"imconfig_fb.h\" -Isrc -Ibuild/generated -I$IMGUI -I$IMGUI/backends -I$JSON -Wno-unknown-pragmas -include src/common/MingwCompat.h"
for f in imgui imgui_draw imgui_tables imgui_widgets backends/imgui_impl_dx11 backends/imgui_impl_win32; do
  o=build/imgui/$(basename $f).o
  [ -f $o ] || $CXX $FL -c $IMGUI/$f.cpp -o $o
done
OBJS=""
for f in $(find src -name '*.cpp'); do
  o=build/obj/$(echo $f | tr / _).o
  if [ ! -f $o ] || [ $f -nt $o ] || [ -n "$(find src build/generated -name '*.h' -newer $o)" ]; then
    echo "  $f"; $CXX $FL -c $f -o $o
  fi
  OBJS="$OBJS $o"
done
sed "s/@V@/$(echo $VERSION | tr . ,)/; s/@N@/$VERSION/" res/frameduplicate.rc > build/app.rc
x86_64-w64-mingw32-windres -I res build/app.rc -O coff -o build/app.res
$CXX -o out/FrameDuplicate.exe $OBJS build/imgui/*.o build/app.res -mwindows -municode -static -static-libgcc -static-libstdc++ -s \
  -ld3d11 -ldcomp -ldxgi -ld3dcompiler_47 -ldwmapi -lwindowscodecs -lpdh -lshell32 -luser32 -lgdi32 -lole32 -luuid -limm32 -lwinmm -lpsapi -ladvapi32 -lcomctl32 -lwinhttp -lbcrypt -lversion
ls -la out/FrameDuplicate.exe
