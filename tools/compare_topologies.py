"""Compare unit-sphere solid angle and edge incidence, without third-party libraries."""
from itertools import combinations, product
from math import sqrt, atan2, pi, dist, tan


def unit(p):
    d = sqrt(sum(sorted(a*a for a in p)))
    return tuple(a/d for a in p)


def mid(a, b):
    return unit([x+y for x, y in zip(a, b)])


def triangles(points, level):
    size = min(dist(a,b) for a,b in combinations(points,2))
    faces = [tuple(map(unit, f)) for f in combinations(points,3)
             if max(dist(a,b) for a,b in combinations(f,2)) < size + 1e-8]
    for _ in range(level):
        refined = []
        for a,b,c in faces:
            d,e,f = mid(a,b),mid(b,c),mid(c,a)
            refined.extend([(a,d,f),(d,b,e),(e,c,f),(d,e,f)])
        faces = refined
    return faces


def cube(level, angular):
    n = 1 << level
    def coord(i):
        u = 2*i/n-1
        return tan(pi*u/4) if angular and abs(u)<1 else u
    for axis, sign in product(range(3), (-1,1)):
        def point(i,j):
            p = (sign,coord(i),coord(j))
            return unit(p[axis:]+p[:axis])
        for i,j in product(range(n),repeat=2):
            yield point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1)


def area(a,b,c):
    def dot(x,y):
        return sum(i*j for i,j in zip(x,y))
    cross = tuple(b[(i+1)%3]*c[(i+2)%3]-b[(i+2)%3]*c[(i+1)%3] for i in range(3))
    return 2*atan2(abs(dot(a,cross)),1+dot(a,b)+dot(a,c)+dot(b,c))


def report(name,faces):
    sizes,edges = [],{}
    for f in faces:
        sizes.append(sum(area(f[0],f[i],f[i+1]) for i in range(1,len(f)-1)))
        for a,b in zip(f,f[1:]+f[:1]):
            key = tuple(sorted((a,b)))
            edges[key] = edges.get(key,0)+1
    assert set(edges.values()) == {2} and abs(sum(sizes)-4*pi)<1e-9
    print(name,len(sizes),len(edges),round(sum(sizes),9),round(max(sizes)/min(sizes),5))


if __name__ == '__main__':
    phi = (1+sqrt(5))/2
    ico = [p[i:]+p[:i] for i in range(3) for p in product([0],[-1,1],[-phi,phi])]
    octa = [p for p in product([-1,0,1],repeat=3) if sum(map(abs,p))==1]
    report("cube",cube(5,False))
    report("equiangular",cube(5,True))
    report("icosphere",triangles(ico,5))
    report("HTM",triangles(octa,5))
