#!/bin/bash
# Makes a release for the number in VERSION, once
set -euo pipefail
V="$(cat VERSION)"
if gh release view "v$V" >/dev/null 2>&1; then echo "v$V exists"; exit 0; fi
# The Windows program contains Dear ImGui and JSON for Modern C++: their license texts go with it
mkdir -p FrameDuplicate
cp windows/deps/imgui/LICENSE.txt FrameDuplicate/LICENSE-DearImGui.txt
cp windows/deps/json/LICENSE.MIT FrameDuplicate/LICENSE-nlohmann-json.txt
zip -qr dist/FrameDuplicate-Windows.zip FrameDuplicate
# The updater inside the Windows program downloads this file
unzip -joq dist/FrameDuplicate-Windows.zip FrameDuplicate/FrameDuplicate.exe -d dist
awk -v v="## $V" '$0==v{on=1;next} /^## /{on=0} on' CHANGELOG.md > notes.md
gh release create "v$V" dist/* --title "FrameDuplicate $V" --notes-file notes.md --target "$(git rev-parse HEAD)"
