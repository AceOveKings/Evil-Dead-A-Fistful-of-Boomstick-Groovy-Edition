"""Build the selectable outfits on the original skinned Xbox player rig.

Usage: python build_ash_costume.py ASH.XBD medieval-ash.dds AKT.XBD
The four retail materials, shadow mesh and CXBD animation data are preserved.
"""

from collections import Counter
import hashlib
import math
import os
from pathlib import Path
import struct
import sys
import tempfile

from build_ashley import build_ashley
import comic_costumes as comics
import doom_costume
from crystal_lake_mask import hockey_mask
from elm_street import trophy_mesh, trophy_material
from smart_uniform import uniform_mesh, slick_head
from build_ash_model import (
    EXPECTED as RETAIL_SHA,
    VERTEX,
    build as build_refined_ash,
    build_strip,
    strip_triangles,
)

SOURCE_SHA = "10a0ea92bcd9cc2f0a402460aef2674a0e31d88d2644c94c6be41a93eba220c7"
EARLIER_REFINED_SHA = "0b368a31d5cdd7a8b7d68788b590d7aa55fd869194033685433867f33db66e19"
TAU = 2 * math.pi
WRIST_SEAM_X = -3.68


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def write32(data, offset, value):
    struct.pack_into("<I", data, offset, value)


