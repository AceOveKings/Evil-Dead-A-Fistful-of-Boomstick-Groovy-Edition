"""Bake PC wardrobe textures from the disc UVs and the unquantized comic artwork."""

from functools import lru_cache
from pathlib import Path
import struct
import numpy as np
from PIL import Image, ImageFilter, ImageOps
from paint_comic_costumes import atlas, silver, trouser_panel, join_jacket_panels, campaign_cloth, campaign_front
from paint_smart_uniform import indexed_art, hair_mask
from paint_crystal_mask import scorched

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / "media/costumes/wardrobe-detail.bin"
# Slot 11 already contains Ashley's 1024-square body. The four Deadite originals
# provide the density reference and remain as painted.
SIZES = {0:512, 1:512, 2:1024, 3:512, 4:1024, 10:1024, 12:1024, 13:1024,
         14:512, 15:1024, 16:1024, 17:1024, 18:1024, 19:256, 20:1024, 21:1024}
RECORD = struct.Struct("<7I")


ART = Path(__file__).resolve().parent / "wardrobe_art"
R = Image.Resampling.LANCZOS
ARCHIVE = {4:"medieval", 10:"ashley-clothes", 12:"ashley-face", 13:"hockey-mask"}

@lru_cache(maxsize=None)
def master(name):
    with Image.open(ART / (name+".webp")) as image:
        return image.convert("RGB")

