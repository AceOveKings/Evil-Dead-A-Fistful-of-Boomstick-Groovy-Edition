"""A continuous skinned head and recessed dental arches for the lake encounter."""
import math
from pathlib import Path
import numpy as np
from PIL import Image


FACE_ART=Path(__file__).resolve().parents[1]/'media/crystal-lake/jason-face.png'
# Vertical landmarks on the paint master. The orbit centers match the two
# holes in the independent faceplate. Widths exclude the ears.
PROFILE=np.array([
    (.004,11.635,.013,-.26,.04),(.024,11.616,.206,-.26,.23),
    (.065,11.575,.334,-.265,.34),(.12,11.49,.462,-.27,.45),
    (.19,11.38,.551,-.26,.50),(.28,11.235,.607,-.248,.59),
    (.35,11.10,.618,-.24,.60),(.415,10.905,.617,-.219,.58),
    (.48,10.83,.594,-.215,.56),(.55,10.737,.570,-.212,.55),
    (.609,10.652,.540,-.188,.51),(.65,10.585,.521,-.17,.50),
    (.72,10.467,.496,-.166,.485),(.777,10.387,.477,-.152,.48),
    (.839,10.309,.423,-.123,.47),(.90,10.233,.335,-.083,.435),
    (.95,10.192,.243,-.047,.385),(.979,10.166,.137,-.00,.31),
    (.990,10.154,.022,.02,.21)])
FACE_SCALE=1.58


def smooth(x):
    t=np.clip(x,0.,1.)
    return t*t*(3.-2.*t)


def angular_uv(theta):
    a=np.abs(theta)
    return .5+np.sign(theta)*np.where(a<=math.pi/2,.368*a/(math.pi/2),
                                      .368+.132*(a-math.pi/2)/(math.pi/2))


def paint_coordinates(u,v):
    a=np.abs(u-.5)
    angle=np.sign(u-.5)*np.where(a<=.368,a/.368*math.pi/2,math.pi/2+(a-.368)/.132*math.pi/2)
    radius=np.interp(v,PROFILE[:,0],PROFILE[:,2])
    return .5+radius*np.sin(angle)/FACE_SCALE,angle


def features(s,v):
    """Depth of facial planes, measured from the ellipsoid in local game units."""
    x=abs(s-.5)
    def bump(a,b,rx,ry):return math.exp(-((x-a)/rx)**2-((v-b)/ry)**2)
    brow=.342-.040*(x-.16)+(.013 if s<.5 else -.007)
    relief=.096*bump(.16,brow,.122,.044)-.092*bump(.157,.416,.086,.043)
    relief+=.049*bump(.159,.416,.052,.020)+.098*bump(.263,.510,.093,.054)
    relief-=.093*bump(.252,.64,.063,.100)
    relief+=.129*bump(.00,.438,.041,.120)+.115*bump(.049,.551,.031,.051)
    relief-=.108*bump(.017,.540,.033,.035)
    relief+=.071*bump(.12,.64,.10,.038)+.095*bump(.21,.774,.084,.096)
    relief+=.113*bump(.052,.871,.145,.083)
    # Denuded edge of the jaw bends up into the ramus behind the teeth.
    # The cheek collapses farther on the side where more tissue is missing.
    edge=.867-.093*min(1.,x/.277)**1.35
    relief+=(.045 if s>.5 else .030)*math.exp(-((v-edge)/.034)**2-(x/.30)**8)
    relief-=(.050 if s>.5 else .024)*bump(.239,.704,.041,.070)
    # The cheek opens to the ramus and the central mouth is recessed behind
    # the separate tooth crowns. No raised gum tube around the mouth.
    relief-=.096*bump(.0,.725,.135,.063)
    return relief


def surface(theta,v):
    y,rx,cz,rz=(float(np.interp(v,PROFILE[:,0],PROFILE[:,i])) for i in (1,2,3,4))
    c=math.cos(theta); x=rx*math.sin(theta);s=.5+x/FACE_SCALE
    if c>0:
        z=cz+rz*c**.72+features(s,v)*c**.75
    else:
        z=cz+rz*c*(.95+.05*math.cos(3*theta+4*v))
    return (x,y,z)


def head_surface(mesh,hr,uv):
    angles=np.linspace(-math.pi,math.pi,91)
    levels=np.unique(np.r_[PROFILE[:,0],np.linspace(.004,.990,60)])
    vertices=[]; triangles=[]
    for k,v in enumerate(levels):
        for j,theta in enumerate(angles):
            p=surface(theta,v)
            vertices.append((p,hr(p),uv('head',angular_uv(theta),v)))
            if k and j:
                i=k*len(angles)+j
                a=i-len(angles)-1;b=a+1
                triangles.extend(((a,i,b),(a,i-1,i)))
    mesh.add(vertices,triangles)
    for v,out in ((levels[0],(0,1,0)),(levels[-1],(0,-1,0))):
        mesh.cap([(surface(a,v),hr(None)) for a in angles],'skin',out)


