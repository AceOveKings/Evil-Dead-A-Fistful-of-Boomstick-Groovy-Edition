"""Render the arcade opening from the shipped waterfront, models and native clips.

Uses numpy, Pillow, moderngl and imageio-ffmpeg on the authoring machine.
The game plays the resulting WMV through its normal story-movie presenter.

Run from the project root with the current wardrobe preview and voice bank.
    python tools/build_crystal_lake_opening.py --wardrobe-dir media/crystal-lake
    python tools/build_crystal_lake_opening.py --outfit medieval
The batch leaves CrystalLakeOpening.wmv intact. Keep the outfit keys in sync
with the movie paths in recomp_play_lake_opening in src/intro_movie.c.
"""
import argparse
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import wave

import imageio_ffmpeg
import moderngl as gl
import numpy as np
from PIL import Image

from build_costume_preview import JOINT, bc1_pixels
from build_jason_arcade import ART, GAME, PROJECT, VERTEX, Mesh, atlas, build_mesh, install, single, uv
from crystal_lake_mask import broken_faceplate
from jason_face import fitted_shell, orbital_liners
from crystal_lake_footwork import CONTACTS, DECK_END
from crystal_lake_stage import (DURATION, FPS, POOL, Rig, ash_pose, camera, jason_pose,
                                point, step, unit)

VERSION='#version 330\n'
WORLD_VS=VERSION+'''
uniform mat4 clipMatrix;
in vec3 pos,normal; in vec2 uv; in uint material; in vec4 tint;
out vec3 P,N,T; out vec2 UV; flat out int M;
void main(){P=pos;N=normal;T=tint.rgb;UV=uv;M=int(material);gl_Position=clipMatrix*vec4(pos,1);}
'''
SKY_VS=VERSION+'''
out vec2 ndc;
void main(){ndc=vec2(gl_VertexID==2?3:-1,gl_VertexID==1?3:-1);
gl_Position=vec4(ndc,.9999999,1);}
'''


def world_shaders():
    # Read the same material and sky functions the D3D scene uses. This keeps
    # the fully rendered shots in sync with the playable lake's colours.
    h=(PROJECT/'src/crystal_lake_shaders.h').read_text()
    common=VERSION+'''
uniform vec4 eyeTime,ashFeet,bossFeet,camRight,camUp,camForward;
uniform sampler2D signArt,winter,baked;
uniform sampler2DArray camp;
const vec3 lightDir=vec3(-.57,.39,-.72),haze=vec3(.492,.592,.68);
float saturate(float x){return clamp(x,0.,1.);}
out vec4 outColor;
'''
    def glsl(code):
        code=re.sub(r'([0-9.])f\b',r'\1',code)
        for a,b in [('float2','vec2'),('float3','vec3'),('float4','vec4'),('lerp(','mix('),
                    ('winter.Sample(repeatFilter,','texture(winter,'),('baked.Sample(signFilter,','texture(baked,'),
                    ('camp.Sample(repeatFilter,','texture(camp,'),
                    ('signArt.Sample(signFilter,','texture(signArt,'),('winter.SampleLevel(repeatFilter,','textureLod(winter,')]:
            code=code.replace(a,b)
        return code
    ground=h[h.index('float3 lightSnow'):h.index('struct SkyVert')]
    ground=ground.replace('float4 sceneryPS(Fragment i):SV_TARGET','void main()')
    for name,local in [('world','P'),('n','N'),('uv','UV'),('mat','M'),('tint','T')]:
        ground=ground.replace('i.'+name,local)
    # The movie view faces down -Z. The game's +Z camera reads the same
    # two-sided lettering from the opposite side of the sign.
    ground=ground.replace('signFilter,UV)', 'signFilter,float2(1.-UV.x,UV.y))')
    ground=glsl(ground).replace('clip(foliage.a-.23);','if(foliage.a<.23)discard;')
    ground=ground.replace('return vec4(mix(c,haze,mist),1);','''
    if(M==1||M==2||M==6||M==16||M==17||M==18){
        vec3 q=(lightMatrix*vec4(P,1)).xyz*.5+.5;
        if(all(greaterThan(q,vec3(.002)))&&all(lessThan(q,vec3(.998)))){
            float shade=0.;
            for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++)
                shade+=smoothstep(.00035,.0018,q.z-texture(shadows,q.xy+vec2(x,y)*.00165).r);
            c*=mix(vec3(1),vec3(.60,.69,.78),shade/9.);
        }
    }
    outColor=vec4(mix(c,haze,mist),1);''')
    sky=h[h.index('float4 skyPS'):h.index('float hash3')]
    sky=glsl(sky.replace('float4 skyPS(SkyVert i):SV_TARGET','void main()').replace('i.ndc','ndc'))
    sky=sky.replace('return vec4(c,1);','outColor=vec4(c,1);')
    return common+'uniform mat4 lightMatrix; uniform sampler2D shadows;\nin vec3 P,N,T; in vec2 UV; flat in int M;\n'+ground,common+'in vec2 ndc;\n'+sky


