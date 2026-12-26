"""Skinned comic garments and interchangeable prosthetics for the retail Ash rig."""

import math
import struct
from build_ash_model import VERTEX, build_strip
from build_ashley import split
from build_costume_preview import REGISTERS, hand_prop


def clamp(x):
    return max(0,min(1,x))


def cross(a,b):
    return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])


def bones(*pairs):
    pairs=sorted(((b,w) for b,w in pairs if w>0),key=lambda p:-p[1])
    total=sum(w for _,w in pairs)
    weights=[round(w*255/total) for _,w in pairs]
    weights[0]+=255-sum(weights)
    return (*[b for b,_ in pairs],*[-96]*(3-len(pairs)),*weights,*[0]*(3-len(pairs)))


class Mesh:
    def __init__(self):
        self.verts,self.lookup,self.faces=[],{},[]

    def vert(self,pos,weights,normal,u,v):
        packed=VERTEX.pack(*pos,*weights,*normal,u/512,v/512)
        if packed not in self.lookup:
            self.lookup[packed]=len(self.verts)
            self.verts.append(packed)
        return self.lookup[packed]

    def quad(self,a,b,c,d):
        # Cloth, metal spikes and attachments are visible from either side in motion.
        self.faces.extend(((a,b,c),(a,c,d),(c,b,a),(d,c,a)))

    def finish(self):
        return self.verts,build_strip([tri for tri in self.faces if len(set(tri))==3])


def torso_uv(x,y,front):
    return (3 if front else 259)+clamp(.5+(x if front else -x)/2.48)*248, 3+248*clamp((9.80-y)/2.87)


def cape(mesh):
    def point(u,v):
        side=2*u-1
        x=side*(.83+.88*math.sin(v*1.8))
        y=9.65-.38*abs(side)-3.65*v+.19*side*side*v
        z=-.48-.31*(1-side*side)-.79*math.sin(v*1.6)+.06*v*math.cos(side*11)
        w=bones((-87,(1-v)**2),(-90,2*v*(1-v)),(0,v*v))
        return mesh.vert((x,y,z),w,(.20*side,.04,-.98),5+272*(1-u),395+111*v)
    grid=[[point(i/12,j/7) for i in range(13)] for j in range(8)]
    for a,b in zip(grid,grid[1:]):
        for i in range(12): mesh.quad(a[i],a[i+1],b[i+1],b[i])


def collar(mesh):
    rings=[]
    for j in range(3):
        v=j/2
        row=[]
        for i in range(21):
            a=(.14+i/20*1.72)*math.pi
            sy,cz=math.sin(a),math.cos(a)
            r= .63+.18*v
            h=.21+.41*(1-cz)/2
            p=(r*sy,9.55+v*h,-.12+r*.83*cz)
            row.append(mesh.vert(p,bones((-87,1)),(sy,.12,cz),288+i/20*215,498-v*101))
        rings.append(row)
    for a,b in zip(rings,rings[1:]):
        for i in range(20): mesh.quad(a[i],a[i+1],b[i+1],b[i])


def clothing_faces(vertices, triangles, split_ribs):
    for face in triangles:
        corners=[vertices[i] for i in face]
        if split_ribs:
            # Cut precisely along the side of the torso. Both panels keep the
            # same position, skin weights and normal along their shared edge.
            for front,panel in zip((True,False),split(corners,lambda v:v[2]+.16)):
                for k in range(1,len(panel)-1):
                    yield (panel[0],panel[k],panel[k+1]),front
        else:
            yield corners,sum(v[2]+.16 for v in corners)>=0


def jacket_uv(x,y,z,front):
    # Map a half cylinder to each painted panel. Front and back reach the
    # same leather at the side plane, despite the animated torso's changing girth.
    if front:
        angle=math.atan2(x,max(0,z+.16))
    else:
        angle=math.atan2(-x,max(0,-z-.16))
    u=(3 if front else 259)+248*(.5+angle/math.pi)
    return u,3+248*clamp((9.80-y)/2.87)


def close_coat_hem(mesh, torso, shape):
    # Turn the bottom edge back inside the garment. The trousers enter above
    # the return, so looking up under the jacket cannot expose an open shell.
    edge = {tuple(v[:3]): v for v in torso if v[1] < 7.04}
    ring = sorted(edge.values(), key=lambda v: math.atan2(v[0], v[2]+.16))
    rows = []
    for v in ring:
        x,y,z = shape(*v[:3])
        side = x < 0
        rows.append([mesh.vert((x,y,z), v[3:9], (0,-1,0), 8 if side else 245,246),
                     mesh.vert((x*.69,y+.15,-.16+(z+.16)*.68), v[3:9], (0,-1,0), 9 if side else 244,247)])
    for (a,b),(d,c) in zip(rows, rows[1:]+rows[:1]):
        mesh.quad(a,b,c,d)


