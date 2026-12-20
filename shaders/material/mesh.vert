#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"
#include "common/skinning.glsl"
#include "material/wind.glsl"

layout(location = 0) in vec3 position;
layout(location = 6) in vec4 instance0;
layout(location = 7) in vec4 instance1;
layout(location = 8) in vec4 instance2;
layout(location = 9) in vec4 instance3;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 albedo;
layout(location = 3) in vec2 legacyMetalRough;
layout(location = 4) in vec2 uv;
layout(location = 5) in vec4 tangent;

layout(location = 0) out vec3 world;
layout(location = 1) out vec3 n;
layout(location = 2) out vec3 vertexColor;
layout(location = 3) out vec4 t;
layout(location = 4) out vec2 texCoord;
layout(location = 5) out vec4 lightSpace;

layout(location = 6) out vec2 surfaceData;
layout(location = 7) out vec4 substrate;
layout(location = 8) out vec4 ecology;

// Matches the metric chart packer in engine/terrain/surface.cpp.
vec4 chart(uint bits) {
    return vec4((bits >> 5u) & 31u, (bits >> 10u) & 31u, (bits >> 15u) & 31u, bits >> 20u)
        / vec4(31.,31.,31.,15.);
}

void main() {
    mat4 model = gl_InstanceIndex == 0 ? drawData.model : drawData.model * mat4(instance0, instance1, instance2, instance3);
#ifdef OMG_SKIN
    mat4 skin = skinMatrix();
    vec3 local = (skin * vec4(position, 1)).xyz;
#else
    vec3 local = position;
#endif
    vec4 relative = model * vec4(local, 1);
    relative.xyz += plantMotion(model,local,legacyMetalRough);
    mat3 basis = mat3(model);
    world = relative.xyz;
#ifdef OMG_SKIN
    // Match the CPU vertex frame before interpolation. A blend of rotations
    // can scale normals and tangents even if each joint is rigid.
    mat3 linear = mat3(skin);
    vec3 localNormal = normalize(transpose(inverse(linear)) * normal);
    vec4 localTangent = vec4(normalize(linear * tangent.xyz), tangent.w * sign(determinant(linear)));
#else
    vec3 localNormal = normal;
    vec4 localTangent = tangent;
#endif
    n = transpose(inverse(basis)) * localNormal;
    t = vec4(basis * localTangent.xyz, localTangent.w * sign(determinant(basis)));
    vertexColor = albedo;
    surfaceData = legacyMetalRough;
    texCoord = uv;
    substrate = ecology = vec4(0.);
    if (legacyMetalRough.y >= .996 && legacyMetalRough.y < 1.5 && legacyMetalRough.x >= 0. &&
        uv.x<0.) {
        uvec2 bits = uvec2(-1.-uv.x,uv.y);
        texCoord = vec2(bits & 31u) / 16.;
        substrate = chart(bits.x);
        ecology = chart(bits.y);
        // Snow and ice share a chart. Interpolate signed metres rather than
        // a small offset around 1.0 to keep shoreline derivatives stable.
        ecology.w += substrate.w;
        substrate.w = (legacyMetalRough.y-1.)*65536.;
        // Separate inland free surfaces BEFORE interpolation. A triangle with
        // one ocean vertex must not leak a barycentric mask onto the beach.
        if (drawData.factors.z <= -2097152.)
            surfaceData.x = substrate.w>0. && legacyMetalRough.x>=.5 ? legacyMetalRough.x : 0.;
    }
    // Project the transformed parcel, not each scaled window box. Repeated
    // panels share the same mortar courses and a matching tangent frame.
    if (legacyMetalRough.x==-2. && legacyMetalRough.y>=33. && legacyMetalRough.y<=44.) {
        vec3 localUp=normalize(drawData.model[2].xyz);
        vec3 direction=normalize(n);
        vec3 u=abs(dot(direction,localUp))>.999 ? normalize(drawData.model[0].xyz)
                                                : normalize(cross(localUp,direction));
        vec3 delta=relative.xyz-drawData.model[3].xyz;
        texCoord=vec2(dot(delta,u),dot(delta,cross(direction,u)));
        t=vec4(u,1.);
        surfaceData.x=max(0.,dot(localUp,delta));
    }
    // Only legacy tiles use the interior projection marker. Authored
    // maps and cutouts use the same mesh UVs as the shadow pass.
    else if (gl_InstanceIndex != 0 && uv.x >= 10000. && drawData.factors.z >= 0.) {
        vec3 U = normalize(t.xyz);
        vec3 V = cross(normalize(n), U) * t.w;
        texCoord = vec2(dot(world, U), dot(world, V));
    }
    lightSpace = scene.lightVP * relative;
    gl_Position = scene.viewProjection * relative;
    // Infinite far plane with reversed D32 for planetary camera ranges.
    if (scene.settings.w > 0.) gl_Position.z = scene.settings.w;
}
