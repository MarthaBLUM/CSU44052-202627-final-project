#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/string_cast.hpp>

// #define TINYGLTF_NOEXCEPTION // optional. disable exception handling."
#include "stb_image.h"
#include "stb_image_write.h"

#include <render/shader.h>

#include <vector>
#include <iostream>
#include <iomanip>
#define _USE_MATH_DEFINES
#include <math.h>
#include <sstream>

#include "model.h"
#include "ray_trace.h"


struct Corridor;
static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static bool updateMirror = true;
static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void cursor_callback(GLFWwindow *window, double xpos, double ypos);

// OpenGL camera view parameters
static glm::vec3 eye_center(0.0f, 300.0f, 100.0f);
static glm::vec3 lookat(0.0f, 300.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 1.0f;
static float zFar = 10000.0f;

// Lighting control
const glm::vec3 wave500(0.0f, 255.0f, 146.0f);
const glm::vec3 wave600(255.0f, 190.0f, 0.0f);
const glm::vec3 wave700(205.0f, 0.0f, 0.0f);
glm::vec3 lightIntensity = 15.0f * (8.0f * wave500 + 15.6f * wave600 + 18.4f * wave700);
glm::vec3 lightPosition(50.0f, 210.0f, 0.0f);

// Animation
static bool playAnimation = true;
static float playbackSpeed = 1.5f;

// Shadow mapping
static glm::vec3 lightUp(0, 1, 0);
static int shadowMapWidth = 0;
static int shadowMapHeight = 0;

static float depthFoV = 110.f;
static float depthNear = 1.0f;
static float depthFar = 1000.f;

// View control
static float viewAzimuth = 89.5f;
static float viewPolar = 20.0f;
static float viewDistance = 150.0f;

// Helper flag and function to save depth maps for debugging
static bool saveDepth = false;
// Helper pointer for tracking camera bounds
static Corridor* activeCorridor = nullptr;

// This function retrieves and stores the depth map of the default frame buffer
// or a particular frame buffer (indicated by FBO ID) to a PNG image.
static void saveDepthTexture(GLuint fbo, std::string filename) {
    int width = shadowMapWidth;
    int height = shadowMapHeight;
	if (shadowMapWidth == 0 || shadowMapHeight == 0) {
		width = windowWidth;
		height = windowHeight;
	}
    int channels = 3;

    std::vector<float> depth(width * height);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadBuffer(GL_DEPTH_COMPONENT);
    glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    std::vector<unsigned char> img(width * height * 3);
    for (int i = 0; i < width * height; ++i) img[3*i] = img[3*i+1] = img[3*i+2] = depth[i] * 255;

    stbi_write_png(filename.c_str(), width, height, channels, img.data(), width * channels);
}

void calculateNormal(const GLfloat p1[3], const GLfloat p2[3], const GLfloat p3[3], GLfloat normal[3]) {
	GLfloat u[3] = {p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]};
	GLfloat v[3] = {p3[0] - p1[0], p3[1] - p1[1], p3[2] - p1[2]};

	normal[0] = (u[1] * v[2]) - (u[2] * v[1]);
	normal[1] = (u[2]*v[0]) - (u[0]*v[2]);
	normal[2] = (u[0]*v[1])-(u[1]*v[0]);
	GLfloat length = sqrt(normal[0]*normal[0] + normal[1]*normal[1] + normal[2]*normal[2]);
	if (length!=0.0f) {
		normal[0] /= length;
		normal[1] /= length;
		normal[2] /= length;
	}
}

void loadNormalBuffer(const std::vector<GLfloat>& vertex_buffer, std::vector<GLfloat>& normal_buffer) {
	for (int i = 0; i < vertex_buffer.size(); i+=4*3) {
		GLfloat normal[3];
		calculateNormal(&vertex_buffer[i],&vertex_buffer[i+3],&vertex_buffer[i+6], normal);
		for (int j=0;j<4;j++) { //go though every vertice opf the face
			int idx=i+3*j;
			normal_buffer[idx] = normal[0];
			normal_buffer[idx+1] = normal[1];
			normal_buffer[idx+2] = normal[2];
		}
	}
}



static GLuint LoadTextureTileBox(const char *texture_file_path, RayTracedMirror& mirror) {
	int w, h, channels;
	uint8_t* img = stbi_load(texture_file_path, &w, &h, &channels, 3);
	GLuint texture;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);

	// To tile textures on a box, we set wrapping to repeat
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);	// S is horizontal U
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);	// T is vertical V
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); // Minification, Surface is far from camera
	// MIPMAP enables trilinear filtering (high quality minification setting)
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);	// Magnification, when camera is closer to image actual size.
	// GL_LINEAR blends pixels with bilinear interpolation

	if (img) {
		// load image into current OpenGL texture
		CPUTexture cpuTex;
		cpuTex.width = w;
		cpuTex.height = h;
		cpuTex.pixels.assign(img, img + (w * h * 3));
		mirror.textures.push_back(cpuTex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, img);
		glGenerateMipmap(GL_TEXTURE_2D);
	} else {
		std::cout << "Failed to load texture " << texture_file_path << std::endl;
	}
	stbi_image_free(img);

	return texture;
}
// walls are 500 width, 500 height
// floors are 550 width, 500 height

static const float FLOOR_Y= 0.0f;
static const float CEILING_Y=500.0f;
// FLOOR UV SCALE: 550/500 = 1.1f=> width should be x1.1 of height uv
static const double FLOOR_UV_SCALE=1.1f;

struct Corridor {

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

	struct CorridorSegment {
		glm::vec3 position;
		float angleDegrees = 0.0f;
		size_t firstVertex;
		size_t vertexCount;

		size_t firstCollider;
		size_t colliderCount;
		bool hasMirror = false;
	};

