"""Build Jason's winter waterfront and the matching native Xbox collision map."""
import math
import os
from pathlib import Path
import random
import struct
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from crystal_lake_art import Camp
from crystal_lake_stage import ASH_END, LAND, DOCK_DECK, DOCK_SNOW, DOCK_END_Z

ROOT = Path(__file__).resolve().parents[1]
MAPS = ROOT / 'game/Maps/ARCBIN'
ORIGIN = (700, 52, 1570)
BASE = 0x1e00000
ICE, GROUND, TIMBER, BARK, FIR, STONE, SNOW, WINDOW, IRON, SIGN, SPLINTER, CLOUD = range(12)
WATER=16
DECK_SNOW, ROOF_SNOW = 17,18
# The south edge meets the cabins. The broader north and east edges lie on ice.
BOUNDARY=[(-167,-78),(131,-78),(157,-43),(175,108),(140,176),(44,190),
          (-115,176),(-172,123),(-185,-18)]
HOLE=(18,54)
SIGN_SHAPE=[(.035,.925),(.035,.22),(.111,.214),(.144,.178),(.393,.085),(.453,.036),
            (.50,.018),(.547,.036),(.607,.085),(.856,.178),(.889,.214),(.965,.22),
            (.965,.925),(.928,.932),(.911,.965),(.089,.965),(.072,.932)]
rng = random.Random(13021981)
vertices, indices, lookup = [], [], {}
solids, plan, floors = [], [], []
vertex = struct.Struct('<8fII')


def install(path, data):
    if path.exists() and path.read_bytes() == data:
        return
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    try:
        os.replace(tmp.name, path)
    finally:
        Path(tmp.name).unlink(missing_ok=True)


def color(r, g, b):
    return r | g << 8 | b << 16 | 0xff000000


WHITE = color(255, 255, 255)


# These IDs also appear in crystal_lake_shaders.h.
LOG, DOOR, PANE, SHUTTER, STACK, STUMP, RINGS, PILING, BOARD, BUOY = range(19,29)
camp = Camp()


def solid_circle(x,z,r):
    if -192<x<181 and -84<z<198:
        solids.append([(x+r*math.cos(i*math.tau/8), z+r*math.sin(i*math.tau/8)) for i in range(8)])


def tree(x,z,height,kind,angle):
    y=elevation(x,z)-.7
    tint=rng.randrange(201,253)
    # Select a full retail mesh. Vary the yaw and the crown without
    # consuming the random stream used to place the shoreline props.
    model=kind+4*(int(abs(x+3*z))%4)
    r=camp.plant(face,(x,y,z),height*1.32,angle,model,tint)
    solid_circle(x,z,max(.65,r*.88))


def stump(x,z,height,angle):
    r=camp.plant(face,(x,elevation(x,z)-.4,z),height,angle,-1,230)
    solid_circle(x,z,max(.8,r*.72))


def face(points, material, tint=WHITE, uv=None):
    a, b, c = points[:3]
    u = [b[i]-a[i] for i in range(3)]
    v = [c[i]-a[i] for i in range(3)]
    n = [u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]]
    mag = math.sqrt(sum(k*k for k in n))
    if mag < .00001:
        return
    n = [k/mag for k in n]
    if uv is None:
        uv = [(0, 1), (1, 1), (1, 0), (0, 0)]
    block = []
    for p, tex in zip(points, uv):
        item = vertex.pack(*p, *n, *tex, material, tint)
        key = lookup.get(item)
        if key is None:
            key = len(vertices)
            lookup[item] = key
            vertices.append(item)
        block.append(key)
    for j in range(1, len(block)-1):
        indices.extend((block[0], block[j], block[j+1]))


def box(x0, y0, z0, x1, y1, z1, mat, tint=WHITE, cap=None):
    a,b,c,d = [(x,y0,z) for x,z in [(x0,z0),(x1,z0),(x1,z1),(x0,z1)]]
    e,f,g,h = [(x,y1,z) for x,_,z in (a,b,c,d)]
    for q in [(a,e,f,b),(b,f,g,c),(c,g,h,d),(d,h,e,a)]:
        face(q,mat,tint)
    face((e,h,g,f), mat if cap is None else cap, tint if cap is None else WHITE)


def limb(a, b, r, end, mat, tint=WHITE, sides=7):
    a,b = np.asarray(a,dtype=float),np.asarray(b,dtype=float)
    axis = b-a
    axis /= max(np.linalg.norm(axis),1.e-6)
    side = np.cross(axis, (1,0,0) if abs(axis[0])<.85 else (0,0,1))
    side /= np.linalg.norm(side)
    front = np.cross(axis,side)
    rings = []
    for pos,radius in [(a,r),(b,end)]:
        rings.append([pos+radius*(math.cos(i*math.tau/sides)*side+math.sin(i*math.tau/sides)*front)
                      for i in range(sides)])
    for i in range(sides):
        j=(i+1)%sides
        face((rings[0][i],rings[0][j],rings[1][j],rings[1][i]),mat,tint)


