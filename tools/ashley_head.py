"""Fit the original playable Ashley head and her shoulder-length bob."""

import struct
import math
from build_ash_model import VERTEX, strip_triangles, subdivide

# Rectangles in Ashley's 1024-square albedo, with gutters for the mip chain.
BOOTS = (516, 708, 848, 1020)
BELT = (856, 708, 1020, 930)
SKIN = (856, 938, 1020, 1020)
HOLSTER = (324, 36, 836, 548)


def atlas_uv(rect, u, v):
    x, y, r, b = rect
    return (
        (x + (r - x) * max(0.0, min(1.0, u))) / 1024,
        (y + (b - y) * max(0.0, min(1.0, v))) / 1024,
    )


def build_original_head(ix, ox, fx, civilian, player):
    """Keep the original face and shape the hair curtain around the nape."""

    def word(section, at):
        return struct.unpack_from("<I", section, at)[0]

    def clamp(t):
        return max(0.0, min(1.0, t))

    obj = word(ix, 4 + 29 * 84 + 68)
    group = word(ox, obj) + 2 * 76
    stream = word(ox, group + 64)
    base = word(ox, stream + 8)
    start = word(ox, word(ox, stream + 4) + 4) + 44 * (base + word(ox, group + 68))
    ib = word(ox, word(ox, obj + 8) + 4) + 2 * word(ox, group + 16)
    strip = struct.unpack_from("<%dH" % word(ox, group + 8), ox, ib)
    verts, tris, cache = [], [], {}
    for tri in strip_triangles([i - base for i in strip]):
        corners = [VERTEX.unpack_from(fx, start + i * 44) for i in tri]
        ids = []
        for v in corners:
            x, y, z = v[:3]
            u, t = v[12:]
            # The underside of the jaw shares the hair's UV island. Keep its
            # original fit where it joins the chin and cheek.
            if z > 0 and abs(x) < 0.48:
                fall = clamp((10.82 - y) / 0.97) * clamp((u - 0.31) / 0.22) * clamp((t - 0.20) / 0.32)
                x *= 1 + 0.17 * fall
                z -= fall * 0.19
                y -= fall * (0.77 + 0.22 * clamp(abs(x) / 0.58))
            elif v[3] == -57 and u > 0.31 and t > 0.20:
                hair = clamp((u - 0.31) / 0.13) * clamp((t - 0.20) / 0.32)
                drop = clamp((10.94 - y) / 1.04)
                # Volume through the sides, turning back in at the blunt ends.
                roll = math.sin(math.pi * drop)
                x *= 1 + hair * (0.25 * roll + 0.055 * drop)
                z -= hair * (0.14 * roll + 0.15 * drop)
                y -= hair * drop * (0.29 + 0.08 * clamp(abs(x) / 0.60))
            source = {-60: 12, -57: 13}[v[3]]
            target = {12: 4, 13: 5}[source]
            if v[6:9] != (255, 0, 0):
                raise ValueError("Unexpected Ashley head weights")
            p = tuple(
                a + player[target][k] - civilian[source][k]
                for k, a in enumerate((x, y, z))
            )
            n = v[9:12]
            length = max(1e-8, math.hypot(*n))
            packed = VERTEX.pack(
                *p,
                -96 + 3 * target,
                -96,
                -96,
                255,
                0,
                0,
                *(a / length for a in n),
                u,
                t,
            )
            if packed not in cache:
                cache[packed] = len(verts)
                verts.append(packed)
            ids.append(cache[packed])
        if len(set(ids)) == 3:
            tris.append(tuple(ids))
    verts, strip = subdivide(verts, tris)
    return subdivide(verts, list(strip_triangles(strip)))
