"""Retarget Ash's native keyframes onto the Crystal Lake boss's NPC rig."""
import math
import struct

import numpy as np


# Applied to geometry, joint origins and root motion in the same coordinate space.
BUILD = (1.35, 1.23, 1.32)
# Skeleton indices in the Ash rig for each joint of the native male rig.
ASH_JOINT = (0, 31, 36, 37, 38, 39, 32, 33, 34, 35, 2, 3, 4, 5, None,
             9, 10, 11, 15, 16, 12, 13, 18, 19, 28, 29, 30,
             None, None, None, None, None, None)
SEQUENCE = struct.Struct('<4H2I')
POSE = struct.Struct('<7h')
IDENTITY = (0., 0., 0., 1.)


def product(q, p):
    x, y, z, w = q
    a, b, c, d = p
    return (w*a + x*d + y*c - z*b, w*b - x*c + y*d + z*a,
            w*c + x*b - y*a + z*d, w*d - x*a - y*b - z*c)


def inverse(q):
    return (-q[0], -q[1], -q[2], q[3])


def skeleton(animation):
    count, clips, joint_bytes, seq_bytes = struct.unpack_from('<HHII', animation, 4)
    joints = [struct.unpack_from('<H2x3f', animation, 20 + 56*i) for i in range(count)]
    lineage, parents = [], []
    for index, (depth, *_) in enumerate(joints):
        lineage = lineage[:depth]
        parents.append(lineage[-1] if lineage else -1)
        lineage.append(index)
    start = 16 + joint_bytes
    sequences = {}
    for i in range(clips):
        offset = 4 + 16*i
        record = SEQUENCE.unpack_from(animation, start + offset)
        sequences[record[0]] = (offset, record)
    return joints, parents, sequences, start, seq_bytes


# The native NPC draw call puts the model origin 7.5 units above its floor.
MODEL_ORIGIN = 7.5


def rotation(q):
    x,y,z,w = q
    return np.array(((1-2*(y*y+z*z), 2*(x*y+z*w), 2*(x*z-y*w)),
                     (2*(x*y-z*w), 1-2*(x*x+z*z), 2*(y*z+x*w)),
                     (2*(x*z+y*w), 2*(y*z-x*w), 1-2*(x*x+y*y))))


def phase_curve(frames, keys, values):
    # A monotone cubic time warp keeps the authored impact keys while the
    # angular velocity changes continuously between anticipation and contact.
    keys,values=np.asarray(keys,float),np.asarray(values,float)
    spans=np.diff(keys)
    sec=np.diff(values)/spans
    slopes=np.r_[sec[0],2*sec[:-1]*sec[1:]/(sec[:-1]+sec[1:]),sec[-1]]
    t=np.clip(frames,keys[0],keys[-1])
    i=np.clip(np.searchsorted(keys,t,side='right')-1,0,len(keys)-2)
    u=(t-keys[i])/spans[i]
    return ((1+2*u)*(1-u)**2*values[i]+u*(1-u)**2*spans[i]*slopes[i]
            +u*u*(3-2*u)*values[i+1]+u*u*(u-1)*spans[i]*slopes[i+1])


def blend_rotation(a,b,t):
    a,b=np.asarray(a),np.asarray(b)
    if np.dot(a,b)<0: b=-b
    q=a+(b-a)*t
    return tuple(q/np.linalg.norm(q))


def walking_arm(j,phase,parent):
    if j in (15,24):
        phase+=math.pi if j==24 else 0.
        z=math.radians(68 if j==15 else -68)*.5
        x=.115*math.cos(phase)-.045
        return product((math.sin(x),0,0,math.cos(x)),(0,0,math.sin(z),math.cos(z)))
    if j in (16,25):
        side=1 if j==16 else -1
        elbow=side*(.105+.052*math.sin(phase+(math.pi if side<0 else 0.)))
        return product((0,math.sin(elbow),0,math.cos(elbow)),parent)
    return parent


