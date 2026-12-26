"""Author the five additional Lake attacks and their continuous contact tracks.

Coordinates are Jason's model space with the ice at y=0 and forward along +Z.
Only the private Jason CXBD is edited. Stock enemies retain their original clips.
"""
import math
import struct

import numpy as np

from crystal_lake_stage import Rig, blend_rotation, mix, point, rotate, step, unit
from jason_animations import MODEL_ORIGIN, POSE, SEQUENCE, skeleton, source_frames

# Ash's chainsaw script plays 78 -> 286 -> 288 on the victim. Keep all
# three intact. Slot 300 is free on the lake's private actor.
CHOKE, FLING, CHOP, CROSSCUT, RUSH = 282, 283, 284, 285, 300
LENGTHS = {CHOKE:63, FLING:51, CHOP:49, CROSSCUT:80, RUSH:43}
X, Y, Z = np.eye(3)


def curve(f, keys):
    """Cubic Hermite in pose space, with zero velocity at local extrema."""
    keys = np.asarray(keys, float)
    t, v = keys[:,0], keys[:,1:]
    i = int(np.clip(np.searchsorted(t,f)-1,0,len(t)-2))
    dt = t[i+1]-t[i]
    u = np.clip((f-t[i])/dt,0,1)
    d = np.diff(v,axis=0)/np.diff(t)[:,None]
    a,b = d[:-1],d[1:]
    tangents = np.zeros_like(v)
    np.divide(2*a*b,a+b,out=tangents[1:-1],where=a*b>0.)
    return (mix(v[i],v[i+1],u*u*(3-2*u)) +
            dt*u*(1-u)*((1-u)*tangents[i]-u*tangents[i+1]))


def quaternion(matrix):
    """Inverse of the game's row-vector quaternion convention, including pi."""
    a,b,c = matrix
    d = np.diag(matrix)
    k = int(np.argmax(np.r_[1.+2*d-d.sum(),1.+d.sum()]))
    q = np.zeros(4)
    cross = np.array((b[2]-c[1],c[0]-a[2],a[1]-b[0]))
    if k==3:
        q[3]=1.+d.sum()
        q[:3]=cross
    else:
        q[:3]=matrix[k]+matrix[:,k]
        q[k]=1.+2*d[k]-d.sum()
        q[3]=cross[k]
    return unit(q)


# Body keys: pelvis offset, spine pitch, yaw, side bend. Hand keys: wrist
# position, blade azimuth, elevation, edge roll. Angles are in degrees.
READY = (-2.84,7.01,.85,-29,-63,0)
REST = (3.36,7.09,.99)
DOWN = (-3.35,7.27,0.,-32,-56,0)
BODY = (0.,0.,0.,0.,0.,0.)


