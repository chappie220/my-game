// Planet atlas. Two columns, four rows of 1024-square scans. Match planetGround().
struct GroundSample {
    vec3 color;
    vec3 gradient;
    vec3 data; // occlusion, roughness, height
};

// Each triangle of the stochastic grid blends three independent metric charts.
// The local offset is continuous across the 65536 m floating-origin wrap.
GroundSample groundChart(vec2 metric, int layer, float pixel) {
    vec2 p = metric * .5;
    ivec2 cell = ivec2(floor(p));
    vec2 f = fract(p);
    ivec2 corner = f.x > f.y ? ivec2(1,0) : ivec2(0,1);
    vec3 b = vec3(1.-max(f.x,f.y),abs(f.x-f.y),min(f.x,f.y));
    b = b*b*(3.-2.*b);
    b /= dot(b,vec3(1.));
    vec2 tile = vec2(layer & 1, layer >> 1);
    float rate = layer == 5 ? .315 : .54;
    float border = clamp(.78*pixel*rate,.5/1024.,.49);
    float lod = log2(border*1024.);
    GroundSample result = GroundSample(vec3(0.),vec3(0.),vec3(0.));
    for (int i=0; i<3; ++i) {
        ivec2 stepUV = i==0 ? ivec2(0) : (i==1 ? corner : ivec2(1));
        ivec2 anchor = (cell+stepUV) & 32767;
        float seed = hash3(ivec3(anchor,layer+9));
        vec2 offset = fract(seed*vec2(113.,271.));
        float angle = (seed-.5)*(layer==5 ? .38 : 6.283185);
        float cs=cos(angle), sn=sin(angle);
        mat2 rot = mat2(cs,sn,-sn,cs);
        vec2 q = rot*((f-vec2(stepUV))*(2.*rate)) + offset;
        vec2 flip = 1.-2.*mod(floor(q),2.);
        vec2 folded = .5 + flip*(fract(q)-.5);
        vec2 uv = (tile+clamp(folded,vec2(border),vec2(1.-border)))*vec2(.5,.25);
        vec3 albedo = textureLod(albedoMap,uv,lod).rgb;
        vec3 nrm = 2.*textureLod(normalMap,uv,lod).xyz-1.;
        vec3 data = textureLod(ormMap,uv,lod).rga;
        result.color += b[i]*albedo;
        result.gradient.xy += b[i]*(transpose(rot)*(flip*nrm.xy));
        result.data += b[i]*data;
    }
    return result;
}

// Project tangent-space slopes back into a single world-space surface gradient.
// Each projection uses only the undistorted pair of world axes.
GroundSample groundStratum(vec3 p, vec3 axes, int layer, float pixel) {
    GroundSample total = GroundSample(vec3(0.),vec3(0.),vec3(0.));
    for (int i=0; i<3; ++i) {
        if (axes[i]<=0.) continue;
        vec2 q = i==0 ? p.yz : (i==1 ? p.zx : p.xy);
        GroundSample a = groundChart(q,layer,pixel);
        vec3 g = a.gradient;
        total.gradient += axes[i]*(i==0 ? g.zxy : (i==1 ? g.yzx : g));
        total.color += axes[i]*a.color;
        total.data += axes[i]*a.data;
    }
    return total;
}

