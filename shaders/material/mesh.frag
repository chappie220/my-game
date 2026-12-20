#version 450
#if defined(OMG_TRANSITION) || defined(OMG_ALPHA_CUTOUT)
#extension GL_EXT_terminate_invocation : require
#endif
#include "common/scene.glsl"
#include "common/draw.glsl"
#if defined(OMG_TRANSITION) || defined(OMG_ALPHA_CUTOUT)
#include "common/coverage.glsl"
#endif
#ifdef OMG_ALPHA_CUTOUT
#include "common/cutout.glsl"
layout(constant_id=0) const bool strandFringe=false;
#endif
#include "common/walk_coverage.glsl"
#include "lighting/brdf.glsl"
#include "shadow/filter.glsl"

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 n;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec4 t;
layout(location = 4) in vec2 texCoord;
layout(location = 5) in vec4 lightSpace;

layout(set = 0, binding = 1) uniform sampler2D albedoMap;
layout(set = 0, binding = 3) uniform sampler2D normalMap;
layout(set = 0, binding = 7) uniform sampler2D ormMap;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outSpecular;

// Tag zero is the existing scene path. The avatar draws have constant
// material tags, so the additional BRDF work is local to those fragments.
vec3 response(Surface s,vec3 N,vec3 V,vec3 L,vec3 T,int tag,float param) {
    if (tag==0 || tag>8) return scatter(s,N,V,L);
    return characterScatter(s,N,V,L,T,tag,param);
}

// A metric receiver-plane filter for close sunlit skin. The world map's
// normalized depth bias can detach the shadow by centimetres at this scale.
float outdoorSkinVisibility(vec4 lightSpace,vec3 normal,float cosine) {
    mat3 rows=transpose(mat3(scene.lightVP));
    vec3 scale=vec3(length(rows[0]),length(rows[1]),length(rows[2]));
    vec2 slope=vec2(dot(rows[0],normal),dot(rows[1],normal))/scale.xy/max(.32,cosine);
    float bias=scale.z*(.0011+.0022*(1.-cosine));
    // Two staggered rings. Offset the reference depth to follow the neck
    // instead of comparing a flat disk against its sloping surface.
    float result=0.;
    for (int ring=0;ring<2;++ring) {
        int count=ring==0 ? 6 : 12;
        float radius=ring==0 ? .0024 : .0062;
        float total=0.;
        for (int i=0;i<count;++i) {
            float angle=(float(i)+.5)*2.*pi/float(count);
            vec2 q=radius*vec2(cos(angle),sin(angle));
            vec3 delta=scale*vec3(q,dot(q,slope));
            total+=biasedVisibility(lightSpace+vec4(delta,0.),bias);
        }
        result+=(ring==0 ? .54 : .46)*total/float(count);
    }
    return result;
}

Lighting skinEmitter(Surface s,vec3 N,vec3 V,vec3 L,float lip,float sss) {
    if (scene.sky.w>=-1.5) return skinLight(s,N,V,L,lip,sss);
    // Two-point Gaussian quadrature on each axis of the studio softbox.
    // Reuse centre visibility and falloff, integrate both skin lobes.
    vec3 right=unitVector(cross(L,scene.sky.xyz));
    vec3 up=cross(right,L);
    Lighting sum=Lighting(vec3(0.),vec3(0.));
    for(int i=0;i<4;++i) {
        vec3 ray=L+right*((i&1)==0 ? -.062 : .062)+up*((i&2)==0 ? -.082 : .082);
        Lighting sampleLight=skinLight(s,N,V,normalize(ray),lip,sss);
        sum.diffuse+=.25*sampleLight.diffuse;
        sum.reflection+=.25*sampleLight.reflection;
    }
    return sum;
}

vec3 localContribution(LocalLight lamp, Surface s, vec3 N, vec3 V,vec3 T,int tag,float param,float sss,inout vec3 sharp) {
    // A bounded room source only illuminates its fitted interior.
    if (lamp.directionOuter.w < -2.5)
        return vec3(0.);
    vec3 offset = lamp.positionRange.xyz - world;
    float d2 = dot(offset, offset), radius = lamp.positionRange.w;
    if (d2 >= radius * radius)
        return vec3(0.);
    vec3 L = unitVector(offset);
    float fade = 1. - d2 / (radius * radius);
    float attenuation = fade * fade / max(d2, .01);
    float outer = lamp.directionOuter.w;
    if (outer >= -1.) {
        float cone = dot(-L, unitVector(lamp.directionOuter.xyz));
        attenuation *= smoothstep(outer, max(outer + .0001, lamp.params.x), cone);
    }
    vec3 incident=lamp.colorIntensity.rgb*(lamp.colorIntensity.w*attenuation);
    if(tag==4) {
        Lighting skin=skinEmitter(s,N,V,L,max(param,0.),sss);
        sharp+=incident*skin.reflection;
        return incident*skin.diffuse;
    }
    return incident*response(s,N,V,L,T,tag,param);
}

layout(location = 6) in vec2 surfaceData;
layout(location = 7) in vec4 substrate;
layout(location = 8) in vec4 ecology;

// Periodic planet-fixed detail. Filtering removes frequencies below the pixel footprint.
float hash3(ivec3 cell) {
    uvec3 q = uvec3(cell) * uvec3(1597334677u,3812015801u,2798796415u);
    uint h = (q.x ^ q.y ^ q.z) * 2246822519u;
    return float(h ^ (h >> 16)) * (1. / 4294967296.);
}
float grain(vec3 p, float frequency, float footprint) {
    float weight = 1. - smoothstep(.28, 1.2, footprint * frequency);
    if (weight <= 0.) return 0.;
    vec3 q = p*frequency;
    ivec3 base = ivec3(floor(q));
    int mask = int(65536.*frequency)-1;
    vec3 u = fract(q);
    u = u*u*(3.-2.*u);
    vec2 plane;
    for(int z=0;z<2;++z) {
        vec2 row;
        for(int y=0;y<2;++y) {
            ivec3 cell = base + ivec3(0,y,z);
            row[y] = mix(hash3(cell & mask),hash3((cell+ivec3(1,0,0)) & mask),u.x);
        }
        plane[z] = mix(row.x,row.y,u.y);
    }
    return (mix(plane.x,plane.y,u.z) - .5)*weight;
}

// R2 site layers. All three projections use identical world-metre tiling;
// the normal weights avoid stretching on the uphill rock faces.
float siteProjection(vec2 p) {
    return .56 * texture(albedoMap, p * 1.3).r + .44 * texture(albedoMap, p * 4.7).r;
}

// A frozen, wind-stretched height field. Differentiate the cubic inside
// each cell so the normal is continuous even at the lattice boundary.
vec2 slopeField(vec2 p, float footprint) {
    float gain = 1. - smoothstep(.24, .9, footprint);
    if (gain == 0.) return vec2(0.);
    ivec3 cell = ivec3(floor(p), 37);
    float a = hash3(cell);
    float b = hash3(cell + ivec3(1,0,0));
    float c = hash3(cell + ivec3(0,1,0));
    float d = hash3(cell + ivec3(1,1,0));
    vec2 r = fract(p), u = r*r*(3.-2.*r);
    return gain*6.*r*(1.-r)*vec2(mix(b-a,d-c,u.y), mix(c-a,d-b,u.x));
}

vec2 ripple(vec2 q, float footprint) {
    const mat2 axis = mat2(.8,.6,-.6,.8);
    vec2 p = axis*q;
    vec2 swell = vec2(.012,.033)*slopeField(p*vec2(.03125,.09375),footprint*.09375);
    vec2 chop = vec2(.022,.056)*slopeField(p*vec2(.086,.24),footprint*.24);
    vec2 riffle = vec2(.036,.047)*slopeField(q*vec2(.57,.89),footprint*.89);
    return transpose(axis)*(swell + chop) + riffle;
}

// Integral of a unit-period rectangular pulse, including negative positions.
// Integrating over a pixel preserves the sampled area at glancing angles.
vec2 paneIntegral(vec2 pos, vec2 opening) {
    return floor(pos)*opening + min(fract(pos),opening);
}

vec3 windowTint(int material) {
    const vec3 palette[8] = vec3[8](
        vec3(.052,.115,.16), vec3(.067,.148,.143),
        vec3(.102,.127,.147), vec3(.077,.169,.19),
        vec3(.045,.136,.195), vec3(.056,.164,.166),
        vec3(.116,.156,.193), vec3(.135,.129,.118));
    return palette[material & 7];
}

