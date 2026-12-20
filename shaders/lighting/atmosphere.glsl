// All ray distances here are in km. Extinction matches environment/atmosphere.hpp.
const vec3 airRayleigh = vec3(.005802,.013558,.0331);
const vec3 airOzone = vec3(.000650,.001881,.000085);
const float airMie = .00444;
const float tau = 6.283185307;
float planetRadius() { return .001*scene.windPlanet.w; }
float eyeHeight() { return .001*scene.sunColor.w; }
vec3 eyeRadius() { return (planetRadius()+eyeHeight())*scene.sky.xyz; }
bool planetary() { return scene.windPlanet.w>0.; }
vec2 aerosols() { return unpackUnorm4x8(uint(scene.weatherSurface.z)).xy; }
bool sheltered() { return scene.weatherSurface.z>=65536.; }
bool cloudFree() { return scene.sky.w<.03 && scene.cloudParams.z<.03; }
float hg(float mu,float g) {
    float d=1.+g*g-2.*g*mu;
    return (1.-g*g)/(d*sqrt(d));
}

// Recover planet axes from the sun's hour angle and rotation pole. This
// rotation also maps surveyed local directions back to the flight frame.
mat3 planetAxes() {
    vec3 pole=scene.starBasis.xyz;
    vec3 z=normalize(cross(scene.lightDirection.xyz,pole));
    vec3 x=cross(pole,z);
    float a=tau*fract(scene.starBasis.w/24.);
    return transpose(mat3(x*cos(a)-z*sin(a),pole,x*sin(a)+z*cos(a)));
}
float airHash(vec3 p) {
    uvec3 q=uvec3(ivec3(p))*uvec3(1597334677u,3812015801u,2798796415u);
    uint h=(q.x^q.y^q.z)*2246822519u;
    return float(h^(h>>16))*(1./4294967296.);
}
float airNoise(vec3 p) {
    vec3 g=floor(p), w=fract(p);
    w=w*w*(3.-2.*w);
    vec2 v;
    for(int i=0;i<2;++i) {
        vec3 a=g+vec3(0,0,i);
        v[i]=mix(mix(airHash(a),airHash(a+vec3(1,0,0)),w.x),
                 mix(airHash(a+vec3(0,1,0)),airHash(a+vec3(1,1,0)),w.x),w.y);
    }
    return mix(v.x,v.y,w.z);
}

// First contiguous visible interval of a spherical shell. Factoring
// r^2-R^2 keeps a metre of eye height significant at planetary radii.
vec2 airRoots(float b,float h) {
    float d=b*b+(h-eyeHeight())*(2.*planetRadius()+h+eyeHeight());
    if(d<0.) return vec2(-1.);
    return -b+vec2(-1.,1.)*sqrt(d);
}
vec2 shellRange(float b,float inner,float outer,float end) {
    vec2 a=airRoots(b,outer), c=airRoots(b,inner);
    vec2 s=vec2(max(0.,a.x),min(end,a.y));
    if(c.x>s.x) s.y=min(s.y,c.x);
    else if(c.y>s.x) s.x=c.y;
    return s;
}

// Curved exponential slant column approximation with a finite tangent
// limit. The negative branch includes the path down to the tangent.
float slant(float h,float mu,float scale) {
    float curvature=scale/(planetRadius()+h);
    float m=abs(mu);
    float column=scale*exp(-h/scale)*2./(m+sqrt(m*m+2.55*curvature));
    if(mu>=0.) return column;
    float tangent=max(0.,(planetRadius()+h)*sqrt(max(0.,1.-mu*mu))-planetRadius());
    return max(column,2.*scale*exp(-tangent/scale)*sqrt(1.5708/curvature)-column);
}
vec3 sunPath(float h,float mu) {
    float horizon=-sqrt(max(0.,h*(2.*planetRadius()+h)))/(planetRadius()+h);
    float lit=smoothstep(horizon-.00465,horizon+.00465,mu);
    if(lit<=0.) return vec3(0.);
    float ozone=15.*(1.-smoothstep(10.,40.,h))/sqrt(mu*mu+.0075);
    return lit*exp(-airRayleigh*slant(h,mu,8.)-airMie*scene.fogLightning.w*slant(h,mu,1.2)
                   -airOzone*ozone);
}

