// One expanding wave packet per impact. Limit the radius to the free
// space in the cell and fade the slope when the rings become subpixel.
vec2 dropSlope(vec2 p,float pixel) {
    vec2 q=p*1.86, cell=floor(q);
    vec2 d=fract(q)-.5-.32*(vec2(cellHash(cell),cellHash(cell+93.))-.5);
    float age=fract(weatherSeconds()*1.76+cellHash(cell+48.));
    float r=length(d), offset=r-.33*age;
    float ring=sin(offset*88.)*exp(-270.*offset*offset);
    float fade=smoothstep(.0,.16,age)*(1.-smoothstep(.48,1.,age))
              *(1.-smoothstep(.28,.34,r))*resolved(pixel*24.);
    return d/max(.001,r)*(ring*fade);
}

// Approximate small hailstones with a shaded spherical cap, conserving
// projected area while the radius drops below one pixel.
float hailStones(inout vec3 N,vec2 p,mat3 basis,float pixel,float cover) {
    vec2 q=p*5.8, cell=floor(q);
    vec2 d=fract(q)-.5-.66*(vec2(cellHash(cell),cellHash(cell+81.))-.5);
    float r=.052+.095*cellHash(cell+222.);
    float edge=.009+min(.28,pixel*2.9);
    float cap=1.-smoothstep(r-edge,r+edge,length(d));
    cap*=min(1.,r*r/(edge*edge))*resolved(pixel*4.)*step(cellHash(cell+26.),cover);
    N=unitVector(mix(N,basis*vec3(.8*d/r,1.),cap));
    return cap;
}

struct Deposit {
    float mirror;
    float powder;
    float glint;
};

// Only outdoor standard meshes call this. The fitted Interior and Glass
// materials use the independent home shader, even with the camera outside.
Deposit weatherSurface(inout Surface s,inout vec3 N,vec3 geom,vec3 V,vec3 pos,
                       int tag,float pixel,bool plant,bool roof) {
    vec2 waterSnow=unpackUnorm4x8(uint(scene.weatherSurface.x)).xy;
    vec2 frostHail=unpackUnorm4x8(uint(scene.weatherSurface.y)).xy;
    float wet=waterSnow.x, snow=waterSnow.y;
    float frost=frostHail.x, hail=frostHail.y;
    vec3 up=scene.sky.xyz;
    float slope=clamp(dot(geom,up),0.,1.);
    bool road=tag==11 || tag==12 || tag==16;
    bool stone=tag==13 || tag==14;
    bool grass=tag==15;
    bool car=tag==9 || tag==10;
    // Align the detail field across asphalt and painted markings. The
    // dominant tangent in the walk frame is +X, including at road joins.
    vec3 u=unitVector(cross(abs(up.y)<.9 ? vec3(0,1,0) : vec3(0,0,1),up));
    vec3 v=cross(up,u);
    mat3 basis=mat3(u,v,up);
    vec2 p=vec2(dot(pos,u),dot(pos,v));
    float level=smoothstep(.984,.999,slope);
    float patchiness=octave(p,.65,pixel)+.39*octave(p,2.8,pixel)+.15*octave(p,11.,pixel);
    float mirror=0.;
    float ice=scene.weatherMotion.z;
    if (wet>0. || ice>0.) {
        float absorb=road ? .59 : stone ? .38 : car ? .06 : .24;
        s.albedo*=1.-wet*absorb*(.89+.20*patchiness);
        s.rough=mix(s.rough,min(s.rough,road ? .18 : stone ? .37 : .46),wet);
        if ((road || stone) && level>0.) {
            float basin=patchiness+.48*(wet-1.);
            float pool=road ? smoothstep(-.03,.10,basin)*wet : 0.;
            float film=level*max(ice,pool);
            mirror=level*max(ice,wet)*mix(road ? .095 : .027,.93,film);
            s.albedo*=1.-.37*film;
            s.rough=mix(s.rough,mix(.095,.052,ice),film);
            s.f0=mix(s.f0,vec3(.021),film);
            vec2 slopeNoise=.005*slopeField(p*4.,pixel*4.);
            if (ice>0.) slopeNoise+=.009*ice*slopeField(p*37.,pixel*37.);
            if (film>0. && scene.weatherMotion.y>0.) {
                float impacts=smoothstep(0.,17.,scene.weatherMotion.y)*(1.-ice);
                slopeNoise+=.044*impacts*(dropSlope(p,pixel)+dropSlope(p+251.3,pixel));
            }
            N=unitVector(mix(N,basis*vec3(slopeNoise,1.),film));
        }
    }
    float powder=0., glint=0.;
    if (snow>0. || frost>0.) {
        float flecks=grain(pos,32.,pixel)+.48*grain(pos,128.,pixel);
        float broken=patchiness+.62*flecks;
        float collection=smoothstep(.19,.89,slope+.23*broken);
        if (plant) collection=max(collection,.39*smoothstep(.22,.94,texCoord.y));
        float depth=clamp(snow+min(snow,.31)*broken,0.,1.);
        float mantle=collection*smoothstep(.0,.87,depth);
        float capture=grass || roof || tag==13 ? .76 : road ? .13 : .39;
        float rim=capture*slope;
        if (tag==19) rim=.26+.55*slope;
        if (plant) rim=.78*smoothstep(.28,.98,texCoord.y);
        if (tag==10) {
            vec2 edge=min(texCoord,1.-texCoord);
            rim=.82*(1.-smoothstep(.0,.085+.038*broken,min(edge.x,edge.y)));
        }
        float crystal=frost*clamp(rim*(1.+.93*broken),0.,1.);
        powder=mix(crystal,1.,mantle);
        s.albedo=mix(s.albedo,vec3(.79,.865,.94)*(.97+.12*flecks+.07*patchiness),powder);
        s.rough=mix(s.rough,mix(.57,.89,mantle),powder);
        s.metal*=1.-powder;
        s.f0=mix(s.f0,vec3(.025),powder);
        vec2 drift=.039*slopeField(p*1.9,pixel*1.9)+.051*slopeField(p*29.,pixel*29.);
        N=unitVector(mix(N,geom+u*drift.x+v*drift.y,mantle));
        glint=powder*smoothstep(.37,.59,flecks+.035*dot(N,V));
    }
    if (hail>0. && level>0. && (road || stone || grass)) {
        float cap=hailStones(N,p,basis,pixel,level*hail);
        s.albedo=mix(s.albedo,vec3(.72,.81,.92),cap);
        s.rough=mix(s.rough,.29,cap);
        mirror*=1.-cap;
    }
    return Deposit(mirror*(1.-powder),powder,glint);
}
