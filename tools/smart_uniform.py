"""Fit the S-Mart smock, belt, hip scabbard and combed hairstyle to the retail rig."""
import math

from build_ash_model import VERTEX, build_strip
from build_ashley import split
from comic_costumes import Mesh, bones, clamp, jacket_uv


def scabbard_direction(x, y, z):
    # The mouth stays at his right hip. The toe falls behind and a little
    # outboard of the thigh, as it does on the S-Mart uniform.
    pitch, roll = math.radians(16), math.radians(-6)
    y, z = y*math.cos(pitch)-z*math.sin(pitch), y*math.sin(pitch)+z*math.cos(pitch)
    return x*math.cos(roll)-y*math.sin(roll), x*math.sin(roll)+y*math.cos(roll), z


def scabbard_point(x, y, z):
    dx, dy, dz = scabbard_direction(x+1.10, y-7.04, z+.11)
    return -1.10+dx, 7.04+dy, -.11+dz


def uniform_mesh(legs, arms, torso):
    mesh = Mesh()
    for part, (verts, faces) in enumerate((legs, arms, torso)):
        for face in faces:
            points = [verts[i] for i in face]
            scabbard = part == 0 and all(v[3] == -75 for v in points)
            if part == 0 and not scabbard and min(v[1] for v in points) > 6.64:
                continue
            front = sum(v[2] for v in points) > -.48
            panels = zip((True, False),split(points,lambda v:v[2]+.16)) if part == 2 else [(front,points)]
            hand = part == 1 and (sum(v[0] for v in points)/3 > 4.32 or sum(v[0] for v in points)/3 < -4.18)
            tile_u, tile_v = (math.floor(sum(v[k] for v in points)/3) for k in (12,13))
            for front,poly in panels:
                ids = []
                for v in poly:
                    x,y,z = v[:3]
                    skin,normal = v[3:9],v[9:12]
                    if scabbard:
                        # Turn the disc's tapered leather socket onto Ash's saw-side hip.
                        h = clamp((y-7.12)/2.405)
                        across = x - (-.28 + .78*h)
                        thickness = z - (-.79 - .27*h)
                        x = -1.10 - .42*(1-h) + thickness*.85
                        y = 4.22 + 2.82*h
                        z = -.11 - .43*(1-h) - across*.90
                        x,y,z = scabbard_point(x,y,z)
                        normal = scabbard_direction(normal[2],normal[1],-normal[0])
                        thigh = .58*(1-h)
                        skin = bones((0,1-thigh),(22,thigh))
                        u = 169 + 80*clamp(.5+across/(.63+.53*h))
                        t = 457 + 48*(1-h)
                    elif part == 0 or hand:
                        u = (135 if hand else 3) + 127*clamp(v[12]-tile_u)
                        t = 263 + 127*clamp(v[13]-tile_v)
                        if part == 0:
                            tuck = clamp((y-5.81)/.85)
                            x *= 1-.22*tuck
                            z = -.16+(z+.16)*(1-.23*tuck)
                    elif part == 1:
                        span = abs(x)
                        ease = min(clamp((span-1.12)*4),clamp((2.55-span)*4))*.12
                        u = 271+235*clamp((span-.92)/3.60)
                        t = 265+236*clamp((9.78-y)/1.44)
                        y += (y-9.14)*ease
                        z += (z+.23)*ease
                    else:
                        u,t = jacket_uv(x,y,z,front)
                        ease = .10*clamp((7.72-y)/.55)+.06*max(0,1-abs(y-7.37)/.32)
                        x *= 1+ease
                        z = -.16+(z+.16)*(1+ease)
                    ids.append(mesh.vert((x,y,z),skin,normal,u,t))
                mesh.faces.extend((ids[0],ids[i],ids[i+1]) for i in range(1,len(ids)-1))

    # The lower part of the work shirt starts on the actual torso boundary.
    # Each new ring follows that outline, including its flatter back panel.
    edge = {tuple(v[:3]):v for v in torso[0] if v[1]<7.04}
    ring = sorted(edge.values(),key=lambda v:math.atan2(v[0],v[2]+.16))
    # Subdivide the outline so folds can follow the hem without changing
    # a single joint or vertex on the stock shirt above the waist.
    samples=[]
    for a,b in zip(ring,ring[1:]+ring[:1]):
        gap=math.dist(a[:3],b[:3])
        steps=max(1,math.ceil(gap/.17))
        for i in range(steps):
            f=i/steps
            samples.append(tuple(x+(y-x)*f for x,y in zip(a[:3],b[:3])))
    ring=samples
    def section(v, fall, sx, sz):
        x,y,z=v[:3]
        vent=clamp((z+.04)/.50)*clamp(1-abs(x)/.22)*clamp(fall/.90)
        angle=math.atan2(x,z+.16)
        bottom=clamp((fall-.16)/.78)
        ripple=bottom*(.026*math.sin(11*angle+.5)+.012*math.cos(6*angle))
        side_vent=bottom**2*.092*abs(math.sin(angle))**12
        hem=bottom**2*(.034*math.sin(3*angle-.8)+.025*math.cos(7*angle))
        pos=(x*(sx+ripple),y-fall+.13*vent+side_vent+hem,-.16+(z+.16)*(sz+ripple))
        thigh=(10 if x>=0 else 22)
        follow=.37*clamp((fall-.31)/.72)*clamp(abs(x)/.44)
        skin=bones((0,1-follow),(thigh,follow))
        return pos,skin
    smock=[(0,1.10,1.10),(.22,1.18,1.23),(.51,1.35,1.45),(.76,1.44,1.61),(.99,1.49,1.71),(.98,1.45,1.66)]
    belt=[(-.12,1.15,1.17),(-.09,1.23,1.26),(.105,1.23,1.26),(.135,1.17,1.20)]
    for belt_part,rings in ((False,smock),(True,belt)):
        for i,a in enumerate(ring):
            b=ring[(i+1)%len(ring)]
            # Start the angular chart on the back of the smock, away from its front opening.
            angles=[(.5+math.atan2(v[0],v[2]+.16)/(2*math.pi)) for v in (a,b)]
            if angles[1]<angles[0]: angles[1]+=1
            rows=[]
            for row,(fall,sx,sz) in enumerate(rings):
                pair=[]
                for v,angle in zip((a,b),angles):
                    pos,skin=section(v,fall,sx,sz)
                    nx,nz=v[0],v[2]+.16
                    n=math.hypot(nx,nz)
                    if belt_part:
                        u=168+80*(angle-angles[0])/(angles[1]-angles[0]) if angles[1]>angles[0] else 168
                        t=(397,400,420,424)[row]
                    else:
                        u=4+155*angle
                        t=396+108*clamp(fall)
                    pair.append(mesh.vert(pos,skin,(nx/n,-.10,nz/n),u,t))
                rows.append(pair)
            for (a0,b0),(a1,b1) in zip(rows,rows[1:]):
                mesh.quad(a0,b0,b1,a1)

    # A small brass frame leaves brown leather visible through its centre.
    pose=bones((0,1))
    def hardware(x0,x1,y0,y1,z,u,t):
        points=[(x0,y0,z),(x1,y0,z),(x1,y1,z),(x0,y1,z)]
        mesh.quad(*(mesh.vert(p,pose,(0,0,1),u,t) for p in points))
    buckle_z=.783
    for a,b,c,d in ((-.18,-.147,6.81,7.11),(.147,.18,6.81,7.11),
                    (-.16,.16,7.075,7.11),(-.16,.16,6.81,6.846),(-.015,.16,6.943,6.964)):
        hardware(a,b,c,d,buckle_z,193,440)
    # Two brown leather tabs connect the scabbard mouth to the outside of the belt.
    for z0 in (-.28,.12):
        points=[(-.92,7.05,z0-.065),(-.92,7.05,z0+.065),
                scabbard_point(-1.185,6.72,z0+.09),scabbard_point(-1.185,6.72,z0-.09)]
        mesh.quad(*(mesh.vert(pos,pose,(-1,0,0),179+19*(i in (1,2)),400+16*(i>=2)) for i,pos in enumerate(points)))
    return mesh.finish()


