"""Weathered hockey mask, worn high across Ash's right brow on his head joint."""
import math
from pathlib import Path
import struct
from build_costume_preview import idle_tracks, JOINT
from build_ash_model import VERTEX, build_strip


def head_surface(head, triangles):
    # Intersect horizontal sections of the actual hair, brow, ears and skull.
    # This gives the shell and the band a common contact surface in bind space.
    rows, angles, bottom, step, center_z = [], 120, 9.98, .034, .035
    for j in range(40):
        y = bottom + step*j
        segments = []
        for tri in triangles:
            hits = []
            for k in range(3):
                a,b = head[tri[k]],head[tri[k-1]]
                if (a[1]<=y<b[1]) or (b[1]<=y<a[1]):
                    t = (y-a[1])/(b[1]-a[1])
                    hits.append((a[0]+t*(b[0]-a[0]),a[2]+t*(b[2]-a[2])-center_z))
            if len(hits)==2:
                (x,z),(xx,zz)=hits
                segments.append((x,z,xx-x,zz-z))
        row=[]
        for i in range(angles):
            theta = i*math.tau/angles
            dx,dz=math.sin(theta),math.cos(theta)
            radius=0.
            for x,z,ex,ez in segments:
                cross=dx*ez-dz*ex
                if abs(cross)<1e-8:
                    continue
                distance=(x*ez-z*ex)/cross
                along=(x*dz-z*dx)/cross
                if 0<=along<=1:
                    radius=max(radius,distance)
            row.append(radius)
        rows.append(row)

    def radius(theta,y):
        a=theta*angles/math.tau % angles
        b=max(0,min(len(rows)-1.001,(y-bottom)/step))
        i,j=int(a),int(b)
        def sample(row):
            return row[i]+(a-i)*(row[(i+1)%angles]-row[i])
        return sample(rows[j])*(1-b+j)+sample(rows[j+1])*(b-j)
    radius.rows = rows
    return radius


def motion_surface(head, triangles, animations):
    surface = head_surface(head, triangles)
    # Hair and the brow have secondary joint weights. Fit the rigid shell to
    # their swept surface in skull space during both retail standing clips.
    for clip in idle_tracks(animations,0):
        count, = struct.unpack_from("<I",clip,0)
        for frame in range(count):
            matrices=list(struct.iter_unpack("<12f",clip[4+frame*1920:4+(frame+1)*1920]))
            skull=matrices[5]
            posed=[]
            for v in head:
                if v[3]==-81 and v[6]==255:
                    posed.append(v[:3])
                    continue
                p=[0.,0.,0.]
                for reg,w in zip(v[3:6],v[6:9]):
                    if not w:
                        continue
                    m=matrices[JOINT[reg]]
                    for k in range(3):
                        p[k]+=(sum(m[4*k+j]*v[j] for j in range(3))+m[4*k+3])*w/255
                p=[p[k]-skull[4*k+3] for k in range(3)]
                posed.append(tuple(sum(skull[4*k+j]*p[k] for k in range(3)) for j in range(3)))
            moved=head_surface(posed,triangles)
            for rest,pose in zip(surface.rows,moved.rows):
                rest[:]=map(max,rest,pose)
    return surface


def faceplate(path):
    """Load the authored shell, keeping separate normals on its rolled edges."""
    positions, texcoords, normals = [], [], []
    vertices, triangles, lookup = [], [], {}
    for line in path.read_text(encoding="ascii").splitlines():
        fields = line.split()
        if not fields:
            continue
        kind, data = fields[0], fields[1:]
        if kind == "v":
            positions.append(tuple(map(float, data)))
        elif kind == "vt":
            u, v = map(float, data)
            texcoords.append((u, 1-v))
        elif kind == "vn":
            normals.append(tuple(map(float, data)))
        elif kind == "f":
            if len(data) != 3:
                raise ValueError("The hockey faceplate requires triangulated faces")
            tri = []
            for corner in data:
                if corner not in lookup:
                    p, t, n = (int(index)-1 for index in corner.split("/"))
                    lookup[corner] = len(vertices)
                    vertices.append((positions[p], normals[n], texcoords[t]))
                tri.append(lookup[corner])
            triangles.append(tuple(tri))
    return vertices, triangles


# Lower plate missing below the nose. The two cheek remnants have different
# lengths and the shell still carries both eye openings and the temple straps.
FRACTURE = ((-.44,-.090),(-.34,-.124),(-.302,-.178),(-.285,-.121),
    (-.267,-.145),(-.244,-.091),(-.232,-.109),(-.207,-.065),(-.19,-.078),
    (-.17,-.042),(-.155,-.065),(-.136,-.025),(-.119,-.052),(-.096,-.016),
    (-.075,-.036),(-.053,-.006),(-.037,-.022),(-.018,-.084),(.009,-.095),
    (.031,-.083),(.046,-.022),(.061,-.038),(.081,-.005),(.104,-.022),
    (.125,-.014),(.149,-.046),(.164,-.035),(.181,-.072),(.204,-.054),
    (.223,-.107),(.237,-.081),(.257,-.149),(.272,-.108),(.295,-.181),
    (.32,-.150),(.348,-.110),(.44,-.092))


