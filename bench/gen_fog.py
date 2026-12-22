# distant, foggy, low-contrast scenery drifting slowly (1.3 px per game frame) + sharper near band
import numpy as np, cv2
H,W=540,960
rng=np.random.default_rng(7)
big=(rng.random((H,W*2))).astype(np.float32)
far=cv2.GaussianBlur(big,(0,0),4)*40+150   # very low contrast far terrain
far=np.dstack([far*0.95,far,far*1.05])
def frame(x):
    M=np.float32([[1,0,-x],[0,1,0]])
    f=cv2.warpAffine(far,M,(W,H),flags=cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT)
    return np.clip(f,0,255).astype(np.uint8)[:,:,::-1]
xs=[1.3*i for i in range(11)]
fr=[frame(x) for x in xs]
mid=frame((xs[9]+xs[10])/2); t13=frame(xs[9]+1.3/3); t23=frame(xs[9]+2.6/3)
allf=np.stack(fr+[mid,t13,t23])
with open('seq/fog_slow.raw','wb') as f:
    f.write(np.array([allf.shape[0],H,W,7],np.int32).tobytes()); f.write(allf.tobytes())
