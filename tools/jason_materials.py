"""Paint Jason's UVs from the game's weathered clothes, boots and undead skin."""
from functools import lru_cache
from pathlib import Path
import math
import struct

import numpy as np
from PIL import Image, ImageDraw

from build_costume_preview import bc1_pixels
from jason_face import (DENTAL_BOX, FACE_ART, LOWER, UPPER, dental_position,
                        paint_coordinates, smooth, tooth_outline)


ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'media/costumes'
TAU = math.tau
# Logical coordinates in a 512-square sheet. The face, jacket and bunched
# sleeves have independent UVs. Each tile has its own sampling gutter.
TILES = {'mask': (0,0,256,256), 'coat': (256,0,256,256),
         'jeans': (0,256,132,256), 'shirt': (132,256,90,143),
         'sleeve': (222,256,122,192), 'head': (344,256,168,172),
         'leather': (132,399,90,113), 'hand': (344,428,80,36),
         'skin': (344,464,60,18), 'nail': (404,464,20,18),
         'neck': (344,482,80,21), 'collar': (344,503,80,9),
         'steel': (222,448,76,64), 'lining': (298,448,46,64),
         'enamel': (424,428,88,45), 'vertebra': (424,473,50,39),
         'orbit': (474,473,38,29), 'socket': (474,502,38,10)}


@lru_cache(maxsize=None)
def crowd(slot):
    data=(ROOT/'game/ANM/Textures/CrowdTex.xmf').read_bytes()
    tx=40+sum(struct.unpack_from('<3I',data,20))
    fx=tx+struct.unpack_from('<I',data,32)[0]
    descriptor=tx+struct.unpack_from('<I',data,tx+8+16*slot)[0]
    _,addr,_,fmt,_=struct.unpack_from('<5I',data,descriptor)
    w,h=1<<((fmt>>20)&15),1<<((fmt>>24)&15)
    if (fmt>>8)&255!=12: raise ValueError(f'Expected BC1 crowd texture {slot}')
    return Image.frombytes('RGBA',(w,h),bc1_pixels(data,fx+addr,w,h),'raw','BGRA').convert('RGB')


@lru_cache(maxsize=None)
def wardrobe(name):
    data=(ART/(name+'.dds')).read_bytes()
    h,w=struct.unpack_from('<2I',data,12)
    image=Image.frombytes('P',(w,h),data[1152:1152+w*h])
    image.putpalette([k for r,g,b,a in struct.iter_unpack('4B',data[128:1152]) for k in (r,g,b)])
    return image.convert('RGB')


def rgb(value):
    return Image.fromarray(np.uint8(np.clip(value,0,255)))


def sample(image,u,v):
    # Bilinear sampling in source texels, including for mirrored UV panels.
    pixels=np.asarray(image,dtype=np.float32)
    x=np.clip(u,0,1)*(image.width-1); y=np.clip(v,0,1)*(image.height-1)
    i=x.astype(int); j=y.astype(int); xx=np.minimum(i+1,image.width-1); yy=np.minimum(j+1,image.height-1)
    f=(x-i)[...,None]; g=(y-j)[...,None]
    return (pixels[j,i]*(1-f)+pixels[j,xx]*f)*(1-g)+(pixels[yy,i]*(1-f)+pixels[yy,xx]*f)*g


def luminance(a):
    return a @ np.array([.299,.587,.114])


def relief(a):
    lum=luminance(a)
    return lum-np.median(lum)


