"""Bake the soot and broken resin edge onto the actual trophy mesh's UVs."""
from functools import lru_cache
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
from crystal_lake_mask import broken_faceplate

ROOT=Path(__file__).resolve().parents[1]
ART=ROOT/"media/costumes"


@lru_cache(maxsize=1)
def fracture_uv():
    _,_,edges=broken_faceplate(ART/"jason-mask-shell.obj")
    points=sorted({tuple(round(n,7) for n in uv) for edge in edges for uv in edge})
    return np.array(points).T


def scorched(image):
    size=image.width
    u,v=fracture_uv()
    y,x=np.mgrid[:size,:size]
    x=(x+.5)/size; y=(y+.5)/size
    lip=np.interp(x[0],u,v)
    distance=lip[None,:]-y
    rng=np.random.default_rng(3226)
    def noise(n):
        tile=Image.fromarray(rng.integers(0,256,(n,n),dtype=np.uint8))
        return np.asarray(tile.resize(image.size,Image.Resampling.BICUBIC),dtype=float)/255
    coarse=noise(41); grit=noise(220)
    coverage=np.clip((.060+.032*coarse+.017*grit-distance)/.059,0,1)
    coverage*=np.clip((x-u.min()+.008)/.016,0,1)*np.clip((u.max()+.008-x)/.016,0,1)
    # Black pits and warm resin show through the dirty margin left on the cream paint.
    base=np.asarray(image.convert("RGB"),dtype=float)
    pigment=(.57*coarse+.43*grit)[:,:,None]
    burned=np.array([15,16,15])+pigment*[49,36,23]
    base=base*(1-coverage[:,:,None])+burned*coverage[:,:,None]
    specks=(grit>.72)&(distance>.006)&(distance<.086*coarse)&(coverage>.1)
    base[specks]*=.52
    resin=np.clip(1-np.abs(distance-.004)/.005,0,1)*np.clip((grit-.54)*3.5,0,.72)*coverage
    base=base*(1-resin[:,:,None])+np.array([159,110,66])*resin[:,:,None]
    result=Image.fromarray(np.clip(base,0,255).astype(np.uint8))
    draw=ImageDraw.Draw(result)
    for col,rise,bend in ((.241,.065,.019),(.315,.038,-.013),(.427,.045,.012),(.583,.046,-.013),(.714,.057,.014),(.771,.037,-.008)):
        start=np.interp(col,u,v)-.008
        pts=[(col,start),(col+bend*.22,start-rise*.30),(col+bend*.09,start-rise*.48),
             (col+bend*.82,start-rise*.78),(col+bend,start-rise)]
        draw.line([(round(a*size),round(b*size)) for a,b in pts],fill=(49,42,32),width=max(1,round(size*.0018)))
    # Interior wall of the fracture, in an unused island below the temple strap.
    for row in range(round(size*.70),round(size*.87)):
        shade=round(32+48*(.87-row/size)/.17)
        draw.line((round(.015*size),row,round(.052*size),row),fill=(shade,round(shade*.76),round(shade*.55)))
    return result


if __name__=="__main__":
    from paint_comic_costumes import write
    data=(ART/"jason-mask.dds").read_bytes()
    palette=np.frombuffer(data,np.uint8,1024,128).reshape(256,4)
    indices=np.frombuffer(data,np.uint8,256*256,1152).reshape(256,256)
    write("crystal-mask",scorched(Image.fromarray(palette[indices,:3])),256)