ACTOR_VS=VERSION+'''
uniform mat4 clipMatrix,world,bones[40];
in vec3 pos,normal,weights; in vec2 uv; in uvec3 joints;
out vec3 P,N; out vec2 UV; out float bakedLight;
void main(){
 mat4 skin=bones[joints.x]*weights.x+bones[joints.y]*weights.y+bones[joints.z]*weights.z;
 vec4 p=world*skin*vec4(pos,1);
 P=p.xyz; N=mat3(world)*mat3(skin)*normal; UV=uv; bakedLight=normal.x;
 gl_Position=clipMatrix*p;
}
'''
ACTOR_PS=VERSION+'''
uniform sampler2D art; uniform vec3 eye; uniform int surface;
in vec3 P,N; in vec2 UV; in float bakedLight; out vec4 outColor;
void main(){
 vec3 n=normalize(N), v=normalize(eye-P);
 float diffuse=.71+.40*max(0.,dot(n,vec3(-.48,.65,.57)))+.13*max(0.,dot(n,vec3(.66,.16,-.73)));
 if(surface==1) diffuse=.61+.48*bakedLight;
 vec4 a=texture(art,UV);
 vec3 lit=a.rgb*diffuse;
 if(surface==2)lit+=.095*pow(max(0.,dot(n,normalize(v+vec3(-.58,.68,-.44)))),21.);
 if(surface==3 || surface==4){
   vec3 r=reflect(-v,n);
   vec3 env=mix(vec3(.20,.23,.27),vec3(.80,.89,.96),smoothstep(-.18,.06,r.y));
   float glint=.27*pow(max(0.,dot(r,normalize(vec3(-.58,.68,-.44)))),14.);
   if(surface==3) lit=mix(lit,env,.32);
   else lit*=.82+.42*env.g;
   lit+=glint;
 }
 outColor=vec4(mix(lit,vec3(.492,.592,.68),1.-exp(-length(P-eye)*.0012)),1);
}
'''
PARTICLE_VS=VERSION+'''
uniform mat4 clipMatrix;uniform vec3 eye,forward;uniform float seconds,screenHeight,lens;
in vec3 seed,velocity;in float start,radius;
out vec4 shade;
void main(){
 vec3 p;float r=radius;
 if(start<0.){
   p=seed+vec3(.68,-2.9,.27)*seconds;p=mod(p-eye+vec3(42),vec3(84))-vec3(42)+eye;
   shade=vec4(.89,.93,.96,.70*smoothstep(.2,2.,p.y)*(1.-smoothstep(26.,44.,length(p-eye))));
 }else{
   float t=seconds-start;p=seed+t*velocity+vec3(0,-13.*t*t,0);
   shade=vec4(.70,.86,.91,.68*smoothstep(-.65,.4,p.y));
   if(t<0. || t>1.8)shade.a=0.;
 }
 gl_Position=clipMatrix*vec4(p,1);
 gl_PointSize=clamp(r*screenHeight*lens/max(.5,gl_Position.w),1.,13.);
}
'''
PARTICLE_PS=VERSION+'''
in vec4 shade;out vec4 outColor;
void main(){vec2 c=gl_PointCoord*2.-1.;float a=1.-dot(c,c);
 if(a<=0.||shade.a<.01)discard;outColor=vec4(shade.rgb,shade.a*min(1.,a*1.9));}
'''