def tailored_coat(u,v,sleeve,swatch):
    # Actual sewn canvas and wrinkles on Deadite Ash's rolled work sleeves.
    # The broad painted light/shadow survives mipmapping at combat distance.
    fold_source=wardrobe('deadite-arms').crop((7,146,155,243))
    around=.5-.5*np.cos(TAU*u)
    front=np.minimum(u,1-u)
    if sleeve:
        folds=sample(fold_source,.05+.90*around,.05+.87*v+.035*np.sin(TAU*u))
        cloth=relief(folds)*1.42
        for i,(height,slope,weight) in enumerate(((.28,.10,12),(.39,-.08,19),(.48,.10,30),
                  (.55,.08,25),(.62,-.11,28),(.69,.07,23),(.80,.055,16),(.92,-.04,20))):
            lateral=np.cos(TAU*u+.72*i)
            d=v-height-slope*lateral-.013*np.sin(2*TAU*u+i)
            cloth+=(.52+.48*lateral**2)*weight*(.83*np.exp(-((d+.018)/.019)**2)-np.exp(-(d/.013)**2))
        shadow=15*np.exp(-((v-.02)/.11)**2)+21*np.clip((v-.89)/.11,0,1)
    else:
        # Slot 41 is the disc's damaged brown civilian jacket. Its two torso
        # islands supply different front and back cloth without a repeated face.
        torso=crowd(41)
        front_panel=sample(torso,.09+.34*np.clip(front/.29,0,1),.59+.34*v)
        rear_panel=sample(torso,.08+.36*around,.09+.32*v)
        rear=np.clip((front-.18)/.18,0,1)[...,None]
        cloth=1.05*relief(front_panel*(1-rear)+rear_panel*rear)
        cloth+=.53*relief(sample(fold_source,around,.04+.90*v))
        for center,height,slope,reach,width,strength in [
            (.10,.28,-.63,.10,.019,24),(.89,.27,.64,.10,.018,23),(.21,.46,.70,.12,.023,26),
            (.79,.53,-.65,.13,.022,24),(.12,.76,-.28,.12,.018,21),(.86,.73,.37,.12,.018,21),
            (.32,.33,.65,.11,.021,21),(.67,.36,-.70,.14,.019,26),(.49,.59,.28,.17,.019,21)]:
            x=u-center; d=v-height-slope*x
            cloth+=strength*np.exp(-(x/reach)**2)*(.83*np.exp(-((d+width)/width)**2)-np.exp(-(d/width)**2))
        # The open placket, the armpits and the water-soaked bottom turn darker.
        shadow=23*np.exp(-(front/.021)**2)+24*np.exp(-((front-.235)/.072)**2)*np.exp(-((v-.28)/.14)**2)
        shadow+=20*np.clip((v-.78)/.22,0,1)
    wet=np.clip((v-.58)/.42,0,1)
    cloth=np.where(cloth>15,15+(cloth-15)*.71,cloth)
    color=np.array((118,86,62))+cloth[...,None]*[1.10,.96,.79]-shadow[...,None]
    color-=wet[...,None]*[10,6,2]
    if swatch is not None:
        color+=.40*relief(sample(swatch,u,v))[...,None]
    return color


def field_damage(image,sleeve):
    """Stitch the panels along the grain and paint frayed holes through the outer cloth."""
    w,h=image.size
    overlay=Image.new('RGBA',(w,h)); draw=ImageDraw.Draw(overlay)
    def line(points,color,width):
        draw.line([(round(x*w),round(y*h)) for x,y in points],fill=color,width=max(1,round(width*w)),joint='curve')
    if sleeve:
        seams=[[(.24,.02),(.238,.28),(.25,.51),(.235,.80),(.24,.98)]]
        tears=[(.32,.46,.026,.035),(.48,.59,.035,.024),(.18,.85,.026,.07),(.72,.83,.032,.081)]
    else:
        seams=[[(.012,.05),(.023,.32),(.020,.71),(.022,.97)],
               [(.986,.05),(.977,.32),(.981,.71),(.98,.97)]]
        for c in (.105,.89):
            seams.extend([[(c-.053,.39),(c+.042,.378),(c+.051,.43),(c-.003,.455),(c-.052,.43),(c-.053,.39)],
                          [(c-.052,.43),(c-.048,.565),(c+.04,.556),(c+.043,.425)],
                          [(c-.050,.71),(c+.053,.665)]])
        tears=[(.07,.60,.013,.029),(.114,.31,.016,.025),(.19,.43,.013,.035),(.15,.79,.027,.047),
               (.29,.85,.025,.045),(.76,.55,.017,.034),(.84,.84,.021,.052),(.924,.68,.018,.033),
               (.68,.61,.018,.060),(.09,.89,.013,.048)]
    for path in seams:
        line([(x+.003,y+.004) for x,y in path],(201,155,105,117),.009)
        line(path,(43,32,27,204),.006)
        for a,b in zip(path,path[1:]):
            count=round(math.hypot((b[0]-a[0])*w,(b[1]-a[1])*h)/8)
            for f in np.linspace(0,1,count,endpoint=False):
                x=a[0]+(b[0]-a[0])*f+.005; y=a[1]+(b[1]-a[1])*f
                draw.point((int(x*w),int(y*h)),fill=(219,178,122,161))
    rng=np.random.default_rng(14 if sleeve else 71)
    for cx,cy,rx,ry in tears:
        angles=np.linspace(0,TAU,19,endpoint=False);crinkle=rng.uniform(.64,1.20,len(angles))
        pts=[(cx+rx*s*np.cos(a),cy+ry*s*np.sin(a)) for a,s in zip(angles,crinkle)]
        line([*pts,pts[0]],(155,115,80,245),.012)
        draw.polygon([(round(x*w),round(y*h)) for x,y in pts],fill=(33,32,33,245))
        for j in (0,3,8,11,15):
            x,y=pts[j];line([(x,y),(x+.004,y+.013),(x-.005,y+.023)],(164,131,97,223),.004)
    return Image.alpha_composite(image.convert('RGBA'),overlay).convert('RGB')


