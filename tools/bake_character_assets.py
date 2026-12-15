"""Rebuild the dressed OMG avatar from pinned MakeHuman CC0 sources."""
import argparse
import gzip
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import tarfile
import urllib.request
import zipfile

import numpy as np
from scipy.spatial import cKDTree

from character_maps import Maps

ROOT = Path(__file__).resolve().parents[1]
SOURCES = {
    'mpfb': ('https://codeload.github.com/makehumancommunity/mpfb2/tar.gz/232321450cb8f1090efb30dd70465c6749dc94d6',
             'cfe41d173f9d9f7ae8b7fa84d12b82e71ea15d10068ab848e70b29f442405b81'),
    'mh': ('https://codeload.github.com/makehumancommunity/makehuman/tar.gz/a8bc2d54ff0ac92e78ff71431b1023eda42bf482',
           'f3b7c08a02a0780db1ca06e1a39e32aa375b469371f89c6d735c84e07ba4c33c'),
    'system': ('https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip',
               'b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107'),
}
HAIR = ['short01', 'short04', 'bob01', 'long01', 'ponytail01', 'short02']
SUIT, SHOES = 'male_casualsuit06', 'shoes05'
BROW, LASH = 'eyebrow012', 'eyelashes02'


def prepare(cache):
    cache.mkdir(exist_ok=True, parents=True)
    for name, (url, expected) in SOURCES.items():
        archive = cache / (name + ('.zip' if name == 'system' else '.tar.gz'))
        if not archive.exists():
            urllib.request.urlretrieve(url, archive)
        with archive.open('rb') as f:
            if hashlib.file_digest(f, 'sha256').hexdigest() != expected:
                raise ValueError(f'Unexpected {archive} digest')
        dest = cache / name
        if name == 'system':
            with zipfile.ZipFile(archive) as z:
                z.extractall(dest)
        else:
            with tarfile.open(archive) as t:
                for entry in t:
                    if entry.isfile() and ('/data/' in entry.name or '/LICENSE' in entry.name):
                        entry.name = entry.name.split('/', 1)[1]
                        t.extract(entry, dest, filter='data')
            if 'CC0 1.0' not in (dest / 'LICENSE.md').read_text():
                raise ValueError(f'Unexpected {name} license')
    manifest = json.loads((cache / 'system/packs/makehuman_system_assets.json').read_text())
    for name in [*HAIR, SUIT, SHOES, BROW, LASH, 'young_caucasian_male', 'brownlight']:
        if manifest[name]['license'] != 'CC0':
            raise ValueError(f'Unexpected {name} license')


def obj(path):
    xyz, uv, groups = [], [], {}
    faces = groups.setdefault('', [])
    for line in path.read_text().splitlines():
        if line.startswith('v '):
            xyz.append(line.split()[1:4])
        elif line.startswith('vt '):
            uv.append(line.split()[1:3])
        elif line.startswith('g '):
            faces = groups.setdefault(line.split()[1], [])
        elif line.startswith('f '):
            faces.append([tuple(int(n)-1 for n in pair.split('/')[:2]) for pair in line.split()[1:]])
    return np.array(xyz, float), np.array(uv, float), {k: np.array(v) for k, v in groups.items() if v}