#include "lighting/clouds.glsl"

// Prefiltered sky lobes. Use the same optical column and cloud field as
// the view march, without repeating that march on every rough surface.
vec3 sampleSkyReflection(vec3 R,vec3 up,vec3 sun,float rough) {
    float h=max(0.,dot(R,up)), mu=clamp(dot(R,sun),-1.,1.);
    float day=smoothstep(-.14,.32,dot(up,sun));
    vec3 T=exp(-airRayleigh*slant(0.,h,8.));
    vec3 sky=(1.-T)*vec3(1.38,1.74,2.26)*(.78+.48*mu*mu)*day;
    sky+=scene.fog.rgb*(.13+.55*exp(-h*5.));
    float cover=cloudFree() ? 0. : scene.sky.w;
    if(!cloudFree() && rough<.56) {
        vec3 p=planetAxes()*(eyeRadius()+R*(2.1/max(h,.06))-.001*scene.windPlanet.xyz*scene.starBasis.w);
        cover=mix(coverageAt(p),cover,smoothstep(.05,.56,rough));
    }
    float twilight=1.-smoothstep(.03,.23,abs(dot(up,sun)));
    vec3 cloudColor=scene.fog.rgb*(1.6-scene.cloudParams.y);
    cloudColor+=vec3(.84,.245,.095)*twilight*smoothstep(-.13,.035,dot(up,sun))*(.5+.5*mu);
    sky=mix(sky,cloudColor,cover);
    sky+=vec3(.011,.022,.054)*(1.-day)*(.55+.45*h);
    float moon=max(0.,dot(scene.moonDirection.xyz,R));
    sky+=vec3(.12,.18,.33)*scene.moonDirection.w*pow(moon,48.)*(1.-cover)*(1.-day);
    sky+=scene.sunColor.rgb*day*pow(max(0.,mu),18.)*(1.-cover)*.72;
    return mix(sky,scene.fog.rgb,.82*aerosols().x);
}

// Integrate a surface aerosol layer analytically over a finite sloping
// segment. Anchor the deck at the local ground in a surveyed district.
float fogOpacity(float metres,float slope,float startHeight) {
    float scale=scene.fogLightning.y;
    float z0=max(0.,startHeight), z1=max(0.,startHeight+metres*slope);
    float k=abs(z1-z0)/scale;
    float mean=exp(-min(z0,z1)/scale)*(k<.001 ? 1.-.5*k : (1.-exp(-k))/k);
    return 1.-exp(-metres*mean*scene.fogLightning.x);
}
vec3 underwaterRadiance(vec3 ray, vec3 radiance, float metres) {
    float depth = -scene.weatherSurface.w;
    float up = dot(scene.sky.xyz,ray);
    float daylight = smoothstep(-.12,.45,dot(scene.sky.xyz,scene.lightDirection.xyz));
    vec3 scatter = mix(vec3(.002,.048,.072),vec3(.085,.36,.42),smoothstep(-.55,1.,up));
    vec3 transmittance = exp(-vec3(.42,.149,.115)*metres);
    return mix(scatter * (.12+daylight),radiance,transmittance) * exp(-.065*depth);
}

vec3 applyAerialAndFog(vec3 color,vec3 ray,float distanceKm) {
    float slope=dot(ray,scene.sky.xyz);
    float height=scene.weatherSurface.w;
    float opacity=fogOpacity(distanceKm*1000.,slope,height);
    float glare=pow(max(0.,dot(ray,scene.lightDirection.xyz)),8.);
    float dust=aerosols().x;
    float dense=smoothstep(.002,.015,scene.fogLightning.x);
    vec3 mist=scene.fog.rgb*(1.+.32*glare+dense*slope*(.25+.65*dust));
    return mix(color,mist,opacity);
}

