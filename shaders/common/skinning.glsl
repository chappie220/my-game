// Only skinned pipelines declare binding 2 and the frame palette.
// The terrain-only climate lanes carry the draw's matrix offset/count.
#ifdef OMG_SKIN
layout(location = 10) in uvec4 joints;
layout(location = 11) in vec4 weights;
layout(set = 0, binding = 9, std430) readonly buffer Palette {
    mat4 matrices[];
} palette;

mat4 skinMatrix() {
    uvec4 j = drawData.climate.x + joints;
    return weights.x * palette.matrices[j.x] + weights.y * palette.matrices[j.y]
         + weights.z * palette.matrices[j.z] + weights.w * palette.matrices[j.w];
}
#endif
