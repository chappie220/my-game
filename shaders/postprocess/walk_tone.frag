#version 450
#include "common/scene.glsl"
#include "common/film.glsl"
#define OMG_SKY_PASS
#include "lighting/atmosphere.glsl"
#include "common/walk_coverage.glsl"

layout(set = 0, binding = 4) uniform sampler2D hdrImage;
layout(set = 0, binding = 6) uniform sampler2D depthImage;
layout(set = 0, binding = 8) uniform sampler2D specularImage;
layout(location = 0) out vec4 outColor;

// Right, down and forward are the camera axes after Vulkan's Y flip.
// Reconstruct distances in view space, never subtract survey coordinates.
struct Lens {
    vec2 pitch;        // metres per pixel at z = 1
    vec2 clip;         // perspective d = A - B/z or orthographic slope
    bool ortho;
};
Lens camera(vec2 size) {
    mat4 rows = transpose(scene.viewProjection);
    bool ortho = scene.settings.z > .5;
    // Remove the principal-point shift from off-axis perspective rows.
    vec3 right = rows[0].xyz, down = rows[1].xyz;
    if (!ortho) {
        vec3 axis = normalize(rows[3].xyz);
        right -= dot(right,axis)*axis;
        down -= dot(down,axis)*axis;
    }
    vec2 pitch = 2. / size / vec2(length(right), length(down));
    float A = ortho ? length(rows[2].xyz)
                    : dot(rows[2].xyz,rows[3].xyz) / max(dot(rows[3].xyz,rows[3].xyz),1.e-8);
    return Lens(pitch,vec2(A,A * rows[3].w - rows[2].w),ortho);
}
float linearZ(Lens lens, float depth) {
    return lens.ortho ? depth / max(lens.clip.x,1.e-8)
                      : lens.clip.y / max(lens.clip.x-depth,1.e-7);
}

// Reconstruct only a local delta. For perspective, both pixels share
// the term from the centre ray and have a distinct lateral offset.
vec3 sampleDelta(Lens lens, ivec2 px, ivec2 reach, vec2 ray, float centre, ivec2 limit) {
    ivec2 q = clamp(px+reach,ivec2(0),limit);
    float z = linearZ(lens,texelFetch(depthImage,q,0).r);
    float dz = z-centre;
    vec2 offset = vec2(q-px)*lens.pitch;
    return vec3(lens.ortho ? offset : offset*z+ray*dz, dz);
}
const float radius = .50;
float obscurance(vec3 delta,vec3 n,float bias) {
    float d2 = max(1.e-10,dot(delta,delta));
    float elevation = (dot(n,delta)-bias)*inversesqrt(d2)-.047;
    float w = max(0.,1.-d2/(radius*radius));
    return max(.0,elevation*w*w);
}
float visibility(Lens lens,ivec2 px,ivec2 limit,vec2 ray,float z) {
    if (!lens.ortho && z>24.) return 1.;
    float pixel = lens.pitch.y * (lens.ortho ? 1. : z);
    // Choose the continuous side of each silhouette to estimate the local
    // tangent plane. An isolated foreground pixel contributes no self-shadow.
    vec3 l = -sampleDelta(lens,px,ivec2(-1, 0),ray,z,limit);
    vec3 r =  sampleDelta(lens,px,ivec2( 1, 0),ray,z,limit);
    vec3 t = -sampleDelta(lens,px,ivec2( 0,-1),ray,z,limit);
    vec3 b =  sampleDelta(lens,px,ivec2( 0, 1),ray,z,limit);
    vec3 dx = px.x>0 && (px.x==limit.x || abs(l.z)<abs(r.z)) ? l : r;
    vec3 dy = px.y>0 && (px.y==limit.y || abs(t.z)<abs(b.z)) ? t : b;
    if (max(abs(dx.z),abs(dy.z)) > 12.*pixel) return 1.;
    vec3 n = cross(dy,dx);
    n *= inversesqrt(max(dot(n,n),1.e-18));
    float range = clamp(radius/max(pixel,.0001),6.,128.);
    float bias = .12*pixel+.0006;
    float obscured = 0.;
    // Rotate and stagger each spoke so thin geometry never casts the same
    // pattern across a wall. Keep the three radii in metres, independent
    // of the render resolution. Sample the contact region more densely.
    float jitter = fract(52.982 * fract(dot(vec2(px),vec2(.06711056,.00583715))));
    float sine = jitter-.5;
    vec2 dir = vec2(sqrt(1.-sine*sine),sine);
    const mat2 turn = mat2(.5,.8660254,-.8660254,.5);
    vec3 radii = vec3(max(2.,.035*range),max(3.,.14*range),max(5.,.43*range));
    for(int i=0;i<6;++i) {
        vec2 spiral = .23*vec2(-dir.y,dir.x);
        vec3 rings = radii*(.68+.64*fract(jitter*3.+float(i)*.618));
        ivec2 a = ivec2(round((dir-spiral)*rings.x));
        ivec2 b = ivec2(round(dir*rings.y));
        ivec2 c = ivec2(round((dir+spiral)*rings.z));
        float inner = obscurance(sampleDelta(lens,px,a,ray,z,limit),n,bias);
        float middle = obscurance(sampleDelta(lens,px,b,ray,z,limit),n,bias);
        float outer = obscurance(sampleDelta(lens,px,c,ray,z,limit),n,bias);
        float horizon = max(inner,max(middle,outer));
        obscured += .58*horizon+.19*(inner+middle+outer);
        dir = turn*dir;
    }
    float strength = lens.ortho ? .81 : 1.-smoothstep(14.,24.,z);
    return 1.-strength*min(.63,obscured*.238);
}

