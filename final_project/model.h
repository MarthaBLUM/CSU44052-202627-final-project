//
// Created by Martha Blum on 27/11/2026.
//
#pragma once
#ifndef BUFFER_OFFSET
#define BUFFER_OFFSET(i) ((char *)NULL + (i))
#endif

#include <string>
#include <map>
#include <vector>
#include "tiny_gltf.h"

#include <render/shader.h>
#include "glad/gl.h"
#include <glm/glm.hpp>
#include "ray_trace.h"
#include <iomanip>

struct Model {
    // Shader variable IDs
    GLuint mvpMatrixID;
    GLuint modelMatrixID;
    GLuint lightPositionID;
    GLuint lightIntensityID;
    GLuint lightSpaceMatrixID;
    GLuint textureID;
    GLuint shadowMapID;
    GLuint programID;
    GLuint timeLocation;

    tinygltf::Model model;

    // Each VAO corresponds to each mesh primitive in the GLTF model
    struct PrimitiveObject {
        GLuint vao;
        std::map<int, GLuint> vbos;
        GLuint textureID; //need to bind texture-> store it in object, otherwise openGL won't know chich it is and uses the birdbox one which was bound before
    };
    std::vector<PrimitiveObject> primitiveObjects;

    glm::vec3 getPosition(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index);

    bool loadModel(tinygltf::Model &model, const char *filename);
    void initialize(const std::string& modelName, std::vector<Triangle>& rayTriangles, const glm::mat4& modelMatrix = glm::mat4(1.0f));
    unsigned int getIndex(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index);
    void bindMesh(std::vector<PrimitiveObject> &primitiveObjects,
                tinygltf::Model &model, tinygltf::Mesh &mesh,
                std::vector<Triangle>& rayTriangles,
                const glm::mat4& modelMatrix);

    void bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
                        tinygltf::Model &model,tinygltf::Node &node,
                        std::vector<Triangle>& rayTriangle, const glm::mat4& modelMatrix);
    std::vector<PrimitiveObject> bindModel(tinygltf::Model &model,
                        std::vector<Triangle>& rayTriangle, const glm::mat4& modelMatrix);
    void drawMesh(const std::vector<PrimitiveObject> &primitiveObjects,
                tinygltf::Model &model, tinygltf::Mesh &mesh);
    void drawModelNodes(const std::vector<PrimitiveObject>& primitiveObjects,
                        tinygltf::Model &model, tinygltf::Node &node);
    void drawModel(const std::vector<PrimitiveObject>& primitiveObjects,tinygltf::Model &model) ;
    void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time,
        const glm::vec3& lightPosition, const glm::vec3& lightIntensity);
    float getModelMinY();
    void cleanup(){glDeleteProgram(programID);}
};