@lru_cache(maxsize=1)
def head_paint():
    original=Image.open(FACE_ART).convert('RGB')
    head=original.copy()
    # Each dental crown is a separate piece of modeled enamel. Recess a
    # shadow directly behind it so profile views never show duplicate teeth.
    draw=ImageDraw.Draw(head)
    for upper,teeth in ((True,UPPER),(False,LOWER)):
        for tooth in teeth:
            poly=[dental_position(x,y) for x,y in tooth_outline(tooth,upper)]
            draw.polygon([(round(s*head.width),round(v*head.height)) for s,v in poly],
                         fill=(54,40,39))
    return head,original


def face(u,v,swatch):
    # Real painted Deadite side elevation wraps the skull behind the ears.
    side=np.abs(2*u-1)
    sx=np.interp(side,[0,.105,.24,.48,.74,1],[.026,.137,.29,.495,.72,.83])
    sy=np.interp(v,[0,.13,.33,.48,.60,.77,1],[.08,.17,.34,.47,.62,.74,.84])
    old=sample(crowd(156),sx,sy)
    damaged=sample(crowd(150),sx,np.clip(sy+.035,0,1))
    scar=np.exp(-((u-.63)/.11)**2-((v-.30)/.21)**2)
    value=np.clip(luminance(old),29,215)
    c=np.array([78,94,103])+(value[...,None]-113)*[.69,.73,.76]
    crown=sample(crowd(156),.34+.12*np.cos(TAU*u),.24+.04*np.sin(TAU*u))
    c+=smooth((.08-v)/.075)[...,None]*(np.array((79,94,102))+.57*relief(crown)[...,None]-c)
    c+=np.clip((damaged[...,0]-damaged[...,1]-9),0,99)[...,None]*scar[...,None]*[.81,-.18,-.31]
    if swatch is not None:c+=np.clip(relief(sample(swatch,u,v)),-32,33)[...,None]*.45
    s,angle=paint_coordinates(u,v)
    painted=sample(head_paint()[0],s,v)
    # Keep the exposed mandible and the remaining muscle warm against the
    # cooler scalp. The master already contains the actual gumline and bone.
    tissue=smooth((v-.52)/.25)*(.50+.50*smooth((np.abs(s-.5)-.12)/.12))
    painted+=np.stack((-6+7*tissue,2-3*tissue,9-13*tissue),axis=-1)
    x=s-.5
    lateral=np.abs(x)
    edge=.867-.093*np.minimum(1.,lateral/.277)**1.35
    jaw=1-((v-edge)/(.034+.013*smooth((lateral-.08)/.15)))**2-(lateral/.298)**8
    ramus=.244+.045*smooth((.82-v)/.20)
    jaw=np.maximum(jaw,1-((lateral-ramus)/.030)**2-((v-.739)/.102)**4)
    grain=np.clip((luminance(painted)-85)/100,-.6,.6)
    exposed=smooth((jaw+.29*grain)*2.5)*np.where(x>0,.91,.67)
    muscle=np.exp(-((lateral-.222)/.059)**4-((v-.704)/.115)**4)
    fibers=np.cos(258*lateral+51*v+1.6*np.sin(21*v))
    warm=np.array([104,59,56])+(.83*(luminance(painted)-84)+7*fibers)[...,None]
    painted+=(.72*muscle)[...,None]*(warm-painted)
    native_bone=sample(crowd(167).crop((13,21,53,62)),.5+1.5*x,.10+.78*v)
    value=.84*(luminance(painted)-78)+.43*relief(native_bone)
    bone=np.array([153,138,114])+value[...,None]*[.85,.78,.66]
    painted+=exposed[...,None]*(bone-painted)
    white=np.zeros_like(v)
    for ex in (.345,.657):
        du=(s-ex)/.055
        dv=(v-.416-.013*du*np.sign(ex-.5))/.020
        white=np.maximum(white,smooth((1-du**2-dv**2)*5))
    sclera=np.clip(luminance(painted)*.40+166,182,232)
    painted+=white[...,None]*(sclera[...,None]+[1,2,0]-painted)
    blend=(1-smooth((np.abs(angle)-1.16)/.60))
    # Discard the backdrop at the extreme tips of the cranium and jaw.
    blend*=smooth((v-.006)/.055)*smooth((.987-v)/.028)
    return c+blend[...,None]*(painted-c)


