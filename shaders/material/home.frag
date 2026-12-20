#version 450
#ifdef OMG_TRANSITION
#extension GL_EXT_terminate_invocation : require
#endif
#include "common/scene.glsl"
#include "common/draw.glsl"
#ifdef OMG_TRANSITION
#include "common/coverage.glsl"
#endif
#include "common/walk_coverage.glsl"
#include "lighting/brdf.glsl"
#include "shadow/filter.glsl"

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 n;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec4 t;
layout(location = 4) in vec2 uv;
layout(location = 5) in vec4 lightSpace;
layout(location = 6) in vec2 surfaceData;
// Keep the full mesh signature. DXC places SV_Position after these registers
// in the coverage pass, including on fragments that do not shade terrain.
layout(location = 7) in vec4 substrate;
layout(location = 8) in vec4 ecology;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outSpecular;

// All frequencies refer to metric UVs. Attenuate detail before reaching
// the Nyquist limit. The material selector matches home::Finish.
float hash(ivec2 i) {
    uvec2 p = uvec2(i) * uvec2(1597334677u,3812015801u);
    uint h = (p.x ^ p.y) * 2246822519u;
    return float(h ^ (h >> 16)) * (1. / 4294967296.);
}
float noise2(vec2 p) {
    ivec2 i = ivec2(floor(p));
    vec2 f = fract(p);
    f = f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+ivec2(1,0)),f.x),
               mix(hash(i+ivec2(0,1)),hash(i+1),f.x),f.y) - .5;
}
float resolve(float freq,float width) { return 1.-smoothstep(.27,.88,width*freq); }
float grain(vec2 p, float freq, float width) {
    return resolve(freq,width) * noise2(p*freq);
}
#include "material/interior.glsl"

