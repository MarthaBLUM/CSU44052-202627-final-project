#version 330 core
out vec4 fragColor;
in vec2 uv;

uniform sampler2D textureSampler;
uniform sampler2D normalTexture;
uniform sampler2D depthTexture;
uniform float threshold;
uniform float intensity;
uniform int blurRadius;

void main() {
    // ======= Ambient Occlusion ====== //
    vec2 texel = 1.0 / vec2(textureSize(textureSampler, 0));
    float centerDepth = texture(depthTexture, uv).r;
    float occlusion = 0.0;
    int samples=0;
    float depthThreshold = 0.05;
    for(int y=-2; y<=2; y++){ // checks 5x5
        for(int x=-2; x<=2; x++){
            vec2 sampleUV = clamp(uv + vec2(x, y) * texel * 15.0, vec2(0.0), vec2(1.0));
            float sampleDepth = texture(depthTexture, sampleUV).r;
            float diff = centerDepth - sampleDepth;
            if(diff>0.0001 && diff<depthThreshold) // Neighbour is closer
                occlusion+=clamp(1.0 - diff / 0.05, 0.0, 1.0);
            samples++;
        }
    }
    float ao=1.0 - (occlusion/float(samples))* 0.65; // 1 means no occlusion
    ao = clamp(ao, 0.25,1.0);
    // ======= BLOOM ====== //
    vec3 bloom = vec3(0.0);
    for(int y=-blurRadius; y<=blurRadius; ++y){
        for(int x=-blurRadius; x<=blurRadius; ++x){
            vec3 c = texture(textureSampler, uv+vec2(x,y)*texel).rgb;
            float luminance = dot(c, vec3(0.2126, 0.7152, 0.0722)); // estimate luminance
            if(luminance>threshold) bloom+=c;
        }
    }
    float n = float(2*blurRadius+1);
    bloom /=(n*n);
    // ======= FINAL RESULT ====== //
    vec3 base = texture(textureSampler, uv).rgb*ao;

    fragColor = vec4(base+bloom*intensity, 1.0);
    //fragColor = vec4(vec3(ao), 1.0); // uncomment to test occlusion
}