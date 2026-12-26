"""Paint the comic wardrobe atlases, retaining the disc's skin and prop UVs."""

from math import cos, sin, pi
from pathlib import Path
import struct
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from paint_smart_uniform import indexed_art, cloth
from build_costume_preview import hand_prop

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "media/costumes"
IVORY, GOLD, GILT, RED = (220,209,178), (211,160,57), (255,228,133), (140,31,37)
LEATHER, COBALT = (24,27,33), (28,76,126)
BASE = {"jacket": LEATHER, "king": IVORY, "president": COBALT}
R = Image.Resampling.LANCZOS


def star(draw, x, y, r, color):
    draw.polygon([(x+cos(i*pi/5-pi/2)*r*(.45 if i%2 else 1),
                   y+sin(i*pi/5-pi/2)*r*(.45 if i%2 else 1)) for i in range(10)],fill=color)


def stud(draw, x, y, r=4):
    draw.polygon([(x,y-r-1),(x+r,y),(x,y+r+1),(x-r,y)],fill=(107,72,31))
    draw.polygon([(x,y-r),(x+r-1,y),(x,y+r),(x-r+1,y)],fill=GOLD)
    draw.line([(x-r+1,y),(x,y-r),(x+1,y-1)],fill=GILT,width=2)


def garment(size, kind, seed, sleeve=False):
    """Light the major folds first, then add fine grain on their crests."""
    if kind=="king": return cloth(size,IVORY,seed)
    y,x=np.indices((size[1],size[0]),dtype=float)
    if sleeve:
        axis=x-7*np.sin((y-40)/37)-.09*y
        if kind=="jacket":
            height=np.zeros_like(x)
            for at,width,strength in [(21,6,31),(55,6,25),(91,4,28),(116,5,48),(126,3,32),(146,4,55),(162,3,28),(190,6,34),(220,4,28)]:
                ridge=axis-at-(8+4*np.cos(at))*np.sin(y*.029+at)
                height+=strength*np.exp(-(ridge/width)**2)-(strength*.35)*np.exp(-((ridge+5)/4)**2)
            tone=height*(.44+.56*np.cos((y-39)/74)**2)+18*np.exp(-((y-32)/17)**2)
        else:
            tone=7*np.sin(y*.038)+6*np.sin(.096*axis)-10*np.exp(-((axis-145)/7)**2)
    else:
        edge=np.minimum(x,255-x)
        tone=9*np.cos((edge-43)*.036)+5*np.sin(y*.034)
        for at,slope,reach in [(52,.23,49),(88,.44,69),(122,-.32,46),(159,.34,72),(210,-.27,87)]:
            ridge=y-at-slope*edge-4*np.sin(edge*.048+at)
            width=3.3 if kind=="jacket" else 5.0
            tone+=(34*np.exp(-((ridge-5)/width)**2)-17*np.exp(-(ridge/5)**2))*np.exp(-(edge/reach)**2)
        if kind=="jacket":
            tone+=25*np.exp(-((edge-24-4*np.sin(y*.031))/9)**2)*np.exp(-((y-95)/72)**2)
    grain=np.random.default_rng(seed).normal(0,1.8,x.shape)
    base=np.array(BASE[kind])
    tint=np.array([.81,.94,1.08]) if kind=="jacket" else np.array([.69,.91,1.13])
    return Image.fromarray(np.clip(base+(tone+grain)[:,:,None]*tint,3,255).astype(np.uint8))


def campaign_cloth(size, piece):
    w,h=size
    v,u=np.mgrid[0:h,0:w]
    u=(u+.5)/w; v=(v+.5)/h
    base=np.array((36,72,115))
    if piece=="sleeve":
        fade=np.clip(u/.16,0,1)
        grain=4*np.sin(8*u-3*v)*fade
        for at,slope,amplitude in ((.36,.08,7),(.50,-.07,10),(.58,.05,10),(.88,-.06,6)):
            d=u-at-slope*np.sin(2*np.pi*v)
            grain+=fade*amplitude*(np.exp(-((d-.023)/.035)**2)-np.exp(-(d/.024)**2))
    else:
        # Both UV margins meet the sleeves in the same navy. Establish the
        # folds toward the chest, leaving the actual armhole continuous.
        edge=np.minimum(u,1-u)
        fade=np.clip((edge-.085)/.12,0,1)
        grain=fade*(3.5*np.cos(6*u-2*v)+2*np.sin(7*v))
        for at,slope,amplitude in ((.16,.64,4),(.36,-.41,6),(.55,.48,9),(.84,-.52,6)):
            d=v-at-slope*edge
            grain+=fade*np.exp(-((edge-.25)/.23)**2)*amplitude*(np.exp(-((d-.026)/.028)**2)-np.exp(-(d/.025)**2))
    grain+=.9*np.sin((u*w+v*h)*2.61)+.55*np.cos(u*w*1.63-v*h*1.95)
    return Image.fromarray(np.clip(base+grain[:,:,None]*[.66,.9,1.12],0,255).astype(np.uint8))


