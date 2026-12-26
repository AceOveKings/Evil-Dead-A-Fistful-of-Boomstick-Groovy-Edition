"""Doom's armor, open hood and articulated cape on Ash's retail skeleton."""

import math
import struct

from comic_costumes import Mesh, bones, clamp, cross
from build_ash_model import VERTEX
from build_ashley import split


# Inset the UV islands so even the small native mipmaps retain their own color.
TWILL = (4, 4, 251, 251)
CLOAK = (260, 4, 507, 251)
STEEL = (4, 261, 251, 507)
LEATHER = (260, 260, 507, 353)
LEGGINGS = (260, 360, 507, 416)
GOLD = (260, 424, 407, 507)
JOINT = (416, 424, 507, 461)
LENS = (416, 469, 507, 507)
TAU = math.tau
CHEST = bones((-87, 1))
HEAD = bones((-81, 1))
WAIST = bones((0, .7), (-93, .3))


def uv(tile, u, v):
    x, y, right, bottom = tile
    return x + (right-x)*clamp(u), y + (bottom-y)*clamp(v)


def unit(vec):
    length = math.hypot(*vec) or 1.
    return tuple(component / length for component in vec)


def surface(mesh, cols, rows, point, weights, outward, tile):
    """Use geometric normals on folded cloth and on the rolled edges of plate."""
    grid = []
    for j in range(rows+1):
        v = j/rows
        row = []
        for i in range(cols+1):
            u = i/cols
            p = point(u,v)
            vectors = []
            for a,b in (((min(1,u+.001),v),(max(0,u-.001),v)),
                        ((u,min(1,v+.001)),(u,max(0,v-.001)))):
                vectors.append(tuple(x-y for x,y in zip(point(*a),point(*b))))
            n = unit(cross(*vectors))
            facing = outward(u,v)
            if sum(x*y for x,y in zip(n, facing)) < 0:
                n = tuple(-x for x in n)
            row.append(mesh.vert(p, weights(u,v), n, *uv(tile,u,v)))
        grid.append(row)
    for a,b in zip(grid,grid[1:]):
        for i in range(cols):
            mesh.quad(a[i],a[i+1],b[i+1],b[i])
    return grid


def profile(values, t):
    t = clamp(t)*(len(values)-1)
    i = min(int(t),len(values)-2)
    return tuple(a+(b-a)*(t-i) for a,b in zip(values[i],values[i+1]))


def garment_ring(mesh, levels, tile, weights, pleat=0):
    # Level format is height, half-width, front/back radius and center depth.
    def point(u,v):
        h,w,d,z = profile(levels,v)
        a = TAU*u+math.pi
        fold = pleat*(.4+.6*v)*math.cos(6*a+.35)
        return ((w+fold)*math.sin(a),h,z+(d+fold)*math.cos(a))
    surface(mesh,32,len(levels)-1,point,weights,
            lambda u,v:(-math.sin(u*TAU),0,-math.cos(u*TAU)),tile)


def plate_disc(mesh, center, width_axis, height_axis, radius, depth, weights, tile):
    # Lathed bezel with a pressed center. Axes are in the local socket plane.
    axis = unit(cross(width_axis,height_axis))
    rings = ((1,0),(1,.28),(.90,.73),(.72,.92),(.37,1),(.008,1.04))
    def point(u,v):
        r,h = profile(rings,v)
        c,s = math.cos(u*TAU)*radius*r,math.sin(u*TAU)*radius*r
        return tuple(a+c*b+s*d+depth*h*n for a,b,d,n in zip(center,width_axis,height_axis,axis))
    surface(mesh,20,len(rings)-1,point,lambda u,v:weights,lambda u,v:axis,tile)