// Smooth the interleaved integral inside a 2x2 fragment quad. Adjacent
// pixels have opposite signs so the absolute derivative gives their sum
// regardless of lane order. Never blend visibility over a silhouette.
float filterVisibility(ivec2 px, float value, float z, float pixel) {
    float signedValue = ((px.x+px.y)&1)==0 ? value : -value;
    vec2 sums = abs(vec2(dFdxFine(signedValue),dFdyFine(signedValue)));
    vec2 dz = abs(vec2(dFdxFine(z),dFdyFine(z)));
    vec2 delta = sums-2.*value;
    vec2 weight = 1.-smoothstep(1.5,4.,dz/max(pixel,1.e-5));
    weight *= 1.-smoothstep(.12,.36,abs(delta));
    return value+.31*dot(weight,delta);
}
vec3 viewRay(vec2 ray) {
    mat3 axes = transpose(mat3(scene.viewProjection));
    return normalize(normalize(axes[0])*ray.x + normalize(axes[1])*ray.y + normalize(axes[2]));
}
vec3 skyRadiance(vec2 ray) {
    vec3 view=viewRay(ray);
    if (planetary()) return atmosphericView(view,vec3(0.),0.);
    if(scene.sky.w< -1.5) {
        vec2 offset=ray*vec2(4.15,5.1)-vec2(.24,.11);
        return scene.fog.rgb*(.24+1.89*exp(-dot(offset,offset)));
    }
    float h = max(.0,dot(view,scene.sky.xyz));
    float alignment = clamp(dot(view,scene.lightDirection.xyz),0.,1.);
    float horizon = exp2(-6.*h);
    vec3 zenith = scene.fog.rgb * vec3(.23,.51,1.14);
    vec3 haze = scene.fog.rgb * vec3(2.84,2.76,2.56);
    float sunHeight = dot(scene.lightDirection.xyz,scene.sky.xyz);
    float twilight = 1.-smoothstep(.0,.30,abs(sunHeight));
    haze += scene.sunColor.rgb * (.09 + .66*pow(alignment,6.))*twilight;
    vec3 sun = scene.sunColor.rgb*scene.lightDirection.w;
    return mix(zenith,haze,horizon) + sun*(.09*pow(alignment,12.)+.43*pow(alignment,1024.)+
           6.*smoothstep(.999973,.999995,alignment));
}
float luma(vec3 value) {
    return dot(value,vec3(.2126,.7152,.0722));
}
vec3 composite(vec4 s,vec3 sky) {
    // Empty pixels clear to transparent so a pane in front of the sky keeps
    // its reflection even though it does not contribute a depth sample.
    return s.rgb + sky*max(0.,1.-s.a);
}
vec3 compositeAt(ivec2 p,vec4 s,vec3 sky) {
    // MAX preserves the material tag behind hair but underestimates
    // overlapping strands against sky. Only empty-background fragments
    // can have fractional alpha. Their auxiliary R holds total coverage.
    if (s.a>0. && s.a<1.) s.a=texelFetch(specularImage,p,0).r;
    return composite(s,sky);
}
vec3 sampleColor(ivec2 p,vec3 sky) {
    return compositeAt(p,texelFetch(hdrImage,p,0),sky);
}
// Estimate coverage from both endpoints of a high-contrast edge, measuring
// luminance in roughly perceptual space. Flat areas never enter this search.
float sampleY(ivec2 px, ivec2 limit, vec3 sky, float density, vec3 air) {
    vec3 color = sampleColor(clamp(px,ivec2(0),limit),sky);
    return sqrt(luma(film(color*density+air)));
}
float endPoint(ivec2 px,ivec2 stepDir,ivec2 across,float mid,float threshold,
               ivec2 limit,vec3 sky,float density,vec3 air) {
    const int steps[6] = int[6](1,2,3,5,8,12);
    for(int i=0;i<6;++i) {
        ivec2 q = px+stepDir*steps[i];
        float a = sampleY(q,limit,sky,density,air);
        float b = sampleY(q+across,limit,sky,density,air);
        float v = .5*(a+b)-mid;
        if (abs(v)>threshold)
            return sign(v)*float(steps[i]);
    }
    return 16.;
}
float airMix(Lens lens,float depth,float z,vec2 ray) {
    if (planetary() && !sheltered() && depth<1. && !lens.ortho)
        return fogOpacity(z*length(vec3(ray,1.)),dot(viewRay(ray),scene.sky.xyz),scene.weatherSurface.w);
    // A local volume with a physical sky mesh has already applied range
    // haze in the forward pass, including to the distant cloud layer.
    if(scene.sky.w == -1.25) return 0.;
    return lens.ortho || depth>=1. ? 0. : 1.-exp2(-.0018*max(0.,z-8.));
}
// Reconstruct the two sides of a coverage transition separately, in the
// same perceptual space as the edge resolve. Solid foreground and clear
// sky never enter this filter. A pane over sky belongs to the detailed side.
vec4 transitionColor(ivec2 px,ivec2 limit,vec3 sky,Lens lens,float ao,
                     float alpha,vec3 sharp) {
    vec4 detail=vec4(0.), shell=vec4(0.), background=vec4(0.);
    float fraction=0.;
    for (int j=-1;j<=1;++j)
        for (int i=-1;i<=1;++i) {
            ivec2 q=clamp(px+ivec2(i,j),ivec2(0),limit);
            vec4 tap=texelFetch(hdrImage,q,0);
            // A gap between shell samples can see a different block through
            // the glass. Resolve its fog at its own depth, not the shell's.
            float depth=texelFetch(depthImage,q,0).r;
            vec2 ray=(vec2(q)-.5*vec2(limit))*lens.pitch;
            float mist=airMix(lens,depth,linearZ(lens,depth),ray);
            vec3 color=film(mix(compositeAt(q,tap,sky)*ao,scene.fog.rgb,mist));
            float weight=float((2-abs(i))*(2-abs(j)));
            vec4 sampleSum=vec4(sqrt(color),1.)*weight;
            if (shellSample(tap.a)) {
                shell+=sampleSum;
                fraction+=weight*(tap.a-shellTag);
            } else if (transitionSample(tap.a)) detail+=sampleSum;
            else background+=sampleSum;
        }
    bool reduced=shellSample(alpha);
    vec4 own=reduced?shell:detail;
    vec4 other=reduced?detail:shell;
    // Trim can fade onto a full-coverage surface without a shell. Prefer
    // the shell interval when present, as glazing attenuates the detail tag.
    if (other.a==0.) other=background;
    if (other.a==0. || (alpha<detailTag && shell.a==0.)) return vec4(0.);
    float nearWeight=shell.a>0. ? fraction/shell.a : 1.-(alpha-detailTag);
    // Ease in either direction as the minority layer becomes too sparse
    // to reconstruct in every 3x3 footprint.
    float t=smoothstep(0.,1.,reduced ? nearWeight : 1.-nearWeight);
    vec3 here=mix(sqrt(sharp),own.rgb/own.a,2.*t*(1.-t));
    vec3 blended=mix(here,other.rgb/other.a,t);
    return vec4(blended*blended,smoothstep(0.,.12,t));
}
// Three concentric diffusion lobes in metres. The centre retains most of
// the short-wavelength response. Normalize each channel over accepted taps.
vec4 diffuseSkin(vec4 center, Lens lens, ivec2 px, ivec2 limit, float z) {
    const float radiusM[3] = float[3](.0008, .0022, .0059);
    const vec3 energy[3] = vec3[3](vec3(.22,.21,.16), vec3(.26,.105,.028), vec3(.12,.015,.002));
    vec2 pitch = lens.pitch * (lens.ortho ? 1. : z);
    float mask = skinWeight(center.a);
    if (mask == 0. || min(pitch.x,pitch.y) > 2.*radiusM[2]) return vec4(center.rgb,0.);
    // Full radiance is retained for non-skin consumers. Remove the surface
    // lobe at both ends of every tap and restore the original centre once.
    vec4 sharp=texelFetch(specularImage,px,0);
    // With a fringe over skin, auxiliary RGB is no longer a reflection.
    // Keep the composited center, but still integrate root contacts below.
    bool coveredByHair=sharp.a>0.;
    vec3 diffuse=coveredByHair ? center.rgb : max(center.rgb-sharp.rgb,vec3(0.));
    float roots=0.;
    vec3 weight = vec3(.40,.67,.81);
    vec3 sum = diffuse * weight;
    vec3 local=diffuse/max(length(diffuse),.0001);
    const mat2 turn = mat2(.5,.8660254,-.8660254,.5);
    vec2 dir = vec2(1.,0.);
    for (int ring=0; ring<3; ++ring) {
        vec2 reach = radiusM[ring] / pitch;
        for (int i=0; i<6; ++i) {
            ivec2 q = px + ivec2(round(dir*reach));
            dir = turn*dir;
            if (any(lessThan(q,ivec2(0))) || any(greaterThan(q,limit))) continue;
            vec4 tap = texelFetch(hdrImage,q,0);
            if (tap.a==strandTag) {
                // The opaque bundle casts a shadow already, so reduce
                // duplicate contact occlusion on the adjacent scalp.
                float gap=z-linearZ(lens,texelFetch(depthImage,q,0).r);
                roots+=smoothstep(0.,.001,gap)*(1.-smoothstep(.024,.052,gap));
            }
            // Fringe pixels still need the contact correction above.
            if (coveredByHair || !skinSample(tap.a)) continue;
            float dz = abs(linearZ(lens,texelFetch(depthImage,q,0).r) - z);
            if (dz >= .0038) continue;
            vec4 highlight=texelFetch(specularImage,q,0);
            if (highlight.a>0.) continue;
            tap.rgb=max(tap.rgb-highlight.rgb,vec3(0.));
            // Reject strong chromatic edges even on nearly coplanar lips.
            vec3 chroma=tap.rgb/max(length(tap.rgb),.0001);
            float gate=(1.-smoothstep(.12,.37,length(chroma-local)))*(1.-smoothstep(.0009,.0038,dz));
            vec3 w=energy[ring]*(skinWeight(tap.a)*gate/6.);
            weight += w;
            sum += tap.rgb*w;
        }
        dir = mat2(.8660254,.5,-.5,.8660254)*dir;
    }
    vec3 result=coveredByHair ? center.rgb : sharp.rgb+mix(diffuse,sum/weight,mask);
    return vec4(result,smoothstep(0.,5.,roots));
}

