"""Build the Crystal Lake encounter's native Xbox mesh, textures and mission.

Run from any directory with Pillow and numpy installed. All outputs have unique
names. The disc's arcade map, civilian library and campaign scripts are inputs.
"""
import io
import math
import os
from pathlib import Path
import struct
import tempfile

import numpy as np
from PIL import Image

from build_ash_model import VERTEX, build_strip, strip_triangles, subdivide
from crystal_lake_mask import broken_faceplate
from crystal_lake_stage import aim, rotate
from jason_animations import BUILD, retarget, skeleton
from jason_materials import TILES, atlas
from jason_face import dentition, fitted_shell, head_surface, orbital_liners
from jason_hands import fitted_digits
from build_costume_preview import REGISTERS

PROJECT = Path(__file__).resolve().parents[1]
GAME = PROJECT / 'game'
ART = PROJECT / 'media/costumes'
LAKE_ART = PROJECT / 'media/crystal-lake'
U32 = struct.Struct('<I')
TAU = math.tau


def bc1_mips(image,side,count):
    data=bytearray()
    for level in range(count):
        stream=io.BytesIO()
        size=side>>level
        image.resize((size,size), Image.Resampling.LANCZOS).save(stream,'DDS',pixel_format='DXT1')
        dds=stream.getvalue()
        if dds[84:88] != b'DXT1': raise ValueError('Pillow DDS encoder did not produce BC1')
        data.extend(dds[128:])
    return data


def texture_archive(image):
    b = (GAME/'ANM/Textures/CrowdTex.xmf').read_bytes()
    header = bytearray(b[:40]); ix, ox, rx, tx, _ = sections(b)
    fx = bytearray(b'FXMF' + bytes(124))
    log_size = image.width.bit_length()-1
    if image.size != (1<<log_size,1<<log_size): raise ValueError('Expected a square power-of-two atlas')
    mip_count = log_size-2  # native chain ends at 8 by 8
    fx+=bc1_mips(image,image.width,mip_count)
    # The retail costume system searches the crowd texture dictionary by tag.
    # Each original tag gets its own descriptor pointing to the same pixel data.
    for i in range(u32(header,16)):
        desc=u32(tx,8+16*i)
        format_word = log_size<<24 | log_size<<20 | mip_count<<16 | 0x0C29
        struct.pack_into('<5I',tx,desc,0x40001,128,0,format_word,0)
    U32.pack_into(header,36,len(fx))
    return b''.join((header,ix,ox,rx,tx,fx))


def u32(data, pos):
    return U32.unpack_from(data,pos)[0]


def sections(data):
    pos=40
    chunks=[]
    for n in struct.unpack_from('<5I',data,20):
        chunks.append(bytearray(data[pos:pos+n]))
        pos+=n
    return chunks


def single(reg):
    return (reg,-96,-96,255,0,0)


def between(y, keys):
    for (a,ra),(b,rb) in zip(keys,keys[1:]):
        if y<=b:
            t=np.clip((y-a)/(b-a),0,1)
            w=round(255*(1-t))
            return (ra,rb,-96,w,255-w,0)
    return single(keys[-1][1])


def torso(y):
    return between(y,[(6.65,-93),(7.6,-66),(8.65,-63),(9.7,-63)])


def arm(x):
    regs = [REGISTERS[i] for i in ((24,25,26) if x<0 else (15,16,17))]
    return between(abs(x),[(1.35,regs[0]),(2.45,regs[0]),(3.16,regs[1]),(4.23,regs[1]),(4.63,regs[2])])


def uv(tile,u,v):
    x,y,w,h=TILES[tile]
    return ((x+2+u*(w-4))/512,(y+2+v*(h-4))/512)