// All procedural detail is locked to the mesh. Measure derivatives before
// branching, then attenuate each octave as its period approaches a pixel.
float resolved(float cycles) { return 1.-smoothstep(.28,.80,cycles); }
float cellHash(vec2 p) {
    vec3 v=fract(p.xyx*vec3(.1031,.1030,.0973));
    v+=dot(v,v.yzx+33.33);
    return fract((v.x+v.y)*v.z);
}
float field2(vec2 p) {
    vec2 g=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    return mix(mix(cellHash(g),cellHash(g+vec2(1,0)),f.x),
               mix(cellHash(g+vec2(0,1)),cellHash(g+1.),f.x),f.y)-.5;
}
float octave(vec2 uv,float freq,float pixel) {
    return field2(uv*freq)*resolved(freq*pixel);
}
vec2 poreSlope(vec2 uv,float pixel,float freq) {
    vec2 p=uv*freq,g=floor(p);
    vec2 d=fract(p)-.5-.48*vec2(cellHash(g),cellHash(g+37.));
    d+=.24;
    // Derivative of a localized depression, with jittered centres.
    return d*exp(-dot(d,d)*26.)*resolved(pixel*freq);
}
vec3 opticalColor(vec3 tone,vec2 uv,float pixel,float shade) {
    float r=length(uv);
    vec2 radial=uv/max(r,.001);
    float angularPixel=pixel/max(r,.001);
    float aa=clamp(.55*pixel,.006,.35);
    float ripple=octave(radial,6.,angularPixel);
    float crypt=field2(radial*9.+r*5.)*resolved(9.*angularPixel+5.*pixel);
    float fibers=octave(radial+.024*ripple,7.,angularPixel)+.48*octave(radial,15.,angularPixel);
    float collar=.54+.065*ripple+.04*crypt;
    float ridge=exp(-pow(abs(r-collar)/(.025+aa),2.));
    vec3 iris=mix(tone*vec3(1.28,.92,.53),tone,smoothstep(.36,.69,r));
    iris*=max(.08,.76+1.12*fibers+.76*crypt+.36*ridge+.36*ripple);
    iris*=1.-.78*smoothstep(.85-aa,.97+aa,r);
    iris=mix(vec3(.0016,.0013,.0012),iris,smoothstep(.35-aa,.35+aa,r));
    float corner=smoothstep(1.1,2.25,abs(uv.x));
    vec3 sclera=mix(vec3(.56,.542,.49),vec3(.43,.273,.23),corner);
    sclera+=vec3(.018,-.012,-.014)*octave(uv*vec2(.25,1.),6.,pixel);
    float upper=1.-.57*smoothstep(.12,.75,uv.y);
    return mix(iris,sclera,smoothstep(1.015-aa,1.045+aa,r))*upper*shade;
}
// The hm08 atlas projects both eyes onto mirrored frontal planes.
// Intersect the refracted ray with the recessed iris, keeping the
// tear film, socket shadow and capillaries fixed on the outer globe.
vec3 eyeColor(vec2 uv, vec2 dx, vec2 dy, vec3 N, vec3 V, vec3 L, vec3 irisTint) {
    vec2 center=(uv.x<.5 ? vec2(296.,726.) : vec2(723.,304.))/1024.;
    const float radius=120./1024.;
    vec2 p=(uv-center)/radius;
    vec3 across=unitVector(drawData.model[0].xyz)*(uv.x<.5 ? -1. : 1.);
    vec3 down=-unitVector(drawData.model[2].xyz);
    vec3 axis=unitVector(drawData.model[1].xyz);
    vec3 ray=refract(-V,N,1./1.376);
    // Both U axes point towards the temple. A 32 mm half-IPD with a
    // 12 mm ocular radius and 1.1 m fixation shifts the iris nasally.
    p+=vec2(.059,-.115);
    float depth=.34*(1.-smoothstep(.46,1.5,length(p)));
    vec2 q=p+depth*vec2(dot(ray,across),dot(ray,down))/max(.32,-dot(ray,axis));
    float r=length(q);
    vec3 color=textureGrad(albedoMap,center+radius*q,dx,dy).rgb;
    float iris=1.-smoothstep(.96,1.04,r);
    float radial=dot(q,vec2(dot(L,across),dot(L,down)));
    float caustic=smoothstep(.32,.71,r)*(1.-smoothstep(.79,.96,r))*max(0.,-radial);
    float ring=smoothstep(.83,.94,r)*(1.-smoothstep(.97,1.045,r));
    vec3 stroma=irisTint*vec3(1.02,.88,.94)*(1.+vec3(.38,.45,.32)*caustic);
    color*=mix(vec3(1.08),stroma,iris)*(1.-.44*ring);
    return color;
}
void detailSurface(inout Surface s,inout vec3 N,vec3 T,vec3 B,int tag,
                   float param,vec2 uv,vec2 footprint,bool textured) {
    float pixel=max(footprint.x,footprint.y);
    vec2 slope=vec2(0);
    if (tag==6 && textured) {
        s.f0=vec3(.016);
    } else if (tag==4 && textured) {
        // UV-space grain complements the larger relief in the normal map.
        // Rotate the fine octave to avoid a grid aligned with the face chart.
        float cheek=exp(-pow(abs(abs(uv.y-.518)-.036)/.036,2.)-pow(abs(uv.x-.86)/.051,2.));
        const mat2 turn=mat2(.8,.6,-.6,.8);
        vec2 local=turn*uv;
        float fine=octave(local,1720.,pixel);
        float grain=octave(uv,2520.,pixel);
        slope=(.37+.27*cheek)*poreSlope(uv,pixel,1043.)
             +.45*transpose(turn)*poreSlope(local,pixel,1831.)
             +.087*vec2(fine,grain);
        s.rough*=1.+.086*fine+.045*grain;
        s.f0=vec3(.024);
    } else if (tag==4) {
        float lip=max(param,0.), beard=max(-param,0.);
        float blood=octave(uv,101.,pixel)+.6*octave(uv,291.,pixel);
        float melanin=octave(uv,54.,pixel)+octave(uv,454.,pixel);
        float fine=octave(uv,970.,pixel);
        vec2 spot=uv*237.,tile=floor(spot);
        float freckles=smoothstep(.82,.99,cellHash(tile+117.))*
            (1.-smoothstep(.035,.18,length(fract(spot)-.5)))*resolved(pixel*237.);
        float cheeks=exp(-pow(abs(uv.y-1.549)/.023,2.))*smoothstep(.005,.03,abs(uv.x));
        s.albedo*=1.-vec3(.24,.37,.41)*freckles*cheeks;
        s.albedo*=1.+blood*vec3(.084,-.056,-.061)+melanin*vec3(.06,.086,.093)+.13*fine;
        slope=.96*poreSlope(uv,pixel,770.)+.74*poreSlope(uv.yx+.003,pixel,1310.).yx;
        slope+=.060*vec2(fine,octave(uv+.117,853.,pixel));
        float crease=octave(uv*vec2(1.,.17),1220.,pixel);
        slope.x+=lip*.22*crease;
        s.albedo*=1.+lip*.23*crease;
        vec2 follicle=uv*548.,base=floor(follicle);
        vec2 delta=fract(follicle)-.24-.52*vec2(cellHash(base),cellHash(base+51.));
        float dotMask=1.-smoothstep(.065,.15+min(.19,pixel*240.),length(delta));
        float stubble=mix(.095,dotMask,resolved(pixel*548.))*beard;
        s.albedo*=1.-.85*stubble;
        float nose=exp(-pow(abs(uv.x)/.014,2.)-pow(abs(uv.y-1.556)/.028,2.));
        s.rough=clamp(s.rough+.048*melanin-.102*lip-.081*nose-.042*cheeks,.38,.68);
        s.f0=vec3(.029);
    } else if (tag==5) {
        if (!textured) s.albedo=opticalColor(s.albedo,uv,pixel,param);
        s.rough=textured ? (param<0. ? .04 : .03) : .035;
        s.f0=vec3(.025);
    } else if (tag==6) {
        // U measures arc length across the bundle. V follows the strand.
        float across=uv.x+.00034*sin(uv.y*12.+param*3.);
        float strandPixel=footprint.x+.0071*footprint.y;
        float strand=octave(vec2(across,uv.y*.002),1220.,strandPixel);
        float bundle=octave(vec2(across,uv.y*.003),437.,strandPixel);
        float filament=octave(vec2(across,uv.y*.001),2360.,strandPixel);
        float fiber=1.05*strand+.77*bundle+.75*filament;
        float thread=sin(uv.x*2.*pi*860.+bundle)*resolved(860.*footprint.x);
        slope.y=.46*fiber+.073*thread;
        s.albedo*=mix(.66,1.13,smoothstep(.0,.72,uv.y))*max(.12,1.+fiber+.115*thread);
        s.f0=vec3(.016);
    } else if (tag==7 && textured) {
        // Slub variation below the scale of the garment's broad folds.
        float yarn=octave(uv*vec2(1.,.45),384.,pixel);
        s.albedo*=1.+.108*yarn+.045*octave(uv,120.,pixel);
        slope.x=.035*yarn;
    } else if (tag==7) {
        vec2 phase=uv*(2.*pi*940.);
        vec2 yarn=sin(phase)*vec2(resolved(1320.*footprint.x),resolved(1320.*footprint.y));
        float twill=sin((phase.x+phase.y)*.33)*resolved(740.*pixel);
        slope=.10*yarn+.028*twill;
        s.albedo*=1.+.065*(yarn.x-yarn.y)+.043*twill+.13*octave(uv,275.,pixel);
    } else if (tag==8) {
        float grain=octave(uv,530.,pixel)+.4*octave(uv,1140.,pixel);
        slope=.91*poreSlope(uv,pixel,615.)+.08*vec2(grain,octave(uv+.058,570.,pixel));
        s.rough=clamp(.49+.14*grain,.42,.56);
        s.albedo*=1.+.18*grain;
    }
    N=unitVector(N+T*slope.x+B*slope.y);
}