def matrix_bytes(mat):
    return np.ascontiguousarray(np.swapaxes(mat,-1,-2),dtype='f4').tobytes()


def texture(ctx,pixels):
    h,w,_=pixels.shape
    tex=ctx.texture((w,h),4,np.ascontiguousarray(pixels,dtype='u1').tobytes())
    tex.build_mipmaps();tex.filter=(gl.LINEAR_MIPMAP_LINEAR,gl.LINEAR);tex.anisotropy=4
    return tex


# Piece IDs in the ACVJ preview, in the same order as draw_costume_preview.
# The Deadite reuses the original geometry with a different set of materials.
# 26 and 27 are the hand props. Some costumes already include their own.
OUTFITS = {
    'original':    (0,1,2,3,26,27),
    'medieval':    (2,4,5,6,7,26),
    'deadite':     (0,1,2,3,26,27),
    'ashley':      (6,8,9,10,26,27),
    'crystal':     (2,11,15,18,26),
    'elm':         (2,12,15,18,26),
    'smart':       (14,19,26,27),
    'king':        (2,16,26,27),
    'presidential':(2,17,26,27),
    'latverian':   (2,20,21,26),
    'royal':       (0,1,2,3,22,23,24,25),
}
MATERIALS = (0,1,2,3,4,0,1,5,10,11,12,13,14,2,15,16,17,18,19,20,21,21,22,22,23,24)


def wardrobe_art(wanted):
    # Use the same replacement artwork as the wardrobe when available.
    path=ART/'wardrobe-detail.bin'
    if not path.exists():return {}
    data=memoryview(path.read_bytes())
    magic,count=struct.unpack_from('<4sI',data)
    if magic!=b'WDT1':raise ValueError('Unsupported wardrobe texture bank')
    result={}
    for i in range(count):
        slot,_,_,_,_,side,offset=struct.unpack_from('<7I',data,8+i*28)
        if slot in wanted:
            bgra=np.frombuffer(data,'u1',side*side*4,offset).reshape(side,side,4)
            result[slot]=bgra[:,:,[2,1,0,3]]
    return result


