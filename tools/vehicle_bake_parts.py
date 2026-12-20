"""Cabin equipment and articulated wheel assemblies, all measurements in metres."""
from math import cos, sin, pi

from vehicle_bake_geometry import X, Y, Z, add, mul, ring


def wheel(root, i, c, radius, width, offroad=False):
    side = 1 if c[1] > 0 else -1
    axle = mul(Y,side)
    def p(offset):
        return add(c,mul(axle,offset))
    r, w = radius, width*.5
    wheel = root.child(f"wheel_{i}",c)
    roll = wheel.child(f"roll_{i}",c)
    tire = roll.child(f"tire_{i}",c)
    rim = r*(.54 if offroad else .61)
    tire.lathe("vehicle_rubber",c,axle,[
        (-w*.78,r), (w*.78,r), (w*.95,r*.94), (w,r*.82), (w*.94,rim),
        (-w*.94,rim), (-w,r*.82), (-w*.95,r*.94)])
    # Raised sidewall lettering bands, tread ribs and shoulder blocks.
    for rad in (.74*r,.88*r):
        tire.torus("vehicle_rubber",p(.976*w),axle,rad,.004,24)
    if offroad:
        for j,(a,b) in enumerate(ring(32)):
            n = (a,0,b)
            tire.block("vehicle_rubber",add(p((1 if j%2 else -1)*.71*w),mul(n,r*.965)),
                       (.09*r,.33*w,.066*r),axes=((b,0,-a),Y,n))
    else:
        for d in (-.51,0,.51):
            tire.torus("trim",p(d*w),axle,r-.003,.0035,24)
    roll.lathe("alloy",c,axle,[(-w*.99,rim),(w*.99,rim),(w,rim-.017),(-w,rim-.017)])
    roll.rod("steel",p(.37*w),p(.87*w),rim*.32,16)
    for a,b in ring(6 if offroad else 10):
        radial = (a,0,b)
        roll.block("alloy",add(p(.85*w),mul(radial,.61*rim)),(.71*rim,.18*w,.14*rim),
                   axes=(radial,Y,(-b,0,a)))
    for a,b in ring(5):
        off = (.21*rim*a,0,.21*rim*b)
        roll.rod("alloy",add(p(.87*w),off),add(p(w),off),.009,6)
    disc = roll.child(f"disc_{i}",c)
    disc.rod("steel",p(.31*w),p(.44*w),rim*.73,24)
    hub = wheel.child(f"hub_{i}",c)
    hub.rod("steel",p(-.95*w),p(.31*w),rim*.28,12)
    caliper = wheel.child(f"caliper_{i}",c)
    caliper.block("red",add(p(.38*w),(-.68*rim,0,0)),(.25*rim,.42*w,.53*rim),.009)


def seat(interior, c, name, fabric=False):
    """Reference at the seated hip. Rear of cushion toward -X."""
    n = interior.child(name,c)
    def b(mat, xyz, dims, bevel=0):
        n.block(mat,add(c,xyz),dims,bevel)
    mat = "interior_linen" if fabric else "interior_leather"
    b("trim",(.035,0,-.265),(.35,.31,.26))
    b(mat,(.095,0,-.125),(.48,.475,.13),.058)
    b(mat,(-.158,0,.216),(.135,.46,.63),.058)
    for side in (1,-1):
        b(mat,(-.105,side*.214,.205),(.145,.078,.47),.037)
        b(mat,(.1,side*.208,-.067),(.441,.078,.084),.033)
        n.rod("steel",add(c,(-.16,side*.081,.48)),add(c,(-.16,side*.081,.61)),.009,6)
    b(mat,(-.157,0,.642),(.136,.302,.184),.051)
    for z in (.09,.18,.27,.36):
        b("trim",(-.089,0,z),(.004,.318,.004))
    b("trim",(.02,-.249,-.047),(.054,.032,.095))
    b("red",(.02,-.249,.002),(.044,.023,.009))