def quarter(sheet, i):
    width,height=sheet.size
    return sheet.crop((width*(i%2)//2,height*(i//2)//2,
                       width*(i%2+1)//2,height*(i//2+1)//2))

def as_rgb(a):
    return Image.fromarray(np.clip(a,0,255).astype(np.uint8))

def area(image, box):
    """Crop with normalized coordinates so painted masters can be replaced at any size."""
    w,h=image.size
    return image.crop(tuple(round(t*s) for t,s in zip(box,(w,h,w,h))))

def cloth_relief(base, fabric, strength):
    """Transfer the painted folds and weave without changing the recipient's dye or graphics."""
    fabric=fabric.convert("L").resize(base.size,R)
    light=np.asarray(fabric,dtype=np.float32)
    soft=np.asarray(fabric.filter(ImageFilter.GaussianBlur(max(3,min(base.size)/18))),dtype=np.float32)
    relief=np.clip(light-soft,-27,30)+.24*np.clip(soft-np.median(soft),-33,33)
    color=np.asarray(base,dtype=np.float32)
    return as_rgb(color+strength*relief[:,:,None])

def tailored_trousers(kind):
    # Lay the painted fabric around the same leg tube as the pockets and trim.
    # Work upright, then transpose to the native packing of the longer panels.
    king = kind == "king"
    panel = trouser_panel(kind, 2)
    if not king:
        panel = panel.transpose(Image.Transpose.TRANSPOSE)
    left, top, width, height = (10, 12, 124, 226) if king else (16, 18, 198, 518)
    fabric = master("ashley-trousers").convert("L").resize((width + 1, height + 1), R)
    light = np.asarray(fabric, dtype=np.float32)
    broad = np.asarray(fabric.filter(ImageFilter.GaussianBlur(width * .075)), dtype=np.float32)
    folds = (light - broad) + .35 * (broad - np.median(broad))

    v, u = np.mgrid[0:height + 1, 0:width + 1]
    length, around = v / height, u / width
    # The comic jeans retain their own yoke and pocket stitching. Wool and
    # ivory stage cloth bunch mainly around the knees and over the shoes.
    pocket_fade = np.clip((length - .25) / .12, 0, 1)
    seam_fade = np.clip(np.minimum(around, 1 - around) / .045, 0, 1)
    knees = np.exp(-((length - .54) / .16) ** 2)
    cuffs = np.exp(-((length - .90) / .18) ** 2)
    if kind == "jacket":
        weight = 1.70
    elif king:
        weight = .48 + .67 * knees + .95 * cuffs
    else:
        weight = .38 + .71 * knees + .92 * cuffs
    shade = folds * pocket_fade * seam_fade * weight
    # Extend the footprint into the gutter for mip sampling along the inseam.
    shade = np.pad(shade, ((top, panel.height-top-height-1),
                            (left, panel.width-left-width-1)), mode="edge")
    result = as_rgb(np.asarray(panel, dtype=np.float32) + shade[:, :, None])
    return result if king else result.transpose(Image.Transpose.TRANSPOSE)


def garment_detail(image,slot):
    side=SIZES[slot]
    result=image.convert("RGB").resize((side,side),R)
    front=quarter(master("outerwear"),{16:0,17:1,18:2,15:3}[slot])
    # The front design is continuous across the retail torso UV. All pieces
    # sewn to the back and sleeves keep their own seams and material colors.
    front=front.resize((side//2,side//2),R)
    if slot==18:
        front=campaign_front(campaign_cloth(front.size,"body"))
    if slot==15:
        # Use the actual pickup badge, including Ash's photograph and name strip.
        native=image.crop((37,70,96,100)).resize((118,60),R)
        mask=Image.new("L",native.size,255)
        mask=ImageOps.expand(mask,border=6,fill=0).filter(ImageFilter.GaussianBlur(3)).crop((6,6,124,66))
        front.paste(native,(74,140),mask)
    result.paste(front,(0,0))
    # A clear swatch from the outer jacket carries its grain around the shoulders.
    side_cloth=area(front,(.80,.28,.99,.47) if slot!=17 else (.69,.54,.95,.76))
    if slot==15:
        side_cloth=area(front,(.55,.72,.65,.87))
    reflected=Image.new("RGB",(side_cloth.width*2,side_cloth.height*2))
    reflected.paste(side_cloth,(0,0))
    reflected.paste(ImageOps.mirror(side_cloth),(side_cloth.width,0))
    reflected.paste(ImageOps.flip(reflected.crop((0,0,reflected.width,side_cloth.height))),(0,side_cloth.height))
    def layer(box,sample,weight):
        result.paste(cloth_relief(result.crop(box),sample,weight),box[:2])
    if slot!=18:
        strength=.40 if slot==15 else .85
        layer((512,0,1024,512),reflected,strength)
        layer((536,524,1024,1024) if slot==15 else (528,516,1024,768),reflected.transpose(Image.Transpose.TRANSPOSE),.40 if slot==15 else .86)
    legs=quarter(master("ash"),2)
    arms=quarter(master("ash"),3).resize((256,256),R)
    result.paste(arms,(270,526) if slot==15 else (268,518))
    # The original pants, holster and shoe UVs are only used within these islands.
    xy=(6,526) if slot==15 else (6,518)
    base_leg=(xy[0],xy[1],xy[0]+256,xy[1]+256)
    detailed_legs=cloth_relief(result.crop(base_leg),legs,.83)
    if slot==17:
        result.paste(detailed_legs.crop((152,0,256,256)),(xy[0]+152,xy[1]))
    else:
        result.paste(detailed_legs,xy)
    if slot==17:
        result.paste(tailored_trousers("king"),(6,518))
        layer((4,786,560,1018),reflected,.50)
    elif slot in (16,18):
        result.paste(tailored_trousers("jacket" if slot==16 else "president"),(4,786))
    return join_jacket_panels(result) if slot in (15,16) else result

def refined_art(image,slot):
    size=SIZES[slot]
    if slot in (0,1,2,3):
        return quarter(master("ash"),{2:0,3:1,0:2,1:3}[slot]).resize((size,size),R)
    if slot==20:
        face=quarter(master("ash"),0).resize((size,size),R)
        groom=master("smart-hair").resize(face.size,R)
        return Image.composite(groom,face,hair_mask(face))
    if slot==13:
        return scorched(master("hockey-mask").resize((size,size),R))
    if slot in ARCHIVE:
        # Recover the original brushwork before palette quantization. Keep the
        # game's final color grade, including Ashley's hair/skin adjustments.
        paint=master(ARCHIVE[slot]).resize((size,size),R)
        base=image.resize((size,size),R)
        radius=size/85
        difference=np.asarray(base.filter(ImageFilter.GaussianBlur(radius)),dtype=np.float32)-np.asarray(paint.filter(ImageFilter.GaussianBlur(radius)),dtype=np.float32)
        result=as_rgb(np.asarray(paint,dtype=np.float32)+difference*.90)
        if slot==10:
            pants=master("ashley-trousers").resize((size//2,size//2),R)
            # The game's character lighting darkens work cloth. Retain readable
            # diagonal weave, pocket edges and worn knees under that lighting.
            dye=np.asarray(pants,dtype=np.float32)
            value=dye @ np.array([.30,.57,.13],dtype=np.float32)
            grade=np.interp(value,[0,19,36,57,81,116,180,255],[9,27,48,78,109,143,199,255])
            result.paste(as_rgb(grade[:,:,None]+.90*(dye-value[:,:,None])),(0,size//2))
        return result
    if slot in (15,16,17,18):
        return garment_detail(image,slot)
    result=image.resize((size,size),R)
    if slot==14:
        # Elm Street trophy swatches: felt, hatband, glove hide, copper and blades.
        hide=area(quarter(master("ash"),2),(.64,.39,.87,.57))
        steel=area(master("medieval"),(.05,.56,.34,.78))
        felt=area(quarter(master("outerwear"),2),(.80,.36,.97,.56))
        for i,sample in enumerate((felt,hide,hide,hide,steel,steel,steel,hide)):
            w,h=size//4,size//2
            x,y=i%4*w,i//4*h
            result.paste(cloth_relief(result.crop((x,y,x+w,y+h)),sample,.61),(x,y))
    return result

def fnv(data):
    result=2166136261
    for b in data: result=((result^b)*16777619)&0xffffffff
    return result


def load_detail():
    """Return BGRA art by its actual wardrobe material slot for the gallery bake."""
    with DEST.open("rb") as stream:
        magic,count=struct.unpack("<4sI",stream.read(8))
        assert magic==b"WDT1" and count<=22
        table=[RECORD.unpack(stream.read(RECORD.size)) for _ in range(count)]
        images={}
        for slot,_,_,_,_,size,offset in table:
            stream.seek(offset)
            images[slot]=Image.frombytes("RGBA",(size,size),stream.read(size*size*4),"raw","BGRA").convert("RGB")
        return images


def bake():
    package=ROOT/"game/ANM/AKT.XBD"
    data=package.read_bytes()
    word=lambda at:struct.unpack_from("<I",data,at)[0]
    tex=40+sum(word(k) for k in (20,24,28))
    fx=tex+word(32)
    assert word(16) in (20,21,22,25) and data[tex+320:tex+324]==b"CSIL"
    assert word(16)==20 or data[tex+336:tex+340]==b"SMHD"
    assert word(16)<22 or data[tex+352:tex+356]==b"DOOM"
    sizes={slot:side for slot,side in SIZES.items() if slot<word(16)}
    rows=[]
    out=DEST.with_suffix(".building")
    with out.open("wb") as stream:
        stream.write(struct.pack("<4sI",b"WDT1",len(sizes))+bytes(RECORD.size*len(sizes)))
        for slot,side in sizes.items():
            tag=tex+4+16*slot
            desc=tex+word(tag+4)
            native=1<<((word(desc+12)>>20)&15)
            src=fx+word(desc+4)
            pal=fx+word(tex+word(tag+8)+4)
            if slot==21:
                image=Image.open(ROOT/"tools/wardrobe_art/doom.webp").convert("RGB")
                assert image.size==(side,side)
            else:
                if slot in (16,17,18): art=atlas(("jacket","king","president")[slot-16])
                elif slot==19: art=silver()
                else: art=indexed_art(package,index=slot)
                image=refined_art(art,slot)
            rows.append((slot,native,word(src),word(src+native*native-4),fnv(data[pal:pal+1024]),side,stream.tell()))
            stream.write(image.convert("RGBA").tobytes("raw","BGRA"))
        stream.seek(8)
        for row in rows: stream.write(RECORD.pack(*row))
    out.replace(DEST)
    print("Wardrobe detail:",len(rows),"materials,",DEST.stat().st_size,"bytes")


if __name__=="__main__": bake()

