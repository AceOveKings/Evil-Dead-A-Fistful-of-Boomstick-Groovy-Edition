"""Bake the original XMF fixture positions and material roles for the D3D11 renderer."""
import hashlib
import math
import struct
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAPS = ROOT / 'game' / 'Maps'
OUTPUT = ROOT / 'media' / 'lighting' / 'stage-lights.bin'

# Texture slots in the campaign files. The Arcade files reorder some slots.
# Match their actual compressed texture content to the campaign palette.
STREET, CONCRETE, METAL, NEON, GLASS, CONE, SKY, EMITTER = range(2, 10)
ROLES = {
    1: {STREET: range(161, 175), CONCRETE: (164, 165, 166, 167), METAL: (195,),
        NEON: (94, 145, 214, 217), GLASS: (73, 211, 227), CONE: (194,), SKY: (224, 225, 302, 303, 304, 305, 343)},
    2: {STREET: range(189, 200), CONCRETE: (32, 192, 193), METAL: (41, 177),
        NEON: (25, 74, 238), GLASS: (71, 161, 229, 236), CONE: (254,), SKY: range(259, 267)},
    3: {EMITTER: (41, 60, 61, 62, 63, 91, 238, 248), SKY: (84,)},
    4: {EMITTER: (28, 70, 108, 189, 194), SKY: (127, 128, 129, 217, 232, 233)},
    5: {EMITTER: (47, 63, 80, 89, 92, 100, 223), SKY: (76, 77, 78, 225, 242, 243)},
    6: {EMITTER: (41, 57, 259), SKY: (0, 1, 2, 244)},
    7: {EMITTER: (3, 16)}, 8: {SKY: (31, 32, 33)}, 9: {EMITTER: (1, 7)},
}
# Slot, maximum fixture span, light radius, RGB energy, placement up the
# fixture (0 centre, .5 top) and how strongly it points toward the floor.
STREET_BULB = (23, 99, (1.43, .84, .40), .5, 1)
LANTERN = (30, 52, (1.32, .72, .31), .31, .4)
WINDOW = (55, 42, (.92, .60, .32), 0, .05)
NEON = (80, 55, (1.12, .25, .67), 0, .04)
FIXTURES = {
    1: {194: STREET_BULB, 94: NEON, 145: NEON, 214: NEON, 217: NEON,
        211: (12, 37, (.86, .83, .65), 0, .45), 73: WINDOW},
    2: {254: STREET_BULB},
    3: {91: (15, 55, (.90, .76, .59), -.35, .78), 248: (10, 20, (.19, .84, .45), 0, .1),
        238: (28, 44, (.32, .73, .83), 0, .1), 146: WINDOW},
    4: {70: LANTERN, 108: LANTERN, 194: WINDOW, 189: WINDOW, 28: WINDOW},
    5: {80: LANTERN, 63: LANTERN, 47: WINDOW, 100: WINDOW, 223: WINDOW,
        89: (5, 29, (1.12, .64, .29), 0, .2), 92: (5, 29, (.99, .66, .33), 0, .2)},
    6: {41: (18, 50, (.52, .84, .76), .12, .22),
        57: (12, 45, (.69, .81, .77), 0, .45)},
    7: {16: (80, 103, (.20, 1.08, .55), -.25, .1)},
    9: {1: (57, 43, (.75, .46, .95), .05, .1)},
}
# The bulbs and shop fronts from the approved Downtown pass are on the outer
# faces of the walls. A light at the mesh centre would illuminate the interior.
DOWNTOWN_EXTRAS = [
    ([(1764,54,1197),(1236,43,1995),(1203,62,870),(1389,60,1098),(1659,63,756),
      (1668,48,2091),(1649,56,1236),(1039,52,1668),(1644,50,1889),(1759,56,1044)], 44, (.49,.91,1.12), .55),
    ([(1593,42,2071),(978,53,1442),(1702,45,2322),(1994,40,1830),(2262,44,1558),
      (1816,49,1285),(2149,41,1952),(1549,56,1424),(1021,45,2096),(1274,62,1195)], 48, (1.13,.61,.26), .12),
    ([(1176,66,1086),(1434,51,2208)], 74, (1.13,.22,.66), .08),
    ([(1537,79,815)], 88, (1.14,.34,.62), .12), ([(1671,67,1632)], 62, (.93,.64,.30), .10),
]