def shore(x,z):
    # Distance to an irregular sheltered cove, in game units.
    return (math.hypot((x+52)*.65,z-143)-204
            + 3.3*math.sin(x*.041+z*.014)+2.2*math.sin(x*.066-z*.019))


def elevation(x,z):
    d=max(0,shore(x,z))
    return min(14,d*.145) + min(1,d/22)*(1.1+.8*math.sin(x*.072)+.6*math.sin(z*.106+x*.04))


def terrain():
    # The same upward-wound triangles are stored in the native floor cells.
    xmin=min(x for x,z in BOUNDARY)-16; xmax=max(x for x,z in BOUNDARY)+16
    zmin=min(z for x,z in BOUNDARY)-16; zmax=max(z for x,z in BOUNDARY)+16
    for z in range(-288,577,12):
        for x in range(-420,397,12):
            if (x+6,z+6)==HOLE:
                open_water()
                continue
            corners=[(a,elevation(a,b),b) for a,b in [(x,z),(x,z+12),(x+12,z+12),(x+12,z)]]
            for tri in [(corners[0],corners[1],corners[2]),(corners[0],corners[2],corners[3])]:
                face(tri,GROUND)
                if xmin<=x<=xmax and zmin<=z<=zmax:
                    floors.append(tri)


def open_water():
    cx,cz=HOLE
    rim=[];outer=[]
    for i in range(16):
        a=i*math.tau/16
        dx,dz=math.cos(a),math.sin(a)
        rough=1+.055*math.sin(3*a+.6)+.035*math.cos(5*a)
        rim.append((cx+5.05*dx*rough,0,cz+4.60*dz*rough))
        edge=6/max(abs(dx),abs(dz))
        outer.append((cx+edge*dx,0,cz+edge*dz))
    pool=[(x,-.72,z) for x,_,z in rim]
    for i in range(len(rim)):
        j=(i+1)%len(rim)
        for tri in [(outer[i],rim[i],rim[j]),(outer[i],rim[j],outer[j])]:
            face(tri,GROUND)
            floors.append(tri)
        face((rim[i],pool[i],pool[j],rim[j]),SPLINTER)
        face(((cx,-.72,cz),pool[j],pool[i]),WATER)
        if i in (1,3,6,8,10,13,15):
            a,b=rim[i],rim[j];q=outer[i]
            lifted=(a[0]*.73+q[0]*.27,.18+.11*(i%3),a[2]*.73+q[2]*.27)
            face((a,lifted,b),SNOW)
    edge=[(x,z) for x,_,z in rim]
    outline(edge)
    solids.append(edge)


def outline(points):
    plan.extend(zip(points,points[1:]+points[:1]))


def rect(x0,z0,x1,z1):
    return [(x0,z0),(x1,z0),(x1,z1),(x0,z1)]


def deck(x0,z0,x1,z1,along_z):
    level=DOCK_DECK
    outline(rect(x0,z0,x1,z1))
    for sx in np.arange(x0,x1,3.0):
        for sz in np.arange(z0,z1,3.0):
            camp.stamp(sx+2.7,sz+3.,6.2,6.5,.77,2)
    # A single floor surface runs continuously across the narrow board gaps.
    p=[(x,level+DOCK_SNOW,z) for x,z in rect(x0,z0,x1,z1)]
    floors[0:0]=[(p[0],p[3],p[2]),(p[0],p[2],p[1])]
    box(x0+.14,-.45,z0+.14,x1-.14,level-.35,z1-.14,TIMBER,color(87,74,66))
    start,end=(z0,z1) if along_z else (x0,x1)
    count=max(1,round((end-start)/1.55))
    for i in range(count):
        a=start+(end-start)*i/count+.035
        b=start+(end-start)*(i+1)/count-.035
        v=rng.randrange(169,224)
        tint=color(v,v-6,v-14)
        lx,lz,hx,hz=(x0,a,x1,b) if along_z else (a,z0,b,z1)
        box(lx,level-.39,lz,hx,level,hz,BOARD,tint)
        # Frost bridges most board joints. A sliver of timber and the darker
        # fascia below it keep the pier legible against the frozen lake.
        box(lx+.012,level,lz+.012,hx-.012,level+DOCK_SNOW,hz-.012,DECK_SNOW)


def post(x,z,top,rad=.42,mat=PILING,base=-.2):
    camp.stamp(x,z,1.6,1.6,.64)
    limb((x,base,z),(x,top,z),rad,rad*.96,mat,sides=8)
    pts=[(x+rad*.97*math.cos(i*math.tau/8),top+.045,z+rad*.97*math.sin(i*math.tau/8)) for i in range(8)]
    for i in range(8):
        face(((x,top+.11,z),pts[(i+1)%8],pts[i]),SNOW)


