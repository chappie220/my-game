struct LocalLight {
    vec4 positionRange;
    vec4 colorIntensity;
    vec4 directionOuter;
    vec4 params;
};
struct LightVolume {
    vec4 offsetCountWeight;
    vec4 rectangles[6];
    vec4 heights[2];
    vec4 doorway;
    vec4 leaf;
    vec4 reveal;
    vec4 adjacent;
};

layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 viewProjection;
    mat4 lightVP;
    vec4 eye;
    vec4 lightDirection;
    vec4 sunColor;
    vec4 settings; // exposure, light count, projection (+1 ortho, -half angle equidistant), reverse near
    vec4 fog;
    vec4 sky;
    vec4 blendSphere;
    vec4 moonDirection;
    vec4 cloudParams;
    vec4 windPlanet;
    vec4 weatherSurface;
    vec4 fogLightning;
    vec4 weatherMotion;
    vec4 starBasis;
    vec4 cockpitWeather;
    LocalLight lights[16];
    LightVolume volumes[16];
} scene;
float weatherSeconds() { return scene.weatherMotion.x; }
