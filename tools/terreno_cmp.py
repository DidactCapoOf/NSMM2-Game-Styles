import sys, pickle, os
sys.path.insert(0,'/home/claude/tools')
import numpy as np
from PIL import Image, ImageDraw
import ground_scene as gs, auto_wii as aw, field_pack as fp
SC = [
"..............................",
"..............................",
"......###.......#.............",
"......###.......#......####...",
"......###.......#.............",
"......###.......#.............",
"..##..###..##...#....#........",
"..##..###..##...#...###.......",
"##############################",
"##############################",
"##############################",
]
gs.SCENE=SC
plan_p='/home/claude/t4/plan.pkl'
if os.path.exists(plan_p): plan=pickle.load(open(plan_p,'rb'))
else:
    plan=aw.ground_plan(); pickle.dump(plan,open(plan_p,'wb'))
cells=plan[0]
def ours(path,theme):
    ctx,img,inf=fp.load(path); return gs.render(img,cells)
def wii(theme):
    ts=aw.THEMES[theme][0]
    roles=aw.wii_roles(ts)
    im=gs.render_wii(roles,px=24)
    return im.resize((im.width*64//24,im.height*64//24),Image.NEAREST)
if __name__=='__main__':
    theme=sys.argv[1]; files=sys.argv[2:]
    ims=[('Wii (tiles originales)',wii(theme))]+[(os.path.basename(os.path.dirname(os.path.dirname(os.path.dirname(f)))),ours(f,theme)) for f in files]
    W,H=ims[0][1].size
    out=Image.new('RGB',(W,(H+30)*len(ims)),(30,30,30)); d=ImageDraw.Draw(out)
    for i,(n,im) in enumerate(ims):
        out.paste(im.convert('RGB'),(0,i*(H+30)+30)); d.text((8,i*(H+30)+8),n,fill=(255,255,255))
    out.save(f'/home/claude/t4/cmp_{theme}.png'); print(out.size)