void finish(int type, vec2 p, float width, vec2 footprint, inout vec3 color, inout float rough, out vec2 slope) {
    slope = vec2(0.);
    if (type == 25) {
        // Terrazzo aggregate is in metres, filtered at the glancing footprint.
        // Cell-sized flecks never cross their boundaries, so the field is
        // continuous on the matrix even when the chip colour changes.
        const float frequency = 91.;
        vec2 q = p * frequency;
        ivec2 cell = ivec2(floor(q));
        float random = hash(cell);
        vec2 offset = vec2(hash(cell + ivec2(13,37)), hash(cell + ivec2(29,53)));
        float d = length((fract(q)-(.5+.30*(offset-.5)))*vec2(1.,1.4));
        float radius = .12+.18*hash(cell+ivec2(31,9));
        float aa = clamp(.75*width*frequency, .025, .19);
        float fleck = (1.-smoothstep(radius-aa,radius+aa,d))*resolve(frequency,width);
        vec3 mineral = mix(vec3(.22,.19,.13), vec3(.57,.62,.64), step(.55,random));
        color = mix(color*(1.+.12*grain(p,14.,width)), mineral, fleck*.65);
        rough += .09*fleck;
    } else if (type == 1 || type == 13 || type == 24) {
        if (type != 1) {
            // Stagger plank joints and vary the stain and clear coat per board.
            vec2 dim = type==24 ? vec2(1.63,.255) : vec2(1.28,.172);
            float row = floor(p.y/dim.y);
            p.x += row*.42 + .071*hash(ivec2(row,2));
            float variant = hash(ivec2(floor(p/dim)))-.5;
            vec2 edge = fract(p/dim)-.5;
            vec2 d = (.5-abs(edge))*dim;
            vec2 groove = 1.-smoothstep(vec2(.0003),vec2(.0026+width),d);
            groove *= min(1.,.004/max(.0001,width));
            float line = max(groove.x,groove.y);
            color *= 1.-.57*line + .26*variant*resolve(5.,width);
            rough += .09*variant;
            slope -= sign(edge)*groove*.17;
            p.y += variant*1.54;
        }
        float warp = noise2(p*vec2(1.8,5.));
        p.y += .018*warp+.0021*grain(p,32.,width);
        float growth = grain(p*vec2(.11,1.),38.,width);
        float fiber = grain(p*vec2(.047,1.),280.,width);
        float vein = sin(p.y*440.+growth*5.)*resolve(89.,width);
        color *= 1.+.205*growth+.27*fiber+.045*vein+.12*warp;
        slope.y += fiber*.065+vein*.012;
        rough += .074*fiber;
    } else if (type == 15 || type == 18) {
        // Quarter-sawn stiles and continuous book-matched panel veneer.
        // The rails have their grain basis turned by 90 degrees in the mesh.
        float across=max(footprint.x,.155*footprint.y);
        float along=footprint.y;
        // The saw cuts through the tree at a shallow angle. Circles in
        // cross-section become arcs on a face and long streaks on a stile.
        vec2 wood=p+vec2(3.516,2.179);
        float slow=noise2(wood*vec2(6.,1.36));
        float bend=noise2(wood*vec2(23.,4.35));
        float contour=wood.x+slow*.062+bend*.009;
        float fine=grain(vec2(contour,wood.y*.27),61.,width);
        float corrugated=contour+.0017*fine;
        // Skip the whole group once its coarsest band is unresolved.
        float grainLine=0., fiber=0., streak=0., vessel=0., pores=0., speck=0.;
        if (across*93.<.88) {
            grainLine=grain(vec2(contour,wood.y*.076),93.,across);
            fiber=grain(vec2(corrugated,wood.y*.076),177.,across);
            // The pore, streak and fine surface bands all fade to zero
            // by this footprint. Avoid evaluating their noise beyond it.
            if (across*332.<.88) {
                streak=grain(vec2(corrugated,wood.y*.041),332.,across);
                vessel=grain(vec2(corrugated,wood.y*.155),496.,across);
                pores=smoothstep(.082,.44,-vessel);
                speck=grain(wood,349.,width);
            }
        }
        float radial=mod(corrugated+.11,.243)-.1215;
        float depth=.065+.086*noise2(wood*vec2(3.,2.75))+.008*bend;
        float radius=length(vec2(radial,depth));
        float radialWidth=across*(abs(radial)/radius+.16)+along*.16;
        // As the cut gets closer to the tangent the apparent spacing
        // rises. A dark band marks the end of each season's growth.
        float stain=grain(vec2(radius,wood.y*.026),64.,radialWidth);
        float phase=radius*127.+stain*.76+.16*sin(radius*218.)+.36*fine+.17*grainLine;
        float stripe=.5+.5*cos(2.*pi*phase);
        float ring=(.27-stripe*stripe*stripe*stripe)*resolve(167.,radialWidth);
        float strength=type==15?1.:.18;
        float tone=.37*slow+.32*stain+.18*ring+.315*fiber+.26*streak+.29*grainLine;
        tone+=.27*speck+.185*vessel-.36*pores;
        color*=1.+strength*tone;
        color*=1.+strength*(vec3(.09,.14,.22)*bend+vec3(-.078,.019,.13));
        rough+=.035*stain+strength*(.082*fiber+.146*vessel+.062*pores);
        slope.x=(.045*ring+.061*fiber+.077*streak+.07*vessel)*strength;
        slope.y=.013*bend+.041*speck;
    } else if (type == 17) {
        float brush = grain(p*vec2(.033,1.),430.,width);
        float age = grain(p,21.,width);
        color *= 1.+.10*age+.18*brush;
        slope.y = .085*brush;
        rough += .06*age+.078*brush;
    } else if (type == 21) {
        // Survey-space details, continuous across individual parcels.
        // The wetness and vegetation weights travel in the UV channels.
        float wet = smoothstep(.05,.94,uv.y);
        float blades = smoothstep(.045,.39,color.g-color.r)*uv.x*(1.-wet);
        float turf = smoothstep(.012,.084,color.g-max(color.r,color.b))*uv.x*(1.-wet);
        float plant = clamp(max(blades,turf),0.,1.);
        float patchTone = grain(p,.94,width)+.45*grain(p,4.5,width);
        float soil = grain(p,24.,width);
        float leaf = grain(p*vec2(.57,1.)+.022*soil,138.,width);
        color *= mix(vec3(1.),vec3(.94,.69,.41),plant);
        color *= 1.+(1.-wet)*(.29*patchTone+.18*soil+.28*leaf+
                 plant*(.20*patchTone+.38*soil+.90*leaf));
        color.r += .038*plant*patchTone;
        slope += vec2(soil+.65*leaf,leaf-.38*soil)*mix(.16,.72,plant)*(1.-wet);
        rough = mix(.86+.094*plant,.24,wet);
    } else if (type == 22) {
        float pile = grain(p*vec2(.68,1.),243.,width);
        float tufts = grain(p,66.,width);
        float edge = min(.544-abs(p.x),.215-abs(p.y));
        float band = min(abs(edge-.024)-.008,abs(edge-.048)-.003);
        vec2 repeat = vec2(abs(fract(p.x/.177+.5)-.5)*.177,abs(p.y));
        float diamond = abs(repeat.x+repeat.y*.74-.061)-.007;
        float stencil = min(band,max(abs(p.x)-.425,diamond));
        float ink = (1.-smoothstep(-width,width+.0001,stencil))*resolve(24.,width);
        color *= 1.+.88*pile+.43*tufts+.20*grain(p,7.,width);
        color *= 1.-.84*ink;
        slope = vec2(pile-.5*tufts,tufts+.7*pile)*.49;
    } else if (type == 2 || type == 11) {
        float hz = type==2?380.:170.;
        vec2 threads = sin(p*hz*(2.*pi))*resolve(hz,width);
        float flecks = grain(p,150.,width);
        color *= 1.+.24*flecks+.095*threads.x*threads.y+.09*grain(p,6.,width);
        slope = .13*threads + .12*vec2(flecks,-flecks);
    } else if (type == 3 || type == 6 || type == 10) {
        float cloud = grain(p,2.,width)+.37*grain(p,11.,width);
        float sand = grain(p,160.,width);
        color *= 1.+.11*cloud+(type==3?.28:.085)*sand;
        if (type==10) {
            vec2 edge = abs(fract(p/.32)-.5);
            vec2 d = (.5-edge)*.32;
            float gap = (1.-smoothstep(.0004,.0022+width,min(d.x,d.y))) *
                        min(1.,.004/max(.0001,width));
            color *= 1.-.42*gap;
            rough = mix(rough,.86,gap);
        }
        slope += vec2(.028*cloud,.076*sand);
    } else {
        float pigment = grain(p,5.,width);
        float pores = grain(p,122.,width);
        float amount = type==7?.32:type==9?.23:.094;
        color *= 1.+amount*(.52*pigment+.9*pores);
        rough += .054*pores;
        slope += vec2(pores,pigment)*.055;
    }
}

