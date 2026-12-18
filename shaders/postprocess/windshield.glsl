// Distances in metres along the raked pane, +y toward the roof. Both
// blades follow a crank. Invert its stroke to find the time since this
// piece of glass last crossed the rubber on either half of the cycle.
float wiper(vec2 p,float reach,float pixel,inout float age,inout vec3 color) {
    float phase=scene.cockpitWeather.z;
    float hz=scene.cockpitWeather.y;
    float low=.053, span=1.67;
    float angle=low+span*(.5-.5*cos(tau*phase));
    vec2 arm=vec2(cos(angle),sin(angle));
    float r=length(p);
    float polar=atan(p.y,p.x);
    if (hz>0. && polar>=low && polar<=low+span && r>.15 && r<reach) {
        float crossing=acos(clamp(1.-2.*(polar-low)/span,-1.,1.))/tau;
        age=min(age,min(fract(phase-crossing),fract(phase+crossing))/hz);
    }
    // Spring arm behind the wider blade, metal spine and knuckle.
    float s=dot(p,arm), d=dot(p,vec2(-arm.y,arm.x));
    float joint=.5*(reach+.15);
    float rubber=max(abs(d)-.007,max(.15-s,s-reach));
    float stem=max(abs(d-.012*sin(3.14159*s/joint))-.005,max(-s,s-joint));
    float mount=length(vec2(s-joint,d)*vec2(.65,1.))-.014;
    float mask=1.-smoothstep(-pixel,pixel,min(mount,min(rubber,stem)));
    float rim=1.-smoothstep(pixel,2.*pixel,abs(d-.004));
    float light=.08+.92*smoothstep(-.1,.21,scene.lightDirection.z);
    color=mix(color,light*vec3(.008,.011,.014)*(1.+2.8*rim+float(mount<0.)),mask);
    return mask;
}

// Spherical caps on jittered cells. Large drops stretch under gravity
// and relative airflow, leaving a narrow, tapering rivulet.
vec3 glassDrops(vec2 p,float spacing,float seed,float filmWater,float pixel,bool moving) {
    float travel=scene.cockpitWeather.w;
    float flow=scene.cockpitWeather.x-round(scene.cockpitWeather.x);
    vec2 grid=vec2(spacing,moving ? .08 : spacing);
    float lane=floor(p.x/spacing);
    float time=weatherSeconds();
    if (moving) p.y-=travel*(.6+.8*airHash(vec3(lane,seed,3)));
    vec2 cell=floor(p/grid);
    float chance=airHash(vec3(cell,seed));
    float cycle=fract(time*(.23+.28*chance)+airHash(vec3(cell,seed+1.)));
    float size=mix(.088,.207,airHash(vec3(cell,seed+2.)));
    vec2 jitter=vec2(airHash(vec3(cell,seed+3.)),airHash(vec3(cell,seed+4.)));
    vec2 q=(fract(p/grid)-.5-(jitter-.5)*(moving ? vec2(.48,.12) : vec2(.48)))*grid;
    float growth=smoothstep(.0,.1,cycle)*(1.-smoothstep(.88,1.,cycle));
    float wet=smoothstep(chance,chance+.15,filmWater)*growth;
    float radius=spacing*size*sqrt(wet);
    if(moving) {
        q.x+=.0008*sin(145.*q.y+tau*chance);
        float wake=max(0.,-sign(flow)*q.y);
        radius*=mix(1.,.23, smoothstep(.0,.012,wake))*(1.-smoothstep(.016,.032,wake));
        q.y=(q.y+sign(flow)*min(.031,wake))/(1.1+4.*abs(flow));
    }
    float edge=length(q);
    float mask=(1.-smoothstep(radius-pixel,radius+pixel,edge))*smoothstep(0.,pixel,radius);
    return vec3(q/max(radius,pixel),mask);
}

vec3 windshield(vec3 base,vec2 ray,float z,Lens lens,vec2 screen) {
    // Intersect the driver ray with the front pane of the compact or
    // trail body, including the forward bow between waist and roof.
    bool trail=scene.cockpitWeather.x>1.5;
    float bottom=trail ? 1.161 : .891, rise=trail ? .577 : .443;
    float run=trail ? .614 : .705, height=trail ? .352 : .235;
    float denominator=rise-run*ray.y;
    if(denominator<=0.) return base;
    float t=(height-bottom*ray.y)/denominator;
    if(t<=0. || t>=1.) return base;
    float depth=bottom-run*t+.0705*sin(3.14159*t);
    vec2 p=vec2(ray.x*depth-.30,t*length(vec2(run,rise)));
    if(abs(p.x)>(trail ? .71 : .65)-.13*t || z<depth-.012) return base;
    float pixel=lens.pitch.y*depth;
    float age=60.;
    vec3 blade=base;
    float mask=wiper(p-vec2(-.43,.039),.672,pixel,age,blade);
    mask=max(mask,wiper(p-vec2(.055,.032),.542,pixel,age,blade));
    float rate=scene.weatherMotion.y;
    if(rate<=0. || mask>.999) return blade;
    // Independent impacts refill the swept area as a Poisson process.
    float water=(1.-exp(-age*rate*.046))*min(1.,sqrt(rate/11.));
    vec3 drop=glassDrops(p,.010,11.,water,pixel,false);
    vec3 bead=glassDrops(p,.023,20.,water,pixel,false);
    vec3 runnel=glassDrops(p,.019,30.,water*.66,pixel,true);
    if(bead.z>drop.z) drop=bead;
    if(runnel.z>drop.z) drop=runnel;
    if(drop.z<=0.) return blade;
    // Trace through a curved water-air interface into the filtered HDR
    // scene. Keep the already resolved background outside the cap.
    vec2 slope=.83*drop.xy;
    vec3 n=normalize(vec3(slope,-sqrt(max(.01,1.-dot(slope,slope)))));
    vec3 bent=refract(vec3(0,0,1),n,1./1.333);
    vec2 uv=gl_FragCoord.xy/screen+.13*bent.xy/(lens.pitch*screen);
    vec4 sampleHDR=textureLod(hdrImage,uv,0.);
    vec3 radiance=composite(sampleHDR,scene.fog.rgb);
    float spec=pow(max(0.,dot(n,normalize(vec3(-.28,-.47,-.82)))),28.);
    float rim=smoothstep(.31,.77,dot(n.xy,n.xy));
    float sky=.08+.92*smoothstep(-.15,.2,scene.lightDirection.z);
    vec3 lensColor=film(radiance*(.92-.7*rim)+sky*vec3(.81,.91,1.)*(1.48*spec+.11*rim));
    return mix(blade,lensColor,.91*drop.z*(1.-mask));
}