def native_ash(outfit='original'):
    data=memoryview((ART/'ash-preview.bin').read_bytes())
    layout={b'ACVH':(21,20),b'ACVI':(22,22),b'ACVJ':(25,26)}
    if data[:4] not in layout:raise ValueError('Unsupported wardrobe mesh revision')
    materials,groups=layout[data[:4]]
    if groups!=26 and outfit!='original':
        raise ValueError('Rebuild ash-preview.bin with the current wardrobe first')
    selection={}
    for piece in OUTFITS[outfit]:
        if piece>=len(MATERIALS):
            prop=piece-len(MATERIALS)
            selection[groups+prop]=materials+prop
        else:
            selection[piece]=6+piece if outfit=='deadite' else MATERIALS[piece]
    wanted=set(selection.values())
    pictures=wardrobe_art(wanted) if outfit!='original' else {}
    at=4; pieces=[]
    for i in range(materials+2):
        size,=struct.unpack_from('<I',data,at);at+=4
        use=i in wanted and i not in pictures
        if i==11 or i>=materials:
            if use:
                bgra=np.frombuffer(bc1_pixels(data,at,size),'u1').reshape(size,size,4)
                pictures[i]=bgra[:,:,[2,1,0,3]]
            at+=sum((size>>m)**2//2 for m in range(7 if i==11 else 1))
        else:
            if use:
                palette=np.frombuffer(data,'u1',1024,at).reshape(256,4)
                ix=np.frombuffer(data,'u1',size*size,at+1024).reshape(size,size)
                pictures[i]=palette[ix][:,:,[2,1,0,3]]
            at+=1024+size*size
    for i in range(groups+2):
        n,tris=struct.unpack_from('<2I',data,at);at+=8
        vb=data[at:at+40*n];at+=40*n
        ib=data[at:at+6*tris];at+=6*tris
        if i in selection:
            mat=selection[i]
            finish=1 if i>=groups else 3 if mat==19 else 4 if mat in (23,24) else 0
            pieces.append((vb,ib,pictures[mat],finish))
    if len(pieces)!=len(selection):raise ValueError(f'Incomplete costume: {outfit}')
    return pieces


def actor_vertices(rows):
    return b''.join(struct.pack('<8f3B3B2x',*p,*n,*uv,*j,*w) for p,n,uv,j,w in rows)


def jason_model():
    bitmap=np.asarray(atlas().convert('RGBA'))
    verts=[];triangles=[]
    for m in build_mesh(masked=False):
        base=len(verts);triangles.extend(tuple(base+i for i in tri) for tri in m.triangles)
        for raw in m.vertices:
            v=VERTEX.unpack(raw); joints=[JOINT[r] if w else 0 for r,w in zip(v[3:6],v[6:9])]
            verts.append((v[:3],v[9:12],v[12:14],joints,v[6:9]))
    shell,tri,_=broken_faceplate(ART/'jason-mask-shell.obj')
    visor=actor_vertices([(p,n,uv,(0,0,0),(255,0,0)) for p,n,uv in fitted_shell(shell)])
    def draw(v,ix,img,mat):
        return v,np.asarray(ix,dtype='<u2').tobytes(),img,mat
    side=bitmap.shape[0]//2
    eyes=Mesh()
    orbital_liners(eyes,lambda p:single(-57),uv)
    pads=[]
    from jason_animations import BUILD
    for raw in eyes.vertices:
        v=VERTEX.unpack(raw)
        pads.append((np.asarray(v[:3])*BUILD,unit(np.asarray(v[9:12])/BUILD),v[12:14],
                     (JOINT[-57],0,0),(255,0,0)))
    return ([draw(actor_vertices(verts),triangles,bitmap,0)], [draw(visor,tri,bitmap[:side,:side],2)],
            [draw(actor_vertices(pads),eyes.triangles,bitmap,0)])


class Opening:
    def __init__(self,width,height,jason_clips=(305,),shader_filter=None,include_ash=True):
        self.width,self.height=width,height
        ctx=self.ctx=gl.create_standalone_context()
        self.target=ctx.simple_framebuffer((width,height));self.target.use()
        self.dock_target=None
        ground,sky=world_shaders()
        actor=ACTOR_PS
        if shader_filter:
            ground,sky,actor=shader_filter(ground,sky,actor)
        self.ground=ctx.program(vertex_shader=WORLD_VS,fragment_shader=ground)
        self.sky=ctx.program(vertex_shader=SKY_VS,fragment_shader=sky)
        self.sky_mesh=ctx.vertex_array(self.sky,[])
        self.actor=ctx.program(vertex_shader=ACTOR_VS,fragment_shader=actor)
        self.fx=ctx.program(vertex_shader=PARTICLE_VS,fragment_shader=PARTICLE_PS)
        self.load_lake()
        self.ash=Rig(GAME/'ANM/Ash.XBD',(0,1))
        self.jason=Rig(GAME/'ANM/Male/Jason.XBD',jason_clips)
        self.ash_mesh=self.upload(native_ash()) if include_ash else []
        boss,mask,eyes=jason_model()
        self.jason_mesh,self.mask_mesh,self.eye_mesh=self.upload(boss),self.upload(mask),self.upload(eyes)
        self.identity=np.repeat(np.eye(4)[None],40,axis=0)
        self.shadow_tex=ctx.depth_texture((1024,1024))
        self.shadow_tex.compare_func=''
        self.shadow_tex.repeat_x=self.shadow_tex.repeat_y=False
        self.shadow_target=ctx.framebuffer(depth_attachment=self.shadow_tex)
        self.ground['shadows']=4
        rng=np.random.default_rng(1935)
        flakes=[[*(rng.random(3)*84),0,0,0,-1,rng.uniform(.028,.074)] for _ in range(1350)]
        for time,count,speed in ((7.38,65,4),(8.49,220,10),(9.25,70,5)):
            for _ in range(count):
                angle=rng.uniform(0,math.tau);v=rng.uniform(.45,1.)*speed
                x,z=np.cos(angle),np.sin(angle)
                flakes.append([POOL[0]+x*2.1,-.65,POOL[2]+z*2.0,x*v,rng.uniform(4,13),z*v,
                               time+rng.random()*.43,rng.uniform(.035,.12)])
        self.particles=ctx.vertex_array(self.fx,[(ctx.buffer(np.asarray(flakes,'f4')),'3f 3f 1f 1f','seed','velocity','start','radius')])

    def upload(self,pieces):
        ctx=self.ctx
        return [(ctx.vertex_array(self.actor,[(ctx.buffer(v),'3f 3f 2f 3u1 3f1 2x',
                 'pos','normal','uv','joints','weights')],ctx.buffer(ix),index_element_size=2),
                 texture(ctx,img),material) for v,ix,img,material in pieces]

    def equip(self,outfit):
        self.ash_mesh=self.upload(native_ash(outfit))

    def load_lake(self):
        ctx=self.ctx
        data=memoryview((GAME/'Maps/ARCBIN/CrystalLake.scene').read_bytes())
        tag,n,idx,lines,w,h,side=struct.unpack_from('<4s6I',data)
        assert tag==b'CLK4'
        at=28+16*lines
        vb=ctx.buffer(data[at:at+n*40]);at+=n*40
        ib=ctx.buffer(data[at:at+idx*4]);at+=idx*4
        self.environment=ctx.vertex_array(self.ground,[(vb,'3f 3f 2f 1u 4f1','pos','normal','uv','material','tint')],ib,index_element_size=4)
        self.materials=[]
        for width,height in ((w,h),(side,side),(side,side)):
            count=width*height*4
            self.materials.append(texture(ctx,np.frombuffer(data,'u1',count,at).reshape(height,width,4)))
            at+=count
        end=at+256*256*4*17
        assert data[end:end+4]==b'NAV1'
        tile=ctx.texture_array((256,256,17),4,data[at:end])
        tile.build_mipmaps()
        tile.filter=(gl.LINEAR_MIPMAP_LINEAR,gl.LINEAR)
        tile.anisotropy=4
        self.materials.append(tile)
        for i,name in enumerate(('signArt','winter','baked','camp')):
            self.ground[name]=i
        self.sky['winter']=1
        self.sky['camp']=3

    def frame(self,t):
        A,aw=ash_pose(self.ash,t);J,jw,mask=jason_pose(self.jason,t)
        pieces=[(self.ash_mesh,A,aw)]
        if t>7.02:
            pieces.append((self.jason_mesh,J,jw))
        if t>14.15:
            seated=J.copy()
            seated[13][:3,3]-=J[13][:3,2]*(.34*(1-step(t,14.15,14.50)))
            pieces.append((self.eye_mesh,seated,jw))
        pieces.append((self.mask_mesh,self.identity,mask))
        # The two tracking shots look through cutout pines onto bright
        # windows. Resolve four samples per pixel before encoding those shots.
        dock=t<4.28 or 5.2<=t<7.08
        if dock and self.dock_target is None:
            self.dock_target=self.ctx.simple_framebuffer((2*self.width,2*self.height))
        return self.render(t,camera(t,mask[:3,3]),pieces,
                           (*aw[:3,3],1),(*jw[:3,3],float(t>9.1)),
                           surface=self.dock_target if dock else self.target)

    def render(self,t,shot,cast_list,ash_feet,boss_feet,effects=None,surface=None):
        """Share the lake, shadow map, rig skinning and snowfall between movies."""
        ctx=self.ctx
        if surface is None:surface=self.target
        eye,target,fov=shot
        eye=np.asarray(eye)
        f=unit(target-eye);right=unit(np.cross(f,(0,1,0)));up=np.cross(right,f)
        lens=1/math.tan(math.radians(fov)/2);aspect=self.width/self.height
        view=np.eye(4);view[:3,:3]=[right,up,-f];view[:3,3]=-view[:3,:3]@eye
        near,far=.50,1800.
        proj=np.array([[lens/aspect,0,0,0],[0,lens,0,0],[0,0,-(far+near)/(far-near),-2*far*near/(far-near)],[0,0,-1,0]])
        clip=matrix_bytes(proj@view)
        def draw(pieces,pose,world):
            bones=self.identity.copy();bones[:len(pose)]=pose
            self.actor['bones'].write(matrix_bytes(bones));self.actor['world'].write(matrix_bytes(world))
            for mesh,art,kind in pieces:
                self.actor['surface']=kind; art.use(0);mesh.render()
        def cast(matrix):
            self.actor['clipMatrix'].write(matrix);self.actor['eye'].value=eye
            for actor in cast_list:draw(*actor)
        sun=unit(np.array((-.57,.39,-.72)))
        lightX=unit(np.cross(-sun,(0,1,0)));lightY=np.cross(sun,lightX)
        light=np.eye(4);light[:3,:3]=[lightX/42,lightY/42,-sun/58]
        light[:3,3]=-light[:3,:3]@np.array((11,3,35))
        lm=matrix_bytes(light)
        self.shadow_target.use();self.shadow_target.clear(depth=1)
        ctx.disable(gl.BLEND);ctx.enable(gl.DEPTH_TEST)
        cast(lm)
        surface.use();surface.clear(.6,.72,.78,1,depth=1)
        ctx.disable(gl.DEPTH_TEST)
        for i,tex in enumerate(self.materials):tex.use(i)
        for name,val in [('camRight',(*right,aspect/lens)),('camUp',(*up,1/lens)),('camForward',(*f,0))]:
            self.sky[name].value=val
        self.sky_mesh.render(gl.TRIANGLES,vertices=3)
        ctx.enable(gl.DEPTH_TEST)
        self.ground['clipMatrix'].write(clip);self.ground['eyeTime'].value=(*eye,t)
        self.ground['ashFeet'].value=ash_feet
        self.ground['bossFeet'].value=boss_feet
        self.ground['lightMatrix'].write(lm);self.shadow_tex.use(4)
        self.environment.render()
        cast(clip)
        ctx.enable(gl.BLEND|gl.PROGRAM_POINT_SIZE)
        ctx.blend_func=gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA
        self.fx['clipMatrix'].write(clip);self.fx['eye'].value=eye;self.fx['seconds']=t
        self.fx['screenHeight']=float(surface.height);self.fx['lens']=lens
        surface.depth_mask=False;self.particles.render(gl.POINTS);surface.depth_mask=True
        if effects:effects(t,proj@view,eye)
        pixels=surface.read(components=3,alignment=1)
        im=Image.frombytes('RGB',surface.size,pixels)
        if surface.size!=self.target.size:im=im.reduce(2)
        return im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)