def belt_bar(mesh, start, end, radius, weights):
    direction = unit(tuple(b-a for a,b in zip(start,end)))
    lateral = unit(cross(direction,(0,0,1)))
    def point(u,v):
        # A small bevel on the corners gives the square frame a metal highlight.
        c,s = math.cos(u*TAU)*radius, math.sin(u*TAU)*radius*.82
        return tuple(a+(b-a)*v+c*t+s*n for a,b,t,n in zip(start,end,lateral,(0,0,1)))
    surface(mesh,8,1,point,lambda u,v:weights,
            lambda u,v:tuple(a*math.cos(u*TAU)+b*math.sin(u*TAU) for a,b in zip(lateral,(0,0,1))),GOLD)


def front_depth(triangles):
    panels=[]
    for a,b,c in triangles:
        bx,by,bz=(b[i]-a[i] for i in range(3))
        cx,cy,cz=(c[i]-a[i] for i in range(3))
        det=bx*cy-by*cx
        if abs(det)>.00001:
            panels.append((*a[:3],bx,by,bz,cx,cy,cz,1/det))
    def depth(x,y,fallback):
        z=fallback
        for ax,ay,az,bx,by,bz,cx,cy,cz,inv in panels:
            dx,dy=x-ax,y-ay
            b=(dx*cy-dy*cx)*inv
            c=(bx*dy-by*dx)*inv
            if b>=-.00001 and c>=-.00001 and b+c<=1.00001:
                z=max(z,az+b*bz+c*cz)
        return z
    return depth


def hood_and_mantle(mesh,torso):
    # The face opening has a small peak over the brow and hugs the temples.
    def opening(a):
        c,s = math.cos(a),math.sin(a)
        return (.59*s*(1+.09*c),10.49+.76*c+.105*max(c,0)**14,
                .35+.44*max(c,0)**2+.22*max(-c,0)**2)
    def hood(u,v):
        a=TAU*u
        x,y,z=opening(a)
        s,c=math.sin(a),math.cos(a)
        sections=((x*.96,10.49+(y-10.49)*.97,z-.035),(x,y,z+.035),
                  (.70*s,10.50+.95*c+.045*max(c,0)**6,.22+.11*c),
                  (.75*s,10.50+1.02*c,-.15+.035*c),(.69*s,10.48+.94*c,-.53),
                  (.51*s,10.45+.69*c,-.76),(.26*s,10.43+.36*c,-.89),
                  (.008*s,10.43+.01*c,-.96))
        return profile(sections,v)
    surface(mesh,40,7,hood,lambda u,v:HEAD,
            lambda u,v:(math.sin(u*TAU),math.cos(u*TAU),.40-1.4*v),CLOAK)

    def cowl_weight(u,v):
        return bones((-81,.62*(1-v)),(-87,.38+.62*v))
    garment_ring(mesh,((10.03,.47,.44,-.12),(9.91,.65,.54,-.10),
                       (9.79,.72,.57,-.10),(9.69,.67,.59,-.08),
                       (9.54,.84,.65,-.08)),CLOAK,cowl_weight,.025)
    verts,faces=torso
    shirt=front_depth([[verts[i] for i in face] for face in faces])
    def mantle(u,v):
        a=TAU*u
        s,c=math.sin(a),math.cos(a)
        w,d,h=profile(((.67,.54,9.81),(1.08,.66,9.72),(1.50,.77,9.62),
                       (1.73,.84,9.47),(1.78,.85,9.36),(1.75,.83,9.33)),v)
        x,y,z=w*s,h-v*(.42*abs(c)**1.4+.05*math.cos(6*a)),-.14+d*c
        if c>.17:
            z=max(z,shirt(x,y,-2)+.055)
        return x,y,z
    def mantle_weight(u,v):
        s=math.sin(u*TAU)
        arm=clamp((abs(s)*v-.48)*1.55)
        return bones((-87,1-arm),(-9 if s<0 else -69,arm))
    grid=surface(mesh,40,5,mantle,mantle_weight,lambda u,v:(math.sin(TAU*u),.9,math.cos(TAU*u)),CLOAK)
    cloth=front_depth([[VERTEX.unpack(mesh.verts[i]) for i in tri]
                      for row,next_row in zip(grid,grid[1:]) for j in range(40)
                      for a,b,c,d in [(row[j],row[j+1],next_row[j+1],next_row[j])]
                      for tri in ((a,b,c),(a,c,d))])
    # The clasps are pressed into the finished mantle. Project the footprint
    # onto its actual triangles so both curved rims stay seated as Ash turns.
    for side in (-1,1):
        def clasp(u,v):
            r,h=profile(((1,0),(1,.018),(.91,.046),(.62,.064),(.015,.078)),v)
            x=side*.60+.200*r*math.cos(TAU*u)
            y=9.23+.200*r*math.sin(TAU*u)
            return x,y,cloth(x,y,.55)+.018+h
        surface(mesh,24,4,clasp,lambda u,v:CHEST,lambda u,v:(side*.15,.10,1),GOLD)
    cord=[]
    for i in range(9):
        x=(i/8-.5)*.86
        y=9.14+.05*(x/.43)**2
        cord.append((x,y,cloth(x,y,.55)+.029))
    for a,b in zip(cord,cord[1:]):
        belt_bar(mesh,a,b,.017,CHEST)


