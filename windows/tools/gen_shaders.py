# Turns shaders/*.hlsl into headers compiled at runtime with D3DCompile (no fxc needed to build).
import os, sys
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = os.path.join(sys.argv[1], 'shaders'); os.makedirs(out, exist_ok=True)
shaders = [('Blend','VSMain','vs_5_0'),('Blend','PSMain','ps_5_0'),('DuplicateCheck','CSMain','cs_5_0'),
 ('Pyramid','LumaCS','cs_5_0'),('Pyramid','DownCS','cs_5_0'),('FlowSearch','CSMain','cs_5_0'),
 ('Interpolate','PSMain','ps_5_0'),('SceneCut','CountCS','cs_5_0'),('SceneCut','DecideCS','cs_5_0'),('HudMask','CSMain','cs_5_0'),('HudMask','CSPin','cs_5_0'),('FlowMedian','CSMain','cs_5_0'),('FlowUpsample','CSMain','cs_5_0'),('Interpolate','SelectCS','cs_5_0'),('Interpolate','MedianCS','cs_5_0'),('GlobalMotion','CSMain','cs_5_0'),('Enhance','PSMain','ps_5_0')]
for f,e,p in shaders:
    src = open(os.path.join(root,'shaders',f+'.hlsl'),encoding='utf-8').read()
    # split into chunks below MSVC/GCC literal limits
    chunks = [src[i:i+8000] for i in range(0,len(src),8000)]
    lit = '\n'.join('R"FGHLSL(%s)FGHLSL"' % c for c in chunks)
    path = os.path.join(out,f'{f}_{e}.h')
    text = (
f'''#pragma once
#include "render/ShaderRuntime.h"
inline const fgsh::Desc g_{f}_{e}_desc{{ {lit}, "{e}", "{p}", "{f}.hlsl" }};
''')
    # FrameBoost: rewrite only when the shader changed, so the build can rebuild exactly what includes it
    if not os.path.exists(path) or open(path,encoding='utf-8').read() != text:
        open(path,'w',encoding='utf-8').write(text)