def snow_roof(high_a,high_b,eave_a,eave_b):
    high_a,high_b,eave_a,eave_b=map(np.asarray,(high_a,high_b,eave_a,eave_b))
    up=np.array((0.,1.,0.))
    trim=color(105,84,68)
    def upward(points,mat,tint=WHITE):
        a,b,c,*_=points
        face(points if np.cross(b-a,c-a)[1]>0 else points[::-1],mat,tint)
    # A dark board under the projecting lip gives the snow a visible depth.
    upward([high_a,high_b,eave_b,eave_a],TIMBER,trim)
    edge=[]
    for i in range(8):
        t=i/7
        high=high_a+(high_b-high_a)*t
        eave=eave_a+(eave_b-eave_a)*t
        ridge=high+.65*up
        # Adjacent pitches share one ridge. Most of the uneven drift is at the eave.
        drift=.57+.20*math.sin(eave[0]*.32+eave[2]*.41)+.10*math.cos(eave[2]*.78-eave[0]*.29)
        brim=eave+(eave-high)*.022+drift*up
        shoulder=(ridge+brim)*.5+.09*up
        edge.append((high,eave,ridge,shoulder,brim))
    for a,b in zip(edge,edge[1:]):
        upward([a[2],b[2],b[3],a[3]],ROOF_SNOW)
        upward([a[3],b[3],b[4],a[4]],ROOF_SNOW)
        face([a[4],b[4],b[1],a[1]],ROOF_SNOW)
        face([a[1],b[1],b[1]-.32*up,a[1]-.32*up],TIMBER,trim)
    for h,e,r,m,b in (edge[0],edge[-1]):
        halfway=(h+e)*.5
        face([h,r,m,halfway],ROOF_SNOW)
        face([halfway,m,b,e],ROOF_SNOW)
        face([h,e,e-.32*up,h-.32*up],TIMBER,trim)


def cabin(x,z,width,depth,porch=False):
    y=elevation(x,z)-.25
    l,r=x-width/2,x+width/2
    back,front=z-depth/2,z+depth/2
    box(l-.15,y-4,back-.15,r+.15,y+.42,front+.15,STACK)
    box(l,y+.4,back,r,y+10,front,LOG)
    for wallz,over in [(back,-.045),(front,.045)]:
        face(((l,y+9.99,wallz+over),(r,y+9.99,wallz+over),(x,y+16.55,wallz+over)),LOG)
        box(l-.16,y+9.60,wallz-.18,r+.16,y+10.1,wallz+.18,TIMBER,color(159,133,116))
    for side in (-1,1):
        edge=x+side*(width/2+1.4)
        for end in [front,back]:
            cx=x+side*(width/2-.1)
            box(cx-.36,y,end-.36,cx+.36,y+10.15,end+.36,PILING)
        snow_roof((x,y+16.5,front+1.5),(x,y+16.5,back-1.5),
                  (edge,y+9.8,front+1.5),(edge,y+9.8,back-1.5))

    def panel(cx,bottom,w,h,mat,d=.22,tint=WHITE):
        # Viewed from the lake: +X is to the left.
        u,v=cx+w*.5,cx-w*.5
        face(((u,bottom,front+d),(v,bottom,front+d),
              (v,bottom+h,front+d),(u,bottom+h,front+d)),mat,tint)

    trim=color(143,125,109)
    def frame(cx,bottom,w,h,rail,d):
        # Keep the aperture clear. A solid backing just behind the glass or
        # door competes for the same depth values from across the lake.
        left,right=cx-w*.5,cx+w*.5
        top=bottom+h
        for a,b in ((left-rail,left),(right,right+rail)):
            box(a,bottom-rail,front,b,top+rail,front+d,TIMBER,trim)
        for lo,hi in ((bottom-rail,bottom),(top,top+rail)):
            box(left,lo,front,right,hi,front+d,TIMBER,trim)
    frame(x,y+.54,4.54,7.92,.38,.39)
    panel(x,y+.54,4.54,7.92,DOOR)
    box(x-2.85,y+.4,front,x+2.85,y+.85,front+1.02,TIMBER,trim,SNOW)
    for sign in (-1,1):
        cx=x+sign*width*.305
        frame(cx,y+3.02,3.94,5.22,.25,.36)
        panel(cx,y+3.02,3.94,5.22,PANE,tint=WHITE if sign<0 or porch else color(126,145,170))
        for j in (-1,1):panel(cx+j*2.91,y+2.94,1.37,5.42,SHUTTER)
        box(cx-2.44,y+2.62,front,cx+2.44,y+2.98,front+.68,TIMBER,trim,SNOW)
        camp.stamp(cx,front+1.,8.,12.,.88 if sign<0 or porch else .33,1)
    # Flue and cap above the drift. Exposed stone continues below the porch.
    cx=x+width*.26
    box(cx,y+11,z-2,cx+2.9,y+19,z+1,STACK)
    box(cx-.23,y+18.6,z-2.23,cx+3.13,y+19.4,z+1.23,STACK,cap=SNOW)
    if porch:
        end=front+4.9
        box(x-width*.38,y-.5,front,x+width*.38,y+.65,end,TIMBER,trim,SNOW)
        for dx in (-width*.34,width*.34):
            box(x+dx-.28,y+.65,end-.5,x+dx+.28,y+7.98,end,PILING)
        snow_roof((x-width*.42,y+9.7,front),(x+width*.42,y+9.7,front),
                  (x-width*.42,y+7.8,end+.5),(x+width*.42,y+7.8,end+.5))
        solids.append(rect(x-width*.38,front,x+width*.38,end))
    outline(rect(l,back,r,front))
    solids.append(rect(l-.16,back-.16,r+.16,front+.34))
    camp.stamp(x,z,width*.9,depth,.94)
    camp.stamp(x+3,z+5,width*.83,depth*.92,.71)


