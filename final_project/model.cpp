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
void Model::initialize(const std::string& modelName, std::vector<Triangle>& rayTriangles, const glm::mat4& modelMatrix ) {
    // Modify your path if needed
    std::string path = "../final_project/model/" + modelName + "/result.gltf";
    if (!loadModel(model, path.c_str())) { return; }

    // Prepare buffers for rendering
    primitiveObjects = bindModel(model, rayTriangles, modelMatrix);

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
    shadowMapID = glGetUniformLocation(programID, "shadowMap");
    timeLocation = glGetUniformLocation(programID, "u_time");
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
				tinygltf::Model &model, tinygltf::Mesh &mesh,
				std::vector<Triangle>& rayTriangles,
				const glm::mat4& modelMatrix) {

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

				// TODO: Remember to set the vaa index according to
				// the buffer in the vertex shader.
				int vaa = -1;
				std::cout << "Attrib: " << attrib.first << std::endl;
				if (attrib.first.compare("POSITION") == 0) vaa = 0;
				if (attrib.first.compare("TEXCOORD_0") == 0) vaa = 1;
				//I added normal attribute to my models with blender app that computed them
				// use it for shadows
				if (attrib.first.compare("NORMAL") == 0) vaa = 2;
				if (vaa > -1) {
					glEnableVertexAttribArray(vaa);
					glVertexAttribPointer(vaa, size, accessor.componentType,
										accessor.normalized ? GL_TRUE : GL_FALSE,
										byteStride, BUFFER_OFFSET(accessor.byteOffset));
				} else {
					std::cout << "vaa missing: " << attrib.first << std::endl;
				}

			}

			// Texture mapping
			GLuint texid=0;
			if (model.textures.size() > 0) {
				// FIXME: Use material's baseColor
				int baseColourIndex =0;
				if ((model.materials.size() > 0 ) && primitive.material>=0) { //primitve.material can be -1
					tinygltf::Material &material = model.materials[primitive.material];
					if (material.pbrMetallicRoughness.baseColorTexture.index >=0) // index can be -1 if not found
						baseColourIndex= material.pbrMetallicRoughness.baseColorTexture.index;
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

					std::cout << "Image components: " << image.component << std::endl;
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

					// Mipmapping
					//glGenerateMipmap(GL_TEXTURE_2D);

				}
			}


			// Record VAO for later use
			PrimitiveObject primitiveObject;
			primitiveObject.vao = vao;
			primitiveObject.vbos = vbos;
			primitiveObject.textureID = texid;
			primitiveObjects.push_back(primitiveObject);

			if (primitive.mode!= TINYGLTF_MODE_TRIANGLES) continue;
			auto position = primitive.attributes.find("POSITION");
			if (position == primitive.attributes.end())continue;
			const tinygltf::Accessor accessor=model.accessors[position->second];
			for (size_t j=0; j+2<indexAccessor.count; j+=3) {
				unsigned int i0 = getIndex(model, indexAccessor, j);
				unsigned int i1 = getIndex(model, indexAccessor, j + 1);
				unsigned int i2 = getIndex(model, indexAccessor, j + 2);

				// Read vertex positions
				glm::vec3 p0 = getPosition(model, accessor, i0);
				glm::vec3 p1 = getPosition(model, accessor, i1);
				glm::vec3 p2 = getPosition(model, accessor, i2);

				// Transform vertices into world coordinates
				glm::vec4 wp0 = modelMatrix * glm::vec4(p0, 1.0f);
				glm::vec4 wp1 = modelMatrix * glm::vec4(p1, 1.0f);
				glm::vec4 wp2 = modelMatrix * glm::vec4(p2, 1.0f);

				Vec a(wp0.x, wp0.y, wp0.z); Vec b(wp1.x, wp1.y, wp1.z); Vec c(wp2.x, wp2.y, wp2.z);

				// Add triangle to ray tracing geometry
				rayTriangles.emplace_back(a, b, c,DIFF,Vec(0, 0, 0),Vec(1, 1, 1));
			}
			glBindVertexArray(0);
		}
	}
void Model::bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
						tinygltf::Model &model,tinygltf::Node &node,
						std::vector<Triangle>& rayTriangles, const glm::mat4& modelMatrix) {
		// Bind buffers for the current mesh at the node
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			bindMesh(primitiveObjects, model, model.meshes[node.mesh], rayTriangles, modelMatrix);
		}

		// Recursive into children nodes
		for (size_t i = 0; i < node.children.size(); i++) {
			assert((node.children[i] >= 0) && (node.children[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[node.children[i]], rayTriangles, modelMatrix);
		}
	}

	std::vector<Model::PrimitiveObject> Model::bindModel(tinygltf::Model &model,
                        std::vector<Triangle>& rayTriangle, const glm::mat4& modelMatrix) {
		std::vector<PrimitiveObject> primitiveObjects;

		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			assert((scene.nodes[i] >= 0) && (scene.nodes[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]], rayTriangle, modelMatrix);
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
		// Draw all nodes
		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			drawModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}
	}

	void Model::render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time,
		const glm::vec3& lightPosition, const glm::vec3& lightIntensity) {
		glUseProgram(programID);
	std::cout << "model ligth instensity[0]"<<lightIntensity[0]<< std::endl;
	std::cout << "model ligth postion[0]"<<lightPosition[0]<< std::endl;

		// Set camera
		glm::mat4 mvp = cameraMatrix*modelMatrix;
		glUniformMatrix4fv(mvpMatrixID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelMatrixID, 1, GL_FALSE, &modelMatrix[0][0]);
		// Set light data
		glUniform3fv(lightPositionID, 1, &lightPosition[0]);
		glUniform3fv(lightIntensityID, 1, &lightIntensity[0]);
		glUniformMatrix4fv(lightSpaceMatrixID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);

		// Pigeon texture to 0
		//glActiveTexture(GL_TEXTURE0);
		glUniform1i(textureID,0);

		// ShadowMap texture to 1
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, shadowMapTexture);
		glUniform1i(shadowMapID, 1);
		glUniform1f(timeLocation, time);

		// Draw the GLTF model
		drawModel(primitiveObjects, model);
	}

	/**
	 * Function to know what the minimum value of y is so that i can position it on the ground
	 * by mutliplying the scale and getting the negative value as the center is (0,0,0)
	 * this will be the new center as it's the exact height of the lower part of the model
	 * so the feet will be right on the ground, hopefully :)
	 * @return minimum value of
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
		return (minY != std::numeric_limits<float>::max()) ? minY : 0.0f;
	}