def campaign_front(panel):
    # Draft the Election Special jacket in clockwise UV order, saw arm at left.
    # All coordinates are on the original 256-square pattern; draw the same
    # lines at the full destination resolution for the enhanced material.
    w=panel.width; scale=w/256
    def pts(coords): return [(round(x*scale),round(y*scale)) for x,y in coords]
    tone=np.asarray(panel,dtype=float)[:,:,1]-72
    def dye(coords,colour):
        mask=Image.new("L",panel.size)
        ImageDraw.Draw(mask).polygon(pts(coords),fill=255)
        textured=np.clip(np.array(colour)+tone[:,:,None]*.72,0,255).astype(np.uint8)
        panel.paste(Image.fromarray(textured),(0,0),mask)
    def line(path,colour,width=1):
        ImageDraw.Draw(panel).line(pts(path),fill=colour,width=max(1,round(width*scale)),joint="curve")
    field=[(20,0),(116,0),(116,44),(106,71),(90,82),(25,99),(23,66)]
    stripes=[(25,94),(98,75),(115,110),(130,153),(128,235),(120,255),(29,255),(32,199)]
    dye(stripes,(19,32,49))
    mask=Image.new("L",panel.size); ImageDraw.Draw(mask).polygon(pts(stripes),fill=255)
    yy,xx=np.indices((w,w)); x=(xx+.5)/scale; y=(yy+.5)/scale
    # Wide ivory and midnight bands run up the wearer's right front alone.
    stripe=np.mod(x-3*np.sin(y*.021)-.034*(y-100)-28,31)<14.6
    ink=np.where(stripe[:,:,None],np.array([229,231,220]),np.array([17,31,46]))
    panel.paste(Image.fromarray(np.clip(ink+tone[:,:,None]*.72,0,255).astype(np.uint8)),(0,0),mask)
    dye(field,(51,98,146))
    fl=panel.copy(); fd=ImageDraw.Draw(fl)
    for sx,sy,rad in ((45,14,7),(69,8,8),(94,14,8),(54,38,8),(82,38,9),(42,60,7),(65,64,8),(92,61,8),(47,83,6)):
        star(fd,sx*scale,sy*scale,(rad+1)*scale,(33,57,82))
        star(fd,sx*scale,(sy-.5)*scale,rad*scale,(236,237,224))
    fm=Image.new("L",panel.size); ImageDraw.Draw(fm).polygon(pts(field),fill=255)
    panel.paste(fl,(0,0),fm)
    line([(26,99),(91,82),(105,75)],(128,44,41),1.8)
    # A white point collar and red tie sit inside asymmetric notch lapels.
    dye([(79,-3),(179,-3),(164,49),(132,136),(120,118),(98,54)],(213,221,220))
    dye([(85,0),(119,8),(130,23),(111,48),(95,24)],(243,242,229))
    dye([(132,23),(146,7),(174,0),(161,28),(148,45)],(233,236,229))
    dye([(120,24),(132,18),(145,24),(137,40),(128,41)],(149,30,40))
    dye([(129,39),(137,38),(146,97),(133,124),(119,104)],(180,38,43))
    line([(132,43),(134,65),(139,92)],(218,68,67),1.4)
    left=[(70,-2),(84,-2),(132,133),(100,104),(80,77),(87,59),(65,49),(76,33)]
    right=[(178,-2),(165,-2),(130,146),(155,122),(182,83),(176,65),(196,49),(183,34)]
    dye(left,(36,76,121));dye(right,(36,75,119))
    line([(179,1),(190,35),(200,49),(180,66),(186,83),(157,123),(130,147)],(18,42,71),2.0)
    line([(182,3),(193,35),(200,48)],(62,95,127),1.6)
    line([(83,3),(97,41),(116,92),(131,132)],(74,104,133),1.6)
    for path in ([(154,159),(176,153),(204,139),(219,129)],[(157,167),(184,164),(198,161)]):
        line(path,(29,57,87),1.8)
    for sx,sy,rad in ((81,15,6),(87,35,6),(94,55,6),(101,76,5),(112,98,4)):
        star(ImageDraw.Draw(panel),sx*scale,sy*scale,rad*scale,(232,235,225))
    line(left[2:6],(23,47,76),1.8);line(right[2:6],(22,47,74),2)
    line([(132,143),(130,188),(129,221),(122,248),(118,255)],(17,38,62),2)
    d=ImageDraw.Draw(panel)
    for y0 in (150,182):
        d.ellipse(pts([(127,y0),(133,y0+6)]),fill=(18,34,49),outline=(80,96,104),width=max(1,round(scale)))
    line([(161,177),(201,171),(202,175),(163,181)],(24,53,87),2)
    line([(172,91),(198,87)],(24,52,83),2)
    return panel