def atlas(original=False):
    size=512 if original else 2048
    sheet=Image.new('RGB',(size,size))
    material=Image.open(ROOT/'media/crystal-lake/jason-materials.png').convert('RGB') if not original else None
    def swatch(col,row):
        if material is None:return None
        side=material.width//2
        return material.crop((side*col+5,side*row+5,side*(col+1)-5,side*(row+1)-5))
    source={'coat':swatch(0,0),'sleeve':swatch(0,0),'jeans':swatch(1,0),
            'shirt':swatch(0,1),'head':swatch(1,1),'skin':swatch(1,1)}
    rng=np.random.default_rng(10313)
    for name,(x,y,w,h) in TILES.items():
        x,y,w,h=(k*size//512 for k in (x,y,w,h))
        v,u=np.mgrid[0:h,0:w]/np.array([h-1,w-1])[:,None,None]
        if name=='mask':
            shell=np.asarray(wardrobe('crystal-mask'),dtype=float)
            r,g,b=shell.transpose(2,0,1);light=luminance(shell)
            # Age the plastic, retaining actual chevrons, exposed break and bolts.
            strength=np.clip((light-40)/57,0,1)*(1-np.clip((r-g-35)/30,0,1))
            ivory=light[...,None]*[.93,.91,.82]+[91,86,70]
            im=rgb(shell+strength[...,None]*(ivory-shell)).resize((w,h),Image.Resampling.LANCZOS)
            sheet.paste(im,(x,y));continue
        if name in ('coat','sleeve'):
            color=tailored_coat(u,v,name=='sleeve',source[name])
        elif name=='head':
            color=face(u,v,source[name])
        elif name=='jeans':
            # Original boot atlas packs a full painted trouser leg on its left.
            src=wardrobe('deadite-boots').crop((8,20,141,248))
            phase=.5-.5*np.cos(TAU*(u-.12))
            value=relief(sample(src,.04+.92*phase,.015+.96*v))
            color=np.array((72,86,99))+value[...,None]*[.99,1.04,1.09]
            if source[name] is not None:color+=.60*relief(sample(source[name],u,v))[...,None]
            seam=u-.255-.006*np.sin(TAU*v)
            color+=(8*np.exp(-((seam+.012)/.011)**2)-18*np.exp(-(seam/.006)**2))[...,None]
        elif name=='hand':
            # The retail hand UVs distinguish the underside, knuckles and nails.
            painted=sample(crowd(31),u,v)
            tone=luminance(painted)
            color=np.array((72,83,90))+(tone-92)[...,None]*1.02
            color+=.24*(painted-tone[...,None])
            if source['skin'] is not None:
                detail=sample(source['skin'],.15+.70*u,v)
                color+=.30*relief(detail)[...,None]
            knuckle=.018*np.sin(TAU*(5*v+.11))
            for joint in (.37,.61,.735):
                color-=np.exp(-((u-joint-knuckle)/.009)**2)[...,None]*[16,17,16]
        elif name=='nail':
            tissue=sample(crowd(156),.71+.10*u,.52+.13*v)
            cuticle=np.exp(-((v-.09)/.14)**2)
            edge=np.clip((v-.80)/.16,0,1)
            grain=2.5*np.sin(u*43+v)+.32*relief(tissue)
            color=np.array((106,105,99))+grain[...,None]+edge[...,None]*[29,30,28]-cuticle[...,None]*[24,27,25]
        elif name=='skin':
            # Skull plate, knuckles and exposed tendons from the disc's undead torso/hand.
            hand=crowd(157).crop((105,18,125,53))
            value=relief(sample(hand,.5-.48*np.cos(TAU*u),v))
            color=np.array((86,103,115))+np.clip(value,-65,72)[...,None]*.9
            if source[name] is not None:color+=.67*relief(sample(source[name],u,v))[...,None]
        elif name=='neck':
            angle=np.abs((u-.5)*TAU)
            # Weathered temporal skin and neck musculature from the retail Deadite.
            scalp=sample(crowd(156),.38+.17*np.sin(2.2*angle+v),.56+.30*v)
            cheek=sample(head_paint()[1],.758+.052*np.sin(2.1*angle+v),.58+.21*v)
            tendon=angle-(.38+.94*(1-v))
            planes=23*np.exp(-(tendon/.15)**2)-20*np.exp(-((tendon-.20)/.13)**2)
            planes+=8*np.cos(29*angle+16*v)*np.exp(-(tendon/.57)**2)
            color=np.array((65,74,77))+(.78*relief(scalp)+.54*relief(cheek)+planes)[...,None]
            color+=np.exp(-((tendon+.17)/.22)**2)[...,None]*[12,-3,-5]
        elif name=='collar':
            weave=sample(wardrobe('deadite-arms').crop((14,19,98,106)),u,v)
            ribs=8*np.cos(TAU*(41*u+.10*np.sin(TAU*v)))-12*np.exp(-((v-.24)/.12)**2)
            color=np.array((48,57,61))+(.46*relief(weave)+ribs)[...,None]
        elif name=='orbit':
            # Use the same painted sclera and eyelids as the unmasked face.
            # A close inset prevents the mask from exposing his cheek through
            # an eye opening when seen from below.
            s=.657+(u-.5)*.173; t=.416+(v-.5)*.118
            painted=sample(head_paint()[1],s,t)
            du=(s-.657)/.054;dv=(t-.416-.009*du)/.021
            white=smooth((1-du**2-dv**2)*6)
            dark=np.clip(luminance(painted)*.56-9,14,82)
            color=dark[...,None]+[0,2,5]
            sclera=np.clip(luminance(painted)*.35+181,196,237)
            color+=white[...,None]*(sclera[...,None]+[1,2,0]-color)
        elif name=='shirt':
            cloth=wardrobe('deadite-arms').crop((9,10,118,94))
            color=np.array((47,59,69))+relief(sample(cloth,.5-.48*np.cos(TAU*u),v))[...,None]*1.25
            if source[name] is not None:color+=.52*relief(sample(source[name],u,v))[...,None]
            color+=(-18*np.exp(-((v-.05)/.035)**2))[...,None]
        elif name in ('leather','lining'):
            src=wardrobe('deadite-boots').crop((167,78,247,221)) if name=='leather' else crowd(41).crop((8,7,58,60))
            base=(53,41,34) if name=='leather' else (75,53,41)
            color=np.array(base)+relief(sample(src,.5-.48*np.cos(TAU*u),v))[...,None]
        elif name=='enamel':
            left,top,width,height=DENTAL_BOX
            color=sample(head_paint()[1],left+width*u,top+height*v)
            color=color*[1.02,1.03,1.02]+[15,17,15]
        elif name=='steel':
            color=np.array((152,164,172))+(25*np.cos(math.pi*u)+5*np.sin(55*v+12*u))[...,None]
        elif name=='vertebra':
            ribs=sample(crowd(167).crop((13,21,53,62)),.5-.49*np.cos(TAU*u),v)
            color=np.array((139,121,101))+.80*relief(ribs)[...,None]
        elif name=='socket':
            color=np.array((25,26,30))+(6*np.sin(TAU*v))[...,None]
        im=rgb(color+rng.normal(0,1.3,(h,w,1)))
        if name in ('coat','sleeve'):im=field_damage(im,name=='sleeve')
        pad=2*size//512
        im=Image.fromarray(np.pad(np.asarray(im.resize((w-2*pad,h-2*pad),Image.Resampling.LANCZOS)),
                                  ((pad,pad),(pad,pad),(0,0)),mode='edge'))
        sheet.paste(im,(x,y))
    return sheet
