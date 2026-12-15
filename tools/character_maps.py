"""Offline hm08 UV-space material processing. All intensity maps are linear."""
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, maximum_filter
from scipy.spatial import cKDTree


def byte(a):
    return np.clip(np.rint(a),0,255).astype(np.uint8)


def vector(x, y, z):
    return Image.fromarray(byte(np.stack(np.broadcast_arrays(x,y,z),axis=-1)))


def relief(h, gain, step):
    dy, dx = np.gradient(h)
    x, y = [np.round(-a*gain/step)*step for a in (dx,dy)]
    image = vector(128+x,128+y,np.sqrt(np.maximum(0,127**2-x*x-y*y))+128)
    return image.quantize(192,dither=Image.Dither.NONE)


def occlusion(pos, uv, q):
    # Approximate obscurance from the solid angles of nearby oriented surface
    # patches. Use welded positions across UV seams, then rasterize into charts.
    ids, faces = np.unique(q[:,:,0],return_inverse=True)
    faces = faces.reshape(-1,4)
    p = pos[ids]
    a,b,c,d = p[faces].transpose(1,0,2)
    area = np.cross(c-a,d-b)*.5
    n = np.zeros_like(p)
    for col in faces.T:
        np.add.at(n, col, area)
    n /= np.linalg.norm(n,axis=1)[:,None]
    centers = p[faces].mean(1)
    dist, idx = cKDTree(centers).query(p,k=96)
    ray = (centers[idx]-p[:,None])/dist[:,:,None]
    lambert = np.maximum(0,np.einsum('ijk,ik->ij',ray,n)-.025)
    solid = np.maximum(0,-np.einsum('ijk,ijk->ij',ray,area[idx]))/(np.pi*dist**2+.0002)
    ao = np.exp(-1.75*(solid.clip(0,.35)*lambert*np.exp(-dist/.25)).sum(1))
    sheet = Image.new('L',(2048,2048),255)
    draw = ImageDraw.Draw(sheet)
    for poly, alpha in zip(uv[q[:,:,1]], ao[faces].mean(1)):
        draw.polygon([(round(u*2047),round((1-v)*2047)) for u,v in poly],fill=round(255*alpha))
    return gaussian_filter(np.asarray(sheet,dtype='f'),2.1)


