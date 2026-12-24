import sys; sys.path.insert(0,'/home/claude/tools')
import field_pack as fp, ground_scene as gs, auto_wii as aw, diseno as ds, os
from PIL import Image, ImageDraw
cells=aw.ground_plan()[0]
A='/mnt/user-data/outputs/subir/terreno2/'; B='/mnt/user-data/outputs/subir/diseno/'
BG={'plain':(150,200,240),'underground':(20,20,40),'castle':(60,30,30),'airship':(120,150,200),'water':(40,90,160),
    'hauntedhouse':(40,30,60),'snow':(190,210,235),'desert':(240,200,140),'athletic':(150,200,240),'woods':(40,80,60)}
def frames(base,k):
    p=base+f'fuentes/WU_FieldAnime_{k}.pack'
    if not os.path.exists(p): p=A+f'fuentes/WU_FieldAnime_{k}.pack'
    return ds.pack_frames(p, ds.SUF[k])
FA={b:{k:frames(b,k) for k in ('Normal','Dark','Yogan')} for b in (A,B)}
for t in ds.THEMES:
    tiles=[]
    for base,tag in ((A,'antes'),(B,'despues')):
        for night in (False,True):
            k=ds.kind(t,night)
            _,img,_=fp.load(base+f'romfs/Model/WW_Field_{t}{"_D" if night else ""}.Nin_NX_NVN.zs')
            fr=FA[base][k]
            row=[fr['block_renga'][0][0],fr['block_hatena'][0][0]]+[img.crop((c*64,0,c*64+64,64)) for c in (1,2,4,5,6,7)]
            bg=BG[t]+(255,) if not night else tuple(int(v*.45) for v in BG[t])+(255,)
            sc=gs.render(img,cells,bg=bg)
            d=ImageDraw.Draw(sc)
            for j,c in enumerate(row): sc.alpha_composite(c.convert('RGBA').resize((64,64)),(64+j*72,64))
            d.text((64,30),f'{t}{" noche" if night else ""} - {tag} - pack {k}: [pack: ladrillo, ?] [atlas: ladrillo, ?, nota, usado, duro, moneda]',fill=(255,255,255))
            tiles.append(sc.convert('RGB').resize((sc.width//2,sc.height//2),Image.LANCZOS))
    w,h=tiles[0].size
    S=Image.new('RGB',(w*2+10,h*2+10),(0,0,0))
    for i,(x,y) in enumerate([(0,0),(w+10,0),(0,h+10),(w+10,h+10)]): S.paste(tiles[i],(x,y))
    S.save(f'/home/claude/notas/diseno_{t}.png'); print(t)
