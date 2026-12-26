"""Bake the gilded materials for Hail to the King into native seven-mip P8.
Run once from the project root to regenerate the three checked-in materials.
"""
import math
import struct
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
from build_costume_preview import hand_prop

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'media/costumes'


def emit(name, diffuse, template):
    size = len(diffuse)
    header = (OUT/('comic-'+template+'.dds')).read_bytes()[:128]
    assert struct.unpack_from('<I',header,12)[0] == size
    rgb = Image.fromarray(np.uint8(np.clip(diffuse,0,255)))
    indexed = rgb.quantize(254, dither=Image.Dither.NONE)
    palette = np.full((256,4),255,np.uint8)
    palette[:254,:3] = np.asarray(indexed.getpalette()[:762],np.uint8).reshape(254,3)
    # Swizzled to BGRA at pack time. These two unused entries identify gilt.
    palette[254:] = [[0x47,0x43,6,255],[0x53,0x48,0x4e,255]]
    data = bytearray(header + palette.tobytes() + indexed.tobytes())
    for mip in range(1,7):
        side = size >> mip
        small = rgb.resize((side,side),Image.Resampling.BOX)
        data.extend(small.quantize(palette=indexed,dither=Image.Dither.NONE).tobytes())
    (OUT/('royal-'+name+'.dds')).write_bytes(data)


def shade(t, colors):
    return np.stack([np.interp(t,np.linspace(0,1,len(c)),c) for c in zip(*colors)],-1)


def weapon(prop):
    tex,_ = hand_prop(ROOT/'game/gfx/Guns.xmf',prop)
    w = struct.unpack_from('<I',tex)[0]
    p = np.frombuffer(tex,np.uint8,offset=4).reshape((w,w,4)).astype(float)
    b,g,r = p[:,:,0],p[:,:,1],p[:,:,2]
    y,x = np.mgrid[:w,:w]
    # Follow the player's exact factory UV islands. Retain recessed vents,
    # chain links and screws, and pick out the stock and blade in bright gold.
    if prop==b'chsw':
        mask = (r>b+5) | ((x>=169)&(x<=192)&(y>=83)) | ((y<74)&(x>=155))
        t = (.63*r+.28*g+.09*b)/182
        t += .12*np.cos(y*.12+x*.019)+.12*np.sin((x+y*.15)*.23)
        t += .14*((x>=169)&(x<=192)&(y>=83))
        t += .14*((x>160)&(y<74))
    else:
        mask = (y<90) | (x<86) | (x>89)
        t = (.69*r+.23*g+.08*b)/96
        t += .05*np.cos(x*.35)+.08*np.sin(y*.31+x*.095)
        t += .19*((x<86)&(y>=90))
    t = np.clip(.17+t*.84,0,1)
    gold = shade(t,[(43,20,6),(127,67,10),(218,140,28),(255,202,63),(255,245,166)])
    steel = shade((r+g+b)/415,[(16,12,10),(66,59,53),(177,162,134)])
    return np.where((mask & ((r+g+b)>27))[:,:,None],gold,steel)


def arms():
    # Sewn crown and a large illuminated A, with the left stroke shaped
    # like a saw chain. Readable in the over-the-shoulder gameplay camera.
    mask=Image.new('L',(312,512))
    pen=ImageDraw.Draw(mask)
    for margin,width in ((9,3),(22,2),(27,1)):
        pen.rounded_rectangle((margin,margin,311-margin,511-margin),5,outline=255,width=width)
    for i in range(20,495,14):
        for j in (16,295):
            pen.polygon([(j,i-4),(j+3,i),(j,i+4),(j-3,i)],255)
    for x in range(37,285,14):
        pen.line((x,492,x+5,497,x+10,492),255,2)
    pen.polygon([(86,135),(124,160),(156,107),(188,160),(226,135),
                 (207,188),(105,188)],255)
    for x,y,r in ((86,135,7),(226,135,7),(156,107,9)):
        pen.ellipse((x-r,y-r,x+r,y+r),255)
    pen.rounded_rectangle((104,193,208,202),4,255)
    for x in (126,156,186):
        pen.polygon([(x,164),(x+6,173),(x,182),(x-6,173)],0)
    pen.polygon([(56,354),(87,349),(148,215),(166,215),(228,349),
                 (253,354),(253,363),(171,363),(171,354),(195,349),
                 (149,251),(112,349),(134,354),(134,363),(56,363)],255)
    for i in range(12):
        x,y=89+i*5,339-i*10.9
        pen.polygon([(x,y),(x-9,y-5),(x+4,y-9)],255)
    pen.polygon([(74,279),(238,279),(225,293),(94,293)],255)
    pen.line((73,382,124,382,156,404,188,382,239,382),255,4)
    pen.polygon([(156,355),(167,373),(156,391),(145,373)],255)
    return np.array(mask)>0


def regalia():
    rng=np.random.default_rng(360)
    y,x=np.mgrid[:512,:512]
    grain=rng.normal(size=x.shape)
    weave=np.sin(x*2.6+y*1.65)+np.cos(x*1.3-y*2.4)
    satin=.53+.08*weave+.13*np.sin(x*.072+y*.012)+.075*np.cos(x*.141-y*.01)+.04*grain
    velvet=shade(satin,[(30,4,13),(81,4,19),(149,10,30),(209,26,40),(240,72,63)])
    t=.57+.055*weave+.15*np.sin(.077*x-.022*y)+.11*np.cos(y*.161)+.04*grain
    gilt=shade(t,[(82,41,9),(164,85,10),(233,151,28),(255,206,76),(255,245,165)])
    steel=shade(t,[(12,13,19),(36,36,44),(61,63,74),(105,109,117),(147,143,131)])
    out=velvet.copy()
    motif=arms()
    edge=np.logical_or.reduce([np.roll(motif,(j,i),(0,1)) for i in range(-2,3) for j in range(-2,3)])
    out[:,:312][edge]*=.35
    out[:,:312][motif]=gilt[:,:312][motif]
    def paint(top,end,source):
        out[top:end,312:]=source[top:end,312:]
    paint(0,152,gilt)
    # Chased, interlocking diamonds in the circlet band.
    knot=np.abs(np.abs(((x-316)/24)%2-1)-np.abs((y-120)/25))
    out[(x>312)&(y>=95)&(y<146)&(knot<.096)]*=.49
    paint(152,237,shade(t,[(36,2,15),(154,2,31),(249,38,70)]))
    out[152:237,409:]=steel[152:237,409:]*.55
    fur=.63+.16*grain+.11*np.cos(x*2.2+.2*y)+.07*np.sin(y/5)
    paint(237,331,shade(fur,[(65,42,31),(160,135,103),(237,219,180),(255,247,226)]))
    for i in range(24):
        xx,yy=rng.integers(315,509),rng.integers(242,324)
        out[((x-xx)**2+((y-yy)/2.3)**2)<5]*=.22
    paint(422,512,steel)
    for row in (340,412,433,502):
        paint(row-3,row+4,gilt)
        out[row+4:row+6,312:]*=.44
    for i in range(322,510,14):
        out[(x-i)**2+(y-442)**2<8]=[238,174,56]
    return out


if __name__=='__main__':
    emit('mantle',regalia(),'doom')
    emit('saw',weapon(b'chsw'),'king')
    emit('gun',weapon(b'sgun'),'silver')