def ashley_lines(cues=None):
    # Match disc recordings to the same timed takes used in play.
    from build_ashley_voice import RECORD, decode, disc_takes, fingerprints
    if cues is None:
        cues={'9d1a80d807cccffef5ee3a9a':'ash-mask.wav',
              'a2e7d00e7d8554bc35c70926':'ash-surfacing.wav'}
    path=ART/'ashley-voice.akv'
    with path.open('rb') as f:
        magic,count,_=struct.unpack('<4sII',f.read(12))
    if magic!=b'AKV1':raise ValueError('Unsupported Ashley voice bank')
    bank=np.memmap(path,mode='r',dtype=RECORD,offset=12,shape=(count,))
    lines={}
    for digest,raw,hz in disc_takes():
        if digest not in cues:continue
        keys=fingerprints(np.frombuffer(raw,'u1').reshape(-1,36))
        mid=len(keys)//2
        for i in np.flatnonzero(bank['source']==keys[mid])-mid:
            if i>=0 and np.array_equal(bank['source'][i:i+len(keys)],keys):
                lines[cues[digest]]=(decode(bank['audio'][i:i+len(keys)]),hz)
                break
    if len(lines)!=len(cues):raise ValueError('Missing Ashley lake cues')
    return lines


def deadite_line(line,rate):
    # VoiceHistory::doubleVoice in ash_voice.cpp runs in the 48 kHz mixer.
    samples=np.arange(len(line))
    phase=(samples*(48000/rate)*.26/1728)%1.
    def tap(p):
        return np.interp(samples-(24+1728*p)*rate/48000,samples,line,left=0.)
    weight=1.-abs(2.*phase-1.)
    low=weight*tap(phase)+(1.-weight)*tap((phase+.5)%1.)
    return .55*line+.49*(1.6*low)/(1.+.8*abs(low))


