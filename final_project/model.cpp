//
// Created by Martha Blum on 27/11/2026.
//


#include "model.h"

glm::vec3 Model::getPosition(const tinygltf::Model& model, const tinygltf::Accessor& accessor, size_t index){
    const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
    const tinygltf::Buffer& buffer = model.buffers[view.buffer];

    const unsigned char* data = buffer.data.data()+ view.byteOffset+ accessor.byteOffset;
    int stride = accessor.ByteStride(view);

    const float* position = reinterpret_cast<const float*>(data + index * stride);
    return glm::vec3(position[0], position[1], position[2]);
}

glm::vec2 Model::getTexCoord(const tinygltf::Model &model, const tinygltf::Accessor &accessor, size_t index) {
	const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
	const tinygltf::Buffer& buffer = model.buffers[view.buffer];

	const unsigned char* data = buffer.data.data()+ view.byteOffset+ accessor.byteOffset;
	int stride = accessor.ByteStride(view);

	const float* uv = reinterpret_cast<const float*>(data + index * stride);
	return glm::vec2(uv[0], uv[1]);
}

static glm::mat4 getNodeTransform(const tinygltf::Node& node) {
		glm::mat4 transform(1.0f);

		if (node.matrix.size() == 16) {
			transform = glm::make_mat4(node.matrix.data());
		} else {
			if (node.translation.size() == 3) {
				transform = glm::translate(transform, glm::vec3(node.translation[0], node.translation[1], node.translation[2]));
			}
			if (node.rotation.size() == 4) {
				glm::quat q(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
				transform *= glm::mat4_cast(q);
			}
			if (node.scale.size() == 3) {
				transform = glm::scale(transform, glm::vec3(node.scale[0], node.scale[1], node.scale[2]));
			}
		}
		return transform;
	}

	void computeLocalNodeTransform(const tinygltf::Model& model,
		int nodeIndex,
		std::vector<glm::mat4> &localTransforms)
	{
		const tinygltf::Node& node = model.nodes[nodeIndex];
		localTransforms[nodeIndex] = getNodeTransform(node);
		if (node.children.size()>0) {
			for (int childIndex : node.children) {
				computeLocalNodeTransform(model, childIndex, localTransforms);
			}
		}
	}

	void computeGlobalNodeTransform(const tinygltf::Model& model,
		const std::vector<glm::mat4> &localTransforms,
		int nodeIndex, const glm::mat4& parentTransform,
		std::vector<glm::mat4> &globalTransforms)
	{
		const tinygltf::Node& node = model.nodes[nodeIndex];
		globalTransforms[nodeIndex] = parentTransform * localTransforms[nodeIndex];
		if (!node.children.empty()) {
			for (int childIndex: node.children) {
				computeGlobalNodeTransform(model,localTransforms, childIndex,globalTransforms[nodeIndex],globalTransforms);
			}
		}
	}

	std::vector<Model::SkinObject> Model::prepareSkinning(const tinygltf::Model &model) {
		std::vector<SkinObject> skinObjects;
		for (size_t i = 0; i < model.skins.size(); i++) {
			SkinObject skinObject;
			const tinygltf::Skin &skin = model.skins[i];

			// Read inverseBindMatrices
			const tinygltf::Accessor &accessor = model.accessors[skin.inverseBindMatrices];
			assert(accessor.type == TINYGLTF_TYPE_MAT4);
			const tinygltf::BufferView &bufferView = model.bufferViews[accessor.bufferView];
			const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
			const float *ptr = reinterpret_cast<const float *>(
            	buffer.data.data() + accessor.byteOffset + bufferView.byteOffset);

			skinObject.inverseBindMatrices.resize(accessor.count);
			for (size_t j = 0; j < accessor.count; j++) {
				float m[16];
				memcpy(m, ptr + j * 16, 16 * sizeof(float));
				skinObject.inverseBindMatrices[j] = glm::make_mat4(m);
			}

			assert(skin.joints.size() == accessor.count);

			skinObject.globalJointTransforms.resize(skin.joints.size());
			skinObject.jointMatrices.resize(skin.joints.size());

			// Compute joint matrices
			int skeletonRoot=-1; //root index
			for (int jointIndex: skin.joints) {
				if (model.nodes[jointIndex].name=="root") {
					skeletonRoot=jointIndex;
					break;
				}
			}

			if (skeletonRoot==-1) skeletonRoot=skin.joints[0];
			size_t size = model.nodes.size(); //compute local first because global depends on it/parent
			std::vector<glm::mat4> localNodeTransforms(size, glm::mat4(1.0f));
			computeLocalNodeTransform(model,skeletonRoot, localNodeTransforms);

			const glm::mat4 parentTransform(1.0f);
			std::vector<glm::mat4> globalTransforms(size, glm::mat4(1.0f));
			computeGlobalNodeTransform(model,localNodeTransforms,skeletonRoot,parentTransform,globalTransforms);

			for (size_t j=0; j<skin.joints.size() ; j++) {
				int nodeIndex=skin.joints[j];
				skinObject.jointMatrices[j] = globalTransforms[nodeIndex] * skinObject.inverseBindMatrices[j];
			}

			skinObjects.push_back(skinObject);
		}
		return skinObjects;
	}

	int Model::findKeyframeIndex(const std::vector<float>& times, float animationTime)
	{
		int left = 0;
		int right = times.size() - 1;

		while (left <= right) {
			int mid = (left + right) / 2;

			if (mid + 1 < times.size() && times[mid] <= animationTime && animationTime < times[mid + 1]) {
				return mid;
			}
			else if (times[mid] > animationTime) {
				right = mid - 1;
			}
			else { // animationTime >= times[mid + 1]
				left = mid + 1;
			}
		}

		// Target not found
		return times.size() - 2;
	}

	std::vector<Model::AnimationObject> Model::prepareAnimation(const tinygltf::Model &model) {
		std::vector<AnimationObject> animationObjects;
		for (const auto &anim : model.animations) {
			AnimationObject animationObject;

			for (const auto &sampler : anim.samplers) {
				SamplerObject samplerObject;

				const tinygltf::Accessor &inputAccessor = model.accessors[sampler.input];
				const tinygltf::BufferView &inputBufferView = model.bufferViews[inputAccessor.bufferView];
				const tinygltf::Buffer &inputBuffer = model.buffers[inputBufferView.buffer];

				assert(inputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT);
				assert(inputAccessor.type == TINYGLTF_TYPE_SCALAR);

				// Input (time) values
				samplerObject.input.resize(inputAccessor.count);

				const unsigned char *inputPtr = &inputBuffer.data[inputBufferView.byteOffset + inputAccessor.byteOffset];
				const float *inputBuf = reinterpret_cast<const float*>(inputPtr);

				// Read input (time) values
				int stride = inputAccessor.ByteStride(inputBufferView);
				for (size_t i = 0; i < inputAccessor.count; ++i) {
					samplerObject.input[i] = *reinterpret_cast<const float*>(inputPtr + i * stride);
				}

				const tinygltf::Accessor &outputAccessor = model.accessors[sampler.output];
				const tinygltf::BufferView &outputBufferView = model.bufferViews[outputAccessor.bufferView];
				const tinygltf::Buffer &outputBuffer = model.buffers[outputBufferView.buffer];

				assert(outputAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT);

				const unsigned char *outputPtr = &outputBuffer.data[outputBufferView.byteOffset + outputAccessor.byteOffset];
				const float *outputBuf = reinterpret_cast<const float*>(outputPtr);

				int outputStride = outputAccessor.ByteStride(outputBufferView);

				// Output values
				samplerObject.output.resize(outputAccessor.count);

				for (size_t i = 0; i < outputAccessor.count; ++i) {

					if (outputAccessor.type == TINYGLTF_TYPE_VEC3) {
						memcpy(&samplerObject.output[i], outputPtr + i * 3 * sizeof(float), 3 * sizeof(float));
					} else if (outputAccessor.type == TINYGLTF_TYPE_VEC4) {
						memcpy(&samplerObject.output[i], outputPtr + i * 4 * sizeof(float), 4 * sizeof(float));
					} else {
						std::cout << "Unsupport accessor type ..." << std::endl;
					}
				}
				animationObject.samplers.push_back(samplerObject);
			}
			animationObjects.push_back(animationObject);
		}
		return animationObjects;
	}

	void Model::updateAnimation(
		const tinygltf::Model &model,
		const tinygltf::Animation &anim,
		const AnimationObject &animationObject,
		float time,
		std::vector<glm::mat4> &nodeTransforms)
	{
		// There are many channels so we have to accumulate the transforms
		for (const auto &channel : anim.channels) {

			int targetNodeIndex = channel.target_node;
			const auto &sampler = anim.samplers[channel.sampler];

			// Access output (value) data for the channel
			const tinygltf::Accessor &outputAccessor = model.accessors[sampler.output];
			const tinygltf::BufferView &outputBufferView = model.bufferViews[outputAccessor.bufferView];
			const tinygltf::Buffer &outputBuffer = model.buffers[outputBufferView.buffer];

			// Calculate current animation time (wrap if necessary)
			const std::vector<float> &times = animationObject.samplers[channel.sampler].input;
			float animationTime = fmod(time, times.back());
			// Find a keyframe for getting animation data
			int keyframeIndex = findKeyframeIndex(times, animationTime);

			const unsigned char *outputPtr = &outputBuffer.data[outputBufferView.byteOffset + outputAccessor.byteOffset];
			const float *outputBuf = reinterpret_cast<const float*>(outputPtr);

			// Add interpolation for smooth animation
			float t0= times[keyframeIndex]; float t1 = times[keyframeIndex+1];
			float interpolationVal = (animationTime-t0)/(t1-t0);

			if (channel.target_path == "translation") {
				glm::vec3 translation0, translation1;
				memcpy(&translation0, outputPtr + keyframeIndex * 3 * sizeof(float), 3 * sizeof(float));
				memcpy(&translation1, outputPtr + (keyframeIndex+1) * 3 * sizeof(float), 3 * sizeof(float));

				glm::vec3 translation = translation0 + interpolationVal*(translation1 - translation0);
				nodeTransforms[targetNodeIndex] = glm::translate(nodeTransforms[targetNodeIndex], translation);
			} else if (channel.target_path == "rotation") {
				glm::quat rotation0, rotation1;
				memcpy(&rotation0, outputPtr + keyframeIndex * 4 * sizeof(float), 4 * sizeof(float));
				memcpy(&rotation1, outputPtr + (keyframeIndex+1) * 4 * sizeof(float), 4 * sizeof(float));

				glm::quat rotation = glm::slerp(rotation0,rotation1,interpolationVal);
				nodeTransforms[targetNodeIndex] *= glm::mat4_cast(rotation);
			} else if (channel.target_path == "scale") {
				glm::vec3 scale0, scale1;
				memcpy(&scale0, outputPtr + keyframeIndex * 3 * sizeof(float), 3 * sizeof(float));
				memcpy(&scale1, outputPtr + (keyframeIndex+1) * 3 * sizeof(float), 3 * sizeof(float));

				glm::vec3 scale = scale0 + interpolationVal*(scale1 - scale0);
				nodeTransforms[targetNodeIndex] = glm::scale(nodeTransforms[targetNodeIndex], scale);
			}
		}
	}

	/** Recomputes all skin objects
	 *
	 * @param nodeTransforms
	 */
	void Model::updateSkinning(const std::vector<glm::mat4> &nodeTransforms) {
		//loop through all skin objects
		for (size_t i=0; i<model.skins.size();i ++) {
			const tinygltf::Skin &skin = model.skins[i];

			int rootJointIndex=-1; //root index
			for (int jointIndex: skin.joints) {
				if (model.nodes[jointIndex].name=="root") {
					rootJointIndex=jointIndex;
					break;
				}
			}
			if (rootJointIndex==-1) rootJointIndex=skin.joints[0];
			const glm::mat4 parentTransform(1.0f);
			std::vector<glm::mat4> globalTransforms(model.nodes.size(), glm::mat4(1.0f));
			computeGlobalNodeTransform(model,nodeTransforms,rootJointIndex,parentTransform,globalTransforms);

			for (size_t j=0; j<skin.joints.size() ; j++) {
				int nodeIndex=skin.joints[j];
				skinObjects[i].jointMatrices[j] = globalTransforms[nodeIndex] * skinObjects[i].inverseBindMatrices[j];
			}
		}
	}

	void Model::update(float time) {
		if (model.animations.size() > 0) {
			const tinygltf::Animation &animation = model.animations[0];
			const AnimationObject &animationObject = animationObjects[0];

			const tinygltf::Skin &skin = model.skins[0];
			std::vector<glm::mat4> nodeTransforms(model.nodes.size());
			for (size_t i = 0; i < nodeTransforms.size(); ++i) {
				nodeTransforms[i] = glm::mat4(1.0f);
			}

			updateAnimation(model, animation, animationObject, time, nodeTransforms);
			updateSkinning(nodeTransforms);
			// Recompute global transforms at each node
			// using the updated node transforms above
			int hipsJointIndex=-1; //roout index
			for (int jointIndex: skin.joints) {
				if (model.nodes[jointIndex].name=="root") {
					hipsJointIndex=jointIndex;
					break;
				}
			}
			if (hipsJointIndex==-1) hipsJointIndex=skin.joints[0];
			std::vector<glm::mat4> globalTransforms(model.nodes.size(), glm::mat4(1.0f));
			const glm::mat4 parentTransform(1.0f);
			computeGlobalNodeTransform(model,nodeTransforms,hipsJointIndex,parentTransform,globalTransforms);
		}
	}


bool Model::loadModel(tinygltf::Model &model, const char *filename) {
    tinygltf::TinyGLTF loader;
    std::string err;
    std::string warn;

    bool res = loader.LoadASCIIFromFile(&model, &err, &warn, filename);
    if (!warn.empty()) {
        std::cout << "WARN: " << warn << std::endl;
    }

    if (!err.empty()) {
        std::cout << "ERR: " << err << std::endl;
    }

    if (!res)std::cout << "Failed to load glTF: " << filename << std::endl;
    else std::cout << "Loaded glTF: " << filename << std::endl;

    return res;
}
void Model::initialise(const std::string& modelName,RayTracedMirror& mirror) {
    std::string path = "../final_project/model/" + modelName + "/"+modelName+".gltf";
    if (!loadModel(model, path.c_str())) { return; }

    // Prepare buffers for rendering
    primitiveObjects = bindModel(model,mirror);

	// Prepare joint matrices
	skinObjects = prepareSkinning(model);

	// Prepare animation data
	animationObjects = prepareAnimation(model);


    // Create and compile our GLSL program from the shaders
    programID = LoadShadersFromFile("../final_project/model.vert", "../final_project/model.frag");
    if (programID == 0) {
        std::cerr << "Failed to load shaders." << std::endl;
    }

    // Get a handle for GLSL variables
    mvpMatrixID = glGetUniformLocation(programID, "MVP");
    modelMatrixID = glGetUniformLocation(programID, "Model");
    textureID = glGetUniformLocation(programID, "textureSampler");
    lightPositionID = glGetUniformLocation(programID, "lightPosition");
    lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
    lightSpaceMatrixID = glGetUniformLocation(programID, "lightSpaceMatrix");
	spotlightDirID = glGetUniformLocation(programID, "spotlightDir");
	hasSkinningID = glGetUniformLocation(programID, "hasSkinning");
    shadowMapID = glGetUniformLocation(programID, "shadowMap");
    timeLocation = glGetUniformLocation(programID, "u_time");
	jointMatricesID = glGetUniformLocation(programID, "jointMatrix");
}
unsigned int Model::getIndex(const tinygltf::Model& model,const tinygltf::Accessor& accessor, size_t index){
	const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
	const tinygltf::Buffer& buffer =model.buffers[view.buffer];
	const unsigned char* data = buffer.data.data()+ view.byteOffset+ accessor.byteOffset;

	switch (accessor.componentType) {
		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
			return data[index];
		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
			return reinterpret_cast<const uint16_t*>(data)[index];
		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
			return reinterpret_cast<const uint32_t*>(data)[index];
		default:
			throw std::runtime_error("Unsupported index component type");
	}
}

void Model::bindMesh(std::vector<PrimitiveObject> &primitiveObjects,
				tinygltf::Model &model, tinygltf::Mesh &mesh, RayTracedMirror& mirror) {

	std::map<int, GLuint> vbos;
	for (size_t i = 0; i < model.bufferViews.size(); ++i) {
		const tinygltf::BufferView &bufferView = model.bufferViews[i];

		int target = bufferView.target;

		if (bufferView.target == 0) {
			continue;
		}

		const tinygltf::Buffer &buffer = model.buffers[bufferView.buffer];
		GLuint vbo;
		glGenBuffers(1, &vbo);
		glBindBuffer(target, vbo);
		glBufferData(target, bufferView.byteLength,
					&buffer.data.at(0) + bufferView.byteOffset, GL_STATIC_DRAW);

		vbos[i] = vbo;
	}

	// Each mesh can contain several primitives (or parts), each we need to
	// bind to an OpenGL vertex array object
	std::cout << "Mesh primitives: " << mesh.primitives.size() << std::endl;
	for (size_t i = 0; i < mesh.primitives.size(); ++i) {

		tinygltf::Primitive primitive = mesh.primitives[i];
		tinygltf::Accessor indexAccessor = model.accessors[primitive.indices];

		GLuint vao;
		glGenVertexArrays(1, &vao);
		glBindVertexArray(vao);

		for (auto &attrib : primitive.attributes) {
			tinygltf::Accessor accessor = model.accessors[attrib.second];
			int byteStride =
				accessor.ByteStride(model.bufferViews[accessor.bufferView]);
			glBindBuffer(GL_ARRAY_BUFFER, vbos[accessor.bufferView]);

			int size = 1;
			if (accessor.type != TINYGLTF_TYPE_SCALAR) {
				size = accessor.type;
			}

			// Set the vaa index according to the buffer in the vertex shader.
			int vaa = -1;
			std::cout << "Attrib: " << attrib.first << std::endl;
			if (attrib.first.compare("POSITION") == 0) vaa = 0;
			if (attrib.first.compare("TEXCOORD_0") == 0) vaa = 1;
			if (attrib.first.compare("NORMAL") == 0) vaa = 2;
			if (attrib.first.compare("JOINTS_0") == 0) vaa = 3;
			if (attrib.first.compare("WEIGHTS_0") == 0) vaa = 4;
			if (vaa > -1) {
				glEnableVertexAttribArray(vaa);
				if (vaa==3)
					glVertexAttribIPointer(vaa, size, accessor.componentType,
										byteStride, BUFFER_OFFSET(accessor.byteOffset));
				else
					glVertexAttribPointer(vaa, size, accessor.componentType,
									accessor.normalized ? GL_TRUE : GL_FALSE,
									byteStride, BUFFER_OFFSET(accessor.byteOffset));
			} else {
				std::cout << "vaa missing: " << attrib.first << std::endl;
			}

		}

		// Texture mapping
		GLuint texid=0;
		int primitiveRayTraceTexIndex = -1;
		if (model.textures.size() > 0) {
			// Use material's baseColor
			int baseColourIndex =0;
			if ((model.materials.size() > 0 ) && primitive.material>=0) { //primitve.material can be -1
				tinygltf::Material &material = model.materials[primitive.material];

				int textureIndexGL = material.pbrMetallicRoughness.baseColorTexture.index;
				if (textureIndexGL >=0) {
					// index can be -1 if not found
					baseColourIndex= textureIndexGL;
				}
			}
			tinygltf::Texture &tex = model.textures[baseColourIndex];

			if (tex.source > -1) {
				// Load image from file
				tinygltf::Image &image = model.images[tex.source];

				glGenTextures(1, &texid);
				glBindTexture(GL_TEXTURE_2D, texid);

				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
				//glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

				GLenum format = GL_RGBA;
				if (image.component == 1) {
					format = GL_RED;
				} else if (image.component == 2) {
					format = GL_RG;
				} else if (image.component == 3) {
					format = GL_RGB;
				} else {
					// Unsupported format
				}

				GLenum type = GL_UNSIGNED_BYTE;
				if (image.bits == 8) {
					// As is GL_UNSIGNED_BYTE
				} else if (image.bits == 16) {
					type = GL_UNSIGNED_SHORT;
				} else {
					// Unsupported type
				}

				// Load image to OpenGL texture buffer
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, format, type, &image.image.at(0));

				if ( image.width > 0 && image.height > 0 && !image.image.empty()) {
					CPUTexture cpuTex;
					cpuTex.width = image.width;
					cpuTex.height = image.height;
					int channels = image.component > 0 ? image.component : 4;
					cpuTex.pixels.resize(static_cast<size_t>(image.width) * image.height * 3);

					for (int p = 0; p < image.width * image.height; ++p) {
						size_t src = static_cast<size_t>(p) * channels;
						size_t dst = static_cast<size_t>(p) * 3;
						cpuTex.pixels[dst + 0] = src + 0 < image.image.size() ? image.image[src + 0] : 0;
						cpuTex.pixels[dst + 1] = (channels >= 2 && src + 1 < image.image.size()) ? image.image[src + 1] : cpuTex.pixels[dst + 0];
						cpuTex.pixels[dst + 2] = (channels >= 3 && src + 2 < image.image.size()) ? image.image[src + 2] : cpuTex.pixels[dst + 0];
					}

					mirror.textures.push_back(std::move(cpuTex));
					primitiveRayTraceTexIndex = static_cast<int>(mirror.textures.size() - 1);
				}

				// Mipmapping
				//glGenerateMipmap(GL_TEXTURE_2D);
			}
		}

		// Record VAO for later use
		PrimitiveObject primitiveObject;
		primitiveObject.vao = vao;
		primitiveObject.vbos = vbos;
		primitiveObject.textureID = texid;
		primitiveObject.rayTraceTextureIndex = primitiveRayTraceTexIndex;
		primitiveObjects.push_back(primitiveObject);

		glBindVertexArray(0);
	}
}
void Model::bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
						tinygltf::Model &model,tinygltf::Node &node,RayTracedMirror& mirror) {

		// Bind buffers for the current mesh at the node
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			bindMesh(primitiveObjects, model, model.meshes[node.mesh], mirror);
		}

		// Recursive into children nodes
		for (size_t i = 0; i < node.children.size(); i++) {
			assert((node.children[i] >= 0) && (node.children[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[node.children[i]],mirror);
		}

	}

	std::vector<Model::PrimitiveObject> Model::bindModel(tinygltf::Model &model,RayTracedMirror& mirror) {
		std::vector<PrimitiveObject> primitiveObjects;
		if (model.scenes.empty()) return primitiveObjects;
		int sceneIndex = model.defaultScene;
		if (sceneIndex < 0 || sceneIndex >= static_cast<int>(model.scenes.size())) {
			sceneIndex = 0;
		}
		const tinygltf::Scene &scene = model.scenes[sceneIndex];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			assert((scene.nodes[i] >= 0) && (scene.nodes[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]],mirror);
		}

		return primitiveObjects;
	}

	void Model::drawMesh(const std::vector<PrimitiveObject> &primitiveObjects,
				tinygltf::Model &model, tinygltf::Mesh &mesh) {

		for (size_t i = 0; i < mesh.primitives.size(); ++i)
		{
			GLuint vao = primitiveObjects[i].vao;
			std::map<int, GLuint> vbos = primitiveObjects[i].vbos;

			glBindVertexArray(vao);
			//bind pigeon texture to 0
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, primitiveObjects[i].textureID);

			tinygltf::Primitive primitive = mesh.primitives[i];
			tinygltf::Accessor indexAccessor = model.accessors[primitive.indices];

			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vbos.at(indexAccessor.bufferView));

			glDrawElements(primitive.mode, indexAccessor.count,
						indexAccessor.componentType,
						BUFFER_OFFSET(indexAccessor.byteOffset));

			glBindVertexArray(0);
		}
	}

	void Model::drawModelNodes(const std::vector<PrimitiveObject>& primitiveObjects,
						tinygltf::Model &model, tinygltf::Node &node) {
		// Draw the mesh at the node, and recursively do so for children nodes
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			drawMesh(primitiveObjects, model, model.meshes[node.mesh]);
		}
		for (size_t i = 0; i < node.children.size(); i++) {
			drawModelNodes(primitiveObjects, model, model.nodes[node.children[i]]);
		}
	}
	void Model::drawModel(const std::vector<PrimitiveObject>& primitiveObjects,
				tinygltf::Model &model) {
		if (model.scenes.empty()) return;
		int sceneIndex = model.defaultScene;
		if (sceneIndex < 0 || sceneIndex >= static_cast<int>(model.scenes.size())) {
			sceneIndex = 0;
		}
		// Draw all nodes
		const tinygltf::Scene &scene = model.scenes[sceneIndex];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			drawModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}
	}

	void Model::render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix,
		GLuint shadowMapTexture, float time, glm::vec3 spotlightDir) {
		glUseProgram(programID);

		// Set camera
		glm::mat4 mvp = cameraMatrix*modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);
		if (!skinObjects.empty() && !skinObjects[0].jointMatrices.empty()) {
			glUniformMatrix4fv(jointMatricesID, skinObjects[0].jointMatrices.size(), GL_FALSE, glm::value_ptr(skinObjects[0].jointMatrices[0]));
		} else {
			glm::mat4 identity(1.0f);
			glUniformMatrix4fv(jointMatricesID, 1, GL_FALSE, glm::value_ptr(identity));
		}
		// Set light data
		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);
		glUniform3fv(spotlightDirID, 1, &spotlightDir[0]);
		glUniformMatrix4fv(lightSpaceMatrixID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);

		// Pigeon texture to 0
		//glActiveTexture(GL_TEXTURE0);
		glUniform1i(textureID,0);
		// apply skinning to model
		glUniform1i(hasSkinningID, !skinObjects.empty());

		// ShadowMap texture to 1
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, shadowMapTexture);
		glUniform1i(shadowMapID, 1);
		glUniform1f(timeLocation, time);

		// Draw the GLTF model
		drawModel(primitiveObjects, model);
	}

