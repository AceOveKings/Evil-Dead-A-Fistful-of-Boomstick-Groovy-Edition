"""Read the original stage materials and tree mesh strips for Crystal Lake."""
from functools import lru_cache
from pathlib import Path
import io
import struct

import numpy as np
from PIL import Image

MAPS = Path(__file__).resolve().parents[1] / 'game/Maps/BINXMF'


class StageArt:
    def __init__(self, number):
        self.data = (MAPS / f'EDMap{number}.XMF').read_bytes()
        h = struct.unpack_from('<11I', self.data)
        self.objects, self.count = h[2], h[4]
        self.obj = 44 + h[10] + h[5]
        self.mat = self.obj + h[6]
        self.tex = self.mat + h[7]
        self.fx = self.tex + h[8]

    def word(self, at):
        return struct.unpack_from('<I', self.data, at)[0]

    @lru_cache(maxsize=16)
    def image(self, slot):
        b, u = self.data, self.word
        rec = self.tex + 4 + slot * 16
        desc = self.tex + u(rec+4)
        start, fmt = self.fx + u(desc+4), u(desc+12)
        w, h = 1 << ((fmt >> 20) & 15), 1 << ((fmt >> 24) & 15)
        kind = (fmt >> 8) & 255
        if kind == 11:
            palette = self.fx + u(self.tex + u(rec+8) + 4)
            colors = np.frombuffer(b, 'u1', 1024, palette).reshape(-1, 4)[:, [2,1,0,3]]
            # Xbox swizzled P8 data, including rectangular surfaces.
            y, x = np.indices((h,w))
            address = np.zeros((h,w), np.int32)
            bit = 1
            for n in range(max(w,h).bit_length()-1):
                for size, axis in ((w,x), (h,y)):
                    if (1 << n) < size:
                        address |= ((axis >> n) & 1)*bit
                        bit <<= 1
            return Image.fromarray(colors[np.frombuffer(b,'u1',w*h,start)[address]])
        fourcc, block = {12:(b'DXT1',8),14:(b'DXT3',16),15:(b'DXT5',16)}[kind]
        size = ((w+3)//4) * ((h+3)//4) * block
        header = (b'DDS ' + struct.pack('<7I',124,0x81007,h,w,size,0,1) + bytes(44)
                  + struct.pack('<II4s',32,4,fourcc) + bytes(20) + struct.pack('<5I',0x1000,0,0,0,0))
        return Image.open(io.BytesIO(header+b[start:start+size])).convert('RGBA')

    def groups(self, mesh):
        obj,u = self.obj, self.word
        entry = obj + 4 + 76*mesh
        for i in range(u(entry+4) & 65535):
            g = obj + u(entry) + i*76
            ref = u(self.mat + u(g+24) + 8)
            if ref != 0xffffffff:
                yield (ref-4)//16, g

    def strip(self, mesh, g):
        obj,u,b = self.obj,self.word,self.data
        entry = obj + 4 + 76*mesh
        ib = obj + u(obj + u(44+u(entry+8)+4)+4)
        stream = obj+u(g+64)
        vb = self.fx + u(obj+u(stream+4)+4)
        first = u(stream+8) + (u(g+68) & 0x7fffffff)
        count = u(g+4)
        stride = {6:24, 2:32}[u(self.mat+u(g+24)+4)]
        vb += first*stride
        v = np.ndarray((count,3), '<f4', buffer=b, offset=vb, strides=(stride,4))
        uv = np.ndarray((count,2), '<f4', buffer=b, offset=vb+16, strides=(stride,4))
        colors = np.ndarray((count,4), 'u1', buffer=b, offset=vb+12, strides=(stride,1))
        raw = np.frombuffer(b,'<u2',u(g+8),ib+2*u(g+16)).astype('i4') - first
        tri = np.stack((raw[:-2],raw[1:-1],raw[2:]),axis=1)
        tri[1::2] = tri[1::2,::-1]
        tri = tri[(tri[:,0]!=tri[:,1]) & (tri[:,1]!=tri[:,2]) & (tri[:,0]!=tri[:,2])]
        return v, uv, colors, tri


# Array slice -> (campaign map, texture table entry). Independent slices let
# planks, masonry and branches repeat without borrowing colour from a neighbour.
SURFACES = (
    (1,19), (1,178), (1,83), (1,121), (1,190), (4,182), (1,44), (4,184),
    (4,43), (4,155), (4,178), (4,215), (1,329), (4,89), (4,98), (4,137), (4,217)
)


class Camp:
    def __init__(self):
        self.stages = {i:StageArt(i) for i in (1,4)}
        self.trees = [self.model(1,i,{19:3,178:4}) for i in range(613,629)]
        self.stump = self.model(4,148,{89:24,98:25})
        # One texel per half unit. Red holds occlusion, green and blue hold
        # warm and cold light pools. Sampling this costs one lookup per pixel.
        self.light = np.zeros((1024,1024,4),np.uint8)

    def layers(self):
        return b''.join(self.stages[k].image(i).resize((256,256), Image.Resampling.BILINEAR).tobytes()
                        for k,i in SURFACES)

    def stamp(self,x,z,rx,rz,strength,channel=0):
        u,v = 512+2*x,512+2*z
        x0,x1 = max(0,int(u-2*rx)),min(1024,int(u+2*rx+1))
        z0,z1 = max(0,int(v-2*rz)),min(1024,int(v+2*rz+1))
        if x1<=x0 or z1<=z0:return
        dx=(np.arange(x0,x1)+.5-u)/(2*rx)
        dz=(np.arange(z0,z1)+.5-v)/(2*rz)
        value=np.maximum(0,1-dx[None,:]**2-dz[:,None]**2)**2
        patch=self.light[z0:z1,x0:x1,channel]
        np.maximum(patch,(value*(255*strength)).astype('u1'),out=patch)

    def model(self,number,mesh,materials):
        stage=self.stages[number]
        groups=[(materials[slot],*stage.strip(mesh,g)) for slot,g in stage.groups(mesh)]
        points=np.concatenate([p for _,p,*_ in groups])
        bottom=points[:,1].min()
        base=points[points[:,1] < bottom+1.]
        origin=(base.max(0)+base.min(0))*.5
        origin[1]=bottom
        height=np.ptp(points[:,1])
        radius=np.linalg.norm((base-origin)[:,[0,2]],axis=1).max()/height
        return [(mat,(p-origin)/height,uv,col,tri) for mat,p,uv,col,tri in groups],radius

    def plant(self,face,position,height,angle,index,tone):
        # Preserve the original topology, bark seam, branch UVs and relative
        # vertex shading. Re-light the source's night colours for winter.
        model,radius=self.trees[index%len(self.trees)] if index>=0 else self.stump
        c,s=np.cos(angle),np.sin(angle)
        matrix=np.array(((c,0,s),(0,1,0),(-s,0,c)))*height
        for mat,vertices,uv,col,triangles in model:
            points=(vertices@matrix+position).tolist()
            shade=np.clip((col[:,:3].mean(axis=1)*.85+142.)*(tone/230.),108,255).astype(int)
            for ii in triangles:
                if len(set(ii))<3:continue
                value=int((shade[ii[0]]+shade[ii[1]]+shade[ii[2]])//3)
                face([points[j] for j in ii],mat,0xff000000 | (value*0x010101),uv[ii])
        x,_,z=position
        self.stamp(x,z,max(3.,height*.21),max(3.,height*.18),.78)
        if index>=0:
            self.stamp(x+height*.24,z+height*.31,height*.38,height*.42,.43)
        return float(radius*height)