def rock(x,z,r,h,mat=STONE,y=None):
    base=elevation(x,z)-.25 if y is None else y
    camp.stamp(x,z,r*1.9,r*1.55,.8)
    if mat==STONE and h>=1.2 and r>1.45 and z>=-82 and -171<x<138:
        solid_circle(x,z,r*.83)
    n=7;offset=rng.uniform(0,6)
    low=[];mid=[];cap=[]
    for k in range(n):
        a=offset+k*math.tau/n;reach=r*rng.uniform(.79,1.1)
        dx=math.cos(a)*reach;dz=math.sin(a)*reach*.78
        low.append((x+dx*.94,base-1.75,z+dz*.94));mid.append((x+dx,base+h*rng.uniform(.42,.59),z+dz))
        cap.append((x+dx*.60,base+h*rng.uniform(.78,1),z+dz*.60))
    for k in range(n):
        j=(k+1)%n
        face((low[k],mid[k],mid[j],low[j]),mat)
        face((mid[k],cap[k],cap[j],mid[j]),SNOW if mat==STONE else mat)
        face(((x,base+h*1.07,z),cap[j],cap[k]),SNOW)


def camp_sign(x,z):
    y=elevation(x,z)
    def point(u,v,side):
        return (x+(u-.5)*(-13.8 if side==1 else 13.8),y+3.4+15.6*(1-v),z+side*.24)
    # The sign faces the approach from the ice as well as the camp path.
    for side in (1,-1):
        for i,a in enumerate(SIGN_SHAPE):
            b=SIGN_SHAPE[(i+1)%len(SIGN_SHAPE)]
            uv=[(.5,.51),a,b]
            face([point(u,v,side) for u,v in uv],SIGN,WHITE,uv)
    for i,a in enumerate(SIGN_SHAPE):
        b=SIGN_SHAPE[(i+1)%len(SIGN_SHAPE)]
        face((point(*a,1),point(*b,1),point(1-b[0],b[1],-1),point(1-a[0],a[1],-1)),
             TIMBER,color(118,87,47))
    for dx in (-12,12):
        post(x+dx,z,y+21.4,.47,base=y-2.4)
        solids.append(rect(x+dx-.48,z-.48,x+dx+.48,z+.48))
    # Suspended low enough to block a person between the two posts.
    solids.append(rect(x-6.5,z-.27,x+6.5,z+.27))
    outline(rect(x-6.5,z-.27,x+6.5,z+.27))
    camp.stamp(x+2,z+3,10.,3.75,.68)
    box(x-12.6,y+20.2,z-.45,x+12.6,y+21.05,z+.45,TIMBER,color(113,102,79),SNOW)
    for dx in (-4.4,4.4):
        limb((x+dx,y+20.2,z),(x+dx,y+16.5,z),.095,.095,IRON,sides=5)
    for dx in (-9.3,9.3):
        a=x+dx
        camp.stamp(a,z+2.,9.,9.,.88,1)
        limb((a,y+20.5,z),(a,y+20.7,z+1.65),.17,.17,IRON,sides=5)
        limb((a,y+20.7,z+1.65),(a,y+19.15,z+2.1),.17,.17,IRON,sides=5)
        limb((a,y+19.2,z+2.1),(a,y+17.77,z+2.16),.28,1.02,IRON,sides=8)
        for k in range(8):
            angles=(math.tau*k/8,math.tau*(k+1)/8)
            edge=[(a+.96*math.cos(t),y+17.81,z+2.16+.96*math.sin(t)) for t in angles]
            face(((a,y+17.87,z+2.16),*edge),WINDOW)