def add_forelock(verts, faces):
    # Stations follow the fitted forehead from the swept part to his right brow.
    # Each carries the half-width and the influence of the original hair joint.
    stations = [
        (-.076,11.115,.473,.059,1.00), (-.149,11.062,.490,.064,.96),
        (-.215,11.012,.465,.061,.70), (-.270,10.956,.427,.054,.35),
        (-.305,10.896,.414,.047,.09), (-.318,10.841,.438,.040,0),
        (-.315,10.794,.482,.034,0), (-.298,10.751,.542,.026,0),
        (-.272,10.712,.597,.016,0), (-.245,10.683,.630,.004,0),
    ]
    rings = []
    sides = 8
    first = len(verts)
    for i,(x,y,z,width,hair) in enumerate(stations):
        prev, following = stations[max(0,i-1)], stations[min(i+1,len(stations)-1)]
        dx,dy = following[0]-prev[0],following[1]-prev[1]
        span = math.hypot(dx,dy)
        sx,sy = -dy/span,dx/span
        weights = bones((-78,hair),(-81,1-hair))
        ring = []
        for j in range(sides):
            angle = math.tau*j/sides
            c,s = math.cos(angle),math.sin(angle)
            depth = width*.43
            # Elliptical section, with the longitudinal grain on the visible face.
            nx,ny,nz = sx*.43*c,sy*.43*c,s
            norm = math.sqrt(nx*nx+ny*ny+nz*nz)
            ring.append(len(verts))
            vertex = bytearray(VERTEX.pack(x+sx*width*c,y+sy*width*c,z+depth*s,
                                           *weights,nx/norm,ny/norm,nz/norm,
                                           .077+.033*c,.185-.116*i/(len(stations)-1)))
            # Mark the ring in unused skin padding. Skin weights stay intact.
            vertex[18:20] = b'FC'
            vertex[23] = i
            verts.append(bytes(vertex))
        rings.append(ring)
    for a,b in zip(rings,rings[1:]):
        for j in range(sides):
            k = (j+1)%sides
            faces.extend(((a[j],a[k],b[k]),(a[j],b[k],b[j])))
    for ring in (rings[0][::-1],rings[-1]):
        faces.extend((ring[0],ring[i],ring[i+1]) for i in range(1,sides-1))
    # Gameplay deforms the indexed rings from this unindexed rest copy.
    verts.extend(verts[first:])


