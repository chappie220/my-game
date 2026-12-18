"""Register the two pinned scan surfaces in hm08 bind space (decimetres)."""
import subprocess

import numpy as np
from PIL import Image
from scipy.interpolate import RBFInterpolator
from scipy.ndimage import gaussian_filter, map_coordinates
from scipy.sparse import coo_matrix, diags, eye
from scipy.sparse.linalg import spsolve
from scipy.spatial import cKDTree


# Multi-PIE indices from ICT-FaceKit. Correspondences for InfiniteScan were
# picked on front/profile projections of Head.fbx (Assimp world coordinates).
# Each lateral point is mirrored. Preserve hm08 eye and accessory placement.
# ICT index, hm08 target, Lee source
CENTRAL = [
    (978, (0,7.12,1.414), (0,.550,.274)),
    (4857, (0,6.81,1.613), (.002,.539,.3274)),
    (1147, (0,6.68,1.49), (.001,.516,.297)),
    (0, (0,6.567,1.49), (.001,.493,.289)),
    (5533, (0,6.49,1.46), (.001,.474,.286)),
    (5518, (0,6.39,1.46), (.001,.446,.273)),
    (966, (0,6.08,1.32), (.002,.335,.223)),
]
LATERAL = [
    (3443, (.69,7.13,.65), (.151,.533,.110)),
    (3924, (.55,6.38,.91), (.127,.423,.135)),
    (4390, (.29,6.17,1.20), (.067,.372,.213)),
    (3615, (.13,7.335,1.43), (.032,.629,.266)),
    (2509, (.55,7.275,1.21), (.118,.609,.207)),
    (3742, (.184,7.101,1.344), (.032,.596,.251)),
    (3721, (.447,7.136,1.268), (.098,.596,.218)),
    (3360, (.14,6.697,1.447), (.034,.520,.277)),
    (6213, (.23,6.475,1.356), (.048,.47,.264)),
]


def register(neutral, lee):
    anchors = CENTRAL + LATERAL
    hm = np.array([a[1] for a in anchors])
    photogrammetry = np.array([a[2] for a in anchors])
    ict = neutral[[a[0] for a in anchors]]*.1
    # Ears, vault and neck constrain extrapolation beyond the facial oval.
    supports = np.array([[0,8.22,.51], [0,7.1,-.57], [0,5.54,.81],
                         [.775,6.95,.43], [.49,5.85,.36]])
    mirror = np.array([-1,1,1])

    def control(face, extra):
        return np.vstack((face,face[len(CENTRAL):]*mirror,extra,extra[-2:]*mirror))

    dest = control(hm,supports)
    def warp(points, source):
        return RBFInterpolator(source,dest,kernel='thin_plate_spline',smoothing=.004)(points)

    a = control(ict,np.array([[0,1.45,.04],[0,.39,-.91],[0,-1.29,.57],
                              [.82,.21,.02],[.52,-1.16,.02]]))
    b = control(photogrammetry,np.array([[0,.844,.05],[0,.6,-.221],[0,.23,.12],
                                        [.17,.555,.067],[.128,.29,.058]])*4)
    return warp(neutral*.1,a), warp(lee*4,b)


def dot(a,b):
    return np.sum(a*b,axis=-1)


class Surface:
    def __init__(self, xyz, faces):
        self.tri = xyz[faces]
        self.tree = cKDTree(self.tri.mean(1))

    def project(self, points):
        # Closest point on each candidate triangle, including edge regions.
        _,ids = self.tree.query(points,k=12)
        tri = self.tri[ids]
        a,b,c = np.moveaxis(tri,2,0)
        u,v,w = b-a,c-a,points[:,None]-a
        n = np.cross(u,v)
        n2 = dot(n,n)
        s,t = dot(np.cross(w,v),n)/n2,dot(np.cross(u,w),n)/n2
        weights = np.stack([1-s-t,s,t],axis=-1)
        outside = (weights<0).any(2)
        edge_start = tri[outside]
        edge = np.roll(edge_start,-1,axis=1)-edge_start
        ray = np.broadcast_to(points[:,None,None],tri.shape)[outside]-edge_start
        f = (dot(ray,edge)/dot(edge,edge)).clip(0,1)
        error = ray-f[:,:,None]*edge
        e = dot(error,error).argmin(1)
        f = f[np.arange(len(e)),e,None]
        weights[outside] = np.eye(3)[e]*(1-f)+np.eye(3)[(e+1)%3]*f
        projected = np.einsum('nki,nkij->nkj',weights,tri)
        delta = projected-points[:,None]
        best = (np.arange(len(points)),dot(delta,delta).argmin(1))
        return delta[best],ids[best],weights[best]


