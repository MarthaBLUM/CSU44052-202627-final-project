//
// Created by Martha Blum on 22/12/2026.
//
#pragma once
#include <random>
#include <set>
#include <vector>

#include "glad/gl.h"
#include "glm/gtc/quaternion.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "ray_trace.h"
#include "render/shader.h"

extern glm::vec3 eye_center;
extern GLuint LoadTextureTileBox(const char *texture_file_path, RayTracedMirror& mirror) ;

namespace CorridorSpace {

    static const float FLOOR_Y= 0.0f;
    static const float CEILING_Y=500.0f;
    static const int MAX_SNAKES = 4;

    static const int RECYCLE_NB_SEGMENTS = 5;
    static const int RECYCLE_SENSITIVTY = 3;

    static constexpr int SEGMENT_COUNT = 14;
    static constexpr float SEGMENT_LENGTH= 500.0f;
    static constexpr float WORLD_ORIGIN_LENGTH=10000.0f;
    static constexpr float FLOORCEIL_UV_SCALE= WORLD_ORIGIN_LENGTH*2/500.0f;
	static constexpr size_t FLOATS_PER_MIRROR = 4 * 3; // 12 floats per mirror quad

    static constexpr size_t FLOATS_PER_QUAD = 4 * 3;
    static constexpr size_t WALLS_PER_SEGMENT = 2;
    static constexpr size_t FLOATS_PER_SEGMENT = WALLS_PER_SEGMENT * FLOATS_PER_QUAD; // 48 floats
    static constexpr size_t INIT_FLOATS = 6 * FLOATS_PER_QUAD;

    static constexpr size_t WORLD_WALL_COLLIDERS = 4;
    static constexpr size_t COLLIDERS_PER_SEGMENT = 2;

    struct GridCell {
        int x;
        int z;
        bool operator==(const GridCell& other) const { return x == other.x && z == other.z;}
        bool operator<(const GridCell& other) const {
            if (x != other.x) return x < other.x;
            return z < other.z;
        }
    };

    struct CorridorSegment {
        glm::vec3 position{};
        float angleDegrees = 0.0f;
        float angleChange = 0.0f;
        int mirrorIdx = -1;
        glm::vec3 snakePos{};
    };

    struct WallCollider {
        glm::vec2 a;
        glm::vec2 b;
    };

    struct SegmentResult {
        bool changed = false;
        glm::vec3 triggeredPos{};
        bool frontRecycle = false;
        std::vector<glm::vec3> alienPositions;
    };
    enum SectionType {WALL, CEILING, FLOOR};

    struct Corridor{
        std::mt19937 rng{std::random_device{}()};
        std::vector<GLfloat> vertex_buffer_data;
        std::vector<GLfloat> uv_buffer_data;
        std::vector<GLfloat> normal_buffer_data;
        std::vector<GLfloat> color_buffer_data;
        std::vector<GLuint> combined_indices;

        std::vector<GLuint> floor_indices;
        std::vector<GLuint> ceiling_indices;
        std::vector<GLuint> wall_indices;

        // Separate mirror geometry buffers
        std::vector<GLfloat> mirror_vertex_buffer_data;
        std::vector<GLfloat> mirror_uv_buffer_data;
        std::vector<GLuint> mirror_indices;

        GLuint mirrorVertexBufferID;
        GLuint mirrorUvBufferID;
        GLuint mirrorIndexBufferID;

        std::vector<Mirror> mirrors;
        // OpenGL buffers
        GLuint vertexArrayID;
        GLuint vertexBufferID;
        GLuint indexBufferID;
        GLuint colorBufferID;
        GLuint uvBufferID;
        GLuint wallTextureID;
        GLuint floorTextureID;
        GLuint ceilingTextureID;
        GLuint normalBufferID;

        // Shader variable IDs
        GLuint mvpMatrixID;
        GLuint textureSamplerID;
        GLuint modelMatrixID;
        GLuint lightPositionID;
        GLuint lightIntensityID;
        GLuint spotlightDirID;
        GLuint lightSpaceMatrixID;
        GLuint shadowMapID;
        GLuint programID;
        GLuint timeLocationID;
        GLuint isMirrorID;

        const float NO_SNAKEY = -500.0f;


        Material wallMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 0 };
        Material floorMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 1 };
        Material ceilingMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 2 };
        Material mirrorMaterial{ SPEC, Vec(0,0,0), Vec(1, 1, 1), -1 };

        std::set<GridCell> cells;
        std::vector<WallCollider> wallColliders;
        std::vector<CorridorSegment> segments;

        void writeSegmentColliders(size_t segIdx);

        void writeSegmentVertices( CorridorSegment segment, size_t offset, bool backward=false,float angleChange=0.0f);
	    void addSection(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, SectionType type);
        void addCorridorSegment(CorridorSegment& segment, int ct=-1);
        glm::vec3 getForward(double angleDegrees);
        void worldSegments();
        std::vector<glm::vec3> createInitialSegments(RayTracedMirror& mirror);
        bool chooseNextStep(const glm::vec3& basePos, float baseAngleDegrees, float stepSign,
            glm::vec3& outPos, float& outAngleChange, std::set<GridCell>& occupied);
        glm::vec3 chooseSpionPos(glm::vec3 currentPos);

        void computeMirrorCorners(const CorridorSegment& segment, float mirrorSide,
                               glm::vec3& m0, glm::vec3& m1, glm::vec3& m2, glm::vec3& m3) const ;
        void writeMirrorVertices(const CorridorSegment& segment, float mirrorSide, size_t mirrorIdx);
        void appendMirrorForSegment(const CorridorSegment& segment, const float mirrorSide);

        void addMirror(std::vector<GLfloat> mirrorVertices, const float offset=0.0f);

        SegmentResult recycleSegments ();

        void uploadBuffersToGPU();
        std::vector<Triangle> getRayTracePlanes() const;
        std::vector<glm::vec3> initialise(RayTracedMirror& mirror);
        void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix,
                    GLuint shadowMapTexture, float time, glm::vec3 spotlightDir);
        void cleanup();
    };
    ;
}