	Material wallMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 0 };
	Material floorMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 1 };
	Material ceilingMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 2 };
	Material mirrorMaterial{ SPEC, Vec(0,0,0), Vec(1, 1, 1), -1 };

	struct CorridorPathState {
	    glm::vec3 pos = glm::vec3(0.0f, 0.0f, 300.0f);
		double angleDegrees = 0.0f; // 0 = -Z, 90 = -X, 180 = +Z, 270 = +X
	};
	struct WallCollider {
		glm::vec2 a; // X,Z
		glm::vec2 b; // X,Z
	};
	CorridorPathState pathState;
	std::vector<WallCollider> wallColliders;
	std::vector<CorridorSegment> segments;
	static constexpr int SEGMENT_COUNT = 5;
	static constexpr float SEGMENT_LENGTH= 500.0f;

	bool needMoreCorridor() {
		float distance=glm::distance(glm::vec2(eye_center.x, eye_center.z),
			glm::vec2(pathState.pos.x, pathState.pos.z));
		// TODO REMOVE DEBUG
		std::cout << "Camera: " << eye_center.x << ", " << eye_center.z
			  << " | Corridor endpoint: " << pathState.pos.x << ", "
			  << pathState.pos.z
			  << " | Distance: " << distance << std::endl;
		// END DEBUG
		return distance<1400.0f;
	}
	void createInitialSegments(RayTracedMirror& mirror){
		segments.clear();
		wallColliders.clear();

		pathState.pos = glm::vec3(0.0f, 0.0f, 300.0f);
		pathState.angleDegrees = 0.0f;

		for (int i = 0; i < SEGMENT_COUNT; ++i){
			CorridorSegment segment;

			segment.position = pathState.pos;
			segment.firstVertex = vertex_buffer_data.size() / 3;
			segment.firstCollider = wallColliders.size();

			//TODO ADD MIRROR AND TURNING
			addCorridorSegment(segment, 0.0f);

			segment.vertexCount = vertex_buffer_data.size() / 3 - segment.firstVertex;
			segment.colliderCount = wallColliders.size() - segment.firstCollider;
			segments.push_back(segment);
			// Next segment is directly in front of this one.
			pathState.pos.z -= SEGMENT_LENGTH;
		}
		mirror.setMirrors(mirrors);
		mirror.setTriangles(getRayTracePlanes());
	}
	void generateEndlessPath(int segmentCount, RayTracedMirror& mirror) {
	/*	for (int i = 0; i < segmentCount; ++i) {
	        bool addMirror = (rand() % 2 != 0);
	    	float angleChange =0.0f;
	    	if (i > 0 && (rand() % 5 == 0)) {// Randomly turn left or right
	    		angleChange =  (rand() % 2 == 0) ? 90.0f : -90.0f;
	    	}
	    	pathState.angleDegrees+=angleChange;
	        addCorridorSegment(pathState.pos, pathState.angleDegrees, addMirror, angleChange);
	    	float rad = glm::radians(pathState.angleDegrees);
	    	pathState.pos.x += sin(rad) * WALL_WIDTH;
	    	pathState.pos.z -= cos(rad) * WALL_WIDTH;
	    }*/
	}
	void uploadBuffersToGPU() {
		glBindVertexArray(vertexArrayID);
	    combined_indices.clear();
	    combined_indices.insert(combined_indices.end(), floor_indices.begin(), floor_indices.end());
	    combined_indices.insert(combined_indices.end(), ceiling_indices.begin(), ceiling_indices.end());
	    combined_indices.insert(combined_indices.end(), wall_indices.begin(), wall_indices.end());
	  //  combined_indices.insert(combined_indices.end(), mirror_indices.begin(), mirror_indices.end());

	    normal_buffer_data.resize(vertex_buffer_data.size());
	    loadNormalBuffer(vertex_buffer_data, normal_buffer_data);

	    glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
	    glBufferData(GL_ARRAY_BUFFER, vertex_buffer_data.size() * sizeof(GLfloat), vertex_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
	    glBufferData(GL_ARRAY_BUFFER, uv_buffer_data.size() * sizeof(GLfloat), uv_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ARRAY_BUFFER, colorBufferID);
	    glBufferData(GL_ARRAY_BUFFER, color_buffer_data.size() * sizeof(GLfloat), color_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
	    glBufferData(GL_ARRAY_BUFFER, normal_buffer_data.size() * sizeof(GLfloat), normal_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
	    glBufferData(GL_ELEMENT_ARRAY_BUFFER, combined_indices.size() * sizeof(GLuint), combined_indices.data(), GL_STATIC_DRAW);

	    // Mirror buffers
	    glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
	    glBufferData(GL_ARRAY_BUFFER, mirror_vertex_buffer_data.size() * sizeof(GLfloat), mirror_vertex_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ARRAY_BUFFER, mirrorUvBufferID);
	    glBufferData(GL_ARRAY_BUFFER, mirror_uv_buffer_data.size() * sizeof(GLfloat), mirror_uv_buffer_data.data(), GL_STATIC_DRAW);

	    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mirrorIndexBufferID);
	    glBufferData(GL_ELEMENT_ARRAY_BUFFER, mirror_indices.size() * sizeof(GLuint), mirror_indices.data(), GL_STATIC_DRAW);
		// Unbind VAO after all updates
		glBindVertexArray(0);

		GLenum err = glGetError();
		if (err != GL_NO_ERROR) {
			std::cerr << "Buffer upload OpenGL error: "
					  << err << std::endl;
		}
	}

	void addMirror(std::vector<GLfloat> mirrorVertices) {
		unsigned int mirrorBaseIndex = mirror_vertex_buffer_data.size() / 3;
		mirror_vertex_buffer_data.insert(mirror_vertex_buffer_data.end(), mirrorVertices.begin(), mirrorVertices.end());

		std::vector<GLfloat> mirrorUVs = { 0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f };
		mirror_uv_buffer_data.insert(mirror_uv_buffer_data.end(), mirrorUVs.begin(), mirrorUVs.end());

		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 1);mirror_indices.push_back(mirrorBaseIndex + 2);
		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 2);mirror_indices.push_back(mirrorBaseIndex + 3);

		mirrors.emplace_back(
			Vec(mirrorVertices.at(0), mirrorVertices.at(1), mirrorVertices.at(2) ),
			Vec(mirrorVertices.at(3), mirrorVertices.at(4), mirrorVertices.at(5) ),
			Vec(mirrorVertices.at(6), mirrorVertices.at(7), mirrorVertices.at(8) ),
			Vec(mirrorVertices.at(9), mirrorVertices.at(10), mirrorVertices.at(11) )
		);
	}

	enum SectionType {WALL, CEILING, FLOOR, END_WALL};

	void addSection(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, SectionType type) {
		unsigned int baseIndex = vertex_buffer_data.size() / 3;

		std::vector<GLfloat> quadVertices = {
			p0.x, p0.y, p0.z,
			p1.x, p1.y, p1.z,
			p2.x, p2.y, p2.z,
			p3.x, p3.y, p3.z
		};
		vertex_buffer_data.insert(vertex_buffer_data.end(), quadVertices.begin(), quadVertices.end());
		if (type == WALL || type == END_WALL) {
			wallColliders.push_back({
				glm::vec2(p0.x, p0.z),
				glm::vec2(p1.x, p1.z)
			});
		}
		std::vector<GLfloat> quadUV = {0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f};

		for (size_t i = 0; i < 4; ++i) {
			color_buffer_data.push_back(1.0f);
			color_buffer_data.push_back(1.0f);
			color_buffer_data.push_back(1.0f);
			if (type==FLOOR) quadUV[i*2]*=FLOOR_UV_SCALE; // resize texture so its not stretched/cut off
		}

		if (type == FLOOR) {
			floor_indices.push_back(baseIndex);floor_indices.push_back(baseIndex + 1);floor_indices.push_back(baseIndex + 2);
			floor_indices.push_back(baseIndex);floor_indices.push_back(baseIndex + 2);floor_indices.push_back(baseIndex + 3);
		} else if (type == CEILING) {
			ceiling_indices.push_back(baseIndex);ceiling_indices.push_back(baseIndex + 1);ceiling_indices.push_back(baseIndex + 2);
			ceiling_indices.push_back(baseIndex);ceiling_indices.push_back(baseIndex + 2);ceiling_indices.push_back(baseIndex + 3);
		} else {
			wall_indices.push_back(baseIndex);wall_indices.push_back(baseIndex + 1);wall_indices.push_back(baseIndex + 2);
			wall_indices.push_back(baseIndex);wall_indices.push_back(baseIndex + 2);wall_indices.push_back(baseIndex + 3);
		}
		uv_buffer_data.insert(uv_buffer_data.end(), quadUV.begin(), quadUV.end());
	}

	void addCorridorSegment(const CorridorSegment segment, float angleChange) {
		float halfWidth = SEGMENT_LENGTH / 2.0f;
		/*std::vector<GLfloat> vertex_buffer_data {
			// FLOOR
			WIDTH/2.0f, FLOOR_Y, -WIDTH/2.0f, -WIDTH/2.0f, FLOOR_Y, -WIDTH/2.0f,
			-WIDTH/2.0f, FLOOR_Y, WIDTH/2.0f, WIDTH/2.0f, FLOOR_Y, WIDTH/2.0f,
			// CEILING
			-WIDTH/2.0f, CEILING_Y, -WIDTH/2.0f, WIDTH/2.0f, CEILING_Y, -WIDTH/2.0f,
			WIDTH/2.0f, CEILING_Y, WIDTH/2.0f, -WIDTH/2.0f, CEILING_Y, WIDTH/2.0f,
			// LEFT WALL
			-WIDTH/2.0f, FLOOR_Y, WIDTH/2.0f, -WIDTH/2.0f, FLOOR_Y, -WIDTH/2.0f,
			-WIDTH/2.0f, CEILING_Y, -WIDTH/2.0f, -WIDTH/2.0f, CEILING_Y, WIDTH/2.0f,
			// RIGHT WALL
			WIDTH/2.0f, FLOOR_Y, -WIDTH/2.0f, WIDTH/2.0f, FLOOR_Y, WIDTH/2.0f,
			WIDTH/2.0f, CEILING_Y, WIDTH/2.0f, WIDTH/2.0f, CEILING_Y, -WIDTH/2.0f,
		};*/
		glm::mat4 segmentModel = glm::translate(glm::mat4(1.0f), segment.position);
		segmentModel = glm::rotate(segmentModel, glm::radians(segment.angleDegrees), glm::vec3(0.0f, 1.0f, 0.0f));

		std::vector<GLuint> index_buffer_data {
			//room
			0, 1, 2, 0, 2, 3,
			4, 5, 6, 4, 6, 7,
			8, 9, 10, 8, 10, 11,
			12, 13, 14, 12, 14, 15,
		};
		auto t = [&](const glm::vec3& v) {
			return glm::vec3(segmentModel * glm::vec4(v, 1.0f));
		};
		// Local bounding corners for a straight segment centered around origin along Z
		glm::vec3 localFloorBL = t(glm::vec3(halfWidth, FLOOR_Y, -halfWidth));
		glm::vec3 localFloorBR = t(glm::vec3( -halfWidth, FLOOR_Y, -halfWidth));
		glm::vec3 localFloorTR = t(glm::vec3(-halfWidth, FLOOR_Y,  halfWidth));
		glm::vec3 localFloorTL = t(glm::vec3( halfWidth, FLOOR_Y,  halfWidth));

		glm::vec3 localCeilBL = t(glm::vec3( -halfWidth, CEILING_Y, -halfWidth));
		glm::vec3 localCeilBR = t(glm::vec3(halfWidth, CEILING_Y, -halfWidth));
		glm::vec3 localCeilTR = t(glm::vec3(halfWidth, CEILING_Y,  halfWidth));
		glm::vec3 localCeilTL = t(glm::vec3( -halfWidth, CEILING_Y,  halfWidth));

		addSection(localFloorBL, localFloorBR, localFloorTR, localFloorTL, FLOOR);
		addSection(localCeilBL, localCeilBR, localCeilTR, localCeilTL, CEILING);
		if (angleChange==0.0f) {
			// Left wall
			addSection(localFloorTR, localFloorBR, localCeilBL, localCeilTL, WALL);
			// Right wall
			addSection(localFloorBL, localFloorTL, localCeilTR, localCeilBR, WALL);
		} else {
			if (angleChange<0.0f) // Add left wall
				addSection(localFloorTR, localFloorBR, localCeilBL, localCeilTL, WALL);
			else // Right wall
				addSection(localFloorBL, localFloorTL, localCeilTR, localCeilBR, WALL);
			//add back wall
			addSection(localFloorBR, localFloorBL, localCeilBR, localCeilBL, WALL);
		}
		if (segment.hasMirror) {
			std::vector<GLfloat> mirrorVertices;
			if (angleChange==0.0f){
				float mirrorX, mirrorZL, mirrorZR;
				if (rand()%2 == 0) {
					mirrorX =  localFloorTR.x+1.0f ; //assign at random which side its on
					mirrorZL = localFloorTR.z; mirrorZR = localFloorBR.z;
				} else {
					mirrorX = (rand()%2 == 0) ? localFloorTR.x+1.0f : localFloorTL.x-1.0f; //assign at random which side its on
					mirrorZL = localFloorBL.z; mirrorZR = localFloorTL.z;
				}
				mirrorVertices = {
					mirrorX, 100.0f, mirrorZL,
					mirrorX, 100.0f, mirrorZR,
					mirrorX, 450.0f, mirrorZR,
					mirrorX, 450.0f, mirrorZL
				};
			} else {
				mirrorVertices = {
					localFloorBR.x, 100.0f, localFloorBR.z,
					localFloorBL.x, 100.0f,  localFloorBR.z,
					localFloorBL.x, 450.0f,  localFloorBR.z,
					localFloorBR.x, 450.0f,  localFloorBR.z
				};
			}
			addMirror(mirrorVertices);
		}
	}

	void recycleSegments () {
		bool changed=false;
		float farthestZ = segments[0].position.z;
		for (const auto& segment: segments) {
			farthestZ = std::min(farthestZ, segment.position.z);
		}
		for (auto& segment : segments) {
			if (eye_center.z < segment.position.z - SEGMENT_LENGTH / 2.0f) {
				// Move it to the front of the corridor
				farthestZ -=SEGMENT_LENGTH;
				float movementZ =farthestZ- segment.position.z ;
				segment.position.z = farthestZ;

				for (size_t i = 0; i < segment.vertexCount; ++i){
					size_t vertexIndex = segment.firstVertex + i;
					vertex_buffer_data[vertexIndex * 3 + 2] += movementZ;
				}

				// Move the wall collision lines
				for (size_t i = 0; i < segment.colliderCount; ++i){
					size_t colliderIndex = segment.firstCollider + i;
					wallColliders[colliderIndex].a.y += movementZ;
					wallColliders[colliderIndex].b.y += movementZ;
				}
				changed=true;
				//TODO REMOVE DEBUG
				std::cout << "RECYCLED SEGMENT TO Z = "
					  << farthestZ << std::endl;
				//END DEBUG
			}
		}
		pathState.pos.z = farthestZ-SEGMENT_LENGTH;
		if (changed) {
			std::cout << "New corridor endpoint: "
					  << pathState.pos.z << std::endl;
		}
	}
	std::vector<Triangle> getRayTracePlanes() const {
        std::vector<Triangle> triangles;
        for (int i = 0; i < vertex_buffer_data.size() / 12; i++) {
            int posOffset = i * 12; // 4 vertices * 3 coords (x,y,z)
        	int uvOffset  = i * 8;  // 4 vertices * 2 coords (u, v)
            Vec p1(vertex_buffer_data[posOffset],vertex_buffer_data[posOffset+1],vertex_buffer_data[posOffset+2]);
            Vec p2(vertex_buffer_data[posOffset+3],vertex_buffer_data[posOffset+4],vertex_buffer_data[posOffset+5]);
            Vec p3(vertex_buffer_data[posOffset+6],vertex_buffer_data[posOffset+7],vertex_buffer_data[posOffset+8]);
            Vec p4(vertex_buffer_data[posOffset+9],vertex_buffer_data[posOffset+10],vertex_buffer_data[posOffset+11]);

        	Vec uv1(uv_buffer_data[uvOffset], uv_buffer_data[uvOffset + 1], 0.0);
        	Vec uv2(uv_buffer_data[uvOffset + 2],uv_buffer_data[uvOffset + 3], 0.0);
        	Vec uv3(uv_buffer_data[uvOffset + 4],uv_buffer_data[uvOffset + 5], 0.0);
        	Vec uv4(uv_buffer_data[uvOffset + 6],uv_buffer_data[uvOffset + 7], 0.0);

        	Material material = wallMaterial; // Default to Wall
        	if (fabs(p1.y - FLOOR_Y) < 1.0 && abs(p3.y - FLOOR_Y) < 1.0 && abs(p4.y - FLOOR_Y) < 1.0 && fabs(p2.y - FLOOR_Y) < 1.0) {
        		material = floorMaterial; // Floor texture
        	} else if (fabs(p1.y - CEILING_Y) < 1.0 && fabs(p3.y - CEILING_Y) < 1.0 && fabs(p4.y - CEILING_Y) < 1.0 && fabs(p2.y - CEILING_Y) < 1.0) {
        		material = ceilingMaterial; // Ceiling texture
        	}
        	triangles.push_back(Triangle(p1, p2, p3, uv1, uv2, uv3, material));
        	triangles.push_back(Triangle(p1, p3, p4, uv1, uv3, uv4, material));
        }
		for (int i = 0; i < mirror_vertex_buffer_data.size() / 12; i++) {
			int offset = i * 12; // 4 vertices * 3 coordinates
			int uvOffset  = i * 8;
			Vec p1(mirror_vertex_buffer_data[offset], mirror_vertex_buffer_data[offset+1], mirror_vertex_buffer_data[offset+2]);
			Vec p2(mirror_vertex_buffer_data[offset+3], mirror_vertex_buffer_data[offset+4], mirror_vertex_buffer_data[offset+5]);
			Vec p3(mirror_vertex_buffer_data[offset+6], mirror_vertex_buffer_data[offset+7], mirror_vertex_buffer_data[offset+8]);
			Vec p4(mirror_vertex_buffer_data[offset+9], mirror_vertex_buffer_data[offset+10], mirror_vertex_buffer_data[offset+11]);

			Vec uv1(mirror_uv_buffer_data[uvOffset],     mirror_uv_buffer_data[uvOffset + 1], 0.0);
			Vec uv2(mirror_uv_buffer_data[uvOffset + 2], mirror_uv_buffer_data[uvOffset + 3], 0.0);
			Vec uv3(mirror_uv_buffer_data[uvOffset + 4], mirror_uv_buffer_data[uvOffset + 5], 0.0);
			Vec uv4(mirror_uv_buffer_data[uvOffset + 6], mirror_uv_buffer_data[uvOffset + 7], 0.0);

			triangles.push_back(Triangle(p1, p2, p3, mirrorMaterial));
			triangles.push_back(Triangle(p1, p3, p4, mirrorMaterial));
		}
        return triangles;
    }

	void initialise(RayTracedMirror& mirror) {
		glGenVertexArrays(1, &vertexArrayID);
		glBindVertexArray(vertexArrayID);

		glGenBuffers(1, &vertexBufferID);
		glGenBuffers(1, &uvBufferID);
		glGenBuffers(1, &colorBufferID);
		glGenBuffers(1, &normalBufferID);
		glGenBuffers(1, &indexBufferID);
		glGenBuffers(1, &mirrorVertexBufferID);
		glGenBuffers(1, &mirrorUvBufferID);
		glGenBuffers(1, &mirrorIndexBufferID);

		createInitialSegments(mirror);
	//	generateEndlessPath(5, mirror);

		// Set up mirror data and BVH
		mirror.setMirrors(mirrors);
		mirror.setTriangles(getRayTracePlanes());
		uploadBuffersToGPU();

		// Create and compile our GLSL program from the shaders
		programID = LoadShadersFromFile("../final_project/box.vert", "../final_project/box.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load shaders." << std::endl;
		}
		// load textures
		wallTextureID = LoadTextureTileBox("../final_project/wall.png", mirror);
		floorTextureID = LoadTextureTileBox("../final_project/floor.png", mirror);
		ceilingTextureID = LoadTextureTileBox("../final_project/ceiling.png", mirror);

		// Get a handle for our "MVP" uniform
		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		modelMatrixID = glGetUniformLocation(programID, "Model");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");
		lightPositionID = glGetUniformLocation(programID, "lightPosition");
		lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
		spotlightDirID = glGetUniformLocation(programID, "spotlightDir");
		lightSpaceMatrixID = glGetUniformLocation(programID, "lightSpaceMatrix");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");
		timeLocationID = glGetUniformLocation(programID, "u_time");
		isMirrorID = glGetUniformLocation(programID, "isMirror");
	}

	void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time, glm::vec3 spotlightDir) {
		glUseProgram(programID);

		glBindVertexArray(vertexArrayID);
		glEnableVertexAttribArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(1);
		glBindBuffer(GL_ARRAY_BUFFER, colorBufferID);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(2);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, 0);

		glEnableVertexAttribArray(3);
		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, 0, 0);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);

		// Set model-view-projection matrix
		glm::mat4 mvp = cameraMatrix*modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);
		// Set light data
		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);
		glUniform3fv(spotlightDirID, 1, &spotlightDir[0]);
		glUniformMatrix4fv(lightSpaceMatrixID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, shadowMapTexture);
		glUniform1i(shadowMapID, 1);
		glUniform1f(timeLocationID, time);
		glUniform1i(isMirrorID, 0);

		// Draw the floor
		glActiveTexture(GL_TEXTURE0);
		glUniform1i(textureSamplerID, 0);
		glBindTexture(GL_TEXTURE_2D, floorTextureID);
		glDrawElements(GL_TRIANGLES, floor_indices.size(), GL_UNSIGNED_INT, (void*)0);

		// Draw all ceilings
		glBindTexture(GL_TEXTURE_2D, ceilingTextureID);
		glDrawElements(GL_TRIANGLES, ceiling_indices.size(), GL_UNSIGNED_INT, (void*)(floor_indices.size() * sizeof(GLuint)));

		// Draw all walls
		glBindTexture(GL_TEXTURE_2D, wallTextureID);
		glDrawElements(GL_TRIANGLES, wall_indices.size(), GL_UNSIGNED_INT, (void*)((floor_indices.size() + ceiling_indices.size()) * sizeof(GLuint)));

		//Draw the mirrors
		glUniform1i(isMirrorID, 1);
		glActiveTexture(GL_TEXTURE0);
		glUniform1i(textureSamplerID, 0);
		glDisable(GL_CULL_FACE);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorUvBufferID);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, 0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mirrorIndexBufferID);
		// Loop through each generated mirror and draw its specific triangles with its unique texture
		for (size_t i = 0; i < mirrors.size(); ++i) {
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, mirrors[i].textureID);
			glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, (void*)(i * 6 * sizeof(GLuint)));
		}
		glEnable(GL_CULL_FACE);

		glDisableVertexAttribArray(0);
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(2);
		glBindVertexArray(0);
	}

	void cleanup() {
		glDeleteBuffers(1, &vertexBufferID);
		glDeleteBuffers(1, &uvBufferID);
		glDeleteBuffers(1, &colorBufferID);
		glDeleteBuffers(1, &indexBufferID);
		glDeleteBuffers(1, &normalBufferID);
		glDeleteBuffers(1, &mirrorIndexBufferID);
		glDeleteBuffers(1, &mirrorUvBufferID);
		glDeleteBuffers(1, &mirrorVertexBufferID);
		glDeleteVertexArrays(1, &vertexArrayID);
		glDeleteProgram(programID);
	}
};

