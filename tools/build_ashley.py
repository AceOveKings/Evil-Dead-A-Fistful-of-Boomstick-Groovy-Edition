"""Fit Ashley K. Williams to the player's 40-joint skeleton and weapon sockets."""

from collections import Counter
from functools import lru_cache
import hashlib
import heapq
import math
import struct
from ashley_head import atlas_uv, build_original_head, BELT, BOOTS, HOLSTER, SKIN
from build_ash_model import VERTEX, strip_triangles, subdivide

CROWD_DIGEST = "13ab9c44b22a8021d72ca905f04030f8e835255b97d53121677cba58883eb37c"
REGISTERS = (*range(-96, -39, 3), *range(-36, 1, 3), *range(10, 32, 3))


def word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def pivots(cx):
    return [
        struct.unpack_from("<3f", cx, 24 + 56 * i)
        for i in range(struct.unpack_from("<H", cx, 4)[0])
    ]


def blend(a, b, t):
    pos = tuple(p + (q - p) * t for p, q in zip(a[:3], b[:3]))
    weights = {}
    for v, scale in ((a, 1 - t), (b, t)):
        for r, w in zip(v[3:6], v[6:9]):
            if w:
                weights[r] = weights.get(r, 0) + scale * w
    ordered = sorted(weights, key=weights.get, reverse=True)[:3]
    shares = [
        round(255 * weights[r] / sum(weights[k] for k in ordered)) for r in ordered
    ]
    shares[0] += 255 - sum(shares)
    return (
        *pos,
        *(ordered + [-96] * (3 - len(ordered))),
        *(shares + [0] * (3 - len(shares))),
        *(p + (q - p) * t for p, q in zip(a[9:], b[9:])),
    )


def split(poly, distance):
    """Split a skinned polygon at a garment seam, keeping shared edge vertices."""
    pos, neg = [], []
    for i, b in enumerate(poly):
        a = poly[i - 1]
        da, db = distance(a), distance(b)
        if da * db < 0:
            mid = blend(a, b, da / (da - db))
            pos.append(mid)
            neg.append(mid)
        if db >= 0:
            pos.append(b)
        if db <= 0:
            neg.append(b)
    return pos, neg


def clamp(x):
    return min(1.0, max(0.0, x))


def joint_pair(proximal, distal, distal_weight):
    # The preview stops at the first zero weight.
    if distal_weight >= 128:
        return distal, proximal, -96, distal_weight, 255 - distal_weight, 0
    return proximal, distal, -96, 255 - distal_weight, distal_weight, 0


def fitted_holster(player_legs, back):
    """Fit the retail scabbard to the shirt using the skin weights at each contact."""
    def contact(x, y):
        nearest = None
        for a, b, c in back:
            bx, by = b[0] - a[0], b[1] - a[1]
            cx, cy = c[0] - a[0], c[1] - a[1]
            det = bx * cy - by * cx
            if abs(det) < 1e-7:
                continue
            s = ((x - a[0]) * cy - (y - a[1]) * cx) / det
            t = (bx * (y - a[1]) - by * (x - a[0])) / det
            if min(s, t, 1 - s - t) < -1e-6:
                continue
            z = a[2] + s * (b[2] - a[2]) + t * (c[2] - a[2])
            if nearest is None or z < nearest[2]:
                edge = blend(b, c, t / (s + t)) if s + t > 1e-7 else b
                nearest = blend(a, edge, clamp(s + t))
        if nearest is None:
            raise ValueError(f"Ashley holster missed the back at ({x:.3f}, {y:.3f})")
        return nearest

    @lru_cache(maxsize=None)
    def fit(v):
        height = clamp((v[1] - 7.12) / 2.41)
        x = 0.88 * v[0] + 0.22 - 0.37 * height
        y = 7.07 + 2.30 * height
        anchor = contact(x, y)
        depth = max(0, -0.66 - 0.19 * height - v[2])
        return (x, y, anchor[2] + 0.018 - 0.88 * depth, *anchor[3:9], *v[9:])

    verts, tris = player_legs
    for tri in tris:
        poly = [verts[i] for i in tri]
        if not all(v[3] == -75 for v in poly):
            continue
        # Add rings along the long faces so they can follow the curve of the
        # spine as the shotgun arm rises and falls.
        for level in (7.66, 8.13, 8.60, 9.04):
            poly, lower = split(poly, lambda v: v[1] - level)
            if len(lower) >= 3:
                yield [fit(v) for v in lower]
        if len(poly) >= 3:
            yield [fit(v) for v in poly]