def source_frames(ash, sx, record, joint_count, output_count):
    _, keys, frames, _, offset, times = record
    roots, poses = [], []
    for k in range(keys):
        pose, *root = struct.unpack_from('<I3f',ash,sx+offset+32*k)
        q = np.frombuffer(ash, '<i2', joint_count*7, sx+pose).reshape(-1,7)[:,:4].astype(float)
        q /= np.linalg.norm(q,axis=1)[:,None]
        roots.append(np.array(root))
        poses.append(q)
    keyed = [(f,k) for f,k in enumerate(ash[sx+times:sx+times+frames]) if k!=255]
    if keyed[0][0] != 0: raise ValueError('Missing initial animation key')
    keyed.append((frames, keyed[0][1]))
    i = 0
    timing = {
        13: ((0,8,16,29,40),(0,4,7,20,31)),
        14: ((0,13,24,32,60),(0,2,6,11,48)),
        179: ((0,18,23,33,60,77,93),(0,.7,1.7,6,33,64,76))
    }
    if record[0] in timing:
        output_keys, original_keys = timing[record[0]]
        sample_times = phase_curve(np.arange(output_count),output_keys,original_keys)
    else:
        sample_times = np.linspace(0,frames-1,output_count)
    for t in sample_times:
        while keyed[i+1][0] <= t: i += 1
        a,ka = keyed[i]
        b,kb = keyed[i+1]
        frac = (t-a)/(b-a)
        qa,qb = poses[ka],poses[kb]
        sign = np.where((qa*qb).sum(axis=1)<0,-1,1)[:,None]
        q = (1-frac)*qa + frac*sign*qb
        yield (1-frac)*roots[ka]+frac*roots[kb], q/np.linalg.norm(q,axis=1)[:,None]


def pitch(q, degrees):
    half = math.radians(-degrees) * .5
    return product(q, (math.sin(half), 0., 0., math.cos(half)))