def swim_ladder(edge_x,z,out):
    # The two rails follow the inside fascia, with short returns bolted into the deck.
    outside=edge_x+.34*out
    for end_z in (z-.92,z+.92):
        mount=edge_x-.42*out
        box(mount-.18,DOCK_DECK+DOCK_SNOW,end_z-.18,mount+.18,DOCK_DECK+.19,end_z+.18,IRON)
        path=[(mount,DOCK_DECK+.17,end_z),(mount,DOCK_DECK+.69,end_z),
              (mount+.17*out,DOCK_DECK+.87,end_z),(outside-.19*out,DOCK_DECK+.87,end_z),
              (outside,DOCK_DECK+.67,end_z),(outside,.14,end_z)]
        for a,b in zip(path,path[1:]): limb(a,b,.095,.095,IRON)
    solids.append(rect(outside-.12,z-1.,outside+.12,z+1.))
    for h in (.46,1.12,1.78):
        limb((outside,h,z-.92),(outside,h,z+.92),.10,.10,IRON)


def rescue_ring(x,z):
    # Weathered red and canvas life buoy on the landward end of the pier.
    post(x,z,9.6,.48)
    solid_circle(x,z,.52)
    limb((x,8.99,z),(x,8.99,z+.91),.13,.13,IRON)
    def rim(a,t):
        r=1.74+.37*math.cos(t)
        return (x+r*math.cos(a),7.25+r*math.sin(a),z+.87+.37*math.sin(t))
    for i in range(32):
        a,b=(i-.5)*math.tau/32,(i+.5)*math.tau/32
        tint=color(216,200,165) if i%8 in (7,0,1) else color(169,41,24)
        for j in range(7):
            t,u=j*math.tau/7,(j+1)*math.tau/7
            face((rim(a,t),rim(b,t),rim(b,u),rim(a,u)),BUOY,tint)
        limb((x+2.12*math.cos(a),7.25+2.12*math.sin(a),z+.85),
             (x+2.12*math.cos(b),7.25+2.12*math.sin(b),z+.85),.052,.052,TIMBER)


def rails():
    # A split rail fence marks the back edge of the path where it meets camp.
    for start,end in [(-166,-89),(-87,-53),(-35,-6),(13,67),(69,130)]:
        last=None
        for x in np.linspace(start,end,1+round((end-start)/9.)):
            z=-78.45
            y=elevation(x,z)
            post(x,z,y+5.1,.39,base=y-1.3)
            if last:
                u,v=last
                for h in (1.7,4.):
                    limb((u,v+h,z),(x,y+h,z),.3,.3,TIMBER)
                    limb((u,v+h+.23,z),(x,y+h+.23,z),.143,.143,SNOW)
                camp.stamp((x+u)*.5,z,6.5,2.,.56)
            last=(x,y)
    for x,z in [(-48.9,-49.),(8.9,-49.)]:
        rescue_ring(x,z)


def waterfront():
    # A swimming enclosure with two parallel runs and a low return, as in the film still.
    deck(-49.5,-75,-38.5,9,True)
    deck(-1.5,-72,9.5,9,True)
    deck(-49.5,9,-14,DOCK_END_Z,False)
    deck(-8,9,14.5,DOCK_END_Z,False)
    for x in (-48.9,8.9):
        for z in (-60,-38,-16,8,DOCK_END_Z-.6):
            post(x,z,3.7,.51)
            solid_circle(x,z,.49)
    swim_ladder(-38.5,-22,1)
    swim_ladder(-1.5,-12,-1)
    cabins=[(-64,-95,30,22),(55,-118,25,21),(-119,-73,24,18),(-18,-117,27,20),
            (109,-93,31,22),(-169,-55,23,18)]
    for i,spec in enumerate(cabins):cabin(*spec,porch=i in (0,4))
    camp_sign(-21,-62)
    rails()
    for x,z,h,theta in [(-65,-65,4.8,0),(67,-62,5.,1.1),(122,-51,4.4,2.1),(-109,-45,4.6,1.9)]:
        stump(x,z,h,theta)
    def planted(x,z):
        return (shore(x,z)>8 and not (-56<x<17 and -96<z<-32)
                and all(abs(x-cx)>cw/2+4 or abs(z-cz)>cd/2+4 for cx,cz,cw,cd in cabins))
    for i in range(620):
        x=rng.uniform(-320,310);z=rng.uniform(-205,426)
        if planted(x,z):
            tree(x,z,rng.uniform(21,42),rng.randrange(4),rng.uniform(0,math.pi))
    for i in range(128):
        x=rng.uniform(-165,143);z=rng.uniform(-158,-65)
        if planted(x,z):
            tree(x,z,rng.uniform(17,34),rng.randrange(4),rng.uniform(0,math.pi))
    for x,z,h in [(-95,-70,46),(91,-71,44),(-77,-120,40),(76,-98,35)]:
        tree(x,z,h,rng.randrange(2),rng.uniform(0,math.pi))
    for i in range(85):
        x=rng.uniform(-270,245);z=rng.uniform(-104,-31)
        if -1<shore(x,z)<19 and not (-54<x<15):rock(x,z,rng.uniform(1,5.1),rng.uniform(1,3.8))
    # Fractured pressure ridges outline the outer edge of the safe sheet.
    # The open centre remains continuous, solid fighting ground.
    boundary=BOUNDARY
    outline(boundary)
    for (x,z),(xx,zz) in zip(boundary,boundary[1:]+boundary[:1]):
        dx,dz=xx-x,zz-z; length=math.hypot(dx,dz)
        nx,nz=dz/length,-dx/length
        solids.append([(x,z),(xx,zz),(xx+nx*5,zz+nz*5),(x+nx*5,z+nz*5)])
        if z==-78 and zz==-78:continue
        for k in range(max(2,round(length/6))):
            f=(k+.5)/max(2,round(length/6)); a=x+dx*f+nx*3;b=z+dz*f+nz*3
            shift=1.5*math.cos(a*.4+b*.27)
            a+=nx*shift;b+=nz*shift
            if shore(a,b)>2:
                rock(a,b,rng.uniform(3.8,6.8),rng.uniform(1.4,3.6))
            else:
                rock(a,b,rng.uniform(3.4,7.1),rng.uniform(.7,3.6),SPLINTER,0)