void planetGroundSurface(vec3 geom, vec4 climate, float elevation, float pixel, float slope,
                         float curvature, float dh, vec3 T, vec3 B, inout vec3 albedo, inout vec3 N,
                         out vec4 orm, out float coverage, out float water) {
    vec3 p = world + scene.eye.xyz;
    float macro = grain(p,.0078125,pixel);
    float patchNoise = grain(p,.0625,pixel) + .43*grain(p,.25,pixel);
    float fine = grain(p,1.,pixel) + .48*grain(p,4.,pixel);
    float mottling = patchNoise+.34*fine+.54*macro;
    float distanceToEye = length(world);
    float detail = 1.-smoothstep(72.,192.,distanceToEye);
    // Signed bed elevation, not the fraction of wet vertices. Retain the
    // hydraulic mask on upland rivers and lakes. Submerged cameras see the bed.
    float shore = elevation + .13*patchNoise + .084*fine;
    float aa = .035 + min(.21,.65*dh);
    float saline = 1.-smoothstep(2.,6.,elevation);
    bool submerged = scene.weatherSurface.w < 0.;
    float inland = smoothstep(.16,.5,surfaceData.x);
    float ocean = 1.-smoothstep(-aa,aa,shore);
    water = submerged ? 0. : max(inland,ocean);
    float damp = 1.-smoothstep(.30,1.80,shore+.22*fine);
    float stone = smoothstep(.22,.63,slope+.29*mottling+.20*curvature);
    float rock = max(stone,substrate.x);
    float sand = max(saline,substrate.z);
    float snow = max(ecology.w,climate.y)*(1.-stone);
    float gravel = clamp(ecology.x+.32*ecology.z+.56*smoothstep(.065,.47,slope)
                         +.22*curvature+.63*mottling,0.,1.);
    float green = smoothstep(.025,.57,ecology.y*(.89+climate.z)+.49*mottling);
    float litter = smoothstep(.23,.84,.75*climate.z+.8*patchNoise+.25*macro);
    float dry = (1.-snow)*(1.-rock)*(1.-sand);
    float turf = dry*(1.-gravel)*green;
    float weights[8] = float[8](turf*(1.-litter),turf*litter,
        (1.-snow)*(1.-rock)*sand*(1.-damp),dry*gravel,
        dry*(1.-gravel)*(1.-green)*(.55+.45*substrate.y),
        rock*(1.-snow),snow,(1.-snow)*(1.-rock)*sand*damp);
    float coast = saline*(1.-rock)*(1.-inland);
    coverage = detail;
    orm = vec4(1.,1.,0.,1.);
    albedo *= 1.+detail*(.42*macro+.31*patchNoise);
    if (detail > 0. && (water<1. || elevation > -3.)) {
        vec3 axes = abs(geom);
        axes *= axes;
        axes *= axes;
        axes = max(axes*axes-.012,vec3(0.));
        axes /= dot(axes,vec3(1.));
        GroundSample sum = GroundSample(vec3(0.),vec3(0.),vec3(0.));
        float mass = 0.;
        for (int layer=0; layer<8; ++layer) {
            float weight = weights[layer];
            if (weight <= .015) continue;
            GroundSample a = groundStratum(p,axes,layer,pixel);
            // Raised fragments break through the neighbouring substrate.
            float share = (weight-.015)*exp2(6.*(a.data.z-.5));
            if (layer==0) a.color *= vec3(.51,.97,.52);
            if (layer==5) a.color *= vec3(.84,1.03,1.25);
            if (layer==6) a.color *= vec3(1.65,1.76,1.89);
            sum.color += share*a.color;
            sum.gradient += share*a.gradient;
            sum.data += share*a.data;
            mass += share;
        }
        vec3 color = sum.color/mass;
        color *= 1.+.32*patchNoise+.21*fine+.19*macro;
        color *= 1.-.27*climate.x;
        color *= mix(vec3(1.),vec3(1.31,.77,.57),climate.w*turf);
        color *= 1.-.31*coast*damp;
        color *= 1.+.42*grain(p,8.,pixel)+.32*grain(p,32.,pixel);
        albedo = mix(albedo,color,detail);
        vec3 gradient = sum.gradient/mass;
        N = normalize(geom + (gradient-geom*dot(gradient,geom))*detail);
        orm.rg = mix(vec2(1.),sum.data.xy/mass,detail);
        orm.g = mix(orm.g,.32,damp*coast*detail);
    }
    if (water>0.) {
        // Warp two travelling wave trains with planet-fixed shoal noise.
        // Non-collinear 3D frequencies avoid a grid of specular highlights.
        vec3 q = p + vec3(.17,.08,-.21)*scene.weatherMotion.x;
        vec2 waves = vec2(grain(q,.25,pixel),grain(q+17.,.25,pixel))*.081;
        q += vec3(waves,patchNoise*.12);
        waves += vec2(grain(q,1.,pixel),grain(q+23.,1.,pixel))*.16;
        waves += vec2(grain(q,4.,pixel),grain(q+43.,4.,pixel))*.12;
        N = normalize(mix(N,scene.sky.xyz+waves.x*T+waves.y*B,water));
        float depth = max(-shore,6.*max(0.,surfaceData.x-.5));
        vec3 column = mix(vec3(.043,.29,.245),vec3(.006,.054,.136),1.-exp(-depth*.31));
        // The opaque water skin and the bed share this draw. Integrate
        // transmittance over the shallow column without a second depth layer.
        // Even the shallowest lake/river vertices have a water tint
        // from the hydraulic survey, independent of their altitude.
        vec3 coastal = mix(albedo,column,1.-exp(-depth*2.7));
        coastal = mix(coastal,vertexColor,inland);
        float wash = 1.-smoothstep(.02,.16,abs(shore+.08*waves.y));
        float bubbles = grain(p,16.,pixel);
        float foam = wash*smoothstep(-.30,.28,fine+waves.x+.56*bubbles)*coast*detail;
        albedo = mix(albedo,mix(coastal,vec3(.76,.87,.85),.63*foam),water);
        orm.rg = mix(orm.rg,vec2(1.),water);
        coverage *= 1.-water;
    }
}
