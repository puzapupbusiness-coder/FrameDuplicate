#!/bin/bash
# Makes a release for the number in VERSION, once
set -euo pipefail
V="$(cat VERSION)"
if gh release view "v$V" >/dev/null 2>&1; then echo "v$V exists"; exit 0; fi
awk -v v="## $V" '$0==v{on=1;next} /^## /{on=0} on' CHANGELOG.md > notes.md
gh release create "v$V" dist/* --title "FrameDuplicate $V" --notes-file notes.md --target "$(git rev-parse HEAD)"
