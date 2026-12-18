// Replace the prefiltered sky in the wet coat with the first visible
// surface along a planar reflected ray. Project relative to the starting
// pixel to avoid subtracting world positions at the survey boundary.
vec3 puddleReflection(vec4 center,Lens lens,ivec2 px,ivec2 limit,float z) {
    vec2 size=vec2(limit+1);
    vec2 ray=(vec2(px)-.5*vec2(limit))*lens.pitch;
    vec3 R=reflect(viewRay(ray),scene.sky.xyz);
    vec4 stepClip=scene.viewProjection*vec4(R,0.);
    vec2 start=z*(2.*(vec2(px)+.5)/size-1.);
    float lo=0., hi=.15+.035*z;
    // Bracket the first depth crossing, then bisect the final interval.
    // An off-screen or occluded hit retains the sky response from mesh.
    for (int i=0;i<18 && hi<80.;++i) {
        float distanceZ=z+hi*stepClip.w;
        if (distanceZ<=0.) break;
        vec2 uv=.5+.5*(start+hi*stepClip.xy)/distanceZ;
        if (any(lessThan(uv,vec2(0.))) || any(greaterThanEqual(uv,vec2(1.)))) break;
        float depth=texelFetch(depthImage,ivec2(uv*size),0).r;
        if (depth<1. && distanceZ>=linearZ(lens,depth)) {
            vec2 hit=uv;
            for (int j=0;j<7;++j) {
                float mid=.5*(lo+hi);
                float mz=z+mid*stepClip.w;
                vec2 sampleUV=.5+.5*(start+mid*stepClip.xy)/mz;
                float d=texelFetch(depthImage,ivec2(sampleUV*size),0).r;
                if (d<1. && mz>=linearZ(lens,d)) {
                    hi=mid;
                    hit=sampleUV;
                    depth=d;
                } else lo=mid;
            }
            float gap=z+hi*stepClip.w-linearZ(lens,depth);
            vec2 edge=min(hit,1.-hit);
            float weight=(center.a-64.)/32.*smoothstep(.0,.053,min(edge.x,edge.y))
                         *(1.-smoothstep(.15,.62,gap))*smoothstep(.12,.45,hi);
            // Average a narrow cone of micro-normals in the hit plane.
            // Binding 4 uses clamp-to-edge linear sampling. Depth and material
            // labels remain point samples to preserve first-hit semantics.
            vec2 blur=(.38+.51*smoothstep(0.,15.,hi))*vec2(.63,.78)/size;
            vec3 object=.50*textureLod(hdrImage,hit,0.).rgb
                       +.25*textureLod(hdrImage,hit+blur,0.).rgb
                       +.25*textureLod(hdrImage,hit-blur,0.).rgb;
            vec3 sky=sampleSkyReflection(R,scene.sky.xyz,scene.lightDirection.xyz,.1);
            return max(.13*center.rgb,center.rgb+weight*(object-sky));
        }
        lo=hi;
        hi=1.36*hi+.11;
    }
    return center.rgb;
}

bool wetCoat(float tag) { return tag>=64. && tag<=96.; }

// Resolve the reflected image, including SSR hit/miss transitions, before
// estimating coverage. Raw HDR neighbours contain only the static sky coat.
// The depth tolerance includes perspective foreshortening of horizontal roads.
vec4 wetEdge(vec4 center, Lens lens, ivec2 px, ivec2 limit, float z, float density, vec3 air) {
    const ivec2 taps[5]=ivec2[5](ivec2(0),ivec2(1,0),ivec2(-1,0),ivec2(0,1),ivec2(0,-1));
    bool wet=wetCoat(center.a);
    vec3 display=vec3(0.), correction=vec3(0.);
    float contrast=0.;
    float pitch=z*lens.pitch.y;
    for (int i=0;i<5;++i) {
        ivec2 q=clamp(px+taps[i],ivec2(0),limit);
        vec4 tap=texelFetch(hdrImage,q,0);
        bool coat=wetCoat(tap.a);
        if(i>0 && !wetCoat(center.a) && !coat) continue;
        float depth=texelFetch(depthImage,q,0).r;
        float distanceZ=linearZ(lens,depth);
        float w=1.-smoothstep(4.,18.,abs(distanceZ-z)/pitch);
        if(w<=0. || depth>=1.) continue;
        if(coat) {
            tap.rgb=puddleReflection(tap,lens,q,limit,distanceZ);
            wet=true;
        }
        vec3 sampleValue=sqrt(film(tap.rgb*density+air));
        if(i==0) display=sampleValue;
        else {
            vec3 diff=sampleValue-display;
            float edge=abs(luma(diff));
            contrast=max(contrast,w*edge);
            correction+=w*diff;
        }
    }
    display+=mix(.046,.17,smoothstep(.014,.14,contrast))*correction;
    return vec4(display*display,float(wet));
}