def build_ashley(path, player_cx, player_meshes):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != CROWD_DIGEST:
        raise ValueError("Unsupported civilian model library")
    at = 40
    sections = []
    for size in struct.unpack_from("<5I", data, 20):
        sections.append(memoryview(data)[at : at + size])
        at += size
    ix, ox, _, _, fx = sections
    player = pivots(player_cx)
    # Retail figure 53 has flared trousers and a separately articulated torso.
    # Only its first draw group is used for the replacement body.
    obj = word(ix, 4 + 53 * 84 + 68)
    index_base = word(ox, word(ox, obj + 8) + 4)
    vertices = [[], []]
    triangles = [[], []]
    cache = [{}, {}]

    # The civilians are built from separate, rigid body pieces. Transfer the
    # player's blended skin by position so the pieces share the same deformation
    # field through the waist, shoulders, wrists, knees and boot tops.
    # Group zero also contains the shotgun holster, rigidly driven by -75.
    # Its lower end sits against the back of the belt in the bind pose.
    player_skin = {
        tuple(v[:3]): v for group in (0, 3) for v in player_meshes[group][0]
        if not any(reg == -75 and weight for reg, weight in zip(v[3:6], v[6:9]))
    }

    @lru_cache(maxsize=None)
    def fit_body(x, y, z):
        arm = clamp((abs(x) - 1.0) / 3.45) if y > 8.1 else 0.0
        px = x + math.copysign(0.16 * clamp((6.4 - y) / 3.5), x)
        if x < 0:
            px += 0.23 * arm
        py = y - 0.12 * arm
        pz = z + 0.12 * arm - 0.17 * clamp((4.0 - y) / 3.0)
        pool = player_skin.values()
        if py < 5.75:
            pool = (v for v in pool if x * v[0] >= 0)

        def distance(v):
            return (px - v[0]) ** 2 + (py - v[1]) ** 2 + (pz - v[2]) ** 2

        near = heapq.nsmallest(8, pool, key=distance)
        influences = Counter()
        for v in near:
            influence = 1.0 / (0.026 + distance(v)) ** 2
            for reg, w in zip(v[3:6], v[6:9]):
                if w:
                    influences[reg] += w * influence
        # Keep the shirt hem, exposed midriff, trim and waistband on a single
        # continuous pelvis-to-spine blend, including at their material cuts.
        belt_region = min(clamp((py - 6.35) / .45), clamp((8.20 - py) / .60))
        if belt_region:
            spine = clamp((py - 6.65) / 1.10)
            spine = spine * spine * (3 - 2 * spine)
            total = sum(influences.values())
            for reg in influences:
                influences[reg] *= 1 - belt_region
            influences[0] += total * belt_region * (1 - spine)
            influences[-93] += total * belt_region * spine
        best = influences.most_common(3)
        factor = 255 / sum(w for _, w in best)
        shares = [round(w * factor) for _, w in best]
        shares[0] += 255 - sum(shares)
        regs = [reg for reg, _ in best]
        return (
            px,
            py,
            pz,
            *(regs + [-96] * (3 - len(regs))),
            *(shares + [0] * (3 - len(shares))),
        )

    def emit(poly, material, mapping, *, native=False):
        if len(poly) < 3:
            return
        ids = []
        for v in poly:
            pos = v if native else (*fit_body(*v[:3]), *v[9:])
            u, vv = mapping(v)
            # Strip cuts can interpolate normals; normalize before the shader.
            length = max(1e-8, math.hypot(*pos[9:12]))
            packed = VERTEX.pack(*pos[:9], *(n / length for n in pos[9:12]), u, vv)
            if packed not in cache[material]:
                cache[material][packed] = len(vertices[material])
                vertices[material].append(packed)
            ids.append(cache[material][packed])
        triangles[material].extend(
            (ids[0], ids[i], ids[i + 1])
            for i in range(1, len(ids) - 1)
            if len({ids[0], ids[i], ids[i + 1]}) == 3
        )

    # Two short shirt tails dip toward the buckle. At the sides the crop
    # reveals the lace and a little midriff above a low, continuous waistband.
    def hem(v):
        return 6.98 + 0.53 * clamp(abs(v[0]) / 0.97) - 0.09 * clamp(v[2] + 0.25)

    def waist(v):
        return 6.75 + 0.12 * clamp(abs(v[0]))

    def shirt(v, back):
        x, y, z = v[:3]
        u = clamp(0.5 + (-x if back else x) / 2.15)
        t = clamp((9.67 - y) / (9.67 - hem(v)))
        return (0.5 * back + 0.008 + 0.484 * u, 0.008 + 0.463 * t)

    def leg_depth(v):
        return v[2] + 0.16 + 0.10 * clamp((6.63-v[1])/6.26)

    def legs(v, front):
        # Paint a continuous leg from inseam through front, outseam and back.
        # The trouser art occupies the lower-left quarter of the clothes sheet.
        x, y, z = v[:3]
        length = clamp((6.63-y)/6.26)
        dx = abs(x) - (0.51 + 0.60*length)
        angle = math.atan2(abs(leg_depth(v)), -dx) / (2*math.pi)
        around = angle if front else 1-angle
        return (0.008 + 0.484*around, 0.506 + 0.487*length)

    def belt(v):
        x, y, z = v[:3]
        u = 0.5 + 0.43 * x if z >= -0.17 else 0.095
        return atlas_uv(BELT, u, 0.27 + 0.46 * clamp((waist(v) - y) / 0.22))

    def strap_height(v):
        return 6.69 + 0.57 * clamp((abs(v[0]) - 0.14) / 0.93)

    def split_at_strap(poly):
        above, rest = split(poly, lambda v: v[1] - strap_height(v) - 0.028)
        band, below = split(rest, lambda v: v[1] - strap_height(v) + 0.028)
        return above, band, below

    def hip_uv(v):
        # The string dips below the jeans at center front and center back.
        x, y, z = v[:3]
        u = 0.02 + 0.96 * clamp(0.5 + x / 2.24)
        t = clamp((strap_height(v) + 0.028 - y) / 0.056)
        return ((4 + 256 * u) / 1024, (4 + 256 * (0.745 + 0.085 * t)) / 1024)

    def sleeve(v):
        x, y, z = v[:3]
        t = clamp((abs(x) - 1.03) / 3.45)
        # The seam is under the arm. The broad ripped portion faces the camera.
        a = (math.atan2(y - 9.24, z + 0.32) / (2 * math.pi) + 0.39) % 1.0
        return 0.505 + 0.488 * t, 0.505 + 0.226 * a

    def boot(v):
        return atlas_uv(BOOTS, (v[12] - .60) / .39, v[13] / .26)

    def midriff(v):
        x, y, z = v[:3]
        return atlas_uv(SKIN, 0.50 + 0.35 * x, 0.20 + 0.58 * clamp((7.65 - y) / 1.15))

    record = word(ox, obj)
    stream = word(ox, record + 64)
    base = word(ox, stream + 8)
    start = word(ox, word(ox, stream + 4) + 4) + 44 * (base + word(ox, record + 68))
    vv = [VERTEX.unpack_from(fx, start + 44 * i) for i in range(word(ox, record + 4))]
    strip = struct.unpack_from(
        "<%dH" % word(ox, record + 8), ox, index_base + 2 * word(ox, record + 16)
    )
    for tri in strip_triangles([i - base for i in strip]):
        # The source costume has a separate hip pouch in this vertex island.
        if all(52 <= i <= 71 for i in tri):
            continue
        poly = [vv[i] for i in tri]
        if poly[0][3] in (-84, -81, -72, -69, -51, -48, -21, -18):
            # The donor's toes and forearms are separate capped solids.
            continue
        upper, pants = split(poly, lambda v: v[1] - waist(v))
        waistband, legs_below = split(pants, lambda v: v[1] - waist(v) + 0.22)
        # Carry the same cut vertices into the top of the belt where the
        # string disappears under it, including at center back.
        for piece in split_at_strap(waistband):
            emit(piece, 1, belt)
        front_leg, back_leg = split(legs_below, leg_depth)
        emit(front_leg, 0, lambda v: legs(v, True))
        emit(back_leg, 0, lambda v: legs(v, False))
        top, trim = split(upper, lambda v: v[1] - hem(v))
        above, band, below = split_at_strap(trim)
        emit(above, 1, midriff)
        # Subdivide both sides of the trim with its surrounding skin. An
        # unsplit trim edge spans a chord when the waist bends in a stride.
        emit(band, 1, hip_uv)
        emit(below, 1, midriff)
        front, back = split(top, lambda v: v[2] + 0.20)
        emit(front, 0, lambda v: shirt(v, 0))
        emit(back, 0, lambda v: shirt(v, 1))

    back_surface = []
    for material_verts, material_tris in zip(vertices, triangles):
        skin = [VERTEX.unpack(v) for v in material_verts]
        for tri in material_tris:
            face = [skin[i] for i in tri]
            if min(v[2] for v in face) < -0.30 and max(v[1] for v in face) > 7.0:
                back_surface.append(face)
    for piece in fitted_holster(player_meshes[0], back_surface):
        emit(piece, 1, lambda v: atlas_uv(HOLSTER, v[12], v[13]), native=True)

    # The player has continuous elbows and articulated boots. Fit the sleeves
    # around those joints while retaining the original wrist/weapon sockets.
    arms, arm_triangles = player_meshes[1]
    for tri in arm_triangles:
        poly = [arms[i] for i in tri]
        x = sum(v[0] for v in poly) / 3
        if x > 4.32:  # The display and game already draw the gripping hand.
            continue
        if x < -4.18:
            emit(poly, 1, lambda v: atlas_uv(BOOTS, .80, .30), native=True)
            continue
        sleeve_poly = []
        for v in poly:
            px, py, pz = v[:3]
            span = abs(px)
            tuck = .20 * clamp((1.85 - span) / .85)
            scale = .84 + .16 * clamp((span - 3.65) / .55)
            bones = v[3:9]
            if 1.60 <= span <= 3.55:
                shoulder, elbow = (-9, -6) if px < 0 else (-69, -66)
                pivot = abs(player[29 if px < 0 else 10][0])
                t = clamp((span - pivot + .54) / 1.08)
                forearm = round(255 * t * t * (3 - 2*t))
                bones = joint_pair(shoulder, elbow, forearm)
            sleeve_poly.append((px - math.copysign(tuck, px),
                                9.18 + (py - 9.18) * scale,
                                -.28 + (pz + .28) * scale, *bones, *v[9:]))
        emit(sleeve_poly, 0, sleeve, native=True)

    shoes, shoe_triangles = player_meshes[0]
    for tri in shoe_triangles:
        poly = [shoes[i] for i in tri]
        if all(.59 <= v[12] <= 1 and 0 <= v[13] <= .27 and v[1] < .90 for v in poly):
            foot = []
            for v in poly:
                ankle, toe = (28, 31) if v[0] < 0 else (16, 19)
                # One heel vertex in the retail mesh carries a thigh influence.
                # Keep the ankle and toe flex, including at the sole.
                tip = sum(w for reg,w in zip(v[3:6],v[6:9]) if reg == toe)
                bones = joint_pair(ankle, toe, tip)
                foot.append((*v[:3], *bones, *v[9:]))
            emit(foot, 1, boot, native=True)

    clothes = subdivide(vertices[0], triangles[0])
    lower = subdivide(vertices[1], triangles[1])
    head_args = (ix, ox, fx, pivots(data[at:]), player)
    return [clothes, lower, build_original_head(*head_args)]
