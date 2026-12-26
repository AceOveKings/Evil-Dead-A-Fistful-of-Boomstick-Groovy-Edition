"""Fit individual phalanges and nails to the ten finger openings on the retail palms."""
from collections import Counter, defaultdict
import math

import numpy as np

from build_ash_model import VERTEX
from build_costume_preview import REGISTERS


def fitted_digits(vertices,triangles,uv):
    records=[VERTEX.unpack(v) for v in vertices]
    def ramp(x,a,b):
        q=float(np.clip((x-a)/(b-a),0,1))
        return q*q*(3-2*q)
    def skin(wrist,base,a,b):
        outer=round(255*b)
        inner=round((255-outer)*(1-a))
        return (REGISTERS[wrist],REGISTERS[base],REGISTERS[base+1],inner,255-inner-outer,outer)
    def knuckle_skin(v):
        x=abs(v[0]);wrist=17 if v[0]>0 else 26
        for base in (wrist+1,wrist+3):
            if v[3] in (REGISTERS[base],REGISTERS[base+1]):
                return skin(wrist,base,ramp(x,4.82,5.22),ramp(x,5.36,5.70))
        return v[3:9]
    result=[VERTEX.pack(*v[:3],*knuckle_skin(v),*v[9:12],*uv('hand',*np.clip(v[12:],0,1))) for v in records]
    faces=[]
    fingers=defaultdict(list)
    centers=np.array((-.115,-.267,-.438,-.580))
    for tri in triangles:
        v=max((records[i] for i in tri),key=lambda r: abs(r[0]))
        thumb={REGISTERS[j] for j in ((22,23) if v[0]>0 else (31,32))}
        if all(records[i][3] in thumb for i in tri):
            # The retail thumb is two capped blocks with separate, rigid
            # influences. Replace both, including the hinge beside the web.
            fingers[(-1 if v[0]<0 else 1,4)]
            continue
        if abs(v[0])>5.44 and v[2]<.02:
            finger=int(np.argmin(abs(centers-v[2])))
        else:
            faces.append(tri)
            continue
        fingers[(-1 if v[0]<0 else 1,finger)].append(tri)
    if len(fingers)!=10:
        raise ValueError('Unexpected retail hand topology')
    yaxis=np.array((0.,1.,0.))
    for (side,digit),discarded in fingers.items():
        # The four corners of each opening keep the parent palm's exact
        # position and joint weights, including across a duplicated UV seam.
        ids={records[i][:3]:i for t in discarded for i in t}
        e=Counter(tuple(sorted((records[a][:3],records[b][:3])))
                  for t in discarded for a,b in zip(t,t[1:]+t[:1]))
        corners={i for edge,count in e.items() if count==1 for i in edge}
        if digit!=4 and len(corners)!=4:raise ValueError('Expected a four-sided finger root')
        root=np.mean(list(corners),axis=0) if corners else np.array((side*4.47,9.22,-.20))
        axis=np.array((side,0,(.081,.031,-.027,-.120,.78)[digit]))
        axis/=np.linalg.norm(axis)
        across=np.array((-side*axis[2],0.,abs(axis[0])))
        def corner(a):
            direction=math.cos(a)*yaxis+math.sin(a)*across
            return ids[max(corners,key=lambda p: np.dot(np.asarray(p)-root,direction))]
        corners=[corner(math.pi/4+k*math.pi/2) for k in range(4)] if corners else []
        length=(.86,.96,.88,.70,.51)[digit]
        width=(.083,.086,.080,.071,.100)[digit]
        depth=(.098,.100,.095,.085,.092)[digit]
        bones=(18,18,20,20,22) if side>0 else (27,27,29,29,31)
        base=bones[digit]
        def surface(t,cs,sn):
            pip=math.exp(-((t-.44)/.095)**2)
            dip=math.exp(-((t-.72)/.067)**2)
            pad=math.exp(-((t-.85)/.13)**2)
            end=math.sqrt(max(0.,1-max(0.,(t-.88)/.12)**2))
            ry=depth*(1-.29*t+.13*pip+.09*dip+.08*pad)*end
            rz=width*(1-.31*t+.13*pip+.09*dip+.14*pad)*end
            bow=(.030*math.sin(t*math.pi)-.075*t*t)*(.72 if digit==4 else 1.)
            center=root+axis*(length*t)+yaxis*bow
            if digit==4:
                center=np.array((side*(4.47+1.04*t),9.22-.093*t-.008*math.sin(t*math.pi),
                                 -.20+.88*t-.25*t*t))
                web=1.+.52*(1-ramp(t,.12,.58))
                tangent=np.array((side*1.04,0.,.88-.50*t))
                lateral=np.array((-side*tangent[2],0.,1.04))/np.linalg.norm(tangent)
                return center+ry*web*cs*yaxis+rz*web*sn*lateral
            return center+ry*cs*yaxis+rz*sn*across
        def weights(t):
            wrist=17 if side>0 else 26
            if digit==4:
                return skin(wrist,base,ramp(t,.06,.33),ramp(t,.37,.66))
            x=abs(root[0]+axis[0]*length*t)
            return skin(wrist,base,ramp(x,4.82,5.22),ramp(x,5.36,5.70))
        def add(t,cs,sn,tex,offset=0):
            p=surface(t,cs,sn)+offset*yaxis
            n=cs*yaxis+sn*across+max(0.,(t-.86)/.14)*axis
            if cs==0 and sn==0:n=-axis
            n/=max(1.e-8,np.linalg.norm(n))
            result.append(VERTEX.pack(*p,*weights(t),*n,*tex))
            return len(result)-1
        def face(a,b,c):
            faces.append((a,b,c) if side>0 else (a,c,b))
        uv_mid=(.63,.46,.285,.105,.87)[digit]
        def skin_uv(t,sn):
            if digit==4:
                # The thumb is the diagonal island along the bottom of the retail map.
                return uv('hand',.33+.238*t,.65+.26*t+.035*sn)
            return uv('hand',.42+.455*t,uv_mid+.047*sn)
        previous=None
        segments=12
        rings=(.10,.22,.34,.41,.47,.55,.65,.72,.78,.86,.90,.95,.982,.996)
        for t in ((.0,.05)+rings if digit==4 else rings):
            ring=[]
            for i in range(segments):
                a=math.pi/4+math.tau*i/segments
                cs,sn=math.cos(a),math.sin(a)
                ring.append(add(t,cs,sn,skin_uv(t,sn)))
            if previous is None and not corners:
                cap=add(t,0,0,skin_uv(t,0))
                for j in range(segments):face(cap,ring[(j+1)%segments],ring[j])
            elif previous is None:
                for k in range(4):
                    a,b=corners[k],corners[(k+1)%4]
                    c,d,e,f=(ring[(3*k+j)%segments] for j in range(4))
                    face(a,b,e);face(a,e,d);face(a,d,c);face(b,f,e)
            else:
                for j in range(segments):
                    k=(j+1)%segments
                    face(previous[j],previous[k],ring[k]);face(previous[j],ring[k],ring[j])
            previous=ring
        tip=add(1,1,0,skin_uv(1,0))
        for j in range(segments):face(previous[j],previous[(j+1)%segments],tip)
        # The plate conforms to the top of the last phalanx. Its curved rim
        # stays flush at the sides and the free edge is visible in profile.
        def nail(rad,a):
            u=rad*math.sin(a);v=rad*math.cos(a)
            t=.805+.132*v
            sn=.76*u
            return add(t,math.sqrt(1-sn*sn),sn,uv('nail',.5+.48*u,.5+.48*v),
                       .002+.009*(1-rad**2))
        center=nail(0,0)
        inner=[nail(.54,math.tau*i/16) for i in range(16)]
        rim=[nail(1,math.tau*i/16) for i in range(16)]
        for j in range(16):
            k=(j+1)%16
            face(center,inner[k],inner[j]);face(inner[j],inner[k],rim[k]);face(inner[j],rim[k],rim[j])
    # Old distal vertices no longer contribute to bounds or skinning.
    used=sorted({i for t in faces for i in t})
    compact={old:new for new,old in enumerate(used)}
    return [result[i] for i in used],[tuple(compact[i] for i in t) for t in faces]
