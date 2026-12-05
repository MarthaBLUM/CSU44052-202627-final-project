#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec2 vertexUV;
layout(location = 2) in vec3 vertexNormal;
layout(location = 3) in ivec4 vertexJoint;
layout(location = 4) in vec4 vertexWeight;

// Matrix for vertex transformation
uniform mat4 MVP;
uniform mat4 lightSpaceMatrix;
uniform mat4 Model;
uniform mat4 jointMatrix[200];
uniform bool hasSkinning; //  to know if shader should apply LBS

// Output data, to be interpolated for each fragment
out vec2 uv;
out vec3 worldPosition;
out vec3 worldNormal;
out vec4 lightSpace;

void main() {
    vec4 skinPos;
    vec3 skinNormal;

    if (hasSkinning) {
        // Animated model: apply LBS
        mat4 skinMatrix = vertexWeight.x * jointMatrix[vertexJoint.x] +
        vertexWeight.y * jointMatrix[vertexJoint.y] +
        vertexWeight.z * jointMatrix[vertexJoint.z] +
        vertexWeight.w * jointMatrix[vertexJoint.w];

        skinPos = skinMatrix * vec4(vertexPosition, 1.0);
        skinNormal = mat3(skinMatrix) * vertexNormal;
    } else {
        // Static model: no skinning needed
        skinPos = vec4(vertexPosition, 1.0);
        skinNormal = vertexNormal;
    }
    // Transform vertex
    vec4 worldPos = Model * skinPos;
    gl_Position =  MVP * skinPos;

    // World-space geometry
    worldPosition = worldPos.xyz;
    worldNormal = normalize(transpose(inverse(mat3(Model))) * skinNormal);

    //light space position
    lightSpace = lightSpaceMatrix *worldPos;

    // Pass vertex UV to the fragment shader
    uv = vertexUV;
}