def tunic_and_belt(mesh):
    def skirt_skin(u,v):
        side=-math.sin(TAU*u)
        thigh=.53*v*v*abs(side)
        return bones((0,.82-thigh),(-93,.18),(22 if side<0 else 10,thigh))
    garment_ring(mesh,((7.45,.82,.72,-.15),(7.10,.92,.79,-.16),(6.83,1.03,.85,-.16),
                        (6.34,1.16,.90,-.17),(5.81,1.29,.94,-.19),(5.78,1.29,.93,-.19),
                        (5.88,1.19,.82,-.19)),TWILL,skirt_skin,.032)
    garment_ring(mesh,((7.53,.85,.754,-.12),(7.50,.885,.787,-.12),(7.24,.91,.80,-.12),
                        (7.21,.88,.776,-.12)),LEATHER,lambda u,v:WAIST)
    corners=((-0.29,7.57,.694),(.29,7.57,.694),(.29,7.19,.694),(-.29,7.19,.694))
    for i in range(4):
        belt_bar(mesh,corners[i],corners[(i+1)%4],.043,WAIST)
    belt_bar(mesh,(.28,7.375,.713),(.035,7.375,.725),.025,WAIST)


def clothing(mesh, legs, arms, torso):
    for part,(verts,faces) in enumerate((legs,arms,torso)):
        polygons=([verts[i] for i in face] for face in faces)
        if part==0:
            # The boot has its own closed shaft. Keep the shoe that bends at
            # the ankle and tuck the trouser leg just inside the top of the cuff.
            source=polygons
            polygons=(piece for poly in source for piece in
                      (split(poly,lambda v:.79-v[1])[0],split(poly,lambda v:v[1]-3.15)[0]) if len(piece)>=3)
        for corners in polygons:
            if part==0 and (all(v[3]==-75 for v in corners) or min(v[1] for v in corners)>6.64):
                continue
            cx=sum(v[0] for v in corners)/3
            if part==0:
                corners=split(corners,lambda v:6.20-v[1])[0]
            elif part==2:
                corners=split(corners,lambda v:v[1]-7.36)[0]
            elif cx<0:
                corners=split(corners,lambda v:v[0]+4.14)[0]
            if len(corners)<3:
                continue
            front=sum(v[2]+.14 for v in corners)>=0
            ids=[]
            for vert in corners:
                x,y,z=vert[:3]
                if part==2:
                    tile=TWILL
                    u=.5+(x if front else -x)/2.40
                    t=(9.8-y)/2.9
                elif part==0:
                    tile=LEATHER if max(v[1] for v in corners)<3.49 else LEGGINGS
                    u=.5+(x-math.copysign(1.02,cx))*(1 if front else -1)*.49
                    t=(7.1-y)/7.1
                    # Fit the thighs inside the skirt and the lower trousers inside
                    # the greaves, including the retail aiming and walk poses.
                    thigh=clamp((y-4.95)/.90)
                    x*=1-.22*thigh
                    z=-.27+(z+.27)*(1-.53*thigh)
                    calf=clamp((y-.53)/.48)*clamp((4.0-y)/.60)
                    axis=math.copysign(1.32-.10*y,cx)
                    x=axis+(x-axis)*(1-.29*calf)
                    z=-.43+(z+.43)*(1-.22*calf)
                else:
                    tile=STEEL if cx>4.38 else JOINT
                    u=(math.atan2(y-9.10,z+.22)/TAU+.5)
                    t=(abs(x)-1)/4.85
                    # The disc shirt and the stump are wider than Doom's fitted
                    # plates. Their interior forms a recessed joint lining.
                    inset=clamp((abs(x)-1.04)/.26)
                    if x>0: inset*=clamp((4.47-x)/.20)
                    axis=9.22-.16*clamp((abs(x)-1.15)/2.6)
                    y=axis+(y-axis)*(1-.53*inset)
                    z=-.245+(z+.245)*(1-.53*inset)
                ids.append(mesh.vert((x,y,z),vert[3:9],vert[9:12],*uv(tile,u,t)))
            mesh.faces.extend((ids[0],ids[j],ids[j+1]) for j in range(1,len(ids)-1))


