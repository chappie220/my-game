// Each pixel belongs to one half-open interval. Replacing two draws uses
// the same threshold on both sides, including during a change of direction.
bool covered() {
    uint limits = uint(-drawData.factors.w);
    float order = fract(52.982 * fract(dot(floor(gl_FragCoord.xy),
                                           vec2(.06711056, .00583715))));
    float index = order * 4095.;
    return index >= float(limits >> 12u) && index < float(limits & 4095u);
}
