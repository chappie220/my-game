"""Offline coachwork bake. Python standard library only. No source model or network."""
import argparse
from hashlib import sha256
from math import sqrt, pi, sin, cos
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

from vehicle_bake_geometry import Node, X, Y, Z, add, mul, pack
from vehicle_bake_parts import wheel, lamps, seat, instruments

ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT/"assets"/"vehicles"


def sill(x, axles, z, radius, bottom):
    """Reserve the compressed wheel envelope, including tilted footprint."""
    d = min(abs(x-a) for a in axles)
    if d >= radius:
        return bottom
    return max(bottom, z + sqrt(radius*radius-d*d))


def panel(node, side, start, end, width, low, high, axles, centre, radius, bus=False, door=False):
    """Longitudinal coachwork including door-local cut-outs at the wheel arches."""
    samples = {start,end}
    for axle in axles:
        for i in range(25):
            x = axle+radius*cos(i*pi/24)
            if start < x < end:
                samples.add(x)
        for direction in (1,-1):
            x = axle+direction*(radius+.014)
            if start < x < end:
                samples.add(x)
    outer = sorted(samples)
    def point(x, offset, t):
        h = sill(x,axles,centre,radius,low)
        return (x,side*(width+offset),h+(high-h)*t)
    outward=mul(Y,side)
    for a,b in zip(outer,outer[1:]):
        def strip(m, u, v, y0, y1, direction=outward):
            node.face(m,[point(a,y0,u),point(b,y0,u),point(b,y1,v),point(a,y1,v)],direction)
        strip("paint",0,.12,-.019,-.007)
        strip("paint",.12,.82,-.007,0)
        strip("paint",.82,1,0,-.026)
        strip("interior_leather" if door else "trim",0,1,-.064,-.064,mul(outward,-1))
        strip("trim",0,0,-.064,-.019,mul(Z,-1))
        strip("trim",1,1,-.026,-.064,Z)
        if not door:
            strip("steel" if bus else "trim",0,.062,.008,.007)
    for x,sign in [(start,-1),(end,1)]:
        node.face("trim",[point(x,-.019,0),point(x,-.064,0),point(x,-.064,1),point(x,-.026,1)],mul(X,sign))


def pane(parent, name, points, normal, frame=.021, omit=None):
    glass = parent.child(name)
    glass.face("glass",points,normal)
    for i,(a,b) in enumerate(zip(points,points[1:]+points[:1])):
        if i==omit:
            continue
        parent.rod("trim",a,b,frame,8)


def mirror(door, s, x, w, z):
    door.rod("trim",(x,s*(w-.049),z),(x-.046,s*(w+.124),z+.071),.019)
    c=(x-.057,s*(w+.146),z+.083)
    door.block("paint",c,(.117,.187,.092),.041)
    door.block("mirror",add(c,(-.059,0,0)),(.009,.153,.064),.004)


def apron(root, l, w, z, bus):
    for sign in ((1,) if bus else (-1,1)):
        x = sign*l
        root.block("paint",(x-sign*.061,0,z),(.124,w*1.94,.594 if bus else .336),.053)
        root.block("trim",(x-sign*.081,0,z-(.247 if not bus else .196)),(.121,w*1.896,.267),.034)
        root.block("trim",(x-sign*.058,0,z-.197),(.138,w*1.98,.145),.05)
        root.block("steel",(x,0,z-.217),(.033,w*1.53,.018),.007)
        root.block("lining",(x+sign*.015,0,z-.069),(.018,.407,.118),.008)
        for j in range(9):
            root.block("trim",(x+sign*.025,-.166+j*.041,z-.069),(.003,.013,.064))
        for s in (-1,1):
            root.block("vehicle_rubber",(x+sign*.011,s*.744*w,z-.167),(.018,.177,.053),.008)
    for i in range(4):
        root.block("trim",(l+.007,0,z+.033+i*.025),(.021,.87*w,.012))
    lamps(root,l,w,z,bus)