#include "material/facade.glsl"
#include "material/weather_surface.glsl"

// World-space cloud strata, sampled along the camera ray. Chart coordinates
// are relative to the origin of the surveyed great-circle corridor.
float bankNoise(vec2 p) {
    mat2 rot=mat2(.8,.6,-.6,.8);
    float sum=0.,weight=.64;
    for(int i=0;i<6;++i){
        sum+=weight*field2(p);
        p=rot*p*2.17+vec2(12.3,4.7);
        weight*=.57;
    }
    return sum;
}
vec3 airHaze(vec3 ray,vec3 sun,float altitude){
    float facing=max(0.,dot(ray,sun));
    float elev=clamp(ray.z,0.,1.);
    vec3 upper=mix(vec3(.028,.19,.554),vec3(.016,.085,.268),smoothstep(0.,11000.,altitude));
    vec3 sky=mix(vec3(.52,.703,.917),upper,1.-exp(-5.9*elev));
    return sky+vec3(1.,.877,.62)*(.48*pow(facing,17.)+1.12*pow(facing,440.)+7.*smoothstep(.99995,.99999,facing));
}
vec3 atmosphereAlong(vec3 color,vec3 ray,vec3 sun,vec3 origin,float extent){
    for(int k=0;k<2;++k){
        float layer=origin.z>3000.?2350.+1600.*k:3950.-1600.*k;
        float t=(layer-origin.z)/ray.z;
        if(t>0.&&t<extent){
            vec2 coord=(origin.xy+t*ray.xy)/vec2(5300.,3910.)+float(k)*145.;
            float cloud=bankNoise(coord);
            float coverage=smoothstep(.027,.197,cloud)*(1.-smoothstep(9500.,18200.,t)*float(origin.z<1500.))*(1.-smoothstep(43000.,92000.,t));
            float shade=clamp(.46+3.4*(cloud-bankNoise(coord+sun.xy*.087))+.65*cloud,0.,1.);
            vec3 scatter=mix(vec3(.222,.354,.562),vec3(1.95,1.982,2.04),shade);
            color=mix(color,scatter,coverage);
        }
    }
    return color;
}
vec3 harborRadiance(vec2 p,float clock,vec3 ray,vec3 sun,vec3 normal,float foam,vec3 vessel){
    vec2 d=vec2(.844,.536);
    vec2 slope=vec2(0.);
    float footprint=max(length(dFdx(p)),length(dFdy(p)));
    for(int i=0;i<10;++i){
        float k=.894*pow(1.479,float(i));
        float amp=(1.-smoothstep(1.05,3.14,k*footprint))*.042;
        float a=dot(p,d)*k-clock*sqrt(9.81*k);
        slope+=amp*d*cos(a+.76*sin(.49*a+dot(p,d.yx)*.74));
        d=mat2(.54,.842,-.842,.54)*d;
    }
    slope+=vec2(octave(p,.284,footprint),octave(p+.29*clock,.597,footprint))*.211;
    vec3 N=normalize(normal+vec3(slope,0.));
    vec3 R=reflect(ray,N);R.z=abs(R.z)+.002;
    float F=.02+.98*pow(1.-clamp(-dot(ray,N),0.,1.),5.);
    vec3 light=airHaze(normalize(R),sun,0.);
    vec3 sea=mix(vec3(.002,.018,.051),vec3(.006,.146,.145),clamp(.52+1.52*slope.y+.41*field2(p*.156),.05,.96));
    // Analytic reflection of the quay edge and ship side, with the offset
    // increasing along the reflected path towards the top of each surface.
    // A ray against the ship's tapered waterline. Also attenuate sky
    // irradiance near the contact patch, including the narrow bow.
    vec2 axis=vec2(cos(vessel.z),sin(vessel.z));
    mat2 local=mat2(axis.x,-axis.y,axis.y,axis.x);
    vec2 q=local*(p-vessel.xy)+slope*7.;
    vec2 dxy=local*R.xy;
    float contact=abs(q.y)-14.4*(1.-(q.x>0.?.988:.517)*pow(min(1.,abs(q.x)/84.),6.));
    float gap=max(contact,abs(q.x)-84.);
    float occlusion=exp(-max(gap,0.)*.23);
    float shade=occlusion;
    for(int k=1;k<=12;k++){
       float along=R.z*float(k);
       vec2 v=q+dxy*(float(k)*3.);
       float width=14.4*(1.-(v.x>0.?.988:.517)*pow(min(1.,abs(v.x)/84.),6.));
       float hit=1.-smoothstep(-.8,2.1,max(abs(v.y)-width,abs(v.x)-84.));
       shade=max(shade,hit*(1.-smoothstep(3.6,5.4,along)));
    }
    if(R.x<-.0001){
        float dist=(768.-p.x)/R.x;
        float y=p.y+dist*R.y;
        if(dist>0.&&y<38.&&y> -370.){
            float wall=(1.-smoothstep(1.,4.,dist*R.z))*(1.-smoothstep(24.,87.,dist));
            light=mix(light,vec3(.082,.057,.024),wall);
        }
    }
    light=mix(light,vec3(.009,.026,.048)+vec3(.057,.01,.003)*occlusion,shade);
    sea*=1.-occlusion*.72;
    light=mix(light,vec3(.014,.098,.113),vertexColor.y*.91);
    sea*=1.-.61*vertexColor.y;
    light*=.52+.41*abs(slope.x);
    F*=.76;
    float glitter=pow(max(0.,dot(normalize(R),sun)),540.);
    vec3 body=mix(sea,light,F)+vec3(2.48,2.26,1.92)*glitter;
    float lace=octave(p+clock*.19,1.41,footprint)+.79*octave(p,3.31,footprint)+.55*octave(p,7.,footprint);
    body=mix(body,vec3(1.13,1.288,1.344),smoothstep(.116,1.04,min(foam,1.38)*(.617+lace*.97)+lace*.124));
    float haze=smoothstep(245.,8120.,length(world));
    vec3 deep=mix(vec3(.023,.122,.194),vec3(.138,.306,.415),F);
    body=mix(body,deep,smoothstep(1.2,8.,footprint));
    return mix(body,vec3(.637,.776,.914),haze);
}

#include "material/planet_ground.glsl"
#include "material/city.glsl"

// Fraction of a pixel covered by thermoplastic of physical half-width r.
// Integrate across both edges at grazing angles and subpixel widths.
float markingCoverage(float offset, float r, float pixel) {
    float halfPixel=max(.5*pixel,.0005);
    return max(0.,min(offset+halfPixel,r)-max(offset-halfPixel,-r))/(2.*halfPixel);
}

