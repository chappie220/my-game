"""Offline hm08 UV-space material processing. All intensity maps are linear."""
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, maximum_filter
from scipy.spatial import cKDTree


def byte(a):
    return np.clip(np.rint(a),0,255).astype(np.uint8)


def vector(x, y, z):
    return Image.fromarray(byte(np.stack(np.broadcast_arrays(x,y,z),axis=-1)))


def relief(h, gain):
    dy, dx = np.gradient(h)
    x, y = -dx*gain, -dy*gain
    scale = 127/np.sqrt(x*x+y*y+127**2)
    return vector(128+x*scale,128+y*scale,128+127*scale)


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
    sheet = Image.new('I',(2048,2048),65535)
    draw = ImageDraw.Draw(sheet)
    for poly, alpha in zip(uv[q[:,:,1]], ao[faces].mean(1)):
        draw.polygon([(round(u*2047),round((1-v)*2047)) for u,v in poly],fill=round(65535*alpha))
    return gaussian_filter(np.asarray(sheet,dtype='f'),2.1)/65535


class Maps:
    def __init__(self, system, data):
        self.system, self.data = system, data

    @staticmethod
    def dermis(rng, grain, pore_size):
        # Three families of intersecting furrows on a warped triangular
        # lattice. The shader resolves the frequencies above atlas Nyquist.
        y,x = np.ogrid[:grain.shape[0],:grain.shape[1]]
        def warp():
            noise = rng.standard_normal(grain.shape,dtype='f')
            return 14*gaussian_filter(noise,3.7)+2*gaussian_filter(noise,1.1)
        u = (x.astype('f')+warp())/4.3
        v = (y.astype('f')+warp())/4.3
        def groove(t):
            return np.exp(-((t-np.rint(t))/.18)**2)
        cells = .9-groove(u)-.74*groove(.5*u+.866*v)-.62*groove(.5*u-.866*v)

        # Sparse follicle centres, with a raised shoulder and recessed core.
        pits = np.maximum(0,grain-1.34)
        small = gaussian_filter(pits,.43)
        large = gaussian_filter(pits,.73)
        core = small+(1.82*large-small)*pore_size
        rim = gaussian_filter(pits,1.19)
        return cells, rim-core

    def skin(self, pos, uv, q, scan):
        folder = self.system/'skins/young_caucasian_male'
        color = np.asarray(Image.open(folder/'young_lightskinned_male_diffuse.png'),dtype='f')
        blood = np.asarray(Image.open(self.data/'textures/sss.png').convert('L'),dtype='f')
        y,x = (axis.astype('f') for axis in np.ogrid[:2048,:2048])
        def spot(u,v,w,h):
            return np.exp(-(((x-u)/w)**2+((y-v)/h)**2))
        # The mouth runs along V in the rotated hm08 face chart. Follow
        # the source vermilion rather than painting a symmetric ellipse.
        red = color[:,:,0]-color[:,:,1]
        lip_area = np.exp(-((x-1862)/34)**4-((y-1059)/44)**4)
        lips = np.clip((red-57)/24,0,1)*lip_area
        contact = np.exp(-((x-1861)/12)**4-((y-1059)/36)**4)
        lips = np.maximum(lips,contact)
        nose = spot(1790,1060,31,36)
        alae = spot(1797,1037,13,12)+spot(1797,1080,12,13)
        cheeks = spot(1761,965,45,61)+spot(1764,1155,43,62)
        medial = spot(1759,1009,32,30)+spot(1759,1108,32,30)
        forehead = spot(1632,1062,75,115)
        chin = spot(1928,1059,30,50)
        eyes = spot(1710,991,30,46)+spot(1710,1130,30,46)
        sockets = spot(1733,990,13,39)+spot(1734,1130,15,39)
        ears = spot(1742,771,64,44)+spot(1742,1353,64,44)
        # Rebalance broad chroma in the source sRGB chart while keeping
        # luminance, the socket gradients and the shadow under the nose.
        luminance = color@np.array([.25,.65,.10],dtype='f')
        chroma = .92-.115*nose-.08*ears-.065*alae-.055*eyes
        color = luminance[:,:,None]+(color-luminance[:,:,None])*chroma[:,:,None]
        color += np.array([1.,-3.,-2.],dtype='f')
        color[:,:,0] += 2.8*cheeks-6*eyes-1.5*forehead-3*sockets
        color[:,:,1] -= 2.2*cheeks+2.8*sockets
        color[:,:,2] += 2*eyes-1.8*sockets+1.5*forehead
        # Warm rose mucosa with a soft, recessed contact shadow.
        # Keep the inner return of the UV chart from reflecting pink light.
        mucosa = (111+.60*(luminance-120))[:,:,None]+np.array([68,0,-7.],dtype='f')
        color += lips[:,:,None]*(mucosa-color)
        color *= 1-.16*contact[:,:,None]
        self.hairline(color)

        rng = np.random.default_rng(213)
        luma = color[:,:,1]
        fine = luma-gaussian_filter(luma,2.4)
        grain = rng.standard_normal(luma.shape,dtype='f')
        pore_size = (.85*alae+.68*nose+.79*medial+.44*forehead+.57*chin).clip(0,1)
        cells,pores = self.dermis(rng,grain,pore_size)
        pores *= (7+8*pore_size)*(1-.76*lips)
        # Broad pigmentation and capillary patches vary independently of
        # the relief, avoiding identical red and dark spots at each pore.
        tissue = rng.standard_normal(luma.shape,dtype='f')
        pigment = 14*gaussian_filter(tissue,1.95)+51*gaussian_filter(tissue,9.)
        vascular = gaussian_filter(tissue,(1.45,.52))*alae
        color += pigment[:,:,None]*np.array([.51,.92,.86],dtype='f')
        color += vascular[:,:,None]*np.array([4.,-3.,-2.],dtype='f')
        freckles = gaussian_filter((tissue>2.56).astype('f'),.73)*(cheeks+.47*nose)
        for u,v,r in [(1764,946,1.75),(1784,1136,1.24),(1651,1093,1.10),(1834,980,1.41)]:
            freckles += .49*spot(u,v,r,r*.86)
        color -= freckles[:,:,None]*np.array([54,68,63],dtype='f')

        # Creases in UV texels. The lid bows away from the orbital rim.
        side = abs(y-1059)
        lid = np.exp(-((x-1731+.008*(side-68)**2)/1.5)**2-((side-68)/30)**4)
        fold = np.exp(-((side-34-.39*(x-1800)+.003*(x-1826)**2)/2.6)**2-((x-1831)/30)**2)
        lines = np.zeros_like(luma)
        for u,v,w in [(1615,1068,83),(1628,1038,71),(1646,1073,64)]:
            path = u+.00065*(y-v)**2+np.interp(y,np.arange(0,2056,8),rng.uniform(-.7,.7,257))
            lines += np.exp(-((x-path)/1.2)**2-((y-v)/w)**4).astype('f')
        creases = gaussian_filter(grain,(.56,2.35))*lips
        valleys = 2.8*lid+2.2*fold+1.5*lines
        color += (.29*fine+.89*cells+.85*pores+14*creases-valleys)[:,:,None]
        height = .23*fine+2.85*cells+pores+15*creases+2*lips-1.5*valleys

        ao = occlusion(pos,uv,q)*(1-.19*contact)
        scan.transfer_skin(pos,uv,q,color,height,ao)

        # No unused torso or foot charts in the published dressed texture.
        used = Image.new('L',(2048,2048))
        draw = ImageDraw.Draw(used)
        for face in uv[q[:,:,1]]:
            draw.polygon([(round(u*2047),round((1-v)*2047)) for u,v in face],fill=1)
        unused = maximum_filter(np.asarray(used),size=25)==0
        height[unused] = 0
        color[unused] = [226,182,164]
        dy,dx = np.gradient(height)
        normal = np.stack((-.031*dx,-.031*dy,np.ones_like(dx)),axis=-1)
        normal = .5+.5*normal/np.linalg.norm(normal,axis=2,keepdims=True)
        # Only the contact line has a continuous film. The rest of the
        # face has a broken satin response, even across the T zone.
        rough = (.61-.063*nose-.043*forehead+.019*cheeks+.026*lips-.035*contact
                 +.023*cells-.009*pores+.004*pigment+.0018*fine).clip(.48,.68)
        mask = (.36+.009*(blood-75)+.095*cheeks+.20*eyes+.27*lips+.38*ears+.19*alae).clip(.16,.95)
        orm = np.stack((ao,rough,np.zeros_like(ao),mask),axis=-1)
        orm[unused] = [1,.61,0,.36]
        return 'skin',color/255,normal,orm

    @staticmethod
    def hairline(color):
        # Irregular, diffuse root occlusion. The separate groom carries
        # the individual shafts. Avoid baking a second comb onto the face.
        scalp = color[803:1314,1450:1730]
        y,x = np.ogrid[803:1314,1450:1730]
        lateral = abs(y-1058)
        arc = np.interp(lateral,[0,40,80,115,134,148,165,186,213],
                        [1584,1587,1597,1618,1642,1669,1692,1695,1675])
        rng = np.random.default_rng(842)
        noise = rng.standard_normal(scalp.shape[:2],dtype='f')
        tufts = gaussian_filter(noise,(3.4,7.2))*36+gaussian_filter(noise,(1.1,2.4))*10
        depth = arc-x+tufts
        pigment = np.clip((depth+23)/42,0,1)
        pigment *= pigment*(3-2*pigment)
        pigment *= np.clip((222-lateral)/38,0,1)*np.clip((x-1450)/46,0,1)
        scalp *= (1-.32*pigment)[:,:,None]

    def eyes(self):
        color = Image.open(self.system/'eyes/materials/brownlight_eye.png').convert('RGB')
        rgb = np.asarray(color,dtype='f')
        y,x = np.ogrid[:1024,:1024]
        left = (x-296)**2+(y-726)**2 < (x-723)**2+(y-304)**2
        dx,dy = x-np.where(left,296,723), y-np.where(left,726,304)
        r = np.hypot(dx,dy)/120
        a = np.arctan2(dy,dx)
        # Periodic angular fields keep the stroma continuous across atan2's seam.
        rng = np.random.default_rng(368)
        def spokes(count):
            return np.interp((a/(2*np.pi)*count)%count,np.arange(count),
                             rng.uniform(-1,1,count),period=count)
        # The portrait iris spans only ~26 pixels. Keep broad fascicles
        # through the mip chain as well as the finer macro-only filaments.
        fans = spokes(39)
        bundles = spokes(91)
        fibers = spokes(317)*np.cos(7*r+2*bundles)+.48*spokes(524)
        collar = np.exp(-((r-.51-.046*bundles-.032*fans)/.041)**2)
        limbus = np.clip((r-.845)/.107,0,1)
        iris = np.clip((1.035-r)*22,0,1)
        # Keep the source crypts, normalize photographed shading separately
        # from the linear runtime iris tint. The pupil has its own aperture.
        grey = rgb.mean(2)
        detail = grey-gaussian_filter(grey,7)
        stroma = (98+.31*grey+.63*detail)*(1+.25*fans+.16*bundles+.13*fibers+.13*collar)
        pupil = np.clip((r-.342-.021*fans)/.066,0,1)
        # Darker pigment near the pupil and the outer circumference.
        stroma *= .81+.21*np.exp(-((r-.66)/.186)**2)
        tone = 9+pupil*(stroma*(1-.52*limbus)-9)
        # Both islands have the inner canthus at negative U. Retain the
        # authored capillary branches and accentuate only their red contrast.
        corner = np.clip((-dx-145)/95,0,1)*np.exp(-(dy/78)**2)
        veins = np.maximum(0,rgb[:,:,0]-rgb[:,:,1]-4)
        rgb += .19*(np.array([232,225,218],dtype='f')-rgb)
        rgb += (.77*veins+14*corner)[:,:,None]*np.array([.54,-.58,-.42],dtype='f')
        return 'iris',Image.fromarray(byte(rgb*(1-iris[:,:,None])+(tone*iris)[:,:,None])),None,None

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
        # Interpolate guide displacements instead of repeating a wave
        # across every lock. Nearby strands travel together, then separate.
        knots = np.arange(0,w+16,16)
        def drift():
            return np.interp(x,knots,rng.normal(0,1,len(knots))).astype('f')
        flow = x+envelope*((.4+4.2*t)*drift()+11*t*(1-t)*drift()
                          +3.8*np.sin(12*t+drift())*np.sin(np.pi*t)
                          +2.1*np.sin(24*t+.7*drift())*t)
        def noise(spacing):
            grid = np.arange(-4,w+5,spacing)
            return np.interp(flow,grid,rng.uniform(-1,1,len(grid))).astype('f')
        clump, shaft = noise(6),noise(1)
        # Vary grouping along the arc so a single sheet does not read
        # as a uniform stripe from root to tip.
        bundle = noise(14)
        split = .54*shaft+.31*clump+.24*bundle*np.sin(13*t+4*clump)
        core = np.clip((envelope+.48*split-.15)*1.95,0,1)
        ends = np.clip((.83+.16*shaft+.09*clump-t)*11,0,1)
        roots = np.clip((t+.10*shaft+.055*clump)*6,0,1)
        alpha = 255*core*ends*roots
        value = (1+.61*split+.14*clump+.13*bundle)*(.76+.35*np.sqrt(t))
        return value,alpha

    @staticmethod
    def wisps(height, charts, seed):
        # Small UV charts for short scalp tufts. Several narrow, splayed
        # filaments share one bend, with their own root and tip offsets.
        rng = np.random.default_rng(seed)
        t = np.linspace(0,1,height,dtype='f')[:,None]
        x = np.arange(48,dtype='f')[None,:]
        alpha = np.zeros((height,48*charts),dtype='f')
        value = np.full_like(alpha,.73)
        for i in range(charts):
            j = slice(48*i,48*i+48)
            bow = rng.uniform(-7,7)*4*t*(1-t)
            for _ in range(rng.integers(5,12)):
                root = rng.uniform(9,39)
                guide = root+bow+t*rng.uniform(-7,7)
                start,end = rng.uniform(.02,.27),rng.uniform(.66,.99)
                width = rng.uniform(1.4,2.9)*(1-.55*t)
                thread = np.clip(.5+width-abs(x-guide),0,1)
                thread *= np.clip((t-start)*13,0,1)*np.clip((end-t)*9,0,1)
                strength = thread*rng.uniform(.67,1)
                value[:,j] += strength*rng.uniform(-.17,.22)
                alpha[:,j] = np.maximum(alpha[:,j],255*strength)
        return value,alpha

    @staticmethod
    def facial_fibres(brows):
        # Guide curves follow the four lid islands and two mirrored brow
        # islands of the fitted CC0 cards in top-left 1024px atlas space.
        rng = np.random.default_rng(712)
        mask = Image.new('L',(2048,2048))
        draw = ImageDraw.Draw(mask)
        t = np.linspace(0,1,15)
        def stroke(x,y,width,opacity):
            # Subpixel tips taper to zero along a curved centreline.
            dx,dy = np.gradient(x),np.gradient(y)
            radius = width*(1-t**1.45)/np.hypot(dx,dy)
            sides = np.column_stack([2*x,2*y])
            offset = np.column_stack([-dy*radius,dx*radius])
            poly = np.vstack([sides+offset,(sides-offset)[::-1]])
            draw.polygon([tuple(p) for p in poly],fill=round(255*opacity))

        for side in range(2):
            if brows:
                def arch(u):
                    return np.interp(u,[0,.15,.38,.56,.68,.85,1],[906,890,855,845,849,865,900])
                for u in rng.uniform(.005,.925,555):
                    # Inner hairs stand upward, arch hairs sweep outward,
                    # and the upper row angles down to meet the tail.
                    lift = np.clip(1-u*4,0,1)
                    length = min(1-u,rng.uniform(.073,.16)*(1-.69*lift))
                    x = u+length*(t-.26*lift*t*(1-t))
                    row = rng.uniform(-1,1)
                    root = row*(1-.62*lift)+.43*lift
                    tip = .59*row-rng.uniform(.13,.69)-.44*lift
                    height = np.interp(x,[0,.16,.53,.73,1],[43,62,65,49,4])
                    y = arch(x)+height*((1-t)*root+t*tip-.53*t*(1-t))
                    strength = np.interp(u,[0,.12,.55,.84,.925],[.24,.87,.94,.82,.44])
                    stroke(995-944*x if side else 27+944*x,y-291*side,
                           rng.uniform(2.4,5.2),strength*rng.uniform(.79,1))
            else:
                for lower in (False,True):
                    count = 43 if lower else 103
                    for u in (np.arange(count)+rng.random(count))/count:
                        if lower:
                            x = 390+38*side+478*u
                            y = np.interp(u,[0,.24,.57,.86,1],[602,630,645,620,565])+212*side
                            length = rng.uniform(32,72)
                            width,opacity = rng.uniform(1.6,3.1),rng.uniform(.22,.45)
                        else:
                            x = 103-4*side+490*u
                            y = np.interp(u,[0,.19,.52,.72,.86,1],[208,196,174,198,234,296])+274*side
                            length = -rng.uniform(86,153)*(.62+.61*u)
                            width,opacity = rng.uniform(4,6.5),rng.uniform(.78,.98)
                        sweep = (.81*u-.19+rng.normal(0,.105))*abs(length)
                        stroke(x+sweep*t+20*t*(t-1),y+length*t,width,opacity)
        alpha = np.asarray(mask.resize((1024,1024),Image.Resampling.LANCZOS),dtype='f')
        if brows:
            # Closely spaced, partly covered fibres accumulate optical depth.
            coverage = alpha/255
            alpha = 255*(1-(1-coverage)**1.84)
            # Subsurface hairs form a soft base beneath the sharp shafts.
            undercoat = gaussian_filter(alpha,5.5)/255
            alpha += .34*(255-alpha)*undercoat
        return alpha

    @staticmethod
    def feather(alpha, strand, rim, part):
        # Fade the inner cap itself at the measured free edges of its UV
        # charts. A narrower channel opens up the scalp at the long part.
        from scipy.ndimage import distance_transform_edt
        def distance(lines):
            sheet = Image.new('L',(1024,1024),1)
            draw = ImageDraw.Draw(sheet)
            for a,b in lines*[1024,-1024]+[0,1024]:
                draw.line([tuple(a),tuple(b)],fill=0)
            return distance_transform_edt(sheet).astype('f')
        d = distance(rim)
        # Vary the feather radius smoothly over the cap instead of
        # repeating the exact same ramp at every polygon edge.
        y,x = np.ogrid[:1024,:1024]
        rng = np.random.default_rng(364)
        def radius(v):
            return np.interp(v,np.arange(0,1045,18),rng.uniform(-1,1,59))
        width = (14 if len(part) else 16)+3*radius(x)+3*radius(y)
        feather = np.clip((d-1)/width,0,1)
        feather = np.clip(feather+1.4*feather*(1-feather)*(strand-1),0,1)
        alpha *= feather*feather*(3-2*feather)
        if not len(part):
            # Suppress baked-in fill on the front rim. Keep the individual
            # fibres, allowing the runtime reflection to follow the lights.
            strand *= 1-.23*np.exp(-(d/52)**2)
        if len(part):
            alpha *= 1-.84*np.exp(-.18*distance(part)**2)

    def hair(self, folder, name, boundary=None):
        card = name.startswith(('eyebrow','eyelash'))
        if card:
            alpha = self.facial_fibres(name.startswith('eyebrow'))
            strand = .64+.21*alpha/255
        else:
            image = Image.open(folder/(name+'_diffuse.png')).convert('RGBA')
            rgba = np.asarray(image.resize((1024,1024),Image.Resampling.LANCZOS))
            alpha = rgba[:,:,3].astype('f')
            value = rgba[:,:,0].astype('f')
            value = (value+6)/np.median(value[alpha>140]+6)
            strand = (value**.72).clip(.32,1.5)
            if boundary is not None:
                # Remove broad, stationary illumination from the two
                # photographic sheets. Keep the contrast of narrow fibres.
                illumination = gaussian_filter(strand,(9.,5.))
                strand *= (1.02/(.17+.85*illumination))**.76
            y,x = np.ogrid[:1024,:1024]
            rng = np.random.default_rng(422)
            knots = np.arange(0,1056,32)
            sweep = np.interp(y,knots,rng.uniform(-1.8,1.8,len(knots)))
            drift = np.interp(x,knots,rng.uniform(-.002,.002,len(knots)))
            flow = x+sweep+drift*y
            fibres = np.interp(flow,np.arange(1024),rng.normal(0,.20,1024)).astype('f')
            strand *= (1+fibres)*np.linspace(.78,1.12,1024,dtype='f')[:,None]
            alpha *= np.where(alpha<245,np.clip(1+fibres*.85,.43,1),1)
        if name=='long01':
            # Let the curved guides define clumps. Retain only narrow
            # fibres and muted broad contrast on the straight inner sheet.
            cap = strand[:,:633]
            # Resample clumps along curved guides, tapering lateral motion
            # to zero at the cap chart boundary and at the central part.
            from scipy.ndimage import map_coordinates
            flow = 6*np.sin(.016*y+.023*x[:,:633])+3*np.sin(.032*y-.047*x[:,:633])
            path = x[:,:633]+flow*np.sin(np.pi*x[:,:633]/632)*np.minimum(1,y/320)
            cap[:] = map_coordinates(cap,np.broadcast_arrays(y,path),order=1)
            cap[:] = (.35+.56*cap+.26*(cap-gaussian_filter(cap,(1.,5.))))*(.84+.16*np.minimum(1,y/190))
            strand[:128,640:],alpha[:128,640:] = self.wisps(128,8,601)
            strand[128:,640:],alpha[128:,640:] = self.locks((896,384),4,334)
        if name=='short01':
            strand[:819] = np.asarray(Image.fromarray(strand).resize((1024,819)))
            alpha[:819] = np.asarray(Image.fromarray(alpha).resize((1024,819)))
            strand[819:,:1008],alpha[819:,:1008] = self.wisps(205,21,92)
            # The first eight islands carry denser clumps at the crown.
            t = np.linspace(0,1,205)[:,None]
            cross = np.linspace(-1,1,48)[None,:]
            envelope = np.clip((1-abs(cross))*4,0,1)*np.clip((1-t)*3,0,1)
            core = alpha[819:,:384]
            core += (255-core)*np.tile(envelope,(1,8))*.74
            alpha[819:,1008:] = 0
        if boundary is not None:
            self.feather(alpha,strand,*boundary)
        strand = np.clip(strand,.18,1.5)
        # Keep edge pigment under the alpha transition for linear filtering.
        empty = maximum_filter(alpha,size=7)==0
        strand[empty] = .82
        image = Image.fromarray(byte(169*strand)).convert('RGBA')
        image.putalpha(Image.fromarray(byte(alpha)))
        gain = 14 if card else 64 if boundary is not None else 43
        return name,image,relief(strand+alpha/640,gain),None

    def fabric(self, name, uv, q):
        folder = self.system/'clothes'/name
        def read(part):
            return np.asarray(Image.open(folder/(name+'_'+part+'.png')).convert('RGB').resize((1024,1024)),dtype='f')
        color = read('diffuse')
        gray = color.mean(2)
        y,x = np.ogrid[:1024,:1024]
        # Leave a gutter around the UV islands for trilinear filtering.
        chart = Image.new('L',(1024,1024))
        draw = ImageDraw.Draw(chart)
        for poly in uv[q[:,:,1]]:
            draw.polygon([(round(u*1023),round((1-v)*1023)) for u,v in poly],fill=1)
        unused = maximum_filter(np.asarray(chart),size=21)==0
        if name.startswith('shoes'):
            # Separate moulded rubber, light leather and perforated textile.
            sole = y < 258+.06*(512-x)
            leather = np.clip((gray-67)/60,0,1)
            grain = np.random.default_rng(71).standard_normal((1024,1024),dtype='f')
            knit = np.cos(np.pi*x/2+.75*np.sin(2*y))*np.sin(1.7*y)
            h = np.where(sole,gray*.036,(1-leather)*knit+.84*gaussian_filter(grain,.68))
            color += ((gray-108)*.075+5*h+sole*(gray*.43-8))[:,:,None]
            normal = np.array(relief(h,12))
            ao = 251-np.maximum(0,gaussian_filter(gray,4)-gray)*.72
            rough = np.where(sole,188,191-61*leather)+3*h
        else:
            # Jersey columns loop back on themselves. Keep yarn-scale relief
            # subtle, allowing the broad suspended folds to dominate.
            shirt = y<435
            jersey = np.cos(1.96*x+1.18*np.sin(2.53*y))+.4*np.cos(2.53*y)
            denim = np.cos(2.04*x+1.27*y)+.54*np.sin(2.2*x)
            weave = np.where(shirt,jersey,denim)
            gray[93:213,168:345] = 205
            gray[69:202,451:722] = 205
            chest = x-np.where(x<370,183,550)
            fold = np.abs(chest)-125+.21*(y-109)+6*np.sin(.038*y+.037*chest)
            drape = np.exp(-((y-223)/107)**2)*(np.exp(-((fold+8)/9)**2)-1.4*np.exp(-(fold/6)**2))
            cotton = 205+(gray-205)*1.28+9*drape
            # Compress broad bleached areas while keeping the seam contrast
            # and wear at the knees. Follow both back pockets and the hems.
            faded = gaussian_filter(gray,7)
            jeans = 143+.46*(faded-94)+1.28*(gray-faded)
            seam = np.clip((gray-faded-6)/21,0,1)*((y<600)|(y>968))
            stitch = seam*np.maximum(0,np.cos(1.34*(x+.85*y)))
            gray = np.where(shirt,cotton,jeans+17*stitch)
            # Front and rear neck charts have different curvatures. Distances
            # are in atlas texels from the inner fold of the rolled binding.
            front = np.hypot((x-183)*1.105,y-20)-52
            back = y-64+.0074*(x-552)**2
            d = np.where(x<370,front,np.where(abs(x-552)<44,back,100))
            band = np.clip((14-d)/2,0,1)*np.clip((d+4)/3,0,1)
            rib = np.cos(np.where(x<370,113*np.arctan2(y-20,x-183),2.1*x))*band
            welt = np.exp(-((d-14)/1.42)**2)
            gray += np.where(shirt,2.3,7)*weave+8*rib-24*band-28*welt
            color = np.repeat(gray[:,:,None],3,axis=2)
            normal = read('normal')
            relief_map = relief(weave+2*rib+5*band-4*welt+3*drape+2*stitch,6)
            normal += np.asarray(relief_map,dtype='f')-[128,128,255]
            normal = byte(normal)
            ao = read('ao')[:,:,0]-35*welt-21*np.where(shirt,0,gaussian_filter(seam,1.8))
            rough = np.where(shirt,213,197)+4*weave
        color[unused] = 127
        normal[unused] = [128,128,255]
        ao[unused],rough[unused] = 255,196
        return name,Image.fromarray(byte(color)),Image.fromarray(normal),vector(ao,rough,0)

    def facial_hair(self):
        rng = np.random.default_rng(68)
        alpha = np.zeros((1024,1024),dtype='f')
        t = np.linspace(0,1,64,dtype='f')[:,None]
        x = np.arange(32,dtype='f')[None,:]
        for row in range(16):
            for col in range(32):
                patch = alpha[row*64:(row+1)*64,col*32:(col+1)*32]
                count = rng.integers(3,6)
                for i in range(count):
                    root = 4+24*(i+rng.uniform(.12,.88))/count
                    bow = rng.uniform(-2.2,2.2)*4*t*(1-t)
                    guide = root+bow+rng.uniform(-3.8,3.8)*t
                    start,end = rng.uniform(.02,.15),rng.uniform(.65,.98)
                    width = rng.uniform(1.26,1.8)*(1-.8*t**1.7)
                    strand = np.clip(.5+width-abs(x-guide),0,1)
                    strand *= np.clip((t-start)*32,0,1)*np.clip((end-t)*13,0,1)
                    np.maximum(patch,rng.uniform(211,255)*strand,out=patch)
        pigment = np.tile(107+58*t,(16,1024))
        img = vector(pigment,pigment*.95,pigment*.89)
        img.putalpha(Image.fromarray(byte(alpha)))
        return 'beard',img,relief(alpha,.14),None
