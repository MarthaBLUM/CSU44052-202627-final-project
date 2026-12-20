#version 330 core
out vec4 fragColor;
in vec2 uv;

uniform sampler2D textureSampler;
uniform float threshold;
uniform float intensity;
uniform int blurRadius;

vec3 bloom =vec3(0.0);

void main() {
    vec2 texel = 1.0 / vec2(textureSize(sceneTex, 0));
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
    vec3 color = texture(textureSampler, uv).rgb;

    fragColor = vec4(color+bloom*intensity, 1.0);
}