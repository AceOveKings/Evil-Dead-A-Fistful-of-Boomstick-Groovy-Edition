"""Render After Midnight, an original looping launcher cue. Runs at packaging only."""
from pathlib import Path
import sys
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from build_ashley_voice import encode

RATE = 24000
BEAT = 60/72
LENGTH = 96 * BEAT
N = int(RATE*LENGTH)
TAU = 2*np.pi


def render():
    rng = np.random.default_rng(915)
    stereo = np.zeros((N, 2))
    def mix(beat, voice, pan=0):
        start = round(beat*RATE*BEAT) % N
        first = min(len(voice), N-start)
        s = voice[:, None]*np.sqrt([1-pan, 1+pan])
        stereo[start:start+first] += s[:first]
        stereo[:len(s)-first] += s[first:]

    def time(seconds):
        return np.arange(int(seconds*RATE))/RATE

    def fade(x):
        return .5-.5*np.cos(np.pi*np.clip(x, 0, 1))

    def hz(key):
        return 440*2**((key-69)/12)

    def piano(beat, key, velocity, pan):
        # Detuned unisons, inharmonic upper strings and the thud of the felt.
        t = time(5.4)
        y = np.zeros_like(t)
        for order, strength in enumerate([1,.47,.25,.11,.13,.07,.038,.018], 1):
            pitch = hz(key)*order*np.sqrt(1+.00046*order**2)
            phase = t*TAU*pitch
            tone = np.sin(phase) + .73*np.sin(phase*1.0021+.15)
            y += tone*strength*np.exp(-t*(.58+.24*order))
        y += .06*rng.normal(size=t.size)*np.exp(-t*68)
        mix(beat, velocity*y*fade(t/.006)*fade((t[-1]-t)/.55), pan)

    def strings(beat, duration, key, level, pan):
        t = time(duration*BEAT+1.7)
        env = fade(t/1.64)*fade((t[-1]-t)/1.85)
        for side in (-1, 1):
            # Two loosely tuned desks, independent bows and a slow vibrato.
            knots = np.arange(0,t[-1]+.31,.3)
            drift = np.interp(t,knots,rng.normal(0,.001,len(knots)))
            pitch = hz(key)*(1+side*.0025+drift+.0016*np.sin(TAU*t*rng.uniform(4,5.3)))
            phase = TAU/RATE*np.cumsum(pitch)
            y = np.zeros_like(t)
            for k in range(1,10):
                y += np.sin(k*phase+rng.uniform(-3,3))*np.exp(-.29*k)/k**.53
            motion = 1+.16*np.sin(t*3.1+side)+.09*np.sin(t*1.4)
            mix(beat-.5, level*env*motion*y, pan+side*.24)

    def drum(beat, velocity):
        t = time(2.1)
        boom = np.sin(TAU*(49*t-4*np.exp(-t*21)))+.32*np.sin(TAU*91*t)
        mix(beat, velocity*fade(t/.008)*np.exp(-t*3.5)*boom)

    # Rain in the distance. Use a periodic signal so the loop has no seam.
    freq = np.fft.rfftfreq(N,1/RATE)
    for side in (-.92,.92):
        band = np.exp(-((freq-310)/225)**2) + .12*np.exp(-((freq-2100)/1400)**2)
        wind = np.fft.irfft(np.fft.rfft(rng.normal(size=N))*band)
        mix(0, .062*wind*(1+.48*np.sin(TAU*time(LENGTH)*3/LENGTH+side)), side)

    # Low D pedal, a minor second above it, and a rising figure in the middle eight.
    chords = [(26,45,53),(26,46,52),(22,41,50),(21,40,51),
              (26,41,52),(25,40,55),(22,41,57),(21,46,52),
              (26,45,53),(27,46,55),(22,41,52),(21,40,49)]
    for bar,(bass,inner,top) in enumerate(chords):
        b = bar*8
        strings(b,8,bass,.24,0)
        strings(b+.3,7.7,inner,.101,-.29)
        strings(b+1,6.8,top,.069,.31)
        if 4 <= bar <= 8:
            strings(b+3.5,4.4,top+12,.042,-.24)
        if bar != 11:
            drum(b,.37)
            drum(b+.67,.18)
        if 3 < bar < 9:
            drum(b+4,.23)
            for i in (0,1.5,3,4.5,6.5):
                piano(b+i,bass+12,.056,-.09)
    motif = [(0,74),(1.5,69),(2,70),(4,65),(6.5,64),(7,62),
             (10,69),(11,70),(12.5,76),(14,74),
             (16,77),(18,74),(19,69),(22,65),(24.5,63),(27,64),(30,61)]
    for part in range(3):
        for i,(beat,key) in enumerate(motif):
            if part==2 and i in (2,4,8,11,13,16):
                continue
            level = .14 if i in (0,3,8,10,14) else .096
            when = part*32+beat+rng.uniform(-.02,.02)
            piano(when,key,level,.19)
            if part==1 or i in (0,5,10,15):
                piano(when+.033,key-12,level*.63,-.3)
            if part==2 and i<8:
                piano(when+.75,key+12,level*.24,-.57)

    # Circular convolution leaves the previous phrase's natural tail in the downbeat.
    for channel in (0,1):
        t = time(4.7)
        room = rng.normal(size=t.size)*fade(t/.05)*np.exp(-1.42*t)
        room *= .48/np.linalg.norm(room)
        dry = stereo[:,channel]
        dry += np.fft.irfft(np.fft.rfft(dry)*np.fft.rfft(room,n=N))
    stereo = np.tanh(stereo*.94)
    return stereo*(.83/np.abs(stereo).max())


def write(path):
    samples = render()
    channels = []
    for v in samples.T:
        # Same 48 kHz stereo Xbox ADPCM blocks as the imported game music.
        pcm = np.column_stack([v,(v+np.roll(v,-1))*.5]).reshape(-1)
        channels.append(encode(pcm).reshape(-1,9,4))
    path.write_bytes(np.stack(channels,axis=2).tobytes())


if __name__ == '__main__':
    write(Path(sys.argv[1]))
