"""Render the optional Lightning revival on the same set as the Lake opening.

Run with the opening's Python environment. No movie playback dependencies
beyond the normal in-game presenter are needed on a player's machine.
"""
import argparse
import math
import subprocess
import tempfile
import wave
from pathlib import Path

import imageio_ffmpeg
import moderngl as gl
import numpy as np
from PIL import Image

from build_crystal_lake_opening import (Opening, PROJECT, FPS, VERSION, SKY_VS,
                                       ashley_lines, deadite_line, install, matrix_bytes)
from crystal_lake_stage import JASON_YAW, MASK_SCALE, face_socket, point, rotate, step, transform

RESULT_IN = .56
HOLD = 2.40  # Additional time for the quip, then let the apparent win sink in.
RESULT_DURATION = 1.17 + HOLD
EXTRA = .80 + HOLD
LENGTH = 5.00 + EXTRA  # Let the reaction finish before handing control back.
FRAMES = round(LENGTH * FPS)
FIRST, SECOND = 1.05, 1.88
VICTORY_AT = RESULT_IN + .22
REACTION_AT = EXTRA + 2.96  # His mask comes fully upright after the second strike.
HIT = np.array((0., 3.12, -4.35))


def lightning_shaders(ground, sky, actor):
    """Darken the overcast lake, then light the ice and Jason from the bolt."""
    def shade(source, expression):
        return source.replace('void main()', 'void scene()') + '''
uniform float flash;
uniform vec3 impact;
uniform float fallen;
uniform vec2 direction;
void main(){
    scene();
    vec3 base = outColor.rgb;
    vec3 cold = vec3(.42,.77,1.);
    ''' + expression + '''
}'''
    return (shade(ground, '''
    vec3 d = P-impact;
    vec2 axis=direction;
    vec2 h=d.xz-axis*3.3;
    vec2 s=vec2(dot(h,vec2(-axis.y,axis.x)),dot(h,axis));
    float foot=length(s*vec2(.41,.131));
    float shadow=(1.-smoothstep(.16,1.08,foot))*(1.-smoothstep(.10,.65,abs(P.y)));
    base*=1.-.65*shadow*fallen;
    float pool = 1./(1.+dot(d,d)*.027);
    outColor.rgb = base * vec3(.44,.56,.69) + cold * flash * (.085 + 1.25*pool) * (.22+base);
    '''),
            shade(sky, '''
    outColor.rgb = base * vec3(.39,.51,.63) + cold * flash * .22;
    '''),
            shade(actor, '''
    vec3 d = impact-P;
    float rim = pow(1.-abs(dot(normalize(N),normalize(eye-P))),3.);
    float spot = (.52 + max(0.,dot(normalize(N),normalize(d))))/(1.+.055*dot(d,d));
    outColor.rgb = base*vec3(.84,.90,.98)+cold*.095*rim
                  +cold*flash*((.38+base)*spot+.37*rim);
    '''))


ARC_VS = VERSION + '''
uniform mat4 clipMatrix;
in vec3 pos;
in vec2 uv;
out vec2 spark;
void main(){ gl_Position=clipMatrix*vec4(pos,1.); spark=uv; }
'''
ARC_PS = VERSION + '''
in vec2 spark;
out vec4 outColor;
void main(){
    float r=spark.x*spark.x;
    vec3 halo=vec3(.13,.4,1.)*(.23*exp(-r*3.)+.59*exp(-r*27.));
    vec3 core=vec3(1.,1.,1.)*1.95*exp(-r*235.);
    outColor=vec4((core+halo)*spark.y,1.);
}
'''


def pose_frame(t):
    # A hard fall, two distinct discharges, then the unnaturally quick
    # waist pivot. Hold him upright before he gathers his legs to stand.
    if t < .5:
        return 15*t/.5
    if t < 2.52:
        return 15 + 8*step(t,.5,1.02)
    if t < 2.97:
        return 23 + 13*step(t,2.52,2.97)
    if t < 3.53:
        return 36 + 1.4*step(t,2.97,3.53)
    return 37.4 + 31.6*step(t,3.53,4.79)



