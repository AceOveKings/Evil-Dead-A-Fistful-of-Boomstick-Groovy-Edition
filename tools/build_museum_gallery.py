"""Build the museum-only interiors and their inspection models from the game assets."""
from pathlib import Path
import io
import math
import struct
import textwrap
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from build_ash_model import strip_triangles
from museum_exhibits import WEAPONS, COSTUMES
from museum_deadites import DEADITES, BOSSES, crowd_collection, boss_model
from museum_npcs import NPCS, display_positions
from bake_wardrobe_detail import load_detail

ROOT = Path(__file__).resolve().parents[1]
# All eight BC1 levels must be multiples of four. Keep the original plate,
# print and character resolutions when packing the fourth room.
SIZE = 4608
atlas = Image.new("RGB", (SIZE, SIZE))
tile_images = {}
tiles = {}
standard_tiles = {}

# From the entrance, in perimeter order: near side, back, far side, return wall.
WALL_PRINTS = {
    'npcs': (
        ('GAL1_03', 'GAL0_02', 'GAL0_06', 'GAL0_08', 'GAL1_10', 'GAL2_07'),
        ('GAL1_02', 'GAL2_06', 'GAL2_09', 'GAL2_05', 'GAL1_09'),
        ('GAL3_08', 'GAL2_10', 'GAL1_01', 'GAL1_07', 'GAL0_09', 'GAL4_06'),
        ('GAL4_10', 'GAL5_01', 'GAL5_03', 'GAL3_02'),
    ),
    'bestiary': (
        ('GAL2_02', 'GAL1_07', 'GAL4_04'),
        ('GAL5_08', 'GAL1_02', 'GAL1_04', 'GAL6_01'),
        ('GAL0_07', 'GAL5_06', 'GAL5_02'),
        ('GAL4_05', 'GAL3_05', 'GAL4_08'),
    ),
    'weapons': (
        ('GAL0_06', 'GAL0_08', 'GAL0_09'),
        ('GAL3_08', 'GAL3_07', 'GAL4_06', 'GAL4_09', 'GAL4_08'),
        ('GAL5_09', 'GAL6_09', 'GAL6_08'),
        ('GAL3_02', 'GAL3_05', 'GAL4_02', 'GAL2_05', 'GAL1_09'),
    ),
    'models': (
        ('GAL0_04', 'GAL0_05', 'GAL0_07'),
        ('GAL2_02', 'GAL1_04', 'GAL4_04', 'GAL4_05', 'GAL6_01'),
        ('GAL5_02', 'GAL5_06', 'GAL5_08'),
        ('GAL0_02', 'GAL1_02', 'GAL1_03', 'GAL1_07', 'GAL2_07'),
    ),
}


def place(target,image,x,y):
    w,h=image.size
    target.paste(image, (x, y))
    for k in (1, 2):
        target.paste(image.crop((0, 0, 1, h)), (x-k, y))
        target.paste(image.crop((w-1, 0, w, h)), (x+w-1+k, y))
        target.paste(image.crop((0, 0, w, 1)), (x, y-k))
        target.paste(image.crop((0, h-1, w, h)), (x, y+h-1+k))
    for sx,dx in ((0,x-2),(w-1,x+w)):
        for sy,dy in ((0,y-2),(h-1,y+h)):
            target.paste(image.getpixel((sx,sy)),(dx,dy,dx+2,dy+2))


def tile(name, image):
    tile_images[name] = image


