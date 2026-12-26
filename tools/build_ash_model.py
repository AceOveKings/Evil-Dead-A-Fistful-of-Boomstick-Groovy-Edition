"""Generate the optional AHD.XBD from the player's original Ash package.

Only the head in the first XMF object is subdivided. The original vertices,
other materials, secondary object, skeleton and animation tracks are retained.
The format offsets below apply to the retail revision identified by EXPECTED.
"""
from collections import Counter, defaultdict
import hashlib
import math
import os
from pathlib import Path
import struct
import sys
import tempfile


VERTEX = struct.Struct('<3f3h2x3Bx3f2f')
U32 = struct.Struct('<I')
EXPECTED = 'f5585675f1f0ffc03ec3758cc27bf6e2b2366709243c275ee677980750089fba'


def strip_triangles(strip):
    for i in range(len(strip) - 2):
        a, b, c = strip[i:i + 3]
        if a != b and b != c and a != c:
            yield (b, a, c) if i % 2 else (a, b, c)


def dot(a, b):
    return sum(x*y for x, y in zip(a, b))


def build_strip(triangles):
    # Preserve winding while walking adjacent triangles, so the Xbox CPU
    # processes one more index per face for the interior of a strip.
    edges = defaultdict(list)
    for index,(a,b,c) in enumerate(triangles):
        for x,y,z in ((a,b,c),(b,c,a),(c,a,b)):
            edges[x,y].append((index,z))
    used, out = set(), []
    for index,(a,b,c) in enumerate(triangles):
        if index in used:
            continue
        best, members = [], set()
        for seed in ((a,b,c),(b,c,a),(c,a,b)):
            chain = list(seed)
            picked = {index}
            while True:
                x,y = chain[-2:]
                edge = (y,x) if len(chain)%2 else (x,y)
                next_face = next(((j,z) for j,z in edges[edge] if j not in used and j not in picked),None)
                if next_face is None:
                    break
                j,z = next_face
                chain.append(z)
                picked.add(j)
            if len(chain)>len(best):
                best, members = chain, picked
        used.update(members)
        if out:
            out.extend((out[-1],best[0]))
            if len(out)%2:
                out.append(best[0])
        out.extend(best)
    def oriented(t):
        a,b,c = t
        return min((a,b,c),(b,c,a),(c,a,b))
    assert Counter(map(oriented,strip_triangles(out))) == Counter(map(oriented,triangles))
    print('Refined face strip indices',len(out))
    return out


def subdivide(vertices, triangles, torso=()):
    # Two material groups meet at the neck. Use the torso position and skin
    # influences on both sides, including UV duplicates in the head mesh.
    def position(record):
        return tuple(round(v, 4) for v in VERTEX.unpack(record)[:3])
    torso_skin = {position(record): record[:24] for record in torso}
    pinned = {i for i, record in enumerate(vertices) if torso_skin and position(record) in torso_skin}
    vertices = [torso_skin[position(record)] + record[24:] if i in pinned else record
                for i, record in enumerate(vertices)]
    result = list(vertices)
    def edge(a, b):
        return tuple(sorted((a, b)))
    incidence = Counter(edge(a, b) for a,b,c in triangles for a,b in ((a,b),(b,c),(c,a)))
    midpoints = {}
    deltas = []
    def midpoint(a, b):
        k = edge(a, b)
        if k in midpoints:
            return midpoints[k]
        va, vb = (VERTEX.unpack(vertices[i]) for i in k)
        pa, pb = va[:3], vb[:3]
        na, nb = va[9:12], vb[9:12]
        mid = [(x+y)/2 for x,y in zip(pa,pb)]
        pos = mid
        delta = [y-x for x,y in zip(pa,pb)]
        if incidence[k] == 2 and dot(na, nb) > 0.4:
            # A cubic Hermite edge with tangents projected onto each endpoint's
            # normal plane. Keep open edges and UV splits exactly linear.
            db, da = dot(delta,nb), dot(delta,na)
            bend = [(db*y-da*x)/8 for x,y in zip(na,nb)]
            strength = min(0.75, 0.10*math.hypot(*delta)/max(1e-10, math.hypot(*bend)))
            pos = [x+strength*y for x,y in zip(mid,bend)]
        deltas.append(math.dist(pos,mid))
        n = [x+y for x,y in zip(na,nb)]
        length = math.hypot(*n)
        n = [v/length for v in n] if length > 1e-8 else na
        weights = Counter()
        for v in (va, vb):
            for bone, w in zip(v[3:6], v[6:9]):
                if w:
                    weights[bone] += w
        influences = weights.most_common(3)
        parts = [round(255*w/sum(v for _,v in influences)) for _,w in influences]
        parts[0] += 255-sum(parts)
        bones = [i for i,w in influences]
        while len(parts) < 3:
            bones.append(-96)
            parts.append(0)
        uv = [(x+y)/2 for x,y in zip(va[12:],vb[12:])]
        midpoints[k] = len(result)
        result.append(VERTEX.pack(*pos, *bones, *parts, *n, *uv))
        return midpoints[k]
    refined = []
    for a,b,c in triangles:
        # Keep the original skinned segment opposite the torso's unsplit
        # edge. A separately skinned midpoint would pull away when Ash turns.
        for u,v,w in ((a,b,c),(b,c,a),(c,a,b)):
            if u in pinned and v in pinned and incidence[edge(u,v)] == 1:
                vw,wu = midpoint(v,w),midpoint(w,u)
                refined.extend(((u,v,vw),(u,vw,wu),(wu,vw,w)))
                break
        else:
            ab,bc,ca = midpoint(a,b),midpoint(b,c),midpoint(c,a)
            refined.extend(((a,ab,ca),(ab,b,bc),(ca,bc,c),(ab,bc,ca)))
    print('Face vertices', len(vertices), '->', len(result), 'triangles', len(triangles), '->', len(refined),
          'curved midpoints', sum(v>1e-6 for v in deltas), 'max offset', max(deltas))
    return result, build_strip(refined)