# Real Crystal Lake results footage. Keep the animated smoke, title and
# victory text intact until the first discharge interrupts the menu.
RESULT_PS = VERSION + '''
in vec2 ndc;
uniform sampler2D result;
uniform sampler2D following;
uniform float fraction;
uniform float age;
uniform float tear;
out vec4 outColor;
vec3 plate(vec2 p){return mix(texture(result,p).rgb,texture(following,p).rgb,fraction);}
float hash1(float x){return fract(sin(x*12.458)*4375.335);}
float noise1(float x){return mix(hash1(floor(x)),hash1(floor(x)+1.),fract(x))-.5;}
void main(){
    vec2 p = vec2(ndc.x,-ndc.y)*.5+.5;
    float spike = smoothstep(.925,1.08,tear);
    float k = floor(tear*15.);
    float wave = noise1(5.*p.y+k)+.51*noise1(12.*p.y-k)+.21*noise1(46.*p.y+k);
    vec2 q=p+vec2(wave*.044*spike,0.);
    vec3 c=plate(q);
    // Fill just the retry controls with adjacent drifting smoke. Sampling
    // on the same scanline keeps the wisps travelling at their natural pace.
    float x = abs(q.x-.5);
    float retry = smoothstep(.421,.445,q.y)*(1.-smoothstep(.493,.528,q.y))
                * (1.-smoothstep(.047,.096,x));
    float options = smoothstep(.532,.565,q.y)*(1.-smoothstep(.683,.738,q.y))
                  * (1.-smoothstep(.038,.089,x));
    vec3 fog = mix(plate(q-vec2(.15,0.)),plate(q+vec2(.15,0.)),smoothstep(.44,.56,q.x));
    c = mix(c,fog,retry+options);
    // Hide the lower-right button legend without losing the bottom cloud bank.
    c = mix(c,plate(vec2(1.-q.x,q.y)),smoothstep(.65,.73,q.x)*smoothstep(.878,.916,q.y));
    float a = abs(q.x-.50-.20*wave);
    c+=spike*(.14+exp(-a*40.)*.90+exp(-a*580.)*2.)*vec3(.45,.75,1.);
    outColor=vec4(c,smoothstep(0.,.145,age)*(1.-smoothstep(1.058,1.17,tear)));
}
'''


class FalseFinish:
    def __init__(self,ctx,src):
        # Play a continuous take slightly faster than real time. Reject the
        # old short clip rather than slowing its smoke to a near standstill.
        count,_ = imageio_ffmpeg.count_frames_and_secs(str(src))
        self.last = count-1
        self.reader = imageio_ffmpeg.read_frames(str(src),pix_fmt='rgb24')
        info = next(self.reader)
        if self.last < RESULT_DURATION*info['fps']:
            self.reader.close()
            raise ValueError('Crystal Lake results footage is shorter than the hold')
        self.screen = ctx.texture(info['size'],3)
        self.following = ctx.texture(info['size'],3,next(self.reader))
        self.index = -1
        self.shader = ctx.program(vertex_shader=SKY_VS,fragment_shader=RESULT_PS)
        self.shader['following'].value = 1
        self.vao = ctx.vertex_array(self.shader,[])
        self.ctx = ctx

    def draw(self,t):
        age = t-RESULT_IN
        if not 0. <= age <= RESULT_DURATION:
            return
        pos = self.last * age / RESULT_DURATION
        while self.index < min(int(pos),self.last-1):
            self.screen, self.following = self.following, self.screen
            self.following.write(next(self.reader))
            self.index += 1
        self.shader['age'].value = age
        self.shader['tear'].value = age-HOLD
        self.shader['fraction'].value = pos-self.index
        self.screen.use(0)
        self.following.use(1)
        self.ctx.blend_func = gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA
        self.ctx.disable(gl.DEPTH_TEST)
        self.vao.render(gl.TRIANGLES,vertices=3)
        self.ctx.enable(gl.DEPTH_TEST)