#ifdef OMG_SKY_PASS
#include "lighting/celestial.glsl"

struct AirSample { vec3 light; vec3 transmission; };
AirSample integrateAir(vec3 ray,vec2 span) {
    vec3 sun=scene.lightDirection.xyz;
    float mu=clamp(dot(ray,sun),-1.,1.);
    float phaseR=.75*(1.+mu*mu), phaseM=.90*hg(mu,.79);
    vec3 scattering=vec3(0.), T=vec3(1.);
    vec3 origin=eyeRadius();
    // Quadratic spacing towards the denser end, uniform on grazing chords.
    float warp=clamp(dot(origin+ray*(.5*(span.x+span.y)),ray)/760.,-1.,1.);
    const int samples=16;
    float a=span.x;
    for(int i=1;i<=samples;++i) {
        float f=float(i)/float(samples);
        float b=mix(span.x,span.y,f-warp*f*(1.-f));
        vec3 p=origin+ray*(.5*(a+b));
        float r=length(p), h=max(0.,r-planetRadius());
        float solar=dot(p,sun)/r;
        vec3 R=airRayleigh*exp(-h/8.);
        float M=airMie*scene.fogLightning.w*exp(-h/1.2);
        vec3 ozone=airOzone*max(0.,1.-abs(h-25.)/15.);
        vec3 extinction=R+M+ozone;
        vec3 stepT=exp(-extinction*(b-a));
        vec3 direct=sunPath(h,solar);
        // Approximate diffuse second order, including residual illumination
        // of the upper atmosphere when the surface is in planetary shadow.
        vec3 fill=vec3(.088,.145,.25)*smoothstep(-.18,.24,solar);
        vec3 source=direct*(R*phaseR+M*phaseM)+fill*(R+.78*M);
        scattering+=T*source*(1.-stepT)/max(extinction,vec3(1.e-9));
        T*=stepT;
        a=b;
    }
    // Adapt to the sunlit planet in orbit. At ground level retain the
    // short-wave contrast that the display curve compresses at noon.
    float space=smoothstep(12.,160.,eyeHeight());
    float blue=smoothstep(.02,.46,dot(sun,scene.sky.xyz));
    vec3 gain=mix(vec3(2.94,2.10,1.88),vec3(.92,1.78,2.99),blue);
    gain=mix(gain,vec3(.37,.60,1.24),space);
    return AirSample(scattering*gain,T);
}

// Broad spectral response per colour channel, in degrees from the
// antisolar axis. Increasing offset runs from red towards violet.
vec3 bowSpectrum(float offset) {
    vec3 d=(offset-vec3(.12,.94,1.71))/vec3(.49,.48,.52);
    vec3 spectrum=exp(-d*d);
    spectrum.r+=.24*exp(-pow(abs(offset-2.)/.32,2.));
    return spectrum;
}
vec3 rainOptics(vec3 sky,vec3 ray,float elevation,float altitude) {
    float illumination=smoothstep(.045,.23,elevation)*(1.-smoothstep(.36,.67,scene.cloudParams.y));
    float rain=smoothstep(0.,.88,scene.weatherMotion.y);
    float amount=rain*illumination*smoothstep(.0,.11,altitude)*(1.-smoothstep(.5,1.2,eyeHeight()));
    if(amount<=0.) return sky;
    float angle=degrees(acos(clamp(dot(ray,-scene.lightDirection.xyz),-1.,1.)));
    float band=smoothstep(41.9,43.4,angle)*(1.-smoothstep(49.1,51.,angle));
    vec3 bow=bowSpectrum(42.25-angle)+.32*bowSpectrum((angle-50.8)*.76);
    return sky*(1.-.13*band*amount)+.47*amount*bow;
}