def soundtrack(path,outfit="original"):
    rate=44100;n=rate*DURATION
    rng=np.random.default_rng(1980)
    stereo=np.zeros((n,2))
    def noise(size,window):
        return np.convolve(rng.normal(0,1,size),np.ones(window)/math.sqrt(window),'same')
    tt=np.arange(n)/rate
    wind=noise(n,150)*(.014+.007*np.sin(tt*.73))+noise(n,16)*.006
    stereo[:]=wind[:,None]*[.92,1.]
    def sound(start,duration,kind,amp,pan=0.):
        count=int(duration*rate);t=np.arange(count)/rate
        if kind=='step':
            s=noise(count,5)*np.exp(-t*15)*.65+noise(count,55)*np.exp(-t*25)+.65*np.sin(410*t)*np.exp(-t*22)
        elif kind=='water':
            s=noise(count,11)*np.exp(-t*2.9)*.69+noise(count,90)*np.exp(-t*5)*.76
        else:
            s=noise(count,44)*np.exp(-t*22)+noise(count,4)*np.exp(-t*37)*.5
        s*=amp*np.minimum(t/.012,1.)*np.minimum((duration-t)/.08,1.)
        k=int(start*rate);stereo[k:k+count]+=s[:,None]*[math.sqrt((1-pan)/2),math.sqrt((1+pan)/2)]
    def recorded(start,name,gain,pan=0.,speed=1.):
        with wave.open(str(PROJECT/'media/crystal-lake'/name),'rb') as source:
            assert source.getnchannels()==1 and source.getsampwidth()==2
            data=np.frombuffer(source.readframes(source.getnframes()),'<i2').astype(float)/32768
            samples=np.interp(np.arange(0,len(data)-1,speed*source.getframerate()/rate),np.arange(len(data)),data)
        k=round(start*rate)
        stereo[k:k+len(samples)]+=samples[:,None]*gain*np.sqrt(np.array((1-pan,1+pan))*.5)
    for i,(start,side,_,z,_) in enumerate(CONTACTS):
        if start>=0:
            surface='wood' if z<DECK_END else 'ice'
            recorded(start,f'{surface}-step-{i%3+1}.wav',.23 if surface=='wood' else .20,-side*.12)
    for start,speed,vol in ((6.94,1.08,.23),(7.52,.91,.29),(8.46,1.20,.39)):
        recorded(start,'ice-crack.wav',vol,.30,speed)
    # The mask insert starts at 4.28. Mix before the dialogue ducking
    # below so every costume's reaction stays in the foreground.
    recorded(4.28,'lake-whisper.wav',.46)
    sound(7.46,1.30,'water',.15,.32);sound(8.50,1.95,'water',.36,.26)
    sound(9.50,.5,'step',.33,.15);recorded(9.55,'ice-crack.wav',.24,.20,.84)
    sound(12.09,.30,'scrape',.15);sound(14.46,.28,'scrape',.12)
    alt=ashley_lines() if outfit=='ashley' else {}
    for start,clip in ((3.87,'ash-mask.wav'),(8.79,'ash-surfacing.wav')):
        if clip in alt:
            samples,hz=alt[clip]
        else:
            with wave.open(str(PROJECT/'media/crystal-lake'/clip),'rb') as voice:
                if voice.getsampwidth()!=2: raise ValueError('Expected PCM16 dialogue')
                samples=np.frombuffer(voice.readframes(voice.getnframes()),'<i2').astype(float)
                samples=samples.reshape(-1,voice.getnchannels()).mean(axis=1)/32768
                hz=voice.getframerate()
        line=np.interp(np.arange(round(len(samples)*rate/hz))*hz/rate,np.arange(len(samples)),samples)
        if outfit=='deadite':line=deadite_line(line,rate)
        start_sample=round(start*rate)
        fade=int(rate*.012)
        line[:fade]*=np.linspace(0,1,fade)
        line[-fade:]*=np.linspace(1,0,fade)
        duck=np.minimum(np.clip((tt-start+.11)/.11,0,1),
                        np.clip((start+len(line)/rate+.16-tt)/.16,0,1))
        stereo*=1-.58*duck[:,None]
        stereo[start_sample:start_sample+len(line)]+=line[:,None]*(.74/max(np.max(np.abs(line)),.01))
    stereo*=np.minimum(1,tt/.18)[:,None]*np.minimum(1,(DURATION-tt)/.4)[:,None]
    with wave.open(str(path),'wb') as wav:
        wav.setparams((2,2,rate,0,'NONE',''))
        wav.writeframes(np.int16(np.clip(stereo,-.98,.98)*32767).tobytes())