class Revival(Opening):
    def __init__(self, w, h, result_plate):
        super().__init__(w, h, jason_clips=(310,), shader_filter=lightning_shaders, include_ash=False)
        self.world = transform(rotate((0,1,0), JASON_YAW), (10.,0.,34.))
        self.ground['direction'].value = self.world[[0,2],2]
        self.finish = FalseFinish(self.ctx,result_plate)
        self.arcs = self.ctx.program(vertex_shader=ARC_VS, fragment_shader=ARC_PS)
        self.stream = self.ctx.buffer(reserve=1024*1024, dynamic=True)
        self.bolts = self.ctx.vertex_array(self.arcs, [(self.stream,'3f 2f','pos','uv')])

    def frame(self,seconds):
        # Hold the fallen pose while the apparent results take over.
        t = max(.54, seconds-EXTRA) if seconds >= .54 else seconds
        pose = self.jason.pose(310, pose_frame(t))
        pose[:,1,3] += 7.5
        self.jason.turn(pose,13,rotate((0,1,0),-.44*step(t,2.89,3.55)) @ rotate((1,0,0),.19*step(t,2.99,3.55)+.12*step(t,4.1,4.6)))
        mask = self.world @ face_socket(pose)
        mask[:3,:3] = mask[:3,:3] @ MASK_SCALE
        pieces = [(self.jason_mesh,pose,self.world), (self.eye_mesh,pose,self.world),
                  (self.mask_mesh,self.identity,mask)]
        head = point(pose[13], self.jason.pivots[13])
        if t < 2.54:
            # Keep the full body in profile with room above it for the fork.
            fall = step(t,0,.51)
            eye = (-21.+t*1.8, 5.5+1.3*fall, 2.4+t*1.4)
            focus = (0.,6.65-3.6*fall,-.2-1.15*fall)
            fov = 42.-4.*fall
        else:
            # Low reverse three-quarter, camera cranes up with the mask.
            up = step(t,3.52,4.77)
            eye = (-7.+2.6*up, 3.5+4.9*up, 7.95+3.45*up)
            focus = head + np.array((0.,-.48-.41*up,1.6*(1.-up)))
            fov = 39.-5.*step(t,2.55,3.42)+3.*up
        shot = point(self.world, eye), point(self.world,focus), fov
        flash = sum(power * math.exp(-max(0,t-when)*8.) * step(t,when-.08,when)
                    for when,power in ((FIRST,.62),(SECOND,1.26)))
        for shader in (self.ground, self.sky, self.actor):
            shader['flash'].value = flash
            if 'impact' in shader:
                shader['impact'].value = point(self.world,HIT)
        self.ground['fallen'].value = step(t,.22,.50)*(1.-step(t,2.58,4.12))
        return self.render(seconds,shot,pieces,(0.,0.,0.,0.),(*self.world[:3,3],1.),self.effects)

    def effects(self,seconds,clip,eye):
        self.finish.draw(seconds)
        t = seconds-EXTRA
        if not FIRST-.07 < t < SECOND+1.05:
            return
        segments = []
        rng = np.random.default_rng(401+round(t*FPS)//2)

        def bend(a,b,width,power,depth,jitter):
            # Endpoints stay attached while the stepped leader re-forms.
            if depth == 0:
                segments.append((a,b,width,power))
                return
            mid = (a+b)*.5 + rng.normal(0,jitter,3)*[1.,.6,1.]
            bend(a,mid,width,power,depth-1,jitter*.56)
            bend(mid,b,width,power,depth-1,jitter*.56)

        for i,start in enumerate((FIRST,SECOND)):
            age = t-start
            if age < -.055:
                continue
            size = .56 if i==0 else 1.
            if age < .25:
                power = math.exp(-max(0.,age-.05)*12.)
                for j in range(3):
                    top = np.array((3.-j*2.,21.,-7.+j*4.))
                    end = HIT if i or j<2 else np.array((0.,2.24,2.5))
                    bend(top,end,(.98 if not j else .34)*size,power,6,1.75)
                    fork = top*.22 + end*.78
                    bend(fork,HIT+np.array((-1.,-.9,3.5+j*2)),.29*size,power,5,.85)
            if age < .55:
                power = 1.-step(age,.21,.55)
                for j in range(10):
                    a = HIT + rng.uniform([-1.,0.,-.9],[.6,.4,.9])
                    b = rng.uniform([-3.,.25,-8.],[2.,2.1,6.])
                    bend(a,b,.20+size*.15,power,5,.67)
            # The shower is seeded per strike, never per frame. Each ember
            # follows a ballistic path until it hits the ice or burns out.
            seed = np.random.default_rng(791+i)
            for start_at,life,vx,vy,vz in seed.uniform(
                    [0.,.24,-9.,1.,-10.],[.21,.86,9.,15.,10.],(90+i*64,5)):
                u = age-start_at
                if not 0 < u < life:
                    continue
                v = np.array((vx,vy,vz))
                p = HIT + v*u - np.array((0.,19.*u*u,0.))
                if p[1] > .1:
                    segments.append((p,p-(v-[0.,38.*u,0.])*.019,.145,1.4*(1.-u/life)))
        if not segments:
            return
        # Build camera-facing ribbons in local coordinates, depth tested
        # against the actual mask, clothing and lake.
        a,b,w,intensity = (np.array(k) for k in zip(*segments))
        origin = point(np.linalg.inv(self.world),eye)
        tangent = b-a
        side = np.cross(tangent,origin-a)
        side *= (w/np.maximum(.00001,np.linalg.norm(side,axis=1)))[:,None]
        pad = tangent*(np.minimum(.052,.23*w)/np.maximum(.00001,np.linalg.norm(tangent,axis=1)))[:,None]
        a -= pad
        b += pad
        verts = np.empty((len(a),6,5),dtype='f4')
        verts[:,:,:3] = np.stack((a-side,a+side,b-side,b-side,a+side,b+side),axis=1)
        verts[:,:,3] = [-1,1,-1,-1,1,1]
        verts[:,:,4] = intensity[:,None]
        self.arcs['clipMatrix'].write(matrix_bytes(clip@self.world))
        self.ctx.blend_func = gl.ONE,gl.ONE
        self.target.depth_mask = False
        self.stream.write(verts)
        self.bolts.render(gl.TRIANGLES,vertices=len(a)*6)
        self.target.depth_mask = True


VOICE_RATE = 24000
TAKES = {
    '0836508d714033903ed231a0': 'victory',  # Rest in pieces, dirtbag.
    '80d46b56a6cca73965496ea3': 'reaction', # Oh, that's just beautiful!
    'e7bc9d6b01785e9cd264b676': 'final',    # Bye-bye, Mr. Nasty Face.
}


def recordings(voice):
    from build_ashley_voice import decode, disc_takes
    if voice == 'ashley':
        clips = ashley_lines(TAKES)
    else:
        clips = {TAKES[key]: (decode(np.frombuffer(raw,'u1').reshape(-1,36)),hz)
                 for key,raw,hz in disc_takes() if key in TAKES}
    lines = {}
    for name in TAKES.values():
        x,hz = clips[name]
        if hz != VOICE_RATE:
            raise ValueError(f'Unexpected sample rate for {name}: {hz}')
        if voice == 'deadite':
            x = deadite_line(x,hz)
        fade = np.linspace(0,1,round(.006*hz))
        x = x.copy()
        x[:len(fade)] *= fade
        x[-len(fade):] *= fade[::-1]
        lines[name] = x * (.93/max(np.max(np.abs(x)),.01))
    return lines


def victory_wav(path, line):
    # Let the last gunshot or blade hit clear before the actor speaks.
    with wave.open(str(path),'wb') as out:
        out.setparams((1,2,VOICE_RATE,0,'NONE',''))
        out.writeframes(bytes(2*round(VICTORY_AT*VOICE_RATE)))
        out.writeframes((line*32767).astype('<i2').tobytes())


def soundtrack(path, lines):
    """Sync ice contact, a cut-off cadence, two thunderclaps and his rise."""
    rate = 44100
    rng = np.random.default_rng(1313)
    samples = round(FRAMES * rate/FPS)
    t = np.arange(samples)/rate
    stereo = np.zeros((samples,2))
    def noise(n, width):
        return np.convolve(rng.normal(size=n),np.ones(width)/math.sqrt(width),'same')
    def add(at, wavelet, pan=0.):
        i = round(rate*at)
        x = wavelet[:samples-i]
        stereo[i:i+len(x)] += x[:,None] * np.array((1.-pan,1.+pan))
    def local(seconds):
        return np.arange(round(seconds*rate))/rate
    def sound(name, at, gain):
        with wave.open(str(PROJECT/'media/crystal-lake'/name),'rb') as src:
            assert src.getsampwidth()==2
            data=np.frombuffer(src.readframes(src.getnframes()),'<i2').reshape(-1,src.getnchannels())
            sig=data.mean(axis=1)/32768.
            x=local(len(sig)/src.getframerate())
            add(at,gain*np.interp(x*src.getframerate(),np.arange(len(sig)),sig))

    for ch in range(2):
        stereo[:,ch] += .017*noise(samples,132)+.004*noise(samples,26)
    x=local(.74)
    add(.05,noise(len(x),43)*.047*np.sin(np.pi*x/.74)**2)
    sound('ice-crack.wav',.405,.84)
    add(.454,.31*np.sin(2*np.pi*(44*x+3*(1.-np.exp(-x*34))))*np.exp(-x*10))
    # A minor chord cut off in mid-ring as the bolt fractures the result.
    x=local(1.02+HOLD)
    for i,f in enumerate((73.42,110.,146.8,174.6,293.6)):
        add(.58+i*.045,(.085-.009*i)*np.sin(2*np.pi*f*x)*(1.-np.exp(-x*18))*np.exp(-.70*x)
            *np.clip((1.+HOLD-x)*10,0,1),.15*math.sin(i))
    for at, power in ((1.526+HOLD,.36),(FIRST+EXTRA,.72),(SECOND+EXTRA,1.)):
        x=local(2.52)
        crack = noise(len(x),3)*.33*np.exp(-x*32)+noise(len(x),23)*.225*np.exp(-x*8.)
        rumble = noise(len(x),365)*.15+noise(len(x),694)*.095
        boom = .265*np.sin(2*np.pi*(37*x+4*(1.-np.exp(-x*19))))*np.exp(-x*5.4)
        roll = (1.-np.exp(-22*x))*np.exp(-x*1.75)*rumble
        add(at,power*(crack+boom+roll),-.11)
        add(at+.092,power*(.26*crack+.63*roll),.48)
        add(at+.205,power*(.13*crack+.27*roll),-.64)
        for _ in range(28):
            x=local(.047)
            snap=noise(len(x),2)*.105*np.exp(-x*115)
            add(at+rng.uniform(0.,.58),snap*power,rng.uniform(-.72,.72))
    x=local(2.34)
    add(3.32+HOLD,(np.sin(2*np.pi*53.8*x)+np.sin(2*np.pi*55*x)+.52*np.sin(2*np.pi*83*x))
        *.058*np.sin(x*np.pi/2.34)**.45)
    for at in (3.39,4.52,5.01):
        x=local(.39)
        add(at+HOLD,.048*noise(len(x),23)*np.sin(np.pi*x/.39)**2)
    # The first sit-up in pose_frame. The movie envelope ducks the cue
    # under Ash's reaction and fades the echoes before control returns.
    sound('lake-whisper.wav',2.52+EXTRA,.32)
    sound('ice-step-2.wav',4.65+HOLD,.65)
    sound('ice-step-1.wav',5.09+HOLD,.84)
    # Both cues live on the movie clock. Skipping cannot leave a delayed line
    # running in the fight, and ordinary knockdowns never play this track.
    for start, name, deadline in ((VICTORY_AT,'victory',1.48+HOLD),
                                  (REACTION_AT,'reaction',LENGTH-.18)):
        src = lines[name]
        end = start + len(src)/VOICE_RATE
        if end > deadline:
            raise ValueError(f'{name} would run past its shot')
        line = np.interp(local(end-start)*VOICE_RATE,np.arange(len(src)),src)
        duck = np.clip(np.minimum((t-start+.1)/.1,(end+.15-t)/.15),0,1)
        stereo *= 1.-.56*duck[:,None]
        add(start,line*.82)
    stereo = np.tanh(stereo*1.35)*np.minimum(1.,np.minimum(t*30,(t[-1]-t)*6))[:,None]
    with wave.open(str(path),'wb') as out:
        out.setparams((2,2,rate,0,'NONE','not compressed'))
        out.writeframes((stereo*30100).astype('<i2').tobytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,default=PROJECT/'media/CrystalLakeRevival.wmv')
    parser.add_argument('--result-plate',type=Path,default=PROJECT/'media/crystal-lake/arena-result.mp4')
    parser.add_argument('--preview',type=Path,help='Also write a portable H.264 preview')
    opt=parser.parse_args()
    w,h=1920,1080
    scene=Revival(w,h,opt.result_plate)
    assets=opt.output.parent/'crystal-lake'
    assets.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        wav=Path(tmp)/'revival.wav'
        movie=Path(tmp)/'revival.wmv'
        ash=recordings('ash')
        soundtrack(wav,ash)
        cmd=[imageio_ffmpeg.get_ffmpeg_exe(),'-loglevel','error','-y',
             '-f','rawvideo','-pix_fmt','rgb24','-s',f'{w}x{h}','-r',str(FPS),'-i','-','-i',str(wav),
             '-c:v','wmv2','-q:v','3','-pix_fmt','yuv420p','-c:a','wmav2','-b:a','160k','-f','asf',str(movie)]
        if opt.preview:
            cmd+=['-c:v','libx264','-preset','fast','-crf','16','-pix_fmt','yuv420p',
                  '-c:a','aac','-b:a','192k','-movflags','+faststart',str(opt.preview)]
        try:
            with subprocess.Popen(cmd,stdin=subprocess.PIPE) as encoder:
                for frame in range(FRAMES):
                    encoder.stdin.write(scene.frame(frame/FPS).tobytes())
                encoder.stdin.close()
                if encoder.wait():
                    raise RuntimeError('Could not encode revival')
        finally:
            scene.finish.reader.close()
        # The wardrobe variants share every video frame. Replace just the
        # soundtrack so a different voice never shifts the lightning cut.
        for voice in ('ash','ashley','deadite'):
            lines=ash if voice=='ash' else recordings(voice)
            for cue in ('victory','final'):
                victory_wav(wav,lines[cue])
                install(assets/f'{cue}-{voice}.wav',wav.read_bytes())
            if voice=='ash':
                continue
            soundtrack(wav,lines)
            alt=Path(tmp)/f'revival-{voice}.wmv'
            # Cancel the first mux's 2048-sample WMA delay (ASF clocks in ms)
            # before the new audio encoder adds its own.
            subprocess.run([imageio_ffmpeg.get_ffmpeg_exe(),'-loglevel','error','-y','-itsoffset','-0.046',
                            '-i',str(movie),'-i',str(wav),'-map','0:v:0','-map','1:a:0',
                            '-c:v','copy','-c:a','wmav2','-b:a','160k','-f','asf',str(alt)],check=True)
            install(assets/alt.name,alt.read_bytes())
        install(opt.output,movie.read_bytes())
    print(opt.output,FRAMES,'frames')


if __name__=='__main__':
    main()
