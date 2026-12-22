import sys,numpy as np
sys.path.insert(0,'/tmp')
from dvfit import load,render
from PIL import Image, ImageFilter
from scipy.optimize import minimize
W,H=320,180
def prep(im):
    a=np.asarray(im.filter(ImageFilter.GaussianBlur(1.2))).astype(float)
    g=a.mean(2); gx=np.zeros_like(g); gy=np.zeros_like(g)
    gx[:,1:-1]=g[:,2:]-g[:,:-2]; gy[1:-1]=g[2:]-g[:-2]
    return a, np.hypot(gx,gy)
tgt=Image.open(sys.argv[2]).convert('RGB').resize((W,H),Image.BOX)
TA,TE=prep(tgt)
M=np.zeros((H,W),bool); M[30:150,46:200]=True; M[30:110,200:290]=True   # (sky/mountains/forest; course parts mostly lower right)
sh,tx=load(sys.argv[1])
def cost(p):
    if p[3]<0.05: return 1e9
    RA,RE=prep(render(sh,tx,p,W,H,('kumo_',)))
    d=np.abs(RA-TA).sum(2)[M]; d.sort()
    e=np.abs(RE-TE)[M]
    return d[:int(len(d)*.7)].mean()+2*e.mean()
starts=[[-2484,571,1111,0.2227,0.0015],[-2000,600,-3000,0.45,0],[-1500,800,-1000,0.35,0],[-3000,500,3000,0.17,0],[-2500,900,0,0.3,-0.05]]
best=None
for s in starts:
    r=minimize(cost,np.array(s,float),method='Nelder-Mead',options={'maxiter':600,'xatol':1,'fatol':0.01})
    print(round(r.fun,2),np.round(r.x,4).tolist(),flush=True)
    if best is None or r.fun<best.fun: best=r
render(sh,tx,best.x,640,360).save('/tmp/fit_best.png'); np.save('/tmp/fit_best.npy',best.x)
