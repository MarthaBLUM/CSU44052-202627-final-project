#version 330 core

in vec2 uv;
out vec4 fragColor;

uniform sampler2D textureSampler;
uniform int blurRadius;

void main() {
    vec2 texel = 1.0/ vec2(textureSize(textureSampler,0));
    vec4 sum = vec4(0.0);
    for (int y = -blurRadius; y <= blurRadius; ++y) {
        for (int x = -blurRadius; x <= blurRadius; ++x) {
            sum += texture(textureSampler, uv + vec2(x, y) * texel);
        }
    }
    float n = float(2 * blurRadius + 1);
    fragColor = sum / (n * n);
}