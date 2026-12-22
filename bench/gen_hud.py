# Translucent HUD + inverted crosshair over a background that is still for frames 0..6, then pans (turn)
import numpy as np, cv2
H,W=540,960
src=cv2.imread('preview.jpg') if False else None
rng=np.random.default_rng(3)
big=(rng.random((H*2,W*3))*255).astype(np.uint8)
big=cv2.GaussianBlur(cv2.resize(big,(W*3*2,H*2*2),interpolation=cv2.INTER_NEAREST),(0,0),3)
big=cv2.cvtColor(big,cv2.COLOR_GRAY2BGR)
big[:,:,0]=np.clip(big[:,:,0]*0.7+60,0,255); big[:,:,2]=np.clip(big[:,:,2]*0.9+20,0,255)
def frame(x):
    M=np.float32([[1,0,-x],[0,1,-200]])
    f=cv2.warpAffine(big,M,(W,H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT).astype(np.float32)
    # translucent panel
    f[440:520,40:420]=f[440:520,40:420]*0.4+np.array([40,40,40])*0.6
    f=np.clip(f,0,255).astype(np.uint8)
    cv2.putText(f,'HP 100  AMMO 30',(60,495),cv2.FONT_HERSHEY_SIMPLEX,1.0,(255,255,255),2,cv2.LINE_AA)
    f=f.astype(np.float32)
    # inverted crosshair
    cy,cx=H//2,W//2
    f[cy-1:cy+2,cx-12:cx+13]=255-f[cy-1:cy+2,cx-12:cx+13]
    f[cy-12:cy+13,cx-1:cx+2]=255-f[cy-12:cy+13,cx-1:cx+2]
    return np.clip(f,0,255).astype(np.uint8)[:,:,::-1]
xs=[0]*7+[16*(i+1) for i in range(4)]   # frames 0..10; 9→10 pans 16 px
fr=[frame(x) for x in xs]
mid=frame((xs[9]+xs[10])/2)
allf=np.stack(fr+[mid])
with open('seq/hud_turn.raw','wb') as f:
    f.write(np.array([allf.shape[0],H,W,1],np.int32).tobytes()); f.write(allf.tobytes())
