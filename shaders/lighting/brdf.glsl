#include "lighting/atmosphere.glsl"
const float pi = 3.14159265;

struct Surface {
    vec3 albedo;
    vec3 f0;
    float metal;
    float rough;
};

vec3 unitVector(vec3 v) { return v * inversesqrt(max(dot(v, v), 1.e-16)); }
vec3 fresnel(vec3 f0, float cosine) {
    return f0 + (1. - f0) * pow(1. - clamp(cosine, 0., 1.), 5.);
}
float masking(float cosine, float k) { return cosine / (cosine * (1. - k) + k); }

// Includes the incident cosine. All input and output colors are linear.
vec3 scatter(Surface s, vec3 N, vec3 V, vec3 L) {
    float nl = max(dot(N, L), 0.);
    if (nl <= 0.)
        return vec3(0.);
    vec3 H = unitVector(V + L);
    float nv = max(dot(N, V), .0001), nh = clamp(dot(N, H), 0., 1.);
    vec3 F = fresnel(s.f0, dot(V, H));
    float a2 = pow(s.rough, 4.);
    float d = nh * nh * (a2 - 1.) + 1.;
    float D = a2 / (pi * d * d), k = (s.rough + 1.) * (s.rough + 1.) / 8.;
    float G = masking(nl, k) * masking(nv, k);
    vec3 spec = D * G * F / max(4. * nv * nl, .0001);
    vec3 diffuse = (1. - F) * (1. - s.metal) * s.albedo / pi;
    return (diffuse + spec) * nl;
}

// Thin plant tissue. Normalize the wrapped incident cosine and reserve a
// fraction of the diffuse response for forward scattering through the leaf.
vec3 leafScatter(Surface s, vec3 N, vec3 V, vec3 L, bool underside) {
    float nl = dot(N,L);
    const float wrap = .36;
    float diffuse = max(nl + wrap, 0.) / ((1.+wrap)*(1.+wrap));
    float forward = pow(clamp(dot(V, -L + N*.35), 0., 1.), 3.);
    float back = max(-nl, 0.);
    vec3 transmission = vec3(1.32,1.03,.43) * (.22*back + .65*forward*(.36+.64*back));
    vec3 tissue = s.albedo * (1.-s.f0) * (.88*diffuse + transmission) / pi;
    s.albedo = vec3(0.);
    // Unresolved leaf normals scatter the grazing lobe. The less waxy
    // lower epidermis has a broad, low-amplitude highlight.
    float lobe = mix(.09, underside ? .15 : .52, smoothstep(.08,.62,dot(N,V)));
    return tissue + lobe*scatter(s,N,V,L);
}

// Approximate a prefiltered sky for narrow dielectric and clearcoat
// lobes. Its outline is tied to the local horizon, including on slopes.
vec3 automotiveSky(vec3 N, vec3 V, vec3 up, vec3 haze, vec3 sun, float rough) {
    vec3 R = reflect(-V,N);
    float elevation = dot(R,up);
    float blur = rough*rough;
    float sky = smoothstep(-blur,blur+.04,elevation);
    float sunSide = pow(max(dot(R,sun),0.),6.);
    vec3 radiance = mix(haze*vec3(.23,.35,.61), haze*1.76, exp(-3.4*max(0.,elevation)));
    radiance += haze*sunSide*.59;
    if(planetary()) radiance=sampleSkyReflection(R,up,sun,rough);
    vec3 ground = vec3(.042,.048,.037)*smoothstep(-.85,.02,elevation);
    return mix(ground,radiance,sky);
}

// Analytic studio illumination for evaluating the HDR and roughness response.
struct Lighting {
    vec3 diffuse;
    vec3 reflection;
};
vec3 combined(Lighting light) { return light.diffuse+light.reflection; }

