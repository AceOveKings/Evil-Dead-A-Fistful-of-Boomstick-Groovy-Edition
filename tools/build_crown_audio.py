"""Author the Wardrobe's one-time reveal. Run with Python + NumPy and the local game banks."""
import struct
import wave

import numpy as np

from build_ashley_voice import PROJECT, decode, event_hash

RATE = 24000
LENGTH = round(5.65 * RATE)  # CrownReveal::returnAt, in frames
OUT = PROJECT / "media/museum"


def take(level, bank, event, variant=0):
    """Read a single named mono Xbox ADPCM take, leaving the bank untouched."""
    root = PROJECT / "game/Audio" / f"Level{level}"
    events = (root / f"{bank}.ebf").read_bytes()
    count, = struct.unpack_from("<I", events, 28)
    cursor = 44 + 156 * count
    for row in range(44, cursor, 156):
        key, = struct.unpack_from("<I", events, row + 132)
        variants = events[row + 151]
        if key == event_hash(event) and variant < variants:
            index, = struct.unpack_from("<I", events, cursor + 36 * variant + 4)
            header = (root / f"{bank}_XB.sbh").read_bytes()
            info = struct.unpack_from("<23I", header, 16 + 92 * index)
            fmt, rate, start, size = (info[i] for i in (5, 6, 10, 11))
            if fmt != 0x10069 or not size or size % 36:
                raise ValueError(f"Unexpected format for {event}")
            with (root / f"{bank}_XB.sbk").open("rb") as f:
                f.seek(start)
                raw = f.read(size)
            if len(raw) != size:
                raise EOFError(event)
            return decode(np.frombuffer(raw, "u1").reshape(-1, 36)), rate
        cursor += 36 * variants
    raise LookupError((level, bank, event, variant))


def ease(t):
    x = np.clip(t, 0, 1)
    return x * x * (3 - 2 * x)


def mix(track, at, sound, level):
    start = round(at * RATE)
    dest = track[start:start + len(sound)]
    dest += level * sound[:len(dest)]


def cut(source, start, end, attack, release):
    pcm, rate = source
    t = np.arange(round((end - start) * RATE)) / RATE
    clip = np.interp((start + t) * rate, np.arange(len(pcm)), pcm)
    return clip * ease(t / attack) * ease((t[-1] - t) / release)


def room(sound, tail, wet):
    """Early reflections followed by a darker diffuse decay in the hall."""
    rng = np.random.default_rng(183)
    t = np.arange(round(tail * RATE)) / RATE
    impulse = rng.standard_normal(len(t)) * ease((t - .028) / .055) * np.exp(-6.9 * t / tail)
    impulse = np.convolve(impulse, np.hanning(9), mode="same")
    impulse /= np.linalg.norm(impulse)
    for delay, gain in ((.021, .48), (.043, -.38), (.066, .31), (.087, .26)):
        impulse[round(RATE * delay)] += gain
    n = 1 << (len(sound) + len(impulse) - 1).bit_length()
    echo = np.fft.irfft(np.fft.rfft(sound, n) * np.fft.rfft(impulse, n), n)
    return sound + wet * echo[:len(sound)]


def effects():
    track = np.zeros(LENGTH)
    spark = take(11, "La", "SPELL_LIGHTNING")
    # Each spark lands on a rise of the gold light, followed by the lamp catching.
    mix(track, .365, cut(spark, 2.495, 2.775, .012, .078), .72)
    mix(track, .782, cut(spark, 2.93, 3.255, .014, .088), .71)
    mix(track, 1.10, cut(spark, 3.265, 4.05, .026, .38), .56)

    # "All hail to the king!" and "Bingo, baby!" in the original voice banks.
    # Cut before the aspirated H and at the closed lips of the second B.
    ash = np.zeros(LENGTH)
    mix(ash, 2.97, cut(take(11, "ashA", "ASH_IDLE", 6), .505, 1.452, .014, .037), .96)
    mix(ash, 3.927, cut(take(5, "vo", "M5_ASH_31A"), .338, 1.105, .015, .069), 1.09)
    track += room(ash, .84, .115)

    rev = take(1, "ashA", "CHAINSAW_THRUST")
    release = take(1, "ashA", "CHAINSAW_THRUST_END")
    mix(track, 4.595, cut(rev, 0, .506, .019, .089), .52)
    mix(track, 5.013, cut(release, .024, .655, .086, .271), .46)
    return room(track, .78, .085) * .88