struct ShadowMap {
	GLuint fbo;
	GLuint texture;

	GLuint shadowModelID;
	GLuint isAnimatedID;
	GLuint shadowProgramID;
	GLuint shadowLightSpaceID;
	GLuint shadowJointMatrixID;

	int width;
	int height;

	ShadowMap(int width, int height) : width(width), height(height) {
		glGenFramebuffers(1, &fbo);
		glGenTextures(1, &texture);

		glBindTexture(GL_TEXTURE_2D, texture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texture, 0);

		glDrawBuffer(GL_NONE);
		glReadBuffer(GL_NONE);

		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			std::cerr << "Shadow map framebuffer incomplete" << std::endl;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		shadowProgramID = LoadShadersFromFile(
			"../final_project/shadow.vert",
			"../final_project/shadow.frag"
		);

		shadowModelID = glGetUniformLocation(shadowProgramID, "Model");
		isAnimatedID = glGetUniformLocation(shadowProgramID, "isAnimated");
		shadowLightSpaceID = glGetUniformLocation(shadowProgramID, "lightSpaceMatrix");
		shadowJointMatrixID = glGetUniformLocation(shadowProgramID, "jointMatrix");
	}

	void initialize() {
		glViewport(0, 0, width, height);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glClear( GL_DEPTH_BUFFER_BIT);
		glUseProgram(shadowProgramID);
	}