void main() {
    vec3 geom = unitVector(n);
    vec3 T = unitVector(t.xyz - geom * dot(t.xyz, geom));
    vec3 B = cross(geom, T) * sign(t.w);
    // The depth row of the RH_ZO orthographic matrix points away from the eye.
    vec3 V = scene.settings.z > .5
        ? -unitVector(vec3(scene.viewProjection[0].z, scene.viewProjection[1].z, scene.viewProjection[2].z))
        : unitVector(scene.settings.w > 0. ? -world : scene.eye.xyz - world);
    vec3 L = unitVector(scene.lightDirection.xyz);
    uint code = uint(max(0., -drawData.factors.z));
    uint maps = code >> 21u;
    float weight = code == 0u ? drawData.factors.z : float((code >> 13u) & 255u) / 255.;
    bool site = surfaceData.y > 2.5 && surfaceData.y < 3.5;
    int tag = surfaceData.y>3.5 ? int(round(surfaceData.y)) : 0;
    if(tag>=26 && tag<=28){
        vec3 ray=normalize(world);
        vec3 sky=airHaze(ray,L,drawData.emissiveRough.z);
        vec3 color;
        if(tag==27)color=harborRadiance(texCoord,surfaceData.x,ray,L,geom,vertexColor.x,drawData.emissiveRough.xyz-vec3(0.,2000.,4.));
        else {
           vec3 field=vertexColor*(.52+1.22*max(0.,dot(geom,L)));
           field*=1.+.37*bankNoise(texCoord*.0011);
           vec3 backdrop=tag==26?sky:mix(field,sky,smoothstep(9000.,92000.,length(world)));
           color=atmosphereAlong(backdrop,ray,L,drawData.emissiveRough.xyz,length(world));
        }
        float skyDay=smoothstep(-.11,.13,L.z);
        outColor=vec4(mix(color*vec3(.008,.014,.037),color,skyDay),1.);
        outSpecular=vec4(0.);
        return;
    }
    // Flat steel pickets and rail caps receive light on both faces.
    if (tag==19 && dot(geom,V)<0.) {
        geom=-geom;
        B=-B;
    }
    // Paving finishes use metric UVs, Planet terrain retains tile UVs
    // for the climate grid and projects the soil in the planet frame.
    bool urbanPaving = tag>=45 && tag<=50;
    if (urbanPaving) tag-=34;
    bool urban = urbanPaving || (tag>=33 && tag<=44);
    bool paved = maps!=0u && tag>=11 && tag<=16;
    bool meadow = paved && tag==15;
    bool concrete = tag==13 || tag==14;
    // Includes 256 metres of signed optical bathymetry below sea level.
    bool planetTerrain = surfaceData.x >= 0. && surfaceData.y >= .996 && surfaceData.y < 1.5;
    bool groundPBR = planetTerrain && maps!=0u;
    float soilCoverage = 0.;
    vec2 uv = texCoord;
    if(tag==30 || tag==31) uv*=.137;
    if (paved) uv /= concrete ? 2. : 3.;
    bool window=surfaceData.y<0.;
    bool mineral=tag==17 || tag==18 || tag==20;
    bool proxy=window && surfaceData.x>=0.;
    // In flight, both the survey anchor and the geometry are relative
    // to the viewer. Subtract the anchor to recover stable metre offsets.
    vec3 facadePosition=scene.settings.w>0. ? world-scene.blendSphere.xyz : world;
    vec2 wall=vec2(0.);
    if (mineral || proxy) {
        vec3 up=scene.sky.xyz;
        if(abs(dot(geom,up))<.94) {
            T=unitVector(cross(up,geom));
            B=cross(geom,T);
        }
        wall=vec2(dot(facadePosition,T),dot(facadePosition,B));
        uv=wall*.5;
    }
    vec4 albedoSample = (groundPBR || urban) ? vec4(vertexColor,1.) : texture(albedoMap, uv);
    vec4 orm = !groundPBR && !urban && (maps & 4u) != 0u ? texture(ormMap,uv) : vec4(1.);
    vec3 mapped = (groundPBR || urban) ? vec3(0.,0.,1.) : texture(normalMap,uv).xyz * 2. - 1.;
    // Highway faces reuse city paving (tag 45). Their auxiliary channels
    // carry half-width, local metric phase and road class + ingress fade.
    bool motorway=urbanPaving && tag==11 && vertexColor.r>1.5;
    vec2 metres=motorway ? vec2(texCoord.x,vertexColor.g) : texCoord;
    vec2 dx=dFdx(metres),dy=dFdy(metres);
    float roadFootprint=fwidth(metres.x);
    float widthFootprint=fwidth(vertexColor.r);
    if (urban) {
        int slot=urbanPaving ? (tag==13 ? 2 : tag==14 ? 1 : 0) : tag-33;
        float pixel=max(.26*max(length(dx),length(dy)),sqrt(abs(dx.x*dy.y-dx.y*dy.x)));
        CitySample scan=citySurface(slot,metres,surfaceData.x,pixel);
        albedoSample=vec4(scan.color,1.);
        mapped=scan.relief;
        orm=vec4(scan.orm,1.);
    }
    if (tag==23) {
        // Use object-space metre charts on overhangs and vertical strata.
        vec3 p=vec3(texCoord,surfaceData.x-20.)*.39;
        vec3 w=pow(abs(geom),vec3(4.));
        w/=dot(w,vec3(1.));
        albedoSample=w.x*texture(albedoMap,p.yz)+w.y*texture(albedoMap,p.xz)+w.z*texture(albedoMap,p.xy);
        orm=w.x*texture(ormMap,p.yz)+w.y*texture(ormMap,p.xz)+w.z*texture(ormMap,p.xy);
        mapped=2.*(w.x*texture(normalMap,p.yz).xyz+w.y*texture(normalMap,p.xz).xyz+w.z*texture(normalMap,p.xy).xyz)-1.;
    }
    if (meadow) {
        // A second, rotated chart interrupts repetitions in the litter.
        // Transform the horizontal normal components back to the first chart.
        const mat2 rotation = mat2(.6,.8,-.8,.6);
        vec2 other = rotation*uv*1.875 + .37;
        float mixWeight = .47+.66*field2(uv*1.3);
        albedoSample.rgb = mix(albedoSample.rgb,texture(albedoMap,other).rgb,mixWeight);
        vec3 relief = texture(normalMap,other).xyz*2.-1.;
        relief.xy = transpose(rotation)*relief.xy;
        mapped = mix(mapped,relief,mixWeight);
        orm = mix(orm,texture(ormMap,other),mixWeight);
    }
    if ((window && !proxy) || tag==19 || (surfaceData.x<=-1. && tag==0)) {
        // The single surveyed shell also contains untextured frames and panes.
        orm=vec4(1.);
        albedoSample.rgb=vec3(1.);
        mapped=vec3(0.,0.,1.);
    }
    vec3 tint = mix(vec3(1.), albedoSample.rgb, weight);
    vec3 albedo = groundPBR ? vertexColor : clamp(drawData.baseMetal.rgb * vertexColor * tint, 0., 1.);
    vec2 uvPixel=max(abs(dx),abs(dy));
    vec3 wx=dFdx(world),wy=dFdy(world);
    if ((maps & 2u)==0u && (tag==4 || tag==7 || tag==8)) {
        // Respect the orientation of mirrored and cylindrical charts.
        float determinant=dx.x*dy.y-dx.y*dy.x;
        vec3 du=wx*dy.y-wy*dx.y, dv=wy*dx.x-wx*dy.x;
        T=unitVector(du-geom*dot(du,geom))*sign(determinant);
        B=cross(geom,T)*sign(dot(cross(geom,T),dv)*determinant);
    }
    vec3 N = unitVector(geom * max(mapped.z, .001) + (T * mapped.x + B * mapped.y) * drawData.factors.y);
#ifdef OMG_ALPHA_CUTOUT
    // Vertex normals already include the radial crown transfer. The .875
    // channel distinguishes botanical cards from avatar hair and fabric.
    if (groomCard(surfaceData)) {
        // Irregular shaft density breaks up the depth boundary where the
        // feathered roots reach the solid cap. Leave both endpoints exact.
        float a=groomOpacity(surfaceData.x);
        float density=clamp((albedoSample.r-.34)*2.,-1.,1.);
        albedoSample.a*=a+.88*density*a*(1.-a);
        if (strandFringe ? (albedoSample.a>=.94 || albedoSample.a<.008) : albedoSample.a<.94)
            terminateInvocation;
    } else cutout(albedoSample.a, world);
    bool botanical = abs(surfaceData.y - .875) < .0001;
    bool underside = dot(geom,V)<0.;
    if (botanical && dot(N,V) < 0.)
        N = -N;
#endif
    bool survey = surfaceData.y > 1.5 && surfaceData.y < 2.5;
    float water = 0.;
    // Evaluate derivatives before diverging into wet and dry footprints.
    float footprint = max(length(wx),length(wy));
    float acrossPixel = fwidth(surfaceData.x);
    if(mineral || proxy)
        cladding(albedo,N,T,B,wall,footprint,tag);
    if (paved) {
        float mottle = octave(metres,.42,footprint);
        float speck = octave(metres,39.,footprint);
        albedo = albedoSample.rgb*(1.+.32*mottle);
        if (meadow) {
            // Surface data is distance to hardscape in metres.
            float verge = 1.-smoothstep(.16,1.15,surfaceData.x+.35*mottle+.19*speck);
            vec3 soil = vec3(.106,.070,.035)*(.91+speck+.83*mottle);
            albedo *= .87 + .58*field2(texCoord*.159);
            albedo = surfaceData.x < 0. ? vertexColor : mix(albedo,soil,.68*verge)*vertexColor;
        } else if (concrete) {
            bool kerb = tag==13;
            vec2 slab = texCoord/(kerb ? vec2(1.,1.) : vec2(1.6,.82));
            vec2 pos = fract(slab);
            vec2 edge = min(pos,1.-pos);
            float aa = min(.15,footprint*.52);
            float seam = kerb ? edge.x : min(edge.x,edge.y);
            float gap = urbanPaving && !kerb ? 0. : 1.-smoothstep(.002,.009+aa,seam);
            float bevel = urbanPaving && !kerb ? 0. : (1.-smoothstep(.009,.024+aa,seam))*resolved(footprint*9.);
            float stone = cellHash(floor(kerb ? vec2(slab.x,0.) : slab));
            albedo *= (1.-.74*gap*resolved(footprint*8.))*(.88+.26*stone);
            if (kerb) albedo *= mix(.28,1.13,surfaceData.x);
            vec3 across = kerb || edge.x<edge.y ? T*sign(pos.x-.5) : B*sign(pos.y-.5);
            N = unitVector(N+.46*bevel*across);
            // Landing slabs carry 1 + metric distance from the kerb rim.
            if (!kerb && surfaceData.x>=1.) {
                float rim=surfaceData.x-1.;
                float band=1.-smoothstep(.29,.31+aa,abs(rim-.38));
                vec2 cell=fract(texCoord/.06)-.5;
                float dome=(1.-smoothstep(.14,.29,length(cell)))*resolved(footprint/.06);
                // Keep the tile joints readable when individual studs
                // are smaller than a pixel in an oblique street view.
                vec2 tile=texCoord/.30;
                vec2 joint=abs(fract(tile+.5)-.5)*.30;
                float grout=(1.-smoothstep(.003,.012+aa,min(joint.x,joint.y)))
                            *resolved(footprint/.30);
                float batch=cellHash(floor(tile));
                vec3 ochre=vec3(.57,.298,.054)*(.83+.14*batch+.22*mottle+.14*speck+.17*dome);
                albedo=mix(albedo,ochre*(1.-.26*grout),band*.9);
                N=unitVector(N+band*dome*2.6*(cell.x*T+cell.y*B));
            }
        } else {
            albedo *= urbanPaving ? vec3(.84,.87,.89) : vec3(.56,.59,.61);
            float track = abs(surfaceData.x);
            float tire = 1.-smoothstep(.025,.126,abs(abs(track-.49)-.22));
            float edge = smoothstep(.85,1.,track);
            float grain = dot(albedo,vec3(.299,.587,.114));
            float scuff = octave(metres*vec2(.23,4.),.7,footprint);
            float paint = 0.;
            vec3 pigment = vec3(.88,.87,.81);
            if (motorway) {
                bool divided=vertexColor.b>1.5;
                float width=vertexColor.r;
                float fade=vertexColor.b-(divided ? 2. : 0.);
                float lateral=abs(metres.x);
                float edgeLine=min(width-1.22,divided ? 8.6 : 3.74);
                float centerLine=divided ? .78 : .17;
                float laneWidth=(edgeLine-centerLine)/(divided ? 1.+smoothstep(6.,8.7,width) : 1.);
                float mid=centerLine+laneWidth*(divided && lateral>centerLine+laneWidth ? 1.5 : .5);
                tire=1.-smoothstep(.085,.36,abs(abs(lateral-mid)-.86));
                albedo*=1.+fade*(.21*tire+.13*scuff-.25*smoothstep(edgeLine,edgeLine+.8,lateral));
                orm.g=clamp(orm.g-.055*fade*tire,.58,.88);
                float px=roadFootprint+widthFootprint;
                float line=markingCoverage(lateral-edgeLine,.105,px);
                float yellow=markingCoverage(lateral-centerLine,.099,roadFootprint);
                if(divided) {
                    float dyPx=abs(dx.y)+abs(dy.y);
                    float dash=markingCoverage(mod(metres.y+6.,12.)-6.,2.8,dyPx);
                    dash=mix(dash,5.6/12.,smoothstep(3.,10.,dyPx));
                    line+=smoothstep(6.,8.7,width)*dash*markingCoverage(lateral-centerLine-laneWidth,.096,px);
                }
                paint=fade*min(1.,line+yellow);
                pigment=mix(pigment,vec3(.96,.59,.067),yellow/max(.001,line+yellow));
            } else if (tag==11) {
                float wear=min(1.,vertexColor.b/(vertexColor.r>.12 ? .17 : .105));
                albedo *= mix(1.,(1.+.35*tire+.18*scuff)*(1.-.53*edge),wear);
                orm.g = clamp(orm.g-.055*wear*tire,.58,.88);
                // A constant per-face mask ends both edge lines at the stop.
                float aa = clamp(.5*acrossPixel,.001,.017);
                paint = step(.04,vertexColor.g)*(1.-smoothstep(.017-aa,.017+aa,abs(track-.91)));
            }
            if (tag==12) {
                pigment = vertexColor;
                paint = 1.;
            }
            if (paint>0.) {
                // The thermoplastic follows the aggregate. Tyres polish its
                // ridges and expose asphalt in narrow longitudinal streaks.
                float streak=field2(vec2(surfaceData.x*54.,texCoord.x*.82))*resolved(footprint*8.);
                float rubbed=tire*clamp(.28+.34*streak+.16*scuff,.06,.51);
                float bond=smoothstep(.003,.043,grain+.027*speck+.009*mottle);
                float coverage=paint*(.71+.26*bond-rubbed);
                float fleck=clamp((grain-.08)*1.9+.16*speck+.12*mottle,-.24,.11);
                albedo=mix(albedo,pigment*(.91+fleck),coverage);
                orm.g=mix(orm.g,.62+.09*speck-.22*rubbed,coverage);
                N=unitVector(mix(N,geom,.32*coverage));
            }
            if (tag==16 && vertexColor.g>vertexColor.r*1.5)
                albedo = vertexColor;
        }
    }
    if (site) {
        vec3 p = world;
        vec3 weight = pow(abs(geom), vec3(5.));
        weight /= dot(weight, vec3(1.));
        float tile = dot(weight, vec3(siteProjection(p.yz), siteProjection(p.zx), siteProjection(p.xy)));
        float variation = grain(p, .5, footprint) * .45 + grain(p, 4., footprint) * .32 +
                          grain(p, 32., footprint) * .15;
        float rock = 1. - smoothstep(.40, .83, geom.z + variation * .42);
        vec3 grassColor = vec3(.073, .132, .035) + variation * vec3(.15, .22, .063);
        vec3 rockColor = vec3(.247, .216, .171) + variation * vec3(.28, .23, .18);
        float pad = smoothstep(.0, 1., surfaceData.x);
        vec3 compacted = vec3(.28, .214, .141) + variation * vec3(.21, .17, .125);
        albedo = mix(mix(grassColor, rockColor, rock), compacted, .91 * pad) * (.78 + .24 * tile);
    }
    if (survey && surfaceData.x > 0.) {
        float shore = surfaceData.x;
        float width = min(.24,.012 + .55*acrossPixel);
        water = smoothstep(.5-width, .5+width, shore);
        float current = grain(vec3(texCoord,0.),.015625,footprint);
        // Low plants give way to exposed riparian sediment. Vary only the
        // substrate, keeping the projected waterline tied to the survey.
        if (water < 1.) {
            float gravel = grain(vec3(texCoord,0.),.125,footprint);
            float sand = smoothstep(.36,.485,shore+.18*current+.09*gravel);
            vec3 bank = mix(vec3(.042,.117,.035), vec3(.285,.249,.157), sand);
            albedo = mix(albedo, bank*(1.+.6*current), smoothstep(.02,.28,shore));
        }
        if (water > 0.) {
            vec3 shallow = vec3(.023,.165,.157), deep = vec3(.006,.067,.094);
            vec3 column = mix(shallow,deep,smoothstep(.5,.95,shore));
            albedo = mix(albedo, column*(1.+.21*current), water);
            vec2 slope = ripple(texCoord,footprint);
            N = unitVector(N + water*(T*slope.x + B*slope.y));
        }
    }
    if ((maps==0u || groundPBR) && tag==0 && scene.settings.w > 0. && surfaceData.y >= 0. && water < 1.) {
        vec3 p = world + scene.eye.xyz;
        float detail = grain(p,16.,footprint)*.55 + grain(p,2.,footprint)*.34
                     + grain(p,.125,footprint)*.3 + grain(p,.015625,footprint)*.32
                     + grain(p,.001953125,footprint)*.22;
        albedo *= 1. + (1.-(survey ? water : surfaceData.x))*detail;
        // Preserve a sharp land/water interface on the distant sphere.
        if(scene.sunColor.w > 100000.) {
            float ocean = smoothstep(.42,.63,surfaceData.x);
            albedo = mix(albedo,vec3(.006,.055,.14),ocean*.84);
        }
    }
    // Bilinear corner weights from the same spherical field on both sides of an edge.
    bool climate = planetary();
    bool walking = scene.sky.w<-.5 || (climate && scene.settings.w==0.);
    float elevation = groundPBR ? substrate.w : (surfaceData.y - 1.) * 65536.;
    vec2 dz = vec2(dFdx(elevation), dFdy(elevation));
    // Reconstruct the downhill slope from the projected elevation on the
    // same triangles as the collision mesh, in either scene coordinate frame.
    float slope = 0.;
    // Negative X in this band belongs to the walkable porch-light encoding.
    if (planetTerrain && surfaceData.y > 1.) {
        float faceSlope = length(dz.x*wy - dz.y*wx) / max(1.e-9, length(cross(wx,wy)));
        // Sub-centimetre fragments do not resolve the packed height increment.
        // At that scale use the normal of the projected field in the local sky frame.
        float localSlope = length(cross(geom, scene.sky.xyz));
        slope = mix(localSlope, min(faceSlope, 1.), smoothstep(.04, .25, footprint));
        vec3 p = scene.settings.w > 0. ? world + scene.eye.xyz : world;
        float fracture = grain(p, .03125, footprint) + .48*grain(p, .125, footprint);
        float rock = smoothstep(.18, .62, slope+.16*fracture);
        float period = elevation * .041 + .38*fracture + .53*sin(elevation*.026);
        float beds = .45*sin(6.2831853*period) + .3*sin(15.7*period) + .4*sin(2.1*period);
        float ledge = smoothstep(.14, .85, beds)*(1.-smoothstep(3., 16., length(dz)));
        float exposed = rock * (1.-smoothstep(.42,.83,vertexColor.b));
        albedo *= 1. + .27*fracture + exposed*(.51*fracture - .29*ledge);
        albedo *= mix(vec3(1.), vec3(1.12,.88,.69), exposed*ledge);
    }
    float wet = 0.;
    float bend = (dot(dFdx(geom),wx)+dot(dFdy(geom),wy)) /
                 max(1.e-10,dot(wx,wx)+dot(wy,wy));
    if (planetTerrain && climate) {
        uvec4 c = drawData.climate;
        vec4 field = mix(mix(unpackUnorm4x8(c.x), unpackUnorm4x8(c.y), texCoord.x),
                         mix(unpackUnorm4x8(c.z), unpackUnorm4x8(c.w), texCoord.x), texCoord.y);
        float land = 1. - smoothstep(.08,.6,surfaceData.x);
        if (groundPBR) land *= smoothstep(-.12,.12,elevation);
        wet = field.x * land;
        vec3 leaves = mix(vec3(.062,.175,.038), vec3(.44,.169,.037),field.w);
        vec3 seasonal = mix(vec3(.32,.215,.114), leaves, smoothstep(.02,.53,field.z));
        float relief = clamp(dot(vertexColor,vec3(.7,1.,.3))+.5,.63,1.22);
        float soil = 1.-smoothstep(.12,.46,slope);
        albedo = mix(albedo,seasonal*relief,land*soil*.4)*(1.-.34*wet);
        albedo = mix(albedo,vec3(.81,.88,.96),field.y*land);
        if (groundPBR) {
            float incline = length(cross(geom,scene.sky.xyz));
            float pixel = max(.22*footprint,sqrt(length(cross(wx,wy))));
            planetGroundSurface(geom,field,elevation,pixel,incline,clamp(5.*bend,-1.,1.),
                                length(dz),T,B,albedo,N,orm,soilCoverage,water);
        }
    }
    // WindowBand::proxy encodes the actual opening schedule in the two
    // material channels. Physical glass keeps the same tint and roughness.
    float glazing = 0.;
    vec2 paneUV=texCoord, panePixel=uvPixel, opening=vec2(1.);
    int glassType=0;
    bool patio=false;
    if (window) {
        if (surfaceData.x < 0.) {
            glazing = 1.;
            glassType=int(round(-surfaceData.y))-1;
            patio=(glassType & 8)!=0;
            albedo = windowTint(glassType);
        } else {
            vec2 code = vec2(256.*surfaceData.x,-surfaceData.y);
            int flags = int(floor(code.y))-1;
            int bays=flags>>6;
            int bay=int(floor(texCoord.x));
            int floorIndex=int(floor(texCoord.y));
            patio=bays>0 && floorIndex>0 && (bay==0 || bay==bays-1) &&
                  ((flags & 8)==0 || (floorIndex & 1)==int(bay!=0));
            float sill = patio ? 0. : fract(code.x);
            opening = vec2(patio ? .76 : floor(code.x)/255.,fract(code.y)-sill);
            vec2 offset = vec2(.5-.5*opening.x,sill);
            vec2 pos = fract(texCoord-offset);
            glassType=flags;
            paneUV=pos/opening;
            panePixel=uvPixel/opening;
            vec2 size = clamp(abs(dx)+abs(dy),vec2(.001),vec2(4.));
            vec2 pane = (paneIntegral(pos+.5*size,opening)
                       - paneIntegral(pos-.5*size,opening))/size;
            float plinth = smoothstep(-.5*size.y,.5*size.y,texCoord.y);
            glazing = clamp(pane.x*pane.y,0.,1.)*plinth;
            float resolved = 1.-smoothstep(.28,1.,max(size.x,size.y));
            vec3 tint = windowTint(flags);
            float room = hash3(ivec3(floor(texCoord),flags));
            tint *= 1.+(room-.5)*.31*resolved;
            if ((flags & 16) != 0)
                albedo = mix(albedo,vec3(.154,.133,.107),.39*(1.-pane.y));
            if (patio) {
                float floorBand = 1.-smoothstep(.025,.059+.1*size.y,
                                               abs(fract(texCoord.y+.5)-.5));
                albedo = mix(albedo,vec3(.88,.81,.65),floorBand*.85*resolved);
            }
            albedo = mix(vec3(.21,.19,.17),albedo,plinth);
            albedo = mix(albedo,tint,glazing);
        }
    }
    if(tag>=29 && tag<=32){
        vec2 m=texCoord;
        float px=max(length(dFdx(m)),length(dFdy(m)));
        float grit=octave(m,11.,px)+.58*octave(m,48.,px);
        float stain=octave(m,.33,px)+.57*octave(m,1.5,px);
        if(tag==29){
            float moss=bankNoise(m*.016)+.42*stain+.31*grit;
            float strips=sin(m.y*.271+sin(m.x*.0035))*.08*resolved(px*.042);
            albedo=mix(vec3(.029,.074,.023),vec3(.218,.221,.059),smoothstep(-.31,.61,moss+strips));
            albedo*=.67+.31*grit+.24*bankNoise(m*.0025);
            float shoulder=abs(abs(m.y-340.)-33.);
            albedo=mix(albedo,vec3(.22,.15,.071)*(.72+.25*grit),(1.-smoothstep(.4,2.1,shoulder))*.72);
        } else if(tag==30){
            float aa=max(.006,px*.56);
            vec2 seam=abs(fract(m/5.+.5)-.5)*5.;
            float joint=1.-smoothstep(.009,aa+.036,min(seam.x,seam.y));
            float wear=exp(-pow(abs(abs(m.y)-2.91),2.))*smoothstep(-80.,-34.,m.x)*(1.-smoothstep(1.,17.,m.x));
            albedo*=max(.15,.81+.26*stain+.154*grit-.46*joint*min(1.,.069/aa)-.34*wear);
        } else if(tag==31){
            float t=abs(m.y-340.);
            float rubber=exp(-pow(abs(t-2.92)*1.63,2.))*(1.-smoothstep(940.,1190.,abs(m.x)));
            albedo=vertexColor*mix(.76,1.,resolved(px*4.))*max(.18,.81+.4*stain+.37*grit+.173*octave(m*vec2(.081,1.),3.,px)-.52*rubber);
            N=normalize(geom+.075*T*grit+.041*B*stain);
        } else {
            float plate=abs(fract(m.y*.518)-.5);
            float oxide=smoothstep(.125,.48,field2(m*vec2(1.1,.159))+.17*grit+.2*stain);
            albedo=mix(albedo,vec3(.229,.059,.012),oxide*.44);
            albedo*=max(.16,1.+.39*stain+.19*grit-.29*(1.-smoothstep(.008,.027,plate))*resolved(px*.51));
        }
    }
    if(tag==5 && maps!=0u)
        albedo=eyeColor(texCoord,dx,dy,geom,V,L,vertexColor)*drawData.baseMetal.rgb;
    float metal = urban ? orm.b : drawData.baseMetal.w * orm.b;
    Surface s = Surface(albedo, mix(vec3(.04), albedo, metal), metal, clamp(drawData.emissiveRough.w, .05, 1.));
    if (tag>=4 && tag<=8) detailSurface(s,N,T,B,tag,surfaceData.x,texCoord,uvPixel,maps!=0u);
    else if (surfaceData.y < 0.) s.rough = mix(.69,.225,glazing);
    else if (groundPBR) {
        s.rough = mix(mix(1.,.24,max(wet,surfaceData.x)*(1.-soilCoverage)),.205,water);
        s.f0 = mix(s.f0,vec3(.0204),water);
    } else if (survey) {
        s.rough = mix(.78, .19, water);
        s.f0 = mix(s.f0, vec3(.0204), water);
    } else if (!urban && !paved && scene.settings.w > 0.)
        s.rough = mix(s.rough, .24, max(wet,surfaceData.x));
    if ((maps & 4u) != 0u) s.rough = clamp(s.rough * orm.g, .05, 1.);
    if (mineral) s.rough=clamp(s.rough,.72,.92);
    if (tag==19) {
        s.rough=.33;
        s.metal=.69;
        s.f0=mix(vec3(.04),s.albedo,s.metal);
    }
#ifdef OMG_ALPHA_CUTOUT
    if (botanical) {
        s.f0 = vec3(.032);
        s.rough = underside ? .72+.10*clamp((orm.g-.50)/.15,0.,1.) : clamp(orm.g,.50,.65);
    }
#endif
    Deposit coat=Deposit(0.,0.,0.);
    bool plant=abs(surfaceData.y-.875)<.0001;
    bool roof=tag==21 || tag==43 || tag==44 || (maps!=0u && abs(surfaceData.y-.65)<.0001);
    bool outdoor=urban || paved || roof || plant || mineral || proxy || tag==19 || tag==9 || tag==10;
    if (climate && outdoor && (scene.weatherSurface.x>0. || scene.weatherSurface.y>0. || scene.weatherMotion.z>0.))
        coat=weatherSurface(s,N,geom,V,facadePosition,tag,footprint,plant,roof);
    vec3 sun = scene.sunColor.rgb * scene.lightDirection.w;
    float cosine=max(dot(geom,L),0.);
    float skinRadius=.0015*length(transpose(mat3(scene.lightVP))[0]);
    bool closeSkin=tag==4 && orm.a>0. && scene.eye.w>0. && skinRadius*textureSize(shadowMap,0).x>2.;
    float surfaceShadow=closeSkin && climate ? outdoorSkinVisibility(lightSpace,geom,cosine)
                                             : visibility(lightSpace,cosine);
    float shadow=surfaceShadow;
    if(tag==31){
        // Drop-off kerb, concrete shelter lip and bridge abutment contact.
        float edge=abs(texCoord.y+107.);
        shadow*=.94-.53*exp(-edge*.78);
    }
    // Blur incident shadowing across a millimetre of tissue only where
    // the directional map resolves it. Local lights retain their full contrast.
    if (closeSkin && !climate) {
        float sum=0.;
        for(int i=0;i<6;++i) {
            float angle=float(i)*pi/3.;
            vec2 offset=skinRadius*vec2(cos(angle),sin(angle));
            sum+=visibility(lightSpace+vec4(offset,0.,0.),cosine);
        }
        shadow=mix(shadow,sum/6.,.62*orm.a);
    }
    float responseParam=surfaceData.x;
    if(groomCard(surfaceData))
        responseParam=surfaceData.x>=4. && surfaceData.x<6. ? 0. : groomOpacity(surfaceData.x);
    // Strand UV sheets run along V, except for horizontal eyebrow strips.
    if (tag==6 && maps!=0u) {
        // Double sided ribbons expose their backs as the head turns. Orient
        // both sides to the viewer and vary the fibre tangent within a clump.
        if (dot(N,V)<0.) N=-N;
        if (responseParam>0.) {
            vec2 slope=(maps & 2u)!=0u ? mapped.xy*drawData.factors.y : vec2(0.);
            float curl=octave(vec2(texCoord.x,texCoord.y*.07),285.,uvPixel.x+.07*uvPixel.y);
            T=unitVector(B+(.58*slope.x+.23*curl)*T+(.22*slope.y+.17*curl)*N);
        }
    }
#ifdef OMG_ALPHA_CUTOUT
    // short01 has an opaque folded support under the thin hair locks.
    if (tag==6 && surfaceData.x>=6.) responseParam=strandFringe ? .56*responseParam : -1.;
#endif
    vec3 sunlight;
    vec3 sharp=vec3(0.);
    float clouds=cloudShadowFactor(world,L);
    if (tag==4) {
        Lighting skin=skinEmitter(s,N,V,L,max(responseParam,0.),orm.a);
        sunlight=skin.diffuse;
        sharp=sun*skin.reflection*surfaceShadow*clouds;
    } else
#ifdef OMG_ALPHA_CUTOUT
    if (botanical)
        sunlight = leafScatter(s,N,V,L,underside);
    else
#endif
        sunlight = response(s,N,V,L,T,tag,responseParam);
    shadow*=clouds;
    vec3 direct = sun * sunlight * shadow;
    if(climate && !sheltered()) {
        // The directional shadow map belongs to the sun. Approximate
        // night-adapted lunar irradiance with a soft unshadowed lobe.
        vec3 moon=scene.moonDirection.xyz;
        float night=1.-smoothstep(-.16,.02,dot(scene.sky.xyz,L));
        float beam=night*smoothstep(0.,.18,dot(scene.sky.xyz,moon))
                  *scene.moonDirection.w*(1.-.9*scene.sky.w);
        direct+=s.albedo*vec3(.026,.044,.081)*beam*max(0.,dot(N,moon));
    }
    int count = clamp(int(scene.settings.y), 0, 16);
    for (int i = 0; i < count; ++i)
        direct += localContribution(scene.lights[i],s,N,V,T,tag,responseParam,orm.a,sharp);
    vec3 indirect;
    if (survey || water > 0.) {
        // Use the actual radial surface, independent of which face of the
        // planet the survey occupies. The wind perturbs only the light.
        float skyElevation = clamp(dot(reflect(-V, N), geom), 0., 1.);
        vec3 haze = climate ? scene.fog.rgb : vec3(.65,.82,1.03);
        vec3 sky = mix(haze * vec3(.12,.27,.62), haze, exp(-4.6*skyElevation));
        if(climate) sky=sampleSkyReflection(reflect(-V,N),geom,L,s.rough);
        vec3 F = fresnel(s.f0, dot(N,V));
        indirect = haze*.24*s.albedo*(1.-F) + sky*F*mix(.115,1.,water);
    } else {
        bool sky=dot(scene.sky.xyz,scene.sky.xyz)>.5;
        Lighting ambient=sky ? outdoorEnvironment(s,N,V,scene.sky.xyz,scene.fog.rgb)
                             : environment(s,N,V);
        if(tag==4) {
            // The broad sky return is also a surface reflection.
            // The view of a light narrows rapidly deep in a crease.
            // Occlude surface glints on the recessed lip and lid returns.
            sharp*=smoothstep(.03,.63,orm.r);
            sharp+=ambient.reflection*(.54*drawData.factors.x*orm.r);
            // The diffuse bounce traverses pigmented tissue. Preserve the
            // spectrum of the separate surface reflection.
            indirect=ambient.diffuse*mix(vec3(1.),vec3(1.18,.98,.86),orm.a);
            if (climate) {
                // Sunlit ground warms sky-dominated shadows under the jaw.
                float down=.5-.5*dot(N,scene.sky.xyz);
                indirect+=s.albedo*sun*vec3(.050,.032,.016)*(.34+.66*down)*(1.-cosine*shadow)*clouds;
            }
        } else indirect=combined(ambient);
        if (sky && scene.sky.w<-.5)
            indirect=walkIndirect(indirect,s.albedo,scene.fog.rgb,L.z);
    }
#ifdef OMG_ALPHA_CUTOUT
    // Transmitted skylight comes from the opposite hemisphere. Keep the
    // high-frequency vein relief in the direct response.
    if (botanical)
        indirect = (underside ? .018 : .065)*smoothstep(.0,.4,dot(N,V))*indirect + s.albedo * (.22 + .32*max(dot(N,scene.sky.xyz),0.))
                   * (vec3(.57,.54,.42)*smoothstep(-.15,.22,dot(scene.sky.xyz,L)) + .34*scene.fog.rgb);
#endif
    if(groomCard(surfaceData)) {
        // Integrate the unresolved dome as multiple scattering between
        // pigmented fibres. The flat support's Fresnel term would trace
        // a continuous pale arc wherever the cap folds over the crown.
        indirect=s.albedo*(.109+.39*scene.fog.rgb);
    }
    // Rough, porous surfaces have weak, highly diffuse sky reflections.
    if (paved || groundPBR) {
        float daylight = smoothstep(-.14,.32,dot(scene.sky.xyz,L));
        indirect = mix(indirect,s.albedo*(vec3(.075,.065,.05)*daylight+scene.fog.rgb*.31),.93*(paved ? 1. : soilCoverage));
    }
    if (tag==9 || tag==10 || tag==25) {
        vec3 reflection = automotiveSky(N,V,scene.sky.xyz,scene.fog.rgb,L,s.rough);
        float daylight = smoothstep(-.14,.32,dot(scene.sky.xyz,L));
        vec3 F = fresnel(s.f0,dot(N,V));
        if (tag==10) {
            // Denser tint and the recessed seal reduce reflected skylight
            // at the edges of each curved pane.
            float seal = smoothstep(0.,.085,min(texCoord.x,1.-texCoord.x));
            reflection *= mix(.54,1.,seal)*(.72+.24*texCoord.y);
        }
        if (tag==25) {
            // Approximate the repetitive vault above a berthed cab with
            // a filtered directional probe in the rail alignment frame.
            vec3 ray = reflect(-V,N);
            vec2 uv = vec2(3.8*atan(ray.x,ray.z), 5.*ray.y);
            vec2 footprint = fwidth(uv);
            vec2 rib = abs(fract(uv)-.5);
            vec2 cover = 1.-smoothstep(vec2(.016),vec2(.035)+footprint,rib);
            float skylight = smoothstep(.02,.39,ray.z);
            reflection = mix(.32*reflection,vec3(.38,.56,.75),skylight);
            reflection *= 1.-.88*max(cover.x,cover.y)*skylight;
            reflection += vec3(.47,.39,.27)*skylight*cover.x*smoothstep(.3,.5,rib.y);
        }
        if (tag==9) {
            // Dielectric clearcoat on the metallic base layer.
            vec3 coat = fresnel(vec3(.043),dot(N,V));
            F = coat + (1.-coat)*(1.-coat)*F;
        }
        indirect = s.albedo * .13 + daylight * F * reflection * 1.7;
    }
    // Replace the porous diffuse term by the broad sky irradiance on
    // snow. A sparse, directional return resolves individual crystals.
    if (coat.powder>0.) {
        vec3 iceLight=scene.fog.rgb*vec3(.56,.66,.83);
        indirect=mix(indirect,s.albedo*iceLight,coat.powder);
        direct+=sun*shadow*coat.glint*.24*cosine;
    }
    float mirror=0.;
    if (coat.mirror>0.) {
        mirror=coat.mirror*fresnel(s.f0,dot(N,V)).x;
        vec3 reflected=sampleSkyReflection(reflect(-V,N),scene.sky.xyz,L,s.rough);
        indirect=mix(indirect,reflected,mirror);
    }
    // A sealed study volume supplies a local diffuse return, with no dome.
    if (!climate && scene.sky.w == -1. && dot(scene.sky.xyz,scene.sky.xyz)==0.)
        indirect=s.albedo*scene.fog.rgb;
    // Brushed process steel reflects long overhead strips and the dark
    // service aisle. Broaden across the grain and integrate thin glints.
    if (tag==24) {
        vec3 R=reflect(-V,N);
        float spread=s.rough*(.37+.62*abs(dot(R,B)));
        // Area lobes for a cool clerestory, a warm service wall and overhead
        // diffusers. Use direction vectors so reflection stays smooth at poles.
        vec3 aisle=normalize(vec3(.77,-.65,.14));
        vec3 wall=normalize(vec3(-.87,-.48,-.16));
        float pane=1.-abs(dot(R,aisle));
        float fill=1.-abs(dot(R,wall));
        float blur=spread+fwidth(pane);
        float strip=exp(-pane/(.029+.26*blur));
        float broad=exp(-fill/(.105+.36*blur));
        float bounce=.041+.116*smoothstep(-.3,.45,R.z)+.29*exp(-14.*(R.z+.45)*(R.z+.45));
        vec3 env=vec3(bounce)+vec3(1.19,1.32,1.45)*strip+vec3(.54,.48,.39)*broad;
        env+=vec3(.48,.54,.59)*smoothstep(.27,.93,R.z);
        indirect=env*fresnel(s.f0,dot(N,V));
    }
    if(tag==30 || tag==31){
        vec2 p=texCoord;
        float ao=1.;
        if(tag==30) {
          float tug=length((p-vec2(23.3,.417))*vec2(.47,.78));
          ao-=.52*exp(-1.32*tug*tug);
          float cone=length(vec2(p.x-21.,mod(p.y+9.36,2.52)-1.26));
          if(p.y> -9. && p.y<8.) ao-=.35*exp(-3.5*cone*cone);
        } else {
          float shade=length(vec2(max(0.,abs(p.x+12.)-4.),p.y+109.));
          ao-=.44*exp(-shade*shade*.37);
        }
        direct*=ao;
        indirect*=ao;
    }
    if(tag==34){
        // Curtain wall probe. Narrow flutes and slatted blinds pick up
        // different portions of the reflected sky on each floor.
        vec3 R=reflect(-V,N);
        float pane=field2(floor(texCoord/vec2(2.,3.84))*.916);
        float skyline=field2(vec2(floor(R.x*17.),2.2))*.16+.085;
        vec3 sky=airHaze(R,L,0.);
        float light=smoothstep(-.19,.23,L.z);
        float edge=smoothstep(skyline-.018,skyline+.025,R.z);
        // Opposite block seen through low-e coating, with separate panes
        // registering slightly different sky and ceiling reflections.
        float ribbon=fract((texCoord.y+R.z*25.)*.235);
        float fin=fract((texCoord.x+R.x*24.)*.468);
        float building=(1.-smoothstep(.05,.27,R.z))*(1.-smoothstep(.38,.46,abs(ribbon-.5)));
        vec3 sill=mix(vec3(.076,.117,.152),vec3(.273,.281,.271),step(.913,fin));
        sky=mix(sky,sill,.72*building);
        float blind=.48+.5*cos(140.*texCoord.y)*resolved(23.*uvPixel.y);
        vec3 outside=mix(vec3(.082,.148,.173),sky,edge);
        vec3 room=vec3(.028,.061,.065)*(.58+.74*blind+pane);
        indirect=room+outside*vec3(.51,.785,.739)*(.64+pane*.91)*(.18+1.2*light);
        direct*=.09;
    }
    if(tag==33){
        // The liner is lit by diffuse return from the reveal and the
        // recessed cabin light. Suppress direct light through the skin.
        float cove=smoothstep(1.24,1.72,texCoord.y);
        indirect=vertexColor*mix(vec3(.31,.287,.265),vec3(.862,.713,.51),cove);
        direct=vec3(0.);
    }
    vec3 hdr = direct + indirect * (drawData.factors.x * orm.r);
    // Backlit instrument and destination panels modulate radiance by the printed mask.
    hdr += drawData.emissiveRough.rgb * (tag==22 ? albedoSample.rgb : vec3(1.));
    if(tag==5 && maps!=0u)
        hdr*=1.-max(surfaceData.x,0.);
    if(window && glazing>0.) {
        // Reconstruct each room's centre from the chart derivatives so that
        // adjacent rooms vary without a camera-relative random pattern.
        float det=dx.x*dy.y-dx.y*dy.x;
        vec3 du=wx*dy.y-wy*dx.y, dv=wy*dx.x-wx*dy.x;
        vec3 center=facadePosition;
        if (abs(det)>1.e-12) {
            vec2 offset=.5-fract(texCoord);
            center+=(du*offset.x+dv*offset.y)/det;
        }
        // The inverse chart's common determinant cancels in the aspect ratio.
        float aspect=length(du)*opening.x/max(length(dv)*opening.y,1.e-12);
        float seed=hash3(ivec3(floor(center*1.83+.31)));
        Pane pane=glazingResponse(paneUV,panePixel,aspect,geom,V,L,scene.sky.xyz,
                                  scene.fog.rgb,glassType,seed,shadow,patio,proxy);
        hdr=mix(hdr,pane.radiance+direct*.045*(1.-pane.frame),glazing);
    }
    // Reduced walk facades use the local distance to the porch light
    // (two tangent components plus normal distance) in place of texture
    // coordinates. Glass and small emitters have a constant return.
    if (walking && !paved && surfaceData.x< -1. && !(climate && window)) {
        float dusk = climate ? scene.weatherMotion.w : 1.-smoothstep(-.08,.21,L.z);
        float energy = -1.-surfaceData.x;
        if (surfaceData.y>=0. && surfaceData.y<1.3) {
            float d2 = max(.001,dot(texCoord,texCoord)+energy*energy);
            float fade = max(0.,1.-d2/(4.4*4.4));
            if (abs(geom.z)<.5)
                fade *= smoothstep(.0,.205,texCoord.y);
            else if (geom.z<0.)
                fade = 0.;
            energy *= (10.*surfaceData.y/pi)*fade*fade*inversesqrt(d2)/max(.32,d2);
        }
        hdr += energy*dusk*vec3(1.,.71,.45)*mix(albedo,vec3(1.),glazing);
    }

    if (!climate && scene.fog.w>0.) {
        float transmittance=exp(-length(world)*scene.fog.w);
        hdr=mix(scene.fog.rgb,hdr,transmittance);
        sharp*=transmittance;
    }
    if (drawData.factors.w > 0.) {
        sharp=vec3(0.);
        vec2 edge = min(texCoord, 1. - texCoord) / max(fwidth(texCoord), vec2(1.e-6));
        vec3 levelColor = .55 + .43*cos(drawData.factors.w*1.47 + vec3(0., 2., 4.));
        hdr = mix(vec3(.02), levelColor * (.42+.65*max(0.,dot(geom,L))),
                  smoothstep(.25,1.2,min(edge.x,edge.y)));
    }
    float alpha = walking ? detailTag : 1.;
    // Reserve [64,96] in the walk HDR target for puddle Fresnel weight.
    // This stays clear of shell, strand and skin tags.
    if (walking && mirror>.015)
        alpha=64.+32.*mirror;
#ifdef OMG_ALPHA_CUTOUT
    if (tag==6 && walking) alpha = strandTag;
#elif defined(OMG_TRANSITION)
    if (!covered(world)) terminateInvocation;
    if (walking) {
        uint limits = uint(-drawData.factors.w);
        uint region = limits >> 22u;
        if (climate && region != 0u) {
            // Only the survey annulus is dithered. An unscaled exterior
            // threshold of 1 would dilate every distant tree over its ground.
            float nearWeight = surveyWeight(world);
            if (nearWeight > 0. && nearWeight < 1.)
                alpha = region == 1u ? detailTag + 1. - nearWeight : shellTag + nearWeight;
        } else alpha = shellTag + float((limits >> 11u) & 2047u)/2047.;
    }
#endif
    if (tag==4)
        alpha = encodeSkin(orm.a);
    if (climate && scene.settings.w>0.)
        alpha=length(world)*.001;
#ifdef OMG_ALPHA_CUTOUT
    if (strandFringe) alpha=albedoSample.a;
#endif
    // Keep complete radiance for ordinary tone mapping and reflections.
    // The second attachment also isolates translucent fibres over skin.
    // Hair fringe alpha is opacity, not the opaque range in kilometres.
    // Integrate each fragment over its own range before source-over.
    if (climate && scene.settings.w>0. && scene.weatherSurface.w<0.) {
        hdr=underwaterRadiance(-V,hdr+sharp,length(world));
        sharp=vec3(0.);
    }
    outColor=vec4(max(hdr+sharp,vec3(0.)),alpha);
    outSpecular=vec4(sharp,0.);
#ifdef OMG_ALPHA_CUTOUT
    // The auxiliary R channel integrates unit radiance with source-over
    // blending, i.e. 1 - product(1 - opacity) on transparent black.
    if(strandFringe) outSpecular=vec4(1.,0.,0.,alpha);
#endif
}
