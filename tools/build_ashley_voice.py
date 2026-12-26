"""Build Ashley's local ADPCM voice pack from the retail banks and directed takes.
Requires numpy, scipy and ffmpeg at authoring time. Usage: python build_ashley_voice.py
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import wave

import numpy as np

PROJECT = Path(__file__).resolve().parents[1]
TAKES = Path(__file__).with_name("ashley_voice_takes")
STEPS = np.array([
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,
    55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,
    279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,
    1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,
    3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,
    11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,
    29794,32767], dtype=np.int32)
INDEX = np.array([-1,-1,-1,-1,2,4,6,8], dtype=np.int32)
RECORD = np.dtype([("source","<u8"), ("audio","u1",(36,))])
ANCHOR = np.dtype([("source","<u8"), ("index","<u4")])

def event_hash(name):
    value = shift = 0
    for ch in name.upper():
        digit = ord(ch)-54 if "A" <= ch <= "Z" else ord(ch)-47 if "0" <= ch <= "9" else 0
        value ^= (digit << shift) & 0xffffffff
        shift += 6
        if shift > 25:
            shift -= 25
    return value

def disc_takes():
    player = set(re.findall(r'eventHash\("(ASH_[A-Z_]+)"\)', (PROJECT/"src/ash_voice.cpp").read_text()))
    seen = set()
    for level in sorted((PROJECT/"game/Audio").glob("Level*")):
        for bank in ("ashA", "vo", "La"):
            if bank == "vo":
                names = re.findall(r"^([^\r\n]*_ASH_[^\r\n]*)\r?\nSound Count =",
                                   (level/"vo.emf").read_text("latin1"), re.I | re.M)
            else:
                names = player if bank == "ashA" else ["QUIT_QUERY"]
            hashes = {event_hash(name) for name in names}
            events = (level/(bank+".ebf")).read_bytes()
            header = (level/(bank+"_XB.sbh")).read_bytes()
            data = (level/(bank+"_XB.sbk")).read_bytes()
            count, = struct.unpack_from("<I", events, 28)
            cursor = 44 + 156*count
            for i in range(count):
                row = 44 + i*156
                event, = struct.unpack_from("<I",events,row+132)
                variants = events[row+151]
                for j in range(variants):
                    if event not in hashes:
                        break
                    take, = struct.unpack_from("<I",events,cursor+36*j+4)
                    descriptor = struct.unpack_from("<23I",header,16+92*take)
                    fmt, rate, start, length = (descriptor[n] for n in (5,6,10,11))
                    if fmt != 0x10069 or not length:
                        continue
                    raw = data[start:start+length]
                    if len(raw) != length or length % 36:
                        raise ValueError((level.name, bank, take, "invalid ADPCM size"))
                    digest = hashlib.sha256(raw).hexdigest()[:24]
                    if digest not in seen:
                        seen.add(digest)
                        yield digest, raw, rate
                cursor += variants*36

def delta(step, code):
    return ((step >> 3) + ((code & 1)*(step >> 2)) +
            (((code >> 1) & 1)*(step >> 1)) + (((code >> 2) & 1)*step))

def decode(blocks):
    data = blocks.astype(np.int32)
    pred = (data[:,0]+256*data[:,1]+32768)%65536-32768
    idx = data[:,2].clip(0,88)
    out = np.empty((len(data),64),dtype=np.float32)
    out[:,0] = pred
    for i in range(63):
        nibble = (data[:,4+i//2] >> (4*(i%2))) & 15
        d = delta(STEPS[idx],nibble)
        pred = (pred+np.where(nibble<8,d,-d)).clip(-32768,32767)
        idx = (idx+INDEX[nibble & 7]).clip(0,88)
        out[:,i+1] = pred
    return out.reshape(-1) / 32768

def encode(samples):
    pcm = np.rint(samples.clip(-1,.99996)*32768).astype(np.int32).reshape(-1,64)
    data = np.zeros((len(pcm),36),dtype=np.uint8)
    pred = pcm[:,0]
    data[:,0] = pred & 255
    data[:,1] = (pred >> 8) & 255
    # Every Xbox block has its own predictor and step size.
    initial = np.abs(np.diff(pcm[:,:7],axis=1)).mean(axis=1)
    idx = np.searchsorted(STEPS,initial).clip(0,88)
    data[:,2] = idx
    for i in range(63):
        difference = pcm[:,i+1]-pred
        step = STEPS[idx]
        magnitude = ((np.abs(difference)*4)//step).clip(0,7)
        code = magnitude+8*(difference<0)
        d = delta(step,code)
        pred = (pred+np.where(code<8,d,-d)).clip(-32768,32767)
        idx = (idx+INDEX[magnitude]).clip(0,88)
        data[:,4+i//2] |= (code << (4*(i%2))).astype(np.uint8)
    return data

def loudness(x):
    active = np.abs(x) > max(.001, np.max(np.abs(x))*.035)
    return np.sqrt(np.mean(x[active]**2)) if active.any() else 0.

def directed(path, onset, duration, rate, size, ffmpeg):
    from scipy import signal
    with wave.open(str(path),"rb") as wav:
        assert wav.getnchannels()==1 and wav.getsampwidth()==2
        y = np.frombuffer(wav.readframes(wav.getnframes()),"<i2").astype(np.float32)/32768
        hz = wav.getframerate()
    # Remove the generator's edge padding, then fit the authored cue window.
    active = np.flatnonzero(np.abs(y) > max(.001,np.max(np.abs(y))*.008))
    if not len(active):
        raise ValueError(f"Silent take: {path}")
    y = y[max(0,active[0]-round(.012*hz)):min(len(y),active[-1]+round(.025*hz)+1)]
    y = signal.resample_poly(y, rate, hz)
    start = round(rate*onset)
    target = round(duration*rate)
    # Leave the event and lip-sync clock intact, but let a held word or breath
    # use a little of the existing tail before compressing the performance.
    tail = max(0, size - start - target - round(rate*.025))
    target += min(tail, round(target*.08), round(rate*.12))
    if len(y) > target:
        # Speed up overlong performances without shifting the character's pitch.
        # A little trailing silence lets the overlap-add filter flush its tail.
        padded = np.pad(y, (0, rate//5)).astype("<f4")
        tempo = (len(y) + rate*.012) / target
        process = subprocess.run(
            [ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "f32le", "-ar", str(rate),
             "-ac", "1", "-i", "pipe:0", "-af", f"atempo={tempo:.8f}", "-f", "f32le", "pipe:1"],
            input=padded.tobytes(), stdout=subprocess.PIPE, check=True)
        y = np.frombuffer(process.stdout, "<f4")[:target].copy()
    if len(y) < 2 or np.max(np.abs(y)) < .00025:
        raise ValueError(f"Empty performance after timing adjustment: {path}")
    fade = min(round(rate*.007),len(y)//2)
    y[:fade] *= np.linspace(0,1,fade)
    y[-fade:] *= np.linspace(1,0,fade)
    if start+len(y)>size:
        raise ValueError(f"Cue exceeds its retail window: {path}")
    return np.pad(y,(start,size-start-len(y)))

def fingerprints(blocks):
    keys = np.full(len(blocks),14695981039346656037,dtype="<u8")
    for column in blocks.T:
        keys = (keys ^ column)*np.uint64(1099511628211)
    return keys

def build(ffmpeg, output, takes=TAKES):
    directed_takes = json.loads((takes/"lines.json").read_text(encoding="utf-8"))
    found = set()
    records, candidates = [], []
    offset = 0
    for digest,raw,rate in disc_takes():
        original = np.frombuffer(raw,np.uint8).reshape(-1,36)
        x = decode(original)
        if digest in directed_takes:
            text,onset,duration = directed_takes[digest]
            y = directed(takes/(digest+".wav"),onset,duration,rate,len(x),ffmpeg)
            found.add(digest)
        elif np.any(x):
            raise ValueError(f"Missing Ashley recording for audible disc take {digest}")
        else:
            y = x  # Native silent placeholder shared by several event lists.
        y = y * min(loudness(x)/max(loudness(y),1e-8),.985/max(np.max(np.abs(y)),1e-8))
        record = np.empty(len(original),dtype=RECORD)
        record["source"] = fingerprints(original)
        record["audio"] = encode(y)
        records.append(record)
        # Multiple anchors near the start catch silent lead-ins. Periodic ones
        # allow switching outfits/starting a stream in the middle of a line.
        indices = np.unique(np.r_[np.arange(min(48,len(record))),np.arange(0,len(record),12)])
        candidates.append(indices+offset)
        offset += len(record)
    if found != directed_takes.keys():
        raise ValueError(f"Missing source cues: {directed_takes.keys()-found}")
    records = np.concatenate(records)
    candidates = np.concatenate(candidates)
    _, reverse, counts = np.unique(records["source"],return_inverse=True,return_counts=True)
    candidates = candidates[counts[reverse[candidates]]==1]
    anchors = np.empty(len(candidates),dtype=ANCHOR)
    anchors["source"],anchors["index"] = records["source"][candidates],candidates
    anchors.sort(order="source")
    with tempfile.NamedTemporaryFile(dir=output.parent,delete=False) as f:
        tmp = Path(f.name)
        f.write(struct.pack("<4sII",b"AKV1",len(records),len(anchors)))
        records.tofile(f)
        anchors.tofile(f)
    tmp.replace(output)
    print(f"Built {offset:,} blocks, {len(anchors):,} seek anchors and {len(found)} directed takes")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg",default="ffmpeg")
    parser.add_argument("--output",type=Path,default=PROJECT/"media/costumes/ashley-voice.akv")
    parser.add_argument("--takes",type=Path,default=TAKES)
    args = parser.parse_args()
    build(args.ffmpeg,args.output,args.takes)