	void renderShadow(GLuint vao, GLuint vertexBuffer, GLuint indexBuffer, GLuint indexCount,const glm::mat4& modelMatrix, const glm::mat4& lightSpaceMatrix) {
		glUseProgram(shadowProgramID);
		glUniformMatrix4fv(shadowLightSpaceID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
		glUniformMatrix4fv(shadowModelID, 1, GL_FALSE, &modelMatrix[0][0]);
		glUniform1i(isAnimatedID, false);

		glBindVertexArray(vao);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);

		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void*)0);
		glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, (void*)0);

		glDisableVertexAttribArray(0);
		glBindVertexArray(0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
	}
	void renderModelShadow( const glm::mat4& modelMatrix, const Model& model, const glm::mat4& lightSpaceMatrix) {
		glUseProgram(shadowProgramID);
		glUniformMatrix4fv(shadowLightSpaceID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
		glUniformMatrix4fv(shadowModelID, 1, GL_FALSE, glm::value_ptr(modelMatrix));
		glUniform1i(isAnimatedID, !model.skinObjects.empty());

		glm::mat4 identity{1.0f};
		if (!model.skinObjects.empty() && !model.skinObjects[0].jointMatrices.empty()) {
			const auto& joints = model.skinObjects[0].jointMatrices;
			int numJoints = std::min((int)joints.size(), 200);
			glUniformMatrix4fv(shadowJointMatrixID, numJoints, GL_FALSE, glm::value_ptr(joints[0]));
		}else glUniformMatrix4fv(shadowJointMatrixID, 1, GL_FALSE, glm::value_ptr(identity));
		const tinygltf::Model &gltfModel = model.model;
		const tinygltf::Scene& scene = gltfModel.scenes[gltfModel.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			drawModelShadowNodes(model, gltfModel, gltfModel.nodes[scene.nodes[i]]);
		}
	}
	void drawModelShadowNodes(const Model& model,
					const tinygltf::Model &gltfModel, const tinygltf::Node &node) {
		if ((node.mesh >= 0) && (node.mesh < gltfModel.meshes.size())) {
			drawModelShadowMesh(model, gltfModel, gltfModel.meshes[node.mesh]);
		}
		for (size_t i = 0; i < node.children.size(); i++) {
			drawModelShadowNodes(model, gltfModel, gltfModel.nodes[node.children[i]]);
		}
	}
	void drawModelShadowMesh(const Model &model, const tinygltf::Model &gltfModel, const tinygltf::Mesh &mesh) {
		for (size_t i = 0; i < mesh.primitives.size(); ++i) {
			GLuint vao = model.primitiveObjects[i].vao;
			std::map<int, GLuint> vbos = model.primitiveObjects[i].vbos;

			glBindVertexArray(vao);

			tinygltf::Primitive primitive = mesh.primitives[i];
			tinygltf::Accessor indexAccessor = gltfModel.accessors[primitive.indices];
			tinygltf::Accessor posAccessor = gltfModel.accessors[primitive.attributes.at("POSITION")];

			glEnableVertexAttribArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, vbos.at(posAccessor.bufferView));
			glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, (void*)0);

			if (primitive.attributes.find("JOINTS_0") != primitive.attributes.end()) {
				glEnableVertexAttribArray(3);
				tinygltf::Accessor jointAccessor = gltfModel.accessors[primitive.attributes.at("JOINTS_0")];
				glBindBuffer(GL_ARRAY_BUFFER, vbos.at(jointAccessor.bufferView));
				glVertexAttribIPointer(3, 4, jointAccessor.componentType, 0, BUFFER_OFFSET(jointAccessor.byteOffset));
			}

			// Enable WEIGHTS_0 (location = 4)
			if (primitive.attributes.find("WEIGHTS_0") != primitive.attributes.end()) {
				glEnableVertexAttribArray(4);
				tinygltf::Accessor weightAccessor = gltfModel.accessors[primitive.attributes.at("WEIGHTS_0")];
				glBindBuffer(GL_ARRAY_BUFFER, vbos.at(weightAccessor.bufferView));
				glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, 0, BUFFER_OFFSET(weightAccessor.byteOffset));
			}

			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vbos.at(indexAccessor.bufferView));

			glDrawElements(primitive.mode, indexAccessor.count,
						indexAccessor.componentType,
						BUFFER_OFFSET(indexAccessor.byteOffset));

			glBindVertexArray(0);
		}
	}
	void cleanup() {
		glDeleteFramebuffers(1, &fbo);
		glDeleteTextures(1, &texture);
		glDeleteProgram(shadowProgramID);
	}
};

