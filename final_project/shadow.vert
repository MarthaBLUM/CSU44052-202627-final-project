#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 3) in ivec4 vertexJoint;
layout(location = 4) in vec4 vertexWeight;

uniform mat4 Model;
uniform mat4 lightSpaceMatrix;
uniform mat4 jointMatrix[200];
uniform bool isAnimated;

void main() {

    vec4 skinPos;
    if (isAnimated) {
        // Animated model: apply LBS
        mat4 skinMatrix = vertexWeight.x * jointMatrix[vertexJoint.x] +
        vertexWeight.y * jointMatrix[vertexJoint.y] +
        vertexWeight.z * jointMatrix[vertexJoint.z] +
        vertexWeight.w * jointMatrix[vertexJoint.w];

        skinPos = skinMatrix * vec4(vertexPosition, 1.0);
    } else {
        // Static model: no skinning needed
        skinPos = vec4(vertexPosition, 1.0);
    }

    gl_Position = lightSpaceMatrix * Model* skinPos;
}
