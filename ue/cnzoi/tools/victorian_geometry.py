"""Original masonry, ironwork and skyline kit. Lengths are in centimetres.
Faces are wound outwards here, reversed on export for Unreal's left-handed mesh.
"""
from math import cos, sin, pi, tau, sqrt, hypot
from random import Random

STONE, IVORY, SHADE, IRON, GOLD = 'c8b396', 'f2e3c5', '796b67', '273348', 'e5ae59'
SLATE, TILE, COPPER = '435065', 'af513c', '468584'
WALLS = ['decbae','b4bbc4','d89c76','efe0bd','bd7863','99acb3']
GLASS = ['374354','425368','63798a','273342','435468','c78b5d']
# Vertex alpha selects a surface response in the material.
PLAIN, MASONRY, ROOF, PANE, LIT, LEAF, BRASS, LINEN, TIMBER = range(9)


class Mesh:
    def __init__(self):
        self.vertices, self.triangles, self.colors, self.uv = [], [], [], []
        self.frame(0, 0, 0)

    def frame(self, x, y, angle):
        self.x, self.y, self.c, self.s = x, y, cos(angle), sin(angle)

    def face(self, points, color, kind=PLAIN):
        i = len(self.vertices)
        if color==GOLD and kind==PLAIN:
            kind=BRASS
        rgba = tuple((int(color[j:j+2], 16) / 255) ** 2.2 for j in (0, 2, 4)) + (kind/10,)
        for n, (x, y, z) in enumerate(points):
            self.vertices.append((self.x+x*self.c-y*self.s, self.y+x*self.s+y*self.c, z))
            self.colors.append(rgba)
            self.uv.append(((0,0),(1,0),(1,1),(0,1))[n])
            if n >= 2:
                self.triangles.append((i, i+n, i+n-1))

    def loft(self, a, b, color, kind=PLAIN, caps=True):
        for i in range(len(a)):
            self.face([a[i-1], a[i], b[i], b[i-1]], color, kind)
        if caps:
            for ring in (a[::-1], b):
                for i in range(2, len(ring)):
                    self.face([ring[0],ring[i-1],ring[i]],color,kind)

    def box(self, x, y, z, w, d, h, color, kind=PLAIN, inset=0):
        def rim(a, b, level):
            return [(x+u*a, y+v*b, level) for u,v in ((-1,-1),(1,-1),(1,1),(-1,1))]
        self.loft(rim(w/2,d/2,z), rim(w/2-inset,d/2-inset,z+h), color, kind)

    def drum(self,x,y,z,r,h,color,top=None,n=12,kind=PLAIN):
        def ring(rad,level):
            return [(x+rad*cos(i*tau/n),y+rad*sin(i*tau/n),level) for i in range(n)]
        self.loft(ring(r,z),ring(r if top is None else top,z+h),color,kind)

    def bar(self,a,b,r,color,n=5,kind=PLAIN):
        x,y,z = (v-u for u,v in zip(a,b))
        t = hypot(x,y)
        length = hypot(t,z)
        u,v = (-y/t,x/t) if t else (1,0)
        def ring(p):
            return [(p[0]+r*(u*cos(f)-z*v*sin(f)/length),
                     p[1]+r*(v*cos(f)+z*u*sin(f)/length),
                     p[2]+r*(x*v-y*u)*sin(f)/length) for f in (tau*i/n for i in range(n))]
        self.loft(ring(a),ring(b),color,kind)

    def panel(self,x,y,z,w,h,color,kind=PLAIN):
        self.face([(x-w/2,y,z),(x+w/2,y,z),(x+w/2,y,z+h),(x-w/2,y,z+h)],color,kind)

    def arch(self,x,y,z,r,t,color,kind=PLAIN,n=18):
        def point(i,rad):
            return (x+rad*cos(pi*i/n),y,z+rad*sin(pi*i/n))
        for i in range(n):
            pts = [point(i,r),point(i+1,r),point(i+1,r-t)]
            if t < r:
                pts.append(point(i,r-t))
            self.face(pts,color,kind)

    def window(self,x,z,r,h,glass,arched,balcony,awning):
        # Recess, limestone surround, transom and reflected lights.
        paint = LIT if glass == GLASS[-1] else PANE
        self.panel(x,-1,z-10,2*r+40,h+20,SHADE)
        self.panel(x,-3,z,2*r,h,glass,paint)
        for sign in (-1,1):
            self.box(x+sign*(r+10),-7,z,19,24,h+2,IVORY)
            self.panel(x+sign*(r-3),-13,z,6,h,IRON)
            self.box(x+sign*(r+10),-14,z+h-22,31,33,22,STONE)
        self.panel(x,-13,z-2,2*r,8,IRON)
        if arched:
            self.arch(x,-4,z+h,r,r,glass,paint)
            self.arch(x,-17,z+h,r+21,21,IVORY)
            self.arch(x,-18,z+h,r+27,6,SHADE)
            for j in (1,2,4,5):
                a=j*pi/6
                self.face([(x,-13,z+h),(x+r*cos(a-.025),-13,z+h+r*sin(a-.025)),
                           (x+r*cos(a+.025),-13,z+h+r*sin(a+.025))],IRON)
            self.box(x,-19,z+h+r-11,28,27,51,STONE)
        else:
            self.box(x,-10,z+h,2*r+48,38,18,IVORY)
            self.box(x,-18,z+h+18,2*r+65,54,10,STONE)
            self.panel(x,-22,z+h+29,2*r+39,7,SHADE)
        for sign in (-1,1):
            self.panel(x+sign*r*.56,-9,z,4,h,IRON)
        self.panel(x,-10,z+h*.32,2*r,4,IRON)
        self.panel(x,-10,z,8,h+(r if arched else 0),IRON)
        self.panel(x,-11,z+h*(.98 if arched else .67),2*r,9,IRON)
        self.box(x,-13,z-17,r*2+54,44,18,IVORY)
        if balcony:
            self.box(x,-47,z-26,2*r+95,110,26,STONE)
            for level in (14,94):
                self.box(x,-95,z+level,2*r+90,9,8,IRON)
            for j in range(-5,6):
                self.panel(x+j*(r+40)/5,-95,z+16,5,80,IRON)
            for side in (-1,1):
                self.box(x+side*(r+40),-48,z+94,9,96,8,IRON)
            self.box(x,-100,z+102,2*r+96,14,5,GOLD)
            for side in (-1,1):
                self.box(x+side*r*.82,-22,z-66,23,45,40,STONE)
        if awning:
            self.canopy(x,-4,z+h+44,2*r+40,128,78,awning,9)
            for sign in (-1,1):
                u=x+sign*r
                self.bar((u,-15,z+h-113),(u,-129,z+h-35),3,IRON)
                self.box(u,-24,z-28,18,42,h+22,'47313a',TIMBER)
            self.box(x,-19,z-38,2*r+27,38,32,'46303a',TIMBER)
            self.box(x,-35,z-13,2*r+31,12,5,GOLD)

    def canopy(self,x,y,z,width,depth,drop,tone,stripes):
        """Quarter-ellipse canvas, lined underside and a piped scalloped hem."""
        def cloth(points,colour):
            self.face(points,colour,LINEN)
            self.face(points[::-1],colour,LINEN)
        for i in range(stripes):
            left=x-width/2+i*width/stripes
            right=left+width/stripes
            col=tone if i%2==0 else IVORY
            for j in range(7):
                angle=j*pi/12
                v=y-depth*sin(angle)
                h=z-drop*(1-cos(angle))
                if j:
                    cloth([(left,v,h),(right,v,h),(right,py,pz),(left,py,pz)],col)
                py,pz=v,h
            for j in range(6):
                u=left+(right-left)*j/5
                bottom=h-12-12*sin(j*pi/5)
                if j:
                    cloth([(px,v,low),(u,v,bottom),(u,v,h),(px,v,h)],col)
                    self.face([(px,v-.6,low),(u,v-.6,bottom),
                               (u,v-.6,bottom+2),(px,v-.6,low+2)],GOLD)
                px,low=u,bottom
        self.bar((x-width/2,y-depth+5,z-drop),(x+width/2,y-depth+5,z-drop),4,IRON)

    def crest(self,x,y,z,r,paint):
        # Enamel cartouche with a gilded rose compass.
        for depth,scale,color in [(0,1.06,IRON),(2,1,GOLD),(4,.89,paint)]:
            for i in range(20):
                self.face([(x,y-depth,z)]+[(x+scale*r*cos(t*pi/10),y-depth,z+scale*r*sin(t*pi/10))
                                           for t in (i,i+1)],color)
        for i in range(8):
            a=i*pi/4
            def p(f,d):
                return x+r*d*cos(a+f),y-6,z+r*d*sin(a+f)
            self.face([p(-.33,.18),p(0,.81 if i%2==0 else .58),p(.33,.18),p(0,0)],GOLD)

    def bay(self,x,h,roof):
        # Three-sided projecting bay between two pilasters.
        for z,height,over,col in [(444,42,10,SHADE),(486,16,18,IVORY),(h-45,44,13,IVORY)]:
            self.box(x,-70,z,272+over,158+over,height,col)
        for a,b in [((-131,-8),(-91,-139)),((-91,-139),(91,-139)),((91,-139),(131,-8))]:
            for level in range(500,h-70,395):
                for u,v,col,kind in ((0,39,STONE,PLAIN),(39,275,'41536a',PANE),
                                     (275,294,IVORY,PLAIN),(294,363,STONE,MASONRY),
                                     (363,389,IVORY,PLAIN)):
                    z=level+u
                    top=min(level+v,h-36)
                    if z>=top:
                        continue
                    self.face([(x+a[0],a[1],z),(x+b[0],b[1],z),
                               (x+b[0],b[1],top),(x+a[0],a[1],top)],col,kind)
                self.bar((x+a[0],a[1],level+191),(x+b[0],b[1],level+191),5,IRON,4)
        for dx,dy in [(-131,-11),(131,-11),(-91,-139),(91,-139),(-31,-139),(31,-139)]:
            self.box(x+dx,dy,495,15,14,h-515,IVORY if abs(dx)>40 else IRON)
        self.box(x,-62,h-1,323,209,166,roof,ROOF,84)
        self.box(x,-62,h+164,172,54,13,GOLD)

    def gate(self,x,style):
        self.box(x,-18,64,194,21,230,'382e33')
        for s in (-1,1):
            u=x+s*48
            for v in (74,139):
                self.panel(u,-30,v,72,56,SHADE)
                self.panel(u,-32,v+5,62,46,'412f2c')
            self.panel(u,-32,209,72,70,'ba854a',LIT)
            self.box(x+s*15,-34,138,6,14,35,GOLD)
            self.drum(x+s*146,-49,50,21,346,IVORY,n=14)
            for v in (43,76,355,386):
                self.drum(x+s*146,-49,v,31,17,STONE,n=14)
        self.box(x,-56,398,376,145,26,IRON)
        self.box(x,-57,424,388,152,9,GOLD)
        self.crest(x,-137,441,47,(IRON,'774034',COPPER)[style%3])

    def flower_box(self,x,z,tone):
        self.box(x,-95,z+41,156,35,29,'754436')
        self.box(x,-95,z+69,168,41,7,GOLD)
        for i in range(13):
            u=x-72+i*12
            v=z+79+8*sin(i*4)
            self.arch(u,-119,v-11,16,16,'3b673b' if i%2 else '67903d',n=5)
            self.arch(u,-122,v+3,9,9,tone if i%3 else IVORY,n=5)
            self.panel(u,-123,v-15,4,16,'4d712c')

    def gable(self,x,h,width,wall):
        self.box(x,-30,h-112,width,137,197,wall,MASONRY)
        for i in range(-2,3):
            self.box(x+i*width*.185,-104,h-119,27,46,206,IVORY)
        for j in range(2):
            radius=width*(.51-.08*j)
            y=-112-j*4
            self.face([(x-radius,y,h+77),(x+radius,y,h+77),
                       (x,y,h+334-38*j)],IVORY if j==0 else SHADE)
        for side in (-1,1):
            self.bar((x+side*width*.54,-123,h+67),(x,-123,h+339),23,STONE,8)
            self.bar((x+side*width*.51,-134,h+100),(x,-134,h+352),12,IVORY,8)
        self.crest(x,-157,h+172,88,IRON)
        self.drum(x,-120,h+334,18,146,GOLD,4)


    def clock(self,x,y,z,r):
        for j,(scale,color) in enumerate(((1.14,GOLD),(1.06,IRON),(.92,IVORY))):
            for i in range(32):
                self.face([(x,y-j*2,z)]+[(x+scale*r*cos(t*pi/16),y-j*2,z+scale*r*sin(t*pi/16))
                                         for t in (i,i+1)],color)
        for i in range(12):
            c,s=cos(tau*i/12),sin(tau*i/12)
            self.bar((x+c*r*.74,y-9,z+s*r*.74),(x+c*r*.89,y-9,z+s*r*.89),r*.035,IRON)
        for dx,dz in [(.48,.27),(-.42,.66)]:
            self.bar((x,y-12,z),(x+dx*r,y-12,z+dz*r),r*.048,IRON)

    def crown(self,x,y,z,r,roof,spire):
        # Curved copper cupola or steep slate fleche, ribbed with brass.
        profile = ([(0,1.1),(.22,1),(.6,.67),(2.25,.17),(2.55,.12)] if spire else
                   [(0,1.08),(.2,1.04),(.54,.94),(.85,.73),(1.06,.42),(1.14,.2)])
        for (h,a),(k,b) in zip(profile,profile[1:]):
            self.drum(x,y,z+h*r,a*r,(k-h)*r,roof,b*r,40,ROOF)
            for i in range(8):
                c,s=cos(i*pi/4),sin(i*pi/4)
                self.bar((x+a*r*c,y+a*r*s,z+h*r),(x+b*r*c,y+b*r*s,z+k*r),r*.014,GOLD,4)
        h=z+profile[-1][0]*r
        self.drum(x,y,h,r*.22,.09*r,GOLD)
        self.drum(x,y,h+.09*r,.15*r,.31*r,IRON)
        self.drum(x,y,h+.4*r,.24*r,.32*r,roof,.035*r)
        self.drum(x,y,h+.7*r,.047*r,.54*r,GOLD,.008*r)

    def tower(self,x,y,z,r,roof,spire=False,clock=False):
        self.drum(x,y,z,r,1.4*r,STONE,n=40,kind=MASONRY)
        for height,scale,col in [(0,1.08,IRON),(.09,1.06,IVORY),(.17,1.03,GOLD),(1.25,1.05,STONE),(1.31,1.08,GOLD)]:
            self.drum(x,y,z+r*height,r*scale,r*.045,col,n=40)
        for i in range(16):
            angle=tau*(i+.5)/16
            self.drum(x+r*cos(angle),y+r*sin(angle),z,.052*r,1.4*r,IVORY,n=6)
        for i in range(4):
            a=i*pi/2
            self.frame(x+sin(a)*r,y-cos(a)*r,a)
            if clock:
                self.clock(0,-24,z+.73*r,.5*r)
            else:
                self.panel(0,-4,z+.26*r,.44*r,.7*r,IRON)
                self.arch(0,-4,z+.96*r,.22*r,.22*r,IRON)
                self.arch(0,-6,z+.96*r,.26*r,.05*r,IVORY)
        self.frame(0,0,0)
        self.drum(x,y,z+1.37*r,r*1.1,r*.08,IVORY,n=40)
        self.crown(x,y,z+1.45*r,r,roof,spire)


