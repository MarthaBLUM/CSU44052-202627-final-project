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
#include <functional>
#include "tiny_gltf.h"

#include <render/shader.h>
#include "glad/gl.h"
#include <glm/glm.hpp>
#include "ray_trace.h"
#include <iomanip>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/string_cast.hpp>

struct Model {
    // Shader variable IDs
    GLuint mvpMatrixID;
	GLuint jointMatricesID;
    GLuint modelMatrixID;
    GLuint lightPositionID;
    GLuint lightIntensityID;
    GLuint lightSpaceMatrixID;
    GLuint spotlightDirID ;
    GLuint hasSkinningID;
    GLuint hasTextureID;
    GLuint baseColor;
    GLuint textureID;
    GLuint shadowMapID;
    GLuint programID;
    GLuint timeLocation;

    struct SkinObject {
        // Transforms the geometry into the space of the respective joint
        std::vector<glm::mat4> inverseBindMatrices;

        // Transforms the geometry following the movement of the joints
        std::vector<glm::mat4> globalJointTransforms;

        // Combined transforms
        std::vector<glm::mat4> jointMatrices;
    };
    std::vector<SkinObject> skinObjects;

    // Animation
    struct SamplerObject {
        std::vector<float> input;
        std::vector<glm::vec4> output;
        int interpolation;
    };
    struct ChannelObject {
        int sampler;
        std::string targetPath;
        int targetNode;
    };
    struct AnimationObject {
        std::vector<SamplerObject> samplers;	// Animation data
    };
    std::vector<AnimationObject> animationObjects;


    tinygltf::Model model;

    // Each VAO corresponds to each mesh primitive in the GLTF model
    struct PrimitiveObject {
        GLuint vao;
        std::map<int, GLuint> vbos;
        int rayTraceTextureIndex=-1; // store the texture on the cpu
        GLuint textureID; //need to bind texture-> store it in object, otherwise openGL won't know chich it is and uses the birdbox one which was bound before
    };
    std::vector<PrimitiveObject> primitiveObjects;

    static glm::vec3 getPosition(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index);

    static glm::vec2 getTexCoord(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index);

    // initalising the model
    bool loadModel(tinygltf::Model &model, const char *filename);
    void initialize(const std::string& modelName,RayTracedMirror& mirror);
    unsigned int getIndex(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index);
    void bindMesh(std::vector<PrimitiveObject> &primitiveObjects,
                tinygltf::Model &model, tinygltf::Mesh &mesh,RayTracedMirror& mirror);

    void bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
                        tinygltf::Model &model,tinygltf::Node &node,RayTracedMirror& mirror);
    std::vector<PrimitiveObject> bindModel(tinygltf::Model &model,RayTracedMirror& mirror);

    // Rendering the model
    void drawMesh(const std::vector<PrimitiveObject> &primitiveObjects,
                tinygltf::Model &model, tinygltf::Mesh &mesh);
    void drawModelNodes(const std::vector<PrimitiveObject>& primitiveObjects,
                        tinygltf::Model &model, tinygltf::Node &node);
    void drawModel(const std::vector<PrimitiveObject>& primitiveObjects,tinygltf::Model &model) ;
    void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time,
        const glm::vec3& lightPosition, const glm::vec3& lightIntensity,  glm::vec3 spotlightDir);
    // Ray tracing the model
    void extractMeshFromTinyGLTF(const tinygltf::Model& gltfModel,const tinygltf::Mesh& mesh,
        const glm::mat4& worldTransform,const std::vector<glm::mat4>& jointMatrices, int defaultTextureIndex,std::vector<Triangle>& targetTriangles);
    void buildRayTracingGeometry(const glm::mat4& modelMatrix,std::vector<Triangle>& targetTriangles);

    void calculateMinY(tinygltf::Model& model, tinygltf::Node& node,
        const glm::mat4& parentTransform, float& minY);
    float getModelMinY();
    void cleanup(){glDeleteProgram(programID);}

    //animation & skinning
    void update(float time);
    void updateSkinning(const std::vector<glm::mat4> &nodeTransforms);
    void updateAnimation(const tinygltf::Model &model,
        const tinygltf::Animation &anim,
        const AnimationObject &animationObject, float time,
        std::vector<glm::mat4> &nodeTransforms) ;
    std::vector<AnimationObject> prepareAnimation(const tinygltf::Model &model) ;
    int findKeyframeIndex(const std::vector<float>& times, float animationTime);
    std::vector<SkinObject> prepareSkinning(const tinygltf::Model &model);


};