def slick_head(verts,triangles):
    # All six loose forehead locks live on the separate upper-left scalp island.
    # Replace the loose locks and lay the crown close to the head.
    # Weld UV splits for this connectivity check. The brows, lips and eyelids
    # are independent islands too, so identify locks by their scalp UVs.
    def key(i): return tuple(round(x,5) for x in verts[i][:3])
    links={}
    for tri in triangles:
        a,b,c=map(key,tri)
        for p,q in ((a,b),(b,c),(c,a)):
            links.setdefault(p,set()).add(q)
            links.setdefault(q,set()).add(p)
    by_position={key(i):v for i,v in enumerate(verts)}
    pending=set(links)
    locks=[]
    while pending:
        part={pending.pop()}
        stack=list(part)
        while stack:
            new=links[stack.pop()] & pending
            pending.difference_update(new)
            part.update(new)
            stack.extend(new)
        if all(p[2]>.40 and p[1]>10.76 and by_position[p][12]%1<.17 and by_position[p][13]%1<.286 for p in part):
            locks.append(part)
    remove=set().union(*locks)
    # Across the forehead UV split, use the face side's exact skin weights.
    # The refined mesh can round a shared half-weight in opposite directions.
    forehead={key(i):v[3:9] for i,v in enumerate(verts) if v[1]>10.76 and v[2]>.40
              and (v[12]%1>=.17 or v[13]%1>=.286)}
    fitted=[]
    for i,v in enumerate(verts):
        x,y,z=v[:3]
        crown=clamp((y-10.69)/.42)
        # The crown and face share a rim with separate texture coordinates.
        # Its position must follow the same fit on both sides of the hairline.
        x=x*(1-.052*crown)+.026*crown
        z-=crown*(.068+.14*clamp((z-.16)/.50))
        y-=.043*crown
        weights=forehead.get(key(i),v[3:9]) if v[12]%1<.17 and v[13]%1<.286 else v[3:9]
        fitted.append(VERTEX.pack(x,y,z,*weights,*v[9:]))
    faces=[tri for tri in triangles if key(tri[0]) not in remove]
    add_forelock(fitted,faces)
    return fitted,build_strip(faces)