class Mesh:
    def __init__(self):
        self.vertices=[]
        self.triangles=[]

    def add(self,points,faces):
        # Local normals are blended over garment panels, with hard edges
        # retained by separate surfaces for the blade bevel and the boot sole.
        normals=np.zeros((len(points),3))
        for a,b,c in faces:
            pa,pb,pc=(np.asarray(points[i][0]) for i in (a,b,c))
            normal=np.cross(pb-pa,pc-pa)
            for i in (a,b,c): normals[i]+=normal
        # A UV cut duplicates vertices. Average the area-weighted normals on
        # that cut before packing, otherwise the cloth shades as two panels.
        welded = {}
        keys = [tuple(round(float(v),5) for v in p) for p,_,_ in points]
        for key,n in zip(keys,normals):
            if key in welded: welded[key] += n
            else: welded[key] = n.copy()
        base=len(self.vertices)
        for (p,weights,coord),key in zip(points,keys):
            n = welded[key]
            n=n/max(np.linalg.norm(n),1.e-10)
            self.vertices.append(VERTEX.pack(*p,*weights,*n,*coord))
        self.triangles.extend(tuple(base+i for i in tri) for tri in faces)

    def grid(self,rows,tile,reverse=False,omit=None):
        pts=[];tris=[];width=len(rows[0])
        for i,row in enumerate(rows):
            for j,(p,weights) in enumerate(row):
                pts.append((p,weights,uv(tile,j/(width-1),1-i/(len(rows)-1))))
                if i and j and not (omit and omit(i-1,j-1)):
                    a=i*width+j-width-1
                    for tri in ((a,a+1,a+width+1),(a,a+width+1,a+width)):
                        tris.append(tri[::-1] if reverse else tri)
        self.add(pts,tris)

    def cap(self,row,tile,outward):
        ring=row[:-1]
        coords=np.array([p for p,_ in ring])
        middle=coords.mean(axis=0)
        # Boundary points keep the same weights as the adjoining surface.
        # Fan centers blend the influences used by the circumference.
        influences={}
        for _,weights in ring:
            for joint,weight in zip(weights[:3],weights[3:]):
                influences[joint]=influences.get(joint,0)+weight
        top=sorted(influences,key=influences.get,reverse=True)[:3]
        top=(top+[-96]*3)[:3]
        strength=[influences.get(j,0) if j!=-96 else 0 for j in top]
        amounts=[round(255*s/max(1,sum(strength))) for s in strength]
        amounts[0]+=255-sum(amounts)
        pts=[(middle,(*top,*amounts),uv(tile,.5,.5))]
        for k,(p,weights) in enumerate(ring):
            a=TAU*k/len(ring)
            pts.append((p,weights,uv(tile,.5+.45*math.cos(a),.5+.45*math.sin(a))))
        normal=np.cross(coords[0]-middle,coords[1]-middle)
        sign=np.dot(normal,outward)>0
        faces=[(0,k+1,(k+1)%len(ring)+1) for k in range(len(ring))]
        self.add(pts,faces if sign else [t[::-1] for t in faces])

    def rings(self,levels,tile,weights,n=24,opening=0,rags=0,seam=0,omit=None):
        rows=[]
        for k,(y,rx,rz,cx,cz) in enumerate(levels):
            row=[]
            for i in range(n+1):
                a=seam+opening+(TAU-2*opening)*i/n
                ripple=(.023*math.sin(5*a+.3*y)+.015*math.cos(9*a-y)) if tile in ('coat','jeans','shirt') else 0
                drop=rags*(.29*(1+math.sin(5*a))+.25*(1+math.sin(11*a+.3))+.13*(1+math.cos(17*a))) if k==0 else 0
                p=(cx+(rx+ripple)*math.sin(a),y-drop,cz+(rz+ripple)*math.cos(a))
                row.append((p,weights(p)))
            rows.append(row)
        self.grid(rows,tile,omit=omit)
        if not opening:
            self.cap(rows[0],tile,(0,-1,0))
            self.cap(rows[-1],tile,(0,1,0))
        return rows

    def tube(self,path,radii,tile,weights,n=7):
        centers=np.array(path,dtype=float)
        rows=[]
        for i,(c,r) in enumerate(zip(centers,radii)):
            axis=centers[min(i+1,len(path)-1)]-centers[max(i-1,0)]
            axis/=np.linalg.norm(axis)
            pole=np.eye(3)[int(np.argmin(np.abs(axis)))] if i==0 else a
            a=pole-axis*np.dot(pole,axis)
            a/=max(1.e-9,np.linalg.norm(a))
            b=np.cross(axis,a)
            ring=[c+r*(a*math.cos(TAU*j/n)+b*math.sin(TAU*j/n)) for j in range(n+1)]
            rows.append([(p,weights(p)) for p in ring])
        self.grid(rows,tile)
        self.cap(rows[0],tile,centers[0]-centers[1])
        self.cap(rows[-1],tile,centers[-1]-centers[-2])

    def panel(self,rows,tile,weights,reverse=False):
        self.grid([[(p,weights(p)) for p in row] for row in rows],tile,reverse)


WRIST_TURN=rotate((0,1,0),math.radians(-36))
RIGHT_WRIST=np.array((-4.390,9.262,-.388))
GRIP_CENTER=RIGHT_WRIST+WRIST_TURN@(np.array((-5.05,9.04,-.38))-RIGHT_WRIST)
BLADE_AXIS=WRIST_TURN@np.array((-.64,0,math.sqrt(1-.64**2)))


def blade_center(reach, rise=0):
    return GRIP_CENTER+reach*BLADE_AXIS+(0,rise,0)


