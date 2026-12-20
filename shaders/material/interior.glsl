// Planet HomeScene. Slots match the row-major interior atlas. Finishes
// without a scan retain their own BRDF, emission, glazing or print.
layout(set = 0, binding = 1) uniform sampler2D albedoMap;
layout(set = 0, binding = 3) uniform sampler2D normalMap;
layout(set = 0, binding = 7) uniform sampler2D ormMap;

const int analytic = -1;
int interiorSlot(int type) {
    if (type==13) return 0;              // Parquet
    if (type==1 || type==23) return 1;   // Oak, bevelled planks
    if (type==15 || type==19) return 2;  // Walnut, mouldings
    if (type==0) return 3;               // Plaster
    if (type==2) return 4;               // Linen
    if (type==11) return 5;              // Rug
    if (type==9) return 6;               // Leather
    if (type==3) return 7;               // Stone
    if (type==10) return 8;              // Tile
    return analytic;
}

// Metres per repeat. The countertop uses a larger cut of a single slab.
// The scan's linear mean RGB and roughness let the same wood accept
// different stains while retaining figure, pores and reflected highlights.
const float repeatMetres[9] = float[9](3.4, .5, 1., 1., .41, .55, .4, .89, 1.9);
const vec4 scanMean[9] = vec4[9](
    vec4(.2942,.1632,.0750,.0983), vec4(.2793,.1922,.1240,.7335),
    vec4(.2510,.2121,.1721,.6890), vec4(.2710,.2451,.1976,.9072),
    vec4(.2848,.4078,.6133,.6593), vec4(.2912,.0010,.0146,.7179),
    vec4(.0828,.0271,.0054,.6622), vec4(.4461,.3352,.1948,.5039),
    vec4(.4111,.3199,.2380,.6957));

struct InteriorScan {
    vec3 base;
    vec3 normal;
    vec3 orm;
};

InteriorScan interiorChart(int slot, vec2 q, float texels) {
    // Differentiate before wrapping. The eight-pixel gutters repeat the
    // opposite edge. Keep both trilinear samples in the cell at coarse LODs.
    vec2 origin = vec2(slot%3,slot/3)*528.;
    vec2 st = (origin+8.+512.*fract(q))/1584.;
    float lod = log2(clamp(texels,1.,16.));
    // Level four has half a texel of wrap on each side. Fade to the
    // measured average instead of letting coarser mips cross materials.
    float far = smoothstep(8.,32.,texels);
    return InteriorScan(mix(textureLod(albedoMap,st,lod).rgb,scanMean[slot].rgb,far),
                        mix(textureLod(normalMap,st,lod).xyz*2.-1.,vec3(0,0,1),far),
                        mix(textureLod(ormMap,st,lod).rgb,vec3(1,scanMean[slot].w,0),far));
}

void interiorFinish(int slot, int type, vec2 p, float pixel, inout vec3 color,
                    inout float rough, out float metal, out float ao, out vec2 slope) {
    float rate = 1./repeatMetres[slot];
    vec2 q = p*rate;
    float texels = 496.*pixel*rate;
    // Furniture oak runs along U. Walnut door rails and cut boards use V.
    // Transform tangent normal components back into the mesh chart as well.
    bool swapUV = type==1 || slot==2;
    InteriorScan a = interiorChart(slot,swapUV ? q.yx : q,texels);
    if (swapUV) a.normal.xy = a.normal.yx;
    if (slot==3) {
        // Stagger two trowel directions to break up repeating wall patches.
        const mat2 rotation = mat2(.8,.6,-.6,.8);
        InteriorScan b = interiorChart(slot,rotation*q+.47,texels);
        b.normal.xy = transpose(rotation)*b.normal.xy;
        float blend = smoothstep(-.41,.41,grain(p,.66,pixel));
        a.base = mix(a.base,b.base,blend);
        a.normal = mix(a.normal,b.normal,blend);
        a.orm = mix(a.orm,b.orm,blend);
    }
    vec4 reference = scanMean[slot];
    if (slot>=4 && slot<=6) {
        // Dye cloth and hides with the room palette. Use the dominant red
        // channel on the burgundy jacquard scan to retain its woven motif.
        vec3 weights = slot==5 ? vec3(1.,0.,0.) : vec3(.213,.715,.072);
        float relief = dot(a.base,weights)/dot(reference.rgb,weights);
        color *= 1.+(relief-1.)*(slot==6 ? 1. : 2.);
    } else {
        color *= mix(vec3(1.),a.base/reference.rgb,slot==3 ? .20 : 1.);
    }
    if (slot==0 || slot==3) {
        // Broad, continuous variation in oil and limewash. No distortion
        // of the parquet joints or the cutouts around window reveals.
        float tone = grain(p,.37,pixel)+.46*grain(p,.91,pixel);
        color *= 1.+tone*vec3(.105,.09,.075);
        rough += .042*tone;
    }
    rough = a.orm.g+.8*(rough-reference.w);
    ao = a.orm.r;
    metal = a.orm.b;
    slope = (slot==3 ? .43 : 1.)*drawData.factors.y*a.normal.xy/max(a.normal.z,.001);
}
