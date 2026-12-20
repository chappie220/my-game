"""Metric coachwork primitives and deterministic glTF 2.0 binary packing.

Construction points are in the chassis box frame (+X nose, +Y left, +Z up).
Only export converts to the right-handed glTF (X,Z,-Y) convention. A node
stores a pivot in the construction frame, even under another moving node.
"""
from collections import defaultdict
from math import cos, sin, sqrt, tau
import json
import struct

COOKER = "OMG Coachwork 1.0"
SCANS = ("interior_leather", "interior_linen", "interior_rug", "steel", "vehicle_rubber")
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
ZERO = (0, 0, 0)


def add(a, b):
    return (a[0]+b[0], a[1]+b[1], a[2]+b[2])


def sub(a, b):
    return (a[0]-b[0], a[1]-b[1], a[2]-b[2])


def mul(a, k):
    return (a[0]*k, a[1]*k, a[2]*k)


def dot(a, b):
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def norm(v):
    return sqrt(dot(v, v))


def unit(v):
    return mul(v, 1/norm(v))


def gl(v):
    return [v[0], v[2], -v[1]]


def ring(n):
    return [(cos(tau*i/n), sin(tau*i/n)) for i in range(n)]


def basis(axis):
    u = unit(cross(Z if abs(axis[2]) < .9 else X, axis))
    return u, cross(axis, u)


class Node:
    def __init__(self, name, pivot=ZERO):
        self.name = name
        self.pivot = pivot
        self.children = []
        self.parts = defaultdict(lambda: ([], []))

    def child(self, name, pivot=ZERO):
        n = Node(name, pivot)
        self.children.append(n)
        return n

    def face(self, mat, points, outward=None, normals=None, screen=False):
        """CCW triangles or quads, with per-corner orthonormal tangent frame."""
        vertices, indices = self.parts[mat]
        first = len(vertices)
        u = sub(points[1], points[0])
        v = sub(points[-1], points[0])
        n = unit(cross(u, v))
        flip = outward and dot(outward, n) < 0
        if flip:
            n = mul(n, -1)
        if screen:
            uv = [(0, 1), (1, 1), (1, 0), (0, 0)]
            v = mul(v, -1)
        else:
            tile = .375 if mat=="vehicle_rubber" else 1.
            w, h = norm(u)/tile, norm(v)/tile
            uv = [(0, 0), (w, 0), (w, h), (0, h)] if len(points)==4 else [(0, 0), (w, 0), (0, h)]
        for i, pos in enumerate(points):
            normal = normals[i] if normals else n
            t = unit(sub(u, mul(normal, dot(u, normal))))
            sign = 1 if dot(cross(normal, t), v) > 0 else -1
            vertices.append((*gl(sub(pos, self.pivot)), *gl(normal), *gl(t), sign, *uv[i]))
        for i in range(1, len(points)-1):
            a, b = (i+1, i) if flip else (i, i+1)
            indices.extend((first, first+a, first+b))

    def block(self, mat, c, size, bevel=0, axes=(X, Y, Z)):
        """Closed box or rounded box with a planar centre and smooth edge normals."""
        assert min(size) > 2*bevel >= 0, (self.name, mat, c, size, bevel)
        h = mul(size, .5)
        for i in range(3):
            j, k = (i+1)%3, (i+2)%3
            for side in (-1, 1):
                normal = mul(axes[i], side)
                origin = add(c, mul(normal, h[i]-bevel))
                def sample(a, b):
                    if not bevel:
                        return add(origin, add(mul(axes[j], a), mul(axes[k], b))), normal
                    ca = min(h[j]-bevel, max(bevel-h[j], a))
                    cb = min(h[k]-bevel, max(bevel-h[k], b))
                    out = unit(add(mul(normal, bevel), add(mul(axes[j], a-ca), mul(axes[k], b-cb))))
                    offset = add(mul(axes[j], ca), mul(axes[k], cb))
                    return add(origin, add(offset, mul(out, bevel))), out
                def cuts(radius):
                    return [-radius, bevel-radius, radius-bevel, radius] if bevel else [-radius, radius]
                grid = [[sample(a,b) for b in cuts(h[k])] for a in cuts(h[j])]
                for l, r in zip(grid, grid[1:]):
                    for t in range(len(l)-1):
                        points, ns = zip(l[t], r[t], r[t+1], l[t+1])
                        self.face(mat, points, normal, ns)

    def rod(self, mat, a, b, radius, n=10):
        axis = unit(sub(b, a))
        u, v = basis(axis)
        normals = [add(mul(u,x), mul(v,y)) for x,y in ring(n)]
        left = [add(a,mul(t,radius)) for t in normals]
        right = [add(b,mul(t,radius)) for t in normals]
        for i in range(n):
            j = (i+1)%n
            self.face(mat, [left[i], left[j], right[j], right[i]], normals=[
                      normals[i], normals[j], normals[j], normals[i]])
            self.face(mat, [a, left[j], left[i]])
            self.face(mat, [b, right[i], right[j]])

    def lathe(self, mat, centre, axis, profile, n=32):
        """Closed chain of (distance along axis, radius). Traverse the outside first."""
        u, v = basis(axis)
        normals = [add(mul(u,a), mul(v,b)) for a,b in ring(n)]
        rows = [[add(add(centre,mul(axis,d)),mul(t,r)) for t in normals] for d,r in profile]
        for k in range(len(profile)):
            p, q = rows[k-1], rows[k]
            dz, dr = sub((*profile[k],0),(*profile[k-1],0))[:2]
            ns = [unit(sub(mul(t,dz),mul(axis,dr))) for t in normals]
            for i in range(n):
                j = (i+1)%n
                self.face(mat, [p[i],p[j],q[j],q[i]], normals=[ns[i],ns[j],ns[j],ns[i]])

    def torus(self, mat, centre, axis, radius, wire, n=32):
        self.lathe(mat,centre,axis,[(x*wire,radius+y*wire) for x,y in reversed(ring(8))],n)


