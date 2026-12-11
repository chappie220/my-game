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