# Measured enamel silhouettes in the frontal master. Width, tilt, root
# height and incisal edge vary by tooth. Side teeth recede along the arch.
DENTAL_BOX=(180/627,395/627,275/627,128/627)
UPPER=((155,37,101,167,-5,.37),(190,45,83,176,-5,.32),
       (232,55,82,186,5,.17),(291,66,65,175,3,.71),
       (369,83,60,181,1,.83),(454,80,58,179,-2,.84),
       (528,64,65,176,-4,.68),(576,45,83,186,-8,.19),
       (618,42,89,175,-5,.43),(650,30,100,165,0,.55))
LOWER=((163,35,204,251,1,.56),(205,42,212,272,5,.46),
       (258,54,206,291,5,.21),(319,58,201,303,-3,.65),
       (379,58,205,306,-1,.77),(441,58,205,306,2,.75),
       (500,57,201,298,2,.65),(559,52,208,287,-5,.25),
       (604,41,210,273,-4,.48),(636,30,203,252,-3,.48))


def tooth_outline(tooth,upper):
    cx,w,top,bottom,lean,edge=tooth
    # Octagonal crown in elevation. Roots are round and the central
    # incisors have a broad cutting edge with softly bevelled corners.
    outline=[(-.44,.23),(-.25,.04),(.06,0),(.33,.08),(.48,.27),(.48,.80),
             (.45*edge,.98),(0,1),(-.46*edge,.98),(-.49,.82)]
    if not upper:outline=[(x,1-y) for x,y in outline]
    return [(cx+w*x+lean*(f-.5),top+(bottom-top)*f) for x,f in outline]


def dental_position(px,py):
    x,y,w,h=DENTAL_BOX
    return x+px/825*w,y+py/384*h


def dentition(mesh,hr,uv):
    for upper,teeth in ((True,UPPER),(False,LOWER)):
        for tooth in teeth:
            outline=tooth_outline(tooth,upper)
            cx,cy=np.mean(outline,axis=0); points=[];triangles=[]
            def vertex(px,py,relief):
                s,v=dental_position(px,py)
                rx=np.interp(v,PROFILE[:,0],PROFILE[:,2])
                theta=math.asin(np.clip((s-.5)*FACE_SCALE/rx,-1,1))
                x,y,z=surface(theta,v)
                # Two curved gumlines. Incisors face forward, canines
                # turn, and rear crowns disappear between the cheeks.
                z=.389-.76*x*x+(.009 if upper else 0)+relief
                p=(x,y,z)
                return p,hr(p),uv('enamel',px/825,py/384)
            points.append(vertex(cx,cy,.014))
            n=len(outline)
            for scale,z in ((.56,.011),(.93,.003),(1.,-.009),(.90,-.044)):
                points.extend(vertex(cx+(px-cx)*scale,cy+(py-cy)*scale,z) for px,py in outline)
            triangles.extend((0,1+i,1+(i+1)%n) for i in range(n))
            for row in range(3):
                for i in range(n):
                    a=1+row*n+i;b=1+row*n+(i+1)%n
                    triangles.extend(((a,a+n,b+n),(a,b+n,b)))
            p=np.asarray([points[i][0] for i in triangles[0]])
            if np.cross(p[1]-p[0],p[2]-p[0])[2]<0:triangles=[t[::-1] for t in triangles]
            mesh.add(points,triangles)


def orbital_liners(mesh,hr,uv):
    # Inset at the orbital lip, with the eye visible at the front of each
    # deep socket even when the camera looks up from Ash's shoulder.
    for side in (-1,1):
        verts=[];tris=[]
        for i in range(12):
            v=i/11
            for j in range(17):
                u=j/16
                x=side*(.128+.245*u);y=10.905+(.5-v)*.218+.014*(u-.5)
                z=.691-.65*abs(x)-.046*((2*u-1)**2+(2*v-1)**2)
                p=(x,y,z);verts.append((p,hr(p),uv('orbit',u,v)))
                if i and j:
                    b=i*17+j;a=b-18
                    for t in ((a,b,a+1),(a,b-1,b)):
                        tris.append(t if side>0 else t[::-1])
        mesh.add(verts,tris)


def fitted_shell(shell):
    # Bow the faceplate over the orbital ridge. The outer temples still
    # meet the strap. The same shell is used on the ice, in-hand and worn.
    out=[]
    for (x,y,z),(nx,ny,nz),uv in shell:
        k=max(0.,1-(x/.382)**2)
        dz=.105*k
        normal=np.array((nx+nz*.210*x/(.382**2) if k else nx,ny,nz))
        normal/=max(np.linalg.norm(normal),1.e-9)
        out.append(((x,y,z+dz),normal,uv))
    return out