def mountain_ring():
    rings=[]
    for band,(r,y) in enumerate([(350,-4),(455,10),(580,38),(725,70)]):
        points=[]
        for i in range(128):
            a=i*math.tau/128
            # A broad, rounded ridge with a lower saddle to the east.
            relief=(.38+.23*math.sin(a*3+.4)+.12*math.cos(a*5-.6)+.04*math.cos(a*17))
            east=math.exp(-((math.atan2(math.sin(a-1.65),math.cos(a-1.65)))/.5)**4)
            rr=r+21*math.sin(a*4+.7)
            points.append((rr*math.cos(a)-35,y+(relief*53+east*22)*(band/3),rr*math.sin(a)+120))
        rings.append(points)
    for i in range(128):
        j=(i+1)%128
        for k in range(3):
            face((rings[k][i],rings[k+1][i],rings[k+1][j],rings[k][j]),CLOUD)
    # Uneven treetops on the far shoreline keep the waterline distinct from the mountains.
    for i in range(340):
        a=i*math.tau/340; x=-52+math.cos(a)*rng.uniform(319,335);z=143+math.sin(a)*rng.uniform(216,230)
        if z<-37 and abs(x)<150:continue
        tree(x,z,rng.uniform(12,26),rng.randrange(4),a+math.pi*.5)


def sign_texture():
    w,h=256,288
    im=Image.new('RGBA',(w,h),(163,122,61,255));pen=ImageDraw.Draw(im)
    rand=random.Random(1935)
    for y in range(h):
        tone=rand.uniform(-3,3)+3*math.sin(y*.22)
        pen.line((0,y,w,y),fill=(int(173+tone),int(135+tone),int(67+tone)))
    outline=[(round(u*(w-1)),round(v*(h-1))) for u,v in SIGN_SHAPE]
    pen.line(outline+[outline[0]],fill=(76,53,33),width=5,joint='curve')
    inside=[(128+(x-128)*.948,147+(y-147)*.952) for x,y in outline]
    pen.line(inside+[inside[0]],fill=(125,85,43),width=2,joint='curve')
    def font(name,size):
        try:return ImageFont.truetype(name,size)
        except OSError:return ImageFont.truetype('DejaVuSerif.ttf',size)
    f=font('georgiab.ttf',20)
    title='WELCOME TO';advance=[f.getlength(c) for c in title];x=128-sum(advance)/2
    for c,step in zip(title,advance):
        cx=x+step/2
        pen.text((cx,58+12*((cx-128)/85)**2),c,font=f,anchor='mm',fill=(54,54,37))
        x+=step
    for label,y,size in [('CAMP',98,34),('CRYSTAL LAKE',139,30)]:
        ff=font('georgiab.ttf',size)
        while ff.getlength(label)>208:
            size-=1;ff=font('georgiab.ttf',size)
        pen.text((129,y+1),label,anchor='mm',font=ff,fill=(102,68,39))
        pen.text((128,y),label,anchor='mm',font=ff,fill=(79,38,33))
    # The original gate carries a little painted summer view, even in winter.
    art=Image.new('RGB',(158,76),(112,140,146));d=ImageDraw.Draw(art)
    d.ellipse((109,10,121,22),fill=(182,178,137))
    d.polygon([(-3,40),(18,26),(36,30),(59,15),(69,17),(95,29),(119,24),(161,41),(162,55),(-5,55)],fill=(68,92,88))
    d.polygon([(-3,34),(17,37),(41,34),(61,39),(82,30),(111,41),(138,31),(163,40),(162,54),(-3,54)],fill=(47,75,64))
    d.rectangle((0,47,158,76),fill=(76,110,120))
    for j in range(66):
        xx=rand.randrange(158);yy=rand.randrange(48,77)
        d.line((xx,yy,xx+rand.randrange(2,13),yy),fill=rand.choice([(101,133,133),(90,122,129),(63,94,100)]))
    for xx in [4,10,19,28,124,139,146,151,155]:
        ht=rand.randrange(12,30);d.polygon([(xx-5,50),(xx,48-ht),(xx+5,48)],fill=(41,65,56))
    d.line((100,46,100,28,104,42,101,42),fill=(196,191,154))
    d.line((95,46,106,46,104,48,97,48),fill=(55,57,51))
    mask=Image.new('L',art.size);ImageDraw.Draw(mask).ellipse((0,0,157,75),fill=255)
    pen.ellipse((46,171,209,252),fill=(69,57,36),outline=(103,68,38),width=2)
    im.paste(art,(49,174),mask)
    pen.text((128,263),'EST. 1935',anchor='mm',font=font('georgiab.ttf',14),fill=(57,47,34))
    for x,y in [(24,74),(232,74),(23,251),(233,251)]:
        pen.ellipse((x-1,y-1,x+1,y+1),fill=(57,49,36))
    return im.tobytes()


