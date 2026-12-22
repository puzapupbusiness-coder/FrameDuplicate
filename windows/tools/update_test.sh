#!/bin/bash
# Checks the Windows updater from download to restart, with Wine and a local server. Needs wine and python3.
set -euo pipefail
cd "$(dirname "$0")/.."
D="$(mktemp -d)"
trap 'kill $SERVER 2>/dev/null || true; rm -rf "$D"' EXIT
x86_64-w64-mingw32-g++ -std=c++20 -O1 -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -DFB_VERSION='"4.0"' \
  -Isrc -Ideps/json tools/UpdateTest.cpp src/app/Updater.cpp src/common/Log.cpp src/common/Common.cpp -static -s \
  -lwinhttp -lbcrypt -lole32 -luuid -o "$D/old.exe"
mkdir "$D/www" "$D/app"
cp "$D/old.exe" "$D/www/new.exe"; printf 'new' >> "$D/www/new.exe"      # same program, other bytes
python3 -I - "$D/www" <<'P'
import hashlib, json, os, sys
w = sys.argv[1]
data = open(w + "/new.exe", "rb").read()
def release(name, tag, digest, size=len(data)):
    json.dump({"tag_name": tag, "assets": [{"name": "FrameDuplicate.exe", "size": size, "digest": digest,
              "browser_download_url": "http://127.0.0.1:8123/new.exe"}]}, open(f"{w}/{name}", "w"))
good = "sha256:" + hashlib.sha256(data).hexdigest()
release("good", "v9.1", good)
release("same", "v4.0", good)
release("damaged", "v9.1", "sha256:" + "0" * 64)
release("nodigest", "v9.1", None)
P
python3 -m http.server 8123 --bind 127.0.0.1 --directory "$D/www" >/dev/null 2>&1 & SERVER=$!
sleep 1
export WINEPREFIX="$D/wine"
W() { env -i HOME="$HOME" PATH="$PATH" WINEPREFIX="$WINEPREFIX" WINEDEBUG=-all wine "$@"; }   # a long environment makes Wine crash
W wineboot -i >/dev/null 2>&1 || true
try() {   # name, expected exit code
  rm -rf "$D/app"; mkdir "$D/app"; cp "$D/old.exe" "$D/app/FrameDuplicate.exe"
  code=0; (cd "$D/app" && W ./FrameDuplicate.exe "http://127.0.0.1:8123/$1" 4.0) || code=$?
  [ "$code" = "$2" ] || { echo "FAIL $1: exit $code, expected $2"; exit 1; }
}
for bad in "same 2" "nodigest 2" "missing 2" "damaged 3"; do
  try $bad
  cmp "$D/app/FrameDuplicate.exe" "$D/old.exe" && [ "$(ls "$D/app")" = FrameDuplicate.exe ] && echo "ok   ${bad% *}: nothing changed"
done
try good 0
for i in $(seq 50); do [ -f "$D/app/updated.txt" ] && break; sleep 0.2; done
cmp "$D/app/FrameDuplicate.exe" "$D/www/new.exe"
cat "$D/app/updated.txt"
[ ! -e "$D/app/FrameDuplicate.exe.old" ] && [ ! -e "$D/app/FrameDuplicate.exe.new" ]
echo "ok   good: replaced, restarted, tidied up"