class Stage:
    def __init__(self, path):
        self.data = path.read_bytes()
        h = struct.unpack_from('<11I', self.data)
        obj = 44 + h[10] + h[5]
        mat = obj + h[6]
        tex = mat + h[7]
        self.fx = tex + h[8]
        self.reserved = h[9]
        assert self.data[self.fx:self.fx+4] == b'FXMF'
        self.textures = []
        for i in range(h[4]):
            desc = tex + self.word(tex + 8 + 16*i)
            offset, fmt = self.word(desc+4), self.word(desc+12)
            # The raw block fingerprint also disambiguates differently sized
            # palette, DXT and uncompressed artwork with similar leading bytes.
            digest = hashlib.sha256(struct.pack('<I', fmt) + self.data[self.fx+offset:self.fx+offset+512]).digest()
            self.textures.append((offset, digest))
        self.groups = []
        for i in range(h[2]):
            mesh = obj + 4 + 76*i
            for j in range(struct.unpack_from('<H', self.data, mesh+4)[0]):
                g = obj + self.word(mesh) + 76*j
                ref = self.word(mat + self.word(g+24) + 8)
                if ref < 4 or (ref-4)%16 or (ref-4)//16 >= len(self.textures):
                    continue
                bounds = struct.unpack_from('<6f', self.data, g+28)
                if all(math.isfinite(v) for v in bounds):
                    self.groups.append(((ref-4)//16, bounds))

    def word(self, at):
        return struct.unpack_from('<I', self.data, at)[0]

def bake(stage, reference, district):
    roles = {reference.textures[i][1]: role for role, slots in ROLES[district].items() for i in slots}
    fixtures = {reference.textures[i][1]: rule for i,rule in FIXTURES.get(district, {}).items()}
    materials = {off: roles.get(digest, 1) for off, digest in stage.textures}
    lights = {}
    for slot, b in stage.groups:
        off, digest = stage.textures[slot]
        size = [b[k+3]-b[k] for k in range(3)]
        mid = [(b[k+3]+b[k])*.5 for k in range(3)]
        if min(size) < 0 or max(abs(mid[0]), abs(mid[2])) < 48:
            continue
        if 4 < max(size) < 1100 and materials[off]&255 != SKY:
            materials[off] |= 256  # Opaque map material eligible for static shadows.
        rule = fixtures.get(digest)
        if rule and max(size) <= rule[0]:
            _, reach, rgb, height, down = rule
            mid[1] += height*size[1]
            lights[tuple(round(v/3) for v in mid)] = (*mid, reach, *rgb, down)
    if district == 2:
        for positions, reach, rgb, down in DOWNTOWN_EXTRAS:
            for p in positions:
                lights[tuple(round(v/3) for v in p)] = (*p, reach, *rgb, down)
    assert len(lights) <= 254
    offset = stage.textures[0][0] + 12
    tag = stage.word(stage.fx+offset)
    resident = len(stage.data) - stage.fx
    packet = bytearray(struct.pack('<7I', district, resident, stage.reserved, offset, tag, len(materials), len(lights)))
    for item in sorted(materials.items()):
        packet.extend(struct.pack('<2I', *item))
    for light in lights.values():
        packet.extend(struct.pack('<8f', *light))
    return packet, len(lights)

def main():
    packets = []
    for district in range(1,10):
        name = 'EDMap'+str(district) if district<=6 else 'Boss'+str(district-6)
        reference = Stage(MAPS/'BINXMF'/(name+'.xmf'))
        for stage_name,stage in [(name,reference)] + ([('ArcMap'+str(district),Stage(MAPS/'ARCBIN'/f'ArcMap{district}.xmf'))] if district<=6 else []):
            packet, count = bake(stage, reference, district)
            packets.append(packet)
            print(f'{stage_name}: {count} local lights')
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    # A canceled build must leave the previous complete catalog available to the game.
    with tempfile.NamedTemporaryFile('wb', dir=OUTPUT.parent, delete=False) as stream:
        temporary = Path(stream.name)
        try:
            stream.write(b'SLT1' + struct.pack('<I', len(packets)) + b''.join(packets))
        except BaseException:
            stream.close()
            temporary.unlink(missing_ok=True)
            raise
    try:
        temporary.replace(OUTPUT)
    finally:
        temporary.unlink(missing_ok=True)

if __name__=='__main__':
    main()