def chest(kind, front):
    panel = garment((256,256),kind,12+int(front))
    d = ImageDraw.Draw(panel)
    if kind == "jacket":
        d.line([(0,51),(51,58),(90,73),(166,73),(205,58),(255,51)],fill=(69,71,75),width=3)
        if front:
            pts=[(81,-2),(174,-2),(164,59),(153,121),(148,182),(153,254),(91,254),(104,170),(96,92)]
            mask=Image.new("L",panel.size)
            ImageDraw.Draw(mask).polygon(pts,fill=255)
            panel.paste(cloth(panel.size,(224,225,220),33),(0,0),mask)
            d.arc((88,-32,167,37),5,177,fill=(121,114,104),width=5)
            for flip in (False,True):
                f=lambda x:255-x if flip else x
                lapel=[(f(x),y) for x,y in [(62,3),(87,0),(106,81),(99,120),(78,66),(88,56),(65,45)]]
                d.polygon(lapel,fill=(31,35,42))
                d.line(lapel[1:6],fill=(97,109,122),width=2)
                d.line([(f(99),112),(f(94),245)], fill=(143,145,144),width=2)
                d.line([(f(25),143),(f(70),130)],fill=(87,91,96),width=3)
            for yy in range(121,246,6):
                d.point((95+(245-yy)//43,yy),fill=(235,226,199))
        else:
            d.line([(0,221),(60,227),(123,230),(203,226),(255,220)],fill=(76,77,78),width=4)
            d.line([(40,73),(25,202)],fill=(62,66,71),width=3)
            d.line([(215,73),(230,202)],fill=(62,66,71),width=3)
        # A narrow leather scabbard sling comes over the shoulder in the panel.
        path=[(211,-2),(180,61),(124,133),(49,255)] if front else [(41,-2),(69,61),(128,135),(206,255)]
        d.line(path,fill=(24,19,17),width=13)
        d.line(path,fill=(91,61,45),width=8)
        if front:
            d.line([(134,109),(144,116),(135,129),(125,122),(134,109)],fill=(201,173,114),width=3)
    elif kind == "president":
        panel=campaign_cloth((256,256),"body")
        if front: return campaign_front(panel)
        d=ImageDraw.Draw(panel)
        d.line([(127,22),(127,206),(123,252)],fill=(21,53,83),width=2)
        d.line([(129,208),(129,252)],fill=(49,92,136),width=2)
    elif kind == "king":
        if front:
            d.polygon([(76,0),(180,0),(129,119)],fill=(144,39,39))
            d.polygon([(85,0),(171,0),(129,98)],fill=(179,132,99))
            for flip in (False,True):
                f=lambda x:255-x if flip else x
                line=[(f(71),0),(f(78),42),(f(102),92),(f(124),121)]
                d.line(line, fill=GOLD,width=7)
                d.line([(f(23),126),(f(53),105),(f(75),62)],fill=GOLD,width=3)
                for x,y,r in [(45,29,6),(53,53,5),(65,76,6),(84,100,4),(40,108,4),(30,132,4),(64,149,5),(84,167,4)]:
                    stud(d,f(x),y,r)
        else:
            for x in range(21,250,22): stud(d,x,49+int(12*sin(pi*x/256)),4)
        d.rectangle((0,206,255,239),fill=RED)
        for yy in (205,237): d.line([(0,yy),(255,yy)],fill=GOLD,width=3)
        if front:
            d.rounded_rectangle((99,202,157,241),radius=9,fill=GOLD,outline=(115,80,36),width=3)
            stud(d,128,221,9)
    return panel


def mantle():
    img=cloth((278,116),IVORY,42)
    d=ImageDraw.Draw(img)
    d.line([(0,3),(139,10),(277,3)],fill=RED,width=5)
    for flip in (False,True):
        f=lambda x:277-x if flip else x
        # Two opposed gold guitar silhouettes flank the red cover lettering.
        body=[(0,64),(8,50),(17,54),(36,43),(48,45),(51,53),(44,65),(48,71),(57,72),(60,85),(50,94),(34,91),(21,103),(5,112)]
        d.polygon([(f(x),y) for x,y in body],fill=GOLD)
        d.line([(f(31),78),(f(88),26)],fill=GOLD,width=12)
        d.polygon([(f(x),y) for x,y in [(82,28),(92,13),(104,10),(101,24),(91,33)]],fill=GOLD)
        for k in (0,3): d.line([(f(32+k),79),(f(93+k),21)],fill=(149,110,55),width=1)
        for x,y in [(12,32),(29,24),(54,30),(79,69),(90,82),(102,98)]: stud(d,f(x),y,3)
    try: font=ImageFont.truetype("georgiab.ttf",28)
    except OSError: font=ImageFont.load_default(size=28)
    d.text((139,52),"THE",font=font,anchor="mm",fill=RED,stroke_width=1,stroke_fill=(230,185,99))
    d.text((139,80),"KING",font=font,anchor="mm",fill=RED,stroke_width=1,stroke_fill=(230,185,99))
    d.line([(1,110),(65,104),(139,114),(214,104),(277,110)],fill=RED,width=3)
    return img


def trouser_panel(kind, scale=1):
    """An unwrapped leg from waistband to hem, with the join at the inseam."""
    king = kind=="king"
    width,height = (128,76) if king else (278,116)
    a,l = np.indices((height*scale,width*scale),dtype=float)/scale
    length=(l-(6 if king else 9))/(113 if king else 259)
    ring=(a-(5 if king else 8))/(62 if king else 99)
    ring=np.clip(ring,0,1)
    # Front and back are separate portions of the tube. The outseam runs down
    # the middle of the swatch, so no dye or piping crosses the inward join.
    turn=ring*(2*pi)
    daylight=np.cos(turn-pi/2)
    crease=np.exp(-((ring-.245-.012*np.sin(length*5))/.033)**2)
    back_crease=np.exp(-((ring-.755)/.050)**2)
    shade=2.7*daylight + (7 if kind=="president" else 3)*crease + 2*back_crease
    for at,slant,amplitude in ((.09,.042,3),(.36,.04,3),(.51,-.048,5),(.60,.035,6),(.85,-.035,7),(.93,.05,7)):
        d=length-at-slant*np.sin(turn+.38)
        shade+=(np.exp(-((d-.017)/.021)**2)-.68*np.exp(-(d/.021)**2))*amplitude*(.72+.28*np.cos(turn)**2)
    cloth_color={"jacket":(63,94,122),"president":(33,72,117),"king":IVORY}[kind]
    if kind=="jacket":
        shade+=8*np.exp(-((length-.33)/.27)**2)*np.maximum(daylight,0)+2*np.sin((2*l+a)*1.61)
    colors=np.array(cloth_color)+shade[:,:,None]*[.86,.99,1.08]
    img=Image.fromarray(np.clip(colors,0,255).astype(np.uint8))
    d=ImageDraw.Draw(img)
    def xy(y,r):
        return (round(scale*((6+113*y) if king else (9+259*y))),round(scale*((5+62*r) if king else (8+99*r))))
    def stitch(points,color,weight=1):
        d.line([xy(y,r) for y,r in points],fill=color,width=max(1,round(weight*scale)),joint="curve")
    if kind=="jacket":
        for y in (.025,.086):
            stitch([(y,r/20) for r in range(21)],(39,62,79))
            stitch([(y+.008,r/20) for r in range(21)],(106,120,123),.62)
        stitch([(.085,.23),(.112,.25),(.142,.32),(.153,.41),(.15,.48)],(42,64,78),1.4)
        stitch([(.093,.23),(.118,.26),(.149,.32),(.161,.41),(.158,.48)],(120,132,131),.70)
        pocket=[(.14,.59),(.145,.78),(.275,.81),(.315,.71),(.276,.605),(.14,.59)]
        stitch(pocket,(44,67,83),1.7)
        stitch([(.154,.61),(.158,.766),(.266,.792),(.297,.71),(.265,.62)],(111,124,125),.67)
        for r in (.18,.47,.83):
            stitch([(.015,r),(.094,r)],(40,62,79),2.8)
            stitch([(.016,r+.009),(.09,r+.009)],(94,114,125),.7)
        stitch([(.088,.49),(.98,.50)],(54,78,95),1.4)
        stitch([(.088,.50),(.98,.51)],(102,116,122),.7)
    elif king:
        stitch([(-.06,.5),(1.08,.5)],RED,2.6)
        for step in range(4,101,9):
            x,y=xy(step/100,.5)
            stud(d,x,y,max(1,round(1.7*scale)))
    else:
        stitch([(.083,.36),(.181,.47)],(26,55,86),.85)
    return img.transpose(Image.Transpose.TRANSPOSE) if king else img


def join_jacket_panels(image):
    # Front-left meets back-right and vice versa. Give both UV borders the
    # same leather grain and fold heights before tapering into the panels.
    pixels=np.array(image.convert("RGB"))
    half=pixels.shape[1]//2
    scale=half/256
    edge=round(3*scale); last=round(251*scale)
    width=round(38*scale)
    d=np.arange(width)
    t=np.clip((d-3*scale)/(width-3*scale),0,1)
    mix=(.5*(1-t*t*(3-2*t)))[None,:,None]
    for front,back in ((edge+d,half+last-d),(last-d,half+edge+d)):
        f=pixels[:half,front].astype(np.float32)
        b=pixels[:half,back].astype(np.float32)
        pixels[:half,front]=np.rint(f+(b-f)*mix).astype(np.uint8)
        pixels[:half,back]=np.rint(b+(f-b)*mix).astype(np.uint8)
    for offset in (0,half):
        pixels[:half,offset:offset+edge]=pixels[:half,offset+edge:offset+edge+1]
        pixels[:half,offset+last+1:offset+half]=pixels[:half,offset+last:offset+last+1]
    return Image.fromarray(pixels)


def atlas(kind):
    ash=ROOT/"game/ANM/ASH.XBD"
    img=Image.new("RGB",(512,512),BASE[kind])
    img.paste(chest(kind,True),(0,0))
    img.paste(chest(kind,False),(256,0))
    legs=np.asarray(indexed_art(ash,index=0)).astype(float)
    y,x=np.indices(legs.shape[:2])
    lum=legs@np.array([.30,.58,.12])
    cloth_area=(x<75)&(y>=10)
    if kind=="king":
        legs[cloth_area]=np.clip(np.array(IVORY)+(lum[cloth_area,None]-72)*.78,0,255)
        legs[(x<78)&(y<10)]=RED
    elif kind=="jacket":
        # Indigo keeps the disc's knee folds; add twill and thigh abrasion.
        light=(lum-61)*.81+4*np.sin((2*x+y)*2.09)+8*np.exp(-((x-43)/17)**2)
        legs[cloth_area]=np.clip(np.array((67,101,131))+light[cloth_area,None]*[.84,.99,1.09],2,241)
    leg_tile=Image.fromarray(legs.astype(np.uint8))
    if kind=="king":
        leg_tile.paste(trouser_panel(kind),(0,0))
    img.paste(leg_tile,(3,259))
    img.paste(indexed_art(ash,index=1),(134,259))
    sleeve=garment((248,126),kind,56,sleeve=True)
    d=ImageDraw.Draw(sleeve)
    if kind=="king":
        for yy in (18,102):
            d.line([(0,yy),(245,yy)],fill=GOLD,width=2)
            for xx in range(12,244,23): stud(d,xx,yy,4)
        d.rectangle((215,0,221,125),fill=RED)
    else:
        if kind=="jacket":
            d.line([(9,117),(91,113),(148,116),(225,110)],fill=(83,90,98),width=2)
            d.line([(220,0),(219,126)],fill=(12,14,20),width=5)
            d.line([(224,0),(224,126)],fill=(72,78,83),width=2)
        else:
            for xx in (227,233): d.line([(xx,0),(xx,125)],fill=(22,50,82),width=2)
    if kind=="president":
        sleeve=campaign_cloth(sleeve.size,"sleeve")
        d=ImageDraw.Draw(sleeve)
        d.line([(236,0),(236,sleeve.height)],fill=(23,47,77),width=2)
        d.rectangle((240,0,sleeve.width,sleeve.height),fill=(213,221,217))
    img.paste(sleeve,(264,258))
    if kind=="king": img.paste(mantle(),(2,393))
    if kind in ("president","jacket"): img.paste(trouser_panel(kind),(2,393))
    lower=cloth((224,119),BASE[kind],35)
    d=ImageDraw.Draw(lower)
    if kind in ("president","jacket"):
        sy,sx=np.indices((119,224))
        # Polished black Oxford toe, cap seam, throat and dark sole.
        toe=26*np.exp(-((sx-83)/51)**2-((sy-27)/18)**2)
        grain=np.random.default_rng(37).normal(0,.7,sx.shape)
        upper=[13,16,20] if kind=="president" else [40,32,28]
        lower=Image.fromarray(np.clip(np.array(upper)+(toe+grain)[:,:,None],3,90).astype(np.uint8))
        d=ImageDraw.Draw(lower)
        d.arc((3,4,222,66),13,166,fill=(45,49,54),width=2)
        for yy in (68,76,84,92): d.line([(78,yy),(140,yy+5)],fill=(46,47,50),width=3)
        d.rectangle((0,113,223,118),fill=(12,13,15))
    elif kind=="king":
        for yy in (7,16,94,109): d.line([(0,yy),(223,yy)],fill=RED if yy in (7,109) else GOLD,width=4)
        for xx in range(10,223,19): stud(d,xx,48,5)
    img.paste(lower,(285,391))
    return join_jacket_panels(img) if kind=="jacket" else img


def silver():
    raw,_=hand_prop(ROOT/"game/gfx/Guns.xmf",b"chsw")
    n=struct.unpack_from("<I",raw)[0]
    rgb=np.frombuffer(raw[4:],np.uint8).reshape(n,n,4)[:,:,[2,1,0]].astype(float)
    yy,xx=np.indices((n,n))
    l=rgb@np.array([.38,.48,.14])
    # Preserve molded vents and grip recesses while brightening the worn steel panels.
    value=np.interp(l,[0,18,35,58,82,116,165,255],[5,13,25,45,67,98,155,221])
    x,y=xx/n,yy/n
    casing=(rgb[:,:,0]>rgb[:,:,2]+4)&(l>13)&(x<.635)
    guide=((x-.705)/.049)**2+(np.minimum(0,y-.382)/.054)**2<1
    guide&=y>.323
    value=np.where(casing,115+.81*l+29*np.cos(16*x+9*y)+25*np.exp(-((x-.42*y-.23)/.070)**2),value)
    value=np.where(guide,150+.32*l+43*np.cos((x-.66)*34)+14*np.sin(12*y),value)
    grain=(2*np.sin(yy*1.7)+5*np.sin(xx*.095+yy*.033))*(value/210)
    return Image.fromarray(np.clip((value+grain)[:,:,None]*[.89,.98,1.04]+[3,3,4],0,255).astype(np.uint8))


def write(name,img,size,marker=0):
    img=img.resize((size,size),R)
    master=img.quantize(colors=254,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
    rgb=master.getpalette()
    pal=bytearray(bytes(channel for i in range(254) for channel in (*rgb[i*3:i*3+3],255)))
    # Unused palette entries identify the wardrobe finishes at upload.
    pal.extend(bytes([71,67,marker,255,83,72,78,255]))
    header=bytearray((ART/"medieval-ash.dds").read_bytes()[:128])
    struct.pack_into("<3I",header,12,size,size,size)
    mips=[master.tobytes()]
    for level in range(1,7):
        n=size>>level
        mips.append(img.resize((n,n),R).quantize(palette=master,dither=Image.Dither.NONE).tobytes())
    (ART/(name+".dds")).write_bytes(header+pal+b"".join(mips))


if __name__=="__main__":
    for name in BASE: write("comic-"+name,atlas(name),256,{"jacket":7,"king":6}.get(name,0))
    write("comic-silver",silver(),128,5)
