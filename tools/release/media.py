"""Rebuild audio and movie containers from the player's data and custom scene renders."""
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

import imageio_ffmpeg
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from build_ashley_voice import decode, disc_takes
import build_crystal_lake_opening as opening
import build_crystal_lake_revival as revival
import build_crystal_lake_foley as foley
import build_crown_audio as crown

MEDIA = ROOT / "media"
LAKE = MEDIA / "crystal-lake"
EQUIP = MEDIA / "costumes/equip"
FFMPEG = imageio_ffmpeg.get_ffmpeg_exe()


def dry(y, fade_samples=190):
    edges = np.flatnonzero(abs(y) > max(.0015, np.max(abs(y)) * .014))
    y = y[max(0, edges[0]-360):edges[-1]+930].copy()
    fade = min(len(y)//2, fade_samples)
    y[:fade] *= np.linspace(0,1,fade)
    y[-fade:] *= np.linspace(1,0,fade)
    energy = np.sqrt(np.mean(y[np.abs(y) > .02*np.max(np.abs(y))]**2))
    return y * min(.15/max(.001, energy), .82/np.max(np.abs(y)))

def deadite(x):
    # 24 -> 48 kHz for the two delay taps, then low-pass back to 24 kHz.
    kernel = (np.sinc(np.arange(-20,21)*.5) * np.kaiser(41,5.))
    kernel /= kernel.sum()
    up = np.zeros(len(x)*2, np.float32)
    up[::2] = x
    # Match the authoring resampler's tap order, including PCM rounding.
    taps = 2*kernel.astype(np.float32)
    x = np.zeros_like(up)
    pad = np.pad(up, 20)
    for k, weight in enumerate(taps):
        x += weight * pad[k:k+len(up)]
    i = np.arange(len(x))
    phase = np.mod(i*.26/1728, 1)
    weight = 1-abs(2*phase-1)
    def tap(f):
        return np.interp(i-24-1728*f, i, x, left=0)
    wet = weight*tap(phase) + (1-weight)*tap((phase+.5)%1)
    return np.convolve(.55*x+.49*1.6*wet/(1+.8*abs(wet)), kernel, 'same')[::2]


def write(path, x, scale=32768):
    with wave.open(str(path), "wb") as out:
        out.setparams((1,2,24000,0,"NONE",""))
        out.writeframes(np.round(np.clip(x,-1,.99995)*scale).astype("<i2").tobytes())


def cues():
    # Keys identify takes across duplicate event banks. No original samples are stored.
    wanted = {
        "9d1a80d807": LAKE / "ash-mask.wav",
        "a2e7d00e7d": LAKE / "ash-surfacing.wav",
        "feb36f0657": MEDIA / "museum/eldridge.wav",
        "7874fc254b": MEDIA / "museum/payne.wav",
        "0bf68648c7": MEDIA / "museum/trisha.wav",
        "34d46c8c9b": EQUIP / "vortex-ash.wav",
        "fc097b89c2": EQUIP / "vortex-caught-ash.wav",
    }
    quips = {
        "9ddf2ab74b": "original", "002c92aa2d": "medieval", "ff1b7509bc": "deadite",
        "c5e1bec673": "s-mart", "75c89b0ca4": "the-king", "040ce9aa0e": "crystal-lake",
        "07812d4d53": "elm-street",
    }
    for key, raw, hz in disc_takes():
        prefix = key[:10]
        if prefix not in wanted and prefix not in quips:
            continue
        if hz != 24000:
            raise ValueError(f"Unexpected rate for {key}")
        x = decode(np.frombuffer(raw,"u1").reshape(-1,36))
        if prefix in wanted:
            write(wanted.pop(prefix), x)
            continue
        name = quips.pop(prefix)
        if name == "deadite":
            x = deadite(x)
        if name == "crystal-lake":
            x = x[:round(1.93*hz)]
        if name == "elm-street":
            x = x[round(2.55*hz):]
        # The two later quips were mastered at signed 16-bit positive peak.
        if name == "the-king":
            x = x.astype(np.float64)
        write(EQUIP / (name+".wav"), dry(x, 192 if name == "s-mart" else 190),
              32767 if name in ("the-king", "s-mart") else 32768)
    if wanted or quips:
        raise ValueError(f"Missing disc cues: {wanted} {quips}")
    foley.build()
    crown.save("crown-ash.wav", crown.effects())
    crown.save("crown-score.wav", crown.brass())


def movie(path, *args):
    label = "bonus movie" if path.parent in (MEDIA, LAKE) else path.name
    print(f"Preparing {label}", flush=True)
    path.parent.mkdir(exist_ok=True, parents=True)
    pending = path.with_suffix(".building")
    try:
        subprocess.run([FFMPEG, "-nostdin", "-v", "error", "-y", *args, "-f", "asf", pending],
                       check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        pending.replace(path)
    finally:
        pending.unlink(missing_ok=True)


def lake_movie(target, key, audio):
    # Stream copy our video, dropping the original WMV encoder delay. The
    # local soundtrack adds one WMA delay when it is encoded.
    source = ROOT / "assets/lake" / (key + ".asf")
    movie(target, "-i", source, "-i", audio, "-map", "0:v:0", "-map", "1:a:0",
          "-c:v", "copy", "-c:a", "wmav2", "-b:a", "160k")


def main():
    (MEDIA / "museum").mkdir(exist_ok=True)
    cues()
    with tempfile.TemporaryDirectory() as tmp:
        for voice in ("original", "ashley", "deadite"):
            audio = Path(tmp) / (voice + ".wav")
            opening.soundtrack(audio, voice)
            for outfit in opening.OUTFITS:
                if (outfit if outfit in ("ashley", "deadite") else "original") == voice:
                    target = MEDIA / "CrystalLakeOpening.wmv" if outfit == "original" else LAKE / f"opening-{outfit}.wmv"
                    lake_movie(target, "opening-" + outfit, audio)
            if voice == "original":
                # The voice option keeps Ashley on screen. Reuse the rendered
                # outfit frames and the already mixed Ash dialogue and Foley.
                lake_movie(LAKE / "opening-ashley-ash.wmv", "opening-ashley", audio)
            actor = "ash" if voice == "original" else voice
            lines = revival.recordings(actor)
            for cue in ("victory", "final"):
                revival.victory_wav(LAKE / f"{cue}-{actor}.wav", lines[cue])
            revival.soundtrack(audio, lines)
            target = MEDIA / "CrystalLakeRevival.wmv" if actor == "ash" else LAKE / f"revival-{actor}.wmv"
            lake_movie(target, "revival", audio)
    # The supported disc has four variants of each movie, except the
    # documentary, which is only available in the two 4:3 directories.
    for src in sorted((ROOT / "game/XMV").glob("*/*.xmv")):
        movie(MEDIA / src.parent.name / (src.stem + ".wmv"), "-i", src,
              "-map", "0:v:0", "-map", "0:a:0", "-c:v", "copy", "-c:a", "pcm_s16le")


if __name__ == "__main__":
    main()
