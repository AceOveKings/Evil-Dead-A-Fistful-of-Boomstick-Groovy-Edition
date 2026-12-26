"""Paint four cutout winter trees for the layered shoreline."""
import math
import random
from PIL import Image, ImageDraw


def maple(seed):
    rand=random.Random(seed)
    im=Image.new('RGBA',(512,512))
    draw=ImageDraw.Draw(im)
    def branch(x,y,angle,length,width,depth):
        turn=rand.uniform(-.19,.19)
        mid=(x+math.sin(angle)*length*.54,y-math.cos(angle)*length*.54)
        tip=(mid[0]+math.sin(angle+turn)*length*.47,mid[1]-math.cos(angle+turn)*length*.47)
        light=rand.randrange(-11,12)
        bark=(62+light,60+light,56+light,255)
        def stroke(a,b,w1,w2):
            dx,dy=b[0]-a[0],b[1]-a[1];d=max(.001,math.hypot(dx,dy))
            nx,ny=-dy/d,dx/d
            draw.polygon([(a[0]+nx*w1,a[1]+ny*w1),(b[0]+nx*w2,b[1]+ny*w2),
                          (b[0]-nx*w2,b[1]-ny*w2),(a[0]-nx*w1,a[1]-ny*w1)],fill=bark)
            if w1>1.6:
                draw.line([(a[0]-nx*w1*.61,a[1]-ny*w1*.61),(b[0]-nx*w2*.59,b[1]-ny*w2*.59)],
                          fill=(108+light,104+light,94+light,255),width=max(1,int(w1*.27)))
            if w1>2.4 and abs(dx)>abs(dy)*.46:
                draw.line([(a[0],a[1]-w1*.63),(b[0],b[1]-w2*.63)],fill=(177,185,183,255),width=max(1,int(w1*.30)))
        stroke((x,y),mid,width,width*.83);stroke(mid,tip,width*.83,width*.63)
        if depth==0:return
        sign=-1 if rand.random()<.5 else 1
        branch(*tip,angle*.82+turn+rand.uniform(-.23,.22),length*rand.uniform(.67,.81),width*.63,depth-1)
        branch(*tip,angle*.72+sign*rand.uniform(.35,.91),length*rand.uniform(.52,.73),width*.50,depth-1)
        if depth>=2:
            branch(*mid,angle*.72-sign*rand.uniform(.44,1.09),length*rand.uniform(.49,.74),width*.43,depth-2)
    branch(256,510,rand.uniform(-.04,.08),128,10,8)
    if seed%2:
        branch(253,441,-.53,83,6,7)
    return im


def spruce(seed):
    rand=random.Random(seed)
    im=Image.new('RGBA',(512,512));d=ImageDraw.Draw(im)
    d.polygon([(239,509),(252,19),(255,6),(263,509)],fill=(68,61,53,255))
    # Side boughs and the overlapping clusters on the face have different
    # widths and sag. Fresh snow lies on the upper surface of each bough.
    branches=[]
    for tier in range(30):
        y=26+tier*14.85
        spread=(y/500)**.76*(157 if seed%2 else 176)
        for j in range(8):
            angle=(j+rand.uniform(-.24,.24)+tier*.447)*math.tau/8
            depth=math.sin(angle)
            x=254+math.sin(tier*.21)*3
            tip=x+math.cos(angle)*spread*rand.uniform(.79,1.15)
            tipY=y+spread*(.10+.12*depth)+rand.uniform(2,11)
            branches.append((tier+depth*1.4,x,y,tip,tipY,depth,spread))
    for _,x,y,tx,ty,depth,spread in sorted(branches):
        knots=max(4,int(abs(tx-x)/4.9))
        for k in range(knots,-1,-1):
            t=(k+.15)/(knots+1.15)
            xx=x+(tx-x)*t; yy=y+(ty-y)*t+math.sin(math.pi*t)*5
            width=(3+spread*.135)*(1-.67*t)
            drop=width*(1.08+rand.random()*.41)
            tone=int(10*depth+9*t+rand.uniform(-9,8))
            d.polygon([(xx-width,yy+drop*.7),(xx-width*.67,yy+drop*.06),(xx,yy-width*.39),
                       (xx+width,yy+drop*.4),(xx+width*.54,yy+drop*.65),(xx+width*.12,yy+drop),
                       (xx-width*.21,yy+drop*.71)],fill=(37+tone,61+tone,58+tone,255))
            if rand.random()<.72:
                frost=int(151+24*depth+25*t+rand.uniform(-16,13))
                d.polygon([(xx-width*.99,yy+drop*.39),(xx-width*.41,yy-width*.18),
                           (xx+width*.03,yy-width*.38),(xx+width*.69,yy+drop*.04),
                           (xx+width*.33,yy+drop*.19),(xx-width*.27,yy+drop*.16)],
                          fill=(frost-8,frost+1,frost+6,255))
    return im


def forest_atlas():
    im=Image.new('RGBA',(1024,1024))
    for k,tree in enumerate((maple(6),maple(13),spruce(28),spruce(73))):
        bounds=tree.getbbox()
        tree=tree.crop(bounds)
        tree.thumbnail((484,496),Image.Resampling.LANCZOS)
        im.paste(tree,((k%2)*512+(512-tree.width)//2,(k//2)*512+505-tree.height))
    # 128 texture pixels per tree keep the new foliage close to the original art.
    return im.resize((256,256),Image.Resampling.LANCZOS).tobytes()
