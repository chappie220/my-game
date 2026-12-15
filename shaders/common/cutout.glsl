// Negative factors.z packs map flags, albedo weight and cutoff (scene_textures.hpp).
void cutout(float alpha, vec3 worldPosition) {
    float cutoff = float(uint(-drawData.factors.z) & 8191u) / 8191.;
    // Swap axes to decorrelate the hash from the LOD coverage interval.
    float ign = fract(52.9829189 * fract(dot(floor(gl_FragCoord.yx), vec2(.06711056, .00583715))));
    // Preserve the coverage midpoint. Only the narrow transition around
    // it is stochastic, so fine roots and clear gaps remain stable at 1 spp.
    if (alpha < cutoff * mix(.86, .94, ign))
        terminateInvocation;
    // A zero-width interval can be encoded as negative zero.
    if ((floatBitsToUint(drawData.factors.w) >> 31u) != 0u && !covered(worldPosition))
        terminateInvocation;
}
