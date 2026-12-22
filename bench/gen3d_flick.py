# Tiny "game" renderer: textured ground + boxes, pinhole camera, painter's algorithm.
import numpy as np, cv2, skimage.data as d, os
W,H=1280,720; F=800.0
T=[cv2.resize(x[...,:3],(512,512)).astype(np.float32) for x in (d.brick() if d.brick().ndim==3 else np.dstack([d.brick()]*3),)]
def rgb(x): return x if x.ndim==3 else np.dstack([x]*3)
texs=[cv2.resize(rgb(f())[...,:3],(512,512)).astype(np.float32) for f in (d.brick,d.grass,d.gravel,d.coffee,d.rocket,d.chelsea,d.astronaut)]
def project(P,cam):
    pos,yaw=cam
    c,s=np.cos(yaw),np.sin(yaw)
    R=np.array([[c,0,-s],[0,1,0],[s,0,c]])
    Q=(P-pos)@R.T
    return Q
def draw_quad(img,zbuf,P,tex,cam,tile=1):
    Q=project(P,cam)
    if np.any(Q[:,2]<0.3): return
    pts=np.stack([W/2+F*Q[:,0]/Q[:,2], H/2-F*Q[:,1]/Q[:,2]],1).astype(np.float32)
    th,tw=tex.shape[:2]
    src=np.float32([[0,0],[tw*tile,0],[tw*tile,th*tile],[0,th*tile]])
    t=np.tile(tex,(tile,tile,1)) if tile>1 else tex
    M=cv2.getPerspectiveTransform(src,pts)
    warped=cv2.warpPerspective(t,M,(W,H),flags=cv2.INTER_LINEAR)
    mask=cv2.warpPerspective(np.ones(t.shape[:2],np.float32),M,(W,H),flags=cv2.INTER_LINEAR)[...,None]
    img[:]=img*(1-mask)+warped*mask
def ground_quads():
    q=[]
    for gx in range(-6,6):
        for gz in range(0,14):
            x0,z0=gx*4.0,gz*4.0
            q.append((np.array([[x0,-1.5,z0+4],[x0+4,-1.5,z0+4],[x0+4,-1.5,z0],[x0,-1.5,z0]]),texs[2 if (gx+gz)%2 else 1]))
    return q
boxes=[(-2,0.0,6,1.2,texs[3]),(2.5,0.5,10,1.6,texs[0]),(-5,0.0,14,2.0,texs[4]),(0.5,-0.5,4.5,0.8,texs[5]),(6,1,18,2.5,texs[6]),(-8,1,22,3,texs[0])]
def box_quads(bx,by,bz,s,t):
    x0,x1,y0,y1,z0,z1=bx-s,bx+s,-1.5,by+s,bz-s,bz+s
    return [ (np.array([[x0,y1,z0],[x1,y1,z0],[x1,y0,z0],[x0,y0,z0]]),t),  # front
             (np.array([[x0,y1,z1],[x0,y1,z0],[x0,y0,z0],[x0,y0,z1]]),t),  # left
             (np.array([[x1,y1,z0],[x1,y1,z1],[x1,y0,z1],[x1,y0,z0]]),t),  # right
             (np.array([[x0,y1,z1],[x1,y1,z1],[x1,y1,z0],[x0,y1,z0]]),t*0.8)]  # top
def render(cam):
    img=np.zeros((H,W,3),np.float32); img[:]=(120,160,210)
    # sky gradient
    img[:]=np.linspace(170,110,H)[:,None,None]*np.array([0.7,0.85,1.2])
    quads=ground_quads()
    for b in boxes: quads+=box_quads(*b)
    # sort far to near by mean camera-space depth
    quads.sort(key=lambda qt:-project(qt[0],cam)[:,2].mean())
    for P,t in quads: draw_quad(img,None,P,t,cam)
    # HUD
    out=img.clip(0,255).astype(np.uint8)
    cv2.circle(out,(640,360),6,(255,255,255),1)
    cv2.putText(out,"100",(40,690),cv2.FONT_HERSHEY_SIMPLEX,1.2,(255,255,255),2)
    return out.astype(np.float32)
def cam_at(kind,t):
    if kind=='g_strafe': return (np.array([0.25*t,0.6,-2.0]),0.0)
    if kind=='g_turn':   return (np.array([0,0.6,-2.0]),0.035*t)
    if kind=='g_walk':   return (np.array([0.05*t,0.6,-2.0+0.35*t]),0.012*t)
    if kind=='g_fast':   return (np.array([0.45*t,0.6,-2.0+0.2*t]),-0.05*t)
    if kind=='g_flick':  return (np.array([0,0.6,-2.0]),0.16*t)
    if kind=='g_flick2': return (np.array([0.1*t,0.6,-2.0+0.1*t]),-0.24*t)
os.makedirs('seq',exist_ok=True)
for k in ['g_flick','g_flick2']:
    fr=[render(cam_at(k,t)) for t in range(-10,1)]
    refs=[render(cam_at(k,t)) for t in (-0.5,-1+1/3,-1+2/3)]
    allf=np.stack(fr+refs).clip(0,255).astype(np.uint8)
    with open(f'seq/{k}.raw','wb') as f:
        f.write(np.array([allf.shape[0],H,W,7],np.int32).tobytes()); f.write(allf.tobytes())
    if k=='g_fast': cv2.imwrite('g_preview.jpg',cv2.cvtColor(np.hstack([allf[9],allf[10]])[::2,::2],cv2.COLOR_RGB2BGR))
    print(k)
