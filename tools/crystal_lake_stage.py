"""Blocking and skeletal animation for the frozen-lake opening, in map-local units."""
import math
import struct
from functools import lru_cache

import numpy as np

from jason_animations import BUILD, rotation, skeleton, source_frames
from crystal_lake_footwork import BODY, PHASE, curve, foot_target


FPS, DURATION = 30, 17
DOCK_DECK, DOCK_SNOW, DOCK_END_Z = 2.35, .13, 20.
ASH_END = np.array((-4.,0.,26.))
LAND = np.array((16.5,0.,44.45))
POOL = np.array((18.,0.,54.))
MASK = np.array((13.15,.996,44.75))
JASON_YAW = math.atan2(*(ASH_END-LAND)[[0,2]])
GRIP, LIFT, SEATED = 12.08, 12.21, 14.50


def unit(v):
    return v/max(np.linalg.norm(v),1.e-9)


def step(t,a,b):
    t=np.clip((t-a)/(b-a),0.,1.)
    return t*t*(3-2*t)


def mix(a,b,t):
    return (1-t)*np.asarray(a)+t*np.asarray(b)


def rotate(axis,angle):
    a,b,c=unit(np.asarray(axis,dtype=float))
    skew=np.array(((0,-c,b),(c,0,-a),(-b,a,0)))
    return np.eye(3)+math.sin(angle)*skew+(1-math.cos(angle))*(skew@skew)


def transform(r=None,p=(0,0,0)):
    m=np.eye(4)
    if r is not None: m[:3,:3]=r
    m[:3,3]=p
    return m


def point(m,p):
    return m[:3,:3]@p+m[:3,3]


def aim(a,b):
    a,b=unit(a),unit(b)
    axis=np.cross(a,b); length=np.linalg.norm(axis)
    if length<1.e-8: return np.eye(3)
    return rotate(axis,math.atan2(length,np.dot(a,b)))


def blend_rotation(a,b,f):
    if f<=0:return a
    if f>=1:return b
    delta=a.T@b
    v=np.array((delta[2,1]-delta[1,2],delta[0,2]-delta[2,0],delta[1,0]-delta[0,1]))
    angle=math.atan2(np.linalg.norm(v)*.5,np.clip((np.trace(delta)-1)*.5,-1.,1.))
    if angle<1.e-7:return a
    if np.linalg.norm(v)<1.e-7:
        v=np.linalg.eigh(delta+delta.T)[1][:,-1]
    return a@rotate(v,f*angle)


# Physical mask coordinates. The fingers hook behind the broken cheek edge
# and the opposed thumb presses the enamel from the front.
def grip_socket():
    along=unit(np.array((-.18,.98,-.04)))
    back=np.array((.24,.03,.972))
    back=unit(back-np.dot(back,along)*along)
    axes=np.column_stack((along,back,np.cross(along,back)))
    axes=axes@rotate((1,0,0),.386)@rotate((0,1,0),-.239)@rotate((0,0,1),.634)
    return transform(axes,(.362,-1.49,.163))


HAND_IN_MASK=grip_socket()
MASK_IN_HAND=np.linalg.inv(HAND_IN_MASK)
# Rest the shell on the broken rim with the opening facing the incoming thumb.
FLOOR_ORIENT=rotate((0,1,0),2.04368)@rotate((1,0,0),-2.49582)@rotate((0,0,1),-.52360)
MASK_SCALE=np.diag(np.array((1.78,1.73,1.73))*BUILD)


