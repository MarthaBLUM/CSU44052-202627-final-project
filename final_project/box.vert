#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexColor;
layout(location = 2) in vec2 vertexUV;
layout(location = 3) in vec3 vertexNormal;

// Output data, to be interpolated for each fragment
out vec3 color;
out vec2 uv;
out vec3 worldPosition;
out vec3 worldNormal;
out vec4 lightSpace;

uniform mat4 MVP;
uniform mat4 lightSpaceMatrix;
uniform mat4 Model;

void main() {
    // Transform vertex
    vec4 worldPos = Model * vec4(vertexPosition, 1);
    gl_Position =  MVP * vec4(vertexPosition, 1);
    
    // Pass vertex color to the fragment shader
    color = vertexColor;

    // World-space geometry 
    worldPosition = worldPos.xyz;
    worldNormal = normalize(transpose(inverse(mat3(Model))) * vertexNormal);

    //light space position
    lightSpace = lightSpaceMatrix *worldPos;
    uv = vertexUV;
}