void Model::calculateMinY(tinygltf::Model& model, tinygltf::Node& node,
	const glm::mat4& parentTransform,float& minY){
	// Apply this node's transformation
	glm::mat4 nodeTransform = parentTransform * getNodeTransform(node);

	// Check every mesh attached to this node
	if (node.mesh >= 0 && node.mesh < model.meshes.size()) {
		const tinygltf::Mesh& mesh = model.meshes[node.mesh];
		for (const auto& primitive : mesh.primitives) {
			auto it = primitive.attributes.find("POSITION");
			if (it == primitive.attributes.end()) continue;

			const tinygltf::Accessor& accessor = model.accessors[it->second];

			// Check every actual vertex
			for (size_t i = 0; i < accessor.count; i++) {
				glm::vec3 position = getPosition(model, accessor, i);
				glm::vec4 transformedPosition = nodeTransform * glm::vec4(position, 1.0f);
				minY = std::min(minY, transformedPosition.y);
			}
		}
	}

	// check child nodes
	for (int childIndex : node.children) {
		calculateMinY(model,model.nodes[childIndex],nodeTransform,minY);
	}
}

	/**
	 * Function to know what the minimum value of y is so that i can position it on the ground
	 * by mutliplying the scale and getting the negative value as the center is (0,0,0)
	 * this will be the new center as it's the exact height of the lower part of the model
	 * so the feet will be right on the ground, hopefully :)
	 * @return minimum value of y
	 */
	float Model::getModelMinY() {
		float minY = std::numeric_limits<float>::max();

		for (const auto &mesh : model.meshes) {
			for (const auto &primitive : mesh.primitives) {
				auto it = primitive.attributes.find("POSITION");
				if (it != primitive.attributes.end()) {//check it eexists for thsi primitve
					const auto &accessor = model.accessors[it->second];
					if (!accessor.minValues.empty()) {
						// minX, minY, minZ -< get index 1
						if (accessor.minValues[1] < minY) {
							minY = accessor.minValues[1];
						}
					}
				}
			}
		}
		return minY>=0 ? 0.0f : (minY != std::numeric_limits<float>::max()) ? minY : 0.0f;
	}