#include "postprocess/puddle.glsl"
#include "postprocess/windshield.glsl"

// Clip the scattering segment against the first opaque surface. Lamp
// cones use the actual street fixture positions and beam directions.
vec3 lampMist(vec3 ray,float end) {
    if(!planetary() || sheltered() || scene.weatherMotion.w<=0.) return vec3(0.);
    float density=.018+.092*smoothstep(.0007,.014,scene.fogLightning.x);
    vec3 glow=vec3(0.);
    for(int i=0;i<int(scene.settings.y);++i) {
        LocalLight lamp=scene.lights[i];
        if(lamp.directionOuter.w!=.39) continue;
        vec3 center=lamp.positionRange.xyz-scene.eye.xyz;
        float t=dot(center,ray);
        vec3 offset=t*ray-center;
        float d2=dot(offset,offset);
        if(t<0. || t>end+8. || d2>100.) continue;
        float halo=exp(-2.4*sqrt(d2))*smoothstep(-.1,.24,end-t);
        float a=max(0.,t-8.), b=min(end,t+8.);
        float sum=0.;
        for(int j=0;j<8;++j) {
            vec3 r=ray*mix(a,b,(float(j)+.5)/8.)-center;
            float rr=dot(r,r);
            float cone=dot(r,lamp.directionOuter.xyz)*inversesqrt(max(.0001,rr));
            sum+=smoothstep(lamp.directionOuter.w,lamp.params.x,cone)/(1.+rr);
        }
        glow+=lamp.colorIntensity.rgb*(lamp.colorIntensity.w/185.)*density
              *(halo*4.6+sum*(b-a)/8.)*exp(-t*scene.fogLightning.x);
    }
    return glow;
}