def greave(mesh,side):
    shin,ankle=((13,16) if side>0 else (25,28))
    levels=((.48,.38,.46,-.46),(.64,.36,.42,-.46),(.91,.32,.40,-.46),
            (1.5,.34,.42,-.43),(2.2,.40,.46,-.39),(2.77,.44,.52,-.34),
            (3.23,.48,.60,-.31),(3.28,.50,.62,-.31),(3.43,.49,.61,-.31),
            (3.45,.43,.54,-.31))
    def shape(a,t,relief):
        y,rx,rz,z=profile(levels,t)
        return (side*(1.32-.10*y)+(rx+relief)*math.sin(a), y, z+(rz+relief)*math.cos(a))
    def skin(t):
        low=.35*clamp(1-4*t)
        return bones((shin,1-low),(ankle,low))
    def axis(a):
        return math.sin(a),.03,math.cos(a)
    surface(mesh,24,len(levels)-1,lambda u,v:shape(TAU*u,v,0),
            lambda u,v:skin(v),lambda u,v:axis(TAU*u),LEATHER)
    def height(u,v):
        return .16+.54*v+.044*v*math.cos((u-.5)*3.65)
    def plate(u,v):
        a=(u-.5)*3.65
        relief=.043+.038*max(0,1-abs(a)*3)+.013*math.sin(math.pi*v)
        return shape(a,height(u,v),relief)
    surface(mesh,18,11,plate,lambda u,v:skin(height(u,v)),lambda u,v:axis((u-.5)*3.65),STEEL)


def arm_skin(side, distance):
    upper,fore,palm=((-9,-6,-3) if side<0 else (-69,-66,-63))
    if distance < 2.76:
        bend=clamp((distance-2.32)/.44)
        return bones((upper,1-bend),(fore,bend))
    hand=clamp((distance-(3.72 if side<0 else 4.16))/.38)
    return bones((fore,1-hand),(palm,hand))


def arm_plate(mesh, side, a, b, r0, r1, *, shoulder=False):
    def point(u,v):
        t,edge=profile(((0,.93),(.035,1.02),(.12,1.04),(.32,1.0),(.83,.98),(.96,1.015),(1,.91)),v)
        x=a+(b-a)*t
        angle=TAU*u
        y0=9.22-.16*clamp((x-1.15)/2.6)
        radius=((1-t)*r0+t*r1)*edge
        return (side*x,y0+radius*math.cos(angle),
                -.245+radius*(1.10 if shoulder else 1.06)*math.sin(angle))
    surface(mesh,20,6,point,lambda u,v:arm_skin(side,abs(point(u,v)[0])),
            lambda u,v:(0,math.cos(TAU*u),math.sin(TAU*u)),STEEL)