/**
 * applies LBS skinning done in model.vert and returns the new position of the position
 * @param position current position of the vertex
 * @param joints
 * @param weights
 * @param jointMatrices
 * @param modelMatrix
 * @return new position of the vertex after skinning
 */
glm::vec3 skinVertex(const glm::vec3& position,const glm::ivec4& joints,const glm::vec4& weights,
                     const std::vector<glm::mat4>& jointMatrices, const glm::mat4& modelMatrix) {
	glm::mat4 skinMatrix(0.0f);
	// LBS calculation
	for (int i = 0; i < 4; ++i) skinMatrix += weights[i] * jointMatrices[joints[i]];
	glm::vec4 skinnedPosition = skinMatrix * glm::vec4(position, 1.0f);
	glm::vec4 worldPosition = modelMatrix * skinnedPosition;
	return glm::vec3(worldPosition);
}
void Model::extractMeshFromTinyGLTF(const tinygltf::Model& gltfModel, const tinygltf::Mesh& mesh,const glm::mat4& worldTransform,
    const std::vector<glm::mat4>& jointMatrices, int defaultTextureIndex,
    std::vector<Triangle>& targetTriangles){
    for (size_t i=0; i< mesh.primitives.size(); i++) {
    	const auto& primitive = mesh.primitives[i];
        if (primitive.mode != TINYGLTF_MODE_TRIANGLES && primitive.mode != -1) continue;
        // vertex positions
        auto posIt = primitive.attributes.find("POSITION");
        if (posIt == primitive.attributes.end()) continue;

    	const auto& posAccessor = gltfModel.accessors[posIt->second];
        std::vector<float> positions;
        positions.reserve(posAccessor.count * 3);

    	// Get bone indices and weights
    	auto jointIt = primitive.attributes.find("JOINTS_0");
    	auto weightIt = primitive.attributes.find("WEIGHTS_0");
    	bool hasSkinning = (jointIt != primitive.attributes.end() && weightIt != primitive.attributes.end() && !jointMatrices.empty());
    	const unsigned char* jointsData = nullptr;
    	const unsigned char* weightsData = nullptr;
    	int jointsStride = 0;
    	int weightsStride = 0;
    	const tinygltf::Accessor* jointsAccessor = nullptr;
    	const tinygltf::Accessor* weightsAccessor = nullptr;

    	if (hasSkinning) {
    		jointsAccessor = &gltfModel.accessors[jointIt->second];
    		weightsAccessor = &gltfModel.accessors[weightIt->second];
    		const auto& jointsView = gltfModel.bufferViews[jointsAccessor->bufferView];
    		const auto& weightsView = gltfModel.bufferViews[weightsAccessor->bufferView];
    		const auto& jointsBuffer = gltfModel.buffers[jointsView.buffer];
    		const auto& weightsBuffer = gltfModel.buffers[weightsView.buffer];

    		jointsData = jointsBuffer.data.data() + jointsView.byteOffset + jointsAccessor->byteOffset;
    		weightsData = weightsBuffer.data.data() + weightsView.byteOffset + weightsAccessor->byteOffset;
    		jointsStride = jointsAccessor->ByteStride(jointsView);
    		weightsStride = weightsAccessor->ByteStride(weightsView);
    	}

        for (size_t i = 0; i < posAccessor.count; ++i) {
            glm::vec3 p = getPosition(gltfModel, posAccessor, i);

        	glm::vec3 world(0.0f);

            if (hasSkinning) {
                const unsigned char* jp = jointsData + i * jointsStride;
                const unsigned char* wp = weightsData + i * weightsStride;
                glm::ivec4 joints(0);
                glm::vec4 weights(0.0f);

                if (jointsAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                    uint16_t values[4];
                    std::memcpy(values, jp, sizeof(values));
                    joints = glm::ivec4(values[0], values[1], values[2], values[3]);
                } else if (jointsAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                    uint8_t values[4];
                    std::memcpy(values, jp, sizeof(values));
                    joints = glm::ivec4(values[0], values[1], values[2], values[3]);
                }

                if (weightsAccessor->componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
                    float values[4];
                    std::memcpy(values, wp, sizeof(values));
                    weights = glm::vec4(values[0], values[1], values[2], values[3]);
                } else if (weightsAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                    uint8_t values[4];
                    std::memcpy(values, wp, sizeof(values));
                    weights = glm::vec4(values[0], values[1], values[2], values[3]) / 255.0f;
                } else if (weightsAccessor->componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                    uint16_t values[4];
                    std::memcpy(values, wp, sizeof(values));
                    weights = glm::vec4(values[0], values[1], values[2], values[3]) / 65535.0f;
                }

                world = skinVertex(p, joints, weights, jointMatrices, worldTransform);
            } else {
                // Static model / unskinned vertex transformation
                glm::vec4 worldPos = worldTransform * glm::vec4(p, 1.0f);
                world = glm::vec3(worldPos);
            }
        	positions.push_back(world.x); positions.push_back(world.y);positions.push_back(world.z);
        }
        // texture coordinates
        std::vector<float> uvs(posAccessor.count * 2, 0.0f);
    	auto uvIt = primitive.attributes.find("TEXCOORD_0");
        if (uvIt != primitive.attributes.end()) {
            const auto& uvAccessor =gltfModel.accessors[uvIt->second];
            size_t uvCount = std::min(static_cast<size_t>(posAccessor.count),static_cast<size_t>(uvAccessor.count));

            for (size_t i = 0; i < uvCount; ++i) {
                glm::vec2 uv =getTexCoord(gltfModel, uvAccessor, i);
                uvs[i * 2] = uv.x; uvs[i * 2 + 1] = uv.y;
            }
        }
        std::vector<unsigned int> indices; // triangle indices
        if (primitive.indices >= 0) {
            const auto& indexAccessor = gltfModel.accessors[primitive.indices];
            indices.reserve(indexAccessor.count);
            for (size_t i = 0; i < indexAccessor.count; ++i) {
                indices.push_back(getIndex(gltfModel, indexAccessor, i));
            }
        }
        else { // if no index buffer
            indices.reserve(posAccessor.count);
            for (size_t i = 0; i < posAccessor.count; ++i) {
                indices.push_back(static_cast<unsigned int>(i));
            }
        }

        // Resolve material texture to glTF image index
        int textureIndex = defaultTextureIndex;
    	if (i < primitiveObjects.size() && primitiveObjects[i].rayTraceTextureIndex >= 0) {
    		textureIndex = primitiveObjects[i].rayTraceTextureIndex;
    	} else if (primitive.material >= 0 && primitive.material < static_cast<int>(gltfModel.materials.size())) {
    		const auto& material = gltfModel.materials[primitive.material];
    		int gltfTextureIndex = material.pbrMetallicRoughness.baseColorTexture.index;
    		if (gltfTextureIndex >= 0 && gltfTextureIndex < static_cast<int>(gltfModel.textures.size())) {
    			textureIndex = gltfTextureIndex;
    		}
    	}
 /*       if (primitive.material >= 0 &&primitive.material < static_cast<int>(gltfModel.materials.size())) {
        	const auto& material = gltfModel.materials[primitive.material];
        	int gltfTextureIndex = material.pbrMetallicRoughness.baseColorTexture.index;
            if (gltfTextureIndex >= 0 && gltfTextureIndex < static_cast<int>(gltfModel.textures.size())) {
                textureIndex = defaultTextureIndex;
            }
        }*/
        // add to ray-tracing triangles
        addMeshToRayTracer(positions,uvs,indices,textureIndex,DIFF,targetTriangles);
    }
}
void Model::buildRayTracingGeometry(const glm::mat4& modelMatrix, std::vector<Triangle>& targetTriangles){
	if (model.scenes.empty()) return;
	int sceneIndex = model.defaultScene;
	if (sceneIndex < 0 ||sceneIndex >= static_cast<int>(model.scenes.size())) sceneIndex = 0;
	const tinygltf::Scene& scene = model.scenes[sceneIndex];

	// visit recursively nodes in the scene
	std::function<void(int, const glm::mat4&)> visitNode;
	visitNode = [&](int nodeIndex, const glm::mat4& parentTransform) {
		if (nodeIndex < 0 ||nodeIndex >= static_cast<int>(model.nodes.size())) return;
		const tinygltf::Node& node = model.nodes[nodeIndex];
		glm::mat4 nodeWorldTransform = parentTransform * getNodeTransform(node);
		// extract mesh
		if (node.mesh >= 0 && node.mesh < static_cast<int>(model.meshes.size())) {
			std::vector<glm::mat4> jointMatrices;
			if (node.skin >= 0 && node.skin < static_cast<int>(skinObjects.size())) {
				jointMatrices = skinObjects[node.skin].jointMatrices;
			}
			extractMeshFromTinyGLTF(model, model.meshes[node.mesh], modelMatrix * nodeWorldTransform, jointMatrices, -1,targetTriangles);
		}
		for (int childIndex : node.children)
			visitNode(childIndex, nodeWorldTransform);
	};
	for (int rootNode : scene.nodes)
		visitNode(rootNode, glm::mat4(1.0f));
}