def anatomy(data, xyz):
    def target(path):
        with gzip.open(data / 'targets' / (path+'.target.gz')) as f:
            rows = np.fromstring(f.read().decode(), sep=' ').reshape(-1, 4)
        d = np.zeros_like(xyz)
        d[rows[:, 0].astype(int)] = rows[:, 1:]
        return d

    def macro(sex, age='young', muscle='average', weight='average'):
        path = 'macrodetails/'
        return (target(f'{path}universal-{sex}-{age}-{muscle}muscle-{weight}weight')
                + .68*target(f'{path}caucasian-{sex}-{age}') + .32*target(f'{path}asian-{sex}-{age}'))

    male, female = macro('male'), macro('female')
    mid = (male+female)/2
    d = {'gender': (male-female)/2,
         'age': .76*((macro('male', 'old')+macro('female', 'old'))/2-mid),
         'height': .24*target('macrodetails/height/male-young-averagemuscle-averageweight-maxheight'),
         'build': .50*(macro('male', muscle='max', weight='max')-male),
         'shoulders': .52*target('torso/measure-shoulder-dist-incr') +
                      .17*target('macrodetails/proportions/male-young-averagemuscle-averageweight-idealproportions'),
         'face_width': .55*target('head/head-scale-horiz-incr'),
         'jaw': .55*target('chin/chin-width-incr')+.22*target('head/head-square'),
         'chin': .55*target('chin/chin-prominent-incr'),
         'brow_ridge': .5*target('eyebrows/eyebrows-trans-forward'),
         'eyebrows': .60*target('eyebrows/eyebrows-trans-up'),
         'nose_bridge': .55*target('nose/nose-greek-incr'),
         'nose_width': .6*target('nose/nose-scale-horiz-incr'),
         'lip_fullness': .52*(target('mouth/mouth-upperlip-volume-incr')+target('mouth/mouth-lowerlip-volume-incr')),
         'mouth_width': .56*target('mouth/mouth-scale-horiz-incr')}
    for key, path, gain in [('eye_spacing', 'eyes/{}-eye-trans-out', .55),
                            ('eye_shape', 'eyes/{}-eye-scale-incr', .40),
                            ('cheekbones', 'cheek/{}-cheek-bones-incr', .55)]:
        d[key] = gain*(target(path.format('l'))+target(path.format('r')))
    return list(d), np.stack([xyz+mid, *d.values()], axis=1)


def fit(folder, name, base):
    # The MHCLO binding uses a triangle and a local offset scaled by three
    # pairs of reference landmarks. Propagate that affine map to every delta.
    text = (folder / (name+'.mhclo')).read_text()
    if 'CC0' not in text or 'hm08' not in text:
        raise ValueError(name)
    original, uv, parts = obj(folder / (name+'.obj'))
    rows = [line.split() for line in text.split('verts 0')[1].split('delete_verts')[0].splitlines()
            if line.strip() and line.strip()[0].isdigit()]
    if len(rows) != len(original):
        raise ValueError(f'{name}: binding count {len(rows)} vs {len(original)}')
    rows = np.array([r if len(r)==9 else [r[0]]*3+[1,0,0,0,0,0] for r in rows], float)
    pos = np.einsum('ij,ijkl->ikl', rows[:, 3:6], base[rows[:, :3].astype(int)])
    for axis, letter in enumerate('xyz'):
        a, b, size = re.search(rf'{letter}_scale (\d+) (\d+) ([.\d]+)', text).groups()
        delta = base[int(a), :, axis]-base[int(b), :, axis]
        pos[:, :, axis] += rows[:, 6+axis, None]*delta*np.sign(delta[0])/float(size)
    deleted = []
    if 'delete_verts' in text:
        for a, b in re.findall(r'(\d+)(?:\s*-\s*(\d+))?', text.split('delete_verts')[1]):
            deleted.extend(range(int(a), int(b or a)+1))
    return pos, uv, np.concatenate(list(parts.values())), deleted


def rig(data, base):
    names = ['pelvis', 'neck', 'head'] + [s+'-'+j for s in 'lr' for j in ('shoulder','elbow','upper-leg','knee','ankle')]
    rig_dir = data/'rigs/standard'
    bones = json.loads((rig_dir/'rig.game_engine.json').read_text())
    weights = json.loads((rig_dir/'weights.game_engine.json').read_text())['weights']
    # Keep the original body channels first. Resolve each distal pivot from
    # the artist's rig rather than inferring it from a mesh bounding box.
    channels = dict.fromkeys(['Root','pelvis','spine_01','spine_02','spine_03'],0)
    channels.update(neck_01=1,head=2)
    for side in 'lr':
        start = 3 + 5*(side=='r')
        channels[f'clavicle_{side}'] = 0
        for k, name in enumerate(('upperarm','lowerarm','thigh','calf','foot')):
            channels[f'{name}_{side}'] = start+k
        channels[f'ball_{side}'] = start+4
        fingers = [f'{finger}_{segment:02}' for finger in ('thumb','index','middle','ring','pinky')
                   for segment in range(1,4)]
        for name in ['hand', *fingers]:
            bone = f'{name}_{side}'
            channels[bone] = len(names)
            names.append(bones[bone]['head']['cube_name'].removeprefix('joint-'))
    if weights.keys() != channels.keys():
        raise ValueError('Unexpected hm08 rig channels')
    w = np.zeros((len(base), len(names)))
    for bone, rows in weights.items():
        for index, weight in rows:
            w[index, channels[bone]] += weight
    return names, w