// Integrate a shallow scattering column below the cloud deck. At each
// point the sun ray intersects the same advected cloud field as shadows.
vec3 sunShafts(vec3 ray,float elevation,float limit) {
    float mu=clamp(dot(ray,scene.lightDirection.xyz),0.,1.);
    float forward=smoothstep(.49,.96,mu)*smoothstep(.012,.13,elevation)
                 *(1.-smoothstep(.64,.9,elevation))*(1.-smoothstep(.3,1.2,eyeHeight()));
    if(forward<=0. || cloudFree()) return vec3(0.);
    float span=min(limit,2.65);
    vec3 origin=scene.settings.w>0. ? vec3(0.) : scene.eye.xyz;
    float sum=0.;
    for(int i=0;i<9;++i) {
        float d=span*(float(i)+.5)/9.;
        float gap=cloudShadowFactor(origin+ray*(1000.*d),scene.lightDirection.xyz);
        sum+=gap*exp(-d*(.45+min(12.,scene.fogLightning.x*1000.)));
    }
    return scene.sunColor.rgb*forward*(.39+.038*hg(mu,.76))*sum*(span/9.);
}

vec3 atmosphericView(vec3 ray,vec3 surface,float distanceKm) {
    bool sky=distanceKm==0.;
    float b=dot(eyeRadius(),ray);
    float limit=sky ? 1.e6 : distanceKm;
    vec2 ground=airRoots(b,0.);
    bool blocked=ground.x>0. || (eyeHeight()<=0. && b<0.);
    if(sky && blocked) limit=max(0.,ground.x);
    vec2 air=airRoots(b,100.);
    air=vec2(max(0.,air.x),min(limit,air.y));
    vec3 background=sky ? (blocked ? mix(scene.fog.rgb,vec3(.024,.049,.077),smoothstep(3.,50.,eyeHeight())) : celestial(ray)) : surface;
    background+=aurora(ray,limit);
    if(air.y<=air.x) return background;
    vec3 sun=scene.lightDirection.xyz;
    float elevation=dot(sun,scene.sky.xyz);
    float altitude=dot(ray,scene.sky.xyz);
    AirSample column=integrateAir(ray,air);
    vec3 light=column.light;
    float local=exp(-max(0.,eyeHeight())/8.);
    float dusk=exp(-pow(abs(elevation+.055)*17.,2.))*local;
    float antisolar=max(0.,-dot(ray,sun));
    light+=vec3(.28,.063,.074)*dusk*antisolar*exp(-pow(abs(altitude-.115)*11.,2.));
    float night=local*(1.-smoothstep(-.16,.01,elevation));
    light+=night*(vec3(.0026,.006,.018)+vec3(.032,.026,.028)*aerosols().y*
                 (.13+exp(-max(altitude,0.)*4.)));
    vec3 result=light+column.transmission*background;
    if(!cloudFree()) {
        CloudLayer layer=cloudLayers(ray,b,limit);
        if(layer.alpha>0.) {
            // The fraction of the air column between the viewer and the
            // scattering layer is retained even for optically thick clouds.
            float f=clamp((layer.distanceKm-air.x)/(air.y-air.x),0.,1.);
            float nearAir=mix(1.-pow(1.-f,9.),pow(f,9.),smoothstep(2.,22.,eyeHeight()));
            vec3 front=pow(max(column.transmission,vec3(.00001)),vec3(nearAir));
            vec3 inscatter=light*(1.-front)/max(vec3(.00001),1.-column.transmission);
            result=result*(1.-layer.alpha)+layer.light*front+layer.alpha*inscatter;
        }
    }
    // Local mist only extends to the top of its own boundary layer.
    // Rayleigh and Mie already account for clear-air extinction. The
    // active precipitation column below cloud base occupies only part
    // of the view. Dense fog and dust fill the entire local layer.
    float filling=smoothstep(.006,.017,scene.fogLightning.x);
    float liquid=smoothstep(2.,15.,scene.weatherMotion.y);
    float range=min(limit,mix(mix(.26,.125,liquid),30.,filling));
    result=applyAerialAndFog(result,ray,range);
    result+=sunShafts(ray,elevation,limit);
    if(sky && !blocked) result=rainOptics(result,ray,elevation,altitude);
    return result;
}
#endif
