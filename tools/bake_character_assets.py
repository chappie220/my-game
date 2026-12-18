"""Rebuild the dressed OMG avatar from pinned hm08, ICT-FaceKit and InfiniteScan sources."""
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
import zlib

import numpy as np
from scipy.spatial import cKDTree

from character_maps import Maps
from wrap_real_scans import ScanWrap

ROOT = Path(__file__).resolve().parents[1]
SOURCES = {
    'ict': ('https://codeload.github.com/USC-ICT/ICT-FaceKit/tar.gz/da5f95a607f5e6b37755b38d3385d7f2853732e5',
            '425663f4b9773b898b5f50ed98e995d5927f3edda4ea91e1a8ac29ae803032fa'),
    'lee': ('https://codeload.github.com/keijiro/InfiniteScan/tar.gz/150b6c46ebb6a011b93ed2e0fee9b612df78281b',
            'd296f6f8d7f58afe142dde618eb1e7ba64a86b2529514729c787f44da53646d8'),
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
            temporary = archive.with_suffix('.partial')
            urllib.request.urlretrieve(url, temporary)
        else:
            temporary = archive
        with temporary.open('rb') as f:
            if hashlib.file_digest(f, 'sha256').hexdigest() != expected:
                raise ValueError(f'Unexpected {archive} digest')
        if temporary != archive:
            temporary.replace(archive)
        print(f"Verified {archive.name} {expected}", flush=True)
        dest = cache / name
        if name in ('ict','lee'):
            folder = 'FaceXModel/' if name == 'ict' else 'Assets/InfiniteScan/'
            with tarfile.open(archive) as t:
                for entry in t:
                    if entry.isfile():
                        entry.name = entry.name.split('/',1)[1]
                        if entry.name.startswith(folder) or entry.name=='LICENSE':
                            t.extract(entry,dest,filter='data')
        elif name == 'system':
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


def anatomy(data, xyz, uv, body):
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
    # Soften the central parting before moving the lip corners. Compress
    # without crossing the mucosal surfaces (hm08 coordinates in dm).
    rest = xyz+mid
    x,y,z = rest.T
    seam = y-6.488+.10*x*x
    lips = np.exp(-(x/.198)**4-(seam/.062)**2-((z-1.44)/.13)**2)
    y -= .0086*np.tanh(seam/.011)*lips
    # The inner folds turn back in depth at nearly the same height.
    # Follow the separate upper/lower borders in the hm08 chart for the
    # last fraction of a millimetre, fading out before the corners.
    vertex, chart = np.unique(body.reshape(-1,2),axis=0).T
    u,v = (2048*uv[chart]).T
    contact = np.exp(-((v-989)/31)**4)
    upper = np.exp(-((u-1852)/6)**2)
    lower = np.exp(-((u-1871)/6)**2)
    np.add.at(y,vertex,.00175*contact*(lower-upper))
    # Reduce reflected light inside the slit by moving the contact forward.
    np.add.at(z,vertex,.008*contact*(upper+lower))
    # Keep contact soft while lifting the commissures by 0.48 mm.
    y += .0045*np.exp(-((abs(x)-.225)/.085)**2-((y-6.48)/.066)**2-((z-1.36)/.13)**2)
    # A single bounded asymmetric field, shared by both gender endpoints.
    asym = sum(gain*target(f'asym/asym-{name}-l') for name,gain in
               [('brown-1',.14),('eye-4',.21),('nose-1',.17),('jaw-1',.1),('mouth-1',.25)])
    rest += asym*(.0022/np.linalg.norm(asym,axis=1).max())
    # Raise the inner third without lifting the whole brow or the lids.
    y += .010*np.exp(-((abs(x)-.16)/.15)**2-((y-7.30)/.080)**2-((z-1.41)/.22)**2)
    return list(d), np.stack([rest, *d.values()], axis=1)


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
        self.doc = dict(asset=dict(version='2.0', generator='OMG hm08 bake',
                                   copyright='MakeHuman CC0; ICT-FaceKit (c) 2020 USC Institute for Creative Technologies MIT; Infinite, 3D Head Scan by Lee Perry-Smith CC BY 3.0, adapted by OMG. See assets/character/README.md'), scene=0,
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

    @staticmethod
    def png16(samples):
        # Keep the high precision RGB(A) sheets out of Pillow's RGB8 path.
        # PNG stores samples most significant byte first. The Sub predictor
        # operates on bytes, not words. Color space follows the glTF slot.
        height,width,channels = samples.shape
        color_type = {3:2,4:6}[channels]
        pixels = np.rint(samples.clip(0,1)*65535).astype('>u2',order='C')
        rows = pixels.view('u1').reshape(height,-1)
        stride = 2*channels
        rows[:,stride:] -= rows[:,:-stride]
        filtered = np.empty((height,1+rows.shape[1]),dtype='u1')
        filtered[:,0] = 1
        filtered[:,1:] = rows

        def chunk(tag,data):
            crc = zlib.crc32(data,zlib.crc32(tag))
            return struct.pack('>I',len(data))+tag+data+struct.pack('>I',crc)
        header = struct.pack('>IIBBBBB',width,height,16,color_type,0,0,0)
        return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',header)
                +chunk(b'IDAT',zlib.compress(filtered,7))+chunk(b'IEND',b''))

    def texture(self, key, image):
        if key not in self.textures:
            if isinstance(image,np.ndarray):
                data = self.png16(image)
            else:
                out = io.BytesIO()
                image.save(out, format='PNG', compress_level=7)
                data = out.getvalue()
            i = self.add('images',dict(name=key, mimeType='image/png', bufferView=self.block(data)))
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
            rgba = colors[pairs[:,0]]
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
        pbr = dict(metallicFactor=0., roughnessFactor=.04 if group=='tearline' else {5:.03,6:.49}.get(tag,1.),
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
    stache = (abs(y-6.641+.30*x)<.047)&(x<.236)&(z>.116)
    jaw = (y<6.34+.76*x)&(y>6.01)&(z>.034)&(x<.65)&((y<6.33)|(x>.249))
    # Choose follicles by physical area, not vertex density or grid rows.
    # The upper lip has a higher density and a gap under the philtrum.
    region = (stache|jaw)&(n[:,2]>0)
    patch = region[faces].sum(1)>=3
    area = np.linalg.norm(np.cross(c-a,d-b)[patch],axis=1)
    cells = faces[patch]
    # Reduce bunching where downward-facing follicles project onto
    # one another under the jaw. Stratify the cumulative area integral.
    axis = n[cells].mean(1)
    facing = axis[:,1]/np.linalg.norm(axis,axis=1)
    weight = area*np.where(stache[cells].any(1),3.1,np.clip(1.+.86*facing,.24,1.))
    rng = np.random.default_rng(536)
    count = 4800
    quantile = (np.arange(count)+rng.random(count))/count
    cells = cells[np.searchsorted(weight.cumsum(),quantile*weight.sum())]
    u,v = rng.random((2,len(cells),1))
    bary = np.hstack(((1-u)*(1-v),u*(1-v),u*v,(1-u)*v))
    roots = np.einsum('ij,ijk->ik',bary,skin[cells])
    normal = np.einsum('ij,ijk->ik',bary,n[cells])
    normal /= np.linalg.norm(normal,axis=1)[:,None]
    side = np.cross([0,1,0],normal)
    side /= np.linalg.norm(side,axis=1)[:,None]
    moustache = stache[cells].any(1)
    x,y,z = (roots[:,:3]/scale-offset).T
    gap = np.clip(.15+abs(x)/.055,0,1)
    edge = np.clip((6.34+.76*abs(x)-y)/.127,0,1)
    lip_edge = np.clip((.061-abs(y-6.641+.30*abs(x)))/.041,0,1)
    density = np.where(moustache,gap*lip_edge,edge)
    # Lateral sweep follows the lip corners, then turns down the jaw.
    drift = rng.normal(0,.24,len(roots))+np.tanh(x/.14)*np.where(moustache,.68,-.14)
    sweep = normal*rng.uniform(.27,.55,(len(roots),1))+[0,-.84,0]+drift[:,None]*side
    width = rng.uniform(.0016,.0027,(len(roots),1))
    length_scale = rng.uniform(.65,1.22,(len(roots),1))*(.54+.46*density[:,None])
    length_scale *= 1.+.42*np.minimum(0,normal[:,1:2])
    # Each 32x64 texel patch holds only a few filaments so individual
    # dark roots and taper survive the portrait mip footprint.
    corners = np.array([[0,1],[0,0],[1,0],[1,1]],float)
    charts = rng.integers([32,16],size=(len(roots),1,2))
    uv = ((corners+charts)/[32,16]).reshape(-1,2)
    q = np.repeat(np.arange(len(roots)*4).reshape(-1,4,1),2,axis=2)
    pigment = rng.uniform(.65,.98,len(roots))
    colors = np.column_stack([pigment,pigment,pigment,.86*density]).repeat(4,axis=0)
    sheet = maps.facial_hair()
    for i,length in enumerate((.002,.009,.029),1):
        cards = np.repeat(roots[:,None],4,axis=1)
        tips = np.where(moustache,min(.0056,length),length)[:,None]
        for k, (u,v) in enumerate(corners):
            cards[:,k,:3] += (u-.5)*width*side+.00018*normal
            cards[:,k,:3] += (1-v)*tips*length_scale*sweep
        glb.mesh(f'beard{i}',6,cards.reshape(-1,skin.shape[1]),uv,q,sheet,.56-i*.09,colors=colors)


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
    edges = np.stack((cap_faces,np.roll(cap_faces,-1,axis=1)),axis=-1).reshape(-1,2)
    _, ids, uses = np.unique(np.sort(edges,axis=1),axis=0,return_index=True,return_counts=True)
    edge = ids[uses==1]
    front = (pos[:,0,1]>7.0)&(pos[:,0,2]>.62)
    edge = edge[front[edges[edge]].all(axis=1)]
    short = name=='short01'
    if short:
        # Shape the support *before* anchoring any locks. Recede above
        # the temples, with a lower central forelock and a swept crown.
        x,y,z = pos[:,0].T.copy()
        temple = np.exp(-((abs(x)-.42)/.155)**2-((y-7.75)/.34)**2)
        front_weight = np.clip((z-.80)/.26,0,1)
        peak = np.exp(-((x+.035)/.165)**2-((y-7.86)/.26)**2)
        pos[:,0,1] += front_weight*(.093*temple-.063*peak)
        pos[:,0,2] += front_weight*(-.033*temple+.024*peak)
        # Draw back the bottom of each sideburn towards its centreline.
        burn = np.exp(-((y-6.926)/.19)**2)*np.clip((z-.61)/.15,0,1)
        pos[:,0,2] -= burn*.62*(z-.76)
        pos[:,0,1] -= burn*.04
        volume = np.exp(-((x+.07)/.475)**2-((y-8.28)/.34)**2-((z-.96)/.65)**2)
        pos[:,0,1] += volume*(.145+.026*np.sin(21*x+8*z))
        pos[:,0,0] += .084*volume
        pos[:,0,2] += .047*volume
        uv[:,1] = .2+.8*uv[:,1]
    else:
        # Lift either side of the part while preserving contact on its axis.
        x,y,z = pos[:,0].T.copy()
        volume = np.exp(-((abs(x)-.36)/.33)**2-((y-8.12)/.52)**2)
        pos[:,0,1] += .097*volume
        pos[:,0,0] += .073*np.tanh(6*x)*volume
        # Broad S waves continue through the opaque base as well as
        # the outer locks. Adjacent clumps diverge below the ear.
        drop = np.maximum(0.,7.29-y)
        amp = np.minimum(1.,drop*1.4)
        pos[:,0,0] += amp*(.051*np.sin(5*drop+4*z)+.048*np.cos(3.2*drop+7*x))
        pos[:,0,2] += amp*(.084*np.sin(4*drop+5*x)+.032*np.sin(8*drop+5*z))
    tex_faces = q[inner,:,1]
    seams = uv[np.stack([tex_faces,np.roll(tex_faces,-1,axis=1)],axis=2).reshape(-1,2)]
    centre = (abs(pos[:,0,0])<.01)&(pos[:,0,1]>7.8)&(pos[:,0,2]>.12)
    part = seams[centre[edges].all(axis=1)] if not short else []
    boundary = seams[edge],part
    dist,_ = cKDTree(pos[np.unique(edges[edge]),0]).query(pos[:,0])
    # The UV seams overlap in the source atlas. Store the physical rim
    # gradient per vertex so all layers fade, including repeated charts.
    rng = np.random.default_rng(87)
    knots = np.linspace(-1,1,26)
    variation = np.interp(pos[:,0,0],knots,rng.uniform(.8,1.2,len(knots)))
    width = (.098 if short else .088)*variation
    fade = np.clip(dist/width,0,1)
    pigment = .72+.28*fade
    if short:
        # Keep one depth-writing scalp under the soft layers. Its own UV
        # chart provides the root ramp. An extra interpolated alpha ramp
        # across the whole first row of quads would produce a second rim.
        fade[component==cap] = 1
    color = np.column_stack([pigment,pigment,pigment,fade])
    pieces, charts, colors = [pos], [uv], [color]
    faces = [q[inner]]
    start, tex = len(pos),len(uv)

    def append_lock(ribbon, opacity, pigment, u, v):
        nonlocal start,tex
        pieces.append(ribbon.reshape(-1,*pos.shape[1:]))
        colors.append(np.column_stack([np.full((2*len(v),3),pigment),np.repeat(opacity,2)]))
        charts.append(np.column_stack([np.tile(u,len(v)),v.repeat(2)]))
        corners = 2*np.arange(len(v)-1)[:,None]+[0,1,3,2]
        faces.append(np.stack([start+corners,tex+corners],axis=2))
        start += 2*len(v)
        tex += 2*len(v)

    # Grow staggered rows of wisps from the actual rim. The lower ends
    # start inside the scalp. The curved midsections clear the fading cap.
    # Carry every morph along the same local coordinates as the bind pose.
    for k in edge:
        quad = np.roll(cap_faces[k//4],-(k%4))
        strip = pos[quad]
        axis = strip[1,0]-strip[0,0]
        inward = (strip[[3,2],0]-strip[:2,0]).mean(0)
        inward /= np.linalg.norm(inward)
        n = np.cross(axis,inward)
        n /= np.linalg.norm(n)
        span = np.linalg.norm(axis)
        lateral = axis/span
        # Spacing in dm follows arc length, independent of edge count.
        # Alternate fine baby hairs and longer locks sweeping off the part.
        crown = short and abs(strip[:2,0,0].mean())<.55 and strip[:2,0,1].mean()>7.48
        count_tufts = round(span*rng.uniform(66,108)*(4.4 if crown else 1))
        for s in rng.uniform(.015,.985,count_tufts):
            center = strip[0]+s*(strip[1]-strip[0])
            lifted = crown and rng.random()<.76
            fine = rng.random()<.48
            width = rng.uniform(.012,.025) if fine else rng.uniform(.031,.059)
            reach = rng.uniform(.062,.124) if fine else rng.uniform(.135,.263)
            side = np.tanh(center[0,0]/.06)
            comb = (.51 if short else 1.04*side)*np.sign(lateral[0])
            sweep = reach*(comb+rng.normal(0,.28))
            bend = rng.uniform(.011,.035) if short else rng.uniform(.006,.019)
            if lifted:
                # Sweep over the old row in a second, raised layer.
                # Bend back toward the crown at staggered lengths,
                # keeping the root tangent anchored at the hairline.
                width *= 1.45
                reach = rng.uniform(.265,.41)
                sweep = reach*rng.normal(.39+.23*np.sin(14*center[0,0]),.26)*np.sign(lateral[0])
                bend = rng.uniform(.028,.074)
            if short:
                # A tangent extrapolated from the temporal rim previously
                # floated 15 mm beyond the support. Curl towards the head
                # here, with progressively shorter, flatter baby hair.
                temple = np.clip((abs(center[0,0])-.22)/.24,0,1)
                reach *= 1-.54*temple
                bend *= 1-.83*temple
                sweep *= 1-.82*temple
            t = np.linspace(0,1,8 if lifted else 5)
            bow = 4*t*(1-t)
            lift = bend*bow-.012*(1-t)**3
            along = t*reach-rng.uniform(.012,.068 if short else .045)
            across = sweep*(.37*t+.63*t*t)+rng.uniform(-.018,.018)*bow
            if short:
                lift -= .21*temple*reach*t*t
                along += .018*temple
                across *= 1-.55*temple
            if lifted:
                lift -= reach*.34*t**3
                along -= .22*reach*t**3
            ribbon = np.tile(center,(len(t),2,1,1))
            radius = width*(1-.83*t*t)
            ribbon[:,:,0] += (along[:,None]*inward+lift[:,None]*n+across[:,None]*lateral)[:,None]
            ribbon[:,:,0] += radius[:,None,None]*np.array([-.5,.5])[None,:,None]*lateral
            opacity = bow*rng.uniform(.56,.91) if lifted else bow*rng.uniform(.34,.61)
            chart = rng.integers(8,21) if short else rng.integers(8)
            u = ((0 if short else 640)+48*chart+np.array([.5,47.5]))/1024
            v = 1-((819 if short else 0)+.5+(204 if short else 127)*t)/1024
            append_lock(ribbon,opacity,rng.uniform(.6,.98),u,v)

    if short:
        # Round the support in isolation, so its old bend cannot reflect
        # a single strip of light. Leave the lock cross-sections intact.
        cap_pos, cap_ids = subdivide(pos.reshape(len(pos),-1),cap_faces,True)
        cap_uv, cap_tex = subdivide(uv,tex_faces,False)
        cap_color,_ = subdivide(color,cap_faces,True)
        faces[0] = np.stack((start+cap_ids,tex+cap_tex),axis=2)
        cap_pos = cap_pos.reshape(-1,*pos.shape[1:])
        pieces.append(cap_pos)
        charts.append(cap_uv)
        colors.append(cap_color)
        start += len(cap_pos)
        tex += len(cap_uv)

        # Replace the loose stock cards with locks rooted across the
        # rounded crown. Each arc follows the support's local tangent.
        roots = cap_pos[cap_ids]
        hubs = roots[:,:,0].mean(1)
        area = np.cross(roots[:,2,0]-roots[:,0,0],roots[:,3,0]-roots[:,1,0])
        normal = area/np.linalg.norm(area,axis=1)[:,None]
        eligible = (hubs[:,1]>7.96)&(hubs[:,2]>.04)&(normal[:,1]>.28)
        weights = np.linalg.norm(area,axis=1)*eligible
        t = np.linspace(0,1,9)
        bow = 4*t*(1-t)
        for k in rng.choice(len(roots),1590,p=weights/weights.sum()):
            s,r = rng.random(2)
            root = np.einsum('i,ijk->jk',[(1-s)*(1-r),s*(1-r),s*r,(1-s)*r],roots[k])
            x,y,z = root[0]
            n = normal[k]
            direction = [.68+.34*np.sin(17*x+6*z)+rng.normal(0,.19),.2,-1.]
            side = np.cross(direction,n)
            side /= np.linalg.norm(side)
            along = np.cross(n,side)
            length = rng.uniform(.119,.259)
            bend = rng.uniform(.022,.057)*(.85+.23*np.cos(25*x+3*z))
            path = length*t[:,None]*along
            path += (bow*bend-.009-.81*length**2*t*t)[:,None]*n
            path += rng.uniform(-.057,.057)*bow[:,None]*side
            width = rng.uniform(.012,.038)*(1-.94*t**1.4)
            ribbon = np.tile(root,(len(t),2,1,1))
            ribbon[:,:,0] += path[:,None]+(width[:,None]*[-.5,.5])[:,:,None]*side
            u = (48*rng.integers(8)+np.array([.5,47.5]))/1024
            v = 1-(819.5+204*t)/1024
            append_lock(ribbon,np.minimum(1,1.7*bow)*rng.uniform(.85,1),rng.uniform(.58,1),u,v)
        return (*map(np.concatenate,(pieces,charts,faces,colors)),boundary)

    # Follow the long outer ribbons, giving each its own tapered UV chart.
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
        # Card winding can reverse between guides. Lift along the outward
        # side of the scalp, including across the part.
        radial = guide[:,:,0].mean(1)-[0,7.10,.45]
        radial[:,1] = np.maximum(radial[:,1],0.)
        if np.sum(normal*radial)<0:
            normal *= -1
        # The two broad clumps frame a narrower crossing lock and
        # an independent flyaway with a weaker tip and a lifted arc.
        for layer in range(4):
            # Keep slight overlap at the centre and vary the separation along
            # the guide. Moving a complete row keeps both edges continuous.
            centre = (.17,.82,rng.uniform(.08,.92),rng.uniform(-.25,1.25))[layer]
            width = rng.uniform(*[(.51,.88),(.47,.81),(.22,.44),(.04,.13)][layer])
            taper = .22+.78*np.minimum(1,root*rng.uniform(2.1,4.9))
            u = centre+width*taper[:,None]*[-.5,.5]
            strand = guide[:,0:1]+u[:,:,None,None]*(guide[:,1:2]-guide[:,0:1])
            phase = rng.uniform(0,2*np.pi)
            shift = (.010+.013*layer+.011*np.sin(t*rng.uniform(17,31)+phase))*(1-.75*root**8)
            if layer==3:
                shift += rng.uniform(.032,.092)*np.sin(np.pi*root)**2
            # Each outer lock has its own sweep. Preserve the anchoring
            # at the part but decouple clump edges over the temples.
            wave = (.15+.09*layer)*np.sin(phase+rng.uniform(10,21)*t)
            wave += .09*np.sin(phase*2+rng.uniform(25,38)*t)
            wave *= 1-.87*root**8
            # A slow lateral wave breaks the series of parallel guide
            # lines even when individual low-resolution sheets are wide.
            wave += (.26+.12*layer)*np.sin(phase+rng.uniform(4,9)*t)*(1-root)
            # Give each guide its own transverse motion in world units.
            axis_dir = axis/np.linalg.norm(axis,axis=1)[:,None]
            drift = (.016+.014*layer)*np.sin(phase+root*rng.uniform(4,11))*(1-root**2)
            strand[:,:,0] += (drift[:,None]*axis_dir)[:,None]
            strand[:,:,0] += (shift[:,None]*normal+wave[:,None]*axis)[:,None]
            pieces.append(strand.reshape(-1,*pos.shape[1:]))
            pigment = np.repeat(rng.uniform(.55,1)-.16*root**8,2)
            # Keep the outer sheets translucent, exposing scalp at the part.
            opacity = np.repeat((.68-.42*root**10)*(.57 if layer==3 else 1),2)
            colors.append(np.column_stack([pigment,pigment,pigment,opacity]))
            chart = (i+layer*2)%4
            spread = rng.uniform(.56,.95)
            s = .625+(chart+rng.uniform(.02,.98-spread)+np.array([0,spread]))*.09375
            charts.append(np.column_stack([np.tile(s,len(t)),(.02+.84*root).repeat(2)]))
            corners = 2*np.arange(len(guide)-1)[:,None]+[0,1,3,2]
            faces.append(np.stack([start+corners,tex+corners],axis=2))
            start += 2*len(guide)
            tex += 2*len(guide)
    # Shorter layers leave the temples and curve towards the jaw.
    rim = pos[np.unique(edges[edge])]
    t = np.linspace(0,1,24)
    for side in (-1,1):
        for i in range(17):
            target = [side*rng.uniform(.41,.57),rng.uniform(7.55,7.87),1.14]
            root = rim[np.argmin(np.linalg.norm(rim[:,0]-target,axis=1))]
            drop = rng.uniform(1.24,2.17)
            phase = rng.uniform(-.95,.95)
            x = rng.uniform(.664,.80)+.076*np.sin(t*4.3+phase)+.047*np.cos(9*t+phase)+.061*t*t
            z = rng.uniform(.97,1.17)-.18*t+.137*np.sin(5*t+phase)
            z += .049*np.sin(phase+12*t)*t
            path = np.column_stack([side*x,root[0,1]-drop*t,z])
            path[:,[0,2]] += (root[0,[0,2]]-path[0,[0,2]])*(1-t[:,None])**5
            ribbon = np.tile(root,(len(t),2,1,1))
            width = rng.uniform(.014,.044)*(1-.94*t**1.5)
            ribbon[:,:,0] = path[:,None]+(width[:,None]*[-.5,.5])[:,:,None]*[side*.64,0,-.77]
            u = .625+(i%4+np.array([.02,.98]))*.09375
            v = .86-.84*t
            opacity = rng.uniform(.32,.62)*np.minimum(1,6*t)*(1-t**2)
            append_lock(ribbon,opacity,rng.uniform(.6,1),u,v)
    return (*map(np.concatenate,(pieces,charts,faces,colors)),boundary)


def front_samples(values, quads, xs, ys):
    """Rasterize the frontmost triangles and all their morph deltas in bind space."""
    ids = quads[:, [0,1,2,0,2,3]].reshape(-1,3)
    xyz = values[ids,0]
    xmin,ymin = xyz[:,:,:2].min(1).T
    xmax,ymax = xyz[:,:,:2].max(1).T
    hits = (xmin<=xs[-1]) & (xmax>=xs[0]) & (ymin<=ys[-1]) & (ymax>=ys[0])
    depth = np.full((len(xs),len(ys)), -np.inf)
    samples = np.empty((*depth.shape,*values.shape[1:]))
    for face in ids[hits]:
        a,b,c = values[face]
        e,f = b-a,c-a
        det = e[0,0]*f[0,1]-e[0,1]*f[0,0]
        if det<=0:
            continue
        x,y = xs[:,None]-a[0,0],ys[None,:]-a[0,1]
        u = (x*f[0,1]-y*f[0,0])/det
        v = (y*e[0,0]-x*e[0,1])/det
        z = a[0,2]+u*e[0,2]+v*f[0,2]
        i,j = np.nonzero((u>=0)&(v>=0)&(u+v<=1)&(z>depth))
        depth[i,j] = z[i,j]
        samples[i,j] = a+u[i,j,None,None]*e+v[i,j,None,None]*f
    return depth,samples


def eye_layers(glb, proxy, skin, quads, globe, atlas, faces, origins, texture):
    from scipy.ndimage import gaussian_filter1d

    # The thin optical shell shares the globe's UVs and displacements. Store
    # transmittance in COLOR_0 so the same refracted ray shades both layers.
    transmission = np.ones((len(globe),4))
    shell_faces, ribbons, charts, strips = [], [], [], []
    gender = glb.names.index('gender')+1
    for side,origin in origins.items():
        x = origin[0]+np.linspace(-.15,.15,101)
        y = origin[1]+np.linspace(-.1,.1,401)
        lid,_ = front_samples(skin,quads,x,y)
        depth,samples = front_samples(globe,faces,x,y)
        aperture = depth>lid
        cols = np.flatnonzero(aperture.sum(1)>12)
        if len(cols)<50:
            raise ValueError('Eye aperture under 16 mm')
        # A head translation in the PCA fit can bury an entire eyeball
        # even when the neutral aperture is sound. Measure both endpoints.
        for sign in (-1,1):
            endpoint = globe[:,0]+sign*globe[:,gender]
            center = endpoint[np.unique(faces),:]
            center = center[center[:,0]*side>0].mean(0)
            sx = center[0]+np.linspace(-.16,.16,81)
            sy = center[1]+np.linspace(-.13,.13,131)
            cornea,_ = front_samples(endpoint[:,None],faces,sx,sy)
            head,_ = front_samples((skin[:,0]+sign*skin[:,gender])[:,None],quads,sx,sy)
            area = (cornea>head).sum()*.004*.002*106**2
            print('Aperture mm^2',side,sign,area)
            if area<50:
                raise ValueError('Eye obstructed at gender endpoint')
        lower = aperture[cols].argmax(1)
        upper = len(y)-1-aperture[cols,::-1].argmax(1)
        # A projected depth offset preserves the corneal normals and avoids
        # seams at grazing angles. Only retain the forward hemisphere.
        center = globe[faces,0].mean(1)
        front = faces[(side*center[:,0]>0)&(center[:,2]>origin[2])]
        shell_faces.append(front)
        ids = np.unique(front)
        u,v = globe[ids,0,:2].T
        top = np.interp(u,x[cols],y[upper])-v
        bottom = v-np.interp(u,x[cols],y[lower])
        edge = np.minimum(u-x[cols[0]],x[cols[-1]]-u)
        def shade(distance,width):
            return np.exp(-(np.maximum(0,distance)/width)**2)
        # Express the upper shadow in fractions of each column's measured
        # aperture. Keep the iris centre clear even on the narrower side.
        upper_rim = np.clip(1-top/(.235*(top+bottom)),0,1)
        upper_rim *= upper_rim*(3-2*upper_rim)
        light = (1-.44*upper_rim)*(1-.15*shade(bottom,.013))*(1-.19*shade(edge,.020))
        transmission[ids,:3] = light[:,None]

        # Sample the actual visible lower margin, including all MHCLO
        # displacements. The liquid film arches above the corneal surface.
        rim = gaussian_filter1d(samples[cols,lower],1.25,axis=0)
        ribbon = np.repeat(rim[:,None],5,axis=1)
        film = .76+.22*np.sin(np.linspace(0,np.pi,len(cols)))-.06*np.cos(61*x[cols])
        ribbon[:,:,0,1] += film[:,None]*[-.0015,0,.0011,.0021,.0031]
        ribbon[:,:,0,2] += film[:,None]*[.0039,.0025,.0018,.00138,.0011]
        strips.append(np.arange(ribbon.shape[0]*5).reshape(-1,5)+sum(map(len,ribbons)))
        ribbons.append(ribbon.reshape(-1,*skin.shape[1:]))
        charts.append(np.array([.289,.291] if side==1 else [.706,.703])
                      +(ribbons[-1][:,0,:2]-origin[:2])*[side*2.08,2.08])

    def indexed(indices):
        return np.stack((indices,indices),axis=2)
    occlusion = globe.copy()
    occlusion[:,0,2] += .0007
    glb.mesh('eye_occlusion',5,*proxy(occlusion,atlas,indexed(np.concatenate(shell_faces)),[],True),
             texture,colors=transmission)
    rows = np.concatenate([s[:-1,:-1].ravel() for s in strips])
    tear = indexed(rows[:,None]+[0,5,6,1])
    glb.mesh('tearline',5,*proxy(np.concatenate(ribbons),np.concatenate(charts),tear,[],True),texture)


def bake(cache, output):
    data = cache/'mpfb/src/mpfb/data'
    system = cache/'system'
    xyz, uv, groups = obj(data/'3dobjs/base.obj')
    names, base = anatomy(data, xyz, uv, groups["body"])
    scan = ScanWrap(cache,obj)
    scan.fit(base,groups["body"],names)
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
    detailed, coords = subdivide(skin,visible_body[:,:,0],True)
    chart, tex = subdivide(uv,visible_body[:,:,1],False)
    reference,_ = subdivide(xyz,visible_body[:,:,0],True)
    scan.refine(detailed,coords,offset,scale,reference,names.index('gender')+1)
    glb.mesh('skin',4,detailed,chart,np.stack((coords,tex),axis=2),
             maps.skin(base[:,0],uv,visible_body,scan))
    eye = cache/'mh/makehuman/data/eyes/high-poly'
    # Project the two iris islands onto the actual bulging outer surfaces.
    # The source has a second recessed iris behind an alpha-zero shell.
    eyes,atlas,faces,_ = fit(eye,'high-poly',base)
    cornea = faces[(atlas[faces[:,:,1],0]>.87).all(1)]
    atlas = np.zeros((len(eyes),2))
    origins = {}
    for side in (1,-1):
        selected = cornea[eyes[cornea[:,0,0],0,0]*side>0]
        ids = selected[:,:,0]
        origin = base[groups['joint-'+('l' if side==1 else 'r')+'-eye'][:,:,0],0].mean((0,1))
        center = [.289,.291] if side==1 else [.706,.703]
        origins[side] = origin
        atlas[ids] = center + (eyes[ids,0,:2]-origin[:2])*[side*2.08,2.08]
    # Subdivide the projected eye atlas in lockstep with the geometry.
    surface,faces = subdivide(np.column_stack((eyes.reshape(len(eyes),-1),atlas)),cornea[:,:,0],True)
    globe = surface[:,:-2].reshape(len(surface),-1,3)
    atlas = surface[:,-2:]
    eye_maps = maps.eyes()
    glb.mesh('eyes',5,*proxy(globe,atlas,np.stack((faces,faces),axis=2),[],True),eye_maps)
    eye_skin = detailed[:,:base.shape[1]*3].reshape(len(detailed),-1,3)/scale
    eye_skin[:,0] -= offset
    eye_layers(glb,proxy,eye_skin,coords,globe,atlas,faces,origins,eye_maps)
    for category,name,group in [('eyebrows',BROW,'brows'),('eyelashes',LASH,'lashes')]:
        folder = system/category/name
        glb.mesh(group,6,*proxy(*fit(folder,name,base),rigid=True),maps.hair(folder,name),.42 if group=='lashes' else .40,smooth=True)
    clothes, st, q = proxy(*suit)
    # Lift the rolled collar gradually above the skin. A hard selection
    # here leaves a step along the seam after the shirt is subdivided.
    shirt = st[q[:,:,1],1].mean(1)>.57
    pos = suit[0][:,0]
    lift = np.clip((pos[:,1]-4.97)/.38,0,1)*np.clip((1.28-abs(pos[:,0]))/.34,0,1)
    direction = pos-[0,5.45,.17]
    direction[:,1] = .45
    clothes[:,:3] += (.005*lift/np.linalg.norm(direction,axis=1))[:,None]*direction
    fabric = maps.fabric(SUIT,st,q)
    for group, mask in [('top',shirt),('trousers',~shirt)]:
        glb.mesh(group,7,clothes,st,q[mask],fabric,smooth=group=='top')
    glb.mesh('shoes',8,*proxy(*shoes),maps.fabric(SHOES,shoes[1],shoes[2]))
    for i,name in enumerate(HAIR):
        folder = system/'hair'/name
        pos,st,q,deleted = fit(folder,name,base)
        if i==3:
            length = np.maximum(0.,6.65-pos[:,0,1])
            sweep = .08*np.sin(4*length)+.041*np.sin(6*length+3.5*pos[:,0,0])
            pos[:,0,0] += sweep*np.minimum(1,length)
        if i==5:
            # Follow the scalp and retain the original wispy perimeter.
            _, nearest = tree.query(pos[:,0])
            pos = .33*pos+.67*base[nearest]
        colors = boundary = None
        if name in ('short01','long01'):
            pos,st,q,colors,boundary = groom(name,pos,st,q)
        glb.mesh(f'hair{i}',6,*proxy(pos,st,q,deleted,True),maps.hair(folder,name,boundary),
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
