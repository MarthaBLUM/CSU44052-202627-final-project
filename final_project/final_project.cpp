#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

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
#include "corridor.h"
#include "ray_trace.h"

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static bool updateMirror = true;
static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void cursor_callback(GLFWwindow *window, double xpos, double ypos);

// OpenGL camera view parameters
glm::vec3 eye_center(0.0f, 300.0f, 100.0f);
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
static CorridorSpace::Corridor* activeCorridor = nullptr;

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

GLuint LoadTextureTileBox(const char *texture_file_path, RayTracedMirror& mirror) {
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
glm::vec3 resolveCameraCollision(glm::vec3 position, const CorridorSpace::Corridor& corridor) {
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
	window = glfwCreateWindow(windowWidth, windowHeight, "Unbounded World", NULL, NULL);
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
	CorridorSpace::Corridor corridors;
	corridors.initialise(mirror);
	activeCorridor = &corridors;

	// GLTF Models
	Model flashlight;
	flashlight.initialize("flashlight",mirror);
	Model manpig;
	manpig.initialize("manpig",mirror);
	float manpigScale = 150.0f;
	glm::vec3 manpigPos = {0.0f,-manpig.getModelMinY()*manpigScale,0.0f};
	std::vector<Model> rabbits(2);
	for (Model& rabbit: rabbits) rabbit.initialize("rabbit",mirror);
	float rabbitScale = 80.0f;
	std::vector<glm::vec3>rabbitsPos = {
		{50.0f,-rabbits[0].getModelMinY()*rabbitScale,-80.0f},
		{-150.0f,-rabbits[1].getModelMinY()*rabbitScale,100.0f}
	};

	std::vector<Model> snakes(CorridorSpace::MAX_SNAKES);
	for (int i=0; i<CorridorSpace::MAX_SNAKES; i++) {
		snakes[i].initialize("snake", mirror);
	}
	float snakeScale = 100.0f;
	float snakePosY = -snakes[0].getModelMinY()* snakeScale;

	mirror.initialise();
	mirror.buildBVH();
	std::cout<<"After buildBVH, modelTriangles Size: "<<mirror.modelTriangles.size()<<std::endl
		<<" textures Size: "<<mirror.textures.size()<<std::endl;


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

		CorridorSpace::SegmentResult res = corridors.recycleSegments();
		//if (false){
		if (res.changed) {
			// Update ray-tracing geometry to match the new positions
			mirror.setMirrors(corridors.mirrors);
			mirror.setTriangles(corridors.getRayTracePlanes());
			manpigPos.x = res.triggeredPos.x - 100.0F*lightDir.x; manpigPos.z = res.triggeredPos.z - 100.0F*lightDir.z;
			glm::vec3 tmp = res.alienPositions[rand()% res.alienPositions.size()];
			std::swap(rabbitsPos[0],rabbitsPos[1]);
			if (res.frontRecycle) {
				rabbitsPos[1].x= tmp.x; rabbitsPos[1].z=tmp.z;
			}else {
				rabbitsPos[0].x= tmp.x; rabbitsPos[0].z=tmp.z;
			}
			//updateMirror = true;
		}
		glm::mat4 manpigModelMatrix = glm::translate(glm::mat4(1.0f), manpigPos);
		manpigModelMatrix = scale(manpigModelMatrix, glm::vec3(manpigScale, manpigScale, manpigScale));

		modelColliders.clear();
		modelColliders.push_back({glm::vec2(manpigPos.x, manpigPos.z), 100.0f});
		for (glm::vec3 rabbitPos : rabbitsPos)
			modelColliders.push_back({glm::vec2(rabbitPos.x, rabbitPos.z), 80.0f});

		shadowMap.initialize();
		shadowMap.renderShadow(corridors.vertexArrayID, corridors.vertexBufferID, corridors.indexBufferID, corridors.combined_indices.size(), corridorModelMatrix, lightSpaceMatrix);
		shadowMap.renderModelShadow(manpigModelMatrix, manpig,lightSpaceMatrix);
		shadowMap.renderModelShadow(flashLightModelMatrix, flashlight, lightSpaceMatrix);

		std::vector<glm::mat4 >rabbitModelMatrix ;
		rabbitModelMatrix.reserve(2);
		for (int i=0; i<2; i++ ) {
			glm::vec3 pos = rabbitsPos.at(i);
			glm::mat4 tmpModelMatrix = glm::translate(glm::mat4(1.0f), pos);
			tmpModelMatrix  = scale(tmpModelMatrix , glm::vec3(rabbitScale, rabbitScale, rabbitScale));
			shadowMap.renderModelShadow(tmpModelMatrix, rabbits.at(i), lightSpaceMatrix);
			rabbitModelMatrix.push_back(tmpModelMatrix);
		}

		std::vector<glm::vec3> activeSpionPos;
		for (const auto& seg: corridors.segments) {
			if (seg.snakePos.y > corridors.NO_SNAKEY) activeSpionPos.push_back(seg.snakePos);
		}
		size_t activecount = std::min(snakes.size(), activeSpionPos.size());
		std::vector<glm::mat4> snakeModelMatrix;
		snakeModelMatrix.reserve(activecount);
		for (int i=0; i< activecount ; i++) {
			glm::vec3 pos = activeSpionPos.at(i);
			glm::mat4 tmpModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(pos.x, snakePosY, pos.z));
			tmpModelMatrix  = scale(tmpModelMatrix , glm::vec3(snakeScale, snakeScale, snakeScale));
			shadowMap.renderModelShadow(tmpModelMatrix , snakes[i], lightSpaceMatrix);
			snakeModelMatrix.push_back(tmpModelMatrix);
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
			rabbits.at(i).update(time*playbackSpeed);
			rabbits.at(i).render(vp,rabbitModelMatrix.at(i),lightSpaceMatrix,shadowMap.texture,time,lightPosition,lightIntensity,lightDir);
		}for (int i=0; i<snakeModelMatrix.size(); i++) {
			snakes.at(i).update(time*playbackSpeed);
			snakes.at(i).render(vp,snakeModelMatrix.at(i),lightSpaceMatrix, shadowMap.texture, time,lightPosition,lightIntensity,lightDir);
		}
		postProcess.renderPostPass(4, 0.31f,1.0f);


		if ((frameCounter++ %3) ==0 && updateMirror) {
			mirror.modelTriangles.clear();
			std::cout<<"Mirror modelTriangles size before manpig: "<<mirror.modelTriangles.size()<<std::endl;
			manpig.buildRayTracingGeometry(manpigModelMatrix,mirror.modelTriangles);
			std::cout<<"Mirror modelTriangles size after manpig/before flashlight: "<<mirror.modelTriangles.size()<<std::endl;
			flashlight.buildRayTracingGeometry(flashLightModelMatrix, mirror.modelTriangles);
			std::cout<<"Mirror modelTriangles size after flashlight/ before snakes: "<<mirror.modelTriangles.size()<<std::endl;
			for (int i=0; i<snakeModelMatrix.size(); i++)
				snakes[i].buildRayTracingGeometry(snakeModelMatrix[i],mirror.modelTriangles);
			for (int i=0;i<2; i++)
				rabbits[i].buildRayTracingGeometry(rabbitModelMatrix[i], mirror.modelTriangles);
			std::cout<<"Mirror modelTriangles size after snakes: "<<mirror.modelTriangles.size()<<std::endl;
			mirror.buildBVH();

			std::cout<<"After buildBVH, modelTriangles Size: "<<mirror.modelTriangles.size()<<std::endl
				<<" textures Size: "<<mirror.textures.size()<<std::endl;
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