def materials(paint):
    # Linear glTF base-colour factors. Scanned materials also carry local PNG maps.
    return {
        "paint": (paint,.68,.20),
        "glass": ((.43,.67,.74),.08,.09),
        "interior_leather": ((.32,.31,.30),0,.86),
        "interior_linen": ((.13,.24,.29),0,.88),
        "interior_rug": ((.085,.095,.11),0,.98),
        "vehicle_rubber": ((.94,.94,.94),0,1),
        "steel": ((.73,.75,.78),.88,.37),
        "trim": ((.024,.028,.034),.15,.41),
        "alloy": ((.57,.59,.63),.85,.23),
        "mirror": ((.61,.69,.76),1,.08),
        "lining": ((.42,.39,.34),0,.72),
        "red": ((.54,.009,.006),.23,.18),
        "amber": ((.93,.32,.025),.14,.27),
        "lens": ((.74,.83,.92),.41,.14),
        "screen": ((.014,.05,.064),.19,.26),
        "signal": ((.88,.72,.22),.08,.36),
    }


def pack(root, paint):
    """Pack indexed interleaved vertices, independent UVs and metric pivots."""
    blob = bytearray()
    doc = dict(asset=dict(version="2.0",generator=COOKER,copyright="CC0 1.0"),
               scene=0,scenes=[dict(nodes=[0])],nodes=[],meshes=[],materials=[],
               textures=[],images=[],accessors=[],bufferViews=[])
    def append(key, value):
        doc[key].append(value)
        return len(doc[key])-1
    indices = {}
    palette = materials(paint)
    def material(name):
        if name in indices:
            return indices[name]
        color, metal, rough = palette[name]
        pbr = dict(baseColorFactor=[*color,.24 if name=="glass" else 1],
                   metallicFactor=metal,roughnessFactor=rough)
        mat = dict(name=name,pbrMetallicRoughness=pbr)
        if name == "glass":
            mat.update(doubleSided=True,alphaMode="BLEND")
        if name == "screen":
            mat["emissiveFactor"] = [.018,.063,.08]
        if name in SCANS:
            def tex(channel):
                uri = f"../textures/polyhaven/{name}/{channel}.png"
                return dict(index=append("textures",dict(source=append("images",dict(uri=uri)))))
            pbr["baseColorTexture"] = tex("albedo")
            mat["normalTexture"] = tex("normal")
            mat["occlusionTexture"] = pbr["metallicRoughnessTexture"] = tex("orm")
        indices[name] = append("materials",mat)
        return indices[name]

    def view(target, data, **kw):
        index = append("bufferViews",dict(buffer=0,byteOffset=len(blob),byteLength=len(data),target=target,**kw))
        blob.extend(data)
        blob.extend(bytes(-len(blob)%4))
        return index

    def primitive(name, vertices, triangles):
        assert vertices and len(triangles)%3 == 0
        fmt = struct.Struct("<12f")
        source = view(34962,b"".join(fmt.pack(*v) for v in vertices),byteStride=fmt.size)
        attrs = {}
        for key, offset, size in [("POSITION",0,3),("NORMAL",12,3),("TANGENT",24,4),("TEXCOORD_0",40,2)]:
            acc = dict(bufferView=source,byteOffset=offset,componentType=5126,count=len(vertices),type=f"VEC{size}")
            if key=="POSITION":
                axes = [[v[i] for v in vertices] for i in range(3)]
                acc.update(min=list(map(min,axes)),max=list(map(max,axes)))
            attrs[key] = append("accessors",acc)
        small = len(vertices)<65536
        data = struct.pack(f"<{len(triangles)}{'H' if small else 'I'}",*triangles)
        index = append("accessors",dict(bufferView=view(34963,data),componentType=5123 if small else 5125,
                                         count=len(triangles),type="SCALAR"))
        return dict(attributes=attrs,indices=index,material=material(name))

    seen = set()
    def export(node, parent):
        assert node.name not in seen, node.name
        seen.add(node.name)
        item = dict(name=node.name,translation=gl(sub(node.pivot,parent)))
        index = append("nodes",item)
        if node.parts:
            prims = [primitive(mat,*data) for mat,data in node.parts.items()]
            item["mesh"] = append("meshes",dict(name=node.name,primitives=prims))
        if node.children:
            item["children"] = [export(c,node.pivot) for c in node.children]
        return index
    export(root,ZERO)
    doc["buffers"] = [dict(byteLength=len(blob))]
    data = json.dumps(doc,separators=(",",":"),allow_nan=False).encode()
    data += b" "*(-len(data)%4)
    return (struct.pack("<4sIII4s",b"glTF",2,28+len(data)+len(blob),len(data),b"JSON")+
            data+struct.pack("<I4s",len(blob),b"BIN\0")+blob)