// Camera & collision
void updateCameraPos() {
	float azimuth = glm::radians(viewAzimuth);
	float polar = glm::radians(viewPolar);
	glm::vec3 direction;
	direction.x = -cos(polar) * cos(azimuth);
	direction.y = -sin(polar);
	direction.z = -cos(polar) * sin(azimuth);

	lookat = eye_center + direction * viewDistance;
}
glm::vec2 closestPointOnSegment(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
	glm::vec2 ab = b - a;
	float lengthSquared = glm::dot(ab, ab);
	if (lengthSquared < 0.0001f) return a;

	float t = glm::dot(p - a, ab) / lengthSquared;
	t = glm::clamp(t, 0.0f, 1.0f);

	return a + t * ab;
}
glm::vec3 resolveCameraCollision(glm::vec3 position, const Corridor& corridor) {
	const float playerRadius = 30.0f;
	glm::vec2 pos(position.x, position.z);

	for (int pass = 0; pass < 3; pass++) {
		for (const auto& wall : corridor.wallColliders) {
			glm::vec2 closest = closestPointOnSegment(pos, wall.a, wall.b);
			glm::vec2 difference = pos - closest;
			float distance = glm::length(difference);

			if (distance < playerRadius) {
				glm::vec2 normal;
				if (distance > 0.0001f) {
					normal = difference / distance;
				} else {
					glm::vec2 wallDirection = glm::normalize(wall.b - wall.a);
					normal = glm::vec2(-wallDirection.y,wallDirection.x);
				}
				pos += normal * (playerRadius - distance);
			}
		}
	}
	position.x = pos.x; position.z = pos.y;
	return position;
}
struct ModelCollider {
	glm::vec2 center;  // X and Z position
	float radius;
};