def action(clip,f):
    end = LENGTHS[clip]-1
    def path(rest,*keys):
        return curve(f,[(0,*rest),*keys,(end,*rest)])

    if clip==CHOKE:
        # Dip into the catch, drive up through the legs, then fold forward
        # over the planted lead foot. The drop accelerates until impact.
        body=path(BODY,
            (9,.3,-.83,.1,9,18,-5),(18,.12,-.85,1.,18,-36,-6),
            (22,.07,-1.25,1.12,19,-42,-7),(31,.09,.08,.72,-7,-24,5),
            (36,.19,.15,.68,-8,-21,6),(39,.23,-.09,.62,-5,-23,4),
            (42,.04,-.74,.82,15,-34,-8),(45,.32,-2.42,1.38,49,-34,-18),
            (47,.36,-2.92,1.5,59,-31,-21),(51,.32,-2.68,1.33,52,-27,-18),
            (57,.04,-.93,.63,22,-16,-8))
        left=path(REST,(8,3.6,10.2,1.45),(17,.75,9.,5.8),(21,.92,8.56,5.83),
                  (28,1.68,13.07,5.11),(34,2.17,15.04,4.42),(38,2.36,15.14,4.31),
                  (41,2.29,12.42,5.55),(43,2.21,9.36,6.02),(45,2.14,4.74,6.42),
                  (47,2.03,2.04,6.39),(51,1.97,3.16,5.72),(57,3.46,6.4,2.63))
        right=path(READY,(11,-3.1,7.3,-.35,-42,-41,20),
                   (22,-3.2,6.4,-1.68,-52,-36,20),(36,-3.54,7.51,-.82,-32,-58,4),
                   (43,-4.0,7.98,-2.31,-76,-32,24),(47,-3.87,6.18,-2.49,-99,-19,25),
                   (52,-3.89,6.07,-2.19,-95,-25,19))
    elif clip==FLING:
        body=path(BODY,(7,.43,-.62,.17,5,21,-8),(14,.25,-1.,.95,14,-34,-7),
                  (22,.58,-.55,.46,4,-9,-9),(32,-.49,-.58,1.,20,-69,12),
                  (39,-.52,-.84,.51,18,-60,10))
        left=path(REST,(7,3.75,9.43,1.93),(14,.85,8.79,5.9),(20,1.77,9.2,4.43),
                  (24,1.2,10.4,4.6),(30,-1.88,10.28,5.47),(35,-3.63,8.96,3.53),
                  (42,.13,7.02,2.88))
        right=path(READY,(10,-4.2,7.62,.81,-48,-35,24),
                   (22,-3.43,8.2,-.18,-77,-40,30),(34,-3.31,8.31,-2.94,-95,-39,30))
    elif clip==CHOP:
        body=path(BODY,(10,-.32,-.48,-.42,-4,-25,7),(17,-.16,-.07,-.67,-12,-32,6),
                  (25,.05,-.96,1.,18,31,-8),(30,.25,-1.62,1.24,37,42,-11),
                  (35,.25,-1.57,1.14,34,40,-10))
        left=path(REST,(12,1.42,10.5,3.51),(18,1.18,10.67,3.95),
                  (28,3.2,6.76,.38),(35,3.71,6.25,.59))
        right=path(READY,(7,-4.61,10.32,1.47,-50,16,0),
                   (15,-2.1,14.85,-.3,-19,112,0),(19,-1.63,15.02,-.37,-14,116,0),
                   (22,-1.03,13.74,3.66,-4,53,0),(25,-.32,9.89,5.95,1,0,0),
                   (30,-.16,5.24,5.68,3,-46,0),(35,-.19,5.35,5.39,2,-45,0),
                   (42,-2.75,7.34,3.34,-22,-38,0))
    elif clip==RUSH:
        body=path(BODY,(8,-.04,-1.26,-.56,21,-26,-7),(14,.24,-1.38,-.63,26,-39,-11),
                  (21,.21,-1.36,1.19,37,-54,-12),(29,.24,-1.22,1.32,37,-51,-10),
                  (34,.03,-.97,.9,24,-19,-4))
        left=path(REST,(12,.15,9.,2.66),(19,-.61,7.75,3.24),
                  (29,-.56,7.93,3.28),(34,2.27,7.67,2.68))
        right=path(READY,(12,-3.52,7.16,-1.41,-93,-42,14),
                   (21,-2.38,6.25,-2.01,-123,-31,28),(31,-2.07,6.1,-1.91,-124,-34,31))
    else:
        raise ValueError(f'No procedural attack {clip}')
    return body,left,right