vec3 resolve(ivec2 px,ivec2 limit,vec3 sky,Lens lens,float ao,float mist,float z) {
    float density=ao*(1.-mist);
    vec2 ray=(vec2(px)-.5*vec2(limit))*lens.pitch;
    vec3 air=scene.fog.rgb*mist+lampMist(viewRay(ray),z*length(vec3(ray,1.)));
    vec4 center = texelFetch(hdrImage,px,0);
    if (planetary() && (scene.weatherSurface.x>0. || scene.weatherMotion.z>0.) && !lens.ortho &&
        (wetCoat(center.a) || center.a==detailTag)) {
        vec4 wet=wetEdge(center,lens,px,limit,z,density,air);
        if (wet.a>0.) return wet.rgb;
    }
    if (skinSample(center.a) || center.a==strandTag) {
        // Resolve subpixel cutouts after diffusion. Average only across
        // nearby hair/skin boundaries so distant silhouettes stay sharp.
        bool strand = center.a==strandTag;
        vec4 tissue = strand ? vec4(center.rgb,0.) : diffuseSkin(center,lens,px,limit,z);
        density=mix(density,1.-mist,.92*tissue.a);
        vec3 display = sqrt(film(tissue.rgb*density+air));
        vec3 correction = vec3(0.);
        for(int i=-1; i<=1; ++i)
            for(int j=-1; j<=1; ++j) {
                ivec2 q = clamp(px+ivec2(i,j),ivec2(0),limit);
                vec4 tap = texelFetch(hdrImage,q,0);
                // Neighbouring hair layers can be much thinner than one
                // pixel. Resolve their alternating coverage locally as well.
                if (tap.a!=strandTag && !(strand && skinSample(tap.a))) continue;
                float dz = abs(linearZ(lens,texelFetch(depthImage,q,0).r)-z);
                bool layers = strand && tap.a==strandTag;
                float reach = layers ? .045 : .022;
                float weight = (i*j==0 ? .074 : .032)*(1.-smoothstep(.008,reach,dz));
                correction += weight*(sqrt(film(tap.rgb*density+air))-display);
            }
        display += correction;
        return display*display;
    }
    vec3 c = film(compositeAt(px,center,sky)*density+air);
    vec4 transition = vec4(0.);
    if (transitionSample(center.a))
        transition = transitionColor(px,limit,sky,lens,ao,center.a,c);
    if (transition.a>=1.) return transition.rgb;
    // In dense mist the central ray and an adjacent silhouette can have
    // entirely different optical depths. Do not reuse the centre's fog
    // for a foreground neighbour during the edge search.
    if (planetary() && !sheltered() && scene.fogLightning.x>.002)
        return mix(c,transition.rgb,transition.a);
    vec3 n = film(sampleColor(max(px-ivec2(0,1),ivec2(0)),sky)*density+air);
    vec3 s = film(sampleColor(min(px+ivec2(0,1),limit),sky)*density+air);
    vec3 w = film(sampleColor(max(px-ivec2(1,0),ivec2(0)),sky)*density+air);
    vec3 e = film(sampleColor(min(px+ivec2(1,0),limit),sky)*density+air);
    vec4 y = sqrt(vec4(luma(n),luma(s),luma(w),luma(e)));
    float yc = sqrt(luma(c));
    vec4 delta = abs(y-yc);
    float edge = max(max(delta.x,delta.y),max(delta.z,delta.w));
    if (edge<.052) return mix(c,transition.rgb,transition.a);

    // Orient the tangent perpendicular to the Sobel gradient. The adjacent
    // row (or column) at the steepest gradient provides the opposite color.
    float nw = sampleY(px+ivec2(-1,-1),limit,sky,density,air);
    float ne = sampleY(px+ivec2( 1,-1),limit,sky,density,air);
    float sw = sampleY(px+ivec2(-1, 1),limit,sky,density,air);
    float se = sampleY(px+ivec2( 1, 1),limit,sky,density,air);
    float gy = abs(nw+2.*y.x+ne-sw-2.*y.y-se);
    float gx = abs(nw+2.*y.z+sw-ne-2.*y.w-se);
    bool horizontal = gy>gx;
    bool before = horizontal ? delta.x>delta.y : delta.z>delta.w;
    ivec2 along = horizontal ? ivec2(1,0) : ivec2(0,1);
    ivec2 across = along.yx*(before ? -1 : 1);
    vec3 farColor = horizontal ? (before ? n : s) : (before ? w : e);
    float yf = sqrt(luma(farColor));
    float mid = .5*(yf+yc);
    float threshold = max(.012,.26*abs(yf-yc));
    float low = endPoint(px,-along,across,mid,threshold,limit,sky,density,air);
    float high = endPoint(px,along,across,mid,threshold,limit,sky,density,air);
    float closer = abs(low)<abs(high) ? low : high;
    float coverage = closer*(yc-mid)<0. ? .5-abs(closer)/(abs(low)+abs(high)) : 0.;
    // Diagonal corners and isolated subpixel features need a short local
    // resolve even when the two endpoints are symmetric.
    float corner = min(max(delta.x,delta.y),max(delta.z,delta.w))/edge;
    float amount = smoothstep(.052,.115,edge);
    vec3 diagonal = .25*(sqrt(n)+sqrt(s)+sqrt(w)+sqrt(e));
    vec3 display = mix(sqrt(c),sqrt(farColor),amount*coverage);
    display = mix(display,diagonal,amount*max(0.,.48*corner-.95*coverage));
    return mix(display*display,transition.rgb,transition.a);
}
// Sample the live perspective image at theta = radius * halfAngle.
// Rectilinear sources use tan(theta), including at portrait aspect ratios.
// Interpolate linear radiance before applying the display curve.
vec3 weights(float t) {
    return vec3(.5*(.5-t)*(.5-t),.75-t*t,.5*(.5+t)*(.5+t));
}
vec3 equidistant(vec2 coord, ivec2 size, vec3 sky, Lens lens) {
    // A quadratic B-spline integrates neighbouring coverage samples instead
    // of magnifying one pixel of a distant facade during a LOD handover.
    ivec2 p = ivec2(floor(coord+.5));
    vec2 k = coord-vec2(p);
    vec3 x = weights(k.x), y = weights(k.y);
    vec3 result = vec3(0.);
    for (int j=0;j<3;++j)
        for (int i=0;i<3;++i) {
            ivec2 q = clamp(p+ivec2(i-1,j-1),ivec2(0),size-1);
            vec4 tap = texelFetch(hdrImage,q,0);
            if (skinSample(tap.a))
                tap.rgb = diffuseSkin(tap,lens,q,size-1,linearZ(lens,texelFetch(depthImage,q,0).r)).rgb;
            result += compositeAt(q,tap,sky)*(x[i]*y[j]);
        }
    return result;
}
void main() {
    // Derivatives still need the last quad at odd extents. Replicate
    // the edge depth for helper lanes but preserve their original parity.
    ivec2 lane = ivec2(gl_FragCoord.xy);
    ivec2 size = textureSize(depthImage,0);
    ivec2 px = clamp(lane,ivec2(0),size-1);
    Lens lens = camera(vec2(size));
    vec2 offset = gl_FragCoord.xy-.5*vec2(size);
    vec2 ray = offset*lens.pitch;
    vec2 coord = gl_FragCoord.xy-.5;
    float halfAngle = -scene.settings.z;
    float radial = 0.;
    if (halfAngle>0.) {
        float lengthPx = length(offset);
        radial = lengthPx/(.468*float(min(size.x,size.y)));
        ray = offset/max(.0001,lengthPx)*tan(min(1.,radial)*halfAngle);
        coord = ray/lens.pitch+.5*vec2(size)-.5;
        px = clamp(ivec2(floor(coord+.5)),ivec2(0),size-1);
    }
    float depth = texelFetch(depthImage,px,0).r;
    float z = linearZ(lens,depth);
    float visibilityFactor = depth<1. ? visibility(lens,px,size-1,ray,z) : 1.;
    if (halfAngle<=0.)
        visibilityFactor = filterVisibility(lane,visibilityFactor,z,lens.pitch.y*(lens.ortho ? 1. : z));
    float mist = airMix(lens,depth,z,ray);
    // The edge filter samples the sky across silhouettes. Dilate the
    // background mask by one pixel before skipping fully covered regions.
    bool needSky=!lens.ortho;
    if(planetary() && depth<1. && halfAngle<=0.) {
        needSky=false;
        for(int j=-1;j<=1;++j)
            for(int i=-1;i<=1;++i)
                if(texelFetch(depthImage,clamp(px+ivec2(i,j),ivec2(0),size-1),0).r>=1.) needSky=true;
    }
    vec3 sky = needSky ? skyRadiance(ray) : vec3(0.);
    vec3 color;
    if (halfAngle>0.) {
        vec3 radiance = mix(equidistant(coord,size,sky,lens)*visibilityFactor,scene.fog.rgb,mist);
        float optical = .93*(1.-.39*radial*radial)*(1.-smoothstep(.954,1.,radial));
        color = film(radiance*max(optical,0.));
    } else {
        color = resolve(px,size-1,sky,lens,visibilityFactor,mist,z);
        if(scene.cockpitWeather.x>0.) color=windshield(color,ray,z,lens,vec2(size));
    }
    if(scene.sky.w == -1.25) {
        // Broadband glare from nearby luminaires, integrated from the
        // unclipped HDR attachment. Preserve lettering and daytime whites.
        vec3 halo=vec3(0.);
        for(int k=0;k<12;++k) {
            float a=2.39996*float(k)+6.28*fract(sin(dot(vec2(px),vec2(14.679,72.431)))*7458.3);
            vec2 r=vec2(cos(a),sin(a))*(1.2+.032*float(k*k));
            vec3 source=texelFetch(hdrImage,clamp(px+ivec2(round(r)),ivec2(0),size-1),0).rgb;
            halo+=clamp(source-vec3(1.6),vec3(0.),vec3(2.6));
        }
        color+=halo*.0046*(1.-color);
    }
    outColor=vec4(color,1.);
}