def retail_hands(mesh):
    data=(GAME/'ANM/Male/Male.XBD').read_bytes()
    ix,obj,_,_,stream=sections(data)
    entry=u32(ix,4+68)
    group=u32(obj,entry)+3*76
    vb=u32(obj,u32(obj,group+64)+4)
    start=u32(obj,vb+4)+VERTEX.size*u32(obj,group+68)
    count=u32(obj,group+4)
    vertices=[bytes(stream[i:i+VERTEX.size]) for i in range(start,start+count*VERTEX.size,VERTEX.size)]
    index=u32(obj,u32(obj,entry+8)+4)+2*u32(obj,group+16)
    strip=struct.unpack_from('<%dH'%u32(obj,group+8),obj,index)
    vertices,faces=fitted_digits(vertices,list(strip_triangles(strip)),uv)
    vertices,strip=subdivide(vertices,faces)
    joints,parents,*_=skeleton(data[40+sum(struct.unpack_from('<5I',data,20)):])
    # Flex the phalanges about the original knuckles, then oppose the thumb.
    # Bake the grip to the blade wrist so inherited damage poses cannot let it go.
    turn={26:WRIST_TURN,27:rotate((0,0,1),1.21),28:rotate((0,0,1),1.46),
          29:rotate((0,0,1),1.33),30:rotate((0,0,1),1.48)}
    # Oppose the thumb across the finger pads on the wrapped side of the hilt.
    a,b=(np.array(joints[j][1:]) for j in (31,32))
    tip=np.array((-5.51,9.127,.43))
    target=np.array((-5.35,8.985,-.296))
    direction=target-a
    dist=np.linalg.norm(direction)
    direction/=dist
    upper=np.linalg.norm(b-a);lower=np.linalg.norm(tip-b)
    along=(upper*upper+dist*dist-lower*lower)/(2*dist)
    pole=np.array((-.32,-.12,.58))
    pole-=np.dot(pole,direction)*direction
    middle=a+along*direction+math.sqrt(max(0.,upper*upper-along*along))*pole/np.linalg.norm(pole)
    turn[31]=aim(b-a,middle-a)
    turn[32]=turn[31].T@aim(turn[31]@(tip-b),target-middle)@turn[31]
    pose={}
    for j,(_, *pivot) in enumerate(joints):
        matrix=np.eye(4)
        if j in turn:
            matrix[:3,:3]=turn[j]
            matrix[:3,3]=pivot-turn[j]@pivot
        pose[REGISTERS[j]]=matrix if parents[j]<0 else pose[REGISTERS[parents[j]]]@matrix
    base=len(mesh.vertices)
    for vertex in vertices:
        v=VERTEX.unpack(vertex)
        pos,norm,weights=np.array(v[:3]),np.array(v[9:12]),v[3:9]
        if pos[0]<0:
            if pos[0]<-5.53 and pos[2]<-.025:
                digit=int(np.argmin(abs(np.array((-.11,-.267,-.438,-.580))-pos[2])))
                hinge=(-5.69,-5.76,-5.72,-5.60)[digit]
                if pos[0]<hinge:
                    # The crowd has two finger pivots. Curl the terminal segment
                    # around the grip as well, including its inset nail plate.
                    bend=rotate((0,0,1),.82*min(1,(hinge-pos[0])/.13))
                    pivot=np.array((hinge,9.27,pos[2]))
                    pos=pivot+bend@(pos-pivot)
                    norm=bend@norm
            matrix=sum(pose[j]*(w/255.) for j,w in zip(weights[:3],weights[3:]) if w)
            pos=matrix[:3,:3]@pos+matrix[:3,3]
            norm=np.linalg.solve(matrix[:3,:3].T,norm)
            norm/=max(np.linalg.norm(norm),1.e-8)
            weights=single(REGISTERS[26])
        mesh.vertices.append(VERTEX.pack(*pos,*weights,*norm,*v[12:14]))
    mesh.triangles.extend((base+a,base+b,base+c) for a,b,c in strip_triangles(strip))