def append_reactions(track, targets, pivots, parents, ready_world, ready_root, contact):
    # Absolute sagittal angles by phase. The heels stay out in front while
    # the chest hinges up. Only after the seated hold does he draw a knee
    # underneath himself to stand. The incline is in degrees, +Z is forward.
    keys = (0, 4, 11, 14, 23, 34, 41, 50, 58, 69)
    chest = (0, -17, -91, -86, -86, 2, 2, 23, 17, 0)
    pelvis = (0, -17, -91, -86, -86, -86, -86, -36, -8, 0)
    thigh_l = (0, -12, -74, -87, -87, -87, -87, -102, -60, 0)
    thigh_r = (0, -21, -92, -94, -94, -94, -94, -66, -36, 0)
    shin_l = (0, 14, -61, -83, -83, -83, -83, 7, 25, 0)
    shin_r = (0, 7, -81, -88, -88, -88, -88, 42, 18, 0)
    head = (0, -7, -74, -84, -84, 9, 4, 8, 2, 0)
    arm_l = (0, -28, -70, -78, -78, -23, -23, -30, -11, 0)
    arm_r = (0, 8, -79, -86, -86, -32, -32, -28, -9, 0)
    forearm_l = (0, -33, -71, -79, -79, -67, -67, -68, -31, 0)
    forearm_r = (0, -5, -83, -89, -89, -72, -72, -65, -34, 0)
    hip_z = (0, -.38, -3.0, -3.25, -3.25, -3.25, -3.25, -2.8, -1.1, 0)
    for clip, count in ((309, 9), (310, keys[-1]+1)):
        entry, record = targets[clip]
        keys_at = len(track)
        track.extend(bytes(32*count))
        times_at = len(track)
        track.extend(range(count))
        if len(track) % 2: track.append(0)
        previous = [None]*len(parents)
        for frame in range(count):
            i = int(np.clip(np.searchsorted(keys, frame, side='right')-1, 0, len(keys)-2))
            t = (frame-keys[i])/(keys[i+1]-keys[i])
            t = t*t*(3.-2.*t)
            def at(values):
                return (1.-t)*values[i]+t*values[i+1]
            # The nine-frame recoil uses just the ribs, shoulders and head.
            # His gait and world position are retained by the controller.
            recoil = (0., .62, 1., .93, .70, .42, .20, .06, 0.)[frame] if clip==309 else 0.
            root = ready_root.copy()
            if clip == 310: root[2] += at(hip_z)
            world, matrices, translations = [], [], []
            pose_at = len(track)
            for j, parent in enumerate(parents):
                q = ready_world[j]
                if clip == 309:
                    angle = recoil*(-13 if j in (12,13,14) else -8 if j>=10 else 0)
                else:
                    # Straighten the walking pose into a level, supine body.
                    # Keep the hand shapes and the orientation of the machete.
                    if j < 15: q = blend_rotation(q, IDENTITY, at((0,.16,1,1,1,1,1,1,.66,0)))
                    if j in (0,1): angle = at(pelvis)
                    elif j in (2,6): angle = at(thigh_l if j==2 else thigh_r)
                    elif j in (3,7): angle = at(shin_l if j==3 else shin_r)
                    elif j in (4,5,8,9):
                        ankle = (-83.,-87.)[j>=8]
                        angle = at((0,4,ankle+12,ankle,ankle,ankle,ankle,-10,0,0))
                    elif j in (12,13,14): angle = at(head)
                    elif j == 15: angle = at(arm_l)
                    elif j == 24: angle = at(arm_r)
                    elif j >= 15: angle = at(forearm_l if j<24 else forearm_r)
                    else: angle = at(chest)
                q = pitch(q, angle)
                parent_q = IDENTITY if parent < 0 else world[parent]
                local = product(q, inverse(parent_q))
                if previous[j] is not None and np.dot(local,previous[j]) < 0:
                    local = tuple(-v for v in local)
                previous[j] = local
                track.extend(POSE.pack(*(round(np.clip(v,-1,1)*32767) for v in local),128,128,128))
                world.append(q)
                rot = rotation(q)
                origin = root if parent < 0 else matrices[parent]@pivots[j]+translations[parent]
                matrices.append(rot)
                translations.append(origin-rot@pivots[j])
            if clip == 310:
                low = min((pts@matrices[j][1]+translations[j][1]).min() for j,pts in contact.items())
                root[1] += .035-MODEL_ORIGIN-low
            struct.pack_into('<I3fH',track,keys_at+32*frame,pose_at,*root,0xffff)
        SEQUENCE.pack_into(track,entry,clip,count,count,record[3],keys_at,times_at)


