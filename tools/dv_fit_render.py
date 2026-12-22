import sys,struct,numpy as np,zstandard,time
sys.path.insert(0,'/home/claude/tools')
import bfres_nx, bntx_any, sprite_render as SR
from sarc import sarc
from PIL import Image
def load(path):
    d=open(path,'rb').read()
    raw=zstandard.ZstdDecompressor().decompress(d,max_output_size=1<<28) if d[:4]==b'\x28\xb5\x2f\xfd' else d
    s=sarc(raw); B=bfres_nx.Bfres(s['output.bfres']); b=B.b; mo=list(B.models().values())[0]
    marr=B.q(mo+0x38)
    bo=b.find(b'BNTX'); bs=struct.unpack_from('<I',b,bo+0x1C)[0]; t=bytes(b[bo:bo+bs]); nt=struct.unpack_from('<I',t,0x24)[0]
    tidx={bntx_any.info(t,i)['name']:i for i in range(nt)}
    shapes=[]; texs={}
    for name,sh in B.shapes(mo).items():
        fv=B.fvtx(sh); me=B.mesh(sh)
        if fv['count']<3: continue
        P=B.decode(*B.read_attr(fv,'_p0'))[:,:3]; U=B.decode(*B.read_attr(fv,'_u0'))[:,:2]
        idx=np.frombuffer(bytes(b[me['data']:me['data']+2*me['count']]),'<u2').astype(int)
        mi=struct.unpack_from('<H',b,sh+0x52)[0]; tn=B.name(B.q(B.q(marr+0xA8*mi+0x30)))
        if tn not in texs: texs[tn]=Image.fromarray(bntx_any.decode(t,tidx[tn])[0])
        shapes.append((name,tn,P,U,idx.reshape(-1,3)))
    return shapes,texs
def render(shapes,texs,cam,W=320,H=180,skip=()):
    cx,cy,cz,th,pitch=cam; tv=th*H/W
    mesh=[]
    c,s=np.cos(pitch),np.sin(pitch)
    for name,tn,P,U,tri in shapes:
        if any(k in name for k in skip): continue
        X=P[:,0]-cx; Y=P[:,1]-cy; Z=P[:,2]-cz
        Y2=c*Y+s*Z; Z2=-s*Y+c*Z
        dpt=-Z2; ok=dpt>1
        xs=X/(np.maximum(dpt,1)*th)*W/2; ys=Y2/(np.maximum(dpt,1)*tv)*H/2
        Q=np.stack([xs,ys,-dpt],1)
        t=tri[ok[tri].all(1)]
        if not len(t): continue
        mesh.append((tn,Q[t],np.zeros((len(t),3,3)),U[t],np.ones((len(t),3,4))))
    rgba,_=SR.render(mesh,texs,np.eye(3),W,H,np.zeros(3),1.0)
    a=np.clip(rgba*255,0,255).astype(np.uint8)
    im=Image.new('RGBA',(W,H),(255,0,255,255)); im.alpha_composite(Image.fromarray(a,'RGBA')); return im.convert('RGB')
if __name__=='__main__':
    sh,tx=load(sys.argv[1]); t=time.time()
    im=render(sh,tx,(-3600,900,0,0.51,0)); print(time.time()-t); im.save('/tmp/fit_test.png')