def ramp(x):
    t = x.clip(0,1)
    return t*t*(3-2*t)


def influence(points):
    x,y,z = points.T
    # Protect the lid returns and lip contact from the scan's closed eyes
    # and from nearest-surface switches between opposing folds.
    lid = np.exp(-((abs(x)-.312)/.184)**6-((y-7.134)/.101)**6)
    lips = np.exp(-(x/.27)**6-((y-6.485)/.075)**4)
    return ramp((y-5.42)/.75)*ramp((8.08-y)/.57)*ramp((z+.08)/.56)*(1-lid)*(1-lips)


def regularize(indices, quads, field, strength):
    # Minimize ||d - field||² + strength ||L d||² on welded hm08 edges.
    edges = np.stack((quads,np.roll(quads,1,axis=1)),axis=2).reshape(-1,2)
    a,b = edges[np.isin(edges,indices).all(1)].T
    graph = coo_matrix((np.ones(len(a)),(a,b)),shape=(quads.max()+1,)*2).tocsr()
    graph = graph[indices][:,indices]
    graph = graph.maximum(graph.T)
    identity = eye(len(indices),format='csr')
    lap = identity-diags(1/np.asarray(graph.sum(1)).ravel())@graph
    return spsolve(identity+strength*(lap.T@lap),field)


def cervical_profile(points):
    x,y,z = points.T
    u = abs(x)
    def region(cx,cy,w,h):
        return np.exp(-((u-cx)/w)**2-((y-cy)/h)**2)

    # Paired sternocleidomastoid paths diverge from the manubrium to
    # the mastoids. Fade out along the back and below the collar.
    neck = ramp((y-5.31)/.18)*ramp((6.48-y)/.33)*ramp((z-.13)/.46)*ramp((1.14-z)/.22)
    path = .091+.47*(y-5.51)
    scm = np.exp(-((u-path)/.080)**2)
    larynx = region(0,5.965,.091,.103)
    clavicle = region(.30,5.50+.28*u,.322,.058)
    notch = region(0,5.56,.114,.105)
    neck_depth = 4.45*scm+4.65*larynx+3.1*clavicle-3.2*notch-2.35*region(.29,5.71,.16,.11)
    return neck,scm,larynx,neck_depth


def bone_planes(points):
    """Anatomical targets in mm, evaluated on the registered neutral cage."""
    x,y,z = points.T
    side,u = np.sign(x),abs(x)
    def region(cx,cy,w,h):
        return np.exp(-((u-cx)/w)**2-((y-cy)/h)**2)

    face = ramp((z-.69)/.43)
    brow = region(.29,7.31-.35*(u-.28)**2,.236,.09)
    socket = region(.325,7.152,.236,.157)
    malar = region(.438,6.955+.23*(u-.4),.202,.113)
    hollow = region(.50,6.628+.42*(u-.5),.193,.216)
    jaw = region(.513,6.36+.76*(u-.51),.224,.126)*ramp((z-.27)/.40)
    chin = region(0,6.207,.219,.133)
    temple = region(.60,7.35,.134,.24)
    # Give the bridge a narrower dorsal plane and recessed side walls.
    bridge = np.exp(-((y-7.018)/.20)**4)
    dorsum = np.exp(-(u/.074)**2)*bridge
    wall = np.exp(-((u-.106)/.055)**2)*bridge
    tip = region(.041,6.801,.052,.055)
    muzzle = region(0,6.492,.208,.10)
    lip = (y-6.486)*np.exp(-((y-6.486)/.098)**2-(u/.222)**4)
    # Do not move the contact surface between the lids and eyeball.
    aperture = np.exp(-((u-.313)/.16)**6-((y-7.13)/.083)**6)
    face *= 1-aperture
    width = side*(face*(2.3*malar-4.4*hollow-1.7*temple-1.45*wall)+.55*jaw)
    vertical = face*(.95*malar-12.*lip-.9*chin)-1.8*jaw
    depth = face*(3.35*brow-2.05*socket+3.5*malar-3.95*hollow+3.6*chin
                  +2.15*dorsum-1.65*wall+1.32*tip-1.48*muzzle)

    neck,scm,larynx,neck_depth = cervical_profile(points)
    depth += neck*neck_depth
    width += neck*2.15*side*scm
    # The signed gender control sharpens the mandibular angle in one
    # direction and narrows the lower face in the other.
    taper = region(.388,6.32,.212,.166)
    masculine = np.column_stack((side*(3.85*jaw+face*2.15*taper),-1.35*jaw,
                                  face*(1.45*brow+1.12*chin-1.02*hollow)+1.8*neck*larynx))
    return np.column_stack((width,vertical,depth))/106, masculine/106