def retarget(male, ash, soles, blade_line, contact):
    dst_joints, parents, targets, sx, size = skeleton(male)
    src_joints, src_parents, sources, ax, _ = skeleton(ash)
    prefix = bytearray(male[:sx])
    track = bytearray(male[sx:sx + size])
    joint_table = bytearray(prefix[20:20 + 56*len(parents)])
    for i, (_, *pivot) in enumerate(dst_joints):
        struct.pack_into('<3f', joint_table, 56*i+4, *(a*b for a,b in zip(pivot, BUILD)))
    pivots = np.array([j[1:] for j in dst_joints]) * BUILD
    blade_axis=blade_line[1]-blade_line[0]
    blade_axis[1]=0
    blade_axis/=np.linalg.norm(blade_axis)
    for offset in range(20, sx, len(joint_table)):
        prefix[offset:offset+len(joint_table)] = joint_table
    # The inherited hit and death tracks still need root displacement at boss scale.
    scaled = set()
    for _, (_, keys, _, _, offset, _) in targets.values():
        for k in range(keys):
            at = offset + 32*k + 4
            if at not in scaled:
                root = struct.unpack_from('<3f', track, at)
                root = np.array(root)*BUILD
                root[1] += MODEL_ORIGIN*(BUILD[1]-1)
                struct.pack_into('<3f', track, at, *root)
                scaled.add(at)
    curves = bytearray(b'JBL1')
    ready_world=[]
    ready_root=None
    for target, source, stretch in [(305, 1, 1.55), (306, 13, 1.28),
                                     (307, 14, 1.25), (308, 179, 1.22)]:
        entry = targets[target][0]
        record = sources[source][1]
        frames = round(record[2]*stretch)
        key_table = len(track)
        track.extend(bytes(32*frames))
        time_table = len(track)
        track.extend(range(frames))
        if len(track)%2: track.append(0)
        if source != 1: curves.extend(struct.pack('<HH', target, frames))
        previous = [None]*len(parents)
        for frame,(pos,source_pose) in enumerate(source_frames(ash, ax, record, len(src_joints), frames)):
            source_world = []
            for q,parent in zip(source_pose,src_parents):
                source_world.append(q if parent < 0 else product(q,source_world[parent]))
            root = (pos-np.array(src_joints[0][1:])) * BUILD
            world_q, matrices, translations = [], [], []
            pose_offset = len(track)
            for j, (parent, mapped) in enumerate(zip(parents, ASH_JOINT)):
                parent_q = IDENTITY if parent < 0 else world_q[parent]
                world = parent_q if mapped is None else source_world[mapped]
                if 18 <= j <= 23:
                    # A relaxed free hand hangs partly closed. Its longer
                    # fingers flex a little farther as the shoulders swing.
                    flex=(.35,.52,.54,.68,.14,.31)[j-18]+.06*math.sin(frame*math.tau/(frames-1))
                    world=product((0,0,math.sin(flex/2),math.cos(flex/2)),parent_q)
                elif source == 1 and j>=15:
                    world=walking_arm(j,frame*math.tau/(frames-1),parent_q)
                elif source == 179 and j == 26:
                    # Ash lifts the powered saw once it bites. Keep the blade
                    # level through Jason's extension, pivoting at the wrist.
                    amount = float(np.interp(frame,(22,32,71,79),(0,1,1,0)))
                    direction = rotation(world)@blade_axis
                    forward = np.array((0,-.12,1.0))
                    forward /= np.linalg.norm(forward)
                    axis = np.cross(direction, forward)
                    length = np.linalg.norm(axis)
                    if amount and length > 1.e-6:
                        half = .5*amount*math.atan2(length, np.dot(direction,forward))
                        delta = (*(-axis*math.sin(half)/length), math.cos(half))
                        world = product(world,delta)
                if source==1 and frame==0:
                    ready_world.append(world)
                elif source!=1 and (frame<6 or frame>frames-9):
                    engage=min(1.,frame/6.,(frames-1-frame)/8.)
                    world=blend_rotation(ready_world[j],world,engage*engage*(3-2*engage))
                world_q.append(world)
                local = product(world, inverse(parent_q))
                if previous[j] and sum(a*b for a,b in zip(local,previous[j])) < 0:
                    local = tuple(-v for v in local)
                previous[j] = local
                track.extend(POSE.pack(*(round(max(-1,min(1,v))*32767) for v in local),128,128,128))
                rot = rotation(world)
                origin = root if parent < 0 else matrices[parent]@pivots[j]+translations[parent]
                matrices.append(rot)
                translations.append(origin-rot@pivots[j])
            # Plant the lower sole on every sampled pose. The other foot remains
            # free to lift during a stride, wind-up or follow-through.
            low = min((points@matrices[j][1]+translations[j][1]).min() for j,points in soles.items())
            lift = .035 - MODEL_ORIGIN - low
            root[1] += lift
            if source==1 and frame==0: ready_root=root.copy()
            struct.pack_into('<I3fH',track,key_table+32*frame,pose_offset,*root,0xffff)
            if source != 1:
                line = blade_line@matrices[26].T + translations[26]
                line[:,1] += MODEL_ORIGIN + lift
                curves.extend(struct.pack('<6f', *line.ravel()))
        SEQUENCE.pack_into(track, entry, target, frames, frames, record[3], key_table, time_table)
    append_reactions(track, targets, pivots, parents, ready_world, ready_root, contact)
    struct.pack_into('<I', prefix, 12, len(track))
    return prefix + track + male[sx+size:], curves