def broken_faceplate(path):
    shell, faces = faceplate(path)
    vertices, indices, output, lip = [], {}, [], []
    def mix(a,b,t):
        return tuple(tuple(x+(y-x)*t for x,y in zip(s,r)) for s,r in zip(a,b))
    def clip(poly, distance):
        result=[]
        for a,b in zip(poly[-1:]+poly[:-1],poly):
            da,db=distance(a[0]),distance(b[0])
            if (da<0)!=(db<0):
                result.append(mix(a,b,da/(da-db)))
            if db>=0: result.append(b)
        return result
    def add(v):
        key=tuple(round(f,7) for channel in v for f in channel)
        if key not in indices:
            indices[key]=len(vertices)
            n=v[1]; length=math.sqrt(sum(c*c for c in n)) or 1
            vertices.append((v[0],tuple(c/length for c in n),v[2]))
        return indices[key]
    def face(poly):
        for j in range(1,len(poly)-1):
            ids=tuple(add(v) for v in (poly[0],poly[j],poly[j+1]))
            if len(set(ids))==3: output.append(ids)
    for tri in faces:
        poly=[shell[i] for i in tri]
        xs,ys=zip(*[(v[0][0],v[0][1]) for v in poly])
        lo,hi=min(xs),max(xs)
        columns=[(a,b) for a,b in zip(FRACTURE,FRACTURE[1:]) if b[0]>=lo and a[0]<=hi]
        if not columns: continue
        if min(ys)>max(max(a[1],b[1]) for a,b in columns):
            face(poly)
            continue
        if max(ys)<min(min(a[1],b[1]) for a,b in columns): continue
        front=all(v[2][0]>.095 and v[1][2]>.20 for v in poly)
        for (x0,y0),(x1,y1) in columns:
            slope=(y1-y0)/(x1-x0)
            distance=lambda p:p[1]-y0-(p[0]-x0)*slope
            piece=clip(clip(clip(poly,lambda p:p[0]-x0),lambda p:x1-p[0]),distance)
            if len(piece)<3: continue
            face(piece)
            if not front: continue
            for a,b in zip(piece[-1:]+piece[:-1],piece):
                if abs(distance(a[0]))>1e-7 or abs(distance(b[0]))>1e-7 or abs(a[0][0]-b[0][0])<1e-7: continue
                lip.append((a[2],b[2]))
                edge=[]
                for v,back in ((b,False),(a,False),(a,True),(b,True)):
                    x,y,z=v[0]
                    edge.append(((x,y,z-(.022 if back else 0)),(slope,-1,0),
                                 (.024+.019*(x+.4),.84 if back else .73)))
                face(edge)
    return vertices,output,lip


def mounted_faceplate(surface):
    path = Path(__file__).resolve().parents[1] / "media/costumes/jason-mask-shell.obj"
    shell, triangles, _ = broken_faceplate(path)
    height, center_y, center_z = 1.25, 10.63, .035
    yaw, roll, pitch = map(math.radians, (-78, 5, -4))
    sy, cy = math.sin(yaw), math.cos(yaw)
    sr, cr = math.sin(roll), math.cos(roll)
    sp, cp = math.sin(pitch), math.cos(pitch)

    def orient(v):
        x, y, z = v
        side, up = cr*x+sr*y, cr*y-sr*x
        return side, cp*up-sp*z, sp*up+cp*z

    local = [tuple(height*a for a in orient(p)) for p, _, _ in shell]

    def world(side, up, forward, seat):
        return (cy*side+sy*(forward+seat), center_y+up,
                center_z-sy*side+cy*(forward+seat))

    # Seat the entire rigid object with one translation. Only the inside rim
    # and liner must clear the moving head. Include face interiors so a span
    # between two clear corners cannot cut through the hair.
    probes = set(local)
    for tri in triangles:
        probes.add(tuple(sum(local[i][k] for i in tri)/3 for k in range(3)))
    probes = sorted(probes, key=lambda p: abs(p[2]), reverse=True)

    def clears(seat):
        for side, up, forward in probes:
            depth = forward+seat
            theta = yaw + math.atan2(side,depth)
            if math.hypot(side,depth) < surface(theta,center_y+up)+.012:
                return False
        return True

    low, high = .30, .95
    if not clears(high):
        raise ValueError("Hockey faceplate cannot seat on the supported Ash head")
    for _ in range(14):
        mid = (low+high)/2
        if clears(mid):
            high = mid
        else:
            low = mid

    vertices = []
    for (p,normal,uv),offset in zip(shell,local):
        side,up,depth = orient(normal)
        normal = (cy*side+sy*depth,up,-sy*side+cy*depth)
        vertices.append(VERTEX.pack(*world(*offset,high),-81,-96,-96,
                                    255,0,0,*normal,*uv))

    # Mount the durable elastic to the back at both temple rivets.
    def anchor(x):
        i = min(range(len(shell)), key=lambda i:
                (shell[i][0][0]-x)**2+(shell[i][0][1]-.14)**2+
                (.05 if shell[i][1][2] >= 0 else 0))
        wx, wy, wz = world(*local[i], high)
        return (math.atan2(wx,wz-center_z), wy, math.hypot(wx,wz-center_z))

    front, back = anchor(.335), anchor(-.335)
    start = len(vertices)
    steps = 84
    for i in range(steps+1):
        f = i/steps
        theta = front[0]+(back[0]+math.tau-front[0])*f
        nx, nz = math.sin(theta), math.cos(theta)
        for j in range(3):
            side = (j-1)*.5
            y = front[1]+(back[1]-front[1])*f+.075*side
            scalp = surface(theta,y)+.033
            edge = min(1.,min(f,1-f)*16)
            blend = edge*edge*(3-2*edge)
            tab = front[2] if f<.5 else back[2]
            radius = max(scalp,tab+(scalp-tab)*blend)
            vertices.append(VERTEX.pack(radius*nx,y,center_z+radius*nz,-81,-96,-96,
                255,0,0,nx,0,nz,.016+.032*f,.38+.12*side))
            if i and j:
                a = start+3*(i-1)+j-1
                triangles.extend(((a,a+1,a+4),(a,a+4,a+3)))
    return vertices, build_strip(triangles)


def hockey_mask(head, triangles, animations):
    return mounted_faceplate(motion_surface(head, triangles, animations))

