"""Elm Street trophy outfit on the retail skull and pelvis joints, in Ash bind space."""
from math import cos, sin, tau, hypot, exp

from build_ash_model import VERTEX, build_strip


def trophy_material():
    # Small P8 atlas. Each swatch has its own ramp so felt, leather, copper and
    # steel retain their different finishes even in the indexed distance mips.
    colors = ((20, 20, 21), (12, 12, 13), (85, 57, 41), (138, 88, 54),
              (198, 150, 83), (157, 162, 159), (207, 210, 201), (57, 47, 40))
    palette = bytearray()
    for r, g, b in colors:
        for level in range(32):
            shade = .64 + level * .025
            palette.extend((min(255, round(b*shade)), min(255, round(g*shade)),
                            min(255, round(r*shade)), 255))
    texels = bytearray()
    for side in (128, 64, 32, 16, 8):
        for address in range(side * side):
            x = sum(((address >> (2*k)) & 1) << k for k in range(7))
            y = sum(((address >> (2*k+1)) & 1) << k for k in range(7))
            u, v = (x+.5)/side, (y+.5)/side
            tile = int(4*u) + 4*int(2*v)
            grain = ((x*1973 ^ y*9277 ^ (x*y+17)*2137) % 101)/100 - .5
            local_v = (v*2) % 1
            patina = 2.4*sin(30*u + 2*cos(19*v)) + 2*sin(23*v)
            if tile in (3, 4, 5, 6):
                patina += 5*cos(6.28*local_v) + 2*sin(89*u + 18*v)
            grain_strength = 4 if tile in (0, 1, 5, 6) else 7
            texels.append(32*tile + max(0,min(31,round(15+patina+grain*grain_strength*side/128))))
    return texels, palette