class Rig:
    def __init__(self,path,clips):
        data=path.read_bytes()
        anim=data[40+sum(struct.unpack_from('<5I',data,20)):]
        joints,self.parent,seq,sx,_=skeleton(anim)
        self.pivots=np.asarray([j[1:] for j in joints])
        self.children=[[k for k in range(len(joints)) if self.descends(k,j)] for j in range(len(joints))]
        self.clips={}
        for clip in clips:
            r=seq[clip][1]
            self.clips[clip]=list(source_frames(anim,sx,r,len(joints),r[2]))

    def descends(self,k,j):
        while k!=j and k>=0: k=self.parent[k]
        return k==j

    def pose(self,clip,frame,other=None,blend=0.):
        def sample(c,f):
            keys=self.clips[c]; k=int(math.floor(f)); t=f-k
            a,qa=keys[k%len(keys)]; b,qb=keys[(k+1)%len(keys)]
            return mix(a,b,t),mix(qa,np.where(np.sum(qa*qb,axis=1)[:,None]<0,-qb,qb),t)
        root,q=sample(clip,frame)
        if other and blend:
            rb,qb=sample(*other)
            root=mix(root,rb,blend)
            q=mix(q,np.where(np.sum(q*qb,axis=1)[:,None]<0,-qb,qb),blend)
        q/=np.linalg.norm(q,axis=1)[:,None]
        out=[]
        for j,(quat,piv,parent) in enumerate(zip(q,self.pivots,self.parent)):
            r=rotation(quat)
            m=transform(r,(piv if parent>=0 else root)-r@piv)
            out.append(out[parent]@m if parent>=0 else m)
        return np.asarray(out)

    def turn(self,m,j,r):
        pivot=point(m[j],self.pivots[j])
        delta=transform(r,pivot-r@pivot)
        ids=self.children[j];m[ids]=delta@m[ids]

    def reach(self,m,upper,lower,hand,tip,target,pole):
        # Preserve bone lengths and elbow direction when reaching or planting a foot.
        a=point(m[upper],self.pivots[upper]); b=point(m[lower],self.pivots[lower])
        c=point(m[hand],tip)
        l1,l2=np.linalg.norm(b-a),np.linalg.norm(c-b)
        axis=unit(target-a)
        distance=np.clip(np.linalg.norm(target-a),abs(l1-l2)+.001,l1+l2-.001)
        along=(l1*l1-l2*l2+distance*distance)/(2*distance)
        side=unit(pole-axis*np.dot(pole,axis))
        elbow=a+axis*along+side*math.sqrt(max(0,l1*l1-along*along))
        self.turn(m,upper,aim(b-a,elbow-a))
        now=point(m[lower],self.pivots[lower])
        self.turn(m,lower,aim(point(m[hand],tip)-now,a+axis*distance-now))


def ash_pose(rig,t):
    walk=1-step(t,6.47,6.98)
    retreat=step(t,8.76,9.21)*(1-step(t,10.50,11.20))
    phase=curve(PHASE,t)[0] if t<8.76 else 6-(t-8.76)*20
    m=rig.pose(0,t*22,(1,phase),max(walk,.80*retreat))
    x,z,height,yaw=curve(BODY,t)
    p=np.array((x,height,z))
    basis=rotate((0,1,0),yaw)
    legs=[]
    # Carry a small bend through the stride so a passing ankle never forces
    # the torso to stop and bob at the extension limit of the other knee.
    leaving=step(t,3.48,4.00)
    drop=(.47*(1-leaving)+.15*leaving*(1-step(t,6.02,6.88))+
          .12*step(t,2.72,3.22)*(1-leaving)+
          .44*step(t,8.75,9.15)*(1-step(t,10.55,11.19)))
    for side,hip in ((1,32),(-1,36)):
        knee,ankle,toe=hip+1,hip+2,hip+3
        sole,direction,pitch=foot_target(t,side)
        pivot=rig.pivots[ankle]
        goal=basis.T@(sole+np.array((0,pivot[1]+.018,0))-p)
        thigh=point(m[hip],rig.pivots[hip])
        chain=rig.pivots[[hip,knee,ankle]]
        length=np.linalg.norm(np.diff(chain,axis=0),axis=1).sum()-.06
        reach=math.sqrt(max(.1,length**2-np.sum((thigh-goal)[[0,2]]**2)))
        drop=max(drop,thigh[1]-goal[1]-reach)
        sole_basis=rotate((0,1,0),direction-yaw)@rotate((1,0,0),pitch)
        legs.append((side,hip,knee,ankle,toe,pivot,goal,sole_basis))
    m[:,1,3]-=drop
    for side,hip,knee,ankle,toe,pivot,goal,sole_basis in legs:
        rig.reach(m,hip,knee,ankle,pivot,goal,np.array((side*.10,0.,1.)))
        rig.turn(m,ankle,sole_basis@m[ankle,:3,:3].T)
        rig.turn(m,toe,sole_basis@m[toe,:3,:3].T)
    notice=step(t,2.38,4.26)*(1-step(t,7.38,8.05))
    rig.turn(m,5,rotate((0,1,0),.22*notice)@rotate((1,0,0),.29*notice))
    return m,transform(basis,p)