// A horizontal section at each furnishing's measured top casts onto the
// floor below. The projected emitter radius widens the penumbra with
// separation. Restrict the approximation to low receivers, never the sofa
// cushions themselves. This is independent of what fits in the depth image.
float floorShadow(int index, vec2 local, float distanceZ, float above) {
    vec4 info = scene.volumes[index].offsetCountWeight;
    if (above>.16 || above<-.01 || info.z<1. || distanceZ<.1 || scene.eye.w<=0.) return 1.;
    float blocked = 0.;
    for (int j=0;j<min(int(info.z),6);++j) {
        vec4 rect = scene.volumes[index].rectangles[j];
        float h = scene.volumes[index].heights[j/4][j%4];
        float u = clamp((h-above)/distanceZ,0.,1.);
        vec2 q = abs(local*(1.-u)-rect.xy) - max(rect.zw-.014,vec2(.01));
        float d = length(max(q,vec2(0.))) + min(max(q.x,q.y),0.);
        float width = .024+.228*u;
        blocked = max(blocked,1.-smoothstep(-width,width,d));
    }
    return 1.-.88*blocked*info.w*scene.eye.w*(1.-smoothstep(.035,.16,above));
}
// A ray from the emitter must pass both edges of the reveal and reach
// the neighbour, not merely be close to its wall. Source-relative metres
// avoid cancellation in settlements far from the camera origin.
float crossing(int i,vec3 ray,vec4 gate,vec4 h) {
    vec4 room=scene.volumes[i].adjacent;
    vec2 q=abs(ray.xy-room.xy)-room.zw;
    float boundary=max(max(q.x,q.y),max(h.x-ray.z-.22,ray.z-h.y-.48));
    if (boundary>=.08) return 0.;
    float width=length(gate.zw);
    vec2 normal=gate.zw/width;
    float reach=dot(ray.xy,normal);
    float plane=dot(gate.xy,normal);
    if (reach<plane-.002 || reach<=.001) return 0.;
    vec2 tangent=vec2(-normal.y,normal.x);
    vec2 fraction=min(vec2(1.),(plane+vec2(-h.z,h.z))/reach);
    vec2 lateral=dot(tangent,ray.xy)*fraction-dot(tangent,gate.xy);
    vec2 z=ray.z*fraction;
    vec2 edge=max(abs(lateral)-width,max(h.x-z,z-h.y));
    vec2 radius=.005+.092*(1.-fraction);
    vec2 visibility=1.-smoothstep(-radius,radius,edge);
    return min(visibility.x,visibility.y)*(1.-smoothstep(.005,.08,boundary));
}
float cross2(vec2 a,vec2 b) { return a.x*b.y-a.y*b.x; }
float leafShadow(int i,vec3 ray,vec4 h) {
    vec4 slab=scene.volumes[i].leaf;
    vec2 axis=slab.zw-slab.xy;
    float den=cross2(ray.xy,axis);
    if (abs(den)<.00001) return 1.;
    float t=cross2(slab.xy,axis)/den;
    if (t<=0. || t>=1.) return 1.;
    float u=cross2(slab.xy,ray.xy)/den;
    float span=length(axis), off=abs(u-.5)*span;
    float z=ray.z*t;
    float edge=max(off-.5*span-.012,max(h.x-z,z-h.y));
    float blur=.008+.104*(1.-t);
    float opaque=1.-smoothstep(-blur,blur,edge);
    // The glass region transmits part of the incident light. Fine
    // glazing bars stay in the sun shadow map.
    if (h.w>0.) {
        float glass=max(off-h.w,max(h.x+.25-z,z-h.y+.14));
        opaque*=.38+.62*smoothstep(-blur,blur,glass);
    }
    return 1.-opaque;
}
vec3 lampContribution(int index, Surface s, vec3 N, vec3 V, inout float occlusion) {
    LocalLight lamp = scene.lights[index];
    // Street spotlights have no room volume or portal.
    if (planetary() && lamp.directionOuter.w>=-1. && !sheltered()) return vec3(0.);
    vec3 delta = lamp.positionRange.xyz-world;
    float d2 = dot(delta,delta), r = lamp.positionRange.w;
    if (d2>=r*r) return vec3(0);
    vec2 x = lamp.directionOuter.xy;
    vec2 local = -vec2(dot(x,delta.xy),dot(vec2(-x.y,x.x),delta.xy));
    vec2 q = abs(local-scene.volumes[index].offsetCountWeight.xy)-lamp.params.xy;
    // Room bounds in the luminaire's oriented frame. A narrow falloff
    // at the jamb avoids lighting a different flat through a solid wall.
    float outside = max(max(q.x,q.y),max(lamp.params.z-world.z,world.z-lamp.params.w));
    vec4 gate=scene.volumes[index].doorway;
    float through=1.;
    float attenuation=1.-smoothstep(.021,.12,outside);
    if (dot(gate.zw,gate.zw)>.001) {
        vec3 ray=vec3(local,-delta.z);
        vec4 h=scene.volumes[index].reveal;
        if (outside>.021)
            attenuation=max(attenuation,crossing(index,ray,gate,h));
        if (attenuation<=0.) return vec3(0.);
        through=leafShadow(index,ray,h);
    }
    if (attenuation<=0.) return vec3(0.);
    float fade=attenuation*(1.-d2/(r*r));
    float base = lamp.colorIntensity.w*fade*fade*through/max(.32,d2);
    float shadow = floorShadow(index,local,delta.z,world.z-lamp.params.z);
    occlusion = min(occlusion, 1.-.38*(1.-shadow)*min(1.,lamp.colorIntensity.w*.2));
    vec3 L = unitVector(delta);
    // Approximate a single diffuse return, limited by room area. Keep
    // specular and directional lighting separate from this low-frequency term.
    float area = 4.*lamp.params.x*lamp.params.y;
    float bounce = .09*lamp.colorIntensity.w*fade*mix(through,1.,.12)/(4.+area);
    return lamp.colorIntensity.rgb*(base*shadow*scatter(s,N,V,L)
           + bounce*s.albedo*(1.-s.metal)*(.5+.5*shadow));
}
void main() {
#ifdef OMG_TRANSITION
    // Instanced hydrometeors share the depth-tested glazing pipeline.
    // Perspective interpolation of a constant float can differ by an ulp.
    if (round(surfaceData.x) == -64.) {
        float opacity=drawData.emissiveRough.w*(1.-smoothstep(.18,1.,length(uv)));
        float range=distance(world,scene.eye.xyz);
        opacity*=smoothstep(.85,2.25,range);
        outColor=vec4(vertexColor*drawData.emissiveRough.rgb,opacity);
        outSpecular=vec4(1.,0.,0.,opacity);
        return;
    }
#endif
    vec3 G=unitVector(n), V=unitVector(scene.settings.w>0. ? -world : scene.eye.xyz-world);
    vec3 T=unitVector(t.xyz-G*dot(G,t.xyz)), B=cross(G,T)*sign(t.w);
    vec3 L=unitVector(scene.lightDirection.xyz);
    vec3 c=vertexColor*drawData.baseMetal.rgb;
    int type = int(round(-2.-surfaceData.x));
    // Integrate a welded security screen over the pixel footprint. A
    // distant panel converges to the covered area instead of broken wires.
    if(type==31){
        // Satin epoxy reflects the ceiling grid in the lab's metre chart.
        vec2 q=uv+V.xy*(7.6/max(.085,V.z));
        vec2 gap=abs(fract((q-vec2(169.65,15.82))/vec2(2.724,3.729)+.5)-.5);
        float blur=.06+.24*pow(1.-abs(V.z),2.);
        float lamp=(1.-smoothstep(.18-blur,.2+blur,gap.x))*(1.-smoothstep(.25-blur,.29+blur,gap.y));
        float alpha=.153*lamp*(.79+noise2(uv*24.));
        outColor=vec4(.62,.771,.834,alpha);
        outSpecular=vec4(1.,0.,0.,alpha);
        return;
    }
    if(type==29){
        vec2 edge=abs(uv*2.-1.);
        float alpha=.76*(1.-smoothstep(.36,1.,length(edge*edge)));
        outColor=vec4(.004,.006,.009,alpha);
        outSpecular=vec4(1.,0.,0.,alpha);
        return;
    }
    if(type==30){
        vec3 R=reflect(-V,faceforward(G,-V,G));
        vec2 ceiling=world.xy+R.xy*(6.2-world.z)/max(.01,R.z);
        vec2 gap=abs(fract(ceiling/vec2(2.724,3.729))-.5);
        float strip=(1.-smoothstep(.15,.22,gap.x))*(1.-smoothstep(.25,.34,gap.y))*smoothstep(.12,.43,R.z);
        float alpha=.062+.046*pow(1.-abs(dot(G,V)),5.)+.125*strip;
        outColor=vec4(mix(vec3(.127,.275,.341),vec3(1.15,1.23,1.42),strip),alpha);
        outSpecular=vec4(1.,0.,0.,alpha);
        return;
    }
    if(type==28) {
        // The clearcoat transmits the mirrored street pass through low spots.
        // Coarse aggregate breaks up the water film between wheel paths.
        float width=max(length(dFdx(uv)),length(dFdy(uv)));
        float pore=grain(uv,103.,width)+grain(uv,41.,width);
        float patchiness=noise2(uv*vec2(.27,.78))+.45*grain(uv,2.71,width)+.21*grain(uv,6.,width);
        float track=abs(abs(uv.y)-4.25);
        float pool=smoothstep(-.22,.32,patchiness+.12*pore+.13*cos(track*3.1));
        float grazing=pow(1.-abs(V.z),3.);
        float grains=grain(uv*vec2(1.2,3.6),6.,width);
        pool=smoothstep(.512,.928,pool+.544*grains+.262*pore);
        pool*=.56+.44*smoothstep(-.29,.28,noise2(uv*vec2(.98,1.784)));
        float alpha=1.-(.009+.419*pool)*(.21+.79*grazing);
        vec3 asphalt=vec3(.051,.059,.065)*(1.+.65*pore+.32*patchiness+.446*grains);
        vec3 R=reflect(-V,vec3(0,0,1));
        vec3 reflected=scene.sunColor.rgb*pow(max(0.,dot(L,R)),152.);
        vec3 road=(asphalt*(.61+.61*L.z)+reflected*.62)*(.77+.38*pool);
        outColor=vec4(road,alpha);
        outSpecular=vec4(1.,0.,0.,alpha);
        return;
    }
    if (type==27) {
        vec2 d = abs(uv*2.-1.);
        float coverage=.74*(1.-smoothstep(.34,1.,length(d*d)));
        outColor=vec4(.002,.004,.008,coverage);
        outSpecular=vec4(1.,0.,0.,coverage);
        return;
    }
    if (type==24) {
        vec2 cell=uv/vec2(.063,.072);
        vec2 diameter=vec2(.004)/vec2(.063,.072);
        vec2 span=max(fwidth(cell),vec2(1e-5));
        vec2 lo=cell-.5*span, hi=cell+.5*span;
        vec2 wire=((floor(hi)-floor(lo))*diameter+
                   min(fract(hi),diameter)-min(fract(lo),diameter))/span;
        float coverage=1.-(1.-wire.x)*(1.-wire.y);
        outColor=vec4(c,coverage);
        outSpecular=vec4(1.,0.,0.,coverage);
        return;
    }
    vec2 metric = type==21 || type<0 ? world.xy : uv;
    vec2 dx=dFdx(metric), dy=dFdy(metric);
    float width=max(length(dx),length(dy));
    vec2 footprint=max(abs(dx),abs(dy));
    float metal = type==17?.92:type==4?.89:type==5?.78:.0;
    float ao = 1.;
    float rough=surfaceData.y;
    vec2 slope;
    bool moulding = type==19 || type==20;
    bool plank = type==23;
    if (type==26) {
        // Large planar screen panels mirror the real platform light spacing.
        // The repeating residential rippled-glass finish distorts these strips.
        slope = vec2(0.);
    } else if (type<0) {
        // Existing street and roof geometry has no interior finish code.
        rough = max(.78,rough);
        float chips = grain(metric,56.,width);
        float sand = grain(metric,172.,width);
        c *= 1.+.27*chips+.46*sand+.105*grain(metric,3.4,width);
        slope = vec2(chips,sand)*.16;
    } else {
        // Only the Planet interior draw supplies the complete atlas tuple.
        int slot = drawData.factors.z < 0. ? interiorSlot(type) : analytic;
        if (slot != analytic) {
            float pixel = max(.33*width,sqrt(abs(dx.x*dy.y-dx.y*dy.x)));
            interiorFinish(slot,type,metric,pixel,c,rough,metal,ao,slope);
        } else {
            int finishType = type==25 ? 14 : (plank || type==19) ? 15 : type==20 ? 18 : type;
            finish(finishType,metric,width,footprint,c,rough,slope);
        }
        if (plank) {
            // The mesh carries the actual 1.75 mm V-cut. Integrate both
            // slopes over the pixel footprint. Clipping the span at the
            // two shoulders also handles samples just outside the joint.
            float pitch = -surfaceData.x-2.-float(type);
            float d = metric.x > .5*pitch ? metric.x-pitch : metric.x;
            float r = max(.5*(abs(dx.x)+abs(dy.x)),.00001);
            const float bevel = .0035;
            vec2 ends = clamp(d+vec2(-r,r),-bevel,bevel);
            float coverage = (ends.y-ends.x)/(2.*r);
            float tilt = (abs(ends.y)-abs(ends.x))/(2.*r);
            float valley = coverage-dot(ends*abs(ends),vec2(-1.,1.))/(4.*r*bevel);
            c *= 1.-.14*coverage-.67*valley;
            // The slope takes the values -1, 0, +1. Its second moment
            // is the covered fraction. Broaden unresolved highlights.
            float variance = max(coverage - tilt*tilt,0.);
            rough += .21*coverage+.36*variance;
            slope.x -= .5*tilt;
        }
    }
    vec3 N=unitVector(G+T*slope.x+B*slope.y);
    c=clamp(c,0.,1.);
    Surface s=Surface(c,mix(vec3(.04),c,metal),metal,clamp(rough,.062,1.));
    vec3 sun=scene.sunColor.rgb*scene.lightDirection.w;
    vec3 f=scene.fog.rgb;
    vec3 hdr;
    float alpha=detailTag;
    if(type==14 || type==16 || type==25 || type==26) {
        float flute = sin(uv.x*2.*pi/.015)*resolve(67.,width);
        if (type==16) N=unitVector(N+.39*flute*T);
        N=faceforward(N,-V,G);
        float grazing=pow(1.-clamp(dot(N,V),0.,1.),5.);
        vec3 R=reflect(-V,N);
        vec3 sky=mix(f*vec3(.24,.39,.65),f,exp(-4.*max(R.z,.0)));
        if(planetary()) sky=sampleSkyReflection(R,scene.sky.xyz,L,.12);
        hdr=mix(f*.075,sky,smoothstep(-.25,.25,R.z));
        hdr+=sun*pow(max(dot(R,L),0.),128.);
        // Tint the reflection with the actual glass. Absorption and the
        // intensity of the sky increase the contrast against a lit room.
        hdr*=mix(vec3(.81),c,.25)+vec3(.08);
        alpha=.177+.61*grazing;
        // Platform glazing reflects the three ceiling strips. UV height is in metres
        // from the sill and all panes share the platform's longitudinal axis.
        if (type==26) {
            float reach = (3.895-uv.y)*abs(R.y)/max(.001,R.z);
            float gap = min(abs(reach-1.81),min(abs(reach-5.02),abs(reach-7.765)));
            float aa = max(.026,fwidth(reach));
            float strip = (1.-smoothstep(.084,.124+aa,gap))*min(1.,.119/aa)*step(.0,R.z);
            float edge = exp(-128.*min(uv.x,1.-uv.x));
            hdr = vec3(.067,.123,.141)+vec3(.96,1.19,1.32)*strip+edge*.41;
            alpha = .146+.22*grazing+.12*edge;
        }
        if (type==25 && dot(G,V)>0.) {
            hdr*=vec3(.16,.24,.28);
            alpha=.52+.31*grazing;
        }
        if (type==16) {
            hdr += vec3(.11,.159,.151)*(.78+.42*flute)*(.18+1.4*max(f.g,.02));
            alpha = min(.89,.47+.105*flute+.34*grazing);
        }
    } else {
        vec3 light=sun*scatter(s,N,V,L)*visibility(lightSpace,max(dot(G,L),0.));
        int count=clamp(int(scene.settings.y),0,16);
        float occlusion=1.;
        for(int i=0;i<count;i++) light+=lampContribution(i,s,N,V,occlusion);
        vec3 indirect=combined(outdoorEnvironment(s,N,V,vec3(0,0,1),f));
        if (type==21)
            indirect=mix(indirect,(s.albedo*f)*vec3(.25,.32,.37),smoothstep(.38,.94,s.rough));
        // A grazing ray in a carved cove sees the opposing lip, not the
        // unobstructed sky. Approximate its diffuse return in the recess.
        if (moulding)
            indirect=mix(s.albedo*f*.17,indirect,smoothstep(.06,.49,dot(N,V)));
        indirect=walkIndirect(indirect,s.albedo,f,L.z);
        hdr=light+indirect*drawData.factors.x*occlusion*ao+drawData.emissiveRough.rgb;
        if(type==17) {
            // Curved metal picks up the bright band along the horizon.
            vec3 R=reflect(-V,N);
            hdr+=c*f*(.11+.82*exp(-abs(R.z-.19)*5.5));
        }
        if(type==12) hdr+=c*1.85*(planetary()?scene.weatherMotion.w:1.-smoothstep(-.08,.21,L.z));
    }
#ifdef OMG_TRANSITION
    // Glazing shares this path for both full and partial coverage.
    if (drawData.factors.w<0.) {
        if (!covered(world)) terminateInvocation;
        if (alpha==detailTag) alpha=detailTag+(1.-float(uint(-drawData.factors.w)&2047u)/2047.);
    }
#endif
    outColor=vec4(max(hdr,vec3(0.)),alpha);
    // Continue the accumulated sky coverage through glazing.
    outSpecular=vec4(1.,0.,0.,alpha);
}