def coat_shape(kind,x,y,z):
    hem=clamp((7.88-y)/.92)
    if kind=="jacket":
        return x*(1+.33*hem), y-.51*hem, -.16+(z+.16)*(1+.56*hem)
    # A suit coat falls past the belt, with a little more length on its two fronts.
    tail=clamp((z+.12)/.62)*clamp(abs(x)/.35)
    return x*(1+.36*hem), y-(.69+.10*tail)*hem, -.16+(z+.16)*(1+.57*hem)


def suit_surfaces(arms,torso):
    # The disc uses two draws at the armhole. Give both sides one set of
    # weights and one normal before cutting the UVs across the shoulder.
    def key(v): return tuple(round(n,5) for n in v[:3])
    shared=set(map(key,arms[0])) & set(map(key,torso[0]))
    seam={}
    for group in (arms[0],torso[0]):
        for v in group:
            k=key(v)
            if k not in shared: continue
            normals,skin=seam.setdefault(k,(set(),v[3:9]))
            normals.add(tuple(v[9:12]))
    def weld(v):
        k=key(v)
        if k not in seam: return v
        values,skin=seam[k]
        n=tuple(map(sum,zip(*sorted(values))))
        return (*v[:3],*skin,*(a/max(1.e-8,math.hypot(*n)) for a in n),*v[12:])
    return tuple(([weld(v) for v in vs],ts) for vs,ts in (arms,torso))


def suit_sleeve_faces(vertices, triangles):
    # A single chest UV also covers the sleeve head. Switch to the sleeve
    # grain in plain blue, lower on the arm, along its cut in the geometry.
    for face in triangles:
        corners=[vertices[i] for i in face]
        cap, sleeve=split(corners,lambda v:1.72-abs(v[0]))
        for poly,cap_part in ((sleeve,False),(cap,True)):
            for front,half in zip((True,False),split(poly,lambda v:v[2]+.16)):
                for k in range(1,len(half)-1):
                    yield (half[0],half[k],half[k+1]),front,cap_part