def jason_body(rig,t):
    m=rig.pose(305,2.7*math.sin(t*.7)+3.)
    # The NPC's native skinning origin sits above the soles.
    m[:,1,3]+=7.5
    p=POOL.copy()
    p[1]=-16+10.6*step(t,7.07,8.45)
    leap=np.clip((t-8.44)/1.05,0.,1.)
    tuck=math.sin(math.pi*leap)
    p=mix(p,LAND,step(t,8.44,9.49))
    p[1]+=6.65*4*leap*(1-leap)
    yaw=JASON_YAW-.40*(1-step(t,13.95,15.45))
    world=transform(rotate((0,1,0),yaw),p)
    catch=step(t,9.35,9.60)*(1-step(t,9.60,10.11))
    crouch=step(t,10.28,11.94)*(1-step(t,12.04,14.00))
    ankle=[np.array((-1.35,.94,.77)),np.array((1.36,.94,-.82))]
    m[:,1,3]-=5.2*crouch+1.95*catch
    m[:,2,3]-=.86*crouch
    rig.turn(m,10,rotate((1,0,0),1.12*crouch+.21*catch+.19*tuck))
    rig.turn(m,13,rotate((1,0,0),-.56*crouch+.18*(1-step(t,13.9,15.3))))
    for upper,lower,foot,at in ((2,3,4,ankle[0]),(6,7,8,ankle[1])):
        at+=np.array((0,2.85 if foot==8 else 1.60,1.75 if foot==8 else -.5))*tuck
        rig.reach(m,upper,lower,foot,rig.pivots[foot],at,np.array((.10 if foot==8 else -.10,0.,1.)))
        rig.turn(m,foot,rotate((1,0,0),.23*tuck)@m[foot,:3,:3].T)
    return m,world,tuck


def face_socket(m):
    return m[13]@transform(p=np.array((0,10.78,.48))*BUILD)


def elbow_pole(hand_dir):
    return -hand_dir+np.array((.24,-.16,0))


def forearm_for_grip(sleeve,palm,axis):
    # Compare the back of the hand after removing wrist flexion. Only the
    # rotation about the elbow-to-wrist axis belongs to forearm pronation.
    back=np.array((0.,1.,0.))
    back=unit(back-axis*np.dot(axis,back))
    relative=sleeve.T@palm
    turned=aim(relative@axis,axis)@relative@back
    twist=math.atan2(axis@np.cross(back,turned),back@turned)
    return sleeve@rotate(axis,.85*twist)


@lru_cache(maxsize=2)
def lift_keys(rig):
    keys=[]
    for t in (LIFT,SEATED):
        m,world,_=jason_body(rig,t)
        mask=np.linalg.inv(world)@transform(FLOOR_ORIENT,MASK) if t==LIFT else face_socket(m)
        socket=mask@HAND_IN_MASK
        orient=socket[:3,:3]
        rig.reach(m,15,16,17,rig.pivots[17],socket[:3,3],elbow_pole(orient[:,0]))
        shoulder,elbow=[point(m[j],rig.pivots[j]) for j in (15,16)]
        axis=unit(rig.pivots[17]-rig.pivots[16])
        sleeve=forearm_for_grip(m[16,:3,:3],orient,axis)
        keys.append((orient,sleeve.T@orient,elbow-shoulder))
    return keys


def arc(a,b,t):
    return blend_rotation(np.eye(3),aim(a,b),t)@a


def through_arc(a,guide,b,t):
    guide=unit(np.asarray(guide))*np.linalg.norm(a)
    return arc(arc(a,guide,t),arc(guide,b,t),t)