def fingers(mesh, arms, mirror):
    verts,faces=arms
    weights=bones((-3,1))
    # Keep the left hand's authored finger weights; the detachable right hand
    # follows Ash's prosthetic mount. Both share the same sculpted phalanges.
    def hand_x(x):
        return -4.14-(x-4.44)*.89 if mirror else x
    if mirror:
        for tri in faces:
            if min(verts[i][0] for i in tri)<4.38:
                continue
            ids=[]
            for i in reversed(tri):
                v=verts[i]
                ids.append(mesh.vert((hand_x(v[0]),v[1]-.025,v[2]),weights,
                                     (-v[9],v[10],v[11]),*uv(STEEL,(v[0]-4.4)/1.43,.5+v[2])))
            mesh.faces.append(tuple(ids))
    for reg in sorted({v[3] for v in verts if v[0]>4.86 and -60<=v[3]<=-18}):
        vs=[v for v in verts if v[3]==reg]
        lo,hi=min(v[0] for v in vs),max(v[0] for v in vs)
        y=sum(v[1] for v in vs)/len(vs)-(.025 if mirror else 0)
        z=sum(v[2] for v in vs)/len(vs)
        ry=(max(v[1] for v in vs)-min(v[1] for v in vs))*.54
        rz=(max(v[2] for v in vs)-min(v[2] for v in vs))*.53
        def plate(u,v):
            t,r=profile(((.06,.91),(.13,1.06),(.26,1.10),(.86,1.02),(.94,.92)),v)
            return hand_x(lo+(hi-lo)*t),y+ry*r*math.cos(TAU*u),z+rz*r*math.sin(TAU*u)
        skin=weights if mirror else bones((reg,1))
        surface(mesh,8,4,plate,lambda u,v:skin,lambda u,v:(0,math.cos(TAU*u),math.sin(TAU*u)),STEEL)
    palm=weights if mirror else bones((-63,1))
    for face,y in ((1,9.215),(-1,8.86)):
        x,z=hand_x(4.78),-.205
        for radius,offset,depth,tile in ((.201,0,.038,JOINT),(.167,.031,.028,STEEL),(.119,.052,.013,LENS)):
            plate_disc(mesh,(x,y+face*offset,z), (1,0,0),(0,0,-face),radius,depth,palm,tile)


def trailing_cape(mesh):
    def point(u,v):
        side=2*u-1
        wave=math.cos(side*math.pi*3.3+.22)*(.045+.13*v)
        return (side*(1.20+.51*math.sin(1.8*v)),9.42-.22*side*side-6.83*v+.28*v*side*side,
                -.87+.32*side*side-1.38*math.sin(1.65*v)+wave)
    def weights(u,v):
        return bones((-87,(1-v)**2),(-90,2*v*(1-v)),(0,v*v))
    first=len(mesh.verts)
    surface(mesh,20,10,point,weights,lambda u,v:(.3*(2*u-1),0,-1),CLOAK)
    original=mesh.verts[first:]
    assert len(original)==21*11
    mesh.verts.extend(original)
    footer=bytearray(mesh.verts[-1])
    struct.pack_into('<4sHH',footer,12,b'CAPE',21,11)
    mesh.verts[-1]=bytes(footer)


def build(legs, arms, torso):
    body,hand=Mesh(),Mesh()
    clothing(body,legs,arms,torso)
    tunic_and_belt(body)
    hood_and_mantle(body,torso)
    for side in (-1,1):
        greave(body,side)
        arm_plate(body,side,1.14,1.78,.48,.47,shoulder=True)
        for i in range(3):
            arm_plate(body,side,1.72+.24*i,2.00+.24*i,.45-.031*i,.42-.031*i)
        arm_plate(body,side,2.47,2.76,.35,.35)
        arm_plate(body,side,2.78,3.64,.36,.34)
        arm_plate(body,side,3.60,4.18 if side<0 else 4.44,.36,.29)
        plate_disc(body,(side*2.59,9.12,.13),(1,0,0),(0,1,0),.23,.075,arm_skin(side,2.59),STEEL)
    fingers(body,arms,False)
    fingers(hand,arms,True)
    trailing_cape(body)
    return body.finish(),hand.finish()
