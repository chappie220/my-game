// AgX-inspired gamut compression and log exposure. Return display-linear
// RGB: the sRGB attachment handles the transfer after overlay compositing.
vec3 film(vec3 radiance) {
    const mat3 inset = mat3(.842479, .042328, .042375,
                            .078434, .878469, .078434,
                            .079224, .079166, .879142);
    const mat3 outset = mat3(1.196879, -.052896, -.052972,
                             -.098021, 1.151903, -.098044,
                             -.099030, -.098962, 1.151074);
    vec3 x = inset * max(radiance * scene.settings.x, vec3(0.));
    // Pivot contrast at middle gray, then fit a smooth sigmoid over 16.5 stops.
    x = clamp((1.11 * log2(max(x, vec3(.00001))) + 12.80) / 16.5, 0., 1.);
    x = (((((15.5*x-40.14)*x+31.96)*x-6.868)*x+.4298)*x+.1191)*x-.00232;
    x = pow(max(outset * x, vec3(0.)), vec3(2.2));
    return clamp(mix(vec3(dot(x, vec3(.2126,.7152,.0722))), x, 1.07), 0., 1.);
}
