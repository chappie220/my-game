layout(push_constant) uniform Draw {
    mat4 model;
    vec4 baseMetal;
    vec4 emissiveRough;
    vec4 factors;
    uvec4 climate;
} drawData;