def car(suv):
    root = Node("chassis")
    glass = root.child("glass")
    cabin = root.child("interior")
    axles = (1.36,-1.36)
    l,w,r,z,travel,roof,floor,hip = ((2.26,.96,.395,-.30,.235,1.006,-.645,-.10)
                                     if suv else (2.12,.89,.335,-.255,.18,1.005,-.643,-.095))
    belt = .232 if suv else .193
    bottom = -.51 if suv else -.48
    arch = r+.077
    top = roof-.047
    mid = -.16
    end = -1.10
    front = .92
    base_x = 1.298
    tw = w-(.098 if suv else .148)
    rear_top = -1.44 if suv else -.916
    front_top = .775 if suv else .682
    rear_base = -1.83 if suv else -1.45
    root.child("cargo_socket",(-l+.44,0,.07))
    root.child("cam_hood",(1.54,0,belt+.13))
    # Door cut-outs, stationary jambs and a lower protective rocker.
    for s in (1,-1):
        side = "l" if s==1 else "r"
        def body(node,a,b,door=False):
            panel(node,s,a,b,w,bottom,belt,axles,z,arch,door=door)
        body(root,-l,end-.006)
        body(root,front+.006,l)
        # Solid B pillar between the two 940 mm moving leaves.
        jamb = front-.94
        body(root,mid+.006,jamb-.006)
        root.block("trim",((mid+jamb)*.5,s*(w-.077),-.17),(.14,.024,.711))
        root.block("trim",(0,s*(w-.058),bottom-.028),(1.79,.118,.087),.022)
        for row,a,b,u,v in [("f",jamb,front,jamb,front_top),
                            ("r",end,mid,end if suv else rear_top,mid)]:
            label=row+side
            door=root.child(f"door_{label}",(b,s*w,.237))
            body(door,a,b,True)
            wind = (base_x-front)/(base_x-front_top)
            if row=="f":
                # Triangular fixed light ahead of the vertical door jamb.
                join_y = w-.046+wind*(tw-w+.046)
                join_z = belt+wind*(top-belt)
                pane(root,f"quarter_front_{side}",[(front,s*(w-.046),belt),
                     (base_x,s*(w-.054),belt),(front,s*join_y,join_z)],mul(Y,s))
                root.rod("trim",(front,s*(w-.052),belt),(front,s*join_y,join_z),.025)
                pane(door,f"glass_{label}",[(a+.029,s*(w-.046),belt),(b-.022,s*(w-.046),belt),
                     (b-.022,s*join_y,join_z),(u+.02,s*tw,top)],mul(Y,s),.021,omit=2)
                # High corner of the sloped front window.
                t=(b-.022,s*join_y,join_z)
                q=(v-.011,s*tw,top)
                r0=(u+.02,s*tw,top)
                door.children[-1].face("glass",[t,q,r0],mul(Y,s))
                door.rod("trim",q,r0,.024)
                door.rod("trim",t,q,.025)
            else:
                pane(door,f"glass_{label}",[
                (a+.029,s*(w-.046),belt), (b-.029,s*(w-.046),belt),
                (v-.011,s*tw,top), (u+.02,s*tw,top)],mul(Y,s),.026)
            door.block("steel",((a+b)*.5,s*(w-.011),belt-.027),(b-a-.019,.022,.021))
            door.block("paint",(a+.175,s*(w+.024),belt-.126),(.172,.052,.03),.014)
            door.block("steel",(a+.171,s*(w-.083),belt-.113),(.133,.036,.034),.013)
            door.block("interior_leather",((a+b)*.5,s*(w-.115),-.023),(.498,.118,.066),.027)
            if row=="f":
                mirror(door,s,b-.133,w,belt+.009)
        if suv:
            pane(root,f"quarter_{side}",[(rear_base,s*(w-.046),belt),(end-.04,s*(w-.046),belt),
                 (end-.04,s*tw,top),(rear_top,s*tw,top)],mul(Y,s))
        else:
            root.face("paint",[(rear_base,s*(w-.046),belt),(end,s*(w-.046),belt),(rear_top,s*tw,top)],mul(Y,s))
        for xb, xt in [(rear_base,rear_top),(base_x,front_top)]:
            root.rod("paint",(xb,s*(w-.054),belt),(xt,s*tw,top),.042,10)
        root.rod("paint",(rear_top,s*tw,top),(front_top,s*tw,top),.044)
        root.face("trim",[(mid,s*(w-.046),belt),(jamb+.02,s*(w-.046),belt),
                          (jamb+.02,s*tw,top),(mid,s*tw,top)],mul(Y,s))
    # Closed roof cross section, dark window seals and rake-specific windscreens.
    root.block("paint",((rear_top+front_top)*.5,0,top),(front_top-rear_top+.046,2*tw,.094),.046)
    cabin.block("lining",((rear_top+front_top)*.5,0,top-.057),(front_top-rear_top,2*tw-.061,.022),.01)
    for sign,base,upper in [(1,base_x,front_top),(-1,rear_base,rear_top)]:
        glass.face("glass",[(base,-w+.054,belt),(base,w-.054,belt),
                            (upper,tw,top),(upper,-tw,top)],mul(X,sign))
        root.rod("trim",(base,-w+.054,belt),(base,w-.054,belt),.019)
        # Shallow crown with individual longitudinal shoulder creases.
        xs = [base, base+.32*(sign*l-base),sign*(l-.133),sign*l]
        if sign<0 and suv:
            xs[1]=base-.086
        rows=[]
        for x,h in zip(xs,[belt,belt+.034,belt-.005,belt-.074]):
            rows.append([(x,a*w,h-drop) for a,drop in [
                (-.974,.027),(-.81,.003),(-.73,.012),(0,0),(.73,.012),(.81,.003),(.974,.027)]])
        for a,b in zip(rows,rows[1:]):
            for k in range(len(a)-1):
                root.face("paint",[a[k],a[k+1],b[k+1],b[k]],Z)
            for k,s in [(0,-1),(-1,1)]:
                root.face("paint",[a[k],b[k],(b[k][0],s*(w-.03),belt-.103),
                                   (a[k][0],s*(w-.03),belt-.103)],mul(Y,s))
        for s in (-1,1):
            root.rod("trim",(base,s*.675,belt+.021),(base-sign*.06,s*.213,belt+.094),.009,6)
    apron(root,l,w,belt-.085,False)
    for s in (-1,1):
        # Serrated front intake blades and an inset rear reflector strip.
        for i in range(5):
            root.block("steel",(l+.026,s*(.462+i*.06),belt-.249),(.006,.009,.043))
        root.block("red",(-l-.01,s*.669,belt-.243),(.011,.217,.015))
    if suv:
        for x in (l,-l):
            root.block("steel",(x,0,bottom+.026),(.218,1.837,.163),.052)
            for y in (-.48,.48):
                root.torus("amber",(x*1.048,y,bottom+.026),Y,.044,.01,12)
    else:
        root.block("trim",(-l,0,bottom+.056),(.136,1.598,.102),.031)
        for i in range(6):
            root.block("steel",(-l-.021,-.552+i*.22,bottom+.016),(.181,.012,.051))
    for i,ax in enumerate(axles):
        for j,s in enumerate((1,-1)):
            wheel(root,2*i+j,(ax,.79*s,z-travel),r,.225,suv)
            fender=root.child(f"fender_{2*i+j}",(ax,.79*s,z))
            # Inner wheel housings close the arches without crossing the tire.
            for k in range(16):
                def at(t,d):
                    return (ax+arch*cos(t),s*d,z+arch*sin(t))
                a,b=k*pi/16,(k+1)*pi/16
                fender.face("trim",[at(a,w),at(a,.45),at(b,.45),at(b,w)],(-cos(a),0,-sin(a)))
                fender.rod("trim" if suv else "paint",at(a,w),at(b,w),.028 if suv else .016,7)
    # Footwells between the axles, flanked by two narrower underbody shields.
    cabin.block("interior_rug",(0,0,floor-.021),(2*(1.36-arch),2*w-.083,.042))
    root.block("trim",(0,0,floor-.065),(1.83,1.53,.054),.021)
    root.block("trim",(0,0,floor-.071),(l*1.97,.696,.064))
    cabin.block("interior_rug",(1.16,0,floor-.021),(.581,1.168,.042))
    for s in (-1,1):
        root.block("trim",(0,s*(w-.049),floor+.054),(1.71,.081,.198))
        cabin.block("trim",(.451,s*.46,floor+.064),(.342,.287,.142))
        cabin.block("trim",(-.589,s*.46,floor+.064),(.342,.287,.142))
    cabin.block("trim",(-.892,0,-.112),(.052,w*1.816,.589))
    cabin.block("trim",(.895,0,.11),(.059,w*1.86,.101))
    cabin.block("interior_rug",((rear_base+end)*.5,0,belt-.033),(end-rear_base,w*1.8,.046))
    for i,(x,y) in enumerate([(.48,.46),(.48,-.46),(-.60,.46),(-.60,-.46)]):
        seat(cabin,(x,y,hip),"seat_driver" if i==0 else f"seat_passenger_{i}",suv)
    instruments(root,cabin,(.48,.46,hip),(.55,.46,.611 if suv else .616),w,floor,roof,False)
    if suv:
        rack = root.child("roof_rack")
        for s in (-1,1):
            rack.rod("trim",(-1.33,s*.647,roof+.055),(.65,s*.647,roof+.055),.03)
            for x in (-1.22,.54):
                rack.block("steel",(x,s*.647,roof+.022),(.118,.079,.077),.02)
        for x in (-.99,.31):
            rack.block("trim",(x,0,roof+.086),(.062,1.496,.041),.017)
        spare=root.child("spare")
        spare.lathe("vehicle_rubber",(-l-.112,0,.136),X,[(-.109,.34),(-.075,r),(.074,r),(.109,.34),
                                                       (.109,.203),(-.109,.203)])
        spare.rod("alloy",(-l-.228,0,.136),(-l,0,.136),.204,24)
        spare.rod("trim",(-l-.242,0,.136),(-l-.216,0,.136),.079)
    return pack(root, (.108,.179,.119) if suv else (.036,.123,.246))

