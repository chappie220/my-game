struct LocalLight {
    vec4 positionRange;
    vec4 colorIntensity;
    vec4 directionOuter;
    vec4 params;
};

layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 viewProjection;
    mat4 lightVP;
    vec4 eye;
    vec4 lightDirection;
    vec4 sunColor;
    vec4 settings;
    vec4 fog;
    vec4 sky;
    vec4 blendSphere;
    LocalLight lights[16];
} scene;
