// Rotate into the equatorial inertial frame of environment/weather.cpp.
// Stars depend on direction and sidereal time, never on screen coordinates.
vec3 celestialDirection(vec3 ray) {
    vec3 pole=scene.starBasis.xyz;
    vec3 z=normalize(cross(scene.lightDirection.xyz,pole));
    vec3 x=cross(pole,z);
    float lon=tau*fract(scene.starBasis.w/(365.25*24.));
    float a=atan(.91748*sin(lon),cos(lon));
    return vec3(dot(ray,x*cos(a)+z*sin(a)),dot(ray,pole),dot(ray,-x*sin(a)+z*cos(a)));
}
vec3 stars(vec3 r,float city) {
    float latitude=dot(r,normalize(vec3(-.864,.456,.217)));
    float dust=airNoise(r*9.)+.5*airNoise(r*27.)+.27*airNoise(r*95.);
    float band=exp(-24.*latitude*latitude)*smoothstep(.48,1.32,dust);
    float lane=latitude+.09*(airNoise(r*17.)-.5);
    vec3 color=vec3(.017,.023,.045)*band*(1.-.68*exp(-480.*lane*lane));
    for(int i=0;i<2;++i) {
        vec3 p=r*(i==0 ? 114. : 208.);
        vec3 cell=floor(p);
        float seed=airHash(cell);
        if(seed<.955-.09*band) continue;
        vec3 offset=.16+.68*fract(vec3(113.,47.,217.)*seed);
        vec3 delta=fract(p)-offset;
        float power=fract(941.*seed);
        float flux=exp(-dot(delta,delta)*(i==0 ? 48. : 23.))*(.105+2.5*pow(power,9.));
        color+=mix(vec3(.63,.76,1.),vec3(1.,.85,.63),fract(173.*seed))*flux;
    }
    // One short luminous trail during a small fraction of each interval.
    float t=scene.starBasis.w/43.;
    float age=fract(t)*43.;
    if(age<.72) {
        float a=tau*airHash(vec3(floor(t),17,3));
        vec3 head=normalize(vec3(cos(a),.64,sin(a)));
        vec3 along=vec3(-sin(a),0.,cos(a));
        vec3 d=r-head;
        float trail=age*.49-dot(d,along);
        float width=dot(d,cross(head,along));
        color+=vec3(.8,.9,1.)*(1.-smoothstep(.0,.12,abs(trail)))*step(0.,trail)
              *smoothstep(.94,1.,dot(r,head))*exp(-width*width*560000.)*sin(age*4.36);
    }
    return color*exp(-3.8*city)*(1.-.78*smoothstep(80.,350.,eyeHeight()));
}

// Emissive sheets follow magnetic latitude. Integrating radial filaments
// through the oval gives the edge-on folds and their changing parallax.
vec3 aurora(vec3 ray,float limit) {
    if(scene.fog.w==0.) return vec3(0.);
    vec2 shell=shellRange(dot(eyeRadius(),ray),94.,185.,limit);
    if(shell.y<=shell.x) return vec3(0.);
    mat3 axes=planetAxes();
    vec3 origin=axes*eyeRadius(), v=axes*ray;
    vec3 emission=vec3(0.);
    const int count=48;
    float time=scene.starBasis.w;
    for(int i=0;i<count;++i) {
        float d=mix(shell.x,shell.y,(float(i)+.5)/float(count));
        vec3 p=origin+d*v;
        vec3 up=normalize(p);
        float night=1.-smoothstep(-.26,-.06,dot(up,axes*scene.lightDirection.xyz));
        float oval=smoothstep(.83,.91,abs(up.y))*(1.-smoothstep(.975,.994,abs(up.y)));
        if(night*oval==0.) continue;
        float h=(length(p)-planetRadius()-94.)/91.;
        float angle=atan(up.z,up.x);
        float wave=1.85*sin(angle*21.+.17*time)+.78*sin(59.*angle-.24*time);
        float fold=(abs(up.y)-.937)*450.+wave+.37*sin(118.*angle+.32*time);
        float stream=exp(-fold*fold*1.7)+.53*exp(-pow(abs(fold-2.9-.6*wave),2.)*1.3)
                    +.24*exp(-pow(abs(fold+2.2),2.));
        float filament=.12+1.55*pow(airNoise(950.*up+time*.55),1.6);
        vec3 tint=mix(vec3(.032,1.,.47),vec3(.86,.123,1.27),smoothstep(.19,.64,h));
        emission+=tint*stream*filament*night*oval*smoothstep(.0,.09,h)*exp(-1.72*h);
    }
    return emission*scene.fog.w*(2.15/float(count));
}

vec3 celestial(vec3 ray) {
    vec3 sun=scene.lightDirection.xyz, moon=scene.moonDirection.xyz;
    float local=exp(-max(0.,eyeHeight())/14.);
    float night=1.-(1.-smoothstep(8.,95.,eyeHeight()))*smoothstep(-.17,.005,dot(sun,scene.sky.xyz));
    vec3 color=vec3(.00055,.00084,.0018);
    if(night>.001) color+=night*stars(celestialDirection(ray),aerosols().y*local);
    float solar=length(ray-sun)/.004625;
    if(solar<1.18) {
        float limb=.36+.64*sqrt(max(0.,1.-solar*solar));
        color+=vec3(110.,102.,92.)*limb*(1.-smoothstep(.84,1.18,solar));
    }
    float lunar=length(ray-moon)/.00454;
    color+=vec3(.12,.17,.25)*scene.moonDirection.w*local*exp(-.18*lunar)*night;
    if(lunar<1.19) {
        vec3 tangent=(ray-dot(ray,moon)*moon)/.00454;
        vec3 normal=tangent-moon*sqrt(max(0.,1.-dot(tangent,tangent)));
        float maria=.68+.32*smoothstep(.24,.72,airNoise(normal*3.7));
        vec3 disc=vec3(3.8,3.68,3.46)*maria*max(0.,dot(normal,sun))+.012;
        color=mix(disc,color,smoothstep(.84,1.19,lunar));
    }
    return color;
}