def facial_folds(points):
    """Signed fine relief (mm) and localized crease occlusion on hm08."""
    x,y,z = points.T
    u = abs(x)
    def spot(cx,cy,w,h):
        return np.exp(-((u-cx)/w)**2-((y-cy)/h)**2)
    a = (u-.314)/.154
    lid = 7.225-.043*a*a+.009*a
    upper = spot(.314,lid,.135,.012)
    lower = spot(.315,7.055+.041*a*a,.135,.018)
    eyelid = .70*spot(.314,lid-.024,.135,.023)-1.21*upper
    eyelid += .63*lower-.55*spot(.305,7.014+.041*a*a,.132,.024)
    # Follow the curvature of the alar wing from nostril to cheek.
    ala = .163-3.8*(y-6.744)**2
    alar = spot(ala,6.752,.016,.070)
    nostril = spot(.095,6.704+.11*(u-.095),.042,.015)
    nasal = 1.04*spot(.125,6.753,.036,.043)-1.52*alar-1.05*nostril
    smile = .173+.56*(6.725-y)-.65*(6.725-y)**2
    sulcus = spot(smile,6.60,.022,.128)
    cheek = .91*spot(smile+.046,6.61,.050,.142)-.82*sulcus
    philtrum = .043+.078*(y-6.57)
    groove = spot(0,6.608,.027,.071)
    bow = 6.547+.014*np.exp(-((u-.047)/.036)**2)-.88*u*u
    edge = spot(.060,bow,.10,.013)
    labial = .84*spot(philtrum,6.612,.020,.062)-.62*groove+.58*edge
    mental = spot(0,6.345+.27*u*u,.153,.034)
    relief = eyelid+nasal+cheek+labial-1.64*mental
    occlusion = .19*upper+.14*alar+.32*nostril+.058*sulcus+.06*groove+.094*mental
    front = ramp((z-1.13)/.19)
    return relief*front, occlusion*front


