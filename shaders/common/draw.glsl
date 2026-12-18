layout(push_constant) uniform Draw {
    mat4 model;
    vec4 baseMetal;
    vec4 emissiveRough;
    vec4 factors;
    uvec4 climate;
} drawData;

// Only the avatar's two-pass cards carry vertex opacity. Ordinary
// single-pass masks retain their full texture alpha and LOD interval.
bool groomCard(vec2 surface) { return round(surface.y)==6. && surface.x>=2.; }
float groomOpacity(float x) { return x-(x>=6. ? 6. : x>=4. ? 4. : 2.); }
