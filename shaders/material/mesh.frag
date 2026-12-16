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

// Tag zero is the existing scene path. The avatar draws have constant
// material tags, so the additional BRDF work is local to those fragments.
vec3 response(Surface s,vec3 N,vec3 V,vec3 L,vec3 T,int tag,float param,float sss) {
    if (tag==0 || tag>8) return scatter(s,N,V,L);
    return characterScatter(s,N,V,L,T,tag,param,sss);
}

vec3 localContribution(LocalLight lamp, Surface s, vec3 N, vec3 V,vec3 T,int tag,float param,float sss) {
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
    return lamp.colorIntensity.rgb * (lamp.colorIntensity.w * attenuation) * response(s,N,V,L,T,tag,param,sss);
}

layout(location = 6) in vec2 surfaceData;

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
void detailSurface(inout Surface s,inout vec3 N,vec3 T,vec3 B,int tag,
                   float param,vec2 uv,vec2 footprint,bool textured) {
    float pixel=max(footprint.x,footprint.y);
    vec2 slope=vec2(0);
    if (tag==6 && textured) {
        s.f0=vec3(.016);
    } else if (tag==4 && textured) {
        // Authored pigmentation and roughness replace procedural freckles,
        // stubble and regional darkening. Retain only resolved micro-relief.
        slope=.23*poreSlope(uv,pixel,770.)+.16*poreSlope(uv.yx+.003,pixel,1310.).yx;
        s.f0=vec3(.029);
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
        s.rough=textured ? .03 : .035;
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
    // Flat steel pickets and rail caps receive light on both faces.
    if (tag==19 && dot(geom,V)<0.) {
        geom=-geom;
        B=-B;
    }
    // Paving finishes use metric UVs, forest terrain retains tile UVs
    // for the climate grid and projects the soil in the planet frame.
    bool paved = maps!=0u && tag>=11 && tag<=16;
    bool meadow = paved && tag==15;
    bool concrete = tag==13 || tag==14;
    bool planetTerrain = surfaceData.x >= 0. && surfaceData.y >= 1. && surfaceData.y < 1.5;
    bool forest = planetTerrain && maps!=0u;
    float soilCoverage = 0.;
    vec2 uv = texCoord;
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
    if (forest) {
        vec3 p = scene.settings.w > 0. ? world + scene.eye.xyz : world;
        // Dominant-axis projection keeps sampling density near both poles.
        vec3 axis = abs(scene.sky.xyz);
        vec3 U = axis.z >= max(axis.x,axis.y) ? vec3(1,0,0) :
                 axis.x > axis.y ? vec3(0,1,0) : vec3(0,0,1);
        vec3 W = U.zxy;
        uv = vec2(dot(p,U),dot(p,W))*.25;
        T = unitVector(U-geom*dot(geom,U));
        B = cross(geom,T)*sign(dot(cross(geom,T),W));
    }
    vec4 albedoSample = texture(albedoMap, uv);
    vec4 orm = (maps & 4u) != 0u ? texture(ormMap,uv) : vec4(1.);
    vec3 mapped = texture(normalMap,uv).xyz * 2. - 1.;
    if (meadow || forest) {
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
    vec3 albedo = forest ? vertexColor : clamp(drawData.baseMetal.rgb * vertexColor * tint, 0., 1.);
    vec2 dx=dFdx(texCoord),dy=dFdy(texCoord);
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
    cutout(albedoSample.a, world);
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
        float mottle = octave(texCoord,.42,footprint);
        float speck = octave(texCoord,39.,footprint);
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
            float gap = 1.-smoothstep(.002,.009+aa,seam);
            float bevel = (1.-smoothstep(.009,.024+aa,seam))*resolved(footprint*9.);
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
            albedo *= vec3(.56,.59,.61);
            float track = abs(surfaceData.x);
            float tire = 1.-smoothstep(.025,.126,abs(abs(track-.49)-.22));
            float edge = smoothstep(.85,1.,track);
            float grain = dot(albedo,vec3(.299,.587,.114));
            float scuff = octave(texCoord*vec2(.23,4.),.7,footprint);
            float paint = 0.;
            vec3 pigment = vec3(.88,.87,.81);
            if (tag==11) {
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
    if (maps==0u && tag==0 && scene.settings.w > 0. && surfaceData.y >= 0. && water < 1.) {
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
    bool climate = scene.fog.w > 0.;
    float elevation = (surfaceData.y - 1.) * 65536.;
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
    if (planetTerrain && climate) {
        uvec4 c = drawData.climate;
        vec4 field = mix(mix(unpackUnorm4x8(c.x), unpackUnorm4x8(c.y), texCoord.x),
                         mix(unpackUnorm4x8(c.z), unpackUnorm4x8(c.w), texCoord.x), texCoord.y);
        float land = 1. - smoothstep(.08,.6,surfaceData.x);
        wet = field.x * land;
        vec3 leaves = mix(vec3(.062,.175,.038), vec3(.44,.169,.037),field.w);
        vec3 substrate = mix(vec3(.32,.215,.114), leaves, smoothstep(.02,.53,field.z));
        float relief = clamp(dot(vertexColor,vec3(.7,1.,.3))+.5,.63,1.22);
        float soil = 1.-smoothstep(.12,.46,slope);
        albedo = mix(albedo,substrate*relief,land*soil*.4)*(1.-.34*wet);
        if (forest) {
            // Fade by range. Screen-space derivatives change abruptly along
            // shallow terrain, even between neighbouring fragment quads.
            float terrainSlope = length(cross(geom,scene.sky.xyz));
            float cover = smoothstep(.018,.17,field.z)*land*(1.-smoothstep(.12,.46,terrainSlope))
                        * (1.-smoothstep(54.,145.,length(world)));
            float damp = .89-.31*wet;
            vec3 litter = albedoSample.rgb * mix(vec3(1.),vec3(1.32,.71,.5),field.w);
            albedo = mix(albedo,litter*damp*(1.+.43*field2(uv*.74)),.97*cover);
            soilCoverage = cover*(1.-field.y);
            N = unitVector(mix(geom,N,soilCoverage));
            orm = mix(vec4(1.),orm,soilCoverage);
        }
        albedo = mix(albedo,vec3(.81,.88,.96),field.y*land);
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
    float metal = drawData.baseMetal.w * orm.b;
    Surface s = Surface(albedo, mix(vec3(.04), albedo, metal), metal, clamp(drawData.emissiveRough.w, .05, 1.));
    if (tag>=4 && tag<=8) detailSurface(s,N,T,B,tag,surfaceData.x,texCoord,uvPixel,maps!=0u);
    else if (surfaceData.y < 0.) s.rough = mix(.69,.225,glazing);
    else if (survey) {
        s.rough = mix(.78, .19, water);
        s.f0 = mix(s.f0, vec3(.0204), water);
    } else if (!paved && scene.settings.w > 0.)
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
    vec3 sun = scene.sunColor.rgb * scene.lightDirection.w;
    float cosine=max(dot(geom,L),0.);
    float shadow=visibility(lightSpace,cosine);
    // Blur incident shadowing across a millimetre of tissue only where
    // the directional map resolves it. Local lights retain their full contrast.
    if (tag==4 && orm.a>0. && scene.eye.w>0.) {
        float radius=.0015*length(transpose(mat3(scene.lightVP))[0]);
        if (radius*textureSize(shadowMap,0).x>2.) {
            float sum=0.;
            for(int i=0;i<6;++i) {
                float angle=float(i)*pi/3.;
                vec2 offset=radius*vec2(cos(angle),sin(angle));
                sum+=visibility(lightSpace+vec4(offset,0.,0.),cosine);
            }
            shadow=mix(shadow,sum/6.,.62*orm.a);
        }
    }
    // Strand UV sheets run along V, except for horizontal eyebrow strips.
    if (tag==6 && maps!=0u) {
        // Double sided ribbons expose their backs as the head turns. Orient
        // both sides to the viewer and vary the fibre tangent within a clump.
        if (dot(N,V)<0.) N=-N;
        if (surfaceData.x>.5) {
            vec2 slope=(maps & 2u)!=0u ? mapped.xy*drawData.factors.y : vec2(0.);
            T=unitVector(B+.40*slope.x*T+.14*slope.y*N);
        }
    }
    vec3 sunlight;
#ifdef OMG_ALPHA_CUTOUT
    if (botanical)
        sunlight = leafScatter(s,N,V,L,underside);
    else
#endif
        sunlight = response(s,N,V,L,T,tag,surfaceData.x,orm.a);
    vec3 direct = sun * sunlight * shadow;
    int count = clamp(int(scene.settings.y), 0, 16);
    for (int i = 0; i < count; ++i)
        direct += localContribution(scene.lights[i],s,N,V,T,tag,surfaceData.x,orm.a);
    vec3 indirect;
    if (survey) {
        // Use the actual radial surface, independent of which face of the
        // planet the survey occupies. The wind perturbs only the light.
        float skyElevation = clamp(dot(reflect(-V, N), geom), 0., 1.);
        vec3 haze = climate ? scene.fog.rgb : vec3(.65,.82,1.03);
        vec3 sky = mix(haze * vec3(.12,.27,.62), haze, exp(-4.6*skyElevation));
        vec3 F = fresnel(s.f0, dot(N,V));
        indirect = haze*.24*s.albedo*(1.-F) + sky*F*mix(.115,1.,water);
    } else if (dot(scene.sky.xyz,scene.sky.xyz) > .5) {
        // A chart may use Z up or a planetary tangent frame. Do not reflect
        // a fixed studio light in its windows as the camera crosses a tile.
        indirect = outdoorEnvironment(s,N,V,scene.sky.xyz,scene.fog.rgb);
        if (scene.sky.w < -.5)
            indirect = walkIndirect(indirect,s.albedo,scene.fog.rgb,L.z);
    } else {
        indirect = environment(s, N, V);
    }
#ifdef OMG_ALPHA_CUTOUT
    // Transmitted skylight comes from the opposite hemisphere. Keep the
    // high-frequency vein relief in the direct response.
    if (botanical)
        indirect = (underside ? .018 : .065)*smoothstep(.0,.4,dot(N,V))*indirect + s.albedo * (.22 + .32*max(dot(N,scene.sky.xyz),0.))
                   * (vec3(.57,.54,.42)*smoothstep(-.15,.22,dot(scene.sky.xyz,L)) + .34*scene.fog.rgb);
#endif
    // Rough, porous surfaces have weak, highly diffuse sky reflections.
    if (paved || forest) {
        float daylight = smoothstep(-.14,.32,dot(scene.sky.xyz,L));
        indirect = mix(indirect,s.albedo*(vec3(.075,.065,.05)*daylight+scene.fog.rgb*.31),.93*(paved ? 1. : soilCoverage));
    }
    if (tag==9 || tag==10) {
        vec3 reflection = automotiveSky(N,V,scene.sky.xyz,scene.fog.rgb,L,s.rough);
        float daylight = smoothstep(-.14,.32,dot(scene.sky.xyz,L));
        vec3 F = fresnel(s.f0,dot(N,V));
        if (tag==10) {
            // Denser tint and the recessed seal reduce reflected skylight
            // at the edges of each curved pane.
            float seal = smoothstep(0.,.085,min(texCoord.x,1.-texCoord.x));
            reflection *= mix(.54,1.,seal)*(.72+.24*texCoord.y);
        }
        if (tag==9) {
            // Dielectric clearcoat on the metallic base layer.
            vec3 coat = fresnel(vec3(.043),dot(N,V));
            F = coat + (1.-coat)*(1.-coat)*F;
        }
        indirect = s.albedo * .13 + daylight * F * reflection * 1.7;
    }
    vec3 hdr = direct + indirect * (drawData.factors.x * orm.r) + drawData.emissiveRough.rgb;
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
    if (scene.sky.w<-.5 && !paved && surfaceData.x< -1.) {
        float dusk = 1.-smoothstep(-.08,.21,L.z);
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
    if (climate) {
        hdr = mix(hdr,scene.fog.rgb,1.-exp(-length(world)*scene.fog.w));
    }
    if (drawData.factors.w > 0.) {
        vec2 edge = min(texCoord, 1. - texCoord) / max(fwidth(texCoord), vec2(1.e-6));
        vec3 levelColor = .55 + .43*cos(drawData.factors.w*1.47 + vec3(0., 2., 4.));
        hdr = mix(vec3(.02), levelColor * (.42+.65*max(0.,dot(geom,L))),
                  smoothstep(.25,1.2,min(edge.x,edge.y)));
    }
    float alpha = scene.sky.w<-.5 ? detailTag : 1.;
#ifdef OMG_ALPHA_CUTOUT
    if (tag==6 && scene.sky.w<-.5) alpha = strandTag;
#elif defined(OMG_TRANSITION)
    if (!covered(world)) terminateInvocation;
    if (scene.sky.w<-.5)
        alpha = shellTag + float((uint(-drawData.factors.w)>>11u)&2047u)/2047.;
#endif
    if (tag==4)
        alpha = encodeSkin(orm.a);
    outColor = vec4(clamp(hdr, 0., 65504.), alpha);
}