class ScanWrap:
    def __init__(self, cache, read_obj):
        self.folder = cache/'lee/Assets/InfiniteScan'
        self.model = cache/'ict/FaceXModel'
        # Export only the pinned FBX geometry and UVs. No engine or materials.
        mesh = cache/'lee.obj'
        subprocess.run(['assimp','export',self.folder/'Head.fbx',mesh,'-fobjnomtl'],check=True)
        lee,uv,groups = read_obj(mesh)
        q = groups['head']
        tri = q[:,[0,1,2,0,2,3]].reshape(-1,3,2)
        self.st = uv[tri[:,:,1]]
        # ICT's first 11,144 polygons are the face and head/neck.
        # The later eye, dental and socket objects include mixed primitives.
        lines = (self.model/'generic_neutral_mesh.obj').read_text().splitlines()
        self.neutral = np.array([l.split()[1:4] for l in lines if l.startswith('v ')][:11248],float)
        polygons = [l.split()[1:] for l in lines if l.startswith('f ')][:11144]
        self.faces = np.array([[int(poly[i].split('/')[0])-1 for i in (0,j,j+1)]
                               for poly in polygons for j in range(1,len(poly)-1)])
        self.ict,self.lee = register(self.neutral,lee)
        self.photo = Surface(self.lee,tri[:,:,0])
        self.head = Surface(self.ict,self.faces)

    def shape(self,name):
        with (self.model/(name+'.obj')).open() as f:
            vertices = np.array([line.split()[1:4] for line in f if line.startswith('v ')],float)
        return .1*(vertices[:11248]-self.neutral)

    def fit(self, base, body, names):
        ids = np.unique(body[:,:,0])
        ids = ids[base[ids,0,1]>5.3]
        points = base[ids,0]
        weight = influence(points)[:,None]
        di,face,bary = self.head.project(points)
        dl,_,_ = self.photo.project(points)
        def transfer(delta):
            return np.einsum('ni,nij->nj',bary,delta[self.faces[face]])

        # Mirror the measured displacement field before adding biological
        # asymmetry. Bound normal movement at the neck and thin cartilage.
        mirror = np.array([-1,1,1])
        _,other = cKDTree(points).query(points*mirror)
        def symmetric(delta):
            return .5*(delta+delta[other]*mirror)

        field = symmetric(.68*di+.32*dl)
        field /= np.sqrt(1+dot(field,field)[:,None]/.033**2)
        expression = transfer(self.shape('browInnerUp_L')+self.shape('browInnerUp_R'))
        delta = weight*regularize(ids,body[:,:,0],field+.14*expression,2.35)
        base[ids,0] += delta
        # Project existing signed controls onto the measured PCA span.
        # Keep semantic directions and the original off-face fields.
        modes = np.stack([symmetric(transfer(self.shape(f'identity{i:03}')))
                          for i in range(24)],axis=-1)
        controls = [names.index(key)+1 for key in ('gender','age','face_width','jaw','cheekbones')]
        # Remove head translation (especially the several centimetres of
        # stature in gender/age) before the spatial mask is applied. Fit
        # local anatomy only, never project a partial rigid body transform.
        target = base[ids][:,controls].transpose(0,2,1)
        def centered(field):
            mean = (field*weight[:,:,None]).sum(0)/weight.sum()
            return weight[:,:,None]*(field-mean)
        basis = centered(modes).reshape(-1,modes.shape[2])
        local = centered(target)
        # Fit the broad sculpt and creator controls together. Keep local
        # bone planes distinct from the low-frequency Light Stage component.
        planes,gender = bone_planes(base[ids,0])
        goals = np.column_stack((local.reshape(-1,len(controls)),(weight*planes).ravel()))
        coeff = np.linalg.lstsq(basis,goals,rcond=.01)[0]
        projected = basis@coeff
        fitted = projected[:,:-1].reshape(target.shape)
        likeness = projected[:,-1].reshape(-1,3)
        # Leave lip contact and the eyelid/eye interface locked. Correct
        # only the local residual, with a smooth 1.25 mm displacement limit.
        residual = .34*(fitted-local)
        residual /= np.sqrt(1+(residual**2).sum(1,keepdims=True)/.0118**2)
        base[ids[:,None],controls] += residual.transpose(0,2,1)
        base[ids,0] += symmetric(.88*planes+.48*likeness)
        base[ids,names.index('gender')+1] += symmetric(gender)
        print('Identity projection rms mm',106*np.sqrt(np.mean(likeness**2)))
        print('Wrapped vertices',len(ids),'peak mm',106*np.linalg.norm(delta,axis=1).max(),
              'PCA correction rms mm',106*np.sqrt(np.mean(residual**2,axis=(0,1))))

    def refine(self, values, coords, offset, scale, reference, gender):
        ids = np.unique(coords)
        p = values[ids,:3]/scale-offset
        ids = ids[p[:,1]>5.3]
        p = values[ids,:3]/scale-offset
        delta,_,_ = self.head.project(p)
        # Retain local changes of curvature after Catmull-Clark smoothing.
        smooth = regularize(ids,coords,delta,4.)
        detail = delta-smooth
        detail /= np.sqrt(1+dot(detail,detail)[:,None]/.006**2)
        # Correspondence comes from the undeformed subdivided reference.
        # Keep the measured asymmetry of the control cage, averaging only
        # the new detail to avoid aliasing at nearest-triangle switches.
        mirror = np.array([-1,1,1])
        ref = reference[ids]
        distance,other = cKDTree(ref).query(ref*mirror)
        paired = (distance<.0005)&(other[other]==np.arange(len(ids)))
        detail *= influence(p)[:,None]
        detail[paired] = .5*(detail[paired]+detail[other[paired]]*mirror)
        values[ids,:3] += .36*scale*detail
        # Fine folds are authored after subdivision so that the eyelid,
        # philtrum and nasal crease survive the control-cage smoothing.
        relief,_ = facial_folds(p)
        relief[paired] = .5*(relief[paired]+relief[other[paired]])
        values[ids,2] += .001*relief

        head = p[:,1]>6.
        matched = paired&head
        print('Paired head vertices',matched.sum(),'of',head.sum())
        if matched.sum()<.99*head.sum():
            raise ValueError('Insufficient mirrored hm08 correspondences')
        left,right = ids[matched],ids[other[matched]]
        for value in (-1,0,1):
            posed = values[:,:3]+value*values[:,3*gender:3*gender+3]
            error = 1000*np.linalg.norm(posed[left]-posed[right]*mirror,axis=1)
            print('Paired error mm',value,np.percentile(error,[50,95,99,100]))
            if error.max()>.4:
                raise ValueError('Head asymmetry exceeds 0.4 mm')

    def transfer_skin(self, pos, uv, q, color, height, ao):
        # Rasterize positions first. Project per texel so no projected UV
        # interpolant ever crosses an InfiniteScan chart seam.
        samples = np.zeros((*height.shape,3))
        head = q[(pos[q[:,:,0],1]>5.6).all(1)]
        for face in head[:,[0,1,2,0,2,3]].reshape(-1,3,2):
            st = (uv[face[:,1]]*[1,-1]+[0,1])*len(height)-.5
            x0,y0 = np.ceil(st.min(0)).astype(int)
            x1,y1 = np.floor(st.max(0)).astype(int)
            y,x = np.mgrid[y0:y1+1,x0:x1+1]
            m = np.column_stack([st,np.ones(3)])
            weights = np.stack([x,y,np.ones_like(x)],axis=-1)@np.linalg.inv(m)
            valid = (weights>=-1e-8).all(2)
            samples[y[valid],x[valid]] = weights[valid]@pos[face[:,0]]
        pixels = np.where(samples[:,:,1]>5.6)
        points = samples[pixels]
        coords = []
        for chunk in np.array_split(points,1+len(points)//8192):
            _,face,w = self.photo.project(chunk)
            coords.append(np.einsum('ni,nij->nj',w,self.st[face]))
        u,v = np.concatenate(coords).T
        def sample(layer):
            return map_coordinates(layer,[(1-v)*layer.shape[0]-.5,u*layer.shape[1]-.5],
                                   order=1,mode='nearest')

        # Remove broad illumination per channel in log space and retain
        # intermediate pigmentation separately from displacement.
        photo = Image.open(self.folder/'Textures/lambertian.jpg')
        contrast = []
        for channel in photo.split():
            log = np.log(1+np.asarray(channel,dtype='f'))
            low = gaussian_filter(log[::8,::8],9)
            contrast.append(sample(gaussian_filter(log,1.4))-sample(low))
        rgb = np.column_stack(contrast)
        bump = np.asarray(Image.open(self.folder/'Textures/bump-lowRes.png'),dtype='f')
        relief = sample(bump-gaussian_filter(bump,4))
        x,y,z = points.T
        eye = np.exp(-((abs(x)-.31)/.22)**4-((y-7.21)/.19)**4)
        mask = influence(points)*(1-eye)*ramp((z-.31)/.42)
        # Suppress the photographed beard and background across the jaw.
        mask *= .34+.66*ramp((y-6.36)/.34)
        mask *= ramp((.35-np.abs(rgb).max(1))/.24)
        color[pixels] *= np.exp(.45*mask[:,None]*rgb)
        height[pixels] = (1-.58*mask)*height[pixels]+.53*mask*relief
        folds,shadow = facial_folds(points)
        ao[pixels] *= 1-shadow
        # The neck cage is much coarser than the lips and eyelids.
        # Preserve tendon cross-sections between vertices in tangent space.
        neck,_,_,profile = cervical_profile(points)
        height[pixels] += 3.8*folds+4.6*neck*profile*ramp((y-5.60)/.18)
        color[pixels] *= 1-.39*shadow[:,None]
        print('Scan texels',len(points),'weighted coverage',mask.sum(),
              'relief rms',np.std(mask*relief))
