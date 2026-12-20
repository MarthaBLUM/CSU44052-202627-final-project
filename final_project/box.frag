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
uniform vec3 spotlightDir;
//for flcikering effect
uniform float u_time;
//for mirror
uniform int isMirror;
//uniform float threshold;
//uniform float intensity;

const float PI = 3.14159;

void main()
{
    vec3 N = normalize(worldNormal);
    vec3 lightD = lightPosition - worldPosition ;
    float r = length(lightD);
    vec3 L = normalize(lightD);
    //spotlight
    float angle = dot(L, -spotlightDir); //angle between light ray and spotlightDir
    float innerCutoff = cos(radians(30.0));
    float outerCutoff = cos(radians(45.0));
    float spotlightFactor = smoothstep(outerCutoff, innerCutoff, angle);

    vec3 texColor = texture(textureSampler, uv).rgb;
    vec3 baseColor = color * texColor;

    vec3 brdf = baseColor / PI;
    float theta = max(dot(N, L), 0.0);

    float exposure = 10.0;
    vec3 irradiance = lightIntensity*exposure / (4.0 * PI * r * r) ;
    // make smooth function between 0;1 for flickering effect (brightness)
    float baseFlicker = sin(u_time * 3.0) * 0.5 + 0.5;
    float fastFlicker = abs(sin(u_time * 55.0));

    float val = mix(1.0, fastFlicker, step(0.7, baseFlicker));
    float flickerMultiplier = max(val, 0.2);

    //irradiance *= flickerMultiplier;

    //shadow
    vec3 projCoords = lightSpace.xyz / lightSpace.w;
    projCoords = projCoords* 0.5 + 0.5;
    float currDepth = projCoords.z;
    // depth currently sotred in the coords (x,y) in shadowMap
    float shadowMapDepth = texture(shadowMap, projCoords.xy).r;
    float shadow=0.1;
    // Check if its inside the light's view (coords not in range 0;1)
    // if not it should be fully lit -> shadow = 1
    if (projCoords.x >= 0.0 && projCoords.x <= 1.0
        && projCoords.y >= 0.0 && projCoords.y <= 1.0
        && projCoords.z <= 1.0 && projCoords.z >= 0.0) {
     /*   float bias =  1e-3;
        shadow=0.0;
        float lightRadius= 10.0;
        vec2 texelSize = vec2(lightRadius) / textureSize(shadowMap, 0);
        int nb=0;
        for(int i=-1; i<2; i++){
            for(int j=-1; j<2; j++){
                float shadowMapDepth = texture(shadowMap, projCoords.xy + vec2(i,j)*texelSize).r;

                shadow += (currDepth >= shadowMapDepth + bias) ? 0.2 : 1.0;
                nb++;
            }
        }
        shadow /=float(nb);*/
        float shadowMapDepth = texture(shadowMap, projCoords.xy).r;
        shadow = (currDepth >= shadowMapDepth + 1e-3) ? 0.2 : 1.0;
    }

    // Lambertian lighting with shadow
    vec3 v = brdf * theta * irradiance * shadow * spotlightFactor;
    if(isMirror == 1) {
        vec3 mirrorTex = texture(textureSampler, uv).rgb;
        v = mirrorTex * irradiance * shadow * spotlightFactor;
    }

    vec3 c = v / (vec3(1.0) + v);

    //gamma correction
    float gamma = 2.2;
    finalColor = pow(c, vec3(1.0/gamma));
}
