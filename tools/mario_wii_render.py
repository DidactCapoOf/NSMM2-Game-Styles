import sys; sys.path.insert(0,'/home/claude/tools'); sys.path.insert(0,'/home/claude/mwii')
import numpy as np, struct, zstandard
from PIL import Image, ImageDraw
import bfres_nx, bntx_any, pack_inplace
from sarc import sarc
FLIP=-1
NAME='Model/WU_Player_MarioMdl.Nin_NX_NVN.zs'
def mario(packpath):
    p=open(packpath,'rb').read(); s,e=pack_inplace.entries(p)[NAME]
    raw=zstandard.ZstdDecompressor().decompress(p[s:e],max_output_size=1<<28)
    B=bfres_nx.Bfres(sarc(raw)['output.bfres']); return B, B.models()
def tex(B):
    b=B.b; bo=b.find(b'BNTX'); bs=struct.unpack_from('<I',b,bo+0x1C)[0]; t=bytes(b[bo:bo+bs]); nt=struct.unpack_from('<I',t,0x24)[0]
    out={}
    for i in range(nt):
        a=bntx_any.decode(t,i); a=a[0] if isinstance(a,tuple) else a; out[bntx_any.info(t,i)['name']]=a
    return out
def shape(B,fsh):
    fv=B.fvtx(fsh)
    def A(n):
        fmt,r=B.read_attr(fv,n); return B.decode(fmt,r)
    P=A('_p0')[:,:3]; N=A('_n0')[:,:3]; U=A('_u0')[:,:2]
    me=B.mesh(fsh); T=np.frombuffer(bytes(B.b[me['data']:me['data']+me['count']*2]),'<u2').astype(int).reshape(-1,3)
    return P,N,U,T
def render(B,M,mn,texname_by_poly,yaw,W=300,scale=11,off=(150,170)):
    TX=tex(B); img=Image.new('RGB',(W,W),(235,235,240)); d=ImageDraw.Draw(img)
    tris=[]
    c,s=np.cos(yaw),np.sin(yaw); R=np.array([[c,0,s],[0,1,0],[-s,0,c]])
    L=np.array([0.3,0.6,0.75]); L/=np.linalg.norm(L)
    for sn,fsh in B.shapes(M[mn]).items():
        if sn not in texname_by_poly: continue
        P,N,U,T=shape(B,fsh); P=P@R.T; N=N@R.T
        tx=TX[texname_by_poly[sn]]; h,w=tx.shape[:2]
        for t in T:
            a,b_,cc=P[t]
            fn=np.cross(b_-a,cc-a)
            if fn[2]<=0: continue  # back face culled (as the game)
            u=U[t].mean(0); col=tx[int(np.clip(u[1],0,0.999)*h)%h, int(np.clip(u[0],0,0.999)*w)%w][:3].astype(float)
            sh=0.45+0.55*max(0,np.dot(N[t].mean(0)/max(np.linalg.norm(N[t].mean(0)),1e-9),L))
            tris.append((P[t][:,2].mean(), [(off[0]+scale*p[0], off[1]+FLIP*scale*p[1]) for p in P[t]], tuple(int(x) for x in np.clip(col*sh,0,255))))
    for z,pts,col in sorted(tris,key=lambda x:x[0]): d.polygon(pts,fill=col)
    return img