def instruments(root, cabin, hip, eye, width, floor, roof, bus):
    x,y,z = hip
    root.child("cam_cockpit",eye)
    dash = cabin.child("dashboard")
    panel = x+.55
    dash.block("vehicle_rubber",(panel+.036,0,z+.299),(.113,1.82*width,.219),.052)
    dash.block("steel",(panel-.018,0,z+.35),(.018,1.77*width,.021))
    dash.block("trim",(panel+.015,y,z+.482),(.22,.443,.118),.038)
    for side in (-1,1):
        dash.block("trim",(panel-.023,side*.771*width,z+.395),(.021,.18,.059))
        for h in range(3):
            dash.block("alloy",(panel-.035,side*.771*width,z+.38+h*.016),(.009,.165,.004))
    def screen(name,w,h,lateral,height):
        c=(panel-.10,lateral,z+height)
        dash.block("trim",add(c,(.016,0,0)),(.03,w+.036,h+.036),.012)
        child=dash.child(name,c)
        child.face("screen",[add(c,(0,a*w*.5,b*h*.5)) for a,b in [(1,-1),(-1,-1),(-1,1),(1,1)]],
                   screen=True)
    screen("screen_dash",.348,.109,y,.448)
    screen("screen_center",.366,.194,.10 if bus else 0,.39)
    pivot = (x+.383,y,z+.306)
    dash.rod("trim",add(pivot,(.016,0,0)),(panel+.017,y,z+.202),.049,12)
    wheel = cabin.child("steering_wheel",pivot)
    wheel.torus("interior_leather",pivot,X,.174,.018,40)
    wheel.block("trim",pivot,(.076,.142,.105),.031)
    for ang in (-pi/2,0,pi):
        wheel.rod("steel",pivot,add(pivot,(0,.175*cos(ang),.175*sin(ang))),.015)
    for side in (-1,1):
        wheel.block("vehicle_rubber",add(pivot,(-.008,.09*side,0)),(.039,.05,.039),.009)
        dash.rod("trim",add(pivot,(.07,0,-.014)),add(pivot,(.056,.151*side,.042)),.011)
        if not bus:
            cabin.block("lining",(x+.139,side*.367,roof-.068),(.159,.33,.027),.012)
    for d, w in [(-.144,.067),(.029,.105)]:
        dash.rod("steel",(x+.768,y+d,floor+.038),(x+.734,y+d,floor+.146),.014)
        dash.block("vehicle_rubber",(x+.73,y+d,floor+.14),(.031,w,.092),.011)
    # Short stalk and reflective inner mirror.
    h = roof-(.15 if not bus else .29)
    cabin.rod("trim",(x+.231,0,roof-.032),(x+.238,0,h),.014)
    cabin.block("trim",(x+.238,0,h),(.042,.225,.074),.016)
    cabin.block("mirror",(x+.215,0,h),(.009,.209,.063),.004)
    base = y-.426 if bus else 0
    cabin.block("trim",(x+.09,base,(z+floor)*.5),(.81,.249,z-floor),.052)
    cabin.block("interior_leather",(x-.153,base,z+.057),(.31,.236,.147),.044)
    cabin.block("steel",(x+.32,base,z+.012),(.199,.21,.027),.008)
    cabin.rod("trim",(x+.32,base,z+.023),(x+.32,base,z+.095),.031,16)
    cabin.rod("alloy",(x+.32,base,z+.092),(x+.32,base,z+.116),.042,16)
    for u in (.067,.158):
        c=(x+u,base,z+.005)
        cabin.torus("steel",c,Z,.041,.005,18)
        cabin.rod("vehicle_rubber",add(c,(0,0,-.009)),c,.038,16)


def lamps(root, length, width, deck, bus):
    for i, label in [(1,"l"),(-1,"r")]:
        for group, sign, mat, y, h in [
            ("head",1,"lens",.686,.0),("turn",1,"amber",.886,0),
            ("brake",-1,"red",.701,.021),("reverse",-1,"lens",.71,-.047)]:
            w = width*(.105 if group=="turn" else .263)
            height = .103 if bus else .052
            c=(sign*(length+.006),i*y*width,deck+h*(2 if bus else 1))
            lamp = root.child(f"light_{group}_{label}",c)
            lamp.block(mat,c,(.033,w,height),.014)
            if group=="turn":
                lamp.block(mat,(-length-.006,c[1],deck),(.033,w,height),.014)
        for sign in (-1,1):
            root.block("trim",(sign*(length-.035),i*.721*width,deck),(.06,.47*width,.26 if bus else .15),.023)