def jason_pose(rig,t):
    m,world,tuck=jason_body(rig,t)
    face=world@face_socket(m)
    lift=step(t,LIFT,SEATED)
    carrier=face if t>=SEATED else transform(FLOOR_ORIENT,MASK)
    reach=step(t,10.32,11.83)*(1-step(t,14.90,15.98))
    close=step(t,11.64,GRIP)*(1-step(t,SEATED,14.90))
    socket=carrier@HAND_IN_MASK
    # Spread the hand outside the rim, curl around it, then take its weight.
    socket[:3,3]+=carrier[:3,:3]@np.array((.47,0.,.65))*(1-close)
    neutral=point(m[17],rig.pivots[17])
    orient=world[:3,:3].T@socket[:3,:3]
    target=mix(neutral,world[:3,:3].T@(socket[:3,3]-world[:3,3]),reach)
    target+=np.array((1.4,3.7,2.4))*tuck
    # Keep the elbow behind the grasping hand as the forearm pronates.
    pole=mix((1.,-.22,-.48),elbow_pole(orient[:,0]),reach)
    carrying=LIFT<t<SEATED
    forearm=rig.pivots[17]-rig.pivots[16]
    shoulder=point(m[15],rig.pivots[15])
    if carrying:
        (palm_a,grip_a,upper_a),(palm_b,grip_b,upper_b)=lift_keys(rig)
        palm=blend_rotation(palm_a,palm_b,lift)
        # The palm takes the short arc to the face. Work back through its
        # small wrist bend to find the forearm and where the elbow must go.
        sleeve=palm@blend_rotation(grip_a,grip_b,lift).T
        pole=through_arc(upper_a,(.81,-.52,.28),upper_b,lift)
        target=shoulder+pole+sleeve@forearm
    elif 0<reach<1:
        # Follow the descending shoulder until the rim comes within reach.
        # A locked elbow loses its bend direction right before contact.
        span=np.linalg.norm(rig.pivots[16]-rig.pivots[15])+np.linalg.norm(forearm)
        limit=mix(np.linalg.norm(neutral-shoulder),.89*span,reach)
        distance=np.linalg.norm(target-shoulder)
        margin=.22*reach
        length=min(distance,limit)-max(0.,margin-abs(distance-limit))**2/(4*margin)
        target=shoulder+unit(target-shoulder)*length
    rig.reach(m,15,16,17,rig.pivots[17],target,pole)
    if not carrying and reach>0:
        palm=blend_rotation(m[17,:3,:3],orient,reach)
        sleeve=forearm_for_grip(m[16,:3,:3],palm,unit(forearm))
    if reach>0:
        rig.turn(m,16,sleeve@m[16,:3,:3].T)
        rig.turn(m,17,palm@m[17,:3,:3].T)
    for joint,flex in ((18,.599),(19,1.132),(20,.693),(21,.880),(22,.385),(23,.245)):
        parent=rig.parent[joint]
        curl=rotate((0,0,1),-(.07+close*(flex-.07)))
        if joint==22 or joint==23:
            curl=rotate((0,1,0),mix(.15 if joint==22 else .08,.710 if joint==22 else .161,close))@curl
        native=m[joint,:3,:3].copy()
        rig.turn(m,joint,blend_rotation(native,m[parent,:3,:3]@curl,reach)@native.T)
    if tuck>0:
        rightPalm=np.array((-5.10,9.20,-.31))*BUILD
        swing=point(m[26],rightPalm)+np.array((-1.8,2.8,2.1))*tuck
        rig.reach(m,24,25,26,rightPalm,swing,np.array((-1.,-.3,-.40)))
    if t>=SEATED:
        carrier=face
    elif t>=GRIP:
        current=world@transform(m[17,:3,:3],point(m[17],rig.pivots[17]))
        carrier=current@MASK_IN_HAND
    mask=carrier.copy()
    mask[:3,:3]=carrier[:3,:3]@MASK_SCALE
    return m,world,mask


def camera(t,mask_center):
    # Every cut stays on the same side of the line between the two actors.
    if t<4.28:
        s=t/4.28
        return mix((-17,11,32),(-12.8,7.2,35.8),s),mix((2.8,6.8,6),(1.9,5.2,24.0),s),46
    if t<5.2:
        s=step(t,4.28,5.2)
        return MASK+mix((-2.65,3.15,1.05),(-2.24,2.68,.88),s),MASK,34
    if t<7.08:
        s=step(t,5.2,7.08)
        return mix((-14,7.5,42),(-12.5,6.8,45.5),s),mix((2.3,5.3,29),(3.2,5.1,34),s),46
    if t<9.92:
        s=step(t,7.08,9.53)
        track=mix((18.,.65,54),(16.2,5.8,44.9),s)
        track[1]+=6.7*math.sin(math.pi*np.clip((t-8.44)/1.05,0,1))
        return mix((-.6,5.8,40.4),(-5.4,7.,37.6),s),track,46
    if t<11.58:
        s=step(t,9.92,11.58)
        lower=step(t,10.28,11.84)
        return mix((.4,4.7,41.5),(2.0,3.8,39.2),s),np.array((15.05,5.82-3.65*lower,44.2)),47
    if t<13.30:
        # See the thumb close over the enamel before the rim leaves the ice.
        target=mask_center+np.array((.36,.40,-.20))
        offset=mix((-5.7,3.70,-3.25),(-6.25,3.05,-4.25),step(t,12.15,13.30))
        return target+offset,target,35
    if t<15.45:
        s=step(t,13.30,14.56)
        target=mix(mask_center+np.array((1.1,.65,.55)),(16.3,13.0,44.3),s)
        return mix((4.4,10.4,35.8),(10.2,13.2,37.7),s),target,39-9*s
    s=step(t,15.45,DURATION)
    return mix((-26,11.5,23),(-27,12.0,22),s),np.array((7.5,7.1,36.8)),48