def trophy_mesh():
    vertices, triangles = [], []

    def shell(rings, sides, sample, bone, tile):
        # Closed rings, split at the UV seam. Compute normals on the continuous
        # surface before duplicating the seam vertices for the retail strip.
        base = len(vertices)
        for row in range(rings):
            for i in range(sides+1):
                p = sample(row, i % sides * tau / sides)
                left = sample(row, (i-1) % sides * tau / sides)
                right = sample(row, (i+1) % sides * tau / sides)
                below = sample(max(0,row-1), i % sides * tau / sides)
                above = sample(min(rings-1,row+1), i % sides * tau / sides)
                a, b = [r-l for r,l in zip(right,left)], [r-l for r,l in zip(above,below)]
                nx, ny, nz = a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]
                length = max(1e-9,hypot(nx,ny,nz))
                uv = ((tile%4 + .08+.84*i/sides)/4, (tile//4 + .08+.84*row/(rings-1))/2)
                vertices.append(VERTEX.pack(*p, bone,-96,-96,255,0,0, nx/length,ny/length,nz/length,*uv))
                if row and i:
                    j = base + row*(sides+1)+i
                    triangles.extend(((j-sides-2,j-sides-1,j-1),(j-1,j-sides-1,j)))

    # Rolled underside, drooping front brim, pinched crown and a long central
    # crease. The crown encloses the swept hairline while the brow stays visible.
    def hat_point(x, height, z):
        # Cant the entire hat across the forehead. The upper crown follows the
        # tilt of the band and brim as one piece.
        return x*.990 - height*.139, 10.90 + height*.990 + .139*x - .060*z, .05+z

    brim = [(.18,.20,-.035),(.64,.78,-.035),(.94,1.09,-.030),
            (1.035,1.16,-.018),(1.046,1.17,.005),(1.029,1.15,.023),
            (.93,1.06,.032),(.74,.87,.043),(.645,.78,.052)]
    def brim_point(row,t):
        rx,rz,h = brim[row]
        edge = max(0,(rx-.64)/.385)
        rx -= .39*max(0,rx-.65)
        rz -= .38*max(0,rz-.78)
        x,z = rx*sin(t),rz*cos(t)
        curl = .115*sin(t)**2 + .085*sin(t) - .119*cos(t) + .023*sin(2*t)
        return hat_point(x, h + edge**1.4 * curl, z)
    shell(len(brim),48,brim_point,-81,0)

    crown = [(.65,.78,.036),(.655,.78,.11),(.65,.775,.22),(.633,.75,.39),
             (.602,.717,.57),(.572,.682,.74),(.55,.655,.86),(.525,.62,.925),
             (.477,.565,.957),(.393,.479,.955),(.286,.39,.934),
             (.170,.26,.916),(.070,.12,.920),(.003,.006,.92)]
    def crown_point(row,t):
        rx,rz,h=crown[row]
        pinch = .175 * exp(-((h-.68)/.26)**2) * exp(-((cos(t)-.72)/.25)**2)
        x = (rx-pinch)*sin(t)
        z = (rz-.75*pinch)*cos(t)
        crease = .195*exp(-((x+.024*sin(4*z))/.165)**2 - (z/.55)**4)
        slope = .075*z + .022*sin(t+1.0)
        upper = min(1,max(0,(h-.62)/.27))
        return hat_point(x*(1-.055*upper), h-.19*max(0,h-.22)+upper*(slope-crease), z*(1-.04*upper))
    shell(len(crown),48,crown_point,-81,0)
    band=[(.653,.784,.062),(.665,.790,.071),(.665,.788,.096),
          (.663,.783,.191),(.657,.779,.206)]
    def band_point(row,t):
        rx,rz,h=band[row]
        x,z=rx*sin(t),rz*cos(t)
        return hat_point(x,h,z)
    shell(len(band),48,band_point,-81,1)

    # Local glove space: across the fingers, down from the belt and out from
    # the hip. The back plate faces the chase camera at a three-quarter angle.
    def hip(u, down, out):
        return (.83+.54*u+.84*out+.16*min(1,down/.55),
                6.86-down,
                -.52+.84*u-.54*out-.23*down)
    # Enlarge the glove around the point where its cuff meets the belt hanger.
    cuff = hip(0, .24, .10)

    def form(rows, tile, sides=14, *, scale=1.32):
        def point(i,t):
            u,d,out,width,depth=rows[i]
            point = hip(u+width*sin(t), d, out+depth*cos(t))
            return tuple(anchor + scale*(p-anchor) for p, anchor in zip(point, cuff))
        shell(len(rows),sides,point,0,tile)

    form([(0,0,-.015,.078,.035),(0,.09,.035,.085,.053),
          (0,.28,.13,.085,.043),(0,.43,.15,.075,.032)],1,scale=1.0)  # belt hanger
    form([(0,.24,.10,.185,.07),(0,.26,.105,.207,.102),
          (0,.38,.12,.21,.096),(0,.47,.12,.173,.08),
          (0,.58,.13,.246,.081),(0,.77,.14,.255,.072),
          (0,.86,.14,.229,.06),(0,.89,.14,.06,.04)],2)
    form([(0,.47,.194,.145,.018),(0,.52,.205,.189,.029),
          (0,.71,.21,.217,.033),(0,.785,.205,.199,.025),
          (0,.805,.197,.153,.016)],3)
    form([(.16,.54,.12,.062,.048),(.25,.63,.13,.074,.055),
          (.32,.75,.14,.062,.05),(.355,.82,.15,.015,.02)],2)
    for u, down in ((-.14,.55),(.14,.55),(-.155,.74),(.155,.74)):
        form([(u,down-.025,.226,.012,.007),(u,down-.012,.230,.023,.014),
              (u,down+.012,.230,.023,.014),(u,down+.025,.226,.010,.006)],4,8)
    for finger, length in enumerate((.95,1.08,1.12,1.0)):
        u=(finger-1.5)*.126
        spread=(finger-1.5)*.065
        def digit(f):
            return u+spread*f, .78+length*f, .15+.098*sin(2.1*f)+.025*f
        def sections(profile, tile, sides):
            form([(*digit(f),width,depth) for f,width,depth in profile],tile,sides)
        sections([(0,.061,.058),(.05,.069,.068),(.14,.066,.061),(.21,.05,.047)],3,12)
        sections([(.195,.047,.044),(.215,.053,.05),(.25,.051,.046)],1,10)
        sections([(.237,.053,.048),(.27,.061,.059),(.36,.055,.049),(.40,.033,.030)],3,12)
        # Flatten the four curved blade sections, with a raised center ridge.
        sections([(.38,.038,.021),(.42,.051,.022),(.54,.05,.02),
                  (.76,.043,.015),(.91,.028,.009),(1,.002,.002)],5,4)
        a,d,v=digit(.105)
        form([(a,d-.025,v+.057,.012,.006),(a,d-.015,v+.061,.023,.013),
              (a,d+.012,v+.061,.023,.013),(a,d+.024,v+.057,.01,.005)],4,8)
    return vertices, build_strip(triangles)