def trousers(mesh):
    # Each loop at the fork shares its inner edge with the opposite leg.
    # The outer edges continue into a single seat and waistband.
    points, faces = [], []
    segments = 24
    levels = [(1.03,1.13,.515,.515,-.16),(1.25,1.11,.53,.52,-.15),
              (1.64,1.07,.50,.50,-.11),(2.38,.99,.48,.49,-.02),
              (3.04,.90,.485,.51,.05),(3.48,.83,.51,.54,.10),
              (3.77,.79,.53,.55,.11),(4.10,.75,.555,.56,.07),
              (4.62,.69,.57,.58,-.01),(5.06,.65,.58,.61,-.06)]
    for side,thigh,shin,foot in ((1,-78,-75,-72),(-1,-90,-87,-84)):
        previous = None
        def row(positions, start=0):
            nonlocal previous
            indices=[]
            for j,(x,y,z) in enumerate(positions):
                # The inseam becomes one welded edge. Both sides must use the
                # pelvis at the shared vertices or the seam opens in a stride.
                pelvis = min(1,max(0,(y-5.15)/1.45 + .68*max(0,1-abs(x)/.76)))
                if y>=5.45 and abs(x)<1.e-5: pelvis=1
                if y <= 4.65:
                    weights=between(y,[(.74,foot),(1.28,shin),(3.18,shin),(4.29,thigh)])
                else:
                    w=round(255*pelvis)
                    weights=(thigh,-93,-96,255-w,w,0) if w<255 else single(-93)
                indices.append(len(points))
                points.append(((x,y,z),weights,uv('jeans',(start+j)/segments,(6.95-y)/6.0)))
            if previous is not None:
                for j in range(len(indices)-1):
                    a,b=previous[start+j:start+j+2]
                    c,d=indices[j:j+2]
                    faces.extend(((a,b,d),(a,d,c)) if side>0 else ((a,d,b),(a,c,d)))
            previous=indices
        for y,c,rx,rz,cz in levels:
            # The longitudinal UV edges share their normals and dye.
            row([(side*(c+rx*math.sin(TAU*j/segments)),y,
                  cz+rz*math.cos(TAU*j/segments)) for j in range(segments+1)])
            if y==levels[0][0]:
                mesh.cap([(points[i][0],points[i][1]) for i in previous],'jeans',(0,-1,0))
        def fork(j):
            a=TAU*j/segments
            if j<=segments//2:
                return (side*1.23*math.sin(a),6.04,-.11+.74*math.cos(a))
            return (0,6.04-.54*math.sin(a-math.pi)**1.4,-.11+.74*math.cos(a))
        # Last vertex is identical to the first, including bone weights.
        crotch=[fork(j) for j in range(segments)]+[fork(0)]
        row(crotch)
        for y,rx,rz in ((6.33,1.20,.75),(6.61,1.15,.735),(6.93,1.10,.70)):
            row([(side*rx*math.sin(TAU*j/segments),y,-.11+rz*math.cos(TAU*j/segments))
                 for j in range(segments//2+1)])
    mesh.add(points,faces)
    mesh.cap([((1.10*math.sin(TAU*j/segments),6.93,-.11+.70*math.cos(TAU*j/segments)),
               single(-93)) for j in range(segments+1)],'jeans',(0,1,0))


def build_mesh(masked=True):
    body,boots,head,hands=[Mesh() for _ in range(4)]
    # The crowd rest pose uses +Z forward, with Jason's right arm at negative X.
    trousers(body)
    for s in (-1,1):
        foot = -84 if s<0 else -72
        boot=lambda p: single(foot)
        for tile,levels in [('leather',[(.04,.61,.98,.21),(.14,.64,1.00,.21),(.28,.64,.99,.20),(.34,.60,.94,.18)]),
                            ('leather',[(.30,.60,.93,.18),(.46,.56,.9,.18),(.62,.52,.69,.05),
                                        (.82,.46,.52,-.15),(1.18,.46,.48,-.17),(1.39,.47,.47,-.17)])]:
            boots.rings([(y,rx,rz,1.15*s,z) for y,rx,rz,z in levels],tile,boot,20)
        for y,z in ((.57,.73),(.67,.58),(.77,.43)):
            for slant in (-1,1):
                boots.tube([(1.15*s-.23,y-.02*slant,z-.02),(1.15*s,y+.025,z+.07),
                            (1.15*s+.23,y+.02*slant,z-.02)],[.021,.028,.021],'lining',boot,5)
    skin=lambda p:torso(p[1])
    body.rings([(6.48,1.21,.805,0,-.12),(6.55,1.225,.82,0,-.12),
                (6.79,1.21,.81,0,-.13),(7.14,1.15,.79,0,-.13),
                (7.72,1.13,.81,0,-.14),(8.22,1.21,.85,0,-.16),
                (8.76,1.36,.89,0,-.20),(9.20,1.50,.86,0,-.23),
                (9.54,1.25,.70,0,-.245),(9.74,.76,.52,0,-.25),
                (9.84,.47,.42,0,-.25)],'shirt',skin,n=32,seam=math.pi)
    # The ripped back opens over an opaque inset. It moves with the same
    # torso registers as the coat, even when the knockdown twists the spine.
    tear=[(16,19),(15,20),(14,21),(13,22),(14,21),(15,20),(16,19),(17,18)]
    coat=body.rings([(5.93,1.48,.98,0,-.17),(6.38,1.44,.94,0,-.15),(7.05,1.39,.94,0,-.15),
                (7.75,1.35,.98,0,-.15),(8.58,1.52,1.02,0,-.16),(9.24,1.68,.96,0,-.21),
                (9.51,1.55,.86,0,-.20),(9.78,1.14,.67,0,-.22),(9.92,.68,.55,0,-.23)],
               'coat',skin,n=36,opening=.40,rags=.43,omit=lambda i,j: tear[i][0]<=j<=tear[i][1])
    # Sew the stand to the actual neckline, across the shoulder gap, and
    # wrap the sweater collar around the neck at the foot of the jaw.
    facing=[]
    for width,height,depth,drop in ((.49,10.00,.43,.05),(.62,10.04,.49,.17),(.89,9.83,.62,.30)):
        row=[]
        for i in range(37):
            a=.40+(TAU-.80)*i/36
            y=height-drop*max(0,math.cos(a))
            p=(width*math.sin(a),y,-.23+depth*math.cos(a));row.append((p,skin(p)))
        facing.append(row)
    body.grid([coat[-1],facing[0]],'lining')
    body.grid(facing,'coat',reverse=True)
    def neck_weights(p):
        return between(p[1],[(9.52,-63),(9.91,-60),(10.32,-57)])
    collar=[]
    for h,rx,rz in ((9.72,.55,.49),(9.86,.53,.48),(10.08,.445,.435),
                    (10.13,.421,.403),(10.11,.375,.36)):
        row=[]
        for a in np.linspace(-math.pi,math.pi,41):
            p=(rx*math.sin(a),h-.055*math.cos(a),-.24+rz*math.cos(a))
            row.append((p,neck_weights(p)))
        collar.append(row)
    body.grid(collar,'collar')
    for s in (-1,1):
        edge=[row[tear[min(i,len(tear)-1)][0 if s<0 else 1]+(s>0)][0] for i,row in enumerate(coat)]
        body.tube(edge,[.032]*len(edge),'lining',skin,6)
        for i in (1,3,4):
            x,y,z=edge[i]
            body.tube([(x,y,z),(x-s*.06,y-.14,z-.04),(x+s*.05,y-.30,z-.02)],
                      [.034,.022,.008],'coat',skin,5)
    for i in range(9):
        y=6.48+i*.318
        z=-.99-.134*math.sin(math.pi*i/10)
        width=.31+.44*math.sin(math.pi*(i+.4)/10)
        body.rings([(y-.085,.095,.058,0,z-.022),(y,.15,.097,.02*math.sin(i),z-.043),
                    (y+.10,.084,.049,0,z)],'vertebra',skin,9)
        for s in (-1,1):
            body.tube([(s*.09,y+.018,z),(s*width*.55,y-.038,z+.018),
                       (s*width*.87,y-.13,z+.082),(s*width,y-.23,z+.19)],
                      [.061,.066,.046,.019],'lining' if i==0 else 'vertebra',skin,7)
    for s in (-1,1):
        # Faced lapels stand proud of the flat, dark shirt at the open front.
        rows=[[(.52,7.10,.72),(.63,7.16,.73)],[(.48,7.86,.80),(.75,8.0,.79)],
              [(.57,8.68,.88),(.94,8.71,.77)],[(.62,9.02,.86),(1.12,9.39,.61)],
              [(.58,9.30,.77),(.91,9.48,.66)],[(.49,9.78,.51),(.73,9.95,.40)]]
        panel=lambda rows,tile:body.panel([[(x*s,y,z) for x,y,z in row] for row in rows],tile,skin,s<0)
        panel(rows,'lining')
        panel([[(.73,6.03,.69),(1.20,6.18,.47)],[(.68,6.68,.74),(1.19,6.83,.48)],
               [(.70,6.77,.76),(1.20,6.94,.48)]],'coat')
        # The sleeve cross-sections follow the native arm registers through the elbow.
        levels=[(.96,.53,.51),(1.34,.73,.68),(1.67,.69,.65),(2.1,.59,.58),(2.58,.55,.54),
                (2.77,.58,.57),(2.99,.49,.52),(3.2,.56,.57),(3.74,.51,.50),(4.18,.45,.47),(4.54,.46,.46)]
        rows=[]
        for k,(x,ry,rz) in enumerate(levels):
            row=[]
            for j in range(23):
                a=TAU*j/22;w=.03*math.cos(5*a+x)
                reach=x+(.1*math.sin(7*a)+.07*math.cos(3*a) if k==len(levels)-1 else 0)
                p=(s*reach,9.25+(ry+w)*math.cos(a),-.38+(rz+w)*math.sin(a))
                row.append((p,arm(p[0])))
            rows.append(row)
        # Horizontal ripples bunch at the elbow and cuff, and flatten where
        # the sleeve stretches across the outside of the upper arm.
        bunched=[]
        length=[entry[0] for entry in levels]
        for reach in sorted(set(length+list(np.arange(2.40,4.44,.097)))):
            ry=np.interp(reach,length,[entry[1] for entry in levels])
            rz=np.interp(reach,length,[entry[2] for entry in levels])
            ring=[]
            for j in range(23):
                a=TAU*j/22
                loc=reach+.14*math.sin(a+.6*reach)+.065*math.sin(2*a-reach)
                fold=0.
                for h,amount in ((2.65,.073),(2.94,.10),(3.22,.091),(3.55,.066),(4.01,.044)):
                    fold+=amount*(math.exp(-((loc-h)/.080)**2)-.64*math.exp(-((loc-h-.10)/.085)**2))
                p=(s*reach,9.25+(ry+fold)*math.cos(a),-.38+(rz+fold)*math.sin(a))
                ring.append((p,arm(p[0])))
            bunched.append(ring)
        bunched[0]=rows[0];bunched[-1]=rows[-1]
        # Vertex spacing is denser at the elbow. Use actual length for the
        # texture and place the dark cuff at the wrist on both arms.
        sleeve_points=[];sleeve_tri=[]
        for k,ring in enumerate(bunched):
            longitudinal=(abs(ring[0][0][0])-.96)/(4.54-.96)
            for j,(p,weights) in enumerate(ring):
                sleeve_points.append((p,weights,uv('sleeve',j/22,max(0,min(1,longitudinal)))))
                if k and j:
                    i=k*23+j
                    for tri in ((i-24,i-23,i),(i-24,i,i-1)):
                        sleeve_tri.append(tri[::-1] if s<0 else tri)
        body.add(sleeve_points,sleeve_tri)
        body.cap(rows[-1],'lining',(s,0,0))
        wrist=[]
        for x,ry,rz in ((4.04,.28,.28),(4.26,.26,.25),(4.39,.20,.22),(4.49,.145,.17),(4.58,.10,.125)):
            ring=[]
            for j in range(19):
                a=TAU*j/18
                p=(s*x,9.24+ry*math.cos(a),-.36+rz*math.sin(a))
                ring.append((p,arm(p[0])))
            wrist.append(ring)
        hands.grid(wrist,'skin',reverse=s<0)
        hands.cap(wrist[0],'skin',(-s,0,0))
        hands.cap(wrist[-1],'skin',(s,0,0))
    retail_hands(hands)
    hr=lambda p:single(-57)
    # The neck fans out at the clavicles and runs up underneath the angle
    # of the mandible. Its paired tendons follow that diagonal in the paint.
    neck=[]
    for y in np.linspace(9.49,10.48,22):
        t=(y-9.49)/.99
        rx=np.interp(t,[0,.35,.62,.80,1],[.49,.40,.350,.383,.459])
        rz=np.interp(t,[0,.45,.70,1],[.446,.374,.345,.411])
        row=[]
        for a in np.linspace(-math.pi,math.pi,45):
            tendon=.043*math.exp(-((abs(a)-(.38+.94*t))/.18)**2)
            throat=.030*math.exp(-(a/.32)**2-((t-.60)/.20)**2)
            p=((rx+tendon)*math.sin(a),y,-.24+(rz+tendon+throat)*math.cos(a))
            row.append((p,neck_weights(p)))
        neck.append(row)
    head.grid(neck,'neck')
    head.cap(neck[0],'neck',(0,-1,0))
    head.cap(neck[-1],'neck',(0,1,0))
    head_surface(head,hr,uv)
    dentition(head,hr,uv)
    if masked:
        head.rings([(10.67,.665,.595,0,-.20),(10.77,.67,.60,0,-.20)],'leather',hr)
        orbital_liners(head,hr,uv)
    # The sparse, damp hair falls from the occiput along the nape.
    for side in (-1,1):
        # The ear joins the temple with a pinna and inner fold at actual
        # skull depth. The dark inner ear belongs to the retail skin.
        ear=[(side*.54,10.99,-.12),(side*.63,11.00,-.16),(side*.671,10.94,-.198),
             (side*.681,10.83,-.199),(side*.638,10.73,-.185),(side*.588,10.70,-.15)]
        head.tube(ear,[.043,.046,.042,.045,.043,.035],'skin',hr,9)
        head.tube([(side*.624,10.82,-.13),(side*.653,10.88,-.14),(side*.642,10.94,-.15)],
                  [.026,.027,.019],'skin',hr,8)
        for k in range(9):
            a=side*(1.43+.169*k)
            path=[]
            for j in range(5):
                frac=j/4; length=.70+.32*math.sin(k*5.3)**2
                path.append((math.sin(a)*(.57+frac*.21)+.09*frac*math.sin(k+3*frac),
                             11.18+.16*math.cos(k)-length*frac,
                             -.23+(.53+frac*.36)*math.cos(a)-.23*frac*frac))
            head.tube(path,[.012,.016,.012,.007,.003],'socket',hr,5)
    if masked:
        verts,tri,_=broken_faceplate(ART/'jason-mask-shell.obj')
        base=len(head.vertices)
        for (x,y,z),normal,coord in fitted_shell(verts):
            p=(x*1.78,10.78+y*1.73,.48+z*1.73)
            head.vertices.append(VERTEX.pack(*p,*single(-57),*normal,*uv('mask',*coord)))
        head.triangles.extend(tuple(base+i for i in t) for t in tri)
    # The handle crosses the palm from the heel to the index knuckle.
    def blade(p): return single(REGISTERS[26])
    def section(reach, half, thick, rise=0):
        x, y, z = blade_center(reach, rise)
        return [(x+BLADE_AXIS[2]*dz, y+dy, z-BLADE_AXIS[0]*dz) for dy,dz in
                ((0,-thick),(-half,0),(0,thick),(half,0),(0,-thick))]
    hands.panel([section(t,w,h) for t,w,h in
                 [(-.59,.12,.10),(-.50,.15,.12),(.28,.13,.10),(.38,.15,.10)]],
                'leather',blade)
    hands.panel([section(t,w,h,d) for t,w,h,d in
                 [(.36,.18,.065,0),(.68,.19,.06,.01),(2.85,.22,.05,.04),
                  (3.60,.26,.045,.09),(3.93,.17,.032,.19),(4.18,.012,.012,.31)]],
                'steel',blade)
    meshes = [body, boots, head, hands]
    for mesh in meshes:
        for i, vertex in enumerate(mesh.vertices):
            data = list(VERTEX.unpack(vertex))
            data[:3] = [v*s for v,s in zip(data[:3], BUILD)]
            normal = np.asarray(data[9:12]) / BUILD
            data[9:12] = normal / max(np.linalg.norm(normal), 1.e-10)
            mesh.vertices[i] = VERTEX.pack(*data)
    return meshes


def model_package(meshes):
    b=(GAME/'ANM/Male/Male.XBD').read_bytes()
    header=bytearray(b[:40])
    ix,src,rx,tx,_=sections(b)
    anim=b[40+sum(struct.unpack_from('<5I',header,20)):]
    if anim[:4]!=b'CXBD' or struct.unpack_from('<H',anim,4)[0]!=33:
        raise ValueError('Unexpected enemy skeleton')
    ash = (GAME/"ANM/Ash.XBD").read_bytes()
    boot_vertices = [VERTEX.unpack(v) for v in meshes[1].vertices]
    soles = {joint: np.array([v[:3] for v in boot_vertices if v[3] == REGISTERS[joint]])
             for joint in (4,8)}
    blade_line = np.array([blade_center(.36), blade_center(4.18,.31)]) * BUILD
    # Rigid skinned points give the recovery real support at the heels,
    # coat back, mask and seat as Jason rolls his weight between them.
    contact = {}
    for mesh in meshes:
        for raw in mesh.vertices:
            v = VERTEX.unpack(raw)
            if v[6] == 255:
                contact.setdefault(REGISTERS.index(v[3]), []).append(v[:3])
    contact = {joint: np.unique(points, axis=0) for joint, points in contact.items()}
    anim, blade_tracks = retarget(anim, ash[40+sum(struct.unpack_from("<5I",ash,20)):],
                                  soles, blade_line, contact)
    from jason_combat import add_moves
    anim, blade_tracks = add_moves(anim, blade_tracks, soles, blade_line)
    count=u32(header,8)
    if count!=80 or len(ix)!=4+84*count: raise ValueError('Unsupported crowd model')
    strip=[build_strip(m.triangles) for m in meshes]
    ib=b''.join(struct.pack('<%dH'%len(ids),*ids) for ids in strip)
    # Retail LOD and costume indices may change independently of the mission.
    # Each index owns its relocatable scene header but shares immutable mesh data.
    objects=4
    ib_headers=objects+count*76
    ib_start=ib_headers+count*12
    groups=ib_start+len(ib)
    streams=groups+count*4*76
    vb=streams+80*count
    ox=bytearray(vb+12)
    ox[:4]=b'OXMF'
    fx=bytearray(b'FXMF')
    ranges=[]
    for mesh in meshes:
        coords=np.array([VERTEX.unpack(v)[:3] for v in mesh.vertices])
        ranges.append((coords.min(axis=0),coords.max(axis=0)))
        fx.extend(b''.join(mesh.vertices))
    low=np.min([a for a,_ in ranges],axis=0); high=np.max([b for _,b in ranges],axis=0)
    ox[ib_start:groups]=ib
    src_groups=u32(src,4); src_stream=u32(src,20)
    for i in range(count):
        o=objects+76*i;g=groups+304*i;st=streams+80*i;ih=ib_headers+12*i
        original=u32(ix,4+84*i+68)
        rec=bytearray(src[4:80])
        struct.pack_into('<I',rec,0,g)
        struct.pack_into('<3I',rec,8,ih,len(ib),st)
        U32.pack_into(rec,32,u32(src,original+32))
        struct.pack_into('<6f',rec,36,*low,*high)
        U32.pack_into(ix,4+84*i+68,o)
        ox[o:o+76]=rec
        struct.pack_into('<3I',ox,ih,u32(src,u32(src,12)),ib_start,0)
        ox[st:st+80]=src[src_stream:src_stream+80]
        struct.pack_into('<3I',ox,st+4,vb,0,sum(len(m.vertices) for m in meshes))
        start_index=start_vert=0
        for j,(mesh,ids,bounds) in enumerate(zip(meshes,strip,ranges)):
            start=src_groups+76*j
            rec=bytearray(src[start:start+76])
            struct.pack_into('<3I',rec,0,o,len(mesh.vertices),len(ids))
            U32.pack_into(rec,16,start_index)
            a,c=bounds
            struct.pack_into('<9f',rec,28,*a,*c,*((a+c)/2))
            struct.pack_into('<2I',rec,64,st,start_vert)
            ox[g+76*j:g+76*(j+1)]=rec
            start_index+=len(ids);start_vert+=len(mesh.vertices)
    struct.pack_into('<3I',ox,vb,0x800001,4,0)
    struct.pack_into('<5I',header,20,len(ix),len(ox),len(rx),len(tx),len(fx))
    return b''.join((header,ix,ox,rx,tx,fx,anim)), blade_tracks


def mission():
    # Native NAI bytecode. Keep the retail loadout and the first navigable
    # spawn marker from ArcMap1. A single actor is activated on the first tick.
    b=(GAME/'Maps/NAI/ARCMAP1/arc1_1.nai').read_bytes()
    states=struct.unpack_from('<I',b,52)[0]
    code=56+6*states+2
    def block(i):
        a,c,e=struct.unpack_from('<3H',b,56+i*6)
        return list(struct.unpack_from('<%dH'%(c-a),b,code+2*a)),list(struct.unpack_from('<%dH'%(e-c),b,code+2*c))
    init,_=block(0)
    # Native "give weapon" also initializes the hand model and ammo type.
    # This encounter starts with both hands equipped on every fresh attempt.
    assert init[7:10]==[0x801a,2,0] and init[-1]==0x800c
    init=init[:7]+[0x801a,4,0,0x801a,15,36]
    spawn,_=block(1)
    assert spawn[:4]==[0x8000,1,9,3] and spawn[48:54]==[0x8009,0,250,0,1,0]
    # Native spawn, health assignment, and activation. Collapse the waves
    # to one actor. The final state waits on this actor's death.
    health=spawn[48:54]
    health[2]=1600
    # The lake's placement hook sets the combat target as the NPC is created.
    # The final condition still belongs to the retail mission interpreter.
    blocks=[(init+spawn[:8]+health+[0x800c],[0x8005,0,1,0,0xffff])]
    table=bytearray();words=[]
    for actions,conditions in blocks:
        a=len(words);words+=actions;c=len(words);words+=conditions
        table.extend(struct.pack('<3H',a,c,len(words)))
    header=bytearray(b[:56]);U32.pack_into(header,52,len(blocks))
    return header+table+struct.pack('<H',len(words))+struct.pack('<%dH'%len(words),*words)


def install(path,data):
    if path.exists() and path.read_bytes()==data: return
    with tempfile.NamedTemporaryFile(dir=path.parent,delete=False) as target:
        target.write(data);temp=Path(target.name)
    try: os.replace(temp,path)
    finally: temp.unlink(missing_ok=True)


def main():
    meshes=build_mesh()
    package, blade_tracks = model_package(meshes)
    assets=[(GAME/'ANM/Male/Jason.XBD',package),
            (GAME/'ANM/Male/Jason.blade',blade_tracks),
            (GAME/'ANM/Textures/JasonTex.XMF',texture_archive(atlas())),
            (LAKE_ART/'jason-disc.bc1',bc1_mips(atlas(original=True),256,7)),
            (GAME/'Maps/NAI/Jason.nai',mission()),
            (GAME/'Maps/Jason.txt',b'1\r\n300 0 0 0 0 0 0 0 KILL 0 0 0 0 0\r\n')]
    for path,data in assets:
        install(path,data)
    print(len(assets),'bonus files,',sum(len(data) for _,data in assets),'bytes')
    print(sum(len(m.vertices) for m in meshes),'vertices',sum(len(m.triangles) for m in meshes),'triangles')


if __name__=='__main__': main()
