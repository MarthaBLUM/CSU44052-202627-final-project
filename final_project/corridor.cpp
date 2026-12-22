//
// Created by Martha Blum on 22/12/2026.
//

#include "corridor.h"


namespace CorridorSpace {
	float normaliseAngle(float angle) {
		float a = std::fmod(angle, 360.0f);
		if (a < 0.0f) a += 360.0f;
		return a;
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

void Corridor::worldSegments() {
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
	glm::vec3 Corridor::getForward(double angleDegrees) {
		double rad = glm::radians(angleDegrees);
		return {sin(rad), 0.0f, -cos(rad)};
	}
	std::vector<glm::vec3> Corridor::createInitialSegments(RayTracedMirror& mirror){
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
			segment.snakePos.y= NO_SNAKEY;
			if (rand()%4 == 0) {
				segment.snakePos = chooseSpionPos(segment.position);
				res.push_back(segment.snakePos);
			}
		}
		mirror.setMirrors(mirrors);
		mirror.setTriangles(getRayTracePlanes());
		return res;
	}

	void Corridor::uploadBuffersToGPU() {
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

	void Corridor::computeMirrorCorners(const CorridorSegment& segment, float mirrorSide,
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

	void Corridor::writeMirrorVertices(const CorridorSegment& segment, float mirrorSide, size_t mirrorIdx) {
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

	void Corridor::addMirror(std::vector<GLfloat> mirrorVertices, const float offset) {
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

	void Corridor::addSection(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, SectionType type) {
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

	void Corridor::writeSegmentVertices( CorridorSegment segment, size_t offset, bool backward,float angleChange) {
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
				std::cout<<"Writing BACK WALL"<<std::endl;
				writeQuad(1,localFloorTL, localFloorTR, localCeilTL, localCeilTR);
		}
		if (segment.mirrorIdx>=0){
			if (segment.angleChange==0.0f){
				addRightWall = rand()%2 == 0;
			}
			writeMirrorVertices(segment, addRightWall ? 1 : -1,segment.mirrorIdx);
		}
	}

	void Corridor::appendMirrorForSegment(const CorridorSegment& segment, const float mirrorSide) {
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
	void Corridor::addCorridorSegment(CorridorSegment& segment, int ct) {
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

	void Corridor::writeSegmentColliders(size_t segIdx) {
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
	bool Corridor::chooseNextStep(const glm::vec3& basePos, float baseAngleDegrees, float stepSign,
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
	glm::vec3 Corridor::chooseSpionPos(glm::vec3 currentPos) {
		return {
			currentPos.x+ (rand()%2 == 0 ? -SEGMENT_LENGTH/2.0f*0.8f : SEGMENT_LENGTH/2.0f*0.8f),
			currentPos.y,
			currentPos.z+ (rand()%2 == 0 ? -SEGMENT_LENGTH/2.0f*0.8f : SEGMENT_LENGTH/2.0f*0.8f),
		};
	}

	SegmentResult Corridor::recycleSegments () {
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
				curr.snakePos.y=NO_SNAKEY;
				if (rand()%4 == 0) {
					curr.snakePos = chooseSpionPos(curr.position);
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
				curr.snakePos.y=NO_SNAKEY;
				if (rand()%4 == 0) {
					curr.snakePos = chooseSpionPos(curr.position);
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
	std::vector<Triangle> Corridor::getRayTracePlanes() const {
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

	std::vector<glm::vec3> Corridor::initialise(RayTracedMirror& mirror) {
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

	void Corridor::render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time, glm::vec3 spotlightDir) {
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

	void Corridor::cleanup() {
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