def subdivide(values, quads, smooth):
    # Catmull-Clark on indexed geometry, separate bilinear face-varying UVs.
    n = len(values)
    e = np.stack((quads, np.roll(quads, -1, axis=1)), axis=2).reshape(-1, 2)
    edges, ids, counts = np.unique(np.sort(e,axis=1), axis=0, return_inverse=True, return_counts=True)
    ids = ids.reshape(-1)
    centers = values[quads].mean(1)
    points = values[edges].mean(1)
    if smooth:
        def total(keys, a):
            result = np.zeros_like(values)
            np.add.at(result, keys, a)
            return result
        v = e[:,0]
        degree = np.maximum(1, np.bincount(v, minlength=n))[:,None]
        avg = total(v, centers.repeat(4,0)+2*points[ids])/degree
        updated = ((degree-3)*values+avg)/degree
        boundary = edges[counts==1]
        b = boundary.flatten()
        updated[b] = .75*values[b]+.125*total(b,values[boundary[:,::-1].flatten()])[b]
        values = updated
        incident = np.zeros_like(points)
        np.add.at(incident, ids, centers.repeat(4,0))
        points[counts==2] = (.5*points+.25*incident)[counts==2]
    mid = n+ids.reshape(-1,4)
    faces = np.stack((quads,mid,np.full_like(quads, n+len(edges))+np.arange(len(quads))[:,None],
                      np.roll(mid,1,axis=1)), axis=2)
    return np.concatenate([values,points,centers]), faces.reshape(-1,4)


def frames(xyz, st, triangles, weld):
    a,b,c = xyz[triangles].astype(float).transpose(1,0,2)
    u,v,w = st[triangles].transpose(1,0,2)
    e,f = b-a,c-a
    du,dv = v-u,w-u
    det = du[:,0]*dv[:,1]-du[:,1]*dv[:,0]
    scale = np.divide(1.,det,out=np.zeros_like(det),where=abs(det)>1.e-12)[:,None]
    t = (e*dv[:,1,None]-f*du[:,1,None])*scale
    bit = (f*du[:,0,None]-e*dv[:,0,None])*scale
    def accumulate(indices, vec):
        acc = np.zeros((indices.max()+1,3))
        for col in triangles.T:
            np.add.at(acc,indices[col],vec)
        return acc[indices]
    def unit(vec):
        return vec/np.linalg.norm(vec,axis=1)[:,None]
    ids = np.arange(len(xyz))
    n = unit(accumulate(weld,np.cross(e,f)))
    t = accumulate(ids,t)
    t -= n*np.sum(n*t,axis=1)[:,None]
    flat = np.linalg.norm(t,axis=1)<1.e-8
    t[flat] = np.cross(n[flat],np.eye(3)[np.argmin(abs(n[flat]),axis=1)])
    t = unit(t)
    sign = np.sum(np.cross(n,t)*accumulate(ids,bit),axis=1)
    return n,np.column_stack([t,np.where(sign<0,-1,1)])