std::vector<ModelCollider> modelColliders;
bool collidesWithModels(const glm::vec3& playerPosition, float playerRadius = 25.0f){
	glm::vec2 playerXZ(playerPosition.x, playerPosition.z);
	for (const ModelCollider& collider : modelColliders){
		float distance = glm::distance(playerXZ, collider.center);
		if (distance < playerRadius + collider.radius) return true;
	}
	return false;
}

int main(void)
{
	// Initialise GLFW
	if (!glfwInit())
	{
		std::cerr << "Failed to initialize GLFW." << std::endl;
		return -1;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // For MacOS
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	// Open a window and create its OpenGL context
	window = glfwCreateWindow(windowWidth, windowHeight, "Lab 3 My scene", NULL, NULL);
	if (window == NULL)
	{
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);

	// Ensure we can capture the escape key being pressed below
	glfwSetInputMode(window, GLFW_STICKY_KEYS, GL_TRUE);
	glfwSetKeyCallback(window, key_callback);

	glfwSetCursorPosCallback(window, cursor_callback);

	// Load OpenGL functions, gladLoadGL returns the loaded version, 0 on error.
	int version = gladLoadGL(glfwGetProcAddress);
	if (version == 0)
	{
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	// Prepare shadow map size for shadow mapping. Usually this is the size of the window itself, but on some platforms like Mac this can be 2x the size of the window. Use glfwGetFramebufferSize to get the shadow map size properly.
	glfwGetFramebufferSize(window, &shadowMapWidth, &shadowMapHeight);

	// Background
	glClearColor(0.2f, 0.2f, 0.25f, 0.0f);

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);

	// Initialise 3D models
	RayTracedMirror mirror;
	mirror.addSphere(Sphere(10,Vec(lightPosition.x, lightPosition.y, lightPosition.z),Vec(),Vec(),DIFF));
	Corridor corridors;
	corridors.initialise(mirror);
	activeCorridor = &corridors;

	// GLTF Models
	Model flashlight;
	flashlight.initialize("flashlight");
	Model monster;
	monster.initialize("monster");

	mirror.initialise();
	mirror.buildBVH();
	corridors.mirrors = mirror.mirrors;

	ShadowMap shadowMap(shadowMapWidth, shadowMapHeight);

	// Camera setup
    glm::mat4 viewMatrix, projectionMatrix;
	projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / windowHeight, zNear, zFar);

	// Set eye location
    updateCameraPos();

	bool monsterActive = true;
	float monsterAnimTimer = 0.0f;
	const float monsterMaxAnimDuration = 30.0f; // monster model's animation length
	float triggerDistance = 200.0f;          // Distance at which the alien triggers

	// Time and frame rate tracking
	static double lastTime = glfwGetTime();
	float time = 0.0f;			// Animation time
	float fTime = 0.0f;			// Time for measuring fps
	unsigned long frames = 0;

	// Main loop
	do
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// Update states for animation
		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;

		//light view
		glm::mat4 lightProjection = glm::perspective(glm::radians(depthFoV), (float)shadowMapWidth / shadowMapHeight, depthNear, depthFar);
		float azimuthRad = glm::radians(viewAzimuth);
		glm::vec3 lightDir(-cos(azimuthRad), 0.0f, -sin(azimuthRad));
		glm::mat4 lightView = glm::lookAt(lightPosition, lightPosition +lightDir, lightUp);
		glm::mat4 lightSpaceMatrix = lightProjection * lightView;

		if (corridors.needMoreCorridor()) {
			//TODO REMOVE  DEBUG
			std::cout << "RECYCLING CORRIDOR SEGMENT!" << std::endl;

			corridors.recycleSegments();
			// Upload the repositioned vertices
			corridors.uploadBuffersToGPU();

			// Update ray-tracing geometry to match the new positions
			mirror.setMirrors(corridors.mirrors);
			mirror.setTriangles(corridors.getRayTracePlanes());
			updateMirror = true;
		}

		glm::mat4 corridorModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 0.0f));

		glm::mat4 flashLightModelMatrix = glm::translate(glm::mat4(1.0f), lightPosition - lightDir * 10.0f);
		flashLightModelMatrix = glm::rotate(flashLightModelMatrix, glm::radians(-90.0f-viewAzimuth), glm::vec3(0.0f, 1.0f, 0.0f));
		flashLightModelMatrix = scale(flashLightModelMatrix, glm::vec3(4,4,4));

		float monsterScale = 45.0f;
		float monsterPosY = monster.getModelMinY();
		monsterPosY=- monsterPosY * monsterScale;
		glm::mat4 monsterModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, monsterPosY, -300.0f));
		monsterModelMatrix = glm::rotate(monsterModelMatrix, glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		monsterModelMatrix = scale(monsterModelMatrix, glm::vec3(monsterScale, monsterScale, monsterScale));

		modelColliders.clear();
		float distToMonster = glm::distance(eye_center, glm::vec3(0.0f, monsterPosY, -300.0f));

		if (monsterActive) {
			modelColliders.push_back({glm::vec2(0.0f, -300.0f), 100.0f});
		}
	/*	if (monsterActive && distToMonster < triggerDistance) {
			monsterAnimTimer += deltaTime;
			if (monsterAnimTimer >= monsterMaxAnimDuration) {
				monsterActive = false; // Stop updating and rendering the alien
			}
		}*/

		shadowMap.initialize();
		shadowMap.renderShadow(corridors.vertexArrayID, corridors.vertexBufferID, corridors.indexBufferID, corridors.combined_indices.size(), corridorModelMatrix, lightSpaceMatrix);
		shadowMap.renderModelShadow(monsterModelMatrix, monster,lightSpaceMatrix);
		shadowMap.renderModelShadow(flashLightModelMatrix, flashlight, lightSpaceMatrix);

		// camera view
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		//glViewport(0, 0, windowWidth, windowHeight);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// Rendering
		viewMatrix = glm::lookAt(eye_center, lookat, up);

		glm::mat4 vp = projectionMatrix * viewMatrix;
		float currTime= (float)glfwGetTime();
		corridors.render(vp, corridorModelMatrix, lightSpaceMatrix, shadowMap.texture, currTime, lightDir);
		flashlight.render(vp, flashLightModelMatrix, lightSpaceMatrix, shadowMap.texture, time, lightPosition, lightIntensity,lightDir);

		if (monsterActive){
			if (playAnimation) {
				time += deltaTime * playbackSpeed;
				monster.update(deltaTime * playbackSpeed);
			}
			monster.render(vp, monsterModelMatrix, lightSpaceMatrix, shadowMap.texture, time,lightPosition, lightIntensity,lightDir);
		}
		if (updateMirror) {
			mirror.modelTriangles.clear();
			if (monsterActive)
				monster.buildRayTracingGeometry(monsterModelMatrix,mirror.modelTriangles);
			flashlight.buildRayTracingGeometry(flashLightModelMatrix, mirror.modelTriangles);
			mirror.buildBVH();
			mirror.updateLight();
			mirror.updateReflection(eye_center);
			updateMirror=false;
		}
		if (saveDepth) {
			std::string filename = "depth_camera.png";
			saveDepthTexture(shadowMap.fbo, filename);
			std::cout << "Depth texture saved to " << filename << std::endl;
			saveDepth = false;
		}

		// FPS tracking
		// Count number of frames over a few seconds and take average
		frames++;
		fTime += deltaTime;
		if (fTime > 2.0f) {
			float fps = frames / fTime;
			frames = 0;
			fTime = 0;

			std::stringstream stream;
			stream << std::fixed << std::setprecision(2) << "Lab 2 | Frames per second (FPS): " << fps;
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		// Swap buffers
		glfwSwapBuffers(window);
		glfwPollEvents();

	} // Check if the ESC key was pressed or the window was closed
	while (!glfwWindowShouldClose(window));

	// Clean up
	shadowMap.cleanup();
	mirror.cleanup();
	flashlight.cleanup();
	monster.cleanup();
	corridors.cleanup();

	// Close OpenGL window and terminate GLFW
	glfwTerminate();

	return 0;
}