class CombatRig(Rig):
    def __init__(self,anim,soles,blade):
        joints,self.parent,clips,start,_=skeleton(anim)
        self.pivots=np.asarray([j[1:] for j in joints])
        self.children=[[k for k in range(len(joints)) if self.descends(k,j)] for j in range(len(joints))]
        self.clips={}
        for clip in (305,306,307):
            record=clips[clip][1]
            self.clips[clip]=list(source_frames(anim,start,record,len(joints),record[2]))
        self.ready=self.pose(305,0)
        self.ready[:,1,3]+=MODEL_ORIGIN
        self.soles=soles
        self.blade=blade
        axis=unit(blade[1]-blade[0])
        across=unit(np.cross(Y,axis))
        self.edge=np.column_stack((across,np.cross(axis,across),axis))
        self.palm=self.pivots[17]+(.89,-.18,.06)

    def set_axis(self,m,j,r,w):
        old=m[j,:3,:3]
        self.turn(m,j,blend_rotation(old,r,w)@old.T)

    def strike(self,clip,f):
        if clip==CROSSCUT:
            # The original forehand finishes in the backhand's wind-up.
            # Only blend at that turnaround, outside either contact window.
            pose=self.pose(306,f,(307,f-19),step(f,22,27))
            pose[:,1,3]+=MODEL_ORIGIN
            return pose
        body,left,right=action(clip,f)
        m=self.ready.copy()
        w=step(f,0,7)*(1.-step(f,LENGTHS[clip]-9,LENGTHS[clip]-1))
        m[:,:3,3]+=body[:3]
        pitch,yaw,lean=np.radians(body[3:])
        self.turn(m,1,rotate(Y,.29*yaw))
        self.turn(m,10,rotate(Y,yaw)@rotate(X,pitch)@rotate(Z,lean))
        self.turn(m,12,rotate(Z,-lean*.72)@rotate(X,-pitch*.65)@rotate(Y,-yaw*.78))

        # Shift the centre of mass, keeping a wide planted stance. The rush
        # alternates two short push-offs as the controller advances the root.
        for j,side in ((2,-1),(6,1)):
            ankle=j+2
            shoe=point(self.ready[ankle],self.pivots[ankle])
            foot=np.array([1.42*side,1.,side*1.02])
            if clip==RUSH:
                phase=(f-15)*math.pi/5.8 + (math.pi if side<0 else 0.)
                power=step(f,11,17)*(1.-step(f,28,35))
                foot[2]+=power*(1.89*math.cos(phase)-side)
                foot[1]+=power*1.05*max(0.,-math.sin(phase))
            self.reach(m,j,j+1,ankle,self.pivots[ankle],mix(shoe,foot,w),np.array((side*.25,0.,1.)))
            self.set_axis(m,ankle,rotate(Y,side*.15),w)

        self.reach(m,15,16,17,self.pivots[17],left,np.array((.92,-1.,-.36)))
        self.reach(m,24,25,26,self.pivots[26],right[:3],np.array((-1.,-.68,-.35)))
        if clip in (CHOKE,FLING):
            # Free hand opens ahead of contact. The thumb opposes the
            # fingers as they curl shut, then reopens just before release.
            grip=step(f,13,20)*(1.-step(f,43,47)) if clip==CHOKE else step(f,11,17)*(1.-step(f,28,33))
            palm=rotate(Y,-1.71+.008*body[4])@rotate(X,-1.22)
            if clip==CHOKE:
                palm=rotate(X,1.14*step(f,38,46)*(1.-step(f,51,60)) - .51*step(f,23,32)*(1.-step(f,38,43)))@palm
            self.set_axis(m,17,palm,w)
            for j in range(18,24):
                angle=(.83,.91,.96,1.05,.27,.32)[j-18]
                self.set_axis(m,j,m[self.parent[j],:3,:3]@rotate(Z,-angle*grip),w)
        else:
            self.set_axis(m,17,m[16,:3,:3],w)

        az,alt,roll=np.radians(right[3:])
        held=rotate(Y,az)@rotate(X,-alt)@rotate(Z,roll)@self.edge.T
        self.set_axis(m,26,held,w)
        # Blend limb IK at the endpoints as a hierarchy so no joint
        # stretches even when entering from the moving stalk pose.
        if w<1.:
            for j in (2,3,4,6,7,8,15,16,17,24,25,26):
                self.set_axis(m,j,self.ready[j,:3,:3],1.-w)
        low=min((sole@m[j,1,:3]+m[j,1,3]).min() for j,sole in self.soles.items())
        m[:,1,3]+=.035-low
        return m

    def contact(self,clip,m):
        if clip in (CHOKE,FLING):
            return (point(m[17],self.pivots[17]),point(m[17],self.palm))
        if clip==RUSH:
            # Collar to outside of the tucked shoulder.
            return (point(m[11],self.pivots[11]+Z*.94),
                    point(m[15],self.pivots[15]+Z*.93))
        return self.blade@m[26,:3,:3].T+m[26,:3,3]


def add_moves(anim,curves,soles,blade):
    rig=CombatRig(anim,soles,blade)
    _,parents,clips,start,length=skeleton(anim)
    if not set(LENGTHS).issubset(clips) or max(LENGTHS)>310 or curves[:4]!=b'JBL1':
        raise ValueError('Unexpected Jason animation directory or contact tracks')
    prefix=bytearray(anim[:start])
    track=bytearray(anim[start:start+length])
    curves=bytearray(b'JBL2')+curves[4:]
    for clip,count in LENGTHS.items():
        curves.extend(struct.pack('<HH',clip,count))
        keys=len(track)
        track.extend(bytes(32*count))
        times=len(track)
        track.extend(range(count))
        if len(track)%2: track.append(0)
        previous=np.zeros((len(parents),4))
        for f in range(count):
            m=rig.strike(clip,f)
            root=point(m[0],rig.pivots[0])-Y*MODEL_ORIGIN
            struct.pack_into('<I3fH',track,keys+32*f,len(track),*root,0xffff)
            for j,parent in enumerate(parents):
                local=m[j,:3,:3]
                if parent>=0: local=m[parent,:3,:3].T@local
                q=quaternion(local)
                if np.dot(previous[j],q)<0: q=-q
                previous[j]=q
                track.extend(POSE.pack(*np.rint(q*32767).astype(int),128,128,128))
            curves.extend(struct.pack('<6f',*np.ravel(rig.contact(clip,m))))
        entry,record=clips[clip]
        SEQUENCE.pack_into(track,entry,clip,count,count,record[3],keys,times)
    struct.pack_into('<I',prefix,12,len(track))
    return prefix+track+anim[start+length:],curves