class Glb:
    def __init__(self, names, joints, offsets):
        self.bin = bytearray()
        self.names = names
        self.joint_count = len(joints)
        self.textures = {}
        self.doc = dict(asset=dict(version='2.0', generator='OMG hm08 bake'), scene=0,
                        scenes=[dict(nodes=[])], nodes=[], meshes=[], materials=[],
                        textures=[], images=[], accessors=[], bufferViews=[])
        bind = np.tile(np.eye(4), (len(joints),1,1))
        bind[:,3,:3] = -offsets[:,0]
        for name, p in zip(joints, offsets[:,0]):
            self.add('nodes', dict(name=name, translation=p.tolist()))
        self.node(dict(name='Skeleton', children=list(range(len(joints)))))
        self.doc['skins'] = [dict(joints=list(range(len(joints))), skeleton=len(joints),
                                  inverseBindMatrices=self.access(bind.reshape(-1,16), '<f4'),
                                  extras=dict(jointMorphs={name: d.tolist()
                                              for name, d in zip(names, offsets.transpose(1,0,2)[1:])}))]

    def add(self, key, obj):
        self.doc[key].append(obj)
        return len(self.doc[key])-1

    def node(self, obj):
        self.doc['scenes'][0]['nodes'].append(self.add('nodes',obj))

    def block(self, data):
        offset = len(self.bin)
        self.bin.extend(data)
        self.bin.extend(bytes(-len(self.bin)%4))
        return self.add('bufferViews', dict(buffer=0, byteOffset=offset, byteLength=len(data)))

    def access(self, data, dtype, *, bounds=False, sparse=False, **props):
        data = data.astype(dtype)
        n = len(data)
        width = data.size//n
        if bounds:
            props.update(min=data.min(0).tolist(), max=data.max(0).tolist())
        if sparse:
            used = np.flatnonzero(data.any(1))
            if len(used) < n*.82:
                if len(used):
                    itype = '<u2' if n<=65535 else '<u4'
                    props['sparse'] = dict(count=len(used), indices=dict(
                        bufferView=self.block(used.astype(itype).tobytes()),
                        componentType=5123 if itype=='<u2' else 5125),
                        values=dict(bufferView=self.block(data[used].tobytes())))
            else:
                props.update(bufferView=self.block(data.tobytes()))
        else:
            props.update(bufferView=self.block(data.tobytes()))
        return self.add('accessors',dict(count=n,type={1:'SCALAR',2:'VEC2',3:'VEC3',4:'VEC4',16:'MAT4'}[width],
                        componentType={'<f4':5126,'<u4':5125,'<u2':5123,'u1':5121}[dtype], **props))

    def texture(self, key, image):
        if key not in self.textures:
            out = io.BytesIO()
            image.save(out, format='PNG', compress_level=7)
            i = self.add('images',dict(name=key, mimeType='image/png', bufferView=self.block(out.getvalue())))
            self.textures[key] = dict(index=self.add('textures',dict(source=i)))
        return self.textures[key]

    def mesh(self, group, tag, values, uv, q, maps, cutoff=0., smooth=False, colors=None):
        coords, tex = q[:,:,0], q[:,:,1]
        if smooth:
            values, coords = subdivide(values, coords, True)
            uv, tex = subdivide(uv, tex, False)
        pairs, ids = np.unique(np.stack((coords,tex),axis=2).reshape(-1,2),axis=0,return_inverse=True)
        triangles = ids.reshape(-1,4)[:, [0,1,2,0,2,3]].reshape(-1,3)
        xyz = values[pairs[:,0],:3].astype('<f4')
        a,b,c = xyz[triangles].transpose(1,0,2)
        if not np.all(np.linalg.norm(np.cross(b-a,c-a),axis=1)>0):
            raise ValueError(f'{group}: collapsed triangle')
        data = values[pairs[:,0]]
        influence = data[:,-self.joint_count:]
        joints = np.argsort(-influence,axis=1,kind='stable')[:,:4]
        weights = np.take_along_axis(influence, joints,axis=1)
        if not np.all(weights[:,0]>0) or not np.all(weights>=0):
            raise ValueError(f'{group}: invalid skin weights')
        weights = np.rint(weights/weights.sum(1)[:,None]*255)
        weights[:,0] += 255-weights.sum(1)
        joints[weights==0] = 0
        st = uv[pairs[:,1]].copy()
        st[:,1] = 1-st[:,1]
        attrs = dict(POSITION=self.access(xyz,'<f4',bounds=True), TEXCOORD_0=self.access(st,'<f4'),
                     JOINTS_0=self.access(joints,'u1'), WEIGHTS_0=self.access(weights,'u1',normalized=True))
        if colors is not None:
            rgba = np.column_stack([colors[pairs[:,0]],np.ones(len(data))])
            attrs['COLOR_0'] = self.access(np.rint(255*rgba),'u1',normalized=True)
        normals, tangents = frames(xyz,st,triangles,pairs[:,0])
        attrs['NORMAL'] = self.access(normals,'<f4')
        if maps[2] is not None:
            attrs['TANGENT'] = self.access(tangents,'<f4')
        targets, names = [], []
        for name, delta in zip(self.names, data[:,3:-self.joint_count].reshape(len(data),-1,3).transpose(1,0,2)):
            if np.max(abs(delta)) > 1.e-6:
                targets.append(dict(POSITION=self.access(delta,'<f4',bounds=True,sparse=True)))
                names.append(name)
        key, color, normal, orm = maps
        pbr = dict(metallicFactor=0., roughnessFactor={5:.03,6:.49}.get(tag,1.),
                   baseColorTexture=self.texture(key,color))
        mat = dict(name=group, extras=dict(surfaceTag=tag, group=group), pbrMetallicRoughness=pbr)
        if normal is not None:
            mat['normalTexture'] = self.texture(key+'.normal',normal)
        if orm is not None:
            pbr['metallicRoughnessTexture'] = mat['occlusionTexture'] = self.texture(key+'.orm',orm)
        if cutoff:
            mat.update(alphaMode='MASK', alphaCutoff=cutoff, doubleSided=True)
        prim = dict(attributes=attrs, indices=self.access(triangles.flatten(),'<u2' if len(data)<=65535 else '<u4'),
                    material=self.add('materials',mat), targets=targets)
        for index in [*attrs.values(), prim['indices'], *(t['POSITION'] for t in targets)]:
            view = self.doc['accessors'][index].get('bufferView')
            if view is not None:
                self.doc['bufferViews'][view]['target'] = 34963 if index==prim['indices'] else 34962
        mesh = dict(name=group, primitives=[prim], extras=dict(targetNames=names))
        self.node(dict(mesh=self.add('meshes',mesh), skin=0, name=group))
        print(group, len(data), 'vertices', len(triangles), 'triangles', len(self.bin), 'bytes cumulative', flush=True)

    def write(self, path):
        self.doc['buffers'] = [dict(byteLength=len(self.bin))]
        text = json.dumps(self.doc, separators=(',',':'), allow_nan=False).encode()
        text += b' '*(-len(text)%4)
        path.parent.mkdir(exist_ok=True,parents=True)
        tmp = path.with_suffix('.glb.tmp')
        with tmp.open('wb') as f:
            f.write(struct.pack('<4sIII4s', b'glTF',2,28+len(text)+len(self.bin),len(text),b'JSON'))
            f.write(text)
            f.write(struct.pack('<I4s',len(self.bin),b'BIN\0'))
            f.write(self.bin)
        tmp.replace(path)
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        (path.parent/'SHA256SUMS').write_text(f'{digest}  {path.name}\n')
        print(len(self.doc['images']), 'textures,', path.stat().st_size, 'bytes', digest)


