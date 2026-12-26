"""Hail to the King. Accessories use the native hero's bind pose and cape solver."""
import math
import struct
from comic_costumes import Mesh, bones
from doom_costume import (HEAD, CHEST, TAU, arm_skin,
                          plate_disc, profile, surface)

# Atlas swatches in texels, with a gutter for the console mips.
BANNER = (4, 4, 307, 507)
GOLD = (317, 5, 506, 84)
BAND = (317, 94, 506, 146)
GARNET = (317, 158, 402, 232)
ONYX = (416, 158, 506, 232)
ERMINE = (317, 242, 506, 326)
VELVET = (317, 336, 506, 417)
STEEL = (317, 427, 506, 507)


def coronet(mesh):
    # One high point over the nose. Lean the band slightly off level and
    # keep the brow clear of both the retail and the enhanced hairline.
    def point(u, rise, r):
        a = TAU*u
        x = .625*r*math.sin(a)
        z = .064 + .733*r*math.cos(a)
        return x,10.79 + rise - .085*x - .044*z,z

    def outside(u,v):
        return math.sin(TAU*u),0,math.cos(TAU*u)

    for bottom,top in ((-.015,.052),(.205,.265)):
        def rim(u,v):
            return point(u,bottom+(top-bottom)*v,1.01+.065*math.sin(v*math.pi))
        surface(mesh,48,4,rim,lambda u,v:HEAD,outside,GOLD)
    for i in range(8):
        u0 = i/8
        def panel(u,v):
            return point(u0+(u-.5)/8, .225*v, 1.012+.012*math.cos(v*TAU))
        surface(mesh,8,3,panel,lambda u,v:HEAD,lambda u,v:outside(u0+(u-.5)/8,v),BAND)
        def tip(u,v):
            peak = (.43 if i==0 else .35 if i%2==0 else .265)
            h = .23 + v*(.035+peak*(1-abs(2*u-1))**1.85)
            bevel = .032*math.sin(v*math.pi)
            return point(u0+(u-.5)/8, h, 1+(h-.23)*.29+bevel)
        surface(mesh,10,3,tip,lambda u,v:HEAD,lambda u,v:outside(u0+(u-.5)/8,v),GOLD)
        c,s = math.cos(TAU*u0),math.sin(TAU*u0)
        def setting(u,v):
            r,d=profile(((1,0),(1,.015),(.82,.041),(.52,.051),(.01,.055)),v)
            x,y,z=point(u0,.172,1.037)
            width=r*.107*math.cos(TAU*u)
            return (x+c*width+s*d,y+r*.152*math.sin(TAU*u),z-s*width+c*d)
        surface(mesh,8,4,setting,lambda u,v:HEAD,lambda u,v:(s,0,c),GOLD)
        def jewel(u,v):
            x,y,z=setting(u,.999)
            width=(1-v)*.083*math.cos(u*TAU)
            return (x+c*width+s*.042*v,y+(1-v)*.108*math.sin(u*TAU),z-s*width+c*.042*v)
        surface(mesh,8,2,jewel,lambda u,v:HEAD,lambda u,v:(s,0,c),GARNET if i%2==0 else ONYX)