def male(kind,legs,arms,torso):
    m=Mesh()
    if kind=="president":
        arms,torso=suit_surfaces(arms,torso)
    for part,(verts,faces) in enumerate((legs,arms,torso)):
        if part==1 and kind=="president":
            panels=suit_sleeve_faces(verts,faces)
        else:
            panels=((tri,front,False) for tri,front in clothing_faces(
                verts,faces,part==2 and kind in ("jacket","president")))
        for vv,front,sleeve_cap in panels:
            scabbard = part==0 and all(v[3]==-75 for v in vv)
            if scabbard and kind!="jacket": continue
            if part==0 and kind=="jacket" and not scabbard and min(v[1] for v in vv)>6.64:
                # The raised belt is a separate ring above the hips. Its lower
                # edge lies inside the hem, including on the side of the raised arm.
                continue
            cx=sum(v[0] for v in vv)/3
            hand=part==1 and (cx>4.32 or cx< -4.18)
            ou,ov=(math.floor(sum(v[k] for v in vv)/3) for k in (12,13))
            # The shoe uppers and soles are two separate islands below the cuffs.
            # The little folded-back triangles at each trouser hem have negative UVs.
            shoe = (part==0 and max(v[1] for v in vv)<1
                    and all(v[12]>=.59 and 0<=v[13]<=.28 for v in vv))
            leg_front = sum(v[2]+.17+.21*clamp((7.05-v[1])/6.6) for v in vv)>=0 if part==0 else False
            ids=[]
            for v in vv:
                x,y,z=v[:3]
                if shoe and kind in ("president","jacket"):
                    vx=abs(x)-1.24
                    u=289+214*clamp(.5+vx/1.32)
                    t=392+113*clamp((1.35-z)/2.45)
                    if y<.14: t=507
                    x-=math.copysign(1,x)*vx*.08*clamp((z+.2)/1.3)
                elif part==0 and not shoe and not scabbard:
                    # Open the UV tube at the inseam. A face spanning that plane
                    # samples just one end of the padded swatch. The cuffs use
                    # the same rule, including the original negative-UV faces.
                    length=clamp((7.05-y)/6.60)
                    dx=abs(x)-(.47+.82*length)
                    dz=z+.17+.21*length
                    angle=math.atan2(abs(dz),-dx)/(2*math.pi)
                    across=angle if leg_front else 1-angle
                    if kind=="king":
                        u,t=8+62*across,265+113*length
                        if .48<y<2.8:
                            flare=.16*math.sin(math.pi*(y-.48)/2.32)
                            x+=(x-math.copysign(1.13,x))*flare
                            z+=(z+.19)*flare
                    else:
                        u,t=11+259*length,401+99*across
                    if kind=="jacket":
                        tucked=clamp((y-6.07)/.58)
                        x*=1-.18*tucked
                        z=-.16+(z+.16)*(1-.25*tucked)
                    if kind=="president":
                        tucked=clamp((y-6.20)/.57)
                        x*=1-.38*tucked
                        z=-.15+(z+.15)*(1-.46*tucked)
                elif part==0 or hand:
                    u=(134 if hand else 3)+127*clamp(v[12]-ou)
                    t=259+127*clamp(v[13]-ov)
                elif sleeve_cap:
                    u,t=jacket_uv(x,y,z,front)
                    # Reach the plain margin before the separately charted sleeve.
                    # The armhole stays on the same UV as the adjoining jacket.
                    edge=clamp((abs(x)-1.41)/.31)
                    side_u=(3 if front else 259)+(0 if (x<0)==front else 248)
                    u+=(side_u-u)*edge*edge*(3-2*edge)
                elif part==1:
                    span=abs(x)
                    if kind=="president":
                        u=266+241*clamp((span-1.72)/2.75)
                        phase=(math.atan2(y-9.10,z+.22)/(2*math.pi))%1
                        t=261+118*phase
                        ids.append(m.vert((x,y,z),v[3:9],v[9:12],u,t))
                        continue
                    u=266+241*clamp((span-.92)/3.57)
                    t=261+118*clamp((9.83-y)/1.54)
                    ease=.11*clamp((span-1)*4)*clamp((4.25-span)*5)
                    y+=(y-9.14)*ease
                    z+=(z+.23)*ease
                else:
                    u,t=jacket_uv(x,y,z,front) if kind in ("jacket","president") else torso_uv(x,y,front)
                    ease=.075*clamp((y-6.98)*3)*clamp((9.72-y)*3)
                    if kind in ("jacket","president"):
                        x,y,z=coat_shape(kind,x,y,z)
                        # Hold the original shoulder and neck at their shared positions.
                        ease*=clamp((8.51-y)*3)
                    x*=1+ease
                    z+=(z+.11)*ease
                ids.append(m.vert((x,y,z),v[3:9],v[9:12],u,t))
            m.faces.append(tuple(ids))
    if kind in ("jacket","president"):
        close_coat_hem(m,torso[0],lambda x,y,z:coat_shape(kind,x,y,z))
    if kind=="king":
        cape(m)
        collar(m)
        # The sash tails hang from one side of the broad waist belt.
        for vx,drop in ((.36,1.39),(.17,.94)):
            rows=[]
            for j in range(5):
                t=j/4
                rows.append([m.vert((.97+vx*t,-drop*t+7.35+.12*k*t,.11+.16*k+.16*t),
                                    bones((0,1)),(.9,0,.3),55+k*20,213+t*17) for k in (0,1)])
            for a,b in zip(rows,rows[1:]): m.quad(a[0],a[1],b[1],b[0])
    return m.finish()


def hand_weapon(path, prop=b"chsw"):
    _,piece=hand_prop(path,prop)
    n,nt=struct.unpack_from("<2I",piece)
    verts=list(struct.iter_unpack("<8f3B3B2x",piece[8:8+40*n]))
    faces=list(struct.iter_unpack("<3H",piece[8+40*n:]))
    assert len(faces)==nt
    normals=[[0.,0.,0.] for _ in range(n)]
    for a,b,c in faces:
        normal=cross([verts[b][k]-verts[a][k] for k in range(3)],
                     [verts[c][k]-verts[a][k] for k in range(3)])
        for idx in (a,b,c):
            for k in range(3): normals[idx][k]+=normal[k]
    normals=[tuple(v/max(math.hypot(*p),1e-8) for v in p) for p in normals]
    w=bones((REGISTERS[30 if prop==b"chsw" else 11],1))
    packed=[VERTEX.pack(*v[:3],*w,*normals[i],*v[6:8]) for i,v in enumerate(verts)]
    return packed, build_strip([tri for face in faces for tri in (face,face[::-1])])