def render_opening(opening,outfit,output):
    with tempfile.TemporaryDirectory() as temp:
        folder=Path(temp);wav=folder/'foley.wav';movie=folder/'opening.wmv'
        soundtrack(wav,outfit)
        cmd=[imageio_ffmpeg.get_ffmpeg_exe(),'-hide_banner','-loglevel','error','-y',
             '-f','rawvideo','-pix_fmt','rgb24','-s',f'{opening.width}x{opening.height}','-r',str(FPS),'-i','-','-i',str(wav),
             '-c:v','wmv2','-q:v','3' if outfit=='original' else '5','-pix_fmt','yuv420p','-c:a','wmav2','-b:a','160k','-f','asf',str(movie)]
        with subprocess.Popen(cmd,stdin=subprocess.PIPE) as encoder:
            for f in range(DURATION*FPS):encoder.stdin.write(opening.frame(f/FPS).tobytes())
            encoder.stdin.close()
            if encoder.wait():raise RuntimeError('Could not encode the opening')
        install(output,movie.read_bytes())
    print(output,DURATION*FPS,'frames',flush=True)


def main():
    args=argparse.ArgumentParser()
    args.add_argument('--proof',type=Path,help='inspect one outfit in a contact sheet')
    args.add_argument('--output',type=Path,help='override destination for a single movie')
    variants=args.add_mutually_exclusive_group()
    variants.add_argument('--outfit',choices=OUTFITS,default='original')
    variants.add_argument('--wardrobe-dir',type=Path,help='build all alternate openings in this folder')
    opt=args.parse_args()
    if opt.wardrobe_dir and (opt.proof or opt.output):
        args.error('--wardrobe-dir writes a full set of movies')
    w,h=(576,324) if opt.proof else (1280,720)
    opening=Opening(w,h,include_ash=False)
    if opt.wardrobe_dir:
        opt.wardrobe_dir.mkdir(parents=True,exist_ok=True)
        for outfit in OUTFITS:
            if outfit=='original':continue
            opening.equip(outfit)
            render_opening(opening,outfit,opt.wardrobe_dir/f'opening-{outfit}.wmv')
        return
    opening.equip(opt.outfit)
    if opt.proof:
        times=[.15,2.85,4.3,6.48,7.94,8.82,9.61,11.97,12.85,14.19,15.16,16.32]
        sheet=Image.new('RGB',(w*3,h*4))
        for i,t in enumerate(times):sheet.paste(opening.frame(t),(i%3*w,i//3*h))
        sheet.save(opt.proof)
        return
    default='CrystalLakeOpening.wmv' if opt.outfit=='original' else f'crystal-lake/opening-{opt.outfit}.wmv'
    render_opening(opening,opt.outfit,opt.output or PROJECT/'media'/default)


if __name__=='__main__':main()
