# Synthetic test sequences: frames A, B (game frames) and the true middle frame M.
import numpy as np, cv2, skimage.data as d, os, sys
W,H=1280,720
def tex():
    imgs=[d.astronaut(),d.coffee(),d.chelsea(),d.rocket(),d.immunohistochemistry()]
    imgs=[cv2.resize(i[...,:3],(640,480),interpolation=cv2.INTER_AREA) for i in imgs]
    row1=np.hstack(imgs[:3]); row2=np.hstack(imgs[2:5]); big=np.vstack([row1,row2,row1[:, ::-1]])
    big=cv2.resize(big,(big.shape[1]*2,big.shape[0]*2),interpolation=cv2.INTER_CUBIC)  # 3840x2880
    return big.astype(np.float32)
BIG=tex()
def cam(cx,cy,scale=1.0,rot=0.0):
    # view of BIG centred at (cx,cy)
    M=cv2.getRotationMatrix2D((W/2,H/2),rot,scale)
    M[0,2]+=cx-W/2; M[1,2]+=cy-H/2
    Minv=cv2.invertAffineTransform(M)
    # map output pixel -> BIG coords: out = M*big - ... simpler: warp BIG by inverse
    A=np.array([[1,0,-(cx-W/2)],[0,1,-(cy-H/2)]],np.float32)
    R=cv2.getRotationMatrix2D((W/2,H/2),rot,scale)
    full=np.vstack([R,[0,0,1]])@np.vstack([A,[0,0,1]])
    return cv2.warpAffine(BIG,full[:2],(W,H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT)
SPR=cv2.resize(d.chelsea()[...,:3],(260,200)).astype(np.float32)
def sprite(img,x,y):
    h,w=SPR.shape[:2]; yy,xx=np.mgrid[0:h,0:w]
    mask=(((xx-w/2)/(w/2))**2+((yy-h/2)/(h/2))**2<=1).astype(np.float32)[...,None]
    M=np.float32([[1,0,x],[0,1,y]])
    s=cv2.warpAffine(SPR,M,(W,H)); m=cv2.warpAffine(mask,M,(W,H))[...,None]
    return img*(1-m)+s*m
def hud(img):
    out=img.clip(0,255).astype(np.uint8).copy()
    cv2.rectangle(out,(20,600),(320,700),(30,30,30),-1)
    cv2.putText(out,"HP 100  AMMO 30/90",(30,660),cv2.FONT_HERSHEY_SIMPLEX,0.9,(255,255,255),2)
    cv2.circle(out,(640,360),8,(0,255,0),2); cv2.line(out,(620,360),(660,360),(0,255,0),1)
    cv2.rectangle(out,(1100,20),(1260,180),(255,255,255),2)
    return out.astype(np.float32)
def scene(name,t):
    # t in frames (float); returns RGB float image
    if name=='pan_slow': return cam(1900+12*t,1400+3*t)
    if name=='pan_flick': return cam(1900+170*t,1400+20*t)
    if name=='pan_flick2': return cam(1900-260*t,1400)
    if name=='pan_fast': return cam(1900+38*t,1400-10*t)
    if name=='pan_obj':  return sprite(cam(1900+24*t,1400),500-30*t,260+8*t)
    if name=='zoom':     return cam(1900,1400,1.0+0.03*t)
    if name=='rotate':   return cam(1900+10*t,1400,1.0,1.2*t)
    if name=='hud_pan':  return hud(cam(1900+28*t,1400+6*t))
    if name=='obj_static_bg': return sprite(cam(1900,1400),300+45*t,250+12*t)
names=['pan_flick','pan_flick2']
os.makedirs('seq',exist_ok=True)
for n in names:
    fr=[]
    for k in range(-10,1):   # history frames for HUD mask, last pair = A(t=-1), B(t=0)
        fr.append(scene(n,k))
    mid=scene(n,-0.5); third=scene(n,-1+1/3); twothird=scene(n,-1+2/3)
    allf=np.stack(fr+[mid,third,twothird]).clip(0,255).astype(np.uint8)
    # write raw: count, H, W, then RGB frames
    with open(f'seq/{n}.raw','wb') as f:
        f.write(np.array([allf.shape[0],H,W,7],np.int32).tobytes()); f.write(allf.tobytes())
    print(n, allf.shape)
