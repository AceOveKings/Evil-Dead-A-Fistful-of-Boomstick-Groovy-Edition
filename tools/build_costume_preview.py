"""Bake the wardrobe display meshes with their original standing animations."""

import math
import os
from pathlib import Path
import struct
import sys
import tempfile
from build_ash_model import VERTEX, strip_triangles


# The original shader loader uploads three rows per joint using this register
# table. The gaps are reserved shader constants, not missing joints.
REGISTERS = (*range(-96, -39, 3), *range(-36, 1, 3), *range(10, 32, 3))
JOINT = {reg: i for i, reg in enumerate(REGISTERS)}


def idle_tracks(data, cx):
    if data[cx : cx + 4] != b"CXBD":
        raise ValueError("Missing character animations")
    count, sequence_count, joint_bytes, sequence_bytes = struct.unpack_from(
        "<HHII", data, cx + 4
    )
    jx = cx + 16
    sx = jx + joint_bytes
    if (
        count != 40
        or data[jx : jx + 4] != b"JXBD"
        or data[sx : sx + 4] != b"SXBD"
        or sx + sequence_bytes > len(data)
    ):
        raise ValueError("Unsupported Ash skeleton")
    joints = [struct.unpack_from("<H2x3f", data, jx + 4 + 56 * i) for i in range(count)]
    ancestors = []
    parents = []
    for i, (depth, *_) in enumerate(joints):
        ancestors = ancestors[:depth]
        parents.append(ancestors[-1] if ancestors else -1)
        ancestors.append(i)
    sequences = {
        r[0]: r
        for r in (
            struct.unpack_from("<4H2I", data, sx + 4 + i * 16)
            for i in range(sequence_count)
        )
    }
    # Retail downtown standing idle and its longer fidget, in 30 Hz game time.
    for sequence in (0, 11):
        _, keys, frames, _, offset, times = sequences[sequence]
        key_data = []
        for i in range(keys):
            ptr, *root = struct.unpack_from("<I3f", data, sx + offset + i * 32)
            pose = [
                struct.unpack_from("<7h", data, sx + ptr + j * 14) for j in range(count)
            ]
            key_data.append((root, pose))
        times = data[sx + times : sx + times + frames]
        keyed = [(i, k) for i, k in enumerate(times) if k != 255]
        if not keyed or keyed[0][0] != 0 or max(k for _, k in keyed) >= keys:
            raise ValueError("Invalid idle frame map")
        out = bytearray(struct.pack("<I", frames))
        for (lo, ka), (hi, kb) in zip(keyed, keyed[1:] + [(frames, keyed[0][1])]):
            root_a, pa = key_data[ka]
            root_b, pb = key_data[kb]
            for f in range(lo, hi):
                t = (f - lo) / (hi - lo)
                world = []
                for j, (_, px, py, pz) in enumerate(joints):
                    a, b = pa[j], pb[j]
                    sign = 1 if sum(x * y for x, y in zip(a[:4], b[:4])) >= 0 else -1
                    q = [(1 - t) * x + t * sign * y for x, y in zip(a[:4], b[:4])]
                    length = math.hypot(*q)
                    x, y, z, w = (v / length for v in q)
                    rotation = (
                        (
                            1 - 2 * (y * y + z * z),
                            2 * (x * y + z * w),
                            2 * (x * z - y * w),
                        ),
                        (
                            2 * (x * y - z * w),
                            1 - 2 * (x * x + z * z),
                            2 * (y * z + x * w),
                        ),
                        (
                            2 * (x * z + y * w),
                            2 * (y * z - x * w),
                            1 - 2 * (x * x + y * y),
                        ),
                    )
                    mat = []
                    for axis, row in enumerate(rotation):
                        pivot = (px, py, pz)
                        origin = (
                            pivot[axis]
                            if parents[j] >= 0
                            else (1 - t) * root_a[axis] + t * root_b[axis]
                        )
                        mat.append(
                            (*row, origin - sum(r * v for r, v in zip(row, pivot)))
                        )
                    if parents[j] >= 0:
                        parent = world[parents[j]]
                        mat = [
                            [
                                sum(parent[r][k] * mat[k][c] for k in range(3))
                                + (parent[r][3] if c == 3 else 0)
                                for c in range(4)
                            ]
                            for r in range(3)
                        ]
                    world.append(mat)
                    for row in mat:
                        out.extend(struct.pack("<4f", *row))
        yield out