def mantle(mesh):
    # Scalloped red shoulder drape, open down the center to show the harness.
    for side in (-1,1):
        def drape(u,v):
            a=-.36 + u*3.03
            w,h,d=profile(((.55,9.78,.57),(.83,9.83,.79),(1.22,9.72,.96),
                           (1.43,9.41,1.03),(1.46,9.21,1.04)),v)
            return (side*(w*math.cos(a)+.12*math.sin(a)),
                    h-.26*max(0,math.sin(a)) + .028*math.cos(14*a),
                    -.16+d*math.sin(a))
        def shawl(u,v):
            return drape(.035+.585*u,v)
        def radial(u,v):
            a=-.36+(.035+.585*u)*3.03
            return side*math.cos(a),1-v,math.sin(a)
        surface(mesh,19,8,shawl,lambda u,v:CHEST,radial,VELVET)
        def fur(u,v):
            a=-.36+(.035+.585*u)*3.03
            x,y,z=shawl(u,.56)
            r=(.155+.015*math.sin(53*u)+.011*math.sin(76*u))*math.cos(math.pi*(v-.5))
            return x+side*r*math.cos(a),y+.09+(v-.5)*.35+.02*math.sin(67*u),z+r*math.sin(a)
        surface(mesh,36,6,fur,lambda u,v:CHEST,radial,ERMINE)
        for radius,dist,mat in ((.225,.83,GOLD),(.158,.921,ONYX),(.127,.959,GOLD),(.097,.998,GARNET)):
            plate_disc(mesh,(side*.795,9.13,dist),(1,0,0),(0,1,0),radius,.10 if radius>.2 else .044,CHEST,mat)
        # Two overlapping dark steel lames with rolled, gilded edges.
        for start,end,r in ((1.10,1.70,.668),(1.61,1.94,.56)):
            def plate(u,v):
                a=(u-.5)*3.95
                x=start+(end-start)*v
                d=(r-.065*v+.026*math.cos(v*TAU))
                return side*x,9.15+d*math.cos(a),-.233+d*1.04*math.sin(a)
            normal=lambda u,v:(side*.17,math.cos((u-.5)*3.95),math.sin((u-.5)*3.95))
            skin=lambda u,v:arm_skin(side,abs(plate(u,v)[0]))
            surface(mesh,16,6,lambda u,v:plate(u,.85*v),skin,normal,STEEL)
            surface(mesh,16,2,lambda u,v:plate(u,.85+.15*v),skin,normal,GOLD)
        # Braced forearm, leaving the actual hand and socket unobstructed.
        def cuff(u,v):
            r=.462+.027*math.cos(TAU*v)-.034*v
            return side*(3.14+v*(.81 if side<0 else 1.03)),9.058+r*math.cos(TAU*u),-.207+r*math.sin(TAU*u)
        surface(mesh,20,6,cuff,lambda u,v:arm_skin(side,abs(cuff(u,v)[0])),
                lambda u,v:(0,math.cos(TAU*u),math.sin(TAU*u)),STEEL)
    # Draped double watch chain between the two collar pins.
    for sag in (.18,.27):
        def chain(u,v):
            return (1.56*(u-.5),9.10-sag*math.sin(math.pi*u)+.024*math.cos(TAU*v),
                    .91+.078*math.sin(math.pi*u)+.024*math.sin(TAU*v))
        surface(mesh,20,5,chain,lambda u,v:CHEST,lambda u,v:(0,math.cos(TAU*v),math.sin(TAU*v)),GOLD)
    # Follow the trouser waistband, including the flat front and the corners
    # over the hips. An elliptical sash cuts into the stock belt at both sides.
    contour = ((0,-.99),(.38,-.982),(.745,-.853),(.9,-.584),(.976,-.216),
               (.976,.178),(.852,.465),(.664,.637),(.352,.692),(0,.716))
    def belt(u,v):
        x,z = profile(contour, 1-abs(2*u-1))
        y,scale = profile(((6.975,.988),(6.931,1),(6.707,1.016),
                           (6.478,1.046),(6.431,1.032)),v)
        return (math.copysign(x,u-.5)*scale,y,z*scale)
    def belt_skin(u,v):
        # Stock front panel is 3:1 pelvis to spine. Fall off to the pelvis
        # around the sides so the band rides with the hips during a stride.
        spine = .25 - min(1.,abs(u-.5)*6)*(.05+.06*v)
        return bones((0,1-spine),(-93,spine))
    surface(mesh,36,4,belt,belt_skin,lambda u,v:(-math.sin(u*TAU),0,-math.cos(u*TAU)),VELVET)
    for r,z,mat in ((.262,.697,GOLD),(.185,.764,ONYX),(.141,.819,GOLD)):
        plate_disc(mesh,(0,6.701,z),(1,0,0),(0,1,0),r,.074,belt_skin(.5,.5),mat)


def train(mesh):
    # Final pair of grids is the working set followed by the immutable
    # bind copy expected by the native cape integrator.
    def point(u,v):
        x=2*u-1
        y=9.65-.22*x*x-7.04*v+v*x*x*.45
        y+=max(0,10*v-9)*(.18*math.sin(19*x)+.09*math.cos(41*x))
        fold=(.09+.1*v)*math.cos(10.25*x+.25*v)
        return x*(1.26+.56*math.sin(v*1.9)),y,-1.23+.32*x*x-1.22*math.sin(1.72*v)+fold
    def skin(u,v):
        return bones((-87,(1-v)**2),(-90,2*v*(1-v)),(0,v*v))
    begin=len(mesh.verts)
    surface(mesh,20,10,point,skin,lambda u,v:(.28*(2*u-1),0,-1),BANNER)
    rest=mesh.verts[begin:]
    assert len(rest)==231
    mesh.verts.extend(rest)
    footer=bytearray(mesh.verts[-1])
    struct.pack_into('<4sHH',footer,12,b'CAPE',21,11)
    mesh.verts[-1]=bytes(footer)


def build():
    body,crown=Mesh(),Mesh()
    mantle(body)
    train(body)
    coronet(crown)
    return body.finish(),crown.finish()