Lighting environment(Surface s, vec3 N, vec3 V) {
    vec3 R = reflect(-V, N);
    vec3 sky = vec3(.26, .36, .48), ground = vec3(.048, .042, .04);
    vec3 ambient = mix(ground, sky, .5 + .5 * N.y);
    float width = .025 + .5 * s.rough;
    vec3 reflected = mix(ground, sky, smoothstep(-width, width, R.y));
    float lobe = 1. + 30. * s.rough * s.rough;
    float alignment = max(dot(R, unitVector(vec3(1., .7, -.6))), 0.);
    reflected += vec3(4., 4.4, 5.) * pow(alignment, 140. / lobe) / lobe;
    vec3 F = fresnel(s.f0, dot(N, V));
    return Lighting(ambient * s.albedo * (1. - s.metal) * (1. - F), reflected * F);
}

// Diffuse sky and ground irradiance, with the horizon broadened by roughness.
// The local vertical and horizon radiance come from the same frame as the sky.
Lighting outdoorEnvironment(Surface s, vec3 N, vec3 V, vec3 up, vec3 haze) {
    vec3 ground = vec3(.091,.082,.070);
    float height = dot(reflect(-V,N),up);
    vec3 sky = mix(haze*vec3(.12,.27,.62),haze,exp(-4.6*max(0.,height)));
    vec3 ambient = mix(ground,haze*vec3(.30,.36,.44),.5+.5*dot(N,up));
    if(planetary() && !sheltered()) {
        sky=sampleSkyReflection(reflect(-V,N),up,scene.lightDirection.xyz,s.rough);
        float day=smoothstep(-.17,.34,dot(up,scene.lightDirection.xyz));
        ground*=mix(.08,1.,day);
        vec3 dome=mix(haze*vec3(.22,.34,.56),haze*.48,scene.sky.w);
        ambient=mix(ground,dome,.5+.5*dot(N,up));
    }
    float blur = .015+.66*s.rough*s.rough;
    vec3 reflected = mix(ground,sky,smoothstep(-blur,blur,height));
    vec3 F = fresnel(s.f0,dot(N,V));
    return Lighting(ambient*s.albedo*(1.-s.metal)*(1.-F),reflected*F*(1.-.75*s.rough));
}

// The ground reference in outdoorEnvironment is calibrated at midday.
// Apply the same sky adaptation to both levels of a walkable facade.
vec3 walkIndirect(vec3 indirect, vec3 albedo, vec3 haze, float sunHeight) {
    float daylight = smoothstep(-.13,.34,sunHeight);
    return mix(indirect*vec3(.18,.27,.48)+haze*albedo*.22,indirect,daylight);
}