def beard(glb, skin, body, maps, offset, scale):
    # Grow short, overlapping strips from the jaw and upper lip. Each root
    # carries all of its source vertex's anatomical deltas and skin weights.
    faces = body[:,:,0]
    p = skin[:,:3]
    a,b,c,d = p[faces].transpose(1,0,2)
    n = np.zeros_like(p)
    for col in faces.T:
        np.add.at(n,col,np.cross(c-a,d-b))
    x,y,z = p.T
    y = y/scale-offset[1]
    x = abs(x)/scale
    stache = (abs(y-6.625+.28*x)<.042)&(x<.23)&(x>.016)&(z>.116)
    jaw = (y<6.32+.8*x)&(y>6.01)&(z>.034)&(x<.65)&((y<6.33)|(x>.249))
    ids = np.flatnonzero((stache|jaw)&(n[:,2]>0))
    normal = n[ids]/np.linalg.norm(n[ids],axis=1)[:,None]
    side = np.cross([0,1,0],normal)
    side /= np.linalg.norm(side,axis=1)[:,None]
    roots = skin[ids]
    uv = np.array([[0,1],[0,0],[1,0],[1,1]],float)
    q = np.stack([np.arange(len(ids)*4).reshape(-1,4), np.tile(np.arange(4),(len(ids),1))],axis=2)
    sheet = maps.facial_hair()
    for i,length in enumerate((.002,.009,.029),1):
        cards = np.repeat(roots[:,None],4,axis=1)
        tips = np.where(stache[ids],min(.004,length),length)[:,None]
        for k, (u,v) in enumerate(uv):
            cards[:,k,:3] += (u-.5)*.008*side+.00085*normal
            cards[:,k,:3] += (1-v)*tips*(normal*.52+[0,-.78,0])
        glb.mesh(f'beard{i}',6,cards.reshape(-1,skin.shape[1]),uv,q,sheet,.56-i*.09)


