"""Build the Canal ensemble from centimetre profiles in Blender 5.2 background mode."""
from pathlib import Path
from math import sin, cos, pi, exp, sqrt, atan2
import bpy
import json
import numpy as np
from mathutils import Vector

OUT = Path(__file__).resolve().parents[1] / 'Saved/Canal'
OUT.mkdir(exist_ok=True, parents=True)
NAMES = ['Lyra', 'Iris', 'Bram', 'Celia']
# complexion, hair, strand light, jacket, lining, contrast, gem, iris
COLORS = [
    'ffdac7 c1cde6 f2eeff 22314e a83047 eee3ce 30dbd2 188fa4',
    'edbb98 793625 b55d32 216362 163342 efcb97 f19339 71a085',
    'b87755 291e2a 563c40 604645 253140 e5cfb1 56a69a 9c622f',
    'ffe0cb 362a3e 624969 873448 422e44 f1e1ca 809be1 496899']
SKIN, HAIR, LIGHT, COAT, TRIM, IVORY, GEM, IRIS, INK, BOOT, GOLD, WHITE, LIP, PANTS, LACE, RUBY = range(16)


def atlas(idx):
    """Diffuse + packed smoothness and metal masks. Reserve gutters around each tile."""
    colors = (COLORS[idx] + ' 24182a 382632 deb168 fffffa bd5957 252435 d9cab3 ac2734').split()
    v, u = np.mgrid[0:512, 0:512].astype(np.float32) / 511
    u, v = (u-.025)/.95, (v-.025)/.95
    rng = np.random.default_rng(79)
    pixels = np.ones((2048, 2048, 4), np.float32)
    for k, color in enumerate(colors):
        tile = pixels[k//4*512:k//4*512+512, k%4*512:k%4*512+512]
        rgb = np.array(list(bytes.fromhex(color))) / 255.
        noise = rng.normal(0, .016, u.shape)
        shade = .88 + .12*np.sin(np.pi*np.clip(v,0,1)) + noise
        if k in (HAIR,LIGHT):
            strand = u + .012*np.sin(5*v+u*7)
            shade = (.83+.14*np.sin(v*4)+.21*np.exp(-((v-.68)*12)**2)
                     + .07*np.sin(strand*82) + .04*np.sin(strand*449) + .038*np.sin(strand*717))
        if k in (COAT,TRIM,IVORY,PANTS,LACE):
            # Herringbone, twill and an embroidered lozenge motif.
            warp = np.where(np.mod(u*16,1)<.5,1,-1)
            shade += .055*np.cos((u+warp*v)*510)+.03*np.sin(v*660)
            shade += .048*np.sin(101*u+2*np.cos(5*v))+.025*np.sin(190*u+v*9)
            if k in (LACE,TRIM):
                shade += .16*(np.abs(np.cos(u*100)+np.sin(v*44))<.16)
        if k == IRIS:
            x, y = 2*u-1, 2*v-1
            r = np.hypot(x,y)
            shade = (.86-.56*y+.12*np.sin(atan_grid(x,y)*38)) * np.clip((1-r)*5,.15,1)
            shade *= np.where(r<.44,.12,1)
        tile[:,:,:3] = shade[:,:,None]*rgb
        if k == SKIN:
            blush = np.exp(-((abs(u-.5)-.097)*25)**2-((v-.296)*13)**2)
            tile[:,:,1:3] *= 1-.21*blush[:,:,None]
        tile[:,:,3] = .95 if k==GOLD else .74 if k in (IRIS,GEM,BOOT) else .54 if k in (HAIR,LIGHT) else .28
    image = bpy.data.images.new('T_'+NAMES[idx], width=2048, height=2048, alpha=True)
    image.alpha_mode='CHANNEL_PACKED'
    image.pixels.foreach_set(np.clip(pixels,0,1).ravel())
    image.filepath_raw=str(OUT/(image.name+'.png'))
    image.file_format='PNG'
    image.save()
    return image


def atan_grid(x,y):
    return np.arctan2(y,x)


def smooth(rows, n=3):
    a = [np.array(row) for row in rows]
    result = []
    for i in range(len(a)-1):
        p,q,r,s = a[max(0,i-1)], a[i], a[i+1], a[min(len(a)-1,i+2)]
        for t in np.arange(n)/n:
            result.append(.5*(2*q+(-p+r)*t+(2*p-5*q+4*r-s)*t*t+(-p+3*q-3*r+s)*t**3))
    return result+[a[-1]]


class Tailor:
    def __init__(self, idx):
        self.idx = idx
        self.verts, self.uv, self.faces, self.weights = [], [], [], []
        self.bones = {}
        self.bone = 'Chest'
        self.joint('Root',None,0,0,0)
        self.joint('Hips','Root',0,0,93)
        self.joint('Chest','Hips',0,0,113)
        self.joint('Neck','Chest',0,0,141)
        self.joint('Head','Neck',0,0,149)
        self.joint('Fringe','Head',0,8,166)
        self.joint('Blink','Head',0,9,157.7)
        for d in [-1,1]:
            s = 'L' if d<0 else 'R'
            self.joint('Thigh'+s,'Hips',d*9,0,92)
            self.joint('Knee'+s,'Thigh'+s,d*9,1,49)
            self.joint('Foot'+s,'Knee'+s,d*9,0,9)
            self.joint('Toe'+s,'Foot'+s,d*9,11,4)
            self.joint('Arm'+s,'Chest',d*18,0,136)
            self.joint('Elbow'+s,'Arm'+s,d*23,-1,109)
            self.joint('Wrist'+s,'Elbow'+s,d*24,3,85)
            self.joint('Tail'+s,'Hips',d*10,-9,100)
            self.joint('Hem'+s,'Tail'+s,d*14,-13,74)
            self.joint('Lock'+s,'Head',d*7,-7,157)
            self.joint('Tip'+s,'Lock'+s,d*10,-14,134)

    def joint(self,name,parent,x,y,z):
        self.bones[name] = (parent,(x,-y,z))

    def surface(self,rows,cols,mat,point,flip=False):
        base = len(self.verts)
        for j in range(rows+1):
            for i in range(cols+1):
                u,v = i/cols,j/rows
                x,y,z = point(j,i,u,v)
                self.verts.append((x,-y,z))
                self.uv.append(((mat%4+.025+.95*u)/4, (mat//4+.025+.95*v)/4))
                weight = self.bone if isinstance(self.bone,str) else self.bone(x,y,z)
                self.weights.append({weight:1.} if isinstance(weight,str) else weight)
                if j and i:
                    b=base+j*(cols+1)+i
                    poly=(b-cols-2,b-cols-1,b,b-1)
                    self.faces.append(poly[::-1] if flip else poly)

    def lathe(self,mat,profile,x=0,n=20,fold=0,start=-pi,end=pi,shape=None):
        # Each cross section is z, half-width, half-depth, centre depth, lateral offset.
        def pt(j,i,u,v):
            z,w,h,y,dx=profile[j]
            t=start+(end-start)*u
            q=1+fold*cos(t*16+.3*v)
            p=(x+dx+w*sin(t)*q,y+h*cos(t)*q,z)
            return shape(*p,t,v) if shape else p
        self.surface(len(profile)-1,n,mat,pt)

    def bulb(self,mat,x,y,z,w,h,r,n=12):
        self.lathe(mat,[(z-r*cos(t),w*sin(t),h*sin(t),y,0)
                        for t in np.linspace(.007,pi-.007,max(6,n//2+1))],x,n)

    def cord(self,mat,points,width,depth=1,n=8,steps=3):
        rows=smooth(points,steps)
        def pt(j,i,u,v):
            t=2*pi*u
            tangent=Vector(rows[min(j+1,len(rows)-1)][:3]-rows[max(j-1,0)][:3]).normalized()
            side=tangent.cross(Vector((0,1,0))).normalized()
            if side.length<.1:
                side=Vector((1,0,0))
            front=side.cross(tangent)
            return Vector(rows[j][:3])+float(width*rows[j][3])*(side*sin(t)+front*cos(t)*depth)
        self.surface(len(rows)-1,n,mat,pt,True)

    def head(self):
        self.bone='Neck'
        self.lathe(SKIN,smooth([(135,7,6,0,0),(142,4.7,4.9,0,0),(151,4.4,5.3,.7,0)]))
        self.bone='Head'
        def features(x,y,z,t,v):
            if abs(t)<1.45:
                def g(cx,cz,w,h):
                    return exp(-((abs(x)-cx)/w)**2-((z-cz)/h)**2)
                y+=1.42*g(0,154.9,1.05,1.05)+.85*g(0,156,1.1,2.5)+.35*g(0,152,2.2,1.1)
                y+=.49*g(4.7,155.5,2.65,2)-.48*g(3.6,158,2.1,1.12)
            return x,y,z
        self.lathe(SKIN,smooth([(147.6,.35,.5,6,0),(148,2.15,2.8,5.15,0),
            (150,5.2,5.75,3.1,0),(153,7.45,7.9,1.2,0),(156,8.55,9.28,.18,0),
            (159,8.72,9.47,0,0),(163,8.86,9.48,-.2,0),(167,7.12,8,-.65,0),
            (170,1,1,-1,0)],5),n=72,shape=features)
        for d in (-1,1):
            self.bulb(SKIN,d*8.55,-.15,155.7,1.46,1.22,2.54)
            if self.idx!=2:
                self.bulb(GOLD,d*9.4,.68,153.45,.51,.55,.52)
                self.bulb(GEM,d*9.4,.68,152.15,.48,.48,1.15)
            self.bone='Blink'
            # Sclera follows the face curvature, with independent raised iris and lid rims.
            def eye(j,i,u,v):
                a=2*u-1
                w=(1-a*a)**.73
                return d*(3.66+2.14*a),8.42-.98*a+.51*w-.34*a*a,157.7+.23*a+(v*2-1)*1.02*w
            self.surface(5,24,WHITE,eye,d<0)
            def iris(j,i,u,v):
                a=2*u-1
                b=(2*v-1)*sqrt(max(0,1-a*a))
                return d*(3.55+.99*a),9.1-.45*a-.07*(a*a+b*b),157.74+b*.99
            self.surface(16,20,IRIS,iris,d<0)
            self.bulb(INK,d*3.55,9.14,157.78,.4,.17,.61)
            self.bulb(WHITE,d*3.55-.31,9.42+.13*d,158.16,.225,.16,.20)
            for lid in (1,-1):
                path=[]
                for i in range(13):
                    a=i/6-1
                    x,y,z=eye(0,0,i/12,(lid+1)/2)
                    path.append((x,y+.12,z,.4+.7*(1-a*a)+.37*a))
                if lid==1:
                    path.extend([(d*6.18,6.98,158.32,.78),(d*6.61,6.53,158.65,.03)])
                self.cord(INK,path,.185 if lid==1 else .065)
            self.bone='Head'
            self.cord(HAIR if self.idx else INK,[(d*1.49,9.45,160.36,.31),(d*3.6,8.84,160.93,1),
                (d*5.03,7.93,161.04,.76),(d*6.22,6.73,160.66,.08)],.22)
        self.cord(LIP,[(-1.92,9.04,152.27,.1),(-.52,9.53,152.22,1),(0,9.55,152.16,.85),
                       (.52,9.53,152.22,1),(1.92,9.04,152.27,.1)],.19)
        self.bulb(LIP,0,9.45,151.93,1.2,.18,.17)
        self.hair()

    def hair(self):
        idx=self.idx
        def scalp(j,i,u,v):
            a=(u-.5)*2*pi
            t=(1-v)*(1.76-.65*cos(a))
            return 9.65*sin(a)*sin(t),10.9*cos(a)*sin(t)-.4,159+12.6*cos(t)
        self.surface(16,48,HAIR,scalp)
        for i in range(-9,10):
            a=i*.313
            b=abs(a)
            length=(24,19,9,13)[idx]
            if b<1.35:
                self.bone='Fringe'
                x=i*2.03
                end=161.45+1.63*sin(i*2.63)+idx*.65-2.4*(abs(i)==4)
                path=[(x*.22-2,2,171,.6),(x*.59-1,7,168.8,1.08),
                      (x-1,10.55-.049*x*x,165,.94),(x+1.55,10.76-.061*x*x,end,.045)]
                self.cord(LIGHT if i%4==0 else HAIR,path,1.91,.49,12,6)
            else:
                self.bone='Head'
                x=sin(a)
                y=cos(a)
                path=[(x*3,y*3,171.3,.46),(x*8.5,y*9.4,166,1.15),
                      (9.76*x,10.6*y,158,1.09),(10.71*x,11*y-1,161-length*.77,.86),
                      (10.77*x+sin(i),10*y-3,159-length+sin(7*i)*2,.025)]
                self.cord(LIGHT if i%5==0 else HAIR,path,2.81,.68,10,5)
        for d,s in [(-1,'L'),(1,'R')]:
            self.bone='Head'
            if idx==0:
                for i in range(6):
                    self.bone=lambda x,y,z: mix('Lock'+s,'Tip'+s,134,z,7)
                    a=i*pi/3
                    self.cord(LIGHT if i==2 else HAIR,[(7*d,-5,163,.53),
                        (d*9+cos(a)*2,-10+sin(a)*2,152,1.18),
                        (d*12+cos(a)*3,-15+sin(a)*3,135,1.42),
                        (d*9+cos(a)*3.5,-19+sin(a)*3,115,1.03),
                        (d*14+cos(a)*2.9,-21+sin(a)*4,103+7*sin(a),.48),
                        (d*16+cos(a)*4,-18+sin(a)*4,99+8*sin(a),.018)],2.32,.91,10,6)
                self.bone='Head'
                self.bulb(TRIM,d*9,-8,156,3.9,2.7,3.1)
                self.bulb(GOLD,d*9,-10,156,2.4,1.7,2.5)
                self.bulb(GEM,d*9,-11.38,156,1.36,.86,1.42)
            elif idx==3:
                self.bulb(HAIR,0,-9,166,7,7,7,22)
            if idx!=2:
                self.cord(HAIR,[(d*6,6,167,.25),(d*8.5,5.2,160,1),
                    (d*8.84,4,151,.74),(d*7.6,5,145+idx,.055)],1.94,.68,12,6)
        if idx in (1,2):
            height=173 if idx==1 else 180
            self.lathe(COAT if idx==1 else INK,smooth([(164,10,11,0,0),
                (164.5,16,17,0,0),(165.4,12,12,0,0),(height-2,13,13,0,idx-1),
                (height,11,11,0,idx-1),(height+.2,.25,.25,0,idx-1)]),n=36)
            self.lathe(TRIM if idx==1 else GOLD,[(165,14,14,0,0),(168,14,14,0,0)],n=36)
            self.cord(IVORY,[(10,8,165,.3),(14,6,172,1),(16,3,178,.01)],1.83,.45)
        if idx==2:
            self.bone='Head'
            for d in [-1,1]:
                self.cord(HAIR,[(0,9.76,152.95,.35),(d*1.7,9.42,152.59,1),(d*3.28,8.68,151.9,.21)],.61)
        if idx in (0,3):
            for i in range(3):
                self.bulb(GOLD,-8.9,5.5,162+i*1.23,1.52,.64,.45)
            self.bulb(GEM,-9.41,5.98,163.3,.73,.61,.89)

    def outfits(self):
        idx=self.idx
        tunic=IVORY if idx in (0,1) else COAT
        self.bone=lambda x,y,z: mix('Chest','Hips',113,z,10)
        self.lathe(PANTS,smooth([(82,14.5,8.9,0,0),(93,17,12.2,0,0),(101,16,12.2,0,0)]))
        self.lathe(tunic,smooth([(100,16,11,0,0),(104,14.2,10,0,0),(107,13,9.2,0,0),
            (117,14,10,0,0),(129,17.7,12.3,.8,0),(137,19,9,0,0),
            (141,10,7,0,0),(143,5.1,5.55,0,0)]),n=44,fold=.012)
        self.lathe(COAT,smooth([(98,18,12.9,0,0),(107,14,10.1,0,0),(119,15.4,10.9,0,0),
            (129,18.45,13.1,.81,0),(137,19.8,9.89,0,0),(141.38,10,7.4,0,0),
            (143,5.48,6,0,0)]),n=50,start=.297,end=2*pi-.297,fold=.019)
        self.lathe(BOOT,[(99,18.1,13.6,0,0),(104,16.3,12.11,0,0)])
        for z,w,h in [(99,18.45,13.97),(104,16.73,12.51)]:
            self.lathe(GOLD,[(z,w,h,0,0),(z+.6,w,h,0,0)])
        self.bulb(GOLD,0,13,101.5,3.61,1.23,3)
        self.bulb(GEM,0,14,101.5,2.06,.75,2.06)
        for z,y in [(109,9.6),(114,9.87),(119,11.32),(124,12.87)]:
            self.bulb(GOLD,0,y,z,.76,.45,.76)
        for d,s in [(-1,'L'),(1,'R')]:
            self.bone='Chest'
            path=[(d*5,5.83,143,.35),(d*10.76,8.03,137.2,1),
                  (d*6.92,13.46,129,.72),(d*4.4,11.2,118,.05)]
            self.cord(TRIM,path,3.11,.37)
            self.cord(GOLD,[(x-d*r*2.48,y+1,z,r) for x,y,z,r in path],.32)
            for z in [114,119,124]:
                self.bulb(GOLD,d*7,10.7+(z-114)*.175,z,.66,.66,.66)
            if idx!=2:
                self.cord(TRIM,[(0,10,138,.63),(d*5.2,11,140,1),(d*7.6,10,140,.35)],2.41,.58)
                self.cord(TRIM,[(0,10,138,.63),(d*2.8,14.7,132,.8),(d*3.61,14.74,127,.46)],1.85,.26)
            # Bell sleeves and gloves with individually tapered fingers.
            self.bone=lambda x,y,z: mix('Arm'+s,'Elbow'+s,109,z,6)
            self.lathe(COAT,smooth([(85,4.45,4.45,3,24*d),(91,5.1,5,2,24*d),
                (102,5.92,6.05,0,23.4*d),(109,5.56,5.52,-1,23*d),(115,6.3,6.49,0,22*d),
                (126,6.55,7,0,20*d),(134,7.42,7.52,0,18*d),(139,6,6,0,17*d),
                (141,1.55,1.55,0,16*d)]),fold=.035)
            self.bone='Elbow'+s
            for z,h,r,mat in [(84,6,5.72,TRIM),(84,.84,5.92,GOLD),(89,.73,5.98,GOLD)]:
                self.lathe(mat,[(z,r,r,3,24*d),(z+h,r,r,3,24*d)])
            self.bone='Wrist'+s
            glove=BOOT if idx in (0,2) else SKIN
            self.bulb(glove,d*24,3.6,81,2.47,3.88,6)
            for i in range(4):
                y=1.38+i*1.5
                self.cord(glove,[(24*d,y,80,.95),(24*d,y,76,1),(d*23.35,y,72+abs(2-i),.72),
                      (d*22.31,y+.41,71+abs(2-i),.18)],.84)
            self.cord(glove,[(23*d,5.7,82,1.41),(22.39*d,7,79,1.11),(21*d,7.61,76,.31)],1.11)
            self.bone=lambda x,y,z: mix('Tail'+s,'Hem'+s,74,z,8)
            length=(52,77,62,69)[idx]
            arc=(1.15 if idx==0 else .54,pi+.048)
            if d==-1:
                arc=(-arc[1],-arc[0])
            def section(z):
                t=(100-z)/(100-length)
                return z,18.6+9*t,14.1+10*t,-5*t,0
            for mat,lo,hi in [(COAT,length,100),(TRIM,length-4,length),(GOLD,length-1,length)]:
                self.lathe(mat,[section(z) for z in np.linspace(lo,hi,13 if hi==100 else 2)],
                           n=42,fold=.064,start=arc[0],end=arc[1])
            self.bone=lambda x,y,z: mix('Thigh'+s,'Knee'+s,49,z,6)
            self.lathe(PANTS,smooth([(9,4.25,4.31,0,0),(21,5,5.6,0,0),(36,6,6.71,0,0),
                (49,5.38,6.14,1,0),(61,6.6,7.5,1,0),(78,8.4,9.43,0,0),
                (91,9.36,10.15,0,-.4*d),(97,6,7,0,-d)]),x=d*9)
            self.bone='Knee'+s
            top=(43,24,19,36)[idx]
            self.lathe(BOOT,smooth([(7,5.6,6.58,0,0),(13,5.38,6.24,0,0),
                       (top*.76,6.7,7.4,0,0),(top,7.2,8.41,.58,0)]),x=d*9)
            for z in [top-2,top-4.26,12]:
                self.lathe(GOLD,[(z,7.33,8.6,.5,0),(z+.74,7.33,8.6,.5,0)],x=d*9)
            self.bone='Foot'+s
            self.lathe(BOOT,smooth([(2,5.78,12.61,5,0),(5,5.89,12.42,5,0),
                (8,5.67,10.1,3.4,0),(12,5.15,6.1,0,0)]),x=d*9)
            self.lathe(INK,[(0,.3,.3,5,0),(0,6,12.92,5,0),(2.6,6,12.92,5,0)],x=d*9)
        self.bone='Chest'
        if idx in (0,3):
            self.lathe(IVORY if idx==0 else COAT,smooth([(127,28.61,14.4,0,0),
                (136,27.4,13,0,0),(141.8,21.4,11,0,0),(144,7.55,7.71,0,0)]),
                n=64,fold=.041,start=.42,end=2*pi-.42)
            self.lathe(GOLD,[(126,29,14.8,0,0),(127.41,28.94,14.65,0,0)],
                       n=64,fold=.041,start=.42,end=2*pi-.42)
        if idx==3:
            self.bone='Hips'
            self.lathe(COAT,smooth([(54,31,23,0,0),(76,24,18,0,0),(100,17.8,13.7,0,0)]),n=96,fold=.075)
            self.lathe(LACE,[(51,32,24,0,0),(56,31.7,23.8,0,0)],n=96,fold=.075)
        if idx==1:
            self.cord(BOOT,[(-16,6,139,.8),(-7,14,128,1),(6,12,112,1),(17,8,98,1)],2.3,.37)
            self.bone='Hips'
            self.lathe(BOOT,smooth([(81,.1,.1,12,13),(82,8,6,12,13),(96,8,6,12,13),(98,.2,.2,12,13)]))
            self.bulb(GOLD,13,18,92,2,1.2,2.4)
        self.bone='Chest'
        self.lathe(TRIM,[(139,10,9,0,0),(142,8,8,0,0),(146,6.4,6.6,0,0)])
        self.bulb(GOLD,0,11.12,138,2.83,1.21,3.31)
        self.bulb(GEM,0,12.08,138,1.91,1.06,2.41)
        # Brass compass rose on the cape back.
        self.bulb(GOLD,0,-13.8,132,4.5,.65,4.5)
        self.bulb(TRIM,0,-14.4,132,3.85,.45,3.85)
        self.bulb(GEM,0,-14.95,132,1.2,.42,3.5)
        self.bulb(GOLD,0,-14.96,132,3.3,.47,.61)

    def export(self):
        bpy.ops.object.select_all(action='SELECT')
        bpy.ops.object.delete(use_global=False)
        name=NAMES[self.idx]
        mesh=bpy.data.meshes.new(name)
        def fit(x,y,z):
            w=(.79,.85,1.04,.82)[self.idx] if z<144 else 1.
            return x*w,y,z
        mesh.from_pydata([fit(*p) for p in self.verts],[],self.faces)
        mesh.update()
        obj=bpy.data.objects.new(name,mesh)
        bpy.context.collection.objects.link(obj)
        layer=mesh.uv_layers.new()
        for loop in mesh.loops:
            layer.data[loop.index].uv=self.uv[loop.vertex_index]
        for p in mesh.polygons:
            p.use_smooth=True
        mat=bpy.data.materials.new('M_'+name)
        mat.use_nodes=True
        tex=mat.node_tree.nodes.new('ShaderNodeTexImage')
        tex.image=atlas(self.idx)
        bsdf=mat.node_tree.nodes.get('Principled BSDF')
        mat.node_tree.links.new(tex.outputs[0],bsdf.inputs['Base Color'])
        mesh.materials.append(mat)
        rig=bpy.data.armatures.new('Canal')
        arm=bpy.data.objects.new('Armature',rig)
        bpy.context.collection.objects.link(arm)
        bpy.context.view_layer.objects.active=arm
        bpy.ops.object.mode_set(mode='EDIT')
        for key,(parent,origin) in self.bones.items():
            b=rig.edit_bones.new(key)
            b.head=fit(*origin)
            b.tail=Vector(b.head)+Vector((0,0,4))
            if parent:
                b.parent=rig.edit_bones[parent]
        bpy.ops.object.mode_set(mode='OBJECT')
        groups={k:obj.vertex_groups.new(name=k) for k in self.bones}
        for i,weights in enumerate(self.weights):
            for k,w in weights.items():
                if w>0:
                    groups[k].add([i],w,'REPLACE')
        obj.parent=arm
        obj.modifiers.new('Skin','ARMATURE').object=arm
        bpy.ops.export_scene.fbx(filepath=str(OUT/('SK_'+name+'.fbx')),add_leaf_bones=False,
            bake_anim=False,mesh_smooth_type='FACE',use_tspace=True,apply_unit_scale=True)
        print(name,len(self.verts),len(self.faces))
        if self.idx:
            # Collapse details in bind pose. Carry separate left/right swing weights
            # through decimation and preserve the UV seams on the resulting triangles.
            mod=obj.modifiers.new('Crowd','DECIMATE')
            mod.ratio=.064
            deps=bpy.context.evaluated_depsgraph_get()
            proxy=obj.evaluated_get(deps).to_mesh()
            proxy.calc_loop_triangles()
            verts,uv,colors,triangles=[],[],[],[]
            lookup={}
            for tri in proxy.loop_triangles:
                face=[]
                for loop in tri.loops:
                    vertex=proxy.vertices[proxy.loops[loop].vertex_index]
                    tex=tuple(proxy.uv_layers.active.data[loop].uv)
                    key=(vertex.index,tex)
                    if key not in lookup:
                        lookup[key]=len(verts)
                        x,y,z=vertex.co
                        verts.append((-y,x,z))
                        uv.append(tex)
                        swing=0.
                        for group in vertex.groups:
                            joint=obj.vertex_groups[group.group].name
                            d=1 if joint.endswith('R') else -1
                            if joint.startswith(('Thigh','Knee','Foot')):
                                swing+=d*group.weight*min(1,max(0,(92-z)/83))
                            if joint.startswith(('Arm','Elbow','Wrist')):
                                swing-=d*group.weight*min(.68,max(0,(136-z)/93))
                        colors.append((max(0,swing),max(0,-swing),max(0,1-z/49),1.))
                    face.append(lookup[key])
                triangles.append(face)
            (OUT/(name+'.json')).write_text(json.dumps([verts,triangles,uv,colors]))
            print('Crowd',name,len(triangles))


def mix(upper,lower,pivot,z,radius):
    a=min(1,max(0,.5+(z-pivot)/(2*radius)))
    a=a*a*(3-2*a)
    return {upper:a,lower:1-a}


bpy.context.scene.unit_settings.system='METRIC'
bpy.context.scene.unit_settings.scale_length=.01
for idx in range(4):
    model=Tailor(idx)
    model.head()
    model.outfits()
    model.export()
