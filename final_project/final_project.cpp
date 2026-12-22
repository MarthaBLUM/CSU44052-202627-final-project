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

#include <optional>
#include <vector>
#include <set>
#include <iostream>
#include <iomanip>
#define _USE_MATH_DEFINES
#include <math.h>
#include <random>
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
static glm::vec3 lookat(0.0f, 300.0f, 1.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 1.0f;
static float zFar = 10000.0f;

// Lighting control
const glm::vec3 wave500(0.0f, 255.0f, 146.0f);
const glm::vec3 wave600(255.0f, 190.0f, 0.0f);
const glm::vec3 wave700(205.0f, 0.0f, 0.0f);
glm::vec3 lightIntensity = 25.0f * (8.0f * wave500 + 15.6f * wave600 + 18.4f * wave700);
glm::vec3 lightPosition(50.0f, 210.0f, 0.0f);

// Animation
static float playbackSpeed = 1.0f;

// Shadow mapping
static glm::vec3 lightUp(0, 1, 0);
static int shadowMapWidth = 0;
static int shadowMapHeight = 0;

static float depthFoV = 100.f;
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
float normaliseAngle(float angle) {
	float a = std::fmod(angle, 360.0f);
	if (a < 0.0f) a += 360.0f;
	return a;
}

struct GridCell {
	int x;
	int z;
	bool operator==(const GridCell& other) const { return x == other.x && z == other.z;}
	bool operator<(const GridCell& other) const {
		if (x != other.x) return x < other.x;
		return z < other.z;
	}
};

GridCell worldToGrid(const glm::vec3& pos, float cellSize ) {
	return {
		static_cast<int>(std::llround(pos.x / cellSize)),
		static_cast<int>(std::llround(pos.z / cellSize))
	};
}

int countOpenNeighbors(const GridCell& cell, const std::set<GridCell>& occupied) {
	static constexpr GridCell dirs[4] = {
		{ 1,  0},
		{-1,  0},
		{ 0,  1},
		{ 0, -1}
	};

	int openCount = 0;
	for (const auto& d : dirs) {
		GridCell n{cell.x + d.x, cell.z + d.z};
		if (occupied.find(n) == occupied.end()) {
			++openCount;
		}
	}
	return openCount;
}

static const float FLOOR_Y= 0.0f;
static const float CEILING_Y=500.0f;
static const int MAX_SPIONS = 4;

struct Corridor {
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

	const float NO_SPIONY = -500.0f;

	struct CorridorSegment {
		glm::vec3 position;
		float angleDegrees;
		float angleChange;
		int mirrorIdx=-1;
		glm::vec3 spionPos; // y= NO_SPION_Y when there's no SPION model in this segment
	};

	Material wallMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 0 };
	Material floorMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 1 };
	Material ceilingMaterial{ DIFF, Vec(0,0,0), Vec(1, 1, 1), 2 };
	Material mirrorMaterial{ SPEC, Vec(0,0,0), Vec(1, 1, 1), -1 };

	struct WallCollider {
		glm::vec2 a; // X,Z
		glm::vec2 b; // X,Z
	};

	std::set<GridCell> cells;
	std::vector<WallCollider> wallColliders;
	std::vector<CorridorSegment> segments;
	static constexpr int SEGMENT_COUNT = 14;
	static constexpr float SEGMENT_LENGTH= 500.0f;
	static constexpr float WORLD_ORIGIN_LENGTH=10000.0f;
	static constexpr float FLOORCEIL_UV_SCALE= WORLD_ORIGIN_LENGTH*2/500.0f;

	glm::vec3 getForward(double angleDegrees) {
		double rad = glm::radians(angleDegrees);
		return {sin(rad), 0.0f, -cos(rad)};
	}

	void worldSegments() {
		CorridorSegment tmp{};
		glm::vec3 localFloorBL; glm::vec3 localFloorBR;glm::vec3 localFloorTR;glm::vec3 localFloorTL;
		glm::vec3 localCeilBL; glm::vec3 localCeilBR; glm::vec3 localCeilTR; glm::vec3 localCeilTL;
		computeSegmentVertices(tmp,localFloorBL, localFloorBR,localFloorTR,localFloorTL,
		localCeilBL, localCeilBR, localCeilTR, localCeilTL, WORLD_ORIGIN_LENGTH);
		//Floor
		addSection(localFloorBL, localFloorBR, localFloorTR, localFloorTL, FLOOR);
		//Ceiling
		addSection(localCeilBL, localCeilBR, localCeilTR, localCeilTL, CEILING);
		// Left wall
		addSection(localFloorTR, localFloorBR, localCeilBL, localCeilTL, WALL);
		// Right wall
		addSection(localFloorBL, localFloorTL, localCeilTR, localCeilBR, WALL);
		// Back wall
		addSection(localFloorTL, localFloorTR, localCeilTL, localCeilTR, WALL);
		// Front wall
		addSection(localFloorBR, localFloorBL, localCeilBR, localCeilBL, WALL);
	}

	std::vector<glm::vec3> createInitialSegments(RayTracedMirror& mirror){
		segments.clear();
		wallColliders.clear();
		cells.clear();
		std::vector<glm::vec3> res{};
		worldSegments();
		float angleChange =0.0f;
		for (int i = 0; i < SEGMENT_COUNT; ++i){
			CorridorSegment prev = {};
			if (i>0) prev = segments.back();
			CorridorSegment segment{};
			segment.position = prev.position;
			segment.angleDegrees=prev.angleDegrees;

			if (i==0) cells.insert(worldToGrid(segment.position, SEGMENT_LENGTH));
			else {
				glm::vec3 nextPos;
				if (chooseNextStep(prev.position, prev.angleDegrees, 1.0f,nextPos, angleChange, cells)) {
					segment.position=nextPos;
					segment.angleChange=angleChange;
					segment.angleDegrees=normaliseAngle(prev.angleDegrees+angleChange);
				}
			}
			std::cout <<"segment "<<i<<" postion: "<<segment.position.x <<", "<<segment.position.z<<std::endl;
			addCorridorSegment(segment,i);
			segments.push_back(segment);
			segment.spionPos.y= NO_SPIONY;
			if (rand()%4 == 0) {
				segment.spionPos = chooseSpionPos(segment.position);
				res.push_back(segment.spionPos);
			}
		}
		mirror.setMirrors(mirrors);
		mirror.setTriangles(getRayTracePlanes());
		return res;
	}

	void uploadBuffersToGPU() {
		glBindVertexArray(vertexArrayID);
		combined_indices.clear();
		combined_indices.insert(combined_indices.end(), floor_indices.begin(), floor_indices.end());
		combined_indices.insert(combined_indices.end(), ceiling_indices.begin(), ceiling_indices.end());
		combined_indices.insert(combined_indices.end(), wall_indices.begin(), wall_indices.end());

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
			std::cerr << "Buffer upload OpenGL error: "<< err << std::endl;
		}
	}

	static constexpr size_t FLOATS_PER_MIRROR = 4 * 3; // 12 floats per mirror quad

	void computeMirrorCorners(const CorridorSegment& segment, float mirrorSide,
							  glm::vec3& m0, glm::vec3& m1, glm::vec3& m2, glm::vec3& m3) const {
		float halfWidth = SEGMENT_LENGTH / 2.0f;
		glm::mat4 segmentModel = glm::translate(glm::mat4(1.0f), segment.position);
		segmentModel = glm::rotate(segmentModel, glm::radians(-segment.angleDegrees), glm::vec3(0.0f, 1.0f, 0.0f));

		auto t = [&](const glm::vec3& v) {
			return glm::vec3(segmentModel * glm::vec4(v, 1.0f));
		};

		float wallX = mirrorSide * (halfWidth -1.0f);
		float zStart = (-mirrorSide)*halfWidth ;
		float zEnd   = mirrorSide* halfWidth ;
		float yBot   =  100.0f;
		float yTop   =  450.0f;

		m0 = t(glm::vec3(wallX, yBot, zStart));
		m1 = t(glm::vec3(wallX, yBot, zEnd));
		m2 = t(glm::vec3(wallX, yTop, zEnd));
		m3 = t(glm::vec3(wallX, yTop, zStart));
	}

	void writeMirrorVertices(const CorridorSegment& segment, float mirrorSide, size_t mirrorIdx) {
		if (mirrorIdx >= mirrors.size()) return;
		glm::vec3 m0, m1, m2, m3;
		computeMirrorCorners(segment, mirrorSide, m0, m1, m2, m3);

		size_t floatOffset = mirrorIdx * FLOATS_PER_MIRROR;
		if (floatOffset + FLOATS_PER_MIRROR > mirror_vertex_buffer_data.size()) return;

		GLfloat data[12] = {
			m0.x, m0.y, m0.z,
			m1.x, m1.y, m1.z,
			m2.x, m2.y, m2.z,
			m3.x, m3.y, m3.z
		};
		std::copy(std::begin(data), std::end(data), mirror_vertex_buffer_data.begin() + floatOffset);
		Mirror& m = mirrors[mirrorIdx];
		m.setPoints(m0,m1,m2,m3);
	}

	void addMirror(std::vector<GLfloat> mirrorVertices, const float offset=0.0f) {
		unsigned int mirrorBaseIndex = mirror_vertex_buffer_data.size() / 3;
		mirror_vertex_buffer_data.insert(mirror_vertex_buffer_data.end(), mirrorVertices.begin(), mirrorVertices.end());

		std::vector<GLfloat> mirrorUVs = { 0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f };
		mirror_uv_buffer_data.insert(mirror_uv_buffer_data.end(), mirrorUVs.begin(), mirrorUVs.end());

		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 1);mirror_indices.push_back(mirrorBaseIndex + 2);
		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 2);mirror_indices.push_back(mirrorBaseIndex + 3);

		mirrors.emplace_back(
			Vec(mirrorVertices.at(0)+offset, mirrorVertices.at(1), mirrorVertices.at(2)+offset ),
			Vec(mirrorVertices.at(3)+offset, mirrorVertices.at(4), mirrorVertices.at(5)+offset ),
			Vec(mirrorVertices.at(6)+offset, mirrorVertices.at(7), mirrorVertices.at(8) +offset),
			Vec(mirrorVertices.at(9)+offset, mirrorVertices.at(10), mirrorVertices.at(11)+offset )
		);
	}

	enum SectionType {WALL, CEILING, FLOOR};

	void addSection(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, SectionType type) {
		unsigned int baseIndex = vertex_buffer_data.size() / 3;

		std::vector<GLfloat> quadVertices = {
			p0.x, p0.y, p0.z,
			p1.x, p1.y, p1.z,
			p2.x, p2.y, p2.z,
			p3.x, p3.y, p3.z
		};
		vertex_buffer_data.insert(vertex_buffer_data.end(), quadVertices.begin(), quadVertices.end());
		if (type == WALL ) {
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
			if (type==FLOOR || type==CEILING) {
				quadUV[i*2]*=FLOORCEIL_UV_SCALE; // resize texture so its not stretched/cut off}
				quadUV[i*2+1]*=FLOORCEIL_UV_SCALE;
			}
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

	static constexpr size_t FLOATS_PER_QUAD = 4 * 3;
	static constexpr size_t WALLS_PER_SEGMENT = 2;
	static constexpr size_t FLOATS_PER_SEGMENT = WALLS_PER_SEGMENT * FLOATS_PER_QUAD; // 48 floats
	static constexpr size_t INIT_FLOATS = 6 * FLOATS_PER_QUAD;

	void writeSegmentVertices( CorridorSegment segment, size_t offset, bool backward=false,float angleChange=0.0f) {
		bool addRightWall = segment.angleChange < 0.0f;
		//if (backward) segment.angleDegrees = segment.angleDegrees-angleChange ;
		glm::vec3 localFloorBL; glm::vec3 localFloorBR;glm::vec3 localFloorTR;glm::vec3 localFloorTL;
		glm::vec3 localCeilBL; glm::vec3 localCeilBR; glm::vec3 localCeilTR; glm::vec3 localCeilTL;
		computeSegmentVertices(segment,localFloorBL, localFloorBR,localFloorTR,localFloorTL,
		localCeilBL, localCeilBR, localCeilTR, localCeilTL);

		auto writeQuad = [&](size_t quadIdx, const glm::vec3& p0, const glm::vec3& p1,
			const glm::vec3& p2, const glm::vec3& p3) {
			size_t i = offset+quadIdx*FLOATS_PER_QUAD + INIT_FLOATS;
			std::cout <<"i: "<< i << "| angleChange: "<<segment.angleChange<< "| backward: "<<backward<<std::endl
			<< "| p0: "<<p0.x<<", "<<p0.z<<std::endl
			<< "| p1: "<<p1.x<<", "<<p1.z<<std::endl
			<< "| p2: "<<p2.x<<", "<<p2.z<<std::endl
			<< "| p3: "<<p3.x<<", "<<p3.z<<std::endl;
			GLfloat data[12] = {
				p0.x, p0.y, p0.z,
				p1.x, p1.y, p1.z,
				p2.x, p2.y, p2.z,
				p3.x, p3.y, p3.z
			};
			std::copy(std::begin(data), std::end(data), vertex_buffer_data.begin() + i);
		};

		if (segment.angleChange==0.0f) { // going straight
				std::cout<<"Writing RIGHT & LEFT WALL"<<std::endl;
			// Left wall
			writeQuad(0,localFloorTR, localFloorBR, localCeilBL, localCeilTL);
			// Right wall
			writeQuad(1,localFloorBL, localFloorTL, localCeilTR, localCeilBR);
		} else { //turning
			//if (backward) addRightWall =!addRightWall;
			if (addRightWall) {
				std::cout<<"Writing RIGHT WALL"<<std::endl;
				writeQuad(0,localFloorBL, localFloorTL, localCeilTR, localCeilBR);
			}else{
				std::cout<<"Writing LEFT WALL"<<std::endl;
				writeQuad(0,localFloorTR, localFloorBR, localCeilBL, localCeilTL);
			}//  end wall
		//	if (!backward)
				std::cout<<"Writing BACK WALL"<<std::endl;
				writeQuad(1,localFloorTL, localFloorTR, localCeilTL, localCeilTR);
	//		else
	//			writeQuad(1, localFloorBR, localFloorBL, localCeilBR, localCeilBL);
		}
		if (segment.mirrorIdx>=0){
			if (segment.angleChange==0.0f){
				addRightWall = rand()%2 == 0;
			}
			writeMirrorVertices(segment, addRightWall ? 1 : -1,segment.mirrorIdx);
		}
	}
	void computeSegmentVertices(const CorridorSegment& segment,
		glm::vec3& floorBL, glm::vec3& floorBR,glm::vec3& floorTR,glm::vec3& floorTL,
		glm::vec3& ceilBL, glm::vec3& ceilBR,glm::vec3& ceilTR,glm::vec3& ceilTL, const float length = SEGMENT_LENGTH) {
		float halfWidth = length / 2.0f;
		glm::mat4 segmentModel = glm::translate(glm::mat4(1.0f), segment.position);
		segmentModel = glm::rotate(segmentModel, glm::radians(-segment.angleDegrees), glm::vec3(0.0f, 1.0f, 0.0f));

		auto t = [&](const glm::vec3& v) {
			return glm::vec3(segmentModel * glm::vec4(v, 1.0f));
		};
		// Local bounding corners for a straight segment centered around origin along Z
		floorBL = t(glm::vec3(halfWidth, FLOOR_Y, -halfWidth));
		floorBR = t(glm::vec3( -halfWidth, FLOOR_Y, -halfWidth));
		floorTR = t(glm::vec3(-halfWidth, FLOOR_Y,  halfWidth));
		floorTL = t(glm::vec3( halfWidth, FLOOR_Y,  halfWidth));

		ceilBL = t(glm::vec3( -halfWidth, CEILING_Y, -halfWidth));
		ceilBR = t(glm::vec3(halfWidth, CEILING_Y, -halfWidth));
		ceilTR = t(glm::vec3(halfWidth, CEILING_Y,  halfWidth));
		ceilTL = t(glm::vec3( -halfWidth, CEILING_Y,  halfWidth));
	}
	void appendMirrorForSegment(const CorridorSegment& segment, const float mirrorSide) {
		glm::vec3 m0 ,m1,m2,m3;
		computeMirrorCorners(segment,mirrorSide,m0,m1,m2,m3);

		std::vector<GLfloat> mirrorVertices {
			m0.x, m0.y, m0.z,
			m1.x, m1.y, m1.z,
			m2.x, m2.y, m2.z,
			m3.x, m3.y, m3.z
		};
		addMirror(mirrorVertices);
	}
	void addCorridorSegment(CorridorSegment& segment, int ct=-1) {
		bool addRightWall = segment.angleChange <= 0.0f;
		glm::vec3 localFloorBL; glm::vec3 localFloorBR;glm::vec3 localFloorTR;glm::vec3 localFloorTL;
		glm::vec3 localCeilBL; glm::vec3 localCeilBR; glm::vec3 localCeilTR; glm::vec3 localCeilTL;
		computeSegmentVertices(segment,localFloorBL, localFloorBR,localFloorTR,localFloorTL,
		localCeilBL, localCeilBR, localCeilTR, localCeilTL);

		std::vector<GLuint> index_buffer_data {
			//room
			0, 1, 2, 0, 2, 3,
			4, 5, 6, 4, 6, 7,
			8, 9, 10, 8, 10, 11,
			12, 13, 14, 12, 14, 15,
		};

		if (segment.angleChange==0.0f) { // going straight
				std::cout<<"Writing RIGHT & LEFT WALL"<<std::endl;
			// Left wall
			addSection(localFloorTR, localFloorBR, localCeilBL, localCeilTL, WALL);
			// Right wall
			addSection(localFloorBL, localFloorTL, localCeilTR, localCeilBR, WALL);
		} else { //turning
			if (addRightWall) {
				std::cout<<"Writing RIGHT WALL"<<std::endl;
				addSection(localFloorBL, localFloorTL, localCeilTR, localCeilBR, WALL);
			}else {
				std::cout<<"Writing LEFT WALL"<<std::endl;
				addSection(localFloorTR, localFloorBR,localCeilBL, localCeilTL, WALL);
			}//  end wall
				std::cout<<"Writing END WALL"<<std::endl;
			addSection(localFloorTL, localFloorTR, localCeilTL, localCeilTR, WALL);

		}
		segment.mirrorIdx = (ct==0 || rand() % 10 < 3) ?  static_cast<int>(mirrors.size()): -1;
		if (segment.mirrorIdx>=0) {
			if (segment.angleChange==0.0f){
				addRightWall = rand()%2 == 0;
			}
			appendMirrorForSegment(segment, (addRightWall) ? 1 :-1);
		}
	}

	static constexpr size_t WORLD_WALL_COLLIDERS = 4;
	static constexpr size_t COLLIDERS_PER_SEGMENT = 2;

	void writeSegmentColliders(size_t segIdx) {
		size_t segFloatOffset = segIdx * FLOATS_PER_SEGMENT;
		size_t colOffset = WORLD_WALL_COLLIDERS + segIdx * COLLIDERS_PER_SEGMENT; // 4 World wall colliders

		for (size_t w = 0; w < 2; ++w) {
			size_t p0Float = segFloatOffset + w * FLOATS_PER_QUAD + INIT_FLOATS;
			wallColliders[colOffset + w] = {
				glm::vec2(vertex_buffer_data[p0Float], vertex_buffer_data[p0Float + 2]),
				glm::vec2(vertex_buffer_data[p0Float + 3], vertex_buffer_data[p0Float + 5])
			};
		}
	}

	bool isInside(const glm::vec3& center) {
		glm::vec3 mi =min(center +SEGMENT_LENGTH/2.0f, center -SEGMENT_LENGTH/2.0f);
		glm::vec3 ma = max(center+SEGMENT_LENGTH/2.0f, center-SEGMENT_LENGTH/2.0f) ;

		if (eye_center.z < ma.z && eye_center.z > mi.z &&
			eye_center.x < ma.x && eye_center.x > mi.x){
			return true;
		}
		return false;
	}
	bool chooseNextStep(const glm::vec3& basePos, float baseAngleDegrees, float stepSign,
			glm::vec3& outPos, float& outAngleChange, std::set<GridCell>& occupied) {
		float turnAngles[3] = {0.0f, 90.0f, -90.0f};
		std::shuffle(std::begin(turnAngles), std::end(turnAngles), rng);

		const float halfWorld = WORLD_ORIGIN_LENGTH * 0.5f;
		const float borderMargin = SEGMENT_LENGTH * 2.0f;
		const float safeLimit = halfWorld - borderMargin;
		const float warnLimit = safeLimit - SEGMENT_LENGTH * 2.0f;

		glm::vec3 nextPos = basePos + getForward(baseAngleDegrees) * (stepSign * SEGMENT_LENGTH);
		std::cout << "NextPos choose nextStep: "<<nextPos.x<<", "<<nextPos.z<<std::endl;
		if (stepSign==-1.0f ) nextPos = basePos-getForward(baseAngleDegrees)*SEGMENT_LENGTH;
		if (std::abs(nextPos.x) > safeLimit || std::abs(nextPos.z) > safeLimit) {
			std::cout<<"[OUT_OF_BOUNDS] NestPos exceeds safelimit: "<<nextPos.x<<", "<<nextPos.z<<std::endl;
			return false;
		}
	/*	GridCell nextCell = worldToGrid(nextPos, SEGMENT_LENGTH);
		if (occupied.find(nextCell) != occupied.end()) {
			std::cout<<"[CELL_OCCUPIED] NestPos already exists in grid: "<<nextPos.x<<", "<<nextPos.z<<std::endl;
			return false;
		}*/
		bool found = false;
		int bestScore = std::numeric_limits<int>::min();

		for (float turn : turnAngles) {
			float candidateAngle = normaliseAngle(baseAngleDegrees + stepSign * turn);
			glm::vec3 lookaheadPos = nextPos + getForward(candidateAngle) * (stepSign * SEGMENT_LENGTH);
			if (std::abs(lookaheadPos.x) > safeLimit || std::abs(lookaheadPos.z) > safeLimit) {
				std::cout << "[OUT_OF_BOUNDS] candidatePos exceeds safeLimit: "
					<< lookaheadPos.x << ", " << lookaheadPos.z << std::endl;
				continue;
			}
			GridCell lookaheadCell = worldToGrid(lookaheadPos, SEGMENT_LENGTH);
			if (occupied.find(lookaheadCell) != occupied.end()) {
				std::cout << "    [SKIP OCCUPIED] stepSign=" << stepSign << " turn=" << turn
					<< " lookaheadCell=(" << lookaheadCell.x << "," << lookaheadCell.z << ")" << std::endl;
				continue;
			}

			glm::vec3 lookaheadPos2 = lookaheadPos + getForward(candidateAngle) * (stepSign * SEGMENT_LENGTH);
			int score = countOpenNeighbors(lookaheadCell, occupied);

			if (std::abs(lookaheadPos2.x) <= safeLimit && std::abs(lookaheadPos2.z) <= safeLimit) {
				GridCell lookaheadCell2 = worldToGrid(lookaheadPos2, SEGMENT_LENGTH);
				if (occupied.find(lookaheadCell2) != occupied.end()) {
					std::cout << "    [SKIP OCCUPIED] stepSign=" << stepSign << " turn=" << turn
						<< " lookaheadCell=(" << lookaheadCell2.x << "," << lookaheadCell2.z << ")" << std::endl;
					score -= 2;
				} else {
					score += countOpenNeighbors(lookaheadCell2, occupied);
				}
			}
			float maxCoord = std::max(std::abs(lookaheadPos.x), std::abs(lookaheadPos.z));
			if (maxCoord > warnLimit) {
				score -= static_cast<int>((maxCoord - warnLimit) * 2.0f);
			}

			if (!found || score > bestScore) {
				found = true;
				bestScore = score;
				outPos = nextPos;
				outAngleChange = turn;
			}
		}

		if (found) {
			occupied.insert(worldToGrid(outPos, SEGMENT_LENGTH));
		}
		return found;
	}
	glm::vec3 chooseSpionPos(glm::vec3 currentPos) {
		return {
			currentPos.x+ (rand()%2 == 0 ? -SEGMENT_LENGTH/2.0f*0.8f : SEGMENT_LENGTH/2.0f*0.8f),
			currentPos.y,
			currentPos.z+ (rand()%2 == 0 ? -SEGMENT_LENGTH/2.0f*0.8f : SEGMENT_LENGTH/2.0f*0.8f),
		};
	}

	struct SegmentResult {
		bool changed;
		glm::vec3 triggeredPos;
		bool frontRecycle; // to know how to recycle alien;
		std::vector<glm::vec3> alienPositions;
	};
	static const int RECYCLE_NB_SEGMENTS = 5;
	static const int RECYCLE_SENSITIVTY = 3;
	SegmentResult recycleSegments () {
		//return false;
		SegmentResult res{};
		CorridorSegment startSegment = segments[RECYCLE_SENSITIVTY-1];
		CorridorSegment endSegment = segments[SEGMENT_COUNT-RECYCLE_SENSITIVTY];
		glm::vec3 triggerStart = startSegment.position ;
		glm::vec3 triggerEnd = endSegment.position ;
/*		std::cout << "eye: " << eye_center.x << ", " << eye_center.z
		  << " | penPos: " << startSegment.position.x << ", " << startSegment.position.z<< std::endl;
		  */

		if (isInside(segments[0].position) || isInside(triggerStart)){
			res.triggeredPos = segments[RECYCLE_SENSITIVTY+1].position;
			std::vector<GridCell> oldCells{};
			for (int idx = SEGMENT_COUNT - RECYCLE_NB_SEGMENTS; idx < SEGMENT_COUNT; ++idx) {
				GridCell oldCell = worldToGrid(segments[idx].position, SEGMENT_LENGTH);
				oldCells.push_back(oldCell);
				cells.erase(oldCell);
			}

			std::rotate(segments.begin(), segments.end()-RECYCLE_NB_SEGMENTS, segments.end());
			std::rotate(vertex_buffer_data.begin()+ INIT_FLOATS,vertex_buffer_data.end() - RECYCLE_NB_SEGMENTS* FLOATS_PER_SEGMENT,vertex_buffer_data.end());
			std::rotate(wallColliders.begin()+WORLD_WALL_COLLIDERS, wallColliders.end()-RECYCLE_NB_SEGMENTS*COLLIDERS_PER_SEGMENT, wallColliders.end());
			std::cout << "[BACK RECYCLE] eye=(" << eye_center.x << "," << eye_center.z << ")"
				<< " anchor(seg3)=(" << segments[RECYCLE_NB_SEGMENTS+1].position.x << "," << segments[3].position.z
				<< ") ang=" << segments[RECYCLE_NB_SEGMENTS+1].angleDegrees
				<< " cells=" << cells.size() << std::endl;
			for (int idx = RECYCLE_NB_SEGMENTS-1; idx>=0; --idx) {
				CorridorSegment& curr = segments[idx];
				CorridorSegment& prev =  segments[idx+1];
				glm::vec3 nextPos;

				float incomingAngle = normaliseAngle(prev.angleDegrees - prev.angleChange);
				float backwardHeading = prev.angleDegrees;
				float angleChange = 0.0f;
				bool chosen = chooseNextStep(prev.position, incomingAngle, -1.0f, nextPos, angleChange, cells);
				float newAng = normaliseAngle(backwardHeading + angleChange+180.0f);
				size_t oldIdx = static_cast<size_t>(RECYCLE_NB_SEGMENTS - 1 - idx);
				if (!chosen) {
					if (oldIdx < oldCells.size()) {
						cells.insert(oldCells[oldIdx]);
					}
					return res;
				}

				curr.angleDegrees =  incomingAngle;
				curr.position = nextPos;
				curr.angleChange= angleChange;
				std::cout
					<< "[BACK idx=" << idx << "]"
					<< " oldCell=(" << oldCells[2-idx].x << "," << oldCells[2-idx].z << ")"
					<< " prevPos=(" << prev.position.x << "," << prev.position.z
					<< " prevAng=" << prev.angleDegrees
					<< " prevAngleChange=" << prev.angleChange
					<< " nextPos=(" << nextPos.x << "," << nextPos.z << ") nextCell=("<< worldToGrid(nextPos, SEGMENT_LENGTH).x << "," << worldToGrid(nextPos, SEGMENT_LENGTH).z << ")"
					<< " backwardHeading=" << backwardHeading
					<< " backwardTurn=" << angleChange
					<< " newAng=" << newAng
					<< " nextPos=(" << nextPos.x << "," << nextPos.z << ")"
					<< std::endl;

				// Overwrite only segment `idx`'s existing floats in place
				size_t segIdx = static_cast<size_t>(idx);
				writeSegmentVertices(curr, segIdx * FLOATS_PER_SEGMENT, true);
				writeSegmentColliders(segIdx);
				res.alienPositions.push_back(curr.position);
				curr.spionPos.y=NO_SPIONY;
				if (rand()%4 == 0) {
					curr.spionPos = chooseSpionPos(curr.position);
				}
			}
			res.changed=true;
			res.frontRecycle=false;
		}
		else if (isInside(triggerEnd)){
			res.triggeredPos = segments[SEGMENT_COUNT-RECYCLE_SENSITIVTY-1].position;
			std::vector<GridCell> oldCells{};
			for (int idx = 0; idx < RECYCLE_NB_SEGMENTS; ++idx) {
				GridCell oldCell = worldToGrid(segments[idx].position, SEGMENT_LENGTH);
				oldCells.push_back(oldCell);
				cells.erase(oldCell);
			}
			std::cout << "[FWD RECYCLE] eye=(" << eye_center.x << "," << eye_center.z << ")"
				<< " anchor(seg5)=(" << segments[SEGMENT_COUNT-(RECYCLE_NB_SEGMENTS+1)].position.x << "," << segments[SEGMENT_COUNT-(RECYCLE_NB_SEGMENTS+1)].position.z
				<< ") ang=" << segments[SEGMENT_COUNT-(RECYCLE_NB_SEGMENTS+1)].angleDegrees
				<< " cells=" << cells.size() << std::endl;
			std::rotate(segments.begin(), segments.begin()+RECYCLE_NB_SEGMENTS, segments.end());
			std::rotate(vertex_buffer_data.begin()+INIT_FLOATS,vertex_buffer_data.begin()+INIT_FLOATS + RECYCLE_NB_SEGMENTS * FLOATS_PER_SEGMENT,vertex_buffer_data.end());
			std::rotate(wallColliders.begin()+WORLD_WALL_COLLIDERS, wallColliders.begin()+WORLD_WALL_COLLIDERS+RECYCLE_NB_SEGMENTS*COLLIDERS_PER_SEGMENT, wallColliders.end());
			for (int idx = SEGMENT_COUNT -RECYCLE_NB_SEGMENTS; idx < SEGMENT_COUNT; ++idx) {
				CorridorSegment& prev = segments[idx - 1];
				CorridorSegment& curr = segments[idx];
				glm::vec3 nextPos ;
				float angleChange =0.0f;
				bool chosen = chooseNextStep(prev.position, prev.angleDegrees, 1.0f, nextPos,angleChange,cells);
				std::cout << "  [FWD idx=" << idx << "] chosen=" << chosen
									<< " oldCell=(" << oldCells[idx-(SEGMENT_COUNT-3)].x << "," << oldCells[idx-(SEGMENT_COUNT-3)].z << ")"
									<< " prevPos=(" << prev.position.x << "," << prev.position.z << ") prevAng=" << prev.angleDegrees
									<< " nextPos=(" << nextPos.x << "," << nextPos.z << ") nextCell=("
									<< worldToGrid(nextPos, SEGMENT_LENGTH).x << "," << worldToGrid(nextPos, SEGMENT_LENGTH).z << ")"
									<< " angleChange=" << angleChange
									<< " newAng=" << normaliseAngle(prev.angleDegrees + angleChange) << std::endl;
				size_t oldIdx = static_cast<size_t>(idx - (SEGMENT_COUNT - RECYCLE_NB_SEGMENTS));
				if (!chosen) {
					if (oldIdx < oldCells.size()) {
						cells.insert(oldCells[oldIdx]);
					}
					return res;
				}

				curr.angleDegrees =  normaliseAngle(prev.angleDegrees + angleChange);
				curr.position = nextPos;
				curr.angleChange=angleChange;

				glm::vec3 localFloorBL; glm::vec3 localFloorBR;glm::vec3 localFloorTR;glm::vec3 localFloorTL;
				glm::vec3 localCeilBL; glm::vec3 localCeilBR; glm::vec3 localCeilTR; glm::vec3 localCeilTL;
				computeSegmentVertices(curr,localFloorBL, localFloorBR,localFloorTR,localFloorTL,
				localCeilBL, localCeilBR, localCeilTR, localCeilTL);
				// Overwrite only segment existing floats
				size_t segIdx = static_cast<size_t>(idx);

				writeSegmentVertices(curr, segIdx * FLOATS_PER_SEGMENT);
				writeSegmentColliders(segIdx);
				res.alienPositions.push_back(curr.position);
				curr.spionPos.y=NO_SPIONY;
				if (rand()%4 == 0) {
					curr.spionPos = chooseSpionPos(curr.position);
				}
			}
			res.frontRecycle=true;
			res.changed=true;
		}
		if (res.changed) {
			// Recalculate normals for the complete, rotated vertex array.
			normal_buffer_data.resize(vertex_buffer_data.size());
			loadNormalBuffer(vertex_buffer_data, normal_buffer_data);

			// Upload all vertex positions.
			glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
			glBufferSubData(
				GL_ARRAY_BUFFER,
				0,
				vertex_buffer_data.size() * sizeof(GLfloat),
				vertex_buffer_data.data()
			);

			// Upload all normals.
			glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
			glBufferSubData(
				GL_ARRAY_BUFFER,
				0,
				normal_buffer_data.size() * sizeof(GLfloat),
				normal_buffer_data.data()
			);
			glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
			glBufferSubData(
				GL_ARRAY_BUFFER,
				0,
				mirror_vertex_buffer_data.size() * sizeof(GLfloat),
				mirror_vertex_buffer_data.data()
			);
		}
		return res;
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

	std::vector<glm::vec3> initialise(RayTracedMirror& mirror) {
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

		std::vector<glm::vec3> res = createInitialSegments(mirror);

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
		return res;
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

struct PostProcessBuffer {
	GLuint fbo = 0;
	GLuint colorTexture = 0;
	GLuint normalTexture = 0;
	GLuint depthTexture = 0;
	GLuint depthRbo = 0;
	GLuint quadVAO = 0;
	GLuint quadVBO = 0;
	GLuint programID = 0;
	int width = 0;
	int height = 0;

	void init(int w, int h, const char* vertPath, const char* fragPath) {
		width = w;
		height = h;

		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);

		glGenTextures(1, &colorTexture);
		glBindTexture(GL_TEXTURE_2D, colorTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);

		glGenTextures(1, &normalTexture);
		glBindTexture(GL_TEXTURE_2D, normalTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normalTexture, 0);

		glGenTextures(1, &depthTexture);
		glBindTexture(GL_TEXTURE_2D, depthTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTexture, 0);

		glGenRenderbuffers(1, &depthRbo);
		glBindRenderbuffer(GL_RENDERBUFFER, depthRbo);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
		glFramebufferRenderbuffer(GL_RENDERBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRbo);

		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			std::cerr << "Post-process framebuffer incomplete" << std::endl;
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		// Fullscreen quad: x, y in NDC [-1, 1], u, v in [0, 1]
		const float quadVertices[] = {
			-1.0f,  1.0f,  0.0f, 1.0f,
			-1.0f, -1.0f,  0.0f, 0.0f,
			 1.0f, -1.0f,  1.0f, 0.0f,

			-1.0f,  1.0f,  0.0f, 1.0f,
			 1.0f, -1.0f,  1.0f, 0.0f,
			 1.0f,  1.0f,  1.0f, 1.0f
		};

		glGenVertexArrays(1, &quadVAO);
		glGenBuffers(1, &quadVBO);
		glBindVertexArray(quadVAO);
		glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
		glBindVertexArray(0);

		programID = LoadShadersFromFile(vertPath, fragPath);
		if (programID == 0) {
			std::cerr << "Failed to load post-process shaders." << std::endl;
		}
	}

	void beginScenePass() const {
		GLenum attachments[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
		glDrawBuffers(2, attachments);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, width, height);
		glEnable(GL_DEPTH_TEST);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}

	void renderPostPass(int blurRadius, float threshold = 1.0f, float intensity = 2.0f) const {
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, width, height);
		glDisable(GL_DEPTH_TEST);
		glClear(GL_COLOR_BUFFER_BIT);

		glUseProgram(programID);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, colorTexture);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, normalTexture);
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, depthTexture);
		glUniform1i(glGetUniformLocation(programID, "textureSampler"), 0);
		glUniform1i(glGetUniformLocation(programID, "normalTexture"), 1);
		glUniform1i(glGetUniformLocation(programID, "depthTexture"), 1);
		glUniform1i(glGetUniformLocation(programID, "blurRadius"), blurRadius);
		glUniform1f(glGetUniformLocation(programID, "threshold"), threshold);
		glUniform1f(glGetUniformLocation(programID, "intensity"), intensity);

		glBindVertexArray(quadVAO);
		glDrawArrays(GL_TRIANGLES, 0, 6);
		glBindVertexArray(0);

		glEnable(GL_DEPTH_TEST);
	}

	void cleanup() {
		glDeleteBuffers(1, &quadVBO);
		glDeleteVertexArrays(1, &quadVAO);
		glDeleteRenderbuffers(1, &depthRbo);
		glDeleteTextures(1, &colorTexture);
		glDeleteTextures(1, &normalTexture);
		glDeleteTextures(1, &depthTexture);
		glDeleteFramebuffers(1, &fbo);
		if (programID != 0) glDeleteProgram(programID);
	}
};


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
	Model manpig;
	manpig.initialize("manpig");
	float manpigScale = 150.0f;
	glm::vec3 manpigPos = {0.0f,-manpig.getModelMinY()*manpigScale,0.0f};
	std::vector<Model> monsters(2);
	for (Model& monster: monsters) monster.initialize("monster");
	float monsterScale = 100.0f;
	std::vector<glm::vec3>monstersPos = {
		{50.0f,-monsters[0].getModelMinY()*monsterScale,-80.0f},
		{-150.0f,-monsters[1].getModelMinY()*monsterScale,100.0f}
	};

	std::vector<Model> spions(MAX_SPIONS);
	for (int i=0; i<MAX_SPIONS; i++) {
		spions[i].initialize("spion");
	}
	float spionScale = 0.8f;
	float spionPosY = -spions[0].getModelMinY()* spionScale;

	mirror.initialise();
	mirror.buildBVH();
	corridors.mirrors = mirror.mirrors;

	ShadowMap shadowMap(shadowMapWidth, shadowMapHeight);
	PostProcessBuffer postProcess;
	postProcess.init(shadowMapWidth,shadowMapHeight,"../final_project/postprocess.vert", "../final_project/postprocess.frag");

	// Camera setup
    glm::mat4 viewMatrix, projectionMatrix;
	projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / windowHeight, zNear, zFar);

	// Set eye location
    updateCameraPos();

	// Time and frame rate tracking
	static double lastTime = glfwGetTime();
	float time = 0.0f;			// Animation time
	float fTime = 0.0f;			// Time for measuring fps
	unsigned long frames = 0;
	int frameCounter=0;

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

		glm::mat4 corridorModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 0.0f));

		glm::mat4 flashLightModelMatrix = glm::translate(glm::mat4(1.0f), lightPosition - lightDir * 10.0f);
		flashLightModelMatrix = glm::rotate(flashLightModelMatrix, glm::radians(-90.0f-viewAzimuth), glm::vec3(0.0f, 1.0f, 0.0f));
		flashLightModelMatrix = scale(flashLightModelMatrix, glm::vec3(4,4,4));

		Corridor::SegmentResult res = corridors.recycleSegments();
		//if (false){
		if (res.changed) {
			// Update ray-tracing geometry to match the new positions
			mirror.setMirrors(corridors.mirrors);
			mirror.setTriangles(corridors.getRayTracePlanes());
			manpigPos.x = res.triggeredPos.x - 100.0F*lightDir.x; manpigPos.z = res.triggeredPos.z - 100.0F*lightDir.z;
			glm::vec3 tmp = res.alienPositions[rand()% res.alienPositions.size()];
			std::swap(monstersPos[0],monstersPos[1]);
			if (res.frontRecycle) {
				monstersPos[1].x= tmp.x; monstersPos[1].z=tmp.z;
			}else {
				monstersPos[0].x= tmp.x; monstersPos[0].z=tmp.z;
			}
			updateMirror = true;
		}
		glm::mat4 manpigModelMatrix = glm::translate(glm::mat4(1.0f), manpigPos);
		manpigModelMatrix = scale(manpigModelMatrix, glm::vec3(manpigScale, manpigScale, manpigScale));

		modelColliders.clear();
		modelColliders.push_back({glm::vec2(manpigPos.x, manpigPos.z), 100.0f});
		for (glm::vec3 monsterPos : monstersPos)
			modelColliders.push_back({glm::vec2(monsterPos.x, monsterPos.z), 80.0f});

		shadowMap.initialize();
		shadowMap.renderShadow(corridors.vertexArrayID, corridors.vertexBufferID, corridors.indexBufferID, corridors.combined_indices.size(), corridorModelMatrix, lightSpaceMatrix);
		shadowMap.renderModelShadow(manpigModelMatrix, manpig,lightSpaceMatrix);
		shadowMap.renderModelShadow(flashLightModelMatrix, flashlight, lightSpaceMatrix);

		std::vector<glm::mat4 >monsterModelMatrix ;
		monsterModelMatrix.reserve(2);
		for (int i=0; i<2; i++ ) {
			glm::vec3 pos = monstersPos.at(i);
			glm::mat4 tmpModelMatrix = glm::translate(glm::mat4(1.0f), pos);
			tmpModelMatrix  = scale(tmpModelMatrix , glm::vec3(monsterScale, monsterScale, monsterScale));
			shadowMap.renderModelShadow(tmpModelMatrix, monsters.at(i), lightSpaceMatrix);
			monsterModelMatrix.push_back(tmpModelMatrix);
		}

		std::vector<glm::vec3> activeSpionPos;
		for (const auto& seg: corridors.segments) {
			if (seg.spionPos.y > corridors.NO_SPIONY) activeSpionPos.push_back(seg.spionPos);
		}
		size_t activecount = std::min(spions.size(), activeSpionPos.size());
		std::vector<glm::mat4> spionModelMatrix;
		spionModelMatrix.reserve(activecount);
		for (int i=0; i< activecount ; i++) {
			glm::vec3 pos = activeSpionPos.at(i);
			glm::mat4 tmpModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(pos.x, spionPosY, pos.z));
			tmpModelMatrix  = glm::rotate(tmpModelMatrix , glm::radians(145.0f), glm::vec3(0.0f, 1.0f, 0.0f));
			tmpModelMatrix  = glm::rotate(tmpModelMatrix , glm::radians(180.0f), glm::vec3(1.0f, 0.0f, 0.0f)); //fix pigeon being upside down
			tmpModelMatrix  = scale(tmpModelMatrix , glm::vec3(spionScale, spionScale, spionScale));
			shadowMap.renderModelShadow(tmpModelMatrix , spions[i], lightSpaceMatrix);
			spionModelMatrix.push_back(tmpModelMatrix);
		}
		// camera view
		//glBindFramebuffer(GL_FRAMEBUFFER, 0);
		//glViewport(0, 0, windowWidth, windowHeight);
		//glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		postProcess.beginScenePass();

		// Rendering
		viewMatrix = glm::lookAt(eye_center, lookat, up);

		glm::mat4 vp = projectionMatrix * viewMatrix;
		float currTime= (float)glfwGetTime();
		corridors.render(vp, corridorModelMatrix, lightSpaceMatrix, shadowMap.texture, currTime, lightDir);
		flashlight.render(vp, flashLightModelMatrix, lightSpaceMatrix, shadowMap.texture, time, lightPosition, lightIntensity,lightDir);

		time += deltaTime * playbackSpeed;
		manpig.update(time * playbackSpeed);
		manpig.render(vp, manpigModelMatrix, lightSpaceMatrix, shadowMap.texture, time,lightPosition, lightIntensity,lightDir);
		for (int i=0; i<2;i++) {
			monsters.at(i).update(time*playbackSpeed);
			monsters.at(i).render(vp,monsterModelMatrix.at(i),lightSpaceMatrix,shadowMap.texture,time,lightPosition,lightIntensity,lightDir);
		}for (int i=0; i<spionModelMatrix.size(); i++)
			spions.at(i).render(vp,spionModelMatrix.at(i),lightSpaceMatrix, shadowMap.texture, time,lightPosition,lightIntensity,lightDir);
		postProcess.renderPostPass(4, 0.31f,1.5f);


		if ((frameCounter++ %3) ==0 && updateMirror) {
			mirror.modelTriangles.clear();
			manpig.buildRayTracingGeometry(manpigModelMatrix,mirror.modelTriangles);
			flashlight.buildRayTracingGeometry(flashLightModelMatrix, mirror.modelTriangles);
			for (int i=0; i<spionModelMatrix.size(); i++)
				spions.at(i).buildRayTracingGeometry(spionModelMatrix.at(i),mirror.modelTriangles);

			mirror.buildBVH();
			mirror.updateLight();
			mirror.updateReflection(eye_center);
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
	manpig.cleanup();
	corridors.cleanup();
	postProcess.cleanup();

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
	// Calculate forward and right vectors based on current view
	glm::vec3 forward = glm::normalize(lookat - eye_center);
	forward.y = 0.0f;
	forward = glm::normalize(forward);
	glm::vec3 right = glm::normalize(glm::cross(forward, up));
	lightPosition = lookat + forward * 20.0f + glm::vec3(0.0f, 10.0f, 0.0f);
	if (key == GLFW_KEY_W && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		moveCamera(forward * lightSpeed);
	}

	if (key == GLFW_KEY_S && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		moveCamera(-forward * lightSpeed);
	}

	if (key == GLFW_KEY_A && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		moveCamera(-right * lightSpeed);
	}

	if (key == GLFW_KEY_D && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		moveCamera(right * lightSpeed);
	}

	if (key == GLFW_KEY_SPACE && (action == GLFW_REPEAT || action == GLFW_PRESS)){
		saveDepth = true;
	}


	if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
		glfwSetWindowShouldClose(window, GL_TRUE);
}
static void cursor_callback(GLFWwindow *window, double xpos, double ypos) {
	if (xpos < 0 || xpos >= windowWidth || ypos < 0 || ypos > windowHeight)
		return;

	// Normalize to [-1, 1] with Y up
	float x = (static_cast<float>(xpos) / windowWidth) * 2.0f - 1.0f;
	float y = 1.0f - (static_cast<float>(ypos) / windowHeight) * 2.0f;

	glm::vec3 viewForward = glm::normalize(lookat - eye_center);
	glm::vec3 camRight = glm::normalize(glm::cross(viewForward, up));
	glm::vec3 camUp = glm::normalize(glm::cross(camRight, viewForward));

	const float followDistance = 120.0f;
	const float span = 120.0f;
	glm::vec3 anchor = eye_center + viewForward * followDistance;
	lightPosition = anchor + camRight * (x * span) + camUp * (y * span);
}