def build(source, output):
    if output.exists() and output.samefile(source):
        raise ValueError('Use a separate prototype file')
    b = source.read_bytes()
    if hashlib.sha256(b).hexdigest() != EXPECTED:
        raise ValueError('Unknown retail revision')
    header = bytearray(b[:40])
    lengths = struct.unpack_from('<5I', b, 20)
    sections = []
    at = 40
    for size in lengths:
        sections.append(bytearray(b[at:at+size]))
        at += size
    ix, ox, rx, tx, fx = sections
    assert b[at:at+4] == b'CXBD'
    index_data, vertex_data = [], []
    for group in range(4):
        p = 0x2818+76*group
        record = struct.unpack_from('<19I', ox, p)
        count, strip_len, strip_at, base = record[1], record[2], record[4], record[17]
        verts = [bytes(fx[4+i*44:4+(i+1)*44]) for i in range(base,base+count)]
        strip = list(struct.unpack_from(f'<{strip_len}H', ox, 0xb4+strip_at*2))
        if group == 2:
            torso = struct.unpack_from('<19I', ox, 0x2818+76*3)
            torso_vertices = [bytes(fx[4+i*44:4+(i+1)*44])
                             for i in range(torso[17],torso[17]+torso[1])]
            verts, strip = subdivide(verts, list(strip_triangles(strip)), torso_vertices)
        for word, value in ((1,len(verts)),(2,len(strip)),(4,len(index_data)),(17,len(vertex_data))):
            U32.pack_into(ox, p+4*word, value)
        vertex_data.extend(verts)
        index_data.extend(strip)
    U32.pack_into(ox, 4+12, len(index_data)*2)
    delta = len(vertex_data)-1577
    U32.pack_into(ox, 0x2994+12, len(vertex_data))
    U32.pack_into(ox, 0x29e4+8, len(vertex_data))
    # The secondary object references the shared vertex buffer with absolute
    # indices. The four primary material groups use group-local indices.
    secondary_indices = struct.unpack_from('<1365H', ox, 0x1d6e)
    struct.pack_into('<1365H', ox, 0x1d6e, *(i+delta for i in secondary_indices))
    # The original Xbox index-buffer headers register a contiguous inline
    # stream. Keep its original base and relocate subsequent OX records.
    index_bytes = struct.pack(f'<{len(index_data)}H',*index_data)
    growth = (len(index_bytes)-0x1cba+127)//128*128
    for p in (4,0x50):
        for field in (0,16):
            U32.pack_into(ox,p+field,U32.unpack_from(ox,p+field)[0]+growth)
    U32.pack_into(ox,0xa8+4,0x1d6e+growth)
    for group in range(5):
        p=0x2818+76*group+64
        U32.pack_into(ox,p,U32.unpack_from(ox,p)[0]+growth)
    for p in (0x2994,0x29e4):
        U32.pack_into(ox,p+4,0x2a34+growth)
    ox[0xb4:0x1d6e] = index_bytes+bytes(0x1cba+growth-len(index_bytes))
    vertex_data.extend(bytes(fx[4+i*44:4+(i+1)*44]) for i in range(1577,2355))
    new_fx = bytearray(b'FXMF')+b''.join(vertex_data)
    new_fx.extend(bytes(-len(new_fx)%128))
    shift = len(new_fx)-0x19500
    for descriptor in (0x44,0x58,0x6c,0x80,0x94,0xa0,0xac,0xb8):
        offset = U32.unpack_from(tx, descriptor+4)[0]
        U32.pack_into(tx, descriptor+4, offset+shift)
    new_fx.extend(fx[0x19500:])
    U32.pack_into(header,24,len(ox))
    U32.pack_into(header,36,len(new_fx))
    new = b''.join((header,ix,ox,rx,tx,new_fx,b[at:]))
    assert new[40+sum(struct.unpack_from('<5I',new,20)):] == b[at:]
    output.parent.mkdir(parents=True,exist_ok=True)
    if output.exists():
        if output.read_bytes() == new:
            return
        raise FileExistsError(f'Existing file differs: {output}')
    with tempfile.NamedTemporaryFile(dir=output.parent,delete=False) as pending:
        staged = Path(pending.name)
        try:
            pending.write(new)
            pending.flush()
            os.fsync(pending.fileno())
        except BaseException:
            pending.close()
            staged.unlink(missing_ok=True)
            raise
    try:
        # Create an atomic new directory entry without replacing another build.
        os.link(staged,output)
    finally:
        staged.unlink(missing_ok=True)
    print('Package bytes',len(b),'->',len(new),'SHA-256',hashlib.sha256(new).hexdigest())


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('Usage: python build_ash_model.py path/to/ASH.XBD path/to/AHD.XBD')
    build(*map(Path,sys.argv[1:]))
