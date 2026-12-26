"""Pose the game's crowd models once, without spawning actors in the museum."""
import struct
import numpy as np
from build_ash_model import VERTEX, strip_triangles
from PIL import Image
from build_costume_preview import REGISTERS
from jason_animations import skeleton, rotation
from museum_exhibits import Exhibit


# Walk clockwise from the landing. Each model key selects a costume, clip and keyframe.
DEADITES = [
    Exhibit("Deadite Cop", ("DeadCop", 0, 3), "Still walking his beat.",
            "A badge used to mean help was on the way. In Dearborn, Ash has to get close enough to see the eyes before he can trust the uniform.", "Possessed  |  Dearborn police"),
    Exhibit("Deadite Biker", ("DeadBiker", 83, 5), "Last call at the bar.",
            "Before the spell hit town, this was the sort of guy who might have bought Ash a drink. Afterward, he came looking for a piece of him.", "Possessed  |  Dearborn locals"),
    Exhibit("Deadite Mechanic", ("DeadMechanic", 17, 10), "A long shift at the garage.",
            "The work clothes survived the outbreak in better shape than their owner. A Deadite can wear a familiar face right up until it opens its mouth.", "Possessed  |  Dearborn locals"),
    Exhibit("Deadite Hound", ("Dog2", 0, 6), "Four legs and a very bad temper.",
            "Possession spreads beyond the people of Dearborn. Down at knee level, the change is easy to miss until the dog is right on top of you.", "Possessed  |  Canine"),
    Exhibit("Deadite Cheerleader", ("DeadCheerleader", 114, 15), "School spirit gone sour.",
            "The cheer uniform is a reminder of how fast the spell reached the students. By the time Ash makes his way across campus, the whole place is crawling with trouble.", "Possessed  |  Students"),
    Exhibit("Deadite Professor", ("DeadProfessor", 193, 14), "Office hours are over.",
            "Studying ancient languages has its risks. One reading of the wrong passage on live television was enough to give Dearborn a lesson in the power of the Book.", "Possessed  |  Faculty"),
    Exhibit("Deadite Skeleton", ("DeaditeSkeleton", 238, 31), "Buried once already.",
            "A body can lie in the ground for generations and still answer the call of the Necronomicon. This one has been waiting a long time.", "Undead  |  Skeletal remains"),
    Exhibit("Union Deadite", ("DeadUnionSoldier", 89, 10), "Back in uniform.",
            "When Ash finds himself in Civil War Dearborn, even the dead are still in the ranks. On the other side of the Guardian stands a soldier in Confederate grey.", "Possessed  |  Civil War  |  Union"),
    Exhibit("Armoured Guardian", ("ArmouredGuardian", 0, 7), "The heavy guard.",
            "A slab of armour covers the Guardian's huge frame. Up close, the shoulders alone are broad enough to fill a doorway.", "Demonic  |  Guardian"),
    Exhibit("Confederate Deadite", ("DeadConfederateSoldier", 158, 20), "One war was enough.",
            "The Deadites found hosts on both sides of the Civil War. Compare the cut of the uniform and the face beneath the cap with the Union soldier nearby.", "Possessed  |  Civil War  |  Confederate"),
    Exhibit("Deadite Farmer", ("DeadFarmer", 1113, 19), "Trouble in the old settlement.",
            "Long before Dearborn had a television station, the evil in the woods was already at work. Ash meets the people who lived here before the city grew around them.", "Possessed  |  Early Dearborn"),
    Exhibit("Elite Deadite", ("Elite", 33, 56), "A higher order of evil.",
            "The Elite stands out among the possessed townsfolk. Its armour gives it away even when all Ash can see is a silhouette.", "Demonic  |  Elite"),
]


BOSSES = [
    Exhibit("Nathaniel Payne", ("BOSS1", 0, 10), "The master of the temple.",
            "The museum bears his name. Beneath it, Payne rises from a pool of blood to greet Ash with a second set of limbs and a pair of claws.", "Boss  |  Payne's Temple", recollection=1),
    Exhibit("Eldridge", ("BOSS2", 0, 20), "A monster out of time.",
            "Ash has seen Eldridge in human form. This is the face of the creature he confronts in the past. Follow the curve of its body from the jaws all the way to the tail.", "Boss  |  Civil War Showdown", recollection=2),
    Exhibit("Trisha", ("Boss3", 0, 12), "The final broadcast.",
            "Trisha's broadcast brought the words of the Necronomicon into homes all over Dearborn. When Ash faces her again, the woman on the screen has become the Deadite Queen.", "Boss  |  Queen's Lair", recollection=3),
]

# Large rigs use two additional banks beyond Ash's last shader register.
JOINT = {reg: i for i,reg in enumerate((*REGISTERS,34,*range(44,81,3)))}


