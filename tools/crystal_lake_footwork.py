"""World-space boot placements for Ash's dock approach and recoil on the ice."""
import math
import numpy as np


DECK_HEIGHT, DECK_END = 2.48, 20.
# Touch time, side (+1 = left), lane center x, ankle z, facing in radians.
# Each boot stays on this footprint until the other boot takes the weight.
CONTACTS = (
    (-.61, 1, 2.55, 3.6, -.05), (-.14,-1, 2.5, 5.6, -.05),
    (.40, 1, 2.43, 7.8, -.05), (.98,-1, 2.32,10.3, -.05),
    (1.56,1, 2.21,12.9, -.04), (2.14,-1, 2.11,15.5, -.035),
    (2.74,1, 2.03,17.85,-.025), (3.52,-1, 1.99,21.87, .015),
    (4.21,1, 1.97,24.4, .055), (4.81,-1, 1.96,26.8, .11),
    (5.42,1, 1.95,29.1, .22), (6.01,-1, 1.96,31.0, .44),
    (6.56,1, 1.98,33.25,.68), (6.92,-1, 1.92,32.4,.80),
    (9.33,1, .34,30.7,.82), (9.89,-1,-1.25,28.8,.84),
    (10.47,1,-3.02,27.6,.84), (10.91,-1,-4.,25.7,.84),
    (11.22,1,-4.,26.23,.84),
)


def eased(x):
    x=float(np.clip(x,0,1))
    return x*x*(3-2*x)


def curve(keys, t):
    """Monotone Hermite interpolation. A hold has zero velocity at both ends."""
    times,values,slopes=keys
    if t<=times[0]: return values[0]
    if t>=times[-1]: return values[-1]
    i=np.searchsorted(times,t)-1
    span=times[i+1]-times[i]
    u=(t-times[i])/span
    return ((1+2*u)*(1-u)**2*values[i]+u*(1-u)**2*span*slopes[i]
            +u*u*(3-2*u)*values[i+1]+u*u*(u-1)*span*slopes[i+1])


def track(rows):
    rows=np.asarray(rows,dtype=float)
    t,v=rows[:,0],rows[:,1:]
    d=np.diff(v,axis=0)/np.diff(t)[:,None]
    slopes=np.zeros_like(v)
    slopes[0],slopes[-1]=d[0],d[-1]
    for i,(a,b) in enumerate(zip(d,d[1:]),1):
        same=a*b>0
        slopes[i,same]=2*a[same]*b[same]/(a[same]+b[same])
    return t,v,slopes


# Keep momentum across successive footprints, including the transfer down.
BODY=track(((0,2.5,5.7,DECK_HEIGHT,-.05), (2.45,2.07,16.5,DECK_HEIGHT,-.03),
            (2.92,2.02,18.35,DECK_HEIGHT,-.01),(3.52,1.99,20.58,.57,.015),
            (3.94,1.97,22.45,0,.035),(5.37,1.95,28.30,0,.20),
            (6.37,1.97,31.9,0,.54),(6.96,1.96,33.0,0,.80),
            (8.76,1.96,33.0,0,.80),(9.38,.42,31.22,0,.82),
            (10.43,-2.68,27.88,0,.84),(11.20,-4.,26.,0,.84),(17,-4.,26.,0,.84)))
PHASE=track([(row[0],17+i*11) for i,row in enumerate(CONTACTS[:14])])


def footprint(row):
    _,side,x,z,yaw=row
    return np.array((x+side*.87*math.cos(yaw),DECK_HEIGHT if z<DECK_END else 0.,z))


def foot_target(t,side):
    old=next(i for i,r in enumerate(CONTACTS) if r[1]==side)
    for i,r in enumerate(CONTACTS):
        if i<=old or r[1]!=side: continue
        if t>=r[0]:
            old=i
            continue
        previous=CONTACTS[old]
        start=max(CONTACTS[i-1][0]+.065,r[0]-.64)
        if t<=start:break
        u=(t-start)/(r[0]-start)
        a,b=footprint(previous),footprint(r)
        descending=a[1]>b[1]
        s=eased(1.38*u if descending else u)
        ankle=a+(b-a)*s
        arc=math.sin(math.pi*u)**2
        ankle[1]+=.68*arc
        pitch=-.10*arc
        if descending:
            # The whole heel clears the last snow-covered plank before it descends.
            crossing=(DECK_END+.72-a[2])/(b[2]-a[2])
            # Inverse smoothstep gives the instant when the heel clears.
            release=(.5-math.sin(math.asin(1-2*crossing)/3))/1.38
            # Once the leading boot is on the ice, the trailing boot only
            # needs a little clearance. Let it follow the drop without a kick.
            following=CONTACTS[i-1][3]>DECK_END
            clear=eased((u-release)/((.79 if following else 1.)-release))
            ankle[1]=a[1]*(1-clear)+(.23 if following else .70)*arc
            if following:pitch=.10*arc*clear
        return ankle,previous[4]+(r[4]-previous[4])*s,pitch
    return footprint(CONTACTS[old]),CONTACTS[old][4],0.