def residence(w,d,floors,style,landmark=''):
    m=Mesh()
    rng=Random(style*73+w)
    wall=WALLS[style%len(WALLS)]
    roof=[TILE,SLATE,TILE,SLATE,'813535',COPPER,SLATE,'bf5a3a'][style%8]
    h=480+395*(floors-1)
    m.box(0,0,0,w,d,h,wall,MASONRY)
    for z,over,height,col in [(0,24,46,SHADE),(44,18,40,STONE),(438,32,25,SHADE),
                              (460,47,26,IVORY),(h-65,32,40,IVORY),(h-25,57,34,STONE),
                              (h+9,68,20,IRON)]:
        m.box(0,0,z,w+over*2,d+over*2,height,col)
    for i in range(1,floors-1):
        m.box(0,0,470+i*395,w+22,d+22,14,IVORY)
    m.box(0,0,h+29,w+100,d+100,390,roof,ROOF,180)
    m.box(0,0,h+419,w-232,d-232,26,IRON)
    m.box(0,0,h+445,w-255,d-255,100,roof,ROOF,175)
    for side,(width,depth) in enumerate(((w,d),(d,w),(w,d),(d,w))):
        a=side*pi/2
        m.frame(sin(a)*depth/2,-cos(a)*depth/2,a)
        count=max(3,round((width-108)/368))
        pitch=(width-108)/count
        if landmark or (style+side)%3==0:
            m.gable((count//2-(count-1)/2)*pitch,h,min(width*.62,890),wall)
        for i in range(count+1):
            x=(i-count/2)*pitch
            if i%3==0 or i==count:
                m.box(x,-9,0,57,41,h-60,STONE)
                m.box(x,-12,h-135,86,56,65,IVORY)
                m.box(x,-31,490,24,10,h-690,IVORY)
        for i in range(count):
            x=(i-(count-1)/2)*pitch
            has_bay=(i!=count//2 and i%4==style%4 and pitch>310 and style not in (4,5))
            if has_bay:
                m.bay(x,h,roof)
            for level in range(floors):
                if level and has_bay:
                    continue
                if not level:
                    door = i==count//2
                    m.window(x,42 if door else 77,min(117,pitch*.35),264 if door else 219,
                             IRON if door else rng.choice(GLASS),True,False,
                             None if door or landmark else
                             ['8b303c','346364','354567','925031'][(style+side+i//3)%4])
                    if door:
                        m.gate(x,style)
                        if not landmark:
                            # Enamel blade sign, both faces readable along the street.
                            m.bar((x+132,-28,389),(x+132,-174,389),5,IRON)
                            for v in (-154,-82):
                                m.bar((x+132,v,388),(x+132,v,347),2,GOLD)
                            m.box(x+132,-118,260,10,99,91,IRON)
                            for sign in (-1,1):
                                sx,sy=x+sign*6+132,-118
                                m.frame(sin(a)*depth/2+sx*cos(a)-sy*sin(a),
                                        -cos(a)*depth/2+sx*sin(a)+sy*cos(a),a+sign*pi/2)
                                m.crest(0,0,306,46,('793843',COPPER,SLATE)[style%3])
                            m.frame(sin(a)*depth/2,-cos(a)*depth/2,a)
                        for j in range(3):
                            m.box(x,-90+j*25,j*14,300-16*j,180-50*j,14,STONE)
                else:
                    m.window(x,552+(level-1)*395,min(85,pitch*.27),
                             184 if level==1 else 236,rng.choice(GLASS),
                             level==1,level in (1,floors-1) and (i+style)%3!=0,None)
                    if level==1 and (i+style)%3==1:
                        m.flower_box(x,552,['b42033','d44c47','935182'][style%3])
            if i%2==0 and abs(x)<width/2-228:
                z=h+46
                m.box(x,46,z,182,225,166,IVORY)
                m.panel(x,-68,z+8,128,135,IRON)
                m.arch(x,-68,z+143,64,64,IRON)
                m.arch(x,-69,z+143,87,24,IVORY)
                m.panel(x,-70,z+9,8,192,STONE)
                m.box(x,42,z+168,215,246,90,roof,ROOF,84)
                m.box(x,42,z+163,222,251,9,IRON)
                m.arch(x,-88,z+143,98,13,GOLD)
                m.panel(x,-89,z+67,121,8,STONE)
            if i%3==0:
                m.drum(x-pitch*.44,-39,71,10,h-75,IRON,n=9)
                for fl in range(0,floors):
                    m.drum(x-pitch*.44,-39,152+fl*395,14,16,GOLD,n=9)
        for j in range(int(width//89)):
            m.box(-width*.5+42+89*j,-48,h-87,32,46,42,STONE)
        for sign in [-1,1]:
            x=sign*(width*.5-48)
            for j in range(0,floors*4):
                m.box(x,-18,j*96,98 if j%2 else 120,54,89,IVORY)
    m.frame(0,0,0)
    m.pots=[]
    for x in range(-w//2+415,w//2-210,1090):
        y=(d/2-336)*rng.choice([-1,1])
        m.pots.append((x+53,y,h+867))
        m.box(x,y,h+207,196,128,536,'954938',MASONRY)
        m.box(x,y,h+698,225,154,49,STONE)
        for delta in [-53,53]:
            m.drum(x+delta,y,h+747,34,107,'814837',n=14)
            m.drum(x+delta,y,h+836,43,27,IRON,n=14)
            m.drum(x+delta,y,h+865,33,4,'221d26',n=14)
        for j in range(4):
            m.box(x,y,h+530+j*40,208,140,12,STONE)
    for side in [-1,1]:
        for i in range(-w//2+320,w//2-280,470):
            m.box(i,side*(d/2-160),h+440,10,12,96,IRON)
        m.box(0,side*(d/2-160),h+536,w-301,10,10,GOLD)
    # Ridge flashing, paired skylights and cast-iron cresting.
    for x in range(-w//2+295,w//2-252,152):
        for side in [-1,1]:
            m.bar((x,side*(d/2+53),h+31),(x,side*(d/2-127),h+421),4,SHADE,4)
            m.box(x,side*(d/2-160),h+437,6,10,109,IRON)
    for y in range(-d//2+275,d//2-230,170):
        for side in [-1,1]:
            m.bar((side*(w/2+53),y,h+31),(side*(w/2-127),y,h+421),4,SHADE,4)
    for x in range(-w//2+560,w//2-440,904):
        for y in range(-d//2+560,d//2-440,850):
            m.box(x,y,h+536,300,230,34,IRON)
            m.box(x,y,h+570,268,202,18,'507585',PANE)
            for j in range(-2,3):
                m.box(x+j*66,y,h+588,7,220,8,STONE)
            m.box(x,y,h+588,274,7,8,STONE)
    if landmark:
        radius=min(w,d)*.19
        if landmark in ('Exchange','Academy','Abbey','Opera'):
            for side in [-1,1]:
                x,y=(side*(w/2-radius*.65),0) if w>d else (0,side*(d/2-radius*.65))
                m.tower(x,y,h+150,radius*.63,roof,True)
        if landmark not in ('Station','Exchange'):
            m.tower(0,0,h+439,radius,roof,landmark in ('Abbey','Clock'),
                    landmark in ('Clock','Abbey'))
        else:
            # Barrel-vaulted glass train hall or reading room.
            for i in range(11):
                angle=pi*i/10
                x=radius*cos(angle)
                z=h+535+radius*.54*sin(angle)
                m.box(x,0,z,19,d*.64,20,GOLD)
                if i:
                    m.face([(x,-d*.32,z),(prev_x,-d*.32,prev_z),
                            (prev_x,d*.32,prev_z),(x,d*.32,z)],'426073',PANE)
                prev_x,prev_z=x,z
            for y in (-d*.32,d*.32):
                for j in range(10):
                    def cap(k):
                        return (radius*cos(pi*k/10),y,h+535+radius*.54*sin(pi*k/10))
                    verts=[(0,y,h+535),cap(j),cap(j+1)]
                    m.face(verts if y<0 else verts[::-1],IRON)
    elif style%3==0:
        m.tower(w/2-274,-d/2+274,h+74,326,roof,style%2==0)
    return m


def tree(autumn):
    """Branching street lime with radiating sprays of masked, wind-weighted leaves."""
    m=Mesh()
    rng=Random(311+autumn)
    bark='5e473b'
    palette=(['684323','965425','c87929','dd9533','efb349','ffda7d'] if autumn else
             ['213729','305036','506c39','76923f','98b449','becf72'])
    for z,r,h,col in [(0,128,17,SHADE),(17,120,31,STONE),(48,129,9,'e4ae58'),(57,132,11,IVORY),(68,115,2,'493930')]:
        m.drum(0,0,z,r,h,col,n=24)
    m.drum(0,0,69,32,375,bark,19,15)
    m.bar((0,0,432),(19,11,789),16,bark,10)
    for i in range(8):
        m.bar((0,0,141),(77*cos(i*pi/4),77*sin(i*pi/4),71),13,bark)
    for j in range(21):
        a=j*2.4
        r=(242-129*(j/21)**2)*rng.uniform(.8,1.17)
        x,y,z=r*cos(a),r*sin(a),462+j*24+rng.uniform(-36,36)
        base=(0,0,max(230,z-267))
        mid=(x*.53,y*.53,z-149)
        m.bar(base,mid,12,bark,8)
        m.bar(mid,(x,y,z),7,bark,7)
        for k in range(5):
            az=a+k*2.39
            length=rng.uniform(75,159)
            u=x+length*cos(az)
            v=y+length*sin(az)
            h=z+rng.uniform(24,182)
            m.bar((x,y,z-22),(u,v,h),4,'574032',5)
            shade=min(3,int((h-408)/170))
            for n in range(9):
                azimuth=n*2.4+az
                rho=rng.uniform(47,133)
                cx=u+rho*cos(azimuth)
                cy=v+rho*sin(azimuth)
                cz=h+rng.uniform(-60,95)
                m.bar((u,v,h),(cx,cy,cz),1.55,'564535',3)
                for l in range(7):
                    t=azimuth+l*tau/7
                    elev=rng.uniform(-1.13,1.28)
                    length=rng.uniform(43,89)
                    width=length*rng.uniform(.26,.52)
                    dx=cos(t)*cos(elev)*length
                    dy=sin(t)*cos(elev)*length
                    dz=sin(elev)*length
                    vx,vy=-sin(t)*width,cos(t)*width
                    vz=rng.uniform(-.52,.52)*width
                    col=palette[min(5,max(0,shade+int(cz>h)+rng.choice([-1,0,1,1,2])))]
                    m.face([(cx-vx,cy-vy,cz-vz),(cx+vx,cy+vy,cz+vz),
                            (cx+dx+vx,cy+dy+vy,cz+dz+vz),
                            (cx+dx-vx,cy+dy-vy,cz+dz-vz)],col,LEAF)
    # Fallen leaves around the tree grate. The road sits 15 cm below the walks.
    for i in range(85):
        a,r=rng.uniform(0,tau),rng.uniform(137,274)
        m.frame(r*cos(a),r*sin(a),rng.uniform(0,tau))
        z=2+rng.uniform(0,2)
        col=rng.choice(['995525','bb5929','e8aa49','edc573','857534'])
        m.face([(-9,0,z+2),(0,-4,z+1),(8,0,z+3),(1,5,z)],col)
    return m


def lamp():
    m=Mesh()
    for z,r,h,top,col in [(0,53,28,50,IRON),(28,32,88,26,IRON),(116,34,18,32,GOLD),
                          (134,19,305,12,IRON),(439,30,24,21,GOLD),(463,21,64,8,IRON)]:
        m.drum(0,0,z,r,h,col,top,8)
    for side in [-1,1]:
        m.bar((0,0,375),(side*88,0,462),8,IRON)
        m.bar((0,0,455),(side*100,0,455),9,GOLD)
    for x,z in [(0,494),(-98,463),(98,463)]:
        m.drum(x,0,z,28,83,'ffcf80',42,6,LIT)
        for j in range(6):
            c,s=cos(j*pi/3),sin(j*pi/3)
            m.bar((x+28*c,28*s,z),(x+42*c,42*s,z+83),3,IRON)
        m.drum(x,0,z+83,54,39,IRON,10,6)
        m.drum(x,0,z+122,10,26,GOLD,2,6)
    return m


def bench():
    m=Mesh()
    for i in range(5):
        m.box(0,i*13-26,45,204,11,8,'98532e')
    for i in range(3):
        m.box(0,34,64+i*15,204,8,12,'98532e')
    for x in [-82,82]:
        m.box(x,30,0,10,10,105,IRON)
        m.box(x,-27,0,10,10,72,IRON)
        m.box(x,0,67,10,62,7,GOLD)
    return m


def viaduct():
    """One 24 m bay with twin rails, bowed braces and a pierced balustrade."""
    m=Mesh()
    m.box(0,0,0,175,180,164,STONE)
    m.box(0,0,164,115,119,1120,IRON,inset=19)
    for z in (143,280,1030,1250):
        m.box(0,0,z,164,164,30,GOLD)
    m.box(0,0,1270,2400,433,57,IRON)
    for side in [-1,1]:
        for i in range(12):
            def pos(t):
                return (side*t*79,0,872+400*sqrt(t/12))
            m.bar(pos(i),pos(i+1),32,IRON,6)
            if i and i%2==0:
                x,y,z=pos(i)
                m.box(x,y,z,18,25,1275-z,GOLD)
        m.box(0,side*94,1327,2400,21,28,GOLD)
        m.box(0,side*207,1327,2400,10,12,GOLD)
        m.box(0,side*207,1427,2400,12,12,IRON)
        for i in range(-12,12):
            m.box(i*100,side*207,1327,8,9,103,IRON)
    return m


def orrery():
    m=Mesh()
    m.drum(0,0,0,1870,3700,STONE,1380,20,MASONRY)
    m.tower(0,0,3700,1460,COPPER,False,True)
    for i in range(8):
        x,y=2050*cos(i*pi/4),2050*sin(i*pi/4)
        m.drum(x,y,0,510,5440,IVORY,278)
        m.crown(x,y,5440,360,SLATE,True)
        m.bar((x,y,5180),(x*.15,y*.15,9350),65,IRON)
    m.drum(0,0,8770,355,4140,SLATE,33)
    m.drum(0,0,12600,55,4900,'89efff',12,10,LIT)
    for r,angle in [(3640,.1),(2770,-.36),(1770,.8)]:
        def point(i):
            a=tau*i/96
            return r*cos(a),r*sin(a)*cos(angle),15700+r*sin(a)*sin(angle)
        for i in range(96):
            m.bar(point(i),point(i+1),32,'82e8ff',5,LIT)
            if i%8==0:
                x,y,z=point(i)
                m.drum(x,y,z-112,126,224,GOLD,20,6)
    return m


def tea_cart():
    """Painted tea merchant's barrow, with spoked wheels and a brass samovar."""
    m=Mesh()
    blue,wood,red='253857','84492f','993a42'
    for x in (-99,99):
        m.bar((x,-80,48),(x,80,48),7,IRON)
        for side in (-1,1):
            y=side*74
            hub=(x,y,48)
            m.bar((x,y-11,48),(x,y+11,48),12,GOLD,12)
            def rim(j,r,offset=0):
                a=tau*j/28
                return x+r*cos(a),y+offset*side,48+r*sin(a)
            for i in range(28):
                m.bar(rim(i,43),rim(i+1,43),5.5,IRON,7)
                m.bar(rim(i,40,4),rim(i+1,40,4),2.1,GOLD)
                if i%2:
                    m.bar(hub,rim(i,41),2.5,wood)
    m.box(0,0,45,278,119,64,blue)
    for z in (47,99):
        m.box(0,0,z,282,124,6,GOLD)
    for x in (-130,-59,59,130):
        m.box(x,0,52,6,126,48,wood,TIMBER)
    m.crest(0,-61,76,21,'802e3a')
    for z,w,d,h,c in [(105,314,153,8,wood),(113,318,157,4,GOLD),(117,316,155,5,'b88457')]:
        m.box(0,0,z,w,d,h,c,TIMBER if c!=GOLD else BRASS)
    for x in (-134,134):
        for y in (-53,53):
            m.drum(x,y,122,4,158,wood,n=10,kind=TIMBER)
            for z in (122,141,217,256):
                m.drum(x,y,z,7,9,GOLD,5)
            m.bar((x,y,206),(x*.63,y,262),3,GOLD)
        m.bar((x,-92,230),(x,92,230),4,GOLD)
    m.box(0,0,253,300,129,12,blue)
    m.box(0,0,261,306,134,5,GOLD)
    for angle in (0,pi):
        m.frame(0,0,angle)
        m.canopy(0,0,298,338,106,68,'39547c',13)
        for x in (-112,112):
            m.drum(x,-71,211,11,20,'ffd984',15,8,LIT)
            m.drum(x,-71,231,18,14,IRON,5,8)
            m.drum(x,-71,245,2,15,GOLD)
    m.frame(0,0,0)
    m.bar((-176,0,298),(176,0,298),4,GOLD)
    # Ribbed tea urn, spout and handles.
    for z,r,h,top,col in [(122,21,6,18,GOLD),(128,13,8,19,IRON),(136,19,13,26,GOLD),
                           (149,26,33,23,'ae633c'),(182,25,4,26,GOLD),(186,24,10,7,IRON),
                           (196,7,7,4,GOLD)]:
        m.drum(89,0,z,r,h,col,top,24,BRASS)
    for i in range(16):
        a=tau*i/16
        m.bar((89+26*cos(a),26*sin(a),149),(89+23*cos(a),23*sin(a),182),1,GOLD)
    m.bar((89,0,152),(89,-41,152),4,GOLD)
    m.drum(89,-41,145,4,17,GOLD)
    for s in (-1,1):
        m.bar((89+s*18,0,154),(89+s*35,0,172),3,GOLD)
        m.bar((89+s*35,0,172),(89+s*18,0,180),3,GOLD)
    m.box(-49,29,122,135,35,36,wood,TIMBER)
    for i in range(6):
        x=i*22-104
        for z,y in [(122,-7),(158,28)]:
            col=[red,'588681',IVORY,blue,'ab682d'][int(i+z)%5]
            m.drum(x,y,z,10,24,col,n=16)
            m.drum(x,y,z+24,11,4,GOLD,n=16)
            m.panel(x,y-10.5,z+7,11,9,IVORY)
    m.box(-49,-39,122,131,39,2,IVORY,LINEN)
    m.panel(-49,-79,93,131,30,IVORY,LINEN)
    m.box(-49,-67,122,131,25,2,IVORY,LINEN)
    for i in range(5):
        x=28*i-105
        m.drum(x,-44,124,13,2,'e8ddcc',n=16)
        m.drum(x,-44,126,6,12,IVORY,10,16)
        m.drum(x,-44,138,10,1,GOLD,n=16)
        m.drum(x,-44,139,8,1,'713226',n=16)
        m.bar((x+7,-44,129),(x+14,-44,134),1.3,GOLD)
        m.bar((x+14,-44,134),(x+8,-44,136),1.3,GOLD)
    return m


def festival_post():
    """Separate footings keep the walkable span out of the obstacle bounds."""
    m=Mesh()
    for z,r,h,top,c in [(0,39,34,32,IRON),(34,25,127,18,IRON),(161,23,11,23,GOLD),
                        (172,13,624,9,IRON),(796,24,38,17,GOLD),(834,16,78,2,IRON)]:
        m.drum(0,0,z,r,h,c,top)
    return m


def festoon():
    m=Mesh()
    for side in (-1,1):
        y=side*1370
        m.bar((0,y,785),(0,y-side*210,785),6,IRON)
        m.bar((0,y,647),(0,y-side*170,785),5,GOLD)
        for facing in (-1,1):
            m.frame(0,y-side*106,facing*pi/2)
            m.panel(0,-2,469,134,311,'923640',LINEN)
            m.face([(-67,-2,469),(0,-2,395),(67,-2,469)],'923640',LINEN)
            m.crest(0,-4,602,55,'762a3b')
            for x in (-58,58):
                m.panel(x,-4,467,4,307,GOLD)
        m.frame(0,0,0)
    for i in range(41):
        t=i/20-1
        y=1370*t
        z=653+172*t*t
        if i:
            m.bar(prev,(0,y,z),2.4,IRON)
        prev=(0,y,z)
        if abs(t)>.8:
            continue
        if i%2:
            col=('a12e39','d79934','345671','d19047')[(i//2)%4]
            p=[(0,y-27,z-6),(13,y+4,z-94),(0,y+27,z-6)]
            m.face(p,col,LINEN)
            m.face(p[::-1],col,LINEN)
            m.bar((0,y-27,z-6),(0,y+27,z-6),3,GOLD)
            m.bar((0,y,z-6),(0,y,z),2,IRON)
        else:
            m.drum(0,y,z-16,5,17,IRON)
            m.drum(0,y,z-33,7,18,'ffd884',10,8,LIT)
    return m


def aerostat():
    """Gored silk envelope, gilded hoops, suspended wicker basket and burner."""
    m=Mesh()
    profile=[(135,0),(183,106),(420,444),(575,738),(612,980),
             (568,1160),(463,1303),(298,1402),(136,1447),(31,1456)]
    for i in range(16):
        def p(l,rad,h):
            a=tau*(i+l/3)/16
            return rad*cos(a),rad*sin(a),h
        col=['923144',IVORY,'294568',IVORY][i%4]
        for j,((r,z),(r2,z2)) in enumerate(zip(profile,profile[1:])):
            for k in range(3):
                d=r*.024
                m.face([p(k,r+(k!=0)*d,z),p(k+1,r+(k!=2)*d,z),
                        p(k+1,r2+(k!=2)*r2*.024,z2),p(k,r2+(k!=0)*r2*.024,z2)],
                       GOLD if j in (0,7) else col,LINEN)
            m.bar(p(0,r,z),p(0,r2,z2),6,GOLD)
        if i%2==0:
            m.bar(p(0,135,0),p(0,99,-217),5,IRON)
    m.drum(0,0,1455,36,31,GOLD,11)
    m.drum(0,0,-311,84,102,'925634',104,16,TIMBER)
    m.drum(0,0,-227,108,22,GOLD,n=16)
    m.drum(0,0,-124,43,125,'ffdd9a',68,8,LIT)
    return m


def kiosk():
    """Twelve-sided florist with a scalloped canopy and brass crest."""
    m=Mesh()
    for z,r,h,top,col in [(0,245,16,243,SHADE),(16,214,100,214,'244442'),
                           (116,230,12,242,GOLD),(128,182,166,182,'24374a'),
                           (292,251,18,265,IRON),(310,270,109,150,COPPER),
                           (419,150,14,154,GOLD),(433,154,54,29,SLATE),
                           (487,37,73,4,GOLD)]:
        m.drum(0,0,z,r,h,col,top,12,PANE if z==128 else PLAIN)
    for i in range(12):
        m.frame(0,0,0)
        a=tau*i/12
        x,y=210*cos(a),210*sin(a)
        m.drum(x,y,117,9,188,IVORY,n=9)
        m.bar((x*1.28,y*1.28,312),(x*.714,y*.714,423),4,GOLD)
        m.frame(sin(a+pi/12)*204,-cos(a+pi/12)*204,a+pi/12)
        m.panel(0,-50,257,127,48,'813435')
        m.arch(0,-52,258,38,9,GOLD)
        m.panel(0,-53,266,51,6,IVORY)
        m.flower_box(0,60,['e7583d','f7b347','9d4c67'][i%3])
    return m


def terrace():
    m=Mesh()
    for j,x in enumerate((-270,270)):
        m.drum(x,0,0,59,13,IRON)
        m.drum(x,0,13,8,271,IRON)
        m.drum(x,0,88,102,12,STONE,n=24)
        m.drum(x,0,100,92,3,'996845',n=24,kind=TIMBER)
        m.drum(x,0,86,103,5,GOLD,n=24)
        for z in (12,75,109,210,246):
            m.drum(x,0,z,13,8,GOLD,10)
        for i in range(16):
            def rim(k):
                a=k*tau/16
                return (x+241*cos(a),241*sin(a),250)
            col=IVORY if i%2 else 'ab4135'
            a,b=rim(i),rim(i+1)
            m.face([a,b,(x,0,347)],col,LINEN)
            m.face([b,a,(x,0,338)],col,LINEN)
            for k in range(7):
                px,py,_=rim(i+k/6)
                h=237-17*sin(k*pi/6)
                if k:
                    m.face([(lx,ly,lh),(px,py,h),(px,py,250),(lx,ly,250)],col,LINEN)
                    m.bar((lx,ly,lh),(px,py,h),1.4,GOLD,4)
                lx,ly,lh=px,py,h
            m.bar(a,(x,0,341),2,IRON,4)
        m.drum(x,0,345,12,42,GOLD,3)
        for dy in [-145,145]:
            for side in (-1,1):
                u=x+side*35
                for delta in (-1,1):
                    m.bar((u,dy+delta*37,0),(u,dy+delta*29,55),4,IRON)
                m.bar((u,dy*1.19,54),(u,dy*1.28,124),4,IRON)
                m.drum(u,dy*1.28,124,6,9,GOLD,3)
            for k in range(6):
                m.box(x,dy-35+14*k,52,87,12,7,'955336',TIMBER)
            for k in range(3):
                m.box(x,dy*(1.22+.025*k),77+15*k,81,7,12,'ab6343',TIMBER)
            m.drum(x+28,dy*.39,103,17,3,IVORY,n=16)
            m.drum(x+28,dy*.39,106,7,13,IVORY,10,16)
            m.drum(x+28,dy*.39,119,9,1,'683d23',n=16)
            m.drum(x-28,dy*.39,103,22,3,IVORY,n=16)
            for j in range(3):
                m.drum(x-29+8*cos(j*2.1),dy*.39+8*sin(j*2.1),106,8,8,'d08a42',5,9)
    for x in (-536,536):
        m.box(x,0,0,81,493,59,STONE)
        for i in range(8):
            y=i*58-209
            for j in range(9):
                u=x+24*cos(j*2.4)
                v=y+21*sin(j*2.4)
                z=89+15*sin(j*3.3+i)
                m.drum(u,v,55,15,z-55,'3a5331',24,7)
                m.drum(u,v,z,24,23,'718436',8,7)
                for k in range(3):
                    m.drum(u+8*cos(k*2),v+8*sin(k*2),z+18,7,11,
                           ['c24952',IVORY,'eb984d'][(i+j)%3],4,6)
    return m


def bridge_trim():
    """Pier spandrels and pierced quayside railings fit the stock bridge parapet."""
    m=Mesh()
    for side in [-1,1]:
        y=-1030 if side<0 else 1230
        m.frame(0,y,0 if side<0 else pi)
        m.box(0,0,111,2360,59,16,STONE)
        for offset in (-126,126):
            m.box(0,offset*.17,126,2360,9,9,IRON)
        for i in range(-10,11):
            x=i*111
            m.box(x,0,126,8,13,64,IRON)
            m.arch(x+55,-6,136,48,5,IRON)
            m.panel(x+55,-8,147,11,11,GOLD)
        m.box(0,0,190,2370,21,11,GOLD)
        for x in [-935,935]:
            m.box(x,0,-219,178,167,431,STONE,MASONRY)
            m.box(x,0,202,204,191,23,IVORY)
            m.drum(x,0,225,54,112,IRON,33,12)
            m.drum(x,0,337,39,96,'ffcf75',58,10,LIT)
            m.drum(x,0,433,72,80,IRON,5,10)
        for i in range(40):
            def arch_point(t):
                f=t/40
                return (841*(2*f-1),-38,-221+185*4*f*(1-f))
            a,b=arch_point(i),arch_point(i+1)
            m.bar(a,b,21,STONE,6)
            m.face([a,b,(b[0],-38,1),(a[0],-38,1)],SHADE,MASONRY)
        m.crest(0,-56,44,61,COPPER)
    return m


def standard():
    m=Mesh()
    for z,r,h,c in [(0,44,38,IRON),(38,21,97,IRON),(135,11,557,IRON),(692,18,31,GOLD)]:
        m.drum(0,0,z,r,h,c)
    m.drum(0,0,723,23,76,GOLD,2)
    m.bar((0,0,676),(193,0,676),9,GOLD)
    for side in (-1,1):
        m.frame(95,0,0 if side>0 else pi)
        m.panel(0,-2,358,146,309,'7d2738')
        m.face([(-73,-2,358),(0,-2,274),(73,-2,358)],'7d2738')
        for x in (-65,65):
            m.panel(x,-4,354,6,309,GOLD)
        m.crest(0,-5,514,61,'842c42')
        m.panel(0,-5,381,8,85,GOLD)
    return m


def skyline():
    """Non-colliding distant cluster for a rising roofline beyond the quays."""
    m=Mesh()
    rng=Random(74)
    for i in range(-3,4):
        x=i*1720
        h=rng.randrange(2650,5690)
        roof=rng.choice([SLATE,TILE,COPPER])
        m.box(x,0,0,1650,2710,h,rng.choice(WALLS),MASONRY)
        for z in range(550,h-240,420):
            m.box(x,0,z,1680,2750,43,IVORY)
            for j in (-620,-310,0,310,620):
                m.panel(x+j,-1360,z+71,138,239,IRON)
        m.box(x,0,h,1790,2830,678,roof,ROOF,341)
        if i%2==0:
            m.tower(x,0,h+533,536,roof,i%3==0)
    return m


def foothills():
    """Continuous ground beyond the simulation and two receding wooded ridges."""
    m=Mesh()
    # An opening under the canal keeps the quays and visible water clear.
    for side in (-1,1):
        m.box(side*54150,0,-395,105700,214000,363,'706a68')
        m.box(0,side*67850,-395,2600,78500,363,'706a68')
    rng=Random(376)
    for row in range(2):
        n=480
        def profile(i):
            a=tau*i/n
            t=a+row*1.7
            elevation=(9850+2400*sin(t*7.)+1340*sin(t*11.)+575*sin(t*31.)
                       +324*sin(t*49.)+rng.uniform(-210,210)+row*4400)
            return [(r*cos(a),r*sin(a),z) for r,z in
                    [(69000+row*17100,0),(73500+row*17400,elevation*.63),
                     (80600+row*17400,elevation),(86900+row*17400,0)]]
        ring=[profile(i) for i in range(n)]
        for i,b in enumerate(ring):
            a=ring[i-1]
            for j,col in enumerate(('566865','526075','72828d')):
                m.face([a[j],b[j],b[j+1],a[j+1]],col)
    return m