def ribbon_rows(faces, xyz):
    """Walk a single-quad-wide strip from its low end, preserving winding."""
    links = {}
    for i, quad in enumerate(faces):
        for j in range(4):
            links[(quad[j],quad[(j+1)%4])] = (i,j)
    ends = []
    for (a,b), (i,j) in links.items():
        q = faces[i]
        if (b,a) not in links and (q[(j+3)%4],q[(j+2)%4]) in links:
            # Long edges have an unpaired opposite. Only the two ends face an internal edge.
            ends.append((i,j))
    if len(ends)!=2:
        raise ValueError('Expected two long01 ribbon ends')
    i,j = min(ends,key=lambda e: xyz[faces[e[0]],1].mean())
    rows = []
    for _ in range(len(faces)):
        a,b,c,d = np.roll(faces[i],-j)
        rows.append([a,b])
        if (d,c) not in links:
            rows.append([d,c])
            break
        i,j = links[(d,c)]
    if len(rows)!=len(faces)+1:
        raise ValueError('Incomplete long01 ribbon')
    return np.array(rows)


def groom(name, pos, uv, q):
    """Separate the fitted cap from the outer strands of the two hero grooms."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    a = q[:,:,0]
    links = coo_matrix((np.ones(a.size),(a.ravel(),np.roll(a,1,axis=1).ravel())),
                       shape=(len(pos),len(pos)))
    count, component = connected_components(links,directed=False)
    cap = np.argmax(np.bincount(component))
    inner = component[a[:,0]]==cap
    cap_faces = a[inner]
    # Outer edge of the crown. Give scalp roots a denser, darker underlayer.
    edges = np.stack((cap_faces,np.roll(cap_faces,-1,axis=1)),axis=-1).reshape(-1,2)
    _, ids, uses = np.unique(np.sort(edges,axis=1),axis=0,return_index=True,return_counts=True)
    edge = ids[uses==1]
    rim = edges[edge]
    color = np.ones((len(pos),3))
    roots = np.unique(rim)
    roots = roots[(pos[roots,0,1]>7.0)&(pos[roots,0,2]>.62)]
    dist,_ = cKDTree(pos[roots,0]).query(pos[:,0])
    color *= (1-.42*np.exp(-(dist/.112)**2))[:,None]
    if name=='short01':
        # Split a fringe of overlapping, tapered cards off the fitted front
        # rim. Both ends inherit the original barycentric morph displacement.
        uv[:,1] = .2+.8*uv[:,1]
        patches = []
        for k in edge:
            quad = np.roll(cap_faces[k//4],-(k%4))
            if not np.isin(quad[:2],roots).all() or np.min(pos[quad[:2],0,1])<7.54:
                continue
            strip = pos[quad].copy()
            across = strip[[1,0,3,2]]-strip
            strip -= across*.14
            inward = strip[[3,2]]-strip[:2]
            n = np.cross(strip[1,0]-strip[0,0],inward[:,0].mean(0))
            n /= np.linalg.norm(n)
            direction = inward[:,0]/np.linalg.norm(inward[:,0],axis=1)[:,None]
            # Keep the narrow transition close to the crown surface. The
            # inner edge disappears into the cap instead of forming a ledge.
            strip[2:,0] = strip[:2,0][::-1]+direction[::-1]*.051+n*.003
            strip[:2,0] += .003*n-.018*direction
            patches.append(strip)
        extra = np.concatenate(patches)
        ids = np.arange(len(extra)).reshape(-1,4)
        new = np.stack((len(pos)+ids,len(uv)+ids),axis=2)
        patch_uv = np.tile([[.05,.012],[.95,.012],[.95,.185],[.05,.185]],(len(patches),1))
        patch_uv[:,0] = (patch_uv[:,0]+(np.arange(len(patches))%16).repeat(4))/16
        return (np.concatenate([pos,extra]),np.concatenate([uv,patch_uv]),np.concatenate([q,new]),
                np.concatenate([color,np.full((len(extra),3),.72)]))

    # The original long01 overlays all share a tiny UV area. Follow their
    # actual topology, giving each layer a full-length tapered strand chart.
    pieces, charts, colors, faces = [pos], [uv], [color], [q[inner]]
    start, tex = len(pos),len(uv)
    for i in range(count):
        if i==cap:
            continue
        rows = ribbon_rows(a[component[a[:,0]]==i],pos[:,0])
        guide = pos[rows]
        # A convex corner cut rounds the polygonal locks over the crown.
        # Use the same linear combination on the bind shape and every delta.
        mid = .5*(guide[1:]+guide[:-1])
        curved = np.empty((len(guide)+len(mid),*guide.shape[1:]))
        curved[::2],curved[1::2] = guide,mid
        curved[2:-1:2] = .25*mid[1:]+.5*guide[1:-1]+.25*mid[:-1]
        guide = curved
        t = np.linspace(0,1,len(guide))
        # The wide strips go across the part. The shorter side locks end at it.
        root = 1-abs(2*t-1) if len(rows)>40 else t
        axis = guide[:,1,0]-guide[:,0,0]
        normal = np.cross(axis,np.gradient(guide[:,:,0].mean(1),axis=0))
        normal /= np.linalg.norm(normal,axis=1)[:,None]
        for layer in range(2):
            # Keep slight overlap at the centre and vary the separation along
            # the guide. Moving a complete row keeps both edges continuous.
            u = np.array([-.105,.615]) if layer==0 else np.array([.385,1.105])
            strand = guide[:,0:1]+u[None,:,None,None]*(guide[:,1:2]-guide[:,0:1])
            phase = i*2.4+layer*3.1
            shift = (.006+.005*layer+.005*np.sin(t*27+phase))*(1-.75*root**8)
            strand[:,:,0] += (shift[:,None]*normal+.06*np.sin(phase+16*t[:,None])*axis)[:,None]
            pieces.append(strand.reshape(-1,*pos.shape[1:]))
            colors.append(np.repeat((1-.26*root**8)[:,None],2,axis=0)*np.ones(3))
            chart = (i+layer*2)%4
            s = (.625+(.04+chart+np.array([0,.92]))*.09375)
            charts.append(np.column_stack([np.tile(s,len(t)),(.02+.96*root).repeat(2)]))
            corners = 2*np.arange(len(guide)-1)[:,None]+[0,1,3,2]
            faces.append(np.stack([start+corners,tex+corners],axis=2))
            start += 2*len(guide)
            tex += 2*len(guide)
    return tuple(map(np.concatenate,(pieces,charts,faces,colors)))


def bake(cache, output):
    data = cache/'mpfb/src/mpfb/data'
    system = cache/'system'
    xyz, uv, groups = obj(data/'3dobjs/base.obj')
    names, base = anatomy(data, xyz)
    joints, weights = rig(data, base)
    suit = fit(system/'clothes'/SUIT,SUIT,base)
    shoes = fit(system/'clothes'/SHOES,SHOES,base)
    # Adapt decimetres to a 1.75 m neutral adult, with sole contact at y=0.
    scale = .106
    offset = np.array([0, -shoes[0][:,0,1].min(), -.27])
    skeleton = np.array([base[groups['joint-'+n][:,:,0]].mean((0,1)) for n in joints])
    skeleton[:,0] += offset
    glb = Glb(names, joints, skeleton*scale)
    maps = Maps(system,data)
    body = groups['body']
    tree = cKDTree(base[:13380,0])
    def pack(pos, skin):
        pos = pos.copy()
        pos[:,0] += offset
        return np.column_stack([pos.reshape(len(pos),-1)*scale,skin])

    def proxy(pos, uv, q, deleted, rigid=False):
        if rigid:
            w = np.zeros((len(pos),len(joints)))
            w[:,2] = 1
        else:
            dist, index = tree.query(pos[:,0], k=8)
            inv = 1/(.0004+dist**2)
            w = np.einsum('ij,ijk->ik',inv/inv.sum(1)[:,None],weights[index])
        return pack(pos,w),uv,q

    visible = ~np.isin(body[:,:,0],suit[3]+shoes[3]).any(1)
    visible_body = body[visible]
    skin = pack(base,weights)
    glb.mesh('skin',4,skin,uv,visible_body,maps.skin(base[:,0],uv,visible_body),smooth=True)
    eye = cache/'mh/makehuman/data/eyes/high-poly'
    # Project the two iris islands onto the actual bulging outer surfaces.
    # The source has a second recessed iris behind an alpha-zero shell.
    eyes,atlas,faces,_ = fit(eye,'high-poly',base)
    cornea = faces[(atlas[faces[:,:,1],0]>.87).all(1)]
    atlas = np.zeros((len(eyes),2))
    cornea[:,:,1] = cornea[:,:,0]
    for side in (1,-1):
        selected = cornea[eyes[cornea[:,0,0],0,0]*side>0]
        ids, tex = selected[:,:,0], selected[:,:,1]
        origin = base[groups['joint-'+('l' if side==1 else 'r')+'-eye'][:,:,0],0].mean((0,1))
        center = [.289,.291] if side==1 else [.706,.703]
        atlas[tex] = center + (eyes[ids,0,:2]-origin[:2])*[side*2.08,2.08]
    glb.mesh('eyes',5,*proxy(eyes,atlas,cornea,[],True),maps.eyes(),smooth=True)
    for category,name,group in [('eyebrows',BROW,'brows'),('eyelashes',LASH,'lashes')]:
        folder = system/category/name
        glb.mesh(group,6,*proxy(*fit(folder,name,base),rigid=True),maps.hair(folder,name),.54 if group=='lashes' else .45,smooth=True)
    clothes, st, q = proxy(*suit)
    # The source crew neck has a rolled edge partially buried in the
    # neckline. Lift its woven binding over the skin and mark the ribbing.
    shirt = st[q[:,:,1],1].mean(1)>.57
    pos = suit[0][:,0]
    neckline = (pos[:,1]>5.22)&(abs(pos[:,0])<1.03)
    direction = pos[neckline]-[0,5.45,.17]
    direction[:,1] = .45
    clothes[neckline,:3] += .003*direction/np.linalg.norm(direction,axis=1)[:,None]
    fabric = maps.fabric(SUIT)
    for group, mask in [('top',shirt),('trousers',~shirt)]:
        glb.mesh(group,7,clothes,st,q[mask],fabric)
    glb.mesh('shoes',8,*proxy(*shoes),maps.fabric(SHOES))
    for i,name in enumerate(HAIR):
        folder = system/'hair'/name
        pos,st,q,deleted = fit(folder,name,base)
        if i==3:
            length = np.maximum(0.,6.65-pos[:,0,1])
            pos[:,0,0] += .095*np.sin(4*length)*np.minimum(1,length)
        if i==5:
            # Follow the scalp and retain the original wispy perimeter.
            _, nearest = tree.query(pos[:,0])
            pos = .33*pos+.67*base[nearest]
        colors = None
        if name in ('short01','long01'):
            pos,st,q,colors = groom(name,pos,st,q)
        glb.mesh(f'hair{i}',6,*proxy(pos,st,q,deleted,True),maps.hair(folder,name),
                 .39 if name=='long01' else .48,colors=colors)
    beard(glb, skin, visible_body, maps, offset, scale)
    glb.write(output/'human.glb')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache',type=Path,default=ROOT/'build/character-sources')
    parser.add_argument('--output',type=Path,default=ROOT/'assets/character')
    args = parser.parse_args()
    prepare(args.cache)
    bake(args.cache,args.output)