def winter_material():
    # Tileable linear channels: a warped subsurface fracture network, two
    # scales of wind-packed snow, and fine crystalline grain.
    n=1024
    gy,gx=np.indices((n,n),dtype=np.float32)/n
    random_field=np.random.default_rng(19800509)
    def noise(x,y,k):
        grid=random_field.random((k,k),dtype=np.float32)
        x=x*k; y=y*k
        ix=np.floor(x).astype(int); iy=np.floor(y).astype(int)
        fx=x-ix;fy=y-iy
        fx=fx*fx*(3-2*fx);fy=fy*fy*(3-2*fy)
        a=grid[iy%k,ix%k]*(1-fx)+grid[iy%k,(ix+1)%k]*fx
        b=grid[(iy+1)%k,ix%k]*(1-fx)+grid[(iy+1)%k,(ix+1)%k]*fx
        return (a*(1-fy)+b*fy).astype(np.float32)
    wx=gx+.043*(noise(gx,gy,5)-.5)+.006*(noise(gx,gy,29)-.5)
    wy=gy+.038*(noise(gy,gx,7)-.5)+.006*(noise(gy,gx,27)-.5)
    k=7
    x=wx*k;y=wy*k;ix=np.floor(x).astype(int);iy=np.floor(y).astype(int)
    points=.14+.72*random_field.random((k,k,2))
    nearest=np.full_like(x,10);second=nearest.copy()
    for i in (-1,0,1):
        for j in (-1,0,1):
            sites=points[(iy+j)%k,(ix+i)%k]
            d=(ix+i+sites[:,:,0]-x)**2+(iy+j+sites[:,:,1]-y)**2
            second=np.minimum(second,np.maximum(nearest,d))
            nearest=np.minimum(nearest,d)
    gap=np.sqrt(second)-np.sqrt(nearest)
    fault=np.exp(-gap*220)*.79+np.exp(-gap*34)*.21
    powder=noise(gx,gy,4)*.46+noise(gx,gy,11)*.30+noise(gx,gy,31)*.16+noise(gx,gy,97)*.08
    frost=noise(gx+gy,gy,18)*.46+noise(gx+gy,gy,48)*.34+noise(gx,gy,130)*.20
    grain=random_field.random((n,n),dtype=np.float32)
    return np.uint8(np.clip(np.stack([fault,powder,frost,grain],axis=-1),0,1)*255+.5).tobytes()


def walking_space():
    # The stock AI graph belongs to Dearborn. Rasterize the very same convex
    # footprints as native_map for the lake's chase routes. Allow a little
    # extra turning room beyond Jason's 3.5-unit collision radius.
    zz,xx=np.indices((144,192))
    xx=2*xx-192
    zz=2*zz-88
    clear=np.ones(xx.shape,bool)
    for poly in solids:
        xs,zs=zip(*poly)
        near=((xx>min(xs)-5)&(xx<max(xs)+5)&(zz>min(zs)-5)&(zz<max(zs)+5))
        if not near.any():continue
        x,z=xx[near],zz[near]
        left=right=np.ones(len(x),bool)
        outside=np.ones(len(x),bool)
        for (ax,az),(bx,bz) in zip(poly,poly[1:]+poly[:1]):
            u,v=bx-ax,bz-az
            side=(z-az)*u-(x-ax)*v
            left=left & (side>=0)
            right=right & (side<=0)
            t=np.clip(((x-ax)*u+(z-az)*v)/(u*u+v*v),0,1)
            outside &= (x-ax-u*t)**2+(z-az-v*t)**2 > 4.25**2
        clear[near] &= outside & ~(left|right)
    clear[[0,-1],:]=False
    clear[:,[0,-1]]=False
    return b'NAV1'+clear.tobytes()


