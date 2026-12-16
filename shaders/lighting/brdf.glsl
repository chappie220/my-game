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
    vec3 ground = vec3(.042,.048,.037)*smoothstep(-.85,.02,elevation);
    return mix(ground,radiance,sky);
}

// Analytic studio illumination for evaluating the HDR and roughness response.
vec3 environment(Surface s, vec3 N, vec3 V) {
    vec3 R = reflect(-V, N);
    vec3 sky = vec3(.26, .36, .48), ground = vec3(.048, .042, .04);
    vec3 ambient = mix(ground, sky, .5 + .5 * N.y);
    float width = .025 + .5 * s.rough;
    vec3 reflected = mix(ground, sky, smoothstep(-width, width, R.y));
    float lobe = 1. + 30. * s.rough * s.rough;
    float alignment = max(dot(R, unitVector(vec3(1., .7, -.6))), 0.);
    reflected += vec3(4., 4.4, 5.) * pow(alignment, 140. / lobe) / lobe;
    vec3 F = fresnel(s.f0, dot(N, V));
    return ambient * s.albedo * (1. - s.metal) * (1. - F) + reflected * F;
}

// Diffuse sky and ground irradiance, with the horizon broadened by roughness.
// The local vertical and horizon radiance come from the same frame as the sky.
vec3 outdoorEnvironment(Surface s, vec3 N, vec3 V, vec3 up, vec3 haze) {
    vec3 ground = vec3(.091,.082,.070);
    float height = dot(reflect(-V,N),up);
    vec3 sky = mix(haze*vec3(.12,.27,.62),haze,exp(-4.6*max(0.,height)));
    vec3 ambient = mix(ground,haze*vec3(.30,.36,.44),.5+.5*dot(N,up));
    float blur = .015+.66*s.rough*s.rough;
    vec3 reflected = mix(ground,sky,smoothstep(-blur,blur,height));
    vec3 F = fresnel(s.f0,dot(N,V));
    return ambient*s.albedo*(1.-s.metal)*(1.-F)
           + reflected*F*(1.-.75*s.rough);
}

// The ground reference in outdoorEnvironment is calibrated at midday.
// Apply the same sky adaptation to both levels of a walkable facade.
vec3 walkIndirect(vec3 indirect, vec3 albedo, vec3 haze, float sunHeight) {
    float daylight = smoothstep(-.13,.34,sunHeight);
    return mix(indirect*vec3(.18,.27,.48)+haze*albedo*.22,indirect,daylight);
}

// The avatar uses the standard mesh pipeline. Other surfaces, including the
// interior shader, retain their original metallic-roughness response.
float hairLobe(vec3 T,vec3 N,vec3 H,float shift,float exponent) {
    float h=dot(unitVector(T+shift*N),H);
    return pow(max(0.,1.-h*h),exponent*.5);
}
vec3 characterScatter(Surface s,vec3 N,vec3 V,vec3 L,vec3 T,int tag,float param,float sss) {
    float cosine=dot(N,L), nl=max(cosine,0.);
    if (tag==4) {
        // Spectral diffusion approximation: red light travels farther through
        // tissue. Normalize each wrapped cosine over the sphere.
        float lip=max(param,0.);
        vec3 w=sss*(vec3(.34,.16,.095)+lip*vec3(.12,.045,.02));
        vec3 wrap=max(vec3(0.),cosine+w)/((1.+w)*(1.+w));
        vec3 diffuse=s.albedo*(1.-s.f0)*wrap/pi;
        vec3 transmission=sss*s.albedo*vec3(.12,.025,.009)*pow(max(-cosine,0.),2.);
        Surface oil=Surface(vec3(0),s.f0,0.,.27);
        s.albedo=vec3(0);
        return diffuse+transmission+mix(scatter(s,N,V,L),scatter(oil,N,V,L),.055+.13*lip);
    }
    if (tag==6) {
        vec3 H=unitVector(L+V);
        float glint=hairLobe(T,N,H,.075,108.);
        float scatterBand=hairLobe(T,N,H,-.16,32.);
        float facing=smoothstep(-.05,.45,cosine);
        vec3 spec=vec3(.013)*glint+.033*sqrt(s.albedo)*scatterBand;
        // Scale glints with fibre pigment to avoid a flat white strip on
        // dark roots. Short brow fibres have a softer secondary lobe.
        float pigment=sqrt(max(s.albedo.r,max(s.albedo.g,s.albedo.b)));
        return .85*s.albedo*(.08+nl)/pi+spec*facing*mix(.29,.8,param)*smoothstep(.015,.16,pigment);
    }
    vec3 radiance=scatter(s,N,V,L);
    if (tag==5) {
        // Integrate the narrow reflection of a finite emitter over the
        // cornea. Even a subpixel GGX peak should leave a stable catchlight.
        float angle2=2.*max(0.,1.-dot(reflect(-V,N),L));
        radiance+=s.f0*nl*(86.*exp(-angle2*126.)+1.8*exp(-angle2*20.));
    }
    if (tag==7) {
        float fuzz=pow(1.-clamp(dot(N,V),0.,1.),4.);
        radiance+=sqrt(s.albedo)*(.17*fuzz*nl);
    }
    return radiance;
}
