"""Bake the S-Mart uniform DDS from Ash's disc fabrics and the smrt inventory pickup."""

from pathlib import Path
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "media/costumes"


def indexed_art(path, *, pickup=None, index=0):
    data = path.read_bytes()
    word = lambda at: struct.unpack_from("<I",data,at)[0]
    obj = 40+word(20)
    mat = obj+word(24)
    tex = mat+word(28)
    fx = tex+word(32)
    if pickup:
        objrec = next(obj+4+76*i for i in range(word(8)) if data[obj+36+76*i:obj+40+76*i]==pickup)
        index = (word(mat+word(obj+word(objrec)+24)+8)-4)//16
    record = tex+4+16*index
    desc = tex+word(record+4)
    fmt = word(desc+12)
    assert (fmt>>8)&127 == 11
    width, height = 1<<((fmt>>20)&15), 1<<((fmt>>24)&15)
    palette = fx+word(tex+word(record+8)+4)
    colors = np.frombuffer(data,dtype=np.uint8,count=1024,offset=palette).reshape(256,4)[:,[2,1,0]]
    pixels = np.frombuffer(data,dtype=np.uint8,count=width*height,offset=fx+word(desc+4))
    side = min(width,height)
    table = np.array([sum(((i>>bit)&1)<<(2*bit) for bit in range(side.bit_length())) for i in range(side)])
    y,x = np.indices((height,width))
    return Image.fromarray(colors[pixels[(table[x%side]|(table[y%side]<<1))+(x//side+y//side)*side**2]])


def cloth(size, rgb, seed):
    y,x = np.indices((size[1],size[0]))
    rng = np.random.default_rng(seed)
    broad = 3*np.sin(x*.14+1.6*np.sin(y*.023)) + 2.1*np.sin(y*.064+x*.035)
    weave = .95*((x%2)*2-1) + .65*((y%2)*2-1) + rng.normal(0,.9,x.shape)
    return Image.fromarray(np.clip(np.array(rgb)+(broad+weave)[:,:,None],0,255).astype(np.uint8))


def hair_mask(image):
    # The retail atlas has one crown island above the eye and temple hair
    # wrapped around the ears. Isolate them from eyes, stubble and skin.
    polygon=[(0,268),(124,232),(206,213),(400,214),(542,225),(639,260),(639,550),
             (604,531),(572,510),(550,487),(553,431),(540,398),(517,381),(496,383),
             (480,413),(459,414),(435,380),(428,321),(403,279),(359,284),(326,299),
             (286,285),(248,281),(222,291),(217,324),(210,366),(196,385),(166,406),
             (149,410),(143,389),(131,378),(111,387),(96,407),(88,438),(86,478),(74,510),(0,550)]
    side=image.width
    mask=Image.new("L",image.size,0)
    draw=ImageDraw.Draw(mask)
    draw.polygon([(x*side/640,y*side/640) for x,y in polygon],fill=255)
    draw.polygon([(x*side/640,y*side/640) for x,y in [(0,0),(100,0),(113,57),(103,117),(97,178),(0,182)]],fill=255)
    mask=mask.filter(ImageFilter.GaussianBlur(max(.6,side/230)))
    pixels=np.asarray(image,dtype=float)
    skin=np.clip((52-(pixels[:,:,0]-pixels[:,:,1]))/23,0,1)
    return Image.fromarray(np.rint(np.asarray(mask)*skin).astype(np.uint8))


def smart_fabrics(canvas):
    # The atlas shares a free strip beneath the disc trouser and hand islands.
    # Give the smock hem, belt and holster separate UVs and padded colours.
    h,w=114,161
    yy,xx=np.indices((h,w))
    t=yy/(h-1); angle=(xx-1)/(w-3)*2*np.pi
    gather=(6*np.sin(9*angle+1.8*t)+3*np.sin(15*angle-t))*np.exp(-1.7*t)
    drape=3*np.cos(5*angle-2*t)+.9*np.sin(31*angle+t)
    fabric=np.asarray(cloth((w,h),(122,150,185),94),dtype=float)+(gather+drape)[:,:,None]
    folds=9*np.cos(6*angle+1.2*t)+6*np.sin(10*angle-1.7*t)+3*np.cos(17*angle+.6*t)
    for center,lean in ((.16,-.043),(.29,.025),(.38,-.032),(.55,.025),(.72,-.046),(.84,.030)):
        dx=xx/(w-1)-center-lean*t
        folds+=10*np.exp(-((dx+.015)/.013)**2)-16*np.exp(-(dx/.010)**2)
    folds-=12*np.exp(-((t-.17)/.15)**2)
    folds-=16*np.exp(-((xx-80.8)/1.0)**2)+3*np.exp(-((xx-83.5)/1.15)**2)
    fabric+=folds[:,:,None]*[.81,.95,1.02]
    hem=Image.fromarray(np.clip(fabric,0,255).astype(np.uint8))
    d=ImageDraw.Draw(hem)
    d.line([(0,107),(160,107)],fill=(109,132,159))
    canvas.paste(hem,(2,394))
    leather=cloth((88,31),(105,61,37),125)
    d=ImageDraw.Draw(leather)
    for y in (4,25):
        d.line((0,y,87,y),fill=(72,43,29))
        for x in range(-2,88,5): d.line((x,y+1,x+2,y+1),fill=(154,100,62))
    canvas.paste(leather,(165,395))
    canvas.paste((182,157,111),(167,432,249,452))
    sheath=cloth((88,55),(99,54,31),20)
    d=ImageDraw.Draw(sheath)
    for x in (7,80):
        d.line((x,0,x,54),fill=(60,34,24),width=2)
        for y in range(0,55,4): d.line((x+1,y,x+1,y+1),fill=(162,106,66))
    d.line((0,4,87,4),fill=(61,35,24),width=3)
    canvas.paste(sheath,(165,454))


def bake():
    ash = ROOT/"game/ANM/ASH.XBD"
    legs = np.array(indexed_art(ash,index=0))
    arms = indexed_art(ash,index=1)
    badge = indexed_art(ROOT/"game/gfx/Pickups.XMF",pickup=b"smrt")
    # The keychain shares the inventory atlas. Keep the store badge and its original lettering.
    mask = Image.new("L",badge.size)
    ImageDraw.Draw(mask).polygon([(3,16),(6,12),(18,11),(25,4),(36,1),(45,5),(70,7),
                                 (104,11),(122,14),(126,17),(124,52),(101,54),
                                 (96,60),(40,62),(29,58),(17,29),(13,24),(4,24)],fill=255)
    badge.putalpha(mask)
    canvas = Image.new("RGB",(512,512),(87,107,143))
    ink,red,navy = (61,82,116),(153,42,41),(35,46,65)

    def shirt(front):
        base=np.asarray(cloth((256,256),(122,151,190),3 if front else 7),dtype=float)
        y,x=np.indices((256,256))
        folds=np.zeros((256,256))
        for edge in (x,255-x):
            for origin,slope,reach in ((58,.43,40),(101,.34,64),(134,-.20,44),(168,.26,60),(210,-.22,95)):
                crease=y-origin-slope*edge-3*np.sin(edge/27+origin)
                taper=np.exp(-(edge/reach)**2)
                folds+=taper*(8*np.exp(-((crease+5)/5)**2)-15*np.exp(-(crease/4)**2))
        folds+=np.clip((y-130)/100,0,1)*(4*np.sin(x*.091+y*.018)+3*np.sin(x*.16-y*.03))
        panel=Image.fromarray(np.clip(base+folds[:,:,None],0,255).astype(np.uint8))
        d=ImageDraw.Draw(panel)
        if front:
            d.polygon([(68,0),(190,0),(132,135)],fill=navy)
            # Navy shirt collar and the striped housewares tie beneath the open smock.
            d.polygon([(72,0),(123,13),(108,36),(95,25)],fill=(55,65,85))
            d.polygon([(184,0),(132,13),(144,36),(162,19)],fill=(52,62,82))
            tie=Image.new("RGB",panel.size,(32,33,44));td=ImageDraw.Draw(tie)
            for yy in range(-30,155,19):
                td.line([(100,yy),(151,yy+31)],fill=(151,58,54),width=3)
                td.line([(100,yy+4),(151,yy+35)],fill=(199,195,177),width=2)
            tm=Image.new("L",panel.size)
            ImageDraw.Draw(tm).polygon([(122,16),(136,16),(134,31),(141,107),(132,127),(121,103),(126,31)],fill=255)
            panel.paste(tie,(0,0),tm)
            for pts in [[(65,0),(88,5),(119,56),(100,46),(91,59),(62,21)],
                        [(191,0),(169,5),(137,56),(156,46),(165,59),(194,21)]]:
                d.polygon(pts,fill=(142,169,205))
                d.line(pts[1:],fill=red,width=2)
            d.line([(99,47),(132,135),(128,246)],fill=ink,width=2)
            d.line([(155,47),(132,135),(132,246)],fill=(161,180,206),width=2)
            for yy in (148,177,205):
                d.ellipse((128,yy,131,yy+3),fill=(71,88,108))
            # Card and red pen peeking over a sewn breast pocket.
            d.rounded_rectangle((165,69,214,96),radius=2,fill=(222,220,201),outline=(77,86,95))
            panel.paste(badge.crop((20,3,122,20)).convert("RGB").resize((34,7),Image.Resampling.LANCZOS),(171,74))
            d.line([(211,63),(207,91)],fill=(131,39,34),width=3)
            d.polygon([(159,87),(222,87),(218,124),(186,130),(161,124)],fill=(117,146,184))
            d.line([(159,87),(222,87)],fill=red,width=2)
            d.line([(161,90),(163,122),(186,128),(216,123),(219,90)],fill=(92,117,148))
            label=badge.crop((2,0,127,63)).resize((59,30),Image.Resampling.LANCZOS)
            panel.paste(label,(37,70),label)
        else:
            d.line([(3,52),(60,58),(127,60),(196,57),(252,52)],fill=(104,128,159),width=2)
            d.line([(64,0),(91,20),(165,20),(189,0)],fill=red,width=2)

        # Worn diagonal shotgun sling, with a stitched edge and a brass slide.
        top,bottom=((217,0),(52,255)) if front else ((39,0),(201,255))
        d.line([top,bottom],fill=(57,44,40),width=15)
        d.line([top,bottom],fill=(110,75,55),width=11)
        d.line([(top[0]-4,2),(bottom[0]-4,255)],fill=(147,106,78),width=1)
        if front:
            d.line([(135,114),(146,121),(139,132),(128,125),(135,114)],fill=(195,169,114),width=3)
        return panel

    canvas.paste(shirt(True),(0,0));canvas.paste(shirt(False),(256,0))
    # Retain the folds in the retail trousers as well as the boots, belt, and scabbard.
    y,x=np.indices(legs.shape[:2])
    area=(x<78)&(y>=10)
    luma=legs@np.array([.30,.58,.12])
    legs[area]=np.clip(luma[area,None]*np.array([.58,.62,.68])+[9,10,13],0,255).astype(np.uint8)
    canvas.paste(Image.fromarray(legs),(3,263));canvas.paste(arms,(135,263))
    sleeve=cloth((244,248),(45,56,80),13)
    sleeve.paste(cloth((104,248),(120,150,191),14),(0,0))
    d=ImageDraw.Draw(sleeve)
    for xx,col,width in [(103,(85,106,140),3),(106,red,3),(108,(90,44,50),1),
                         (202,(51,64,86),3),(225,(30,41,59),2)]:
        d.line([(xx,0),(xx,247)],fill=col,width=width)
    canvas.paste(sleeve,(268,262))

    smart_fabrics(canvas)
    from paint_comic_costumes import join_jacket_panels
    canvas=join_jacket_panels(canvas)
    master=canvas.quantize(colors=256,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
    rgb=master.getpalette()
    palette=bytes(channel for j in range(256) for channel in (*rgb[j*3:j*3+3],255))
    header=(ART/"medieval-ash.dds").read_bytes()[:128]
    chain=[master.tobytes()]
    for k in range(1,7):
        mip=canvas.resize((512>>k,512>>k),Image.Resampling.LANCZOS)
        chain.append(mip.quantize(palette=master,dither=Image.Dither.NONE).tobytes())
    (ART/"smart-uniform.dds").write_bytes(header+palette+b"".join(chain))


if __name__ == "__main__":
    bake()
    from paint_comic_costumes import write
    # The base art setting uses the retail head palette with a darker groom.
    base=indexed_art(ROOT/"game/ANM/ASH.XBD",index=2)
    colour=np.asarray(base,dtype=float)
    dark=Image.fromarray(np.clip(colour*[.73,.76,.79]+[2,2,2],0,255).astype(np.uint8))
    write("smart-head",Image.composite(dark,base,hair_mask(base)),128,8)