def word(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def pose(data, clip, key):
    anim = data[data.index(b'CXBD'):]
    joints, parents, sequences, start, _ = skeleton(anim)
    _, (_, keys, _, _, offset, _) = sequences[clip]
    assert 0 <= key < keys
    ptr, *root = struct.unpack_from('<I3f', anim, start + offset + 32*key)
    tracks = np.frombuffer(anim, '<i2', 7*len(joints), start+ptr).reshape(-1, 7)
    matrices = np.empty((len(joints), 3, 4))
    for j, parent in enumerate(parents):
        q = tracks[j, :4].astype(float)
        r = rotation(q/np.linalg.norm(q))
        pivot = np.array(joints[j][1:])
        t = (pivot if parent >= 0 else root) - r @ pivot
        if parent >= 0:
            p = matrices[parent]
            t = p[:, :3] @ t + p[:, 3]
            r = p[:, :3] @ r
        matrices[j, :, :3], matrices[j, :, 3] = r, t
    return matrices


def model(data, mesh, matrices, materials):
    u = lambda at: word(data, at)
    obj = 40 + u(20)
    mat = obj + u(24)
    fx = mat + u(28) + u(32)
    ob = obj + u(44 + mesh*84 + 68)
    parts = []
    for i in range(u(ob+4) & 65535):
        group = obj + u(ob) + i*76
        stream = obj + u(group+64)
        base = u(stream+8)
        first = base + (u(group+68) & 0x7fffffff)
        start = fx + u(obj + u(stream+4) + 4) + VERTEX.size*first
        count = u(group+4)
        v = np.array([VERTEX.unpack_from(data, start + VERTEX.size*j) for j in range(count)])
        ix = obj + u(obj + u(ob+8) + 4) + 2*u(group+16)
        strip = np.frombuffer(data, '<u2', u(group+8), ix).astype(int) - base
        assert strip.min() >= 0 and strip.max() < count
        indices = np.asarray(list(strip_triangles(strip))).ravel()
        # Each vertex holds up to three shader registers and their byte weights.
        weights = v[:, 6:9]
        weights /= weights.sum(axis=1, keepdims=True)
        joints = np.array([[JOINT[int(r)] if w else 0 for r,w in zip(regs,row)]
                           for regs,row in zip(v[:, 3:6],weights)])
        m = np.einsum('ni,nijk->njk', weights, matrices[joints])
        xyz = np.einsum('nij,nj->ni', m[:, :, :3], v[:, :3]) + m[:, :, 3]
        normals = np.einsum('nij,nj->ni', m[:, :, :3], v[:, 9:12])
        light = np.clip(.8 + .28*(normals @ [-.44,.62,.64]), .57, 1)
        # Crowd materials point into the outfit table. Bosses embed their own art.
        material = mat + u(group+24)
        slot = (u(material+8)-4)//16 if u(16) else u(material+56)-1
        assert 0 <= slot < 4
        parts.append((materials[slot], xyz, v[:, 12:14], light, indices, normals))
    return parts


def boss_model(anm, item, tile, bc1):
    name, clip, key = item.models
    data = (anm/(name+'.XBD')).read_bytes()
    u = lambda at: word(data,at)
    tex = 40 + sum(struct.unpack_from('<3I', data, 20))
    fx = tex + u(32)
    materials = []
    for i in range(u(16)):
        desc = tex + u(tex+8+16*i)
        addr, fmt = fx+u(desc+4), u(desc+12)
        side = 1 << ((fmt>>20)&15)
        assert side == 1 << ((fmt>>24)&15)
        if (fmt>>8)&255 == 11:
            # Xbox P8 indices are interleaved in Morton order, with a BGRA palette.
            palette = fx + u(tex+u(tex+12+16*i)+4)
            colors = np.frombuffer(data, 'u1', 1024, palette).reshape(256,4)
            spread = np.array([sum(((x>>k)&1)<<(2*k) for k in range(9)) for x in range(side)])
            ix = np.frombuffer(data, 'u1', side*side, addr)[spread | (spread[:,None]<<1)]
            image = Image.fromarray(colors[ix][:,:,[2,1,0]])
        else:
            assert (fmt>>8)&255 == 12
            image = bc1(data[addr:addr+side*side//2],side,side)
        materials.append((name,i))
        tile(materials[-1],image)
    matrices = pose(data,clip,key)
    parts = []
    for mesh in range(u(4)):
        ob = 40+u(20)+u(44+84*mesh+68)
        mask, count = data[ob+6:ob+8]
        palette = matrices
        if u(4)>1:
            # Trisha's two draws each upload a compact subset of her 72 joints.
            first = data.index(b'CXBD')+20
            palette = matrices[[bool(data[first+56*j+3]&mask) for j in range(len(matrices))]]
            assert len(palette)==count
        parts.extend(model(data,mesh,palette,materials))
    return parts


def crowd_collection(anm, tile, bc1, exhibits):
    costumes = (anm/'Costumes.cos').read_bytes()
    outfits = {}
    for i in range(76):
        name, index, *keys = struct.unpack_from('<32sI4s4s4s4s', costumes, 304 + 52*i)
        library, mesh = costumes[2+4*index:4+4*index]
        outfits[name.rstrip(b'\0').decode()] = library, mesh, keys
    data = (anm/'Textures/CrowdTex.xmf').read_bytes()
    tex = 40 + sum(struct.unpack_from('<3I', data, 20))
    fx = tex + word(data, 32)
    textures = {data[p+8:p+12]: tex + word(data,p) for p in range(tex+8,tex+8+16*word(data,16),16)}
    libraries = {i:(anm/name/(name+'.XBD')).read_bytes()
                 for i,name in ((1,'Male'),(3,'Dog'),(4,'BigType'))}
    result, loaded = [], set()
    for item in exhibits:
        name, clip, key = item.models
        library, mesh, keys = outfits[name]
        body = libraries[library]
        parts = model(body, mesh, pose(body, clip, key), keys)
        for material, *_ in parts:
            if material in loaded:
                continue
            desc = textures[material]
            addr, fmt = fx + word(data, desc+4), word(data, desc+12)
            w, h = 1 << ((fmt>>20)&15), 1 << ((fmt>>24)&15)
            assert (fmt>>8)&255 == 12
            tile(material, bc1(data[addr:addr+w*h//2],w,h))
            loaded.add(material)
        result.append(parts)
    return result