def pack_tiles():
    # Fill gaps between the square character skins with the wide prints and plaques.
    # Allocate whole BC1 blocks, including a two-texel gutter on all four sides.
    free = [(0,0,SIZE//4,SIZE//4)]
    for name, image in sorted(tile_images.items(), key=lambda pair: -math.prod(pair[1].size)):
        w,h = image.size
        cols,rows = (w+7)//4,(h+7)//4
        fits = [(min(r-l-cols,b-t-rows),max(r-l-cols,b-t-rows),t,l)
                for l,t,r,b in free if r-l>=cols and b-t>=rows]
        if not fits:
            raise ValueError(f'Museum texture atlas is full at {name}')
        _,_,row,col = min(fits)
        right,bottom = col+cols,row+rows
        # Retain the usable spaces beneath overhangs as well as beside them.
        remaining = set()
        for l,t,r,b in free:
            if col>=r or row>=b or right<=l or bottom<=t:
                remaining.add((l,t,r,b))
                continue
            if col>l: remaining.add((l,t,col,b))
            if right<r: remaining.add((right,t,r,b))
            if row>t: remaining.add((l,t,r,row))
            if bottom<b: remaining.add((l,bottom,r,b))
        free = [a for a in remaining if not any(
            l<=a[0] and t<=a[1] and r>=a[2] and b>=a[3] and a!=(l,t,r,b)
            for l,t,r,b in remaining)]
        x,y = col*4+2,row*4+2
        place(atlas,image,x,y)
        tiles[name] = (x+.5,y+.5,w-1,h-1)


def gallery_print(name):
    data = (ROOT/'game/gfx/dvd'/f'{name}.xmf').read_bytes()
    # Original Gallery slides are one linear X8R8G8B8 picture per XMF.
    tex = 40 + sum(struct.unpack_from('<3I',data,20))
    fx = tex + struct.unpack_from('<I',data,32)[0]
    assert data[tex:tex+4] == b'TXMF' and data[fx:fx+4] == b'FXMF', name
    desc = tex + struct.unpack_from('<I',data,tex+8)[0]
    _,offset,_,fmt,size = struct.unpack_from('<5I',data,desc)
    assert (fmt>>8)&255 == 0x1e, name
    w,h,pitch = (size&4095)+1,((size>>12)&4095)+1,((size>>24)+1)*64
    return Image.frombytes('RGB',(w,h),data[fx+offset:fx+offset+pitch*h],'raw','BGRX',pitch,1)


def plaque(name, lines, width=480, height=92, background='#1e2925'):
    im = Image.new('RGB', (width, height), background)
    d = ImageDraw.Draw(im)
    d.rectangle((1, 1, width-2, height-2), outline='#b39b64', width=4)
    d.rectangle((8, 8, width-9, height-9), outline='#8c784e')
    for x in (12, width-13):
        for y in (12, height-13):
            d.ellipse((x-2, y-2, x+2, y+2), fill='#cfba88')
    for label, y, size in lines:
        font = ImageFont.truetype('georgia.ttf', size)
        d.text((width/2, y), label, font=font, anchor='mm', fill='#eee0ba')
    tile(name, im)


def bc1(data, w, h):
    head = b'DDS '+struct.pack('<7I',124,0x81007,h,w,len(data),0,1)+bytes(44)
    head += struct.pack('<II4s',32,4,b'DXT1')+bytes(20)+struct.pack('<5I',0x1000,0,0,0,0)
    return Image.open(io.BytesIO(head+data)).convert('RGB')


def room_art():
    data = (ROOT/'game/Maps/BINXMF/EDMap3.XMF').read_bytes()
    word = lambda off: struct.unpack_from('<I',data,off)[0]
    counts=struct.unpack_from('<11I',data)
    tex=44+counts[10]+sum(counts[5:8])
    fx=tex+counts[8]
    def entry(t):
        d=tex+word(tex+8+16*t)
        return word(d+4),word(d+12)
    for name,t in [('oak',147),('parquet',265),('wood',4),('wall',120),('trim',115),('ceiling',69),
                   ('casing',107)]:
        addr,fmt=entry(t)
        w,h=1<<((fmt>>20)&15),1<<((fmt>>24)&15)
        assert (fmt>>8)&255==12
        im=bc1(data[fx+addr:fx+addr+w*h//2],w,h)
        if name=='casing':
            # The bathroom surrounds (251/0) use the moulded strip at V=.158..454.
            tile(name,im.crop((0,40,w,116)))
            continue
        if name=='wood': im=im.crop((w//2+1,0,w,h))
        if name=='trim': im=im.crop((w//2,h//2,w,h))
        im=im.resize((128,128),Image.Resampling.LANCZOS)
        tile(name,im)
        if name=='wood':
            # The source board is horizontal. Supply a second swatch for the
            # upright jambs so the grain follows each piece of joinery.
            timber=Image.blend(im.convert('L').convert('RGB'),im,.65).point(lambda v:round(5+v*.49))
            tile('doorwood',timber)
            tile('doorpost',timber.transpose(Image.Transpose.ROTATE_90))
            # The staff alcove has its own cool wash over the lobby timber.
            grain=im.convert('L')
            lobby=Image.merge('RGB',tuple(grain.point(lambda v: round(v*gain))
                                          for gain in (.398,.452,.494)))
            tile('lobbyRail',lobby)
            tile('lobbyGrain',lobby.transpose(Image.Transpose.ROTATE_90))
    obj=44+counts[10]+counts[5]
    cleared={}
    # The shutters are groups 29 (east) and 0 (west). Replace both old halls,
    # keeping the lobby arches, stair treads, rails and landings (251/252, 300/301).
    # Group 48 contains only the staff shutter and its metal bottom rail.
    # Clear these two batches in the tour's in-memory copy of the lobby.
    replaced = (48,288,313,314,315,322,323, 29,277,278,279,280,291,295,
                # The original west hall's black backing (268) bisects
                # the new village displays even with the old walls removed.
                0,9,10,12,13,14,15,74,268,316,317)
    # The staff signs and the projecting Weapon View shutter housing both
    # share batches with other fittings. Preserve the unrelated vertices.
    staff_signs={(305,11):(0,86),(305,12):(0,8),
                 (306,16):(38,86),(306,17):(0,8)}
    for oi in range(counts[2]):
        ob=obj+4+oi*76
        groups=[obj+word(ob)+j*76 for j in range(word(ob+4)&65535)]
        if not groups: continue
        lows=np.array([struct.unpack_from('<3f',data,g+28) for g in groups])
        highs=np.array([struct.unpack_from('<3f',data,g+40) for g in groups])
        x,y,z=lows.min(0); X,Y,Z=highs.max(0)
        in_room=(1232<=x<=X<=1556 and 796<=z<=Z<=1023 or 800<=x<=X<=1124 and 831<=z<=Z<=1025)
        if oi not in replaced and oi not in (305,306) and (not in_room or y<44 or Y>120):continue
        for j,g in enumerate(groups):
            if oi in (305,306) and (oi,j) not in staff_signs and (oi,j)!=(305,9):continue
            stream=obj+word(g+64)
            vb=word(obj+word(stream+4)+4)
            offset=vb+24*((word(g+68)&0x7fffffff)+word(stream+8))
            n=word(g+4)
            if not n or offset+24*n>counts[9]:continue
            p=np.ndarray((n,3),dtype='<f4',buffer=data,offset=fx+offset,strides=(24,4))
            valid=np.allclose(p.min(0),struct.unpack_from('<3f',data,g+28),atol=.25) and np.allclose(p.max(0),struct.unpack_from('<3f',data,g+40),atol=.25)
            if not valid:
                assert oi not in replaced, (oi, g, offset)
                continue
            if (oi,j)==(305,9):
                assert n==44 and np.all((p[4:]>=[1232.9,71.99,982.9]) & (p[4:]<=[1325.4,75.01,1035.1]))
                offset+=4*24
                n-=4
            elif (oi,j) in staff_signs:
                first,n=staff_signs[oi,j]
                sign=p[first:first+n]
                assert len(sign)==n and np.all((sign>=[1153,47.99,983]) & (sign<=[1197,58,986]))
                offset+=24*first
            cleared[offset]=(offset,n,word(fx+offset))
    anchors=[entry(t)[0] for t in range(counts[4])]
    return counts[9],sorted(set(anchors)),sorted(cleared.values())


def collection():
    detail=load_detail()
    reader=io.BytesIO((ROOT/'media/costumes/ash-preview.bin').read_bytes())
    version=reader.read(4)
    assert version in (b'ACVG',b'ACVH',b'ACVI',b'ACVJ'), 'Rebuild the comic wardrobe preview first'
    royal=version==b'ACVJ'
    doom=royal or version==b'ACVI'
    tailored=doom or version==b'ACVH'
    skin=25 if royal else 22 if doom else 21 if tailored else 20
    word=lambda:struct.unpack('<I',reader.read(4))[0]
    for i in range(skin+2):
        size=word()
        if i==11 or i>=skin:
            im=bc1(reader.read(size*size//2),size,size)
            if i==11: reader.read(sum((size>>n)**2//2 for n in range(1,7)))
        else:
            pal=np.frombuffer(reader.read(1024),np.uint8).reshape((256,4))
            idx=np.frombuffer(reader.read(size*size),np.uint8).reshape((size,size))
            im=Image.fromarray(pal[idx][:,:,[2,1,0]])
        if i<skin:
            enhanced=detail.get(i,im)
            width=min(enhanced.width,640 if i in (4,10,11,15,16,17,18,21) else 384)
            tile(str(i),enhanced.resize((width,width),Image.Resampling.LANCZOS))
            if i in detail:
                standard_tiles[str(i)]=im.resize((width,width),Image.Resampling.LANCZOS)
        else:
            im.thumbnail((144,144),Image.Resampling.LANCZOS)
            tile('held-gun' if i==skin else 'held-saw',im)
    meshes=[]
    for _ in range(28 if royal else 24 if doom else 22 if tailored else 21):
        n,tri=struct.unpack('<II',reader.read(8))
        v=np.frombuffer(reader.read(n*40),dtype=[('p','<f4',3),('n','<f4',3),('uv','<f4',2),('j','u1',3),('w','u1',3),('pad','u1',2)])
        meshes.append((v,np.frombuffer(reader.read(6*tri),'<u2')))
    assert word()>0
    pose=np.frombuffer(reader.read(40*48),'<f4').reshape((40,3,4))
    pieces=[]
    for i,(v,ids) in enumerate(meshes):
        p=np.zeros((len(v),3)); normals=p.copy()
        for k in range(3):
            m=pose[v['j'][:,k]]; weights=v['w'][:,k,None]/255
            p+=(np.einsum('nij,nj->ni',m[:,:,:3],v['p'])+m[:,:,3])*weights
            normals+=np.einsum('nij,nj->ni',m[:,:,:3],v['n'])*weights
        lit=np.clip(.78+.28*(normals@[-.44,.62,.64]),.58,1)
        if i>=len(meshes)-2:
            lit=np.clip(.48+.65*v['n'][:,0],.40,1.)
        # Keep the original skinned normals. The two held props encode a
        # brightness in that channel instead of a surface direction.
        pieces.append((p,v['uv'],lit,ids,normals if i<len(meshes)-2 else None))
    def part(piece,mat):
        if not tailored and (piece,mat)==(19,20):
            piece,mat=2,2
        return (str(mat),*pieces[piece])
    variants={}
    for exhibit in WEAPONS:
        if exhibit.wardrobe_piece:
            piece,mat=exhibit.wardrobe_piece
            v,ids=meshes[piece]
            # In wrist bind space, -X follows the blade, -Z is its breadth,
            # and Y its thickness. Turn the broad face toward the case visitor.
            def case_axes(points):
                return points[:,(0,2,1)]*[-1,-1,-1]
            lit=np.clip(.78+.28*(case_axes(v['n'])@[-.44,.62,.64]),.58,1)
            variants[exhibit.wardrobe_piece]=[(str(mat),case_axes(v['p']),v['uv'],lit,ids)]
    costumes=[]
    for outfit in COSTUMES[:11 if royal else 10 if doom else 9]:
        body=[part(piece,mat) for piece,mat in outfit.models]
        if outfit is not COSTUMES[-1]:
            body.append(('held-gun',*pieces[-2]))
        if outfit.show_saw and not any(piece in variants for piece in outfit.models):
            body.append(('held-saw',*pieces[-1]))
        costumes.append(body)
    return costumes,variants


def weapon_collection(variants):
    data=(ROOT/'game/gfx/Guns.xmf').read_bytes()
    word=lambda off:struct.unpack_from('<I',data,off)[0]
    obj=40+word(20); materials=obj+word(24); tex=materials+word(28); fx=tex+word(32)
    entries={data[e+72:e+76].decode('ascii'):obj+word(e+68) for e in range(44,44+84*word(4),84)}
    parts={}
    for key in dict.fromkeys(k for item in WEAPONS for k in item.models):
        ob=entries[key]; parts[key]=[]
        for j in range(word(ob+4)&65535):
            g=obj+word(ob)+76*j; stream=obj+word(g+64)
            base=fx+word(obj+word(stream+4)+4)+24*(word(g+68)&0x7fffffff)
            ix=obj+word(obj+word(ob+8)+4)+2*word(g+16)
            tris=list(strip_triangles(struct.unpack_from(f'<{word(g+8)}H',data,ix)))
            if not tris:continue
            used,idx=np.unique(tris,return_inverse=True)
            v=np.array([struct.unpack_from('<3fI2f',data,base+24*int(i)) for i in used])
            lo,hi=struct.unpack_from('<3f',data,g+28),struct.unpack_from('<3f',data,g+40)
            assert np.all(v[:,:3]>=np.array(lo)-.26) and np.all(v[:,:3]<=np.array(hi)+.26),(key,j)
            mat=materials+word(g+24); slot=word(mat+8)
            name='metal'
            if slot!=0xffffffff:
                desc=tex+word(tex+slot+4); fmt=word(desc+12); addr=fx+word(desc+4)
                w,h=1<<((fmt>>20)&15),1<<((fmt>>24)&15)
                name=f'gun{addr}'
                if name not in tile_images:
                    assert (fmt>>8)&255==12,(key,fmt)
                    im=bc1(data[addr:addr+w*h//2],w,h)
                    im.thumbnail((144,144),Image.Resampling.LANCZOS);tile(name,im)
            lit=.55+.45*((v[:,3].astype(np.uint32)&255)/255.)
            parts[key].append((name,v[:,:3],v[:,4:6],lit,idx.reshape(-1)))
    result=[]
    for e in WEAPONS:
        if e.wardrobe_piece:
            result.append(variants[e.wardrobe_piece])
            continue
        group=[piece for key in e.models for piece in parts[key]]
        if not group:
            result.append([]);continue
        points=np.concatenate([piece[1] for piece in group])
        # Prop-local Y is across the face of the hand mesh. Present its broad side.
        axis=np.linalg.eigh(np.cov(points[:,[0,2]].T))[1][:,-1]
        if axis[np.abs(axis).argmax()]<0:axis=-axis
        up=np.array([-axis[1],axis[0]])
        upright=e.models[0] in ('mltv','dyna')
        def orient(p):
            a=p[:,[0,2]]@axis; b=p[:,[0,2]]@up
            return np.column_stack((b if upright else a,a if upright else -b,p[:,1]))
        result.append([(mat,orient(p),uv,lit,idx) for mat,p,uv,lit,idx in group])
    return result


# Reuse the gallery's stone and timber with a cold, aged finish upstairs.
# Keep the specimens and inspection views on their original disc colours.
BEASTIARY_FINISH = {
    'parquet':(.57,.48,.48), 'wall':(.32,.41,.43), 'wood':(.65,.41,.38),
    'doorwood':(.94,.63,.54), 'doorpost':(.95,.71,.62), 'ceiling':(.32,.31,.36),
    'matboard':(.66,.52,.39), 'trim':(.64,.45,.32), 'brass':(.89,.73,.58),
}


class Mesh:
    def __init__(self,crypt=False):
        self.crypt=crypt
        self.v=[];self.i=[];self.normals=[]

    def add(self, name, points, uv, light, indices, tint=None):
        x,y,w,h=tiles[name]
        base=len(self.v)
        alpha={'16':252,'17':254,'22':254,'23':254,'24':254,'gilt':254,'19':253,'lantern':251}.get(name,255)
        if self.crypt:
            tint=(.83,.74,.67) if str(name).startswith('GAL') else BEASTIARY_FINISH.get(name)
        for p,(u,v),shade in zip(points,uv,light):
            c=max(0,min(255,round(shade*255)))
            rgb=c*0x010101
            if tint:
                r,g,b=tint
                rgb=(round(c*r)<<16)|(round(c*g)<<8)|round(c*b)
            self.v.append((*p,(alpha<<24)|rgb,(x+w*min(1,max(0,u)))/SIZE,(y+h*min(1,max(0,v)))/SIZE))
        self.i.extend(base+int(i) for i in indices)

    def face(self,t,points,shade=1):
        self.add(t,points,[(0,1),(1,1),(1,0),(0,0)],[shade]*4,[0,1,2,0,2,3])

    def model(self,mat,positions,uv,light,indices,normals=None):
        # Disc materials wrap. Split at integer UV boundaries before packing
        # into the atlas so a shirt or weapon never samples the adjacent tile.
        # Clip the shading normal with the same interpolation as the UVs.
        # Zero selects geometric shading on props without authored normals.
        if normals is None:normals=np.zeros_like(positions)
        values=np.column_stack((positions,uv,light,normals))
        for triangle in indices.reshape(-1,3):
            tri=values[triangle]
            polys=[list(tri)]
            for axis in (3,4):
                for seam in range(math.floor(tri[:,axis].min())+1,math.ceil(tri[:,axis].max())):
                    split=[]
                    for poly in polys:
                        halves=[[],[]]
                        for a,b in zip(poly,poly[1:]+poly[:1]):
                            k=int(a[axis]>=seam);halves[k].append(a)
                            if k!=int(b[axis]>=seam):
                                point=a+(b-a)*((seam-a[axis])/(b[axis]-a[axis]))
                                halves[0].append(point);halves[1].append(point)
                        split.extend(p for p in halves if len(p)>=3)
                    polys=split
            for poly in polys:
                p=np.array(poly); tex=p[:,3:5]; tex=tex-np.floor(tex.mean(0))
                ids=[j for i in range(1,len(p)-1) for j in (0,i,i+1)]
                self.add(mat,p[:,:3],tex,p[:,5],ids)
                self.normals.extend(p[:,6:9])

    def box(self,t,x,y,z,w,h,d):
        a,b=x-w/2,x+w/2;c,e=z-d/2,z+d/2;u=y+h
        self.face(t,[(a,y,c),(b,y,c),(b,u,c),(a,u,c)],.94)
        self.face(t,[(b,y,e),(a,y,e),(a,u,e),(b,u,e)],.78)
        self.face(t,[(a,y,e),(a,y,c),(a,u,c),(a,u,e)],.71)
        self.face(t,[(b,y,c),(b,y,e),(b,u,e),(b,u,c)],.83)
        self.face(t,[(a,u,c),(b,u,c),(b,u,e),(a,u,e)])


def weapon_case(stand, width, depth, bottom, weapon_top):
    """Seat a five-pane glass cover in the felt, inside the plinth's collision footprint."""
    x, z = width / 2 - .48, depth / 2 - .48
    top = max(bottom + 4.05, weapon_top + 1.35)
    rail = .13
    for y, thickness in ((bottom, .15), (top, .10)):
        for side in (-1, 1):
            stand.box('brass', 0, y, side*z, 2*x+rail, thickness, rail)
            stand.box('brass', side*x, y, 0, rail, thickness, 2*z-rail)
    for u in (-x, x):
        for f in (-z, z):
            stand.box('brass', u, bottom+.15, f, rail, top-bottom-.15, rail)

    corners = [(-x, -z), (x, -z), (x, z), (-x, z)]
    sill = [(u, bottom+.15, f) for u, f in corners]
    lid = [(u, top+.05, f) for u, f in corners]
    panes = [(sill[i], sill[(i+1)%4], lid[(i+1)%4], lid[i]) for i in range(4)]
    for pane in [*panes, lid]:
        # A translucent vertex color selects the glass pass. The tint and base
        # opacity live on the pane itself, independently of the opaque atlas.
        first = len(stand.v)
        stand.v.extend((*point, 0x109ABDC2, 0., 0.) for point in pane)
        stand.i.extend(first + j for j in (0, 1, 2, 0, 2, 3))
    return top + .10


def portal(hand,u,d):
    if hand==2:
        # Reverse the local width as well as world X to keep the lettering legible.
        x,z=portal(0,-u,d)
        return 2352-x,z
    if hand==0:
        # The upstairs opening faces straight across the balcony, with a much
        # shorter passage than the two diagonal entrances below.
        return 1367.5+(d+23)*.42,1272-u
    q=math.sqrt(.5)
    return ((1262 if hand==1 else 1090)+q*(-u+hand*d),994+q*(-hand*u-d))


def gallery_plan(hand):
    if hand==2:
        return [portal(2,16.97,2),portal(2,-16.97,2),(954,1231),(728,1231),
                (728,1455),(974,1455),(974,1305)]
    if hand==0:
        return [portal(0,-16.97,2),portal(0,16.97,2),(1398,1231),(1507,1231),
                (1507,1405),(1378,1405),(1378,1305)]
    back=809 if hand==1 else 845
    end=1543 if hand==1 else 1528
    # The retail tunnel ends at local depth -2.83 with a 33.94-unit opening.
    # Leave five units for the actual lining between the hub and the new wall.
    rest=[(1241,975),(1241,back),(end,back),(end,1015),(1281,1015)]
    ends=[portal(hand,-16.97*hand,2),portal(hand,16.97*hand,2)]
    return ends+[(x if hand==1 else 2352-x,z) for x,z in rest]


def entrance_depth(hand):
    # The two diagonal openings are in the wood wall at -19.799. Upstairs,
    # the stone reveal is at -23.397 in the shorter balcony coordinate system.
    return -19.86 if hand in (-1,1) else -23.5


def walk_plan(plan,hand):
    side=-16.97 if hand in (-1,2) else 16.97
    # interiorVisible starts clipping .40 world units in from this edge.
    # Align it to the casing so the room stays visible on a diagonal approach.
    start=entrance_depth(hand)-.40/(.42 if hand in (0,2) else 1.)
    return [portal(hand,-side,start),portal(hand,side,start)]+plan[1:]+plan[:1]


def staff_tube(mesh, mat, path, across, sides=16):
    """Sweep round brasswork and cord, keeping each ring normal to its centreline."""
    centres=np.array([p for p,r,light in path])
    tangent=np.gradient(centres,axis=0)
    tangent/=np.linalg.norm(tangent,axis=1)[:,None]
    angles=np.arange(sides)*(2*math.pi/sides)
    normals=(np.cos(angles)[None,:,None]*np.asarray(across) +
             np.sin(angles)[None,:,None]*np.cross(tangent,across)[:,None,:])
    # Baked lobby light remains visible with reflective materials turned off.
    nx,ny,nz=normals.transpose(2,0,1)
    if mat=='velvet':
        gain=.50+.44*np.maximum(0,.87*ny+.47*nz-.14*nx)+.06*np.abs(nx)
    else:
        gain=(.24+.29*np.maximum(0,nz-.4*nx)+.27*np.maximum(0,ny)
              +.67*np.maximum(0,.916*nz-.40*nx)**25+.41*np.maximum(0,.36*nz+.933*nx)**12)
    vertices=centres[:,None,:]+normals*np.array([r for p,r,light in path])[:,None,None]
    shade=gain*np.array([light for p,r,light in path])[:,None]
    idx=[]
    for start in range(0,(len(path)-1)*sides,sides):
        for i in range(sides):
            a,b=start+i,start+(i+1)%sides
            idx.extend((a,b,b+sides,a,b+sides,a+sides))
    points=vertices.reshape(-1,3)
    mesh.add(mat,points,[(.5,.5)]*len(points),shade.ravel(),idx)


def staff_barrier(mesh):
    # Five equal spans across the mouth of the arch. The outer pair of posts
    # occupy the former sign positions. See staffStop in debug_menu.cpp.
    spacing,z=14.3,983.
    anchors=[(1176+u*spacing,z) for u in (-1.5,-.5,.5,1.5)]
    profile=[(0,1.54,.06),(.09,1.53,.18),(.12,1.42,.35),(.17,1.42,1),(.24,1.35,.80),
             (.32,1.18,.61),(.36,1.13,.81),(.38,.86,.60),(.52,.48,.82),
             (.61,.38,.69),(.71,.36,1),(.76,.26,.54),(.92,.22,.83),
             (7.18,.22,1),(7.24,.27,.57),(7.32,.33,1),(7.46,.32,.68),
             (7.54,.52,.58),(7.62,.55,1),(7.68,.50,.86),(7.78,.24,.74),(7.94,.19,.58)]
    # Round finial with a darker reflected floor and a glint on the crown.
    for deg in range(-65,91,14):
        a=math.radians(deg)
        profile.append((8.44+.55*math.sin(a),.55*math.cos(a),.54 if deg<0 else 1))
    profile.append((8.99,.018,1))
    for x,d in anchors:
        staff_tube(mesh,'gilt',[((x,48+y,d),r,light) for y,r,light in profile],(1,0,0),24)

    def rope(a,b):
        start,end=np.array(a),np.array(b)
        length=np.linalg.norm(end-start)
        dx,dz=(end-start)/length
        across=(-dz,0,dx)
        # A catenary with independent gold end sleeves following its slope.
        k=1.34/length
        def ring(s,r,light=1):
            x,d=start+s*np.array((dx,dz))
            h=(math.cosh(k*(s-length/2))-math.cosh(k*.5*length))/k
            return ((x,55.64+h,d),r,light)
        staff_tube(mesh,'velvet',[ring(t,.198) for t in np.linspace(1.04,length-1.04,27)],across,12)
        for left in (True,False):
            ferrule=[(.10,.10,.70),(.45,.10,.82),(.54,.15,1),
                     (.59,.19,.73),(.69,.20,1),(.98,.206,.95),
                     (1.01,.23,.68),(1.10,.23,1),(1.13,.195,.8)]
            staff_tube(mesh,'gilt',[ring(s if left else length-s,r,g) for s,r,g in ferrule],across,12)
    points=[(1176-2.5*spacing,z),*anchors,(1176+2.5*spacing,z)]
    for a,b in zip(points,points[1:]):
        rope(a,b)
    for side in (-1,1):
        staff_tube(mesh,'gilt',[((1176+side*x,55.64,z),r,v) for x,r,v in
                   [(36.04,.43,.42),(35.91,.43,.84),(35.86,.37,1),
                    (35.79,.19,.73),(35.69,.12,.87)]],(0,1,0))


def staff_doors(mesh):
    # The original jambs run from X 1154.42 to 1197.58, Y 48 to 69.75.
    # Keep them and the plaster arch. The leaves sit just inside their rebate.
    def board(mat,x,y,w,h,front,depth=.14):
        mesh.box(mat,1176+x,48+y,front-depth/2,w,h,depth)

    def panel(x,y,w,h):
        # Raised field with clipped corners. Alternate light and dark bevels
        # around the recess instead of drawing a bright line around each panel.
        def rim(inset,z):
            l,r=1176+x-w/2+inset,1176+x+w/2-inset
            b,t=48+y+inset,48+y+h-inset
            k=.68-.39*inset
            return [(l+k,b,z),(r-k,b,z),(r,b+k,z),(r,t-k,z),
                    (r-k,t,z),(l+k,t,z),(l,t-k,z),(l,b+k,z)]
        outer=rim(0,957.18)
        light=(.51,.60,.73,.91,.98,.90,.78,.58)
        for inset,front,mul in ((.15,957.37,1),(.25,957.37,.87),
                                 (.44,957.18,.52),(.51,957.18,.38),(.76,957.30,.86)):
            inner=rim(inset,front)
            for i,j in enumerate((1,2,3,4,5,6,7,0)):
                brightness=light[(i+4)%8 if front<outer[0][2] else i]
                mesh.face('lobbyRail' if i in (0,4) else 'lobbyGrain',
                          [outer[i],outer[j],inner[j],inner[i]],mul*brightness)
            outer=inner
        uv=[((px-1176-x)/w+.5,1-(py-48-y)/h) for px,py,pz in outer]
        mesh.add('lobbyGrain',outer,uv,[.65,.65,.68,.73,.72,.72,.73,.68],
                 [i for j in range(1,7) for i in (0,j,j+1)])

    board('staffGap',0,-.05,43.34,21.9,956.86,.28)
    for side in (-1,1):
        # Pair of doors flanked by narrower, fixed panels and reeded mullions.
        for centre,width in ((5.83,11.51),(17.48,8.3)):
            x=side*centre
            board('lobbyGrain',x,0,width,21.18,957.09,.32)
            board('lobbyRail',x,6.9,width-.12,1.34,957.14)
            panel(x,1.64,width-1.56,5.08)
            panel(x,8.42,width-1.56,11.9)
            board('lobbyRail',x,0,width,1.43,957.17)
        x=side*12.44
        board('lobbyGrain',x,0,1.76,21.23,957.35,.54)
        for delta in (-.58,0,.58):
            board('lobbyGrain',x+delta,1.86,.24,18.13,957.51,.18)
        for base,h in ((0,1.90),(19.92,1.26)):
            board('lobbyRail',x,base,2.05,h,957.58,.27)
        # Backplates, rosettes and round pulls, aged to match the stanchions.
        x=side*1.04
        board('staffGap',x,6.29,1.07,4.93,957.42,.34)
        board('gilt',x,6.42,.74,4.67,957.49,.10)
        board('lobbyGrain',x,6.55,.58,4.41,957.54,.07)
        for y in (6.96,10.55):
            staff_tube(mesh,'gilt',[((1176+x,48+y,d),r,g) for d,r,g in
                       [(957.48,.35,.68),(957.60,.35,.95),(957.69,.17,.75),(958.04,.15,.92)]],(1,0,0))
        staff_tube(mesh,'gilt',[((1176+x,48+y,958.03),r,g) for y,r,g in
                   [(6.73,.03,.58),(6.85,.21,.9),(7.10,.20,1),(7.21,.15,.75),
                    (10.30,.15,.95),(10.36,.20,.83),(10.65,.21,1),(10.77,.03,.86)]],(1,0,0))
    board('lobbyRail',0,21.10,43.26,.73,957.51,.63)
    board('lobbyGrain',0,20.97,43.20,.16,957.58,.24)

    # Mount the plaque on the higher arched mantel at Z 960, above the frame.
    board('staffGap',0,25.47,23.12,4.60,960.29,.36)
    board('lobbyRail',0,25.66,22.86,4.44,960.50,.24)
    mesh.face('staff',[(1187,73.92,960.55),(1165,73.92,960.55),
                       (1165,77.81,960.55),(1187,77.81,960.55)],.86)
    staff_barrier(mesh)


def doorway(hand,sign,level):
    m=Mesh()
    upstairs=hand in (0,2)
    front,back=entrance_depth(hand),2.12
    # Keep the clear opening just inside the gallery's clipping planes. The
    # upstairs metal track passes lower than the wooden lintel downstairs.
    half,head=16.30,22.26 if upstairs else 23.26
    # Tints before the game's display gamma. Aim for the bathroom surround
    # (31,34,37) and the adjoining lobby boards (41,44,48) after presentation.
    casing_tint=(.122,.145,.176)
    timber=(.184,.242,.28)
    def panel(points,shade=1,vertical=False):
        uv=[(0,1),(1,1),(1,0),(0,0)]
        if vertical:uv=[(v,u) for u,v in uv]
        m.add('wood',points,uv,[shade]*4,[0,1,2,0,2,3],tint=timber)

    def casing(depth,width,return_to):
        # Continuous mitres. The top and side pieces share both the corner
        # positions and the cross-section of the moulding at each joint.
        w,h=half+width,head+width
        inner=[(-half,0,depth),(-half,head,depth),(half,head,depth),(half,0,depth)]
        outer=[(-w,0,depth),(-w,h,depth),(w,h,depth),(w,0,depth)]
        for i in range(3):
            a,b=outer[i:i+2]
            length=math.dist(a,b)
            left=width/length if i>0 else 0
            right=1-width/length if i<2 else 1
            m.add('casing',[a,b,inner[i+1],inner[i]],[(0,1),(1,1),(right,0),(left,0)],
                  [1]*4,[0,1,2,0,2,3],tint=casing_tint)
            panel([a,b,(*b[:2],return_to),(*a[:2],return_to)],.68)

    casing(front,1.78,front+.12)
    # All four room walls start at height 24, even at the lower balcony tracks.
    casing(back,24.14-head,1.10)
    if upstairs:
        # Each stone opening has a different width. Close the two cheeks
        # behind the trim without a projecting bar across the entrance.
        outside=21.25 if hand==0 else 20.02
        for side in (-1,1):
            a,b=side*half,side*outside
            panel([(a,0,-23.42),(b,0,-23.42),(b,24,-23.42),(a,24,-23.42)],.85,True)
        panel([(-half,head,-23.42),(half,head,-23.42),(half,24,-23.42),(-half,24,-23.42)],.82)
        m.box('lobbyRail',0,26.2,-24.6,38,6.9,1.2)
        m.face(sign,[(-18,26.65,-25.36),(18,26.65,-25.36),(18,32.65,-25.36),(-18,32.65,-25.36)])
    else:
        m.face(sign,[(-13.7,29.15,-20.22),(13.7,29.15,-20.22),(13.7,33.20,-20.22),(-13.7,33.20,-20.22)])

    # Retain the original recessed wall panels and skirting downstairs.
    # Only box in the cut ends where the new gallery meets the old passage.
    for side in (-1,1):
        u=side*half
        def lining(a,b):
            panel([(u,0,a),(u,0,b),(u,head,b),(u,head,a)],.81,True)
        if upstairs:
            lining(front,back)
        else:
            lining(front,front+.46)
            lining(-2.90,back)
            for d in (front+.46,-2.90):
                panel([(u,0,d),(side*17,0,d),(side*17,head,d),(u,head,d)],.73,True)
    span=half if upstairs else 17.
    panel([(-span,head,front),(span,head,front),(span,head,back),(-span,head,back)],.70)

    # Fill only the gap between the original stone and the gallery floor.
    # A tiny overlap at the cut stone edge accommodates its vertex rounding.
    start=-22.1 if upstairs else -2.96
    panel([(-half,.012,start),(half,.012,start),(half,.012,back),(-half,.012,back)],.76)
    m.v=[(wx,level+y,wz,*rest) for u,y,d,*rest in m.v for wx,wz in [portal(hand,u,d)]]
    if upstairs:
        # A second plaque along the curve is legible from the foot of the stairs.
        # Span two wallpaper panels with a straight timber backing.
        plate=Mesh()
        plate.box('lobbyRail',0,0,0,31.5,6.1,1.45)
        plate.face(sign,[(-15,.45,.77),(15,.45,.77),(15,5.65,.77),(-15,5.65,.77)])
        base=len(m.v)
        side=1 if hand==0 else -1
        m.v.extend((1176+side*(222.4-.30*f)-.954*u,66.7+y,1041.65-side*.30*u+.954*f,*rest)
                   for u,y,f,*rest in plate.v)
        m.i.extend(base+i for i in plate.i)
    elif hand==1:
        # Share the ground-floor entrance draw so the doors remain visible
        # from the lobby, independently of which gallery interiors are culled.
        staff_doors(m)
    return m


def framed_print(mesh, name, center, inward, height):
    x,y,z = center
    nx,nz = inward
    w,h = tile_images[name].size
    def rim(margin,depth):
        half_w,half_h = .5*height*w/h+margin,.5*height+margin
        return [(x-nz*u+nx*depth,y+v,z+nx*u+nz*depth)
                for u,v in ((-half_w,-half_h),(half_w,-half_h),(half_w,half_h),(-half_w,half_h))]
    outer = rim(1.4,.035)
    # Raised timber, a brass lip, and a recessed mat. The artwork retains its full image area.
    for margin,depth,surface in ((1.4,.48,'doorwood'),(1.14,.68,'doorwood'),
                                 (.76,.62,'doorwood'),(.58,.38,'brass'),(0,.38,'matboard')):
        inner = rim(margin,depth)
        for i in range(4):
            j = (i+1)%4
            mesh.face(surface,[outer[i],outer[j],inner[j],inner[i]],(.86,.91,1.,.94)[i])
        outer = inner
    mesh.face(name,outer)


def beastiary_pier(mesh,x,y,z,inward):
    # Between prints, a carved dark pilaster with a caged amber lamp.
    nx,nz=inward
    def block(tile,u,h,f,w,height,d):
        mesh.box(tile,x-nz*u+nx*f,y+h,z+nx*u+nz*f,
                 abs(nz)*w+abs(nx)*d,height,abs(nx)*w+abs(nz)*d)
    block('doorpost',0,0,.52,2.28,35,1.10)
    for h in (0,31.6):
        block('wood',0,h,.68,3.65,3.4,1.4)
    for h in (3.4,6.73,30.54,31.4):
        block('brass',0,h,.66,2.76,.16,1.36)
    for u in (-.87,.87):
        block('trim',u,7,1.12,.13,23.5,.15)
    block('brass',0,14,1.27,1.34,6,.5)
    block('doorwood',0,14.18,1.58,1.12,5.64,.18)
    block('lantern',0,15.3,2.13,.88,3.38,.88)
    for h in (14.95,18.68):
        block('brass',0,h,2.08,1.58,.35,1.52)
    for u in (-.52,.52):
        block('doorwood',u,15.3,2.13,.16,3.38,1.15)
    block('doorwood',0,16.89,2.59,1.14,.18,.13)


def room_mesh(plan,floor,prints,level,crypt=False):
    mesh=Mesh(crypt=crypt)
    # Lay one continuous floor and ceiling inside the footprint. Clipping the
    # tiles to its edges preserves the diagonal entrance without overlapping it.
    def area(poly):
        return sum(x*zz-z*xx for (x,z),(xx,zz) in zip(poly,poly[1:]+poly[:1]))*.5
    edges=list(zip(plan,plan[1:]+plan[:1]))
    center=tuple(np.mean(plan,axis=0))
    wedges=[[center,a,b] for a,b in edges]
    # Both wings are star-shaped with two re-entrant corners at their doors.
    # Clip each triangle separately: treating those corners as convex cuts a
    # strip from the floor and ceiling all the way along the adjacent walls.
    assert all(area(tri)*area(plan)>0 for tri in wedges)
    def clip(poly,axis,bound,direction):
        result=[]
        for p,q in zip(poly,poly[1:]+poly[:1]):
            dp=direction*(p[axis]-bound);dq=direction*(q[axis]-bound)
            if dp>=0:result.append(p)
            if (dp>=0)!=(dq>=0):
                t=dp/(dp-dq);result.append((p[0]+(q[0]-p[0])*t,p[1]+(q[1]-p[1])*t))
        return result
    step=20;covered=0.
    for tri in wedges:
        for x in range(math.floor(min(p[0] for p in tri)/step)*step,math.ceil(max(p[0] for p in tri)),step):
            for z in range(math.floor(min(p[1] for p in tri)/step)*step,math.ceil(max(p[1] for p in tri)),step):
                poly=tri
                for axis,bound,sign in [(0,x,1),(0,x+step,-1),(1,z,1),(1,z+step,-1)]:
                    poly=clip(poly,axis,bound,sign)
                if len(poly)<3 or abs(area(poly))<1e-7:continue
                covered+=abs(area(poly))
                uv=[((xx-x)/step,(zz-z)/step) for xx,zz in poly]
                idx=[i for k in range(1,len(poly)-1) for i in (0,k,k+1)]
                for art,y,shade in [(floor,level,.85),('ceiling',level+35,.64)]:
                    mesh.add(art,[(xx,y,zz) for xx,zz in poly],uv,[shade]*len(uv),idx)
    assert math.isclose(covered,abs(area(plan)),rel_tol=1e-9), (covered,area(plan))
    for k,((x,z),(xx,zz)) in enumerate(edges):
        spans=math.ceil(math.hypot(xx-x,zz-z)/16)
        for i in range(spans):
            a=i/spans;b=(i+1)/spans;ax=x+(xx-x)*a;az=z+(zz-z)*a;bx=x+(xx-x)*b;bz=z+(zz-z)*b
            for low,high,art,shade in [(0,.85,'trim',.71),(.85,6.5,'wood',.8),(6.5,7.1,'trim',.83),
                                       (7.1,31,'wall',.77),(31,32,'trim',.82),(32,35,'wood',.69)]:
                low=max(low,24.) if k==0 else low
                if low>=high:continue
                mesh.face(art,[(ax,level+low,az),(bx,level+low,bz),(bx,level+high,bz),(ax,level+high,az)],shade)
    winding = math.copysign(1,area(plan))
    for ((x,z),(xx,zz)),wall in zip(edges[2:6],prints):
        dx,dz = xx-x,zz-z
        length = math.hypot(dx,dz)
        inward = (-winding*dz/length,winding*dx/length)
        for index,name in enumerate(wall):
            if mesh.crypt and index:
                gap=index/len(wall)
                beastiary_pier(mesh,x+gap*dx,level,z+gap*dz,inward)
            t = (index+.5)/len(wall)
            height = 18.6 if index==len(wall)//2 else 16.6
            framed_print(mesh,name,(x+t*dx,level+19.2,z+t*dz),inward,height)
    return mesh


def mount(mesh,x,z,nx,nz,level):
    if len(mesh.normals):
        n=np.asarray(mesh.normals)
        assert len(n)==len(mesh.v) and np.isfinite(n).all()
        n=n/np.maximum(1.e-8,np.linalg.norm(n,axis=1,keepdims=True))
        mesh.normals=np.rint(np.column_stack((-nz*n[:,0]+nx*n[:,2],n[:,1],nx*n[:,0]+nz*n[:,2],
                                                np.zeros(len(n))))*127).astype('i1')
    mesh.v=[(x-nz*u+nx*f,level+y,z+nx*u+nz*f,*rest) for u,y,f,*rest in mesh.v]
    return mesh


def flare():
    mesh=Mesh()
    for lo,hi,rad,art in [(0,.42,.61,'brass'),(.42,4.3,.54,'signal'),(4.3,4.63,.54,'metal')]:
        ring=[(rad*math.cos(i*math.tau/12),rad*math.sin(i*math.tau/12)) for i in range(12)]
        for i,(x,z) in enumerate(ring):
            xx,zz=ring[(i+1)%len(ring)]
            mesh.face(art,[(x,lo,z),(xx,lo,zz),(xx,hi,zz),(x,hi,z)],.83+.15*math.cos(i*math.tau/12))
        mesh.add(art,[(x,hi,z) for x,z in ring],[(.5,.5)]*12,[1]*12,[v for i in range(1,11) for v in (0,i,i+1)])
    return mesh


def binding_seal():
    # Faded gilt inlay on the red velvet tops, visible around the models' feet.
    im=Image.new('RGB',(128,128),'#59131b')
    draw=ImageDraw.Draw(im)
    def point(a,r):
        return (64+r*math.sin(a),64-r*math.cos(a))
    for r in (44,47,57):
        draw.ellipse((64-r,64-r,64+r,64+r),outline='#a15d36')
    for i in range(56):
        a=i*math.tau/56
        draw.line((point(a,49 if i%4==0 else 52),point(a,55)),fill='#c08950')
    draw.line([point(i*math.tau*3/7,44) for i in range(8)],fill='#9a4b2e',width=2)
    draw.rectangle((3,3,124,124),outline='#8d432f')
    return im


def throne(stand,w,h,d):
    # A freestanding presentation dais on the Wardrobe's central axis.
    stand.box('gilt',0,.7,0,w+.8,.18,d+.8)
    stand.box('doorwood',0,.88,0,w+.45,.58,d+.45)
    stand.box('brass',0,1.46,0,w+.2,.12,d+.2)
    stand.box('wood',0,1.58,0,w,h-1.58,d)
    for x in (-w/2+.77,w/2-.77):
        for z in (-d/2+.6,d/2-.6):
            stand.box('gilt',x,1.58,z,1.09,h-1.58,1.51)
            stand.box('doorwood',x,1.95,z,1.15,h-2.4,1.57)
            stand.box('brass',x,1.95,z,.18,h-2.4,1.62)
    stand.box('gilt',0,h-.45,0,w+.07,.14,d+.07)
    stand.box('doorwood',0,h-.31,0,w+.18,.31,d+.18)
    stand.box('velvet',0,h+.18,0,w,.24,d)
    for side in (-1,1):
        stand.box('gilt',side*(w/2-.4),h+.42,0,.09,.008,d-.8)
        stand.box('gilt',0,h+.42,side*(d/2-.4),w-.8,.008,.09)
    # A three-point gold crown inlaid in the burgundy top, visible even
    # before a campaign has earned the figure.
    def inlay(points):
        stand.face('gilt',[(x,h+.43,z) for x,z in points])
    inlay([(-3,2.05),(3,2.05),(3,2.6),(-3,2.6)])
    inlay([(-3,1.7),(3,1.7),(3.4,.45),(-3.4,.45)])
    for a,b,c in ((-3.4,-4.2,-1.1),(-1.68,0,1.68),(1.1,4.2,3.4)):
        z=-3.1 if not b else -1.85
        inlay([(a,.45),(c,.45),(b+.08,z),(b-.08,z)])


def bake():
    fxsize,anchors,cleared=room_art()
    tile('staffGap',Image.new('RGB',(8,8),'#0e1013'))
    tile('velvet',Image.new('RGB',(8,8),'#a30a17'))
    tile('gilt',Image.new('RGB',(8,8),'#cfa04c'))
    tile('brass',Image.new('RGB',(8,8),'#b2965c'))
    tile('felt',Image.new('RGB',(8,8),'#334c40'))
    tile('seal',binding_seal().resize((112,112),Image.Resampling.LANCZOS))
    tile('lantern',Image.new('RGB',(8,8),'#ffa34c'))
    tile('metal',Image.new('RGB',(8,8),'#777875'))
    tile('signal',Image.new('RGB',(8,8),'#9c3c29'))
    tile('matboard',Image.new('RGB',(8,8),'#c8bdab'))
    for room in WALL_PRINTS.values():
        for wall in room:
            for name in wall:
                if name not in tile_images:
                    # Fit all four galleries into one texture. Only the framed copies
                    # are resampled, leaving the Gallery slides and character art intact.
                    tile(name,gallery_print(name).resize((576,404),Image.Resampling.LANCZOS))
    costumes,variants=collection()
    original=np.concatenate([part[1] for part in costumes[0] if part[0] not in ('held-gun','held-saw')])
    # The wardrobe figure and the disc's hand meshes share game units. Convert once
    # for the entire collection so a pistol retains its actual size beside a shotgun.
    display_scale=18.0/np.ptp(original[:,1])
    pieces=weapon_collection(variants)+costumes
    exhibits=WEAPONS+COSTUMES[:len(costumes)]
    first_deadite=len(exhibits)
    exhibits+=DEADITES+BOSSES
    first_npc=len(exhibits)
    exhibits+=NPCS
    anm=ROOT/'game/ANM'
    crowd=crowd_collection(anm,tile,bc1,DEADITES+NPCS)
    pieces+=crowd[:len(DEADITES)]+[boss_model(anm,item,tile,bc1) for item in BOSSES]+crowd[len(DEADITES):]
    assert len(pieces)==len(exhibits)
    stations_upstairs=([(x,1249,0,1) for x in (1412,1446,1480)]+
                       [(1488,z,-1,0) for z in (1279,1310,1341,1372)]+
                       [(x,1386,0,-1) for x in (1465,1434,1403)]+
                       [(1396,z,1,0) for z in (1353,1317)]+
                       [(1440,z,-1,0) for z in (1281,1317,1353)])
    assert len(stations_upstairs)==len(DEADITES)+len(BOSSES)
    positions=display_positions()
    assert len(positions)==len(NPCS) and len({item.models[0] for item in NPCS})==len(NPCS)
    stations_upstairs+=positions
    plaque('staff',[('STAFF ONLY',36,39)],408,72)
    plaque('npcs',[('NPC Displays',41,50)],480,84)
    plaque('bestiary',[('Deadite Bestiary',41,48)],480,84,'#321215')
    for label,title in [('weapons','Weapon View'),('models','Wardrobe')]:
        plaque(label,[(title,41,52)],416,84)
    for i,item in enumerate(exhibits):
        if item is COSTUMES[-1]:
            plaque(i,[(item.title,35,38),(item.caption,78,21)],480,106,'#491323')
            continue
        font=31 if len(item.title)<17 else 26
        if i>=first_npc:
            while ImageFont.truetype('georgia.ttf',font).getlength(item.title)>284:
                font-=1
        details=textwrap.wrap(item.caption,38)
        lines=[(item.title,22,font)]+[(line,54+16*j,15) for j,line in enumerate(details)]
        plaque(i,lines,322,88,'#321215' if first_deadite<=i<first_npc else '#1e2925')
    pack_tiles()
    objects=[];stands=[];stations=[]
    variant_stations={(18,19):(1261,928),(7,5):(1261,877)}
    for i,item in enumerate(exhibits):
        is_weapon=i<len(WEAPONS)
        upstairs=i>=first_deadite
        bestiary=first_deadite<=i<first_npc
        level=87 if upstairs else 48
        if upstairs:
            x,z,nx,nz=stations_upstairs[i-first_deadite]
            w,h,d=16,4.8,11
            if item.models[0] in ('Dog2','FriendlyDog'):d=16
            if item.models[0]=='ArmouredGuardian':w,h,d=24,5.8,17
            if item in BOSSES:w,h,d=25,6.5,26
        elif is_weapon:
            if item.wardrobe_piece:
                x,z=variant_stations[item.wardrobe_piece]
                nx,nz=1,0
            else:
                row,col=divmod(i,6);x=1301+44*col;z=(956,1002,857,907)[row]
                nx,nz=0,(1,-1,1,-1)[row]
            w,h,d=21,7,9
        elif item is COSTUMES[-1]:
            x,z,nx,nz=956,926,1,0
            w,h,d=23,6.3,15
        else:
            x,z,nx,nz=[(1057,990,0,-1),(972,990,0,-1),(886,990,0,-1),(854,926,1,0),
                       (866,864,0,1),(914,864,0,1),(962,864,0,1),
                       (1010,864,0,1),(1058,864,0,1),(1014,990,0,-1)][i-len(WEAPONS)]
            w,h,d=16,4.8,10
        stand=Mesh(crypt=bestiary)
        stand.box('wood',0,0,0,w+1,.7,d+1)
        if item is COSTUMES[-1]:
            throne(stand,w,h,d)
        elif item in BOSSES:
            stand.box('brass',0,.7,0,w+.25,.2,d+.25)
            stand.box('doorwood',0,.9,0,w,h-.9,d)
        else:
            stand.box('wood',0,.7,0,w,h-.7,d)
        stand.box('brass',0,h,0,w+.32,.18,d+.32)
        if item is not COSTUMES[-1]:
            stand.box('seal' if bestiary else 'felt',0,h+.18,0,w,.24,d)
        pw=w*.82; py=.95; top=h-.45; front=d/2+.045
        if item is COSTUMES[-1]:
            py,top,pw=1.65,h-.51,w*.805
        stand.face(i,[(-pw/2,py,front),(pw/2,py,front),(pw/2,top,front),(-pw/2,top,front)])
        obj=Mesh(); mount_y=h+.43
        if pieces[i]:
            points=np.concatenate([p[1] for p in pieces[i]])
            lo,hi=points.min(0),points.max(0)
            center=np.array([(lo[0]+hi[0])/2,lo[1],(lo[2]+hi[2])/2])
            scale=display_scale*1.1 if item is COSTUMES[-1] else display_scale
            if upstairs:
                scale=min(1.78,(w-1)/(hi[0]-lo[0]),(d-1)/(hi[2]-lo[2]),22/(hi[1]-lo[1]))
            for mat,p,uv,lit,ids,*directions in pieces[i]:
                pos=(p-center)*scale
                pos[:,1]+=mount_y
                obj.model(mat,pos,uv,lit,ids,*directions)
        else:
            obj=flare()
            obj.v=[(u*.47,y*.47+mount_y,f*.47,*rest) for u,y,f,*rest in obj.v]
        height=max(v[1] for v in obj.v)
        if is_weapon:
            height=weapon_case(stand,w,d,h+.42,height)
        objects.append(mount(obj,x,z,nx,nz,level));stands.append(mount(stand,x,z,nx,nz,level))
        stations.append((x,level,z,nx,nz,(w+1)/2,(d+1)/2,height))
    wings=[(1,'weapons','oak',48),(-1,'models','parquet',48),(0,'bestiary','parquet',87),
           (2,'npcs','parquet',87)]
    architecture=[];paths=[]
    for hand,sign,floor,level in wings:
        plan=gallery_plan(hand)
        paths.append(walk_plan(plan,hand))
        architecture.append(room_mesh(plan,floor,WALL_PRINTS[sign],level,crypt=hand==0))
        architecture.append(doorway(hand,sign,level))
    meshes=objects+stands+architecture
    dst=ROOT/'media/museum/gallery.bin'
    dst.parent.mkdir(exist_ok=True)
    tmp=dst.with_suffix('.building')
    with tmp.open('wb') as f:
        f.write(struct.pack('<4s7I',b'MUG7',fxsize,len(anchors),len(meshes),SIZE,8,len(cleared),len(stations)))
        f.write(struct.pack(f'<{len(anchors)}I',*anchors))
        for span in cleared:f.write(struct.pack('<3I',*span))
        for path in paths:
            f.write(struct.pack('<I',len(path)))
            for p in path:f.write(struct.pack('<2f',*p))
        for station,item in zip(stations,exhibits):
            f.write(struct.pack('<8fI',*station,0x80000000 if item is COSTUMES[-1] else item.recollection))
            for field in (item.title,item.caption,item.description,item.stats,item.origin):
                b=field.encode('ascii');f.write(struct.pack('<I',len(b)));f.write(b)
        model_normals=[]
        for mi,mesh in enumerate(meshes):
            lookup={};verts=[];idx=[];directions=[]
            smooth=len(mesh.normals)>0 and np.any(mesh.normals)
            if smooth: assert mi<len(objects)
            for i in mesh.i:
                v=struct.pack('<3fI2f',*mesh.v[i])
                # Split hard edges even if the baked vertex colours agree.
                key=(v,mesh.normals[i].tobytes()) if smooth else (v,b'')
                if key not in lookup:
                    lookup[key]=len(verts);verts.append(v)
                    if smooth:directions.append(key[1])
                idx.append(lookup[key])
            if mi<len(objects):model_normals.append(b''.join(directions))
            assert 0<len(verts)<=65535
            f.write(struct.pack('<II',len(verts),len(idx)));f.write(b''.join(verts))
            f.write(np.asarray(idx,dtype='<u2').tobytes())
        standard=atlas.copy()
        for name,im in standard_tiles.items():
            x,y,_,_=tiles[name]
            place(standard,im,int(x),int(y))
        def compress(image,side):
            buf=io.BytesIO()
            image.resize((side,side),Image.Resampling.LANCZOS).save(buf,'DDS',pixel_format='DXT1')
            assert buf.getvalue()[84:88]==b'DXT1'
            return buf.getvalue()[128:]
        offset=0
        patches=[]
        for level in range(8):
            side=SIZE>>level
            enhanced=compress(atlas,side)
            base=compress(standard,side)
            f.write(enhanced)
            # Only differing BC1 blocks are needed for the standard-art setting.
            changed=np.flatnonzero(np.frombuffer(enhanced,'<u8')!=np.frombuffer(base,'<u8'))
            for run in np.split(changed,np.flatnonzero(np.diff(changed)>8)+1):
                if len(run):
                    a,b=int(run[0])*8,(int(run[-1])+1)*8
                    patches.append((offset+a,base[a:b]))
            offset+=len(enhanced)
        f.write(struct.pack('<I',len(patches)))
        for at,raw in patches:
            f.write(struct.pack('<II',at,len(raw)));f.write(raw)
        # Same optional normal stream as MUG6, one signed byte per component.
        f.write(b'NRM1')
        for raw in model_normals:
            f.write(struct.pack('<I',len(raw)//4));f.write(raw)
    tmp.replace(dst)
    print(f'{len(WEAPONS)} armory exhibits, {len(COSTUMES)} costumes, {len(DEADITES)} Deadites, {len(BOSSES)} bosses, {len(NPCS)} NPCs, {len(cleared)} replaced retail batches, {len(meshes)} meshes, {dst.stat().st_size:,} bytes')


if __name__=='__main__':
    bake()
