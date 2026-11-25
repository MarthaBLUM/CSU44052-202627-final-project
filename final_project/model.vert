#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;
layout(location = 2) in vec3 vertexNormal;

// Matrix for vertex transformation
uniform mat4 MVP;
uniform mat4 lightSpaceMatrix;
uniform mat4 Model;

// Output data, to be interpolated for each fragment
out vec2 uv;
out vec3 worldPosition;
out vec3 worldNormal;
out vec4 lightSpace;

void main() {
    // Transform vertex
    vec4 worldPos = Model * vec4(vertexPosition, 1);
    gl_Position =  MVP * vec4(vertexPosition, 1);


    // World-space geometry
    worldPosition = worldPos.xyz;
    worldNormal = normalize(transpose(inverse(mat3(Model))) * vertexNormal);

    //light space position
    lightSpace = lightSpaceMatrix *worldPos;

    // Pass vertex UV to the fragment shader
    uv = vertexUV;
}