class Maps:
    def __init__(self, system, data):
        self.system, self.data = system, data

    def skin(self, pos, uv, q):
        folder = self.system/'skins/young_caucasian_male'
        color = np.asarray(Image.open(folder/'young_lightskinned_male_diffuse.png'),dtype='f')
        blood = np.asarray(Image.open(self.data/'textures/sss.png').convert('L'),dtype='f')
        y,x = np.ogrid[:2048,:2048]
        def spot(u,v,w,h):
            return np.exp(-(((x-u)/w)**2+((y-v)/h)**2).astype('f'))
        lips = spot(1863,1062,24,53)
        nose = spot(1804,1062,39,48)
        cheeks = spot(1766,956,54,60)+spot(1766,1168,54,60)
        forehead = spot(1632,1062,75,115)
        eyes = spot(1710,991,30,46)+spot(1710,1130,30,46)
        ears = spot(1742,771,64,44)+spot(1742,1353,64,44)
        warm = cheeks+.65*nose+.7*ears
        color[:,:,0] += 5*warm
        color[:,:,1] -= 6*warm
        color[:,:,2] -= 4*warm
        # The source hemoglobin tint and spectral wrap both warm the lids.
        # Reduce red chroma without bleaching the socket shadow.
        color[:,:,0] -= 17*eyes
        color[:,:,1] += 5*eyes
        color[:,:,2] += 6*eyes
        self.hairline(color)
        # Keep a lip-specific longitudinal grain, and derive fine relief from
        # the photographic variation in the source, including hand creases.
        luma = color[:,:,1]
        fine = luma-gaussian_filter(luma,2.4)
        rng = np.random.default_rng(213)
        grain = rng.standard_normal(luma.shape,dtype='f')
        color += (fine*.52+gaussian_filter(grain,1.85)*14)[:,:,None]
        h = .42*fine+2.8*gaussian_filter(grain,.48)+lips*12*gaussian_filter(grain,(.48,2.3))
        # No unused torso or foot charts in the published dressed texture.
        used = Image.new('L',(2048,2048))
        draw = ImageDraw.Draw(used)
        for face in uv[q[:,:,1]]:
            draw.polygon([(round(u*2047),round((1-v)*2047)) for u,v in face],fill=1)
        unused = maximum_filter(np.asarray(used),size=25)==0
        h[unused] = 0
        color[unused] = [233,183,146]
        ao = occlusion(pos,uv,q)
        rough = (.56-.17*np.maximum.reduce([nose,lips,.84*forehead])+.025*cheeks+.0025*fine).clip(.36,.62)
        mask = (.46+.014*(blood-75)+.24*warm+.36*eyes+.44*lips+.32*ears).clip(.18,1)
        orm = np.stack((4*np.round(ao/4),byte(rough*32)*8,np.zeros_like(ao),byte(mask*63)*4),axis=-1)
        return ('skin',Image.fromarray(byte(color)).quantize(256,dither=Image.Dither.NONE),
                relief(h,2.35,4),Image.fromarray(byte(orm)))

    @staticmethod
    def hairline(color):
        # hm08's face chart is rotated. Follow the frontal arc down to
        # both temples, keeping the pigment neutral for all six hair dyes.
        scalp = color[803:1314,1450:1730]
        y,x = np.ogrid[803:1314,1450:1730]
        lateral = abs(y-1058)
        arc = np.interp(lateral,[0,40,80,115,134,148,165,186,213],
                        [1584,1587,1597,1618,1642,1669,1692,1695,1675])
        depth = arc-x + 1.6*np.sin(.18*y)+1.1*np.cos(.32*y)
        rng = np.random.default_rng(842)
        fibre = y+.27*(x-arc)*np.sign(y-1058)+1.8*np.sin(.21*x+.075*y)
        roots = np.interp(fibre,np.arange(803,1314),rng.uniform(0,1,511))
        pigment = np.clip((depth+23+9*roots)/45,0,1)**1.6
        pigment *= np.clip((222-lateral)/38,0,1)*np.clip((x-1450)/46,0,1)
        scalp *= (1-pigment*(.155+.11*roots))[:,:,None]

    def eyes(self):
        color = Image.open(self.system/'eyes/materials/brownlight_eye.png').convert('RGB')
        rgb = np.asarray(color,dtype='f')
        y,x = np.ogrid[:1024,:1024]
        r = np.minimum(np.hypot(x-296,y-726),np.hypot(x-723,y-304))
        iris = np.clip((127-r)/9,0,1)[:,:,None]
        tone = (rgb.mean(2)*1.45)[:,:,None]
        return 'iris',Image.fromarray(byte(rgb*(1-iris)+tone*iris)),None,None

    @staticmethod
    def locks(size, charts, seed):
        # Parallel clumps split into individually swept fibres. Tip lengths
        # vary at both scales so the mip chain retains a feathered edge.
        h,w = size
        rng = np.random.default_rng(seed)
        t = np.linspace(0,1,h,dtype='f')[:,None]
        x = np.arange(w,dtype='f')[None,:]
        u = (x+.5)*charts/w
        envelope = np.sin(np.pi*(u%1))
        bend = np.sin(.17*x+4*t)+.4*np.sin(.073*x-7*t)
        flow = x+envelope*(.28+1.3*t)*bend
        def noise(spacing):
            grid = np.arange(-4,w+5,spacing)
            return np.interp(flow,grid,rng.uniform(-1,1,len(grid))).astype('f')
        clump, shaft = noise(6),noise(1)
        split = .67*shaft+.33*clump
        core = np.clip((envelope+.35*split-.09)*2.1,0,1)
        ends = np.clip((.89+.105*shaft+.055*clump-t)*12,0,1)
        alpha = 255*core*ends*np.clip(t*100,0,1)
        value = (1.06+.38*split+.12*clump)*(.91+.15*np.minimum(1,t*6))
        return value,alpha

    def hair(self, folder, name):
        card = name.startswith(('eyebrow','eyelash'))
        file = name+('.png' if card else '_diffuse.png')
        rgba = np.asarray(Image.open(folder/file).convert('RGBA').resize((1024,1024),Image.Resampling.LANCZOS))
        alpha = rgba[:,:,3].astype('f')
        value = rgba[:,:,0].astype('f')
        value = (value+6)/np.median(value[alpha>140]+6)
        strand = (value**.72).clip(.32,1.5)
        if card:
            # Resample the authored filament masks with a local contrast
            # boost. Suppress faint isolated fringe pixels before mipmapping.
            alpha = gaussian_filter(alpha,.68)
            alpha = np.clip(alpha+.56*(alpha-gaussian_filter(alpha,2.1)),0,255)
            alpha = 255*np.clip((alpha-32)/205,0,1)
            strand = np.clip(.62+.31*strand,.65,1.12)
        else:
            y,x = np.ogrid[:1024,:1024]
            flow = x+2.4*np.sin(y*.029+x*.017)+1.6*np.cos(y*.014+x*.05)
            rng = np.random.default_rng(422)
            fibres = np.interp(flow,np.arange(1024),rng.normal(0,.19,1024)).astype('f')
            strand = (strand*(1+fibres)).clip(.25,1.5)
            alpha *= np.where(alpha<245,np.clip(1+fibres*.85,.43,1),1)
        strand *= np.linspace(.82,1.1,1024,dtype='f')[:,None]
        if name=='long01':
            # Inner sheet carries volume. Outer cards use independent charts.
            strand[:,:633] = (.57+.48*strand[:,:633])*(.88+.12*np.minimum(1,y/210))
            strand[:,640:],alpha[:,640:] = self.locks((1024,384),4,334)
        if name=='short01':
            strand[:819] = np.asarray(Image.fromarray(strand).resize((1024,819)))
            alpha[:819] = np.asarray(Image.fromarray(alpha).resize((1024,819)))
            strand[819:],alpha[819:] = self.locks((205,1024),16,92)
            alpha[819:] *= np.linspace(.98,.5,205)[:,None]
        strand = np.clip(strand,.18,1.5)
        grey = np.minimum(15,np.round(10*strand)).astype('B')
        opacity = np.round(alpha/17).astype('B')
        image = Image.fromarray(grey*16+opacity)
        image.putpalette([i//16*17 for i in range(256) for _ in range(3)])
        image.info['transparency'] = bytes(i%16*17 for i in range(256))
        gain = 12 if card else 78 if name in ('short01','long01') else 54
        normal = relief(strand+alpha/420,gain,12)
        return name,image,normal,None

    def fabric(self, name):
        folder = self.system/'clothes'/name
        def read(part):
            return np.asarray(Image.open(folder/(name+'_'+part+'.png')).convert('RGB').resize((1024,1024)),dtype='f')
        color = read('diffuse')
        y,x = np.ogrid[:1024,:1024]
        if name.startswith('shoes'):
            h = gaussian_filter(np.random.default_rng(71).standard_normal((1024,1024),dtype='f'),.82)
            color += 11*h[:,:,None]
            normal = relief(h,20,10)
            orm = vector(240+np.minimum(np.round(h*2)*8,0),127+np.round(h*2)*8,0)
        else:
            weave = np.cos(2*np.pi*x/3)+np.sin(2*np.pi*y/4)+.78*np.sin((x+y)*np.pi/3)
            gray = color.mean(2)
            gray[:435] = 205+(gray[:435]-205)*1.38
            gray[93:213,168:345] = 205
            gray[69:202,451:722] = 205
            gray[435:] *= 1.6
            gray += 4*weave
            n = read('normal')
            n += (np.asarray(relief(weave,6,2).convert('RGB'),dtype='f')-[128,128,255])
            normal = Image.fromarray(byte(4*np.round(n/4))).quantize(192,dither=Image.Dither.NONE)
            ao = read('ao')[:,:,0]
            # The gray ribbed binding follows the neck seam of the hm08 shirt.
            top = np.hypot((x-181)/51.,(y-21)/50.)
            gray *= 1-.27*np.exp(-((top-1.08)/.10)**2)
            color = np.repeat(gray[:,:,None],3,axis=2)
            orm = vector(ao,211+weave*6,0).quantize(192,dither=Image.Dither.NONE)
        return name,Image.fromarray(byte(color)).quantize(128,dither=Image.Dither.NONE),normal,orm

    def facial_hair(self):
        rng = np.random.default_rng(68)
        sheet = Image.new('L',(1024,1024))
        draw = ImageDraw.Draw(sheet)
        for x in rng.uniform(20,1004,480):
            height = rng.uniform(480,1024)
            slope = rng.uniform(-70,70)
            draw.line([(x,0),(x+slope*.4,height*.6),(x+slope,height)],int(rng.integers(90,255)),3)
        alpha = np.asarray(sheet,dtype='f')
        img = vector(146+alpha*.25,140+alpha*.25,129+alpha*.25)
        img.putalpha(sheet)
        return 'beard',img,relief(alpha,.11,4),None
