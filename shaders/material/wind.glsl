// Both passes bend the same live wood (.8125) and foliage (.875).
// The instance origin is the root. Project only its local displacement
// so even the smallest stems retain precision in the flight frame.
vec3 plantMotion(mat4 model,vec3 position,vec2 surface) {
    if (scene.windPlanet.w==0. || gl_InstanceIndex==0 ||
        (surface.y!=.8125 && surface.y!=.875)) return vec3(0.);
    vec3 local=mat3(model)*position;
    vec3 up=scene.sky.xyz, wind=scene.windPlanet.xyz;
    float speed=length(wind);
    float h=max(0.,dot(local,up));
    bool grass=surface.x<0.;
    float flex=grass ? .026*smoothstep(.25,1.,-surface.x) :
                       .009*smoothstep(.16,4.6,h);
    // Instance yaw and scale vary the natural frequency independently of
    // the floating origin. Smaller eddies move the outermost leaf tips.
    float phase=dot(model[0].xyz,vec3(3.1,2.6,4.3));
    float time=weatherSeconds();
    float wave=(1.36+.039*speed)*time+phase;
    float gust=.89+.24*sin(wave)+.14*sin(2.24*wave+.45*h);
    if (surface.y==.875)
        gust+=.052*sin(4.8*wave+dot(local,vec3(4.3,1.8,2.9)));
    vec3 deflection=wind*(flex*gust);
    // Shorten the vertical projection as the stem inclines.
    return h*(normalize(up+deflection)-up);
}