def native_map():
    # Preserve the game's mission locator and loadout tables. Replace the
    # scenery, scene cells, walkable floor and obstruction lists for this slot.
    data=bytearray((MAPS/'ArcMap1.BIN').read_bytes())
    word=lambda p:struct.unpack_from('<I',data,p)[0]
    off=lambda p:word(p)-BASE
    def set_word(p,value):struct.pack_into('<I',data,p,value)
    def append(raw):
        data.extend(bytes(-len(data)%4));at=len(data);data.extend(raw);return BASE+at
    for address in (4,8,0x6c):set_word(address,0)
    loc=off(0x44)
    # Heading, position and floor are authored with the new composition.
    for i in range(word(0x18)):
        at=loc+i*32;tag=word(at+8)
        if tag not in (521680107,14566363):continue
        actor,target=(ASH_END,LAND) if tag==521680107 else (LAND,ASH_END)
        x,_,z=actor
        fx,_,fz=(target-actor)/np.linalg.norm(target-actor)
        struct.pack_into('<2f',data,at,x+ORIGIN[0],z+ORIGIN[2])
        struct.pack_into('<4f',data,at+12,ORIGIN[1],fx,0,fz)
    # One floor chunk per spatial cell, ordered with boardwalks above the ice.
    cols,rows=struct.unpack_from('<HH',data,0x58)
    cell_lists=[[] for _ in range(cols*rows)]
    chunks={}
    def cells(x0,z0,x1,z1,margin=0):
        for j in range(max(0,math.floor((z0+ORIGIN[2]-margin)/32)),min(rows,math.floor((z1+ORIGIN[2]+margin)/32)+1)):
            for i in range(max(0,math.floor((x0+ORIGIN[0]-margin)/32)),min(cols,math.floor((x1+ORIGIN[0]+margin)/32)+1)):
                yield j*cols+i
    for tri in floors:
        xs,ys,zs=zip(*tri)
        for i in cells(min(xs),min(zs),max(xs),max(zs),.01):chunks.setdefault(i,[]).append(tri)
    packed=bytearray()
    for i,tris in chunks.items():
        cell_lists[i].append(0x4000+len(packed)//28)
        points={};triangles=[]
        for tri in tris:
            for x,y,z in tri:
                key=(x+ORIGIN[0],y+ORIGIN[1],z+ORIGIN[2])
                if key not in points:points[key]=len(points)
                triangles.append(points[key])
        x0=i%cols*32;z0=i//cols*32
        vp=append(b''.join(struct.pack('<3f',*v) for v in points))
        ip=append(struct.pack('<%dH'%len(triangles),*triangles))
        packed+=struct.pack('<4f2H2I',x0-.02,x0+32.02,z0-.02,z0+32.02,len(points),len(tris),vp,ip)
    set_word(0x20,len(chunks));set_word(0x60,append(packed))
    walls=bytearray()
    for poly in solids:
        xs,zs=zip(*poly);x0,x1=min(xs),max(xs);z0,z1=min(zs),max(zs)
        tag=0x5000+len(walls)//36
        for i in cells(x0,z0,x1,z1,5):cell_lists[i].append(tag)
        coords=append(b''.join(struct.pack('<ff',x+ORIGIN[0],z+ORIGIN[2]) for x,z in poly))
        walls+=struct.pack('<6f2I2H',x1+ORIGIN[0],x0+ORIGIN[0],105,45,z1+ORIGIN[2],z0+ORIGIN[2],
                           len(poly)|0x100,coords,0,tag&4095)
    set_word(0x10,len(solids));set_word(0x3c,append(walls))
    items=bytearray();grid=off(0x50)
    if len(solids)>=4096 or max(map(len,cell_lists))>255:
        raise ValueError('Lake exceeds native obstruction limits')
    for i,tags in enumerate(cell_lists):
        # Sector zero looks into itself. Actor-list links are initialised by the guest.
        struct.pack_into('<IHHBBBB',data,grid+12*i,(len(items)//2)<<8,0,0, len(tags),0,0,0)
        items+=struct.pack('<%dH'%len(tags),*tags)
    set_word(0x54,append(items));set_word(0x1c,1);set_word(0x48,append(struct.pack('<I',1)))
    return data


def main():
    terrain();waterfront();mountain_ring()
    tex=sign_texture()
    header=struct.pack('<4s6I',b'CLK4',len(vertices),len(indices),len(plan),256,288,1024)
    lines=b''.join(struct.pack('<4f',a[0]+ORIGIN[0],a[1]+ORIGIN[2],b[0]+ORIGIN[0],b[1]+ORIGIN[2]) for a,b in plan)
    scene=header+lines+b''.join(vertices)+np.asarray(indices,dtype='<u4').tobytes()+tex+winter_material()+camp.light.tobytes()+camp.layers()+walking_space()
    if len(vertices)>500000 or len(indices)>1500000 or len(plan)>2048:
        raise ValueError('Lake exceeds renderer limits')
    install(MAPS/'CrystalLake.scene',scene)
    install(MAPS/'CrystalLake.BIN',native_map())
    print('Bonus area',len(vertices),'vertices,',len(indices)//3,'triangles,',len(floors),'native floor triangles')


if __name__=='__main__':main()
