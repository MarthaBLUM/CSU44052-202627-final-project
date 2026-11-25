#version 330 core

in vec3 color;
in vec2 uv;
in vec3 worldPosition;
in vec3 worldNormal;
in vec4 lightSpace;

out vec3 finalColor;

uniform sampler2D textureSampler;
uniform sampler2D shadowMap;
uniform vec3 lightPosition;
uniform vec3 lightIntensity;

const float PI = 3.14159;

void main()
{
    // TODO: lighting, tone mapping, gamma correction

    vec3 N = normalize(worldNormal);
    vec3 lightD = lightPosition - worldPosition ;
    float r = length(lightD);
    vec3 L = normalize(lightD);

    vec3 brdf = color / PI;
    float theta = max(dot(N, L), 0.0);

    float exposure = 100.0;
    vec3 irradiance = lightIntensity*exposure / (4.0 * PI * r * r) ;

    //shadow
    vec3 projCoords = lightSpace.xyz / lightSpace.w;
    projCoords = projCoords* 0.5 + 0.5;
    float depth = projCoords.z;
    // depth currently sotred in the coords (x,y) in dhadowMap
    float shadowMapDepth = texture(shadowMap, projCoords.xy).r;
    float shadow=1.0;
    // Check if its inside the light's view (coords not in range 0;1)
    // if not it should be fully lit -> shadow = 1
    if (projCoords.x >= 0.0 && projCoords.x <= 1.0 && projCoords.y >= 0.0 && projCoords.y <= 1.0 && projCoords.z <= 1.0) {
        float shadowMapDepth = texture(shadowMap, projCoords.xy).r;
        shadow = (depth >= shadowMapDepth + 1e-3) ? 0.2 : 1.0;
    }

    // Lambertian lighting with shadow
    vec3 v = brdf * theta * irradiance * shadow;
    vec3 c = v / (vec3(1.0) + v);

    //gamma correction
    float gamma = 2.2;
    finalColor = pow(c, vec3(1.0/gamma))* texture(textureSampler, uv).rgb;
}
