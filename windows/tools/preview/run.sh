#!/bin/sh
# tools/preview/run.sh <lang> <states...>  → /tmp/prev_<state>.jpg and a strip /tmp/strip.jpg
cd "$(dirname "$0")/../.."
g++ -O2 -std=c++20 -Ideps/imgui -Isrc tools/preview/preview.cpp src/ui/PanelView.cpp src/ui/Strings.cpp build/prev/*.o -o build/preview || exit 1
S=2; W=$((420*S)); H=$((${PH:-780}*S)); L=$1; shift
for st in "$@"; do ./build/preview /tmp/p_$st.raw $W $H $S $st $L && python3 tools/preview/compose.py /tmp/p_$st.raw $W $H /tmp/prev_$st.jpg /tmp/desk.png; done
python3 - "$@" <<'PY'
import cv2,numpy as np,sys
ims=[cv2.imread(f'/tmp/prev_{s}.jpg') for s in sys.argv[1:]]
h=min(i.shape[0] for i in ims); ims=[i[:h] for i in ims]
im=np.hstack(ims); im=cv2.resize(im,None,fx=0.5,fy=0.5,interpolation=cv2.INTER_AREA); cv2.imwrite('/tmp/strip.jpg',im)
PY
