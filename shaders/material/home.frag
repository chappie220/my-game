#version 450
#extension GL_EXT_terminate_invocation : require
#include "common/scene.glsl"
#include "common/draw.glsl"
#include "common/coverage.glsl"
#include "lighting/brdf.glsl"
#include "shadow/filter.glsl"

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 n;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec4 t;
layout(location = 4) in vec2 uv;
layout(location = 5) in vec4 lightSpace;
layout(location = 6) in vec2 surfaceData;
layout(location = 0) out vec4 outColor;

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
void finish(int type, vec2 p, float width, inout vec3 color, inout float rough, out vec2 slope) {
    slope = vec2(0.);
    if (type == 1 || type == 13) {
        if (type == 13) {
            // Stagger plank joints and vary the stain and clear coat per board.
            vec2 dim = vec2(1.28,.172);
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

vec3 lampContribution(LocalLight lamp, Surface s, vec3 N, vec3 V) {
    vec3 delta = lamp.positionRange.xyz-world;
    float d2 = dot(delta,delta), r = lamp.positionRange.w;
    if (d2>=r*r) return vec3(0);
    vec2 x = lamp.directionOuter.xy;
    vec2 q = abs(vec2(dot(x,delta.xy),dot(vec2(-x.y,x.x),delta.xy)))-lamp.params.xy;
    // Room bounds in the luminaire's oriented frame. A narrow falloff
    // at the jamb avoids lighting a different flat through a solid wall.
    float outside = max(max(q.x,q.y),max(lamp.params.z-world.z,world.z-lamp.params.w));
    float fade = (1.-smoothstep(.021,.125,outside))*(1.-d2/(r*r));
    float base = lamp.colorIntensity.w*fade*fade/max(.32,d2);
    vec3 L = unitVector(delta);
    return lamp.colorIntensity.rgb * base * scatter(s,N,V,L);
}
void main() {
    vec3 G=unitVector(n), V=unitVector(scene.eye.xyz-world);
    vec3 T=unitVector(t.xyz-G*dot(G,t.xyz)), B=cross(G,T)*sign(t.w);
    vec3 L=unitVector(scene.lightDirection.xyz);
    vec3 c=vertexColor*drawData.baseMetal.rgb;
    int type = int(round(-2.-surfaceData.x));
    float width=max(length(dFdx(uv)),length(dFdy(uv)));
    float rough=surfaceData.y;
    vec2 slope;
    finish(type,uv,width,c,rough,slope);
    vec3 N=unitVector(G+T*slope.x+B*slope.y);
    float metal = type==4?.89:type==5?.78:.0;
    c=clamp(c,0.,1.);
    Surface s=Surface(c,mix(vec3(.04),c,metal),metal,clamp(rough,.062,1.));
    vec3 sun=scene.sunColor.rgb*scene.lightDirection.w;
    vec3 f=scene.fog.rgb;
    vec3 hdr;
    float alpha=1.;
    if(type==14) {
        N=faceforward(N,-V,G);
        float grazing=pow(1.-clamp(dot(N,V),0.,1.),5.);
        vec3 R=reflect(-V,N);
        vec3 sky=mix(f*vec3(.24,.39,.65),f,exp(-4.*max(R.z,.0)));
        hdr=mix(f*.075,sky,smoothstep(-.25,.25,R.z));
        hdr+=sun*pow(max(dot(R,L),0.),128.);
        alpha=.115+.56*grazing;
    } else {
        vec3 light=sun*scatter(s,N,V,L)*visibility(lightSpace,max(dot(G,L),0.));
        int count=clamp(int(scene.settings.y),0,16);
        for(int i=0;i<count;i++) light+=lampContribution(scene.lights[i],s,N,V);
        vec3 indirect=outdoorEnvironment(s,N,V,vec3(0,0,1),f);
        hdr=light+indirect*drawData.factors.x+drawData.emissiveRough.rgb;
        if(type==12) hdr+=c*1.85;
    }
    if (drawData.factors.w<0. && !covered(world)) terminateInvocation;
    outColor=vec4(clamp(hdr,0.,65504.),alpha);
}