// The avatar uses the standard mesh pipeline. Other surfaces, including the
// interior shader, retain their original metallic-roughness response.
// Approximate Marschner R, TT and TRT with separate longitudinal
// Gaussians and azimuthal distributions in the fibre's normal plane.
// Use sin(theta_h) as the angular distance near each narrow maximum.
vec3 fibreScatter(vec3 albedo,vec3 T,vec3 V,vec3 L,float coverage) {
    float si=clamp(dot(T,L),-1.,1.), so=clamp(dot(T,V),-1.,1.);
    float ci=sqrt(1.-si*si), co=sqrt(1.-so*so);
    float cosPhi=clamp(dot(L-si*T,V-so*T)/max(.0001,ci*co),-1.,1.);
    float cosHalf=sqrt(.5+.5*cosPhi);
    float cosDiff=sqrt(clamp(.5+.5*(ci*co+si*so),0.,1.));
    float halfSin=(si+so)/max(.0001,2.*cosDiff);
    vec3 d=(halfSin-vec3(-.085,.043,.17))/vec3(.107,.075,.172);
    vec3 longitudinal=exp(-.5*d*d);
    float F=.046+.954*pow(1.-cosHalf*cosDiff,5.);
    // Effective index for a tilted cylinder with eta = 1.55. The
    // transmitted ray travels farther through pigment at grazing angles.
    float invEta=cosDiff*inversesqrt(1.4025+cosDiff*cosDiff);
    vec3 path=pow(albedo,vec3(.42*inversesqrt(1.-invEta*invEta)));
    float pass=(1.-F)*(1.-F);
    float R=.19*F*cosHalf*longitudinal.x;
    vec3 TT=.22*longitudinal.y*exp(-4.7*(1.+cosPhi))*path;
    vec3 TRT=1.9*pass*F*longitudinal.z*exp(-1.6*(1.-cosPhi))*path*path;
    return ci*mix(.17,1.,coverage)*(R+TT+TRT);
}
// Diffuse transmission enters the skin kernel. The surface lobes
// and fine vellus scatter retain the original pixel footprint.
Lighting skinLight(Surface s,vec3 N,vec3 V,vec3 L,float lip,float sss) {
    float cosine=dot(N,L), nl=max(0.,cosine);
    vec3 w=sss*(vec3(.286,.174,.114)+lip*vec3(.05,.035,.025));
    vec3 wrap=max(vec3(0.),cosine+w)/((1.+w)*(1.+w));
    vec3 diffuse=s.albedo*(1.-s.f0)*wrap/pi;
    float nv=clamp(dot(N,V),0.,1.);
    float thin=smoothstep(.59,.98,sss);
    float forward=pow(max(0.,dot(-L,V)),3.);
    vec3 transmission=sss*sqrt(s.albedo)*vec3(.098,.033,.013)
        *max(-cosine,0.)*(.09+thin*(.48+.62*forward));
    vec3 vellus=vec3(1.,.96,.91)*pow(1.-nv,4.5)*(.012*nl+.017*forward);
    float sebum=1.-smoothstep(.47,.555,s.rough);
    Surface oil=Surface(vec3(0.),s.f0,0.,.32);
    s.albedo=vec3(0.);
    s.rough=max(.50,s.rough);
    vec3 spec=mix(scatter(s,N,V,L),scatter(oil,N,V,L),.078*sebum);
    return Lighting(diffuse+transmission,.80*spec+vellus);
}
vec3 characterScatter(Surface s,vec3 N,vec3 V,vec3 L,vec3 T,int tag,float param) {
    float cosine=dot(N,L), nl=max(cosine,0.);
    if (tag==6) {
        float axial=dot(T,L);
        float cylinder=sqrt(max(0.,1.-axial*axial));
        vec3 diffuse=s.albedo*(.27*cylinder+.59*nl)/pi;
        // Opaque support sheets have a single tangent across the entire
        // crown. Evaluate the directional lobes on the resolved locks only.
        if (param<0.) return diffuse;
        return diffuse+fibreScatter(s.albedo,T,V,L,clamp(param,0.,1.));
    }
    if (tag==5) {
        vec3 reflection=reflect(-V,N);
        float angle2=2.*max(0.,1.-dot(reflection,L));
        float glint=31.*exp(-angle2*117.)+1.6*exp(-angle2*18.);
        if(scene.sky.w< -1.5) {
            // Finite rectangular emitter in the plane perpendicular to L.
            vec3 right=unitVector(cross(L,scene.sky.xyz));
            vec2 p=abs(vec2(dot(reflection,right),dot(reflection,cross(right,L))));
            vec2 edge=smoothstep(vec2(.098,.129),vec2(.147,.18),p);
            glint=34.*(1.-edge.x)*(1.-edge.y)*step(.9,dot(reflection,L));
        }
        if (param<0.) {
            // Wet concave meniscus. Integrate a softer reflected strip
            // along the lid for a source wider than the liquid profile.
            float nv=clamp(dot(N,V),0.,1.);
            float strip=exp(-angle2/(5.*s.rough));
            vec3 film=fresnel(vec3(.0204),nv);
            // The inner margin is shaded by the lower lid. The tear film
            // itself contributes a reflection, not bright diffuse sclera.
            return .47*s.albedo*nl/pi+film*nl*(glint+4.1*strip);
        }
        return s.albedo*nl/pi+s.f0*nl*glint;
    }
    vec3 radiance=scatter(s,N,V,L);
    if (tag==7) {
        float fuzz=pow(1.-clamp(dot(N,V),0.,1.),4.);
        radiance+=sqrt(s.albedo)*(.17*fuzz*nl);
    }
    return radiance;
}