class Garments:
    def __init__(self):
        self.vertices = []
        self.triangles = []

    def vertex(self, pos, normal, tile, u, v, bones):
        weights = [(bone, w) for bone, w in bones if w > 0]
        total = sum(w for _, w in weights)
        shares = [round(w * 255 / total) for _, w in weights]
        shares[0] += 255 - sum(shares)
        ids = [bone for bone, _ in weights] + [-96] * (3 - len(weights))
        shares += [0] * (3 - len(shares))
        # Leave enough atlas gutter for the shoulder at oblique camera angles.
        uv = [
            (index + 0.024 + 0.952 * min(1, max(0, t))) * 0.5
            for index, t in zip(((tile or 0) % 2, (tile or 0) // 2), (u, v))
        ]
        if tile is None:
            uv = (u, v)
        length = max(1e-8, math.hypot(*normal))
        self.vertices.append(
            VERTEX.pack(*pos, *ids, *shares, *(n / length for n in normal), *uv)
        )
        return len(self.vertices) - 1

    def surface(self, columns, rows, sample, double_sided=False):
        grid = [
            [self.vertex(*sample(i / columns, j / rows)) for i in range(columns + 1)]
            for j in range(rows + 1)
        ]
        for j in range(rows):
            for i in range(columns):
                a, b = grid[j][i : i + 2]
                c, d = grid[j + 1][i : i + 2]
                for tri in ((a, c, b), (b, c, d)):
                    va, vb, vc = (VERTEX.unpack(self.vertices[k]) for k in tri)
                    e = [vb[k] - va[k] for k in range(3)]
                    f = [vc[k] - va[k] for k in range(3)]
                    cross = [
                        e[1] * f[2] - e[2] * f[1],
                        e[2] * f[0] - e[0] * f[2],
                        e[0] * f[1] - e[1] * f[0],
                    ]
                    if sum(x * y for x, y in zip(cross, va[9:12])) < 0:
                        tri = tuple(reversed(tri))
                    self.triangles.append(tri)
                    if double_sided:
                        self.triangles.append(tuple(reversed(tri)))

    def fit_body(self, source, triangles, part, leather=None, wrist_end=None):
        # Clip the original skin into adjacent panels. Both sides of every cut
        # interpolate the same positions and bone weights. No second surface
        # remains underneath a plate, even when the shotgun twists the spine.
        def mantle_distance(x, y, z):
            # The shoulder yoke is part of the skinned shirt and sleeves.
            # Its hem dips toward the sternum and rises over each upper arm.
            span = abs(x)
            hem = 9.05 + 0.14 * min(span, 1.1) + 0.50 * max(0, span - 0.98)
            rear = min(1.0, max(0.0, (-z - 0.25) / 0.45))
            front = max(0, min(1, (z + 0.22) / 0.48))
            # Lower the cloth across the clavicles, tapering back to the
            # shoulder cap before the sleeve. The steel ends below this hem.
            coverage = (0.31 + 0.08 * min(span, 1)) * max(0, min(1, (1.54 - span) / 0.45))
            # Wrap the shoulder cloth below the panel attachment on the rear
            # of both sleeves, including the arm lifted to hold the shotgun.
            upper_arm = min(1, max(0, (1.88-span)/0.36))
            return y - hem - 1.55 * max(0, span - 1.40) + rear * (0.42 + 0.37*upper_arm) + front * coverage

        if part == "torso":

            def distances(x, y, z):
                return (z + 0.40, y - (7.36 + 0.19 * abs(x)), 9.20 - 0.27 * abs(x) - y, mantle_distance(x, y, z))
        elif part == "sleeve":

            def distances(x, y, z):
                return (abs(x) - 2.66, mantle_distance(x, y, z), WRIST_SEAM_X - x)
        else:

            def distances(x, y, z):
                return (z + 0.51, y - 1.05, 4.32 - y, y - 3.61)

        def interpolate(a, b, f):
            return tuple(x + (y - x) * f for x, y in zip(a, b))

        lookup = {}
        for tri in triangles:
            vertices = [source[i] for i in tri]
            cuts = [distances(*p[:3]) for p in vertices]
            pieces = [([(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)], ())]
            for values in zip(*cuts):
                next_pieces = []
                for polygon, flags in pieces:
                    d = [sum(x * y for x, y in zip(w, values)) for w in polygon]
                    if min(d) >= -1e-8 or max(d) <= 1e-8:
                        next_pieces.append((polygon, flags + (max(d) > 1e-8,)))
                        continue
                    positive, negative = [], []
                    for i, cur in enumerate(polygon):
                        j = i - 1
                        if d[j] * d[i] < -1e-16:
                            mid = interpolate(polygon[j], cur, d[j] / (d[j] - d[i]))
                            positive.append(mid)
                            negative.append(mid)
                        if d[i] >= -1e-8:
                            positive.append(cur)
                        if d[i] <= 1e-8:
                            negative.append(cur)
                    for region, flag in ((positive, True), (negative, False)):
                        if len(region) >= 3:
                            next_pieces.append((region, flags + (flag,)))
                pieces = next_pieces
            for polygon, flags in pieces:
                if part == "torso":
                    tile = 1 if flags[3] else (0 if all(flags[:3]) else 3)
                elif part == "sleeve":
                    tile = 1 if flags[1] else (2 if flags[0] else 3)
                else:
                    tile = 2 if all(flags[:3]) else None
                mesh = self if tile is not None else leather
                if part == "sleeve" and flags[2]:
                    mesh = wrist_end
                out = []
                for weights in polygon:

                    def mix(j):
                        return sum(w * p[j] for w, p in zip(weights, vertices))

                    x, y, z = (mix(j) for j in range(3))
                    nx, ny, nz = (mix(j) for j in range(9, 12))
                    blend = Counter()
                    for w, p in zip(weights, vertices):
                        for bone, share in zip(p[3:6], p[6:9]):
                            blend[bone] += share * w
                    bones = sorted(
                        blend.items(), key=lambda item: (-round(item[1], 6), item[0])
                    )[:3]
                    if part in ("torso", "sleeve"):
                        # Taper the hammered chest to the original neck seam.
                        # Use the same displacement across the shirt/sleeve seam.
                        edge = min(1, max(0, (y - 7.12) / 0.36), max(0, (9.02 - y) / 0.34))
                        z += 0.13 * edge * max(0, min(1, (z + 0.04) / 0.65))
                    if tile == 1:
                        u = 0.5 + x / 3.5
                        v = 0.20 + 0.42 * (9.8 - y) + 0.12 * z
                        # Carry the same fabric across the back seam.
                        rear = max(0, min(1, (-z - 0.36) / 0.32))
                        u += rear * (0.5 + 0.43 * x / 0.80 - u)
                        v += rear * (0.22 + (8.96 - y) * 0.13 - v)
                    elif part == "torso":
                        # A shallow convex hammer-formed chest. The lower edge
                        # turns continuously into the waistband and the sides.
                        u = 0.5 + x / 2.36
                        if tile == 0:
                            v = (9.20 - 0.27 * abs(x) - y) / (1.84 - 0.46 * abs(x))
                        else:
                            v = (9.76 - y) / 2.8
                    elif part == "sleeve":
                        u = 0.5 + (z + 0.23) / 1.18
                        v = (abs(x) - (2.66 if tile == 2 else 0.88)) / (
                            1.72 if tile == 2 else 1.78
                        )
                    else:
                        # Carry the knee ridge into the greave without stacked
                        # shells over the trousers. Keep the original leather UVs.
                        z += (
                            0.10
                            * max(0, 1 - abs(y - 3.92) / 0.64)
                            * max(0, min(1, (z + 0.5) / 0.8))
                        )
                        if tile is None:
                            u, v = mix(12), mix(13)
                        else:
                            center = math.copysign(0.82 + 0.14 * (4 - y), x)
                            u = 0.5 + (x - center) / 1.20
                            v = (
                                (4.32 - y) / 3.27
                                if not flags[3]
                                else 0.12 + (4.32 - y) * 0.78
                            )
                    # Share vertices within each UV island, including split edges.
                    key = (
                        mesh,
                        tile,
                        tuple(round(t, 6) for t in (x, y, z, nx, ny, nz, u, v)),
                        tuple((b, round(w, 5)) for b, w in bones),
                    )
                    if key not in lookup:
                        lookup[key] = mesh.vertex(
                            (x, y, z), (nx, ny, nz), tile, u, v, bones
                        )
                    out.append(lookup[key])
                for i in range(1, len(out) - 1):
                    sub = (out[0], out[i], out[i + 1])
                    if len(set(sub)) == 3:
                        mesh.triangles.append(sub)

    def cape(self):
        # The yoke is sewn into the torso and sleeves. Attach the
        # back panel to its actual triangles, using their joint weights.
        body = [VERTEX.unpack(p) for p in self.vertices]
        yoke = [
            tuple(body[i] for i in tri) for tri in self.triangles
            if all(body[i][12] > 0.5 and body[i][13] < 0.5 for i in tri)
        ]

        def rear_attachment(x, y):
            hits = []
            for tri in yoke:
                a, b, c = tri
                bx, by = b[0] - a[0], b[1] - a[1]
                cx, cy = c[0] - a[0], c[1] - a[1]
                det = bx * cy - by * cx
                if abs(det) < 1e-9:
                    continue
                dx, dy = x - a[0], y - a[1]
                wb = (dx * cy - dy * cx) / det
                wc = (bx * dy - by * dx) / det
                bary = (1 - wb - wc, wb, wc)
                if min(bary) >= -1e-6:
                    hits.append((sum(w * p[2] for w, p in zip(bary, tri)), tri, bary))
            if not hits:
                raise ValueError(f"Cape attachment misses the shoulder at {x:.3f}, {y:.3f}")
            z, tri, bary = min(hits, key=lambda hit: hit[0])
            weights = Counter()
            for p, factor in zip(tri, bary):
                for bone, share in zip(p[3:6], p[6:9]):
                    weights[bone] += max(0, factor) * share
            normal = tuple(sum(w * p[k] for w, p in zip(bary, tri)) for k in (9, 10, 11))
            atlas_u, atlas_v = (sum(w * p[k] for w, p in zip(bary, tri)) for k in (12, 13))
            uv = ((2 * atlas_u - 1.024) / 0.952, (2 * atlas_v - 0.024) / 0.952)
            return (x, y, z), weights.most_common(3), normal, uv

        # Support the cloth across the shoulder blades. Anchoring the free
        # panel at the arm joints makes the top corners turn inward on aiming.
        columns, rows = 20, 10
        pins = []
        for i in range(columns + 1):
            side = 2 * i / columns - 1
            pins.append(rear_attachment(0.94 * side, 9.11 + 0.06 * side * side))

        def drape(u, v):
            pinned, weights, seam_normal, seam_uv = pins[round(u * columns)]
            side = 2 * u - 1
            reach = min(1.0, v / 0.32)
            ease = reach * reach * (3 - 2 * reach)
            x = side * (0.94 + 0.72 * v + 0.16 * math.sin(math.pi * v))
            y = pinned[1] * (1 - v) + (3.22 + 0.14 * side * side) * v
            # Two shallow flutes run downward. Keep the upper back smooth
            # and let the movement of the mesh supply the changing shadows.
            fold = math.cos(TAU * side)
            hem_z = -1.48 - 0.76 * v - 0.19 * v**3 + 0.09 * side * side + 0.075 * v * fold
            # Negative Z is outward on the back. Sew just above the yoke
            # surface, then let the panel clear the shoulder blades and calf.
            z = (pinned[2] - 0.044) * (1 - ease) + hem_z * ease
            # The raised-arm fidget carries the shoulder blade rearward. Leave
            # enough slack there while keeping the stitched row fixed to the yoke.
            slack = min(1, v / 0.16)
            z -= 0.55 * slack**2 * (3-2*slack) * max(0, 1-v/0.88) * (0.68+0.32*side**2)
            pin_weight = max(0, 1 - v / 0.25) ** 2
            total = sum(n for _, n in weights)
            blend = Counter({bone: w * pin_weight / total for bone, w in weights})
            chest = (1 - v) ** 2
            hip = v * v
            blend[-87] += (1 - pin_weight) * chest
            blend[-90] += (1 - pin_weight) * (1 - chest - hip)
            blend[0] += (1 - pin_weight) * hip
            # Match the weave and surface lighting sampled on the yoke.
            # Fade into the freely hanging cloth over the first three rows.
            transition = min(1.0, v / 0.30)
            transition = transition * transition * (3 - 2 * transition)
            lower_normal = (0.14 * side - 0.22 * v * math.sin(TAU * side), 0.08, -1)
            normal = tuple(a + transition * (b - a) for a, b in zip(seam_normal, lower_normal))
            fabric_u = seam_uv[0] + transition * (0.5 + 0.43 * side - seam_uv[0])
            fabric_v = seam_uv[1] + transition * (0.22 - seam_uv[1]) + 0.72 * v
            return (x, y, z), normal, 1, fabric_u, fabric_v, blend.most_common(3)

        first = len(self.vertices)
        self.surface(columns, rows, drape, True)
        # Keep an unreferenced bind-pose grid beside the drawable grid. The
        # animator samples it every frame, including after toggling or reloading.
        self.vertices.extend(self.vertices[first:])
        footer = bytearray(self.vertices[-1])
        struct.pack_into("<4sHH", footer, 12, b"CAPE", columns + 1, rows + 1)
        self.vertices[-1] = bytes(footer)


def sword_hand(wrist_end):
    """The cuff and blade share the retail chainsaw wrist socket (joint 30)."""
    mesh = Garments()

    def vertex(span, height, length, normal, stain, bones=((-3, 255),)):
        # Prop space is reflected about the bind wrist. Positive length points
        # out of the forearm. Palette coordinates stay inside one metal band.
        x, y, z = normal
        return mesh.vertex(
            (-4.1625 - length, 9.0425 + height, -0.1975 - span),
            (-z, y, -x),
            None,
            (stain + 0.5) / 8,
            0.5,
            bones,
        )

    def bands(rings, angles):
        for (h0, w0, t0, tint), (h1, w1, t1, _) in zip(rings, rings[1:]):
            for a, b in zip(angles, angles[1:] + angles[:1]):

                def point(angle, width, thickness, length):
                    nx, ny = math.cos(angle), math.sin(angle)
                    return vertex(width * nx, thickness * ny, length, (nx, ny, 0), tint)

                q = (
                    point(a, w0, t0, h0),
                    point(b, w0, t0, h0),
                    point(b, w1, t1, h1),
                    point(a, w1, t1, h1),
                )
                mesh.triangles.extend(((q[0], q[2], q[1]), (q[0], q[3], q[2])))

    # Sew the cuff to the exact cut edge. Both materials share the native
    # forearm/wrist joint weights here, even during a bent-wrist idle.
    seam = {}
    for packed in wrist_end.vertices:
        p = VERTEX.unpack(packed)
        if abs(p[0] - WRIST_SEAM_X) < 0.00001:
            seam[tuple(round(v, 6) for v in p[:3])] = p

    def angle(p):
        return math.atan2(p[1] - 9.0425, -0.1975 - p[2]) % TAU

    edge = sorted(seam.values(), key=angle)
    if len(edge) < 8:
        raise ValueError("Incomplete sword socket contour")
    angles = [angle(p) for p in edge]
    seam_length = -4.1625 - WRIST_SEAM_X
    previous = []
    for p in edge:
        skin = [(b, w) for b, w in zip(p[3:6], p[6:9]) if w]
        previous.append(mesh.vertex(p[:3], p[9:12], None, 4.5 / 8, 0.5, skin))
    for distance, blend, width, height, tint in (
        (0.06, 0.10, 0.54, 0.49, 5),
        (0.13, 0.28, 0.52, 0.47, 4),
        (0.40, 0.78, 0.47, 0.43, 3),
        (0.63, 1.0, 0.46, 0.43, 3),
    ):
        current = []
        for p, a in zip(edge, angles):
            nx, ny = math.cos(a), math.sin(a)
            bulge = 0.025 if distance < 0.14 else 0
            span = (-0.1975 - p[2]) * (1 - blend) + nx * (width * blend + bulge)
            rise = (p[1] - 9.0425) * (1 - blend) + ny * (height * blend + bulge)
            weights = Counter({b: w * (1 - blend) for b, w in zip(p[3:6], p[6:9]) if w})
            weights[-3] += 255 * blend
            current.append(
                vertex(
                    span,
                    rise,
                    seam_length + distance,
                    (nx, ny, 0),
                    tint,
                    weights.items(),
                )
            )
        for i in range(len(edge)):
            j = (i + 1) % len(edge)
            mesh.triangles.extend(
                (
                    (previous[i], current[j], previous[j]),
                    (previous[i], current[i], current[j]),
                )
            )
        previous = current
    bands(
        [
            (seam_length + 0.63, 0.46, 0.43, 3),
            (0.19, 0.45, 0.40, 4),
            (0.25, 0.43, 0.37, 3),
            (0.46, 0.34, 0.30, 2),
            (0.49, 0.38, 0.33, 4),
            (0.58, 0.38, 0.33, 3),
            (0.78, 0.30, 0.23, 5),
            (0.82, 0.29, 0.19, 2),
            (0.82, 0.01, 0.01, 2),
        ],
        angles,
    )

    # The comic has a raised catch over the blade mouth. Its arched tongue
    # starts on the front collar and leaves a narrow slot above the blade.
    def clip_point(u, v, lower):
        angle = (u - 0.5) * math.pi * 0.90
        crown = max(0, math.cos(angle))
        width = 0.378 - 0.034 * v
        rise = 0.328 + 0.050 * math.sin(math.pi * v) - 0.027 * v
        if lower:
            width -= 0.026
            rise -= 0.026
        span = width * math.sin(angle)
        height = rise * math.cos(angle)
        length = 0.58 + v * (0.19 + 0.28 * crown)
        normal = (0.6 * math.sin(angle), math.cos(angle), 0.09)
        if lower:
            normal = tuple(-n for n in normal)
        return vertex(
            span, height, length, normal, 3 if lower else (5 if v > 0.8 else 4)
        )

    def quad(a, b, c, d):
        # The lip has visible inner faces from both sides of the sword.
        for tri in ((a, b, c), (a, c, d)):
            mesh.triangles.extend((tri, tuple(reversed(tri))))

    layers = [
        [[clip_point(i / 12, j / 4, under) for i in range(13)] for j in range(5)]
        for under in (False, True)
    ]
    for surface in layers:
        for j in range(4):
            for i in range(12):
                quad(
                    surface[j][i],
                    surface[j][i + 1],
                    surface[j + 1][i + 1],
                    surface[j + 1][i],
                )
    outer, inner = layers
    for i in range(12):
        quad(outer[-1][i], outer[-1][i + 1], inner[-1][i + 1], inner[-1][i])
    for j in range(4):
        for i in (0, 12):
            quad(outer[j][i], outer[j + 1][i], inner[j + 1][i], inner[j][i])

    # The tapered cutting edges, recessed channel and central ridge carry
    # independent facet normals and hues on both faces of the blue steel.
    offsets = (-1, -0.74, -0.23, 0, 0.23, 0.74, 1)
    relief = (0, 0.51, 0.79, 1, 0.79, 0.51, 0)
    tints = (6, 5, 3, 4, 5, 7)
    rings = (
        (0.57, 0.195, 0.12),
        (0.86, 0.315, 0.14),
        (1.21, 0.34, 0.145),
        (3.53, 0.245, 0.10),
        (4.08, 0.19, 0.08),
        (4.40, 0.095, 0.045),
        (4.58, 0, 0),
    )
    for face in (-1, 1):
        for (a, wa, ta), (b, wb, tb) in zip(rings, rings[1:]):
            for k, tint in enumerate(tints):
                slope = (
                    (relief[k + 1] - relief[k])
                    * ta
                    / max(0.001, (offsets[k + 1] - offsets[k]) * wa)
                )
                normal = (-slope, face, 0.03)

                def point(j, length, w, t):
                    return vertex(
                        w * offsets[j], face * t * relief[j], length, normal, tint
                    )

                q = (
                    point(k, a, wa, ta),
                    point(k + 1, a, wa, ta),
                    point(k + 1, b, wb, tb),
                    point(k, b, wb, tb),
                )
                for tri in ((q[0], q[1], q[2]), (q[0], q[2], q[3])):
                    mesh.triangles.append(tri if face > 0 else tuple(reversed(tri)))
    return mesh


def sword_material():
    # Eight horizontal swatches in Morton order, with mipmaps for distance.
    colors = [(33,42,53),(61,74,89),(87,103,123),(128,149,175),
              (164,185,208),(184,205,231),(117,171,234),(219,236,255)]
    palette = bytes(v for r,g,b in colors for v in (b,g,r,255)) + bytes(248*4)
    texels = bytearray()
    for size in (64,32,16,8):
        for address in range(size*size):
            x = sum(((address >> (2*k)) & 1) << k for k in range(6))
            texels.append(x*8//size)
    return texels,palette


def subset(vertices, triangles):
    used = sorted({i for tri in triangles for i in tri})
    local = {original: i for i, original in enumerate(used)}
    return [VERTEX.pack(*vertices[i]) for i in used], build_strip(
        [tuple(local[i] for i in tri) for tri in triangles]
    )


def indexed_texture(path, base_size, *, soften_cloth=False, trouser_wrap=False):
    # Read the authored indexed DDS and swizzle its seven mips for the Xbox.
    dds = path.read_bytes()
    sizes = [base_size >> level for level in range(7)]
    pixels = 128 + 256 * 4
    if (
        len(dds) != pixels + sum(size * size for size in sizes)
        or dds[:4] != b"DDS "
        or u32(dds, 12) != base_size
        or u32(dds, 16) != base_size
        or u32(dds, 28) != 7
        or u32(dds, 80) != 0x20
        or u32(dds, 88) != 8
    ):
        raise ValueError(f"{path}: expected {base_size} x {base_size} P8 DDS with seven mip levels")
    palette = list(struct.iter_unpack("4B", dds[128:pixels]))
    bgra = bytes(value for r, g, b, a in palette for value in (b, g, r, a))
    levels = []
    for size in sizes:
        levels.append(dds[pixels : pixels + size * size])
        pixels += size * size
    # The authored cloth has directional shadows baked into its diffuse map.
    # Remove their broad contrast with the existing low-pass mip, retaining
    # its weave and palette. Do this only inside the cloth tile, at every mip.
    if soften_cloth:
        colors = sorted(set(levels[0][y * 512 + x] for y in range(4, 242)
                            for x in range(260, 508)))
        red_ramp = [min(colors, key=lambda i: sum(
            (a - b) ** 2 for a, b in zip(palette[i][:3], (r, r * 0.405, r * 0.33))
        )) for r in range(256)]
    data = bytearray()
    for level, size in enumerate(sizes):
        linear = bytearray(levels[level])
        if trouser_wrap:
            # Lay the disc-size front trouser painting around each leg. Skip the
            # illustrated belt and center gap; the model already has its own belt.
            half=size//2
            columns=[]
            for x in range(half):
                ring=(x+.5)/half
                u=.46-.81*ring if ring<.5 else .95-.81*(ring-.5)
                columns.append(min(half-1,round(u*(half-1))))
            for y in range(half):
                source=(half+round((.074+.89*y/max(1,half-1))*(half-1)))*size
                target=(half+y)*size
                linear[target:target+half]=bytes(levels[level][source+x] for x in columns)
        if soften_cloth:
            half = size // 2
            coarse = max(level, 4)
            low = levels[coarse]
            low_size = sizes[coarse]
            def coarse_sample(coord):
                t = max(0, min(low_size // 2 - 1, (coord + 0.5) * low_size / size - 0.5))
                a = int(t)
                return a, min(low_size // 2 - 1, a + 1), t - a
            axes = [coarse_sample(x) for x in range(half)]
            for y, (y0, y1, fy) in enumerate(axes):
                for x, (x0, x1, fx) in enumerate(axes):
                    p0, p1 = y0 * low_size + low_size // 2, y1 * low_size + low_size // 2
                    top = (1-fx) * palette[low[p0+x0]][0] + fx * palette[low[p0+x1]][0]
                    bottom = (1-fx) * palette[low[p1+x0]][0] + fx * palette[low[p1+x1]][0]
                    r = palette[linear[y * size + half + x]][0]
                    shade = top + (bottom - top) * fy
                    cloth = round(85 + 0.22 * (r - 78) + 0.72 * (r - shade))
                    linear[y * size + half + x] = red_ramp[max(0, min(255, cloth))]
        spread = [
            sum(((n >> bit) & 1) << (2 * bit) for bit in range(9)) for n in range(size)
        ]
        tiled = bytearray(size * size)
        for y in range(size):
            for x in range(size):
                tiled[spread[x] | (spread[y] << 1)] = linear[y * size + x]
        data.extend(tiled)
    return data, bgra


def bc1_texture(path, size, levels):
    dds = path.read_bytes()
    payload_size = sum(max(1, (size >> n) // 4) ** 2 * 8 for n in range(levels))
    if (dds[:4] != b"DDS " or dds[84:88] != b"DXT1"
            or struct.unpack_from("<2I", dds, 12) != (size, size)
            or u32(dds, 28) != levels or len(dds) != 128 + payload_size):
        raise ValueError(f"{path}: invalid BC1 texture or mip chain")
    return dds[128:], None


def build(source, atlas, destination, crowd=None, disc_ash=None):
    if crowd is None:
        crowd = source.parent / "Male" / "Male.XBD"
    raw = source.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if digest == RETAIL_SHA:
        with tempfile.TemporaryDirectory(prefix="evil-dead-wardrobe-") as directory:
            refined = Path(directory) / "AHD.XBD"
            build_refined_ash(source, refined)
            return build(refined, atlas, destination, crowd, source)
    if digest == EARLIER_REFINED_SHA:
        retail = source.with_name("ASH.XBD")
        if retail.is_file() and hashlib.sha256(retail.read_bytes()).hexdigest() == RETAIL_SHA:
            return build(retail, atlas, destination, crowd)
    if digest not in (SOURCE_SHA, EARLIER_REFINED_SHA):
        raise ValueError(
            "Expected the supported retail Ash model or its refined version"
        )
    header = bytearray(raw[:40])
    at = 40
    parts = []
    for length in struct.unpack_from("<5I", header, 20):
        parts.append(bytearray(raw[at : at + length]))
        at += length
    ix, ox, rx, tx, fx = parts
    groups = u32(ox, 4)
    stream = u32(ox, 20)
    secondary = u32(ox, 0x60)
    first_count = u32(ox, stream + 12)
    shirt = groups + 3 * 76

    def mesh(group):
        rec = groups + 76 * group
        base = u32(ox, rec + 68)
        verts = [
            VERTEX.unpack_from(fx, 4 + i * 44)
            for i in range(base, base + u32(ox, rec + 4))
        ]
        strip = struct.unpack_from(
            "<%dH" % u32(ox, rec + 8), ox, 0xB4 + 2 * u32(ox, rec + 16)
        )
        return verts, list(strip_triangles(strip))

    torso, torso_tri = mesh(3)
    legs, leg_tri = mesh(0)
    arms, arm_tri = mesh(1)
    pants = [tri for tri in leg_tri if all(legs[i][1] < 7.06 for i in tri)]
    hands = []
    stump = []
    sleeves = []
    for tri in arm_tri:
        x = sum(arms[i][0] for i in tri) / 3
        if x < -4.18:
            stump.append(tri)
        elif x > 4.32:
            hands.append(tri)
        else:
            sleeves.append(tri)
    costume = Garments()
    leather = Garments()
    wrist_end = Garments()
    costume.fit_body(torso, torso_tri, "torso")
    costume.fit_body(arms, sleeves, "sleeve", wrist_end=wrist_end)
    costume.fit_body(legs, pants, "trousers", leather)
    costume.cape()
    blade = sword_hand(wrist_end)
    meshes = [
        (costume.vertices, build_strip(costume.triangles), len(rx)),
        (leather.vertices, build_strip(leather.triangles), u32(ox, groups + 24)),
        (*subset(arms, hands), u32(ox, groups + 76 + 24)),
        (blade.vertices, build_strip(blade.triangles), len(rx) + 80),
        (*subset(arms, stump), u32(ox, groups + 76 + 24)),
        (wrist_end.vertices, build_strip(wrist_end.triangles), len(rx)),
    ]
    ashley_groups = build_ashley(crowd, raw[at:], [mesh(i) for i in range(4)])
    for i, (verts, strip) in enumerate(ashley_groups):
        meshes.append((verts, strip, len(rx) + (6+i)*80))
    meshes.append((*hockey_mask(*mesh(2), raw[at:]), len(rx) + 9*80))
    meshes.append((*trophy_mesh(), len(rx) + 10*80))
    # Keep the disc head on the same player rig for live changes to artwork quality.
    disc_path = disc_ash or source.with_name("ASH.XBD")
    if disc_path.is_file():
        disc = disc_path.read_bytes()
        if hashlib.sha256(disc).hexdigest() != RETAIL_SHA:
            raise ValueError("Expected the original Ash package for the standard head")
        obj = 40 + u32(disc,20)
        rec = obj + u32(disc,obj+4) + 2*76
        vertices = obj + sum(struct.unpack_from("<3I",disc,24)) + 4 + 44*u32(disc,rec+68)
        head = [disc[vertices+i*44:vertices+(i+1)*44] for i in range(u32(disc,rec+4))]
        strip = struct.unpack_from(f"<{u32(disc,rec+8)}H",disc,obj+0xb4+2*u32(disc,rec+16))
        meshes.append((head,strip,u32(ox,groups+2*76+24)))
        meshes.append((*uniform_mesh((legs,leg_tri),(arms,arm_tri),(torso,torso_tri)),len(rx)+11*80))
        for i, kind in enumerate(("jacket","king","president")):
            meshes.append((*comics.male(kind,(legs,leg_tri),(arms,arm_tri),(torso,torso_tri)),len(rx)+(12+i)*80))
        meshes.append((*comics.hand_weapon(disc_path.parents[1]/"gfx/Guns.xmf"),len(rx)+15*80))
        meshes.append((*slick_head(*mesh(2)),len(rx)+16*80))
        for verts, strip in doom_costume.build((legs,leg_tri),(arms,arm_tri),(torso,torso_tri)):
            meshes.append((verts,strip,len(rx)+17*80))
        import regal_costume
        for verts,strip in regal_costume.build():
            meshes.append((verts,strip,len(rx)+18*80))
        for slot,prop in enumerate((b"chsw",b"sgun"),19):
            meshes.append((*comics.hand_weapon(disc_path.parents[1]/"gfx/Guns.xmf",prop),len(rx)+slot*80))
    ib = b"".join(
        struct.pack("<%dH" % len(indices), *indices) for _, indices, _ in meshes
    )
    extra_vertices = b"".join(b"".join(verts) for verts, _, _ in meshes)
    count = len(extra_vertices) // 44
    # Expand the primary inline strip and its contiguous submesh table.
    # The secondary object's shadow uses absolute indices into the shared VB.
    deadite_parts = ("boots", "arms", "face", "shirt")
    group_count = 4 + len(meshes) + len(deadite_parts)
    table_bytes = (group_count - 4) * 76
    grow = ((len(ib) + table_bytes + 127) // 128) * 128
    gap = grow - table_bytes
    secondary_ib = u32(ox, 0xAC)
    shadow = u32(ox, 0x50)
    n = u32(ox, shadow + 8)
    ids = struct.unpack_from("<%dH" % n, ox, secondary_ib)
    struct.pack_into("<%dH" % n, ox, secondary_ib, *(i + count for i in ids))
    extra = bytearray()
    next_vertex = first_count
    next_index = u32(ox, 16) // 2
    for verts, indices, material in meshes:
        record = bytearray(ox[shirt : shirt + 76])
        for word, value in (
            (1, len(verts)),
            (2, len(indices)),
            (4, next_index),
            (6, material),
            (16, stream + grow),
            (17, next_vertex),
        ):
            write32(record, word * 4, value)
        xyz = [VERTEX.unpack(p)[:3] for p in verts]
        low = list(map(min, zip(*xyz)))
        high = list(map(max, zip(*xyz)))
        struct.pack_into(
            "<9f", record, 28, *low, *high, *[(a + b) / 2 for a, b in zip(low, high)]
        )
        bounds = struct.unpack_from("<6f", ox, 40)
        struct.pack_into(
            "<6f", ox, 40, *map(min, bounds[:3], low), *map(max, bounds[3:], high)
        )
        extra.extend(record)
        next_vertex += len(verts)
        next_index += len(indices)
    # Deadite Ash shares the four original strips and skinning weights. Only
    # the material references differ, so no second vertex buffer is needed.
    deadite_records = bytearray()
    for i in range(len(deadite_parts)):
        original = groups + i * 76
        record = bytearray(ox[original:original + 76])
        write32(record, 24, len(rx) + (2 + i) * 80)
        write32(record, 64, u32(record, 64) + grow)
        deadite_records.extend(record)
    # Original, Medieval and Deadite group IDs are stable across package versions.
    extra[6*76:6*76] = deadite_records
    struct.pack_into("<H", ox, 8, group_count)
    write32(ox, 4, groups + gap)
    write32(ox, 16, u32(ox, 16) + len(ib))
    write32(ox, 20, stream + grow)
    write32(ox, 0x50, shadow + grow)
    write32(ox, 0x60, secondary + grow)
    write32(ox, 0xAC, secondary_ib + gap)
    for i in range(5):
        p = groups + i * 76 + 64
        write32(ox, p, u32(ox, p) + grow)
    for p in (stream, secondary):
        write32(ox, p + 4, u32(ox, p + 4) + grow)
    write32(ox, stream + 12, first_count + count)
    write32(ox, secondary + 8, first_count + count)
    ox[shadow:shadow] = extra
    # The old stream may already contain padding before the shadow indices.
    end = 0xB4 + u32(ox, 16) - len(ib)
    ox[end:end] = ib + bytes(gap - len(ib))
    tex_start = u32(tx, 0x48)
    newfx = (
        fx[: 4 + first_count * 44]
        + extra_vertices
        + fx[4 + first_count * 44 : tex_start]
    )
    newfx.extend(bytes(-(len(newfx) - tex_start) % 128))
    fx_shift = len(newfx) - tex_start
    newfx.extend(fx[tex_start:])
    def add_texture(tag, image, fmt, source_material):
        pixels, palette = image
        newfx.extend(bytes(-len(newfx) % 128))
        offset = len(newfx)
        newfx.extend(pixels)
        if palette is None:
            return tag, offset, None, fmt, source_material
        newfx.extend(bytes(-len(newfx) % 64))
        pal_at = len(newfx)
        newfx.extend(palette)
        return tag, offset, pal_at, fmt, source_material

    additions = [
        add_texture(b"AKNT", indexed_texture(atlas, 512, soften_cloth=True), 0x09970B29, 4),
        add_texture(b"ASWD", sword_material(), 0x06640B29, 4),
    ]
    for i, part in enumerate(deadite_parts):
        texture = indexed_texture(atlas.with_name(f"deadite-{part}.dds"), 256)
        additions.append(add_texture((b"DBTS", b"DARM", b"DFCE", b"DSHT")[i],
                                     texture, 0x08870B29, u32(ox, groups + gap + i * 76 + 24)))

    additions.extend((
        add_texture(b"AKCL", indexed_texture(atlas.with_name("ashley-outfit.dds"), 512, trouser_wrap=True), 0x09970B29, 4),
        # Retain wardrobe slot tags used by the game to detect this costume.
        add_texture(b"AKFC", bc1_texture(atlas.with_name("ashley-body.dds"), 1024, 7), 0x0AA70C29, 4),
        add_texture(b"AKTR", indexed_texture(atlas.with_name("ashley-face.dds"), 256), 0x08870B29, 4),
        add_texture(b"JMSK", indexed_texture(atlas.with_name("crystal-mask.dds"), 256), 0x08870B29, 4),
        add_texture(b"ELMS", trophy_material(), 0x07750B29, 4),
    ))

    if disc_path.is_file():
        additions.append(add_texture(b"SMRT",indexed_texture(atlas.with_name("smart-uniform.dds"),512),0x09970B29,4))
        for tag, name, size in ((b"XJKT","jacket",256),(b"KING","king",256),
                                (b"PREZ","president",256),(b"CSIL","silver",128)):
            additions.append(add_texture(tag,indexed_texture(atlas.with_name(f"comic-{name}.dds"),size),
                                         0x08870B29 if size==256 else 0x07770B29,4))
        additions.append(add_texture(b"SMHD",indexed_texture(atlas.with_name("smart-head.dds"),128),
                                     0x07770B29,u32(ox,groups+gap+2*76+24)))
        additions.append(add_texture(b"DOOM",indexed_texture(atlas.with_name("comic-doom.dds"),512),
                                     0x09970B29,4))

        for tag,name,size,fmt in ((b"REGL","mantle",512,0x09970B29),
                                  (b"GSAW","saw",256,0x08870B29),
                                  (b"GGUN","gun",128,0x07770B29)):
            additions.append(add_texture(tag,indexed_texture(atlas.with_name(f"royal-{name}.dds"),size),fmt,4))

    entries, descs, pals = bytearray(), bytearray(), bytearray()
    count_materials = 4 + len(additions)
    descriptors = 4 + count_materials * 16
    palettes = descriptors + count_materials * 20
    for i in range(count_materials):
        tag = additions[i - 4][0] if i >= 4 else b"xxxx"
        palette_entry = palettes + i * 12
        if i < 4:
            desc = bytearray(tx[0x44 + i * 20 : 0x58 + i * 20])
            pal = bytearray(tx[0x94 + i * 12 : 0xA0 + i * 12])
            write32(desc, 4, u32(desc, 4) + fx_shift)
            write32(pal, 4, u32(pal, 4) + fx_shift)
        else:
            _, start, pal_at, fmt, source_material = additions[i - 4]
            desc = struct.pack("<5I", 0x40001, start, 0, fmt, 0)
            if pal_at is None:
                palette_entry = 0xFFFFFFFF
                pal = bytes(12)
            else:
                pal = struct.pack("<3I", 0x30001, pal_at, 0)
            material = bytearray(rx[source_material:source_material + 80])
            write32(material, 8, 4+i*16)
            struct.pack_into("<H", material, 56, i)
            rx.extend(material)
        entries.extend(struct.pack("<3I4s", 1, descriptors + i * 20, palette_entry, tag))
        descs.extend(desc)
        pals.extend(pal)
    tx = b"TXMF" + entries + descs + pals
    struct.pack_into("<7I", header, 12, count_materials, count_materials, len(ix), len(ox), len(rx), len(tx), len(newfx))
    package = b"".join((header, ix, ox, rx, tx, newfx, raw[at:]))
    if destination.exists():
        prior = destination.read_bytes()
        if prior == package:
            return
        prior_tex = 40 + sum(struct.unpack_from("<3I", prior, 20)) if len(prior) >= 40 else 0
        if not (prior.startswith(b"XMF1") and prior[prior_tex+80:prior_tex+84] == b"AKNT"):
            raise ValueError("Refusing to replace an unrelated model")
    with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as tmp:
        temp = Path(tmp.name)
        tmp.write(package)
    try:
        os.replace(temp, destination)
    finally:
        temp.unlink(missing_ok=True)
    print(
        "Wardrobe additions:",
        count,
        "vertices,",
        group_count,
        "total draw groups;",
        len(package),
        "package bytes",
    )


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    build(*map(Path, sys.argv[1:]))