def bus():
    root = Node("chassis")
    cabin = root.child("interior")
    glass = root.child("glass")
    axles = (3.86,-1.28,-2.58)
    width, length, low, high, roof = 1.24, 5.85, -1.26, -.282, 1.41
    # At full bump the 505 mm wheel is centred 105 mm below the COM.
    centre, radius = -.935,.562
    root.child("cargo_socket",(-5.41,0,-.95))
    root.child("cam_hood",(5.79,0,.714))
    root.block("paint",(0,0,roof-.083),(11.696,2.462,.162),.067)
    cabin.block("lining",(0,0,1.217),(11.476,2.36,.069),.033)
    root.block("trim",(0,0,-1.356),(11.594,1.19,.109))
    cabin.block("interior_rug",(0,0,low-.037),(11.63,1.244,.074))
    for s in (1,-1):
        for i, x in enumerate(axles):
            wheel(root,2*i+(s<0),(x,s,centre-.27),.505,.33)
            fender=root.child(f"fender_{2*i+(s<0)}",(x,s,centre))
            # Wheel boxes project into the cabin beneath raised shelving.
            for j in range(16):
                def at(a,w):
                    return (x+radius*cos(a),s*w,centre+radius*sin(a))
                a,b=j*pi/16,(j+1)*pi/16
                fender.face("trim",[at(a,width),at(b,width),at(b,.604),at(a,.604)],(-cos(a),0,-sin(a)))
                fender.rod("trim",at(a,width),at(b,width),.022,6)
            cabin.block("trim",(x,s*.622,-.817),(1.163,.044,.908))
            cabin.block("interior_rug",(x,s*.909,-.338),(1.163,.589,.061))
        # Close each floor panel at the wheel housings and connect the rear vestibule.
        for a,b in [(-5.805,-3.174),(-.704,3.291),(4.428,5.813)]:
            cabin.block("interior_rug",((a+b)/2,s*.905,low-.038),(b-a,.592,.076))
        root.block("paint",(0,s*1.187,1.094),(11.62,.107,.441),.042)
        root.block("steel",(0,s*1.24,.902),(11.591,.018,.037))
        # Break the right wall at both physical doorways.
        for a,b in ([(-length,length)] if s==1 else [(-length,.264),(1.326,4.464),(5.526,length)]):
            panel(root,s,a,b,width,low,high,axles,centre,radius,bus=True)
            root.block("signal",((a+b)/2,s*1.25,-.309),(b-a,.026,.029))
            count=max(1,round((b-a)/1.44))
            for i in range(count):
                x0=a+i*(b-a)/count
                x1=a+(i+1)*(b-a)/count
                glass.face("glass",[(x0,s*1.204,high),(x1,s*1.204,high),
                                    (x1,s*1.204,.881),(x0,s*1.204,.881)],mul(Y,s))
                if i>0:
                    root.block("trim",(x0,s*1.20,.295),(.097,.078,1.209),.022)
            for x in (a+.034,b-.034):
                root.block("paint",(x,s*1.193,.294),(.067,.082,1.22))
        # Front mirror brackets reach around the leading corner.
        root.rod("trim",(5.734,s*1.19,.73),(5.91,s*1.437,.68),.025)
        root.block("trim",(5.899,s*1.439,.493),(.107,.201,.424),.047)
        root.block("mirror",(5.844,s*1.439,.493),(.009,.172,.391))
        # Window-side support rails, aisle stanchions and hand straps.
        cabin.rod("signal",(-5.592,s*.498,.892),(4.377,s*.498,.892),.021)
        for x in (-5.29,-3.48,-1.23,.108,2.16,3.981):
            cabin.rod("signal",(x,s*.498,low),(x,s*.498,1.19),.018)
            for h in (low+.015,1.178):
                cabin.rod("steel",(x,s*.498,h-.012),(x,s*.498,h+.012),.052)
        for j in range(11):
            x=3.78-j*.864
            cabin.block("vehicle_rubber",(x,s*.498,.826),(.031,.012,.151))
            cabin.torus("signal",(x,s*.498,.689),Y,.069,.009,12)
        cabin.block("lens",(0,s*.654,1.168),(10.675,.136,.033),.012)
    for name,x in [("door_fr",5.52),("door_rr",1.32)]:
        door=root.child(name,(x,-width,-.24))
        door.block("paint",(x-.525,-1.20,-.968),(1.05,.077,.584),.03)
        door.block("interior_leather",(x-.525,-1.156,-.969),(.91,.023,.397))
        door.block("paint",(x-.525,-1.20,.733),(1.05,.077,.094),.03)
        root.block("paint",(x-.525,-1.20,.828),(1.05,.077,.096))
        for u in (x-.034,x-1.016):
            door.block("trim",(u,-1.20,.014),(.067,.078,1.439),.024)
        pane(door,name.replace("door","glass"),[(x-1,-1.2,-.696),(x-.05,-1.2,-.696),
             (x-.05,-1.2,.722),(x-1,-1.2,.722)],mul(Y,-1))
        door.rod("signal",(x-.86,-1.132,-.544),(x-.86,-1.132,.284),.022)
        door.block("steel",(x-.85,-1.275,-.174),(.186,.035,.041),.016)
    # Rear gangway remains open through to the walkable exterior step.
    cabin.block("vehicle_rubber",(-6.45,0,low-.197),(1.2,1.48,.074))
    for s in (-1,1):
        cabin.block("paint",(-5.799,s*.946,-.211),(.102,.558,2.421),.046)
        for x in (-5.905,-6.994):
            cabin.rod("signal",(x,s*.699,low-.16),(x,s*.699,low+.929),.026)
        cabin.rod("signal",(-5.83,s*.699,low+.929),(-7.047,s*.699,low+.929),.026)
        cabin.block("trim",(-5.851,s*.949,-.779),(.054,.444,.34),.025)
    apron(root,5.85,width,-.924,True)
    root.block("trim",(-5.79,0,.991),(.119,1.377,.438))
    root.block("paint",(-5.791,0,1.212),(.109,1.383,.131))
    # Wide screen, header and paired wipers.
    root.block("paint",(5.71,0,.986),(.258,2.443,.449),.079)
    root.block("trim",(5.843,0,1.015),(.024,1.941,.275),.011)
    root.block("paint",(5.728,0,-.51),(.196,2.425,.428),.052)
    glass.face("glass",[(5.797,-1.18,-.336),(5.797,1.18,-.336),
                        (5.677,1.18,.837),(5.677,-1.18,.837)],X)
    for s in (-1,1):
        root.rod("trim",(5.804,s*.907,-.283),(5.759,s*.511,.407),.012)
        root.rod("trim",(5.780,s*.527,.124),(5.738,s*.462,.61),.017)
    instruments(root,cabin,(4.89,.67,-.715),(4.98,.67,-.004),width,low,roof,True)
    cabin.block("trim",(4.89,.67,low+.083),(.365,.317,.181))
    seat(cabin,(4.89,.67,-.715),"seat_driver")
    rows=[(2.47,.82),(2.47,-.82),(1.61,.82),(.75,.82),(-.11,.82),(-.11,-.82)]
    rows.extend((x,s*.82) for x in (-3.641,-4.414,-5.187) for s in (-1,1))
    for i,(x,y) in enumerate(rows,1):
        cabin.block("trim",(x+.024,y,low+.083),(.365,.317,.181))
        seat(cabin,(x,y,-.715),f"seat_passenger_{i}" if i<=3 else f"bench_{i}",True)
    # Passenger-side ventilation banks and horizontal end reflectors.
    for i in range(8):
        root.block("trim",(-4.423,-1.258,-.43-i*.063),(1.226,.018,.041))
    for i in (-1,1):
        root.block("signal",(-5.859,i*.947,-1.045),(.024,.351,.056))
    # Twin roof condenser packs with individual louvres.
    for x in (-2.909,2.35):
        root.block("lining",(x,0,1.504),(2.091,1.771,.23),.088)
        for j in range(19):
            root.block("trim",(x-.731+j*.081,0,1.622),(.042,1.445,.017))
    return pack(root,(.061,.339,.342))


def bake(verify):
    results = {"electric_sedan.glb":car(False),"trail_suv.glb":car(True),"city_bus.glb":bus()}
    manifest = "".join(f"{sha256(data).hexdigest()}  {name}\n" for name,data in results.items())
    results["SHA256SUMS"] = manifest.encode()
    if verify:
        for name,data in results.items():
            if (DEST/name).read_bytes()!=data:
                raise ValueError(f"non-reproducible vehicle: {name}")
    else:
        DEST.mkdir(parents=True,exist_ok=True)
        for name,data in results.items():
            part = DEST/(name+".tmp")
            part.write_bytes(data)
            part.replace(DEST/name)
    print(manifest,end="")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify",action="store_true",help="rebuild in memory and compare exact bytes")
    bake(parser.parse_args().verify)