void moveCamera(glm::vec3 movement) {
	glm::vec3 proposedPosition = eye_center + movement;
	glm::vec3 correctedPosition = resolveCameraCollision(proposedPosition, *activeCorridor);
	glm::vec3 actualMovement = correctedPosition - eye_center;
	if (!collidesWithModels(correctedPosition)) {
		eye_center = correctedPosition;
		lookat += actualMovement;
		lightPosition += actualMovement;
	}
}
static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode)
{
	const float lightSpeed = 20.0f;

	if (key == GLFW_KEY_R && action == GLFW_PRESS)
	{
		eye_center = glm::vec3(0.0f, 200.0f, 550.0f);
		lightPosition = glm::vec3(0.0f, 298.0f, 0.0f);

	}

	if (key == GLFW_KEY_UP &&
	(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewPolar = glm::clamp(viewPolar - 2.0f, -80.0f, 80.0f);

	if (key == GLFW_KEY_DOWN &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewPolar = glm::clamp(viewPolar + 2.0f, -80.0f, 80.0f);

	if (key == GLFW_KEY_LEFT &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewAzimuth -= 2.0f;

	if (key == GLFW_KEY_RIGHT &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewAzimuth += 2.0f;

	if (key== GLFW_KEY_U  && action == GLFW_PRESS) {
		updateMirror = !updateMirror;
	}
	updateCameraPos();

	float azimuthRad = glm::radians(viewAzimuth);
	float lightOffsetDistance = 50.0f; // Distance of the light/flashlight in front of the player
	lightPosition.x = lookat.x - lightOffsetDistance * cos(azimuthRad);
	lightPosition.z = lookat.z - lightOffsetDistance * sin(azimuthRad);
	lightPosition.y = lookat.y + 10.0f;
//	lightPosition = lookat + glm::vec3(0.0f, 10.0f, 0.0f);
	// Calculate forward and right vectors based on current view
	glm::vec3 forward = glm::normalize(lookat - eye_center);
	forward.y = 0.0f;
	forward = glm::normalize(forward);
	glm::vec3 right = glm::normalize(glm::cross(forward, up));
	lightPosition = lookat + forward * 20.0f + glm::vec3(0.0f, 10.0f, 0.0f);
	if (key == GLFW_KEY_W && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		/*eye_center += forward * lightSpeed;
		lookat += forward * lightSpeed;
		lightPosition += forward * lightSpeed;*/
		moveCamera(forward * lightSpeed);
	}

	if (key == GLFW_KEY_S && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		/*eye_center -= forward * lightSpeed;
		lookat -= forward * lightSpeed;
		lightPosition -= forward * lightSpeed;*/
		moveCamera(-forward * lightSpeed);
	}

	if (key == GLFW_KEY_A && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		/*eye_center -= right * lightSpeed;
		lookat -= right * lightSpeed;
		lightPosition -= right * lightSpeed;
		*/
		moveCamera(-right * lightSpeed);
	}

	if (key == GLFW_KEY_D && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		/*eye_center += right * lightSpeed;
		lookat += right * lightSpeed;
		lightPosition += right * lightSpeed;*/
		moveCamera(right * lightSpeed);
	}
/*
	eye_center.x = glm::clamp(eye_center.x, -260.0f, 260.0f);
	eye_center.y = glm::clamp(eye_center.y, 10.0f, 500.0f);   // Keep above floor, below ceiling
	eye_center.z = glm::clamp(eye_center.z, -260.0f, 260.0f);
*/
	if (key == GLFW_KEY_SPACE && (action == GLFW_REPEAT || action == GLFW_PRESS)){
		saveDepth = true;
	}


	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
		glfwSetWindowShouldClose(window, GL_TRUE);
}

static void cursor_callback(GLFWwindow *window, double xpos, double ypos) {
	if (xpos < 0 || xpos >= windowWidth || ypos < 0 || ypos > windowHeight)
		return;

	// Normalize to [0, 1]
	float x = xpos / windowWidth;
	float y = ypos / windowHeight;

	// To [-1, 1] and flip y up
	x = x * 2.0f - 1.0f;
	y = 1.0f - y * 2.0f;

	const float scale = 250.0f;
	lightPosition.x = x * scale;
	lightPosition.y = y * scale + 298.0f;

	//std::cout << lightPosition.x << " " << lightPosition.y << " " << lightPosition.z << std::endl;
}