def bc1_pixels(data, offset, size, height=None):
    height = size if height is None else height
    pixels = bytearray(4 * size * height)
    for by in range(0, height, 4):
        for bx in range(0, size, 4):
            a, b, mask = struct.unpack_from("<HHI", data, offset)
            offset += 8
            colors = [((c & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63,
                       (c >> 11) * 255 // 31, 255) for c in (a, b)]
            left, right = colors
            if a > b:
                colors.extend(tuple((k * u + (3 - k) * v) // 3 for u, v in zip(left, right))
                              for k in (2, 1))
            else:
                colors.extend((tuple((u + v) // 2 for u, v in zip(left, right)), (0, 0, 0, 0)))
            table = list(map(bytes, colors))
            for j in range(16):
                at = 4 * ((by + j // 4) * size + bx + j % 4)
                pixels[at:at + 4] = table[(mask >> (2 * j)) & 3]
    return pixels


def hand_prop(path, name, packed=False):
    """Read a rigid hand attachment and its material from the disc weapon library."""
    data = path.read_bytes()
    count = struct.unpack_from("<I", data, 4)[0]
    ix, ox, rx, tx, fx = struct.unpack_from("<5I", data, 20)
    obj = 40 + ix
    materials, tex, payload = obj + ox, obj + ox + rx, obj + ox + rx + tx

    def word(at):
        return struct.unpack_from("<I", data, at)[0]

    entry = next(40 + 4 + i * 84 for i in range(count)
                 if data[40 + 76 + i * 84:40 + 80 + i * 84] == name)
    model = obj + word(entry + 68)
    group = obj + word(model)
    stream = obj + word(group + 64)
    buffer = payload + word(obj + word(stream + 4) + 4)
    indices = obj + word(obj + word(model + 8) + 4) + 2 * word(group + 16)
    strip = struct.unpack_from(f"<{word(group + 8)}H", data, indices)
    triangles = list(strip_triangles(strip))
    used = sorted({i for tri in triangles for i in tri})
    remap = {i: n for n, i in enumerate(used)}
    mat = materials + word(group + 24)
    desc = tex + word(tex + word(mat + 8) + 4)
    fmt = word(desc + 12)
    size = 1 << ((fmt >> 20) & 15)
    if ((fmt >> 8) & 255) != 12 or size != 1 << ((fmt >> 24) & 15):
        raise ValueError("Expected a square DXT1 hand-prop texture")
    offset = payload + word(desc + 4)
    pixels = data[offset:offset + size * size // 2] if packed else bc1_pixels(data, offset, size)

    # The static prop uses baked vertex lighting. Its local-to-hand socket,
    # measured against the retail render matrices, includes a reflection.
    grip = ((-0.6649, -0.0031, 0.7469, 5.4218),
            (-0.0011, 1.0000, 0.0032, 8.9894),
            (0.7469, -0.0013, 0.6649, 0.0385))
    joint = 11
    if name == b"chsw":
        joint = 30
        grip = ((0,0,-1,-4.1625),(0,1,0,9.0425),(-1,0,0,-0.1975))
    piece = bytearray(struct.pack("<II", len(used), len(triangles)))
    for i in used:
        x, y, z, color, u, v = struct.unpack_from("<3fI2f", data, buffer + 24 * i)
        pos = [a*x + b*y + c*z + d for a, b, c, d in grip]
        light = (color & 255) / 255
        piece.extend(struct.pack("<8f3B3B2x", *pos, light, 0, 0, u, v, joint, 0, 0, 255, 0, 0))
    for tri in triangles:
        piece.extend(struct.pack("<3H", *(remap[i] for i in tri)))
    return struct.pack("<I", size) + pixels, piece


def build(model, gun_library, dest):
    data = model.read_bytes()

    def word(at):
        return struct.unpack_from("<I", data, at)[0]

    obj = 40 + word(20)
    tex = obj + word(24) + word(28)
    fx = tex + word(32)
    group = obj + word(obj + 4)
    if (
        data[obj : obj + 4] != b"OXMF"
        or data[tex : tex + 4] != b"TXMF"
        or word(16) not in (6, 10, 13, 14, 15, 16, 20, 21, 22, 25)
    ):
        raise ValueError("Expected an Ash wardrobe package")
    hd_face = word(16) >= 13 and ((word(tex + word(tex + 8 + 16 * 11) + 12) >> 8) & 255) == 12
    packed = word(16) >= 14
    group_count = struct.unpack_from("<H", data, obj + 8)[0]
    # Older playtest assets have extra pieces after the six supported outfits.
    comics = word(16) == 21 and group_count == 27 and data[tex+336:tex+340] == b"CSIL"
    royal = word(16) == 25 and group_count == 32 and all(
        data[tex+368+16*i:tex+372+16*i] == tag for i,tag in enumerate((b"REGL",b"GSAW",b"GGUN")))
    if word(16)==25 and not royal:
        raise ValueError("Incomplete Hail to the King package")
    doom = (royal or (word(16) == 22 and group_count == 28)) and data[tex+352:tex+356] == b"DOOM"
    tailored = (doom or (word(16) == 21 and group_count == 26)) and data[tex+320:tex+324] == b"CSIL" and data[tex+336:tex+340] == b"SMHD"
    revised = word(16) == 20 and group_count == 25 and data[tex+320:tex+324] == b"CSIL"
    smart = (tailored or revised or comics or (word(16) == 16 and group_count == 21)) and data[tex+256:tex+260] == b"SMRT"
    disc_head = smart or (word(16) == 15 and group_count == 20)
    material_count = 25 if royal else 22 if doom else 21 if tailored else 20 if revised else 21 if comics else 16 if smart else min(word(16), 15)
    output = bytearray(b"ACVJ" if royal else b"ACVI" if doom else b"ACVH" if tailored else b"ACVG" if revised else b"ACVF" if comics else b"ACVE" if smart else b"ACVD" if disc_head else b"ACVA" if material_count == 15 else b"ACV9" if packed else b"ACV7" if hd_face else {6: b"ACV4", 10: b"ACV5", 13: b"ACV6"}[material_count])
    for i in range(material_count):
        desc = tex + word(tex + 8 + 16 * i)
        size = 1 << ((word(desc + 12) >> 20) & 15)
        start = fx + word(desc + 4)
        output.extend(struct.pack("<I", size))
        if hd_face and i == 11:
            if size != 1024 or ((word(desc + 12) >> 16) & 15) != 7:
                raise ValueError("Unexpected Ashley face mip chain")
            for level in range(7):
                side = size >> level
                output.extend(data[start:start + side * side // 2] if packed else bc1_pixels(data, start, side))
                start += side * side // 2
            continue
        pal = tex + word(tex + 12 + 16 * i)
        palette = fx + word(pal + 4)
        output.extend(data[palette : palette + 1024])
        spread = [
            sum(((x >> bit) & 1) << (2 * bit) for bit in range(9)) for x in range(size)
        ]
        output.extend(data[start + (a | (b << 1))] for b in spread for a in spread)

    gun_texture, gun_mesh = hand_prop(gun_library, b"sgun", packed)
    saw_texture, saw_mesh = hand_prop(gun_library, b"chsw", packed)
    output.extend(gun_texture)
    output.extend(saw_texture)

    display_groups = [*range(8), *range(14, min(group_count, 32 if royal else 28 if doom else 26 if tailored else 25 if revised else 27 if comics else 21 if smart else 20 if disc_head else 19))] if material_count >= 13 else range(8)
    for i in display_groups:
        record = group + 76 * i
        vertex_base = fx + 4 + 44 * word(record + 68)
        strip = struct.unpack_from(
            "<%dH" % word(record + 8), data, obj + 0xB4 + 2 * word(record + 16)
        )
        # Opposite-winding duplicate faces on the mantle and plate render
        # identically in the two-sided preview.
        triangles = list(
            dict.fromkeys(tuple(sorted(t)) for t in strip_triangles(strip))
        )
        used = sorted({k for triangle in triangles for k in triangle})
        remap = {v: k for k, v in enumerate(used)}
        output.extend(struct.pack("<II", len(used), len(triangles)))
        for k in used:
            v = VERTEX.unpack_from(data, vertex_base + 44 * k)
            joints = [
                JOINT[reg] if weight else 0 for reg, weight in zip(v[3:6], v[6:9])
            ]
            at = vertex_base + 44*k
            curl = tailored and i == 25 and data[at+18:at+20] == b'FC'
            output.extend(struct.pack("<8f3B3B2B", *v[:3], *v[9:14], *joints, *v[6:9],
                                      0xFC if curl else 0, data[at+23] if curl else 0))
        for t in triangles:
            output.extend(struct.pack("<3H", *(remap[k] for k in t)))
    output.extend(gun_mesh)
    output.extend(saw_mesh)
    for track in idle_tracks(data, fx + word(36)):
        output.extend(track)
    with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as handle:
        handle.write(output)
        tmp = Path(handle.name)
    try:
        os.replace(tmp, dest)
    finally:
        tmp.unlink(missing_ok=True)


if __name__ == "__main__":
    build(*map(Path, sys.argv[1:]))