def brass():
    """A short D fanfare over the D/A drone of the level 3 museum music."""
    track = np.zeros(LENGTH)
    rng = np.random.default_rng(1349)

    def section(at, end, pitch, level, attack, release, swell=0):
        # Slightly independent attacks, breath, tuning and pitch settling per player.
        for cents in (-5, 0, 5):
            t = np.arange(round((end - at) * RATE)) / RATE
            env = ease(t / attack) * ease((t[-1] - t) / release)
            dyn = env * (1 - swell * (1 - ease(t / (end - at - release))))
            knots = np.arange(0, end - at + .2, .13)
            drift = np.interp(t, knots, rng.normal(0, 1.9, len(knots)))
            freq = 440 * 2 ** ((pitch - 69 + cents / 100) / 12)
            pitch_cents = drift + 2.4 * np.sin(2 * np.pi * rng.uniform(4.5, 5.4) * t)
            pitch_cents -= rng.uniform(11, 26) * np.exp(-t / .041)
            phase = np.cumsum(freq * 2 ** (pitch_cents / 1200)) * (2 * np.pi / RATE)
            phase += rng.uniform(0, 2 * np.pi)
            tone = np.zeros_like(t)
            for k in range(1, min(24, int(5100 / freq))):
                # Lower partials bloom first. As the player pushes air the bell brightens.
                color = .55 + .62 * np.exp(-((freq * k - 550) / 350) ** 2)
                partial = color * np.exp(-k / (1.75 + 2.4 * dyn)) / k ** .33
                tone += partial * np.sin(k * phase + rng.normal(0, .18))
            mix(track, at + rng.uniform(0, .026), dyn * tone, level / 3)

    # Low brass grows out of the light, then two horn pickups and a held chord.
    section(.75, 3.52, 38, .95, .70, .79, .64)
    section(.97, 3.25, 45, .72, .6, .58, .45)
    section(1.12, 2.34, 50, .53, .48, .30, .33)
    section(1.16, 1.96, 57, .50, .26, .17, .26)
    section(1.88, 2.16, 60, .42, .07, .09)
    section(2.11, 2.39, 61, .39, .065, .08)
    for pitch, level in ((38, .76), (50, .68), (54, .44), (57, .73), (62, .66)):
        section(2.34, 3.28, pitch, level, .125, .51)

    # Timpani roll and final downbeat.
    for n in range(9):
        t = np.arange(round(RATE * .84)) / RATE
        drum = np.sin(2 * np.pi * (73.42 * t - .19 * np.exp(-40 * t)))
        drum += .43 * np.sin(2 * np.pi * 110 * t)
        drum += .13 * rng.normal(size=len(t)) * np.exp(-t * 32)
        drum *= ease(t / .006) * np.exp(-t * 6) * ease((t[-1] - t) / .16)
        mix(track, 1.38 + .12 * n, drum, .75 if n == 8 else .025 + n * .030)
    # A suspended cymbal crests with the fanfare, decaying before Ash speaks.
    t = np.arange(round(2.76 * RATE)) / RATE
    wash = np.diff(rng.normal(size=len(t) + 1))
    wash *= ease(t / 1.28) * np.exp(-4 * np.maximum(t - 1.28, 0))
    mix(track, 1.06, wash, .023)
    track = room(track, 2.27, .38)
    return .94 * np.tanh(track * 1.50 / np.max(np.abs(track)))


def save(filename, audio):
    audio *= ease(np.arange(LENGTH)[::-1] / (.06 * RATE))
    if not np.max(np.abs(audio)) < 1:
        raise ValueError(f"Clipping or invalid samples in {filename}")
    with wave.open(str(OUT / filename), "wb") as f:
        f.setparams((1, 2, RATE, LENGTH, "NONE", "not compressed"))
        f.writeframes(np.rint(audio * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True, parents=True)
    save("crown-ash.wav", effects())
    save("crown-score.wav", brass())
