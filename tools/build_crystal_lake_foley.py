"""Cut the lake's ice and timber footsteps from the shipped Xbox effects banks."""
from pathlib import Path
import struct
import wave
import numpy as np
from build_ashley_voice import decode, event_hash

ROOT=Path(__file__).resolve().parents[1]
RATE=24000


def bank_takes(level, names):
    folder=ROOT/'game/Audio'/level
    events=(folder/'La.ebf').read_bytes()
    headers=(folder/'La_XB.sbh').read_bytes()
    audio=(folder/'La_XB.sbk').read_bytes()
    wanted={event_hash(name):name for name in names}
    count,=struct.unpack_from('<I',events,28)
    offset=44+156*count
    result={}
    for i in range(count):
        row=44+156*i
        event,=struct.unpack_from('<I',events,row+132)
        number=events[row+151]
        if event in wanted:
            samples=[]
            for k in range(number):
                take,=struct.unpack_from('<I',events,offset+36*k+4)
                desc=struct.unpack_from('<23I',headers,16+92*take)
                if desc[5]!=0x10069 or desc[8]&0xffff!=36:
                    raise ValueError(f'Expected mono Xbox ADPCM in {level}, take {take}')
                raw=np.frombuffer(audio,'u1',desc[11],desc[10]).reshape(-1,36)
                decoded=decode(raw)
                samples.append(np.interp(np.arange(0,len(decoded)-1,desc[6]/RATE),np.arange(len(decoded)),decoded))
            result[wanted[event]]=samples
        offset+=36*number
    if set(result)!=set(names):raise ValueError(f'Missing takes in {folder}')
    return result


def cut(raw, length, speed=1., decay=0.):
    # Start at boot contact. Exclude the long ring and scattering fragments
    # of the original breakage recording so only a brittle attack remains.
    raw=raw-np.mean(raw)
    active=np.flatnonzero(abs(raw)>.038*abs(raw).max())
    start=max(0,active[0]-32)
    t=np.arange(round(RATE*length))/RATE
    y=np.interp(start+t*RATE*speed,np.arange(len(raw)),raw,right=0.)
    y*=np.minimum(1.,t/.0025)*np.clip((length-t)/.035,0,1)*np.exp(-decay*t)
    return y/max(.001,np.max(abs(y)))


def build():
    effects=bank_takes('Level3',('ASH_WALK_WOOD','ASH_WALK_MARBLE','DISTANT_BREAKAGES','VORTEX_RUMBLE'))
    dirt=bank_takes('Level1',('ASH_WALK_DIRT',))['ASH_WALK_DIRT']
    folder=ROOT/'media/crystal-lake'
    def write(name,x):
        with wave.open(str(folder/name),'wb') as w:
            w.setparams((1,2,RATE,0,'NONE',''))
            w.writeframes(np.rint(x/np.max(abs(x))*23100).astype('<i2').tobytes())
        print(name)
    for i in range(3):
        wood=cut(effects['ASH_WALK_WOOD'][i],.20, .95, 2.0)
        boot=cut(effects['ASH_WALK_MARBLE'][i],.20,.91,3.)
        grind=cut(dirt[i],.20,1.12,8.)
        frost=cut(effects['DISTANT_BREAKAGES'][i],.20,.62+i*.045,20.)
        frost-=np.convolve(frost,np.ones(14)/14,'same')
        frost=np.pad(frost[:-210],(210,0))
        ice=.68*boot+.31*grind+.39*frost
        for surface,x in (('ice',ice),('wood',wood)):
            write(f'{surface}-step-{i+1}.wav',x)
    snap=cut(effects['DISTANT_BREAKAGES'][2],.80,.45,10.)
    strain=cut(effects['VORTEX_RUMBLE'][0],.80,.66,2.8)
    low=np.convolve(strain,np.ones(68)/68,'same')
    write('ice-crack.wav',.62*snap+.90*np.pad(low[:-840],(840,0)))


if __name__=='__main__':
    build()

