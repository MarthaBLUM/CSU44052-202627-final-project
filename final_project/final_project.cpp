#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/string_cast.hpp>

// GLTF model loader
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
// #define TINYGLTF_NOEXCEPTION // optional. disable exception handling.
#include <tiny_gltf.h>

#include <render/shader.h>

#include <vector>
#include <iostream>
#include <iomanip>
#define _USE_MATH_DEFINES
#include <math.h>

#define BUFFER_OFFSET(i) ((char *)NULL + (i))

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static bool updateMirror = true;
static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void cursor_callback(GLFWwindow *window, double xpos, double ypos);

// OpenGL camera view parameters
static glm::vec3 eye_center(0.0f, 400.0f, 200.0f);
static glm::vec3 lookat(0.0f, 150.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 1.0f;
static float zFar = 1500.0f;

// Lighting control
const glm::vec3 wave500(0.0f, 255.0f, 146.0f);
const glm::vec3 wave600(255.0f, 190.0f, 0.0f);
const glm::vec3 wave700(205.0f, 0.0f, 0.0f);
static glm::vec3 lightIntensity = 15.0f * (8.0f * wave500 + 15.6f * wave600 + 18.4f * wave700);
static glm::vec3 lightPosition(0.0f, 500.0f, -600.0f);

// Shadow mapping
static glm::vec3 lightUp(0, 0, 1);
static int shadowMapWidth = 0;
static int shadowMapHeight = 0;

static float depthFoV = 90.f;
static float depthNear = 20.f;
static float depthFar = 1000.f;

// View control
static float viewAzimuth = 89.5f;
static float viewPolar = 20.0f;
static float viewDistance = 150.0f;

// Helper flag and function to save depth maps for debugging
static bool saveDepth = false;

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

void loadNormalBuffer(const GLfloat vertex_buffer[], int vertex_size, GLfloat normal_buffer[]) {
	for (int i = 0; i < vertex_size; i+=4*3) {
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



static GLuint LoadTextureTileBox(const char *texture_file_path) {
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
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, img);
		glGenerateMipmap(GL_TEXTURE_2D);
	} else {
		std::cout << "Failed to load texture " << texture_file_path << std::endl;
	}
	stbi_image_free(img);

	return texture;
}

struct RayTracedMirror {
	struct Vec {        // Usage: time ./smallpt 5000 && xv image.ppm
		double x, y, z;                  // position, also color (r,g,b)
		Vec(double x_=0, double y_=0, double z_=0){ x=x_; y=y_; z=z_; }
		Vec operator+(const Vec &b) const { return Vec(x+b.x,y+b.y,z+b.z); }
		Vec operator-(const Vec &b) const { return Vec(x-b.x,y-b.y,z-b.z); }
		Vec operator*(double b) const { return Vec(x*b,y*b,z*b); }
		Vec mult(const Vec &b) const { return Vec(x*b.x,y*b.y,z*b.z); }
		Vec& norm(){ return *this = *this * (1/sqrt(x*x+y*y+z*z)); } //divide by it's length
		double dot(const Vec &b) const { return x*b.x+y*b.y+z*b.z; } // cross:
		Vec operator%(const Vec&b) const{return Vec(y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x);}
	};

    struct Ray {
        Vec o, d;
        Ray(Vec origin, Vec direction)
            : o(origin), d(direction) {}
    };

    enum Refl_t {DIFF,SPEC,REFR};

    struct Triangle {
        Vec p0, p1, p2;
        Vec normal;
        Vec e, c;
        Refl_t refl;

        Triangle(Vec a, Vec b, Vec c_,Refl_t material,Vec emission,Vec colour)
            : p0(a), p1(b), p2(c_),
              e(emission), c(colour), refl(material) {
            Vec edge1 = p1 - p0;
            Vec edge2 = p2 - p0;
            normal = (edge1 % edge2).norm();
        }

        /** ray triangle intersection for the models and
         *
         * @param ray
         * @param outU
         * @param outV
         * @return 0 if the ray and triangle don't intersect, or if the intersection point is outside of the triangle boundaries
         */
        double intersect(const Ray& ray,double& outU,double& outV) const {
            const double bias = 1e-8;
        	double denom= normal.dot(ray.d);
        	if (fabs(denom)< bias) return 0; //ray and plane are parallel

            Vec edge1 = p1 - p0; //axes of the triangle
            Vec edge2 = p2 - p0;
        /*	double D = -normal.dot(p0); // ray-plane intersection
        	double t = -(normal.dot(ray.o)+ D)/denom;
        	if (t<=bias) return 0; //triangle is behind
        	Vec pHit = ray.o+ ray.d*t;

        	Vec v0p = pHit-p0;
        	Vec Ne = edge1%v0p; // perpendicular to triangle's plane
        	if (normal.dot(Ne)<0) return 0; // pHit is on right side

        	Vec v2v1 = p2-p1;
        	Vec v1p = pHit - p1;
        	Ne = v2v1%v1p;
        	if (normal.dot(Ne) <0) return 0; // pHit is on right side
        	Vec v2v0=p0-p2;
        	Vec v2p=pHit-p2;
        	Ne=v2v0%v2p;
        	if (normal.dot(Ne)<0) return 0; //phit on right side
*/
           Vec h = ray.d % edge2; //perpendicular to ray and edge2
            double a = edge1.dot(h);
            if (fabs(a) < bias) return 0; // ray is parallel, no hit

            double f = 1.0 / a;
            Vec s = ray.o - p0;
            double u = f * s.dot(h);

            if (u < 0 || u > 1) return 0;
            Vec q = s % edge1;
            double v = f * ray.d.dot(q);
            if (v < 0 || u + v > 1) return 0;
            double t = f * edge2.dot(q);
            if (t <= bias) return 0;
        /*	double d00 = edge1.dot(edge1);
        	double d01 = edge1.dot(edge2);
        	double d11 = edge2.dot(edge2);

        	double d20 = v0p.dot(edge1);
        	double d21 = v0p.dot(edge2);

        	double denomUV = d00 * d11 - d01 * d01;

        	if (fabs(denomUV) < bias) return 0;

        	outU = (d11 * d20 - d01 * d21) / denomUV;
        	outV = (d00 * d21 - d01 * d20) / denomUV;
        	if (outU < -bias || outV < -bias || outU + outV > 1.0 + bias)
        		return 0;*/
        	outU=u; outV=v;
            return t;
        }
    };

    struct Sphere {
        double rad;
        Vec p, e, c;
        Refl_t refl;

        Sphere(double radius,Vec position,Vec emission,Vec colour,Refl_t material)
            : rad(radius), p(position),
              e(emission), c(colour), refl(material) {}

        double intersect(const Ray& ray) const {
            Vec op = p - ray.o;
            double b = op.dot(ray.d);
            double det = b*b - op.dot(op) + rad*rad;
            if (det < 0) return 0;
            det = sqrt(det);
            double t = b - det;
            const double bias = 1e-4;

            if (t > bias) return t;
            t = b + det;
            return t > bias ? t : 0;
        }
    };

    struct Mirror {
        Vec p0, p1, p2, p3;
        Vec center;
        Vec normal;
        Vec u, v;

        double width;
        double height;
    	int textureWidth = 64;
    	int textureHeight = 64;
    	GLuint textureID;
    	std::vector<glm::vec3> pixelBuffer;

        Mirror(Vec a, Vec b, Vec c, Vec d)
            : p0(a), p1(b), p2(c), p3(d) {
            center = (p0 + p1 + p2 + p3) * 0.25;
            u = (p1 - p0).norm();
            v = (p3 - p0).norm();
            normal = (u % v).norm();
            width = (p1 - p0).dot(u);
            height = (p3 - p0).dot(v);
        }

        Vec getPoint(double x, double y) const {
            return center+ u * ((x - 0.5) * width)+ v * ((y - 0.5) * height);
        }
    	void initialise() {
        	pixelBuffer.assign(textureWidth * textureHeight, glm::vec3(0.0f));

        	glGenTextures(1, &textureID);
        	glBindTexture(GL_TEXTURE_2D, textureID);

        	glTexImage2D(
				GL_TEXTURE_2D, 0, GL_RGB32F,
				textureWidth, textureHeight, 0,
				GL_RGB, GL_FLOAT, nullptr
			);

        	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        	glBindTexture(GL_TEXTURE_2D, 0);
        	GLenum err;
        	while ((err = glGetError()) != GL_NO_ERROR) {
        		std::cerr << "[OpenGL Error during Mirror Init]: " << err << std::endl;
        	}
        }
    };

    std::vector<Triangle> triangles;
    std::vector<Mirror> mirrors;

    Sphere spheres[1] = {
        Sphere(10,Vec(lightPosition.x, lightPosition.y, lightPosition.z),Vec(),Vec(),DIFF)
    };

    bool intersect(const Ray& ray,double& t, int& id, int& type) {
        const double INF=t = 1e20;
    	int numSpheres = sizeof(spheres)/sizeof(Sphere);
        // Type 0: sphere (light)
        for (int i = 0; i < numSpheres; ++i) {
            double d = spheres[i].intersect(ray);
            if (d > 0 && d < t) {t = d;id = i;type = 0;}
        }
        // Type 1: triangle
        for (int i = 0; i < (int)triangles.size(); ++i) {
            double u, v;
            double d = triangles[i].intersect(ray, u, v);
            if (d > 0 && d < t) {t = d;id = i;type = 1;}
        }
		return t < INF;
    }
    double clamp(double x) {return x < 0 ? 0 : x > 1 ? 1 : x;}
    int toInt(double x) {return int(pow(clamp(x), 1.0 / 2.2) * 255 + 0.5);}

    Vec radiance(const Ray& r, int depth, unsigned short* Xi) {
        double t;
        int id = 0;
        int type = 0;

        if (!intersect(r, t, id, type)) return Vec();
        Vec x = r.o + r.d * t;
        Vec n, f, e;
        Refl_t refl;

        if (type == 0) { //sphere type
            const Sphere& obj = spheres[id];
            n = (x - obj.p).norm();
            f = obj.c;
            e = obj.e;
            refl = obj.refl;
        } else { // Triangle type
            const Triangle& obj = triangles[id];
            n = obj.normal;
            f = obj.c;
            e = obj.e;
            refl = obj.refl;
        }
        Vec nl = n.dot(r.d) < 0 ? n : n * -1;
        double p = f.x > f.y && f.x > f.z ? f.x : f.y > f.z ? f.y : f.z;

        if (++depth > 5) {
            if (erand48(Xi) < p) f = f * (1.0 / p);
            else return e;
        }
        if (refl == DIFF) {// Diffuse reflection
            double r1 = 2 * M_PI * erand48(Xi);
            double r2 = erand48(Xi);
            double r2s = sqrt(r2);
            Vec w = nl;
            Vec u = ((fabs(w.x) > 0.1 ? Vec(0,1) : Vec(1,0,0)) % w).norm();
            Vec v = w % u;
            Vec d = (u * cos(r1) * r2s + v * sin(r1) * r2s + w * sqrt(1-r2)).norm();
        	//tmp
        	Vec toLight = spheres[0].p - x;
        	double dist2 = toLight.dot(toLight);
        	double dist = sqrt(dist2);
        	Vec wi = toLight * (1.0 / dist);
        	double cosSurface = std::max(0.0, nl.dot(wi));
        	bool blocked = false;
        	Ray shadowRay(x + nl * 0.05, wi);

        	for (const Triangle& tri : triangles) {
        		double u, v;
        		double hit = tri.intersect(shadowRay, u, v);
        		if (hit > 1e-4 && hit < dist - 1e-4) {blocked = true; break;}
        	}
        	Vec direct;
        	if (!blocked && cosSurface > 0.0) {
        		double attenuation = 100.0 / dist2;
        		direct = spheres[0].e * (cosSurface * attenuation);
        	}
        	return e + direct.mult(f) + f.mult(radiance(Ray(x+nl*0.01, d), depth, Xi));
        }
        if (refl == SPEC) { // Specular reflection
            Vec d = r.d - n * 2 * n.dot(r.d);
            return e + f.mult(radiance(Ray(x+nl*0.01,d), depth, Xi));
        }
        // Refraction
        Ray reflRay(x, r.d - n * 2 * n.dot(r.d));
        bool into = n.dot(nl) > 0;
        double nc = 1;
        double nt = 1.5;
        double nnt = into ? nc/nt : nt/nc;
        double ddn = r.d.dot(nl);
        double cos2t;
        if ((cos2t = 1 - nnt*nnt*(1-ddn*ddn)) < 0) return e + f.mult(radiance(reflRay, depth, Xi));

        Vec tdir = (r.d*nnt -n*((into ? 1 : -1)*(ddn*nnt + sqrt(cos2t)))).norm();

        double a = nt - nc;
        double b = nt + nc;

        double R0 = a*a/(b*b);
        double c = 1 - (into ? -ddn : tdir.dot(n));

        double Re = R0 + (1-R0)*c*c*c*c*c;
        double Tr = 1-Re;
        double P = 0.25 + 0.5*Re;
        double RP = Re/P;
        double TP = Tr/(1-P);

        if (depth > 2) return e + f.mult(erand48(Xi) < P ? radiance(reflRay, depth, Xi)*RP : radiance(Ray(x,tdir), depth, Xi)*TP);

        return e + f.mult(radiance(reflRay, depth, Xi)*Re + radiance(Ray(x,tdir), depth, Xi)*Tr);
    }

    void initialise() {
        for (Mirror& m: mirrors) m.initialise();
    }

    void updateLight() {
        spheres[0].p = Vec(
            lightPosition.x,
            lightPosition.y,
            lightPosition.z
        );

        double scale = 0.005;
        spheres[0].e = Vec(
            lightIntensity.x * scale,
            lightIntensity.y * scale,
            lightIntensity.z * scale
        );
    }

    void updateMirrorReflection(Mirror& mirror) {
        Vec camOrigin(eye_center.x,eye_center.y,eye_center.z);
    	const int samples=16;

        #pragma omp parallel for schedule(dynamic, 4)
        for (int y = 0; y < mirror.textureHeight; ++y) {
            for (int x = 0; x < mirror.textureWidth; ++x) {
                int idx = y * mirror.textureWidth + x;
                Vec accumColor;
            	unsigned short Xi[3] = {
            		(unsigned short)(idx * 127 + 17),
					(unsigned short)(idx * 73 + 31),
					(unsigned short)(idx * 199 + 47)
				};
                for (int s = 0; s < samples; ++s) {
                    double xn = (x + erand48(Xi)) / mirror.textureWidth;
                    double yn = (y + erand48(Xi)) / mirror.textureHeight;
                    Vec pixelWorldPos = mirror.getPoint(xn, yn);
                    Vec incomingDir = (pixelWorldPos - camOrigin).norm();
					Vec N = mirror.normal;
                	if (N.dot(camOrigin - pixelWorldPos)<0) N=N*-1;
                    Vec reflectedDir = (incomingDir - N * (2.0 * incomingDir.dot(N))).norm();
                	Vec rayOrigin = pixelWorldPos +N * 0.01;
                    Ray reflectedRay(rayOrigin, reflectedDir);
                    accumColor = accumColor + radiance(reflectedRay, 0, Xi);
                }

            	Vec avgColour = accumColor *(1.0/samples);
            	glm::vec3 finalColour = glm::vec3(pow(clamp(avgColour.x), 1/2.2), pow(clamp(avgColour.y), 1/2.2), pow(clamp(avgColour.z), 1/2.2));
            //	glm::vec3 finalColour = glm::vec3(pow(clamp(accumColor.x), 1/2.2), pow(clamp(accumColor.y), 1/2.2), pow(clamp(accumColor.z), 1/2.2));


            	glm::vec3 oldColour = mirror.pixelBuffer[idx];
            	mirror.pixelBuffer[idx] = oldColour * 0.7f + finalColour * 0.3f;
            	//mirror.pixelBuffer[idx] = finalColour;
            }
        }

        glBindTexture(GL_TEXTURE_2D, mirror.textureID);

        glTexSubImage2D(
            GL_TEXTURE_2D, 0, 0, 0,
            mirror.textureWidth, mirror.textureHeight,
            GL_RGB, GL_FLOAT,
            mirror.pixelBuffer.data()
        );
        glBindTexture(GL_TEXTURE_2D, 0);
    }
	void updateReflection() {
	    for (Mirror &m: mirrors) updateMirrorReflection(m);
    }

    void cleanup() {
    	for (Mirror& m : mirrors)
		 glDeleteTextures(1, &m.textureID);
    }
};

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

	std::vector<RayTracedMirror::Mirror> mirrors;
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
	GLuint lightSpaceMatrixID;
	GLuint shadowMapID;
	GLuint programID;
	GLuint timeLocationID;
	GLuint isMirrorID;

	const float FLOOR_Y= 0.0f;
	const float CEILING_Y=550.0f;

	void extendCorridor(float zMin, float zMax) {
		bool addMirror = (rand() % 2 != 0);
		addCorridorSegment(zMin, zMax, addMirror);

		combined_indices.clear();
		combined_indices.insert(combined_indices.end(), floor_indices.begin(), floor_indices.end());
		combined_indices.insert(combined_indices.end(), ceiling_indices.begin(), ceiling_indices.end());
		combined_indices.insert(combined_indices.end(), wall_indices.begin(), wall_indices.end());
		combined_indices.insert(combined_indices.end(), mirror_indices.begin(), mirror_indices.end());

		normal_buffer_data.resize(vertex_buffer_data.size());
		loadNormalBuffer(vertex_buffer_data.data(), vertex_buffer_data.size(), normal_buffer_data.data());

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

		glGenBuffers(1, &mirrorVertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, mirror_vertex_buffer_data.size() * sizeof(GLfloat), mirror_vertex_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &mirrorUvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorUvBufferID);
		glBufferData(GL_ARRAY_BUFFER, mirror_uv_buffer_data.size() * sizeof(GLfloat), mirror_uv_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &mirrorIndexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mirrorIndexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, mirror_indices.size() * sizeof(GLuint), mirror_indices.data(), GL_STATIC_DRAW);
	}

	void addMirror(float xLeft, float xRight, float zMin, float zMax) {
		float wallX = (rand() % 2 == 0) ? (xLeft + 2.0f) : (xRight - 2.0f);
		unsigned int mirrorBaseIndex = mirror_vertex_buffer_data.size() / 3;

		std::vector<GLfloat> mirrorVertices = {
			wallX, 100.0f, zMax - 50.0f,
			wallX, 100.0f, zMin + 50.0f,
			wallX, 450.0f, zMin + 50.0f,
			wallX, 450.0f, zMax - 50.0f
		};
		mirror_vertex_buffer_data.insert(mirror_vertex_buffer_data.end(), mirrorVertices.begin(), mirrorVertices.end());

		std::vector<GLfloat> mirrorUVs = { 0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f };
		mirror_uv_buffer_data.insert(mirror_uv_buffer_data.end(), mirrorUVs.begin(), mirrorUVs.end());

		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 1);mirror_indices.push_back(mirrorBaseIndex + 2);
		mirror_indices.push_back(mirrorBaseIndex + 0);mirror_indices.push_back(mirrorBaseIndex + 2);mirror_indices.push_back(mirrorBaseIndex + 3);

		mirrors.emplace_back(
			RayTracedMirror::Vec(wallX, 100.0f, zMax - 50.0f),
			RayTracedMirror::Vec(wallX, 100.0f, zMin + 50.0f),
			RayTracedMirror::Vec(wallX, 450.0f, zMin + 50.0f),
			RayTracedMirror::Vec(wallX, 450.0f, zMax - 50.0f)
		);
	}
	enum SectionType {WALL, CEILING, FLOOR};

	void addSection(float xLeft, float xRight, float floor, float ceiling, float zMin, float zMax, SectionType type) {
		unsigned int baseIndex = vertex_buffer_data.size()/3;
		std::vector<GLfloat> wallVertices = {
			xLeft, floor, zMin,// Bottom-left
			xLeft, floor, zMax, // Bottom-right
			xRight,ceiling, zMax, // Top-right
			xRight,ceiling, zMin,// Top-left
		};
		vertex_buffer_data.insert(vertex_buffer_data.end(), wallVertices.begin(), wallVertices.end());
		std::vector<GLfloat> wallUV = {0.0f, 0.0f,  1.0f, 0.0f,  1.0f, 1.0f,  0.0f, 1.0f};
		uv_buffer_data.insert(uv_buffer_data.end(), wallUV.begin(), wallUV.end());
		if (type==WALL) {
			wall_indices.push_back(baseIndex);wall_indices.push_back(baseIndex + 1);wall_indices.push_back(baseIndex + 2);
			wall_indices.push_back(baseIndex);wall_indices.push_back(baseIndex + 2);wall_indices.push_back(baseIndex + 3);
		}else if (type==FLOOR) {
			floor_indices.push_back(baseIndex);floor_indices.push_back(baseIndex + 1);floor_indices.push_back(baseIndex + 2);
			floor_indices.push_back(baseIndex);floor_indices.push_back(baseIndex + 2);floor_indices.push_back(baseIndex + 3);
		}else if (type==CEILING) {
			ceiling_indices.push_back(baseIndex);ceiling_indices.push_back(baseIndex + 1);ceiling_indices.push_back(baseIndex + 2);
			ceiling_indices.push_back(baseIndex);ceiling_indices.push_back(baseIndex + 2);ceiling_indices.push_back(baseIndex + 3);
		}
		for (size_t i = 0; i < 4; ++i) {
			color_buffer_data.push_back(1.0f);
			color_buffer_data.push_back(1.0f);
			color_buffer_data.push_back(1.0f);
		}

	}

	void addCorridorSegment(float zMin, float zMax, bool hasMirror) {
		unsigned int baseIndex = vertex_buffer_data.size() / 3;
		float xLeft=-278.0f;
		float xRight = 278.0f;
		float floor=0.0f;
		float ceiling= 548.8f;
		addSection(xLeft,xRight,floor,floor,zMin,zMax, FLOOR); //floor
		addSection(xLeft,xRight,ceiling,ceiling,zMax,zMin, CEILING); //ceiling
		addSection(xLeft,xLeft,floor,ceiling,zMax,zMin, WALL); //left wall
		addSection(xRight,xRight,floor,ceiling,zMin,zMax, WALL); //right wall

		if (hasMirror) addMirror(xLeft,xRight, zMin,zMax);
	}

	std::vector<RayTracedMirror::Triangle> getRayTracePlanes() const {
        std::vector<RayTracedMirror::Triangle> triangles;
        for (int i = 0; i < vertex_buffer_data.size() / 12; i++) {
            int offset = i * 12; // 4 vertices * 3 coordinates
            RayTracedMirror::Vec p1(vertex_buffer_data[offset], vertex_buffer_data[offset+1], vertex_buffer_data[offset+2]);
            RayTracedMirror::Vec p2(vertex_buffer_data[offset+3], vertex_buffer_data[offset+4], vertex_buffer_data[offset+5]);
            RayTracedMirror::Vec p3(vertex_buffer_data[offset+6], vertex_buffer_data[offset+7], vertex_buffer_data[offset+8]);
            RayTracedMirror::Vec p4(vertex_buffer_data[offset+9], vertex_buffer_data[offset+10], vertex_buffer_data[offset+11]);
            RayTracedMirror::Refl_t refl = RayTracedMirror::DIFF;
        	RayTracedMirror::Vec colour = RayTracedMirror::Vec(0.7, 0.7, 0.7);

        	triangles.push_back(RayTracedMirror::Triangle(p1, p2, p3, refl, RayTracedMirror::Vec(), colour));
            triangles.push_back(RayTracedMirror::Triangle(p1, p3, p4, refl, RayTracedMirror::Vec(), colour));
        }
		for (int i = 0; i < mirror_vertex_buffer_data.size() / 12; i++) {
			int offset = i * 12; // 4 vertices * 3 coordinates
			RayTracedMirror::Vec p1(mirror_vertex_buffer_data[offset], mirror_vertex_buffer_data[offset+1], mirror_vertex_buffer_data[offset+2]);
			RayTracedMirror::Vec p2(mirror_vertex_buffer_data[offset+3], mirror_vertex_buffer_data[offset+4], mirror_vertex_buffer_data[offset+5]);
			RayTracedMirror::Vec p3(mirror_vertex_buffer_data[offset+6], mirror_vertex_buffer_data[offset+7], mirror_vertex_buffer_data[offset+8]);
			RayTracedMirror::Vec p4(mirror_vertex_buffer_data[offset+9], mirror_vertex_buffer_data[offset+10], mirror_vertex_buffer_data[offset+11]);
			RayTracedMirror::Refl_t refl = RayTracedMirror::SPEC;
            RayTracedMirror::Vec colour = RayTracedMirror::Vec(1, 1, 1);

			triangles.push_back(RayTracedMirror::Triangle(p1, p2, p3, refl, RayTracedMirror::Vec(), colour));
			triangles.push_back(RayTracedMirror::Triangle(p1, p3, p4, refl, RayTracedMirror::Vec(), colour));
		}
        return triangles;
    }

	void initialize() {
		addSection(-278.0f, 278.0f, FLOOR_Y, CEILING_Y, 300.0f, 300.0f, WALL);
		for (float z = 300.0f; z > -900.0f; z -= 300.0f) {
			bool addMirror= z==300.0f ? true :  rand()%2!=0;
			addCorridorSegment(z - 500.0f, z, addMirror);
		}
		addSection(-278.0f, 278.0f, FLOOR_Y, CEILING_Y, -900.0f, -900.0f, WALL);
		combined_indices.insert(combined_indices.end(), floor_indices.begin(), floor_indices.end());
		combined_indices.insert(combined_indices.end(), ceiling_indices.begin(), ceiling_indices.end());
		combined_indices.insert(combined_indices.end(), wall_indices.begin(), wall_indices.end());
		combined_indices.insert(combined_indices.end(), mirror_indices.begin(), mirror_indices.end());

		// Create a vertex array object
		glGenVertexArrays(1, &vertexArrayID);
		glBindVertexArray(vertexArrayID);

		glGenBuffers(1, &vertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, vertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, vertex_buffer_data.size() * sizeof(GLfloat), vertex_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &uvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, uvBufferID);
		glBufferData(GL_ARRAY_BUFFER, uv_buffer_data.size() * sizeof(GLfloat), uv_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &colorBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, colorBufferID);
		glBufferData(GL_ARRAY_BUFFER, color_buffer_data.size() * sizeof(GLfloat), color_buffer_data.data(), GL_STATIC_DRAW);

		// Create a vertex buffer object to store the vertex normals
		normal_buffer_data.resize(vertex_buffer_data.size());
		loadNormalBuffer(vertex_buffer_data.data(), vertex_buffer_data.size(), normal_buffer_data.data());

		glGenBuffers(1, &normalBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, normalBufferID);
		glBufferData(GL_ARRAY_BUFFER, normal_buffer_data.size()*sizeof(GLfloat), normal_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &indexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, combined_indices.size()* sizeof(GLuint), combined_indices.data(), GL_STATIC_DRAW);

		// Add these lines to initialize the mirror buffers on startup:
		glGenBuffers(1, &mirrorVertexBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
		glBufferData(GL_ARRAY_BUFFER, mirror_vertex_buffer_data.size() * sizeof(GLfloat), mirror_vertex_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &mirrorUvBufferID);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorUvBufferID);
		glBufferData(GL_ARRAY_BUFFER, mirror_uv_buffer_data.size() * sizeof(GLfloat), mirror_uv_buffer_data.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &mirrorIndexBufferID);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mirrorIndexBufferID);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, mirror_indices.size() * sizeof(GLuint), mirror_indices.data(), GL_STATIC_DRAW);

		// Create and compile our GLSL program from the shaders
		programID = LoadShadersFromFile("../final_project/box.vert", "../final_project/box.frag");
		if (programID == 0)
		{
			std::cerr << "Failed to load shaders." << std::endl;
		}
		// load textures
		wallTextureID = LoadTextureTileBox("../final_project/wall.jpeg");
		floorTextureID = LoadTextureTileBox("../final_project/floor.jpg");
		ceilingTextureID = LoadTextureTileBox("../final_project/ceiling.jpg");

		// Get a handle for our "MVP" uniform
		mvpMatrixID = glGetUniformLocation(programID, "MVP");
		modelMatrixID = glGetUniformLocation(programID, "Model");
		textureSamplerID = glGetUniformLocation(programID, "textureSampler");
		lightPositionID = glGetUniformLocation(programID, "lightPosition");
		lightIntensityID = glGetUniformLocation(programID, "lightIntensity");
		lightSpaceMatrixID = glGetUniformLocation(programID, "lightSpaceMatrix");
		shadowMapID = glGetUniformLocation(programID, "shadowMap");
		timeLocationID = glGetUniformLocation(programID, "u_time");
		isMirrorID = glGetUniformLocation(programID, "isMirror");
	}

	void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, GLuint mirrorTextureID, float time) {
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
		glDisable(GL_CULL_FACE);
		glDisableVertexAttribArray(1);
		glDisableVertexAttribArray(3);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorVertexBufferID);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
		glBindBuffer(GL_ARRAY_BUFFER, mirrorUvBufferID);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, 0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mirrorIndexBufferID);
		// Loop through each generated mirror and draw its specific triangles with its unique texture
		for (size_t i = 0; i < mirrors.size(); ++i) {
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

	void addModelToRayTracer(std::vector<RayTracedMirror::Triangle>& triangles,
		const std::vector<float>& vertices, const std::vector<unsigned int>& indices) {
		for (size_t i=0; i<indices.size(); i+=3) {
			unsigned int i0 = indices[i] * 3;
			unsigned int i1 = indices[i + 1] * 3;
			unsigned int i2 = indices[i + 2] * 3;

			RayTracedMirror::Vec v0(vertices[i0],     vertices[i0 + 1],     vertices[i0 + 2]);
			RayTracedMirror::Vec v1(vertices[i1],     vertices[i1 + 1],     vertices[i1 + 2]);
			RayTracedMirror::Vec v2(vertices[i2],     vertices[i2 + 1],     vertices[i2 + 2]);

			RayTracedMirror::Vec colour = RayTracedMirror::Vec(0.7, 0.7, 0.7);
			triangles.push_back(RayTracedMirror::Triangle(v0, v1, v2, RayTracedMirror::DIFF, RayTracedMirror::Vec(), colour));
		}
	}

	bool loadModel(tinygltf::Model &model, const char *filename) {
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

		if (!res)
			std::cout << "Failed to load glTF: " << filename << std::endl;
		else
			std::cout << "Loaded glTF: " << filename << std::endl;

		return res;
	}

	void initialize(const std::string& modelName) {
		// Modify your path if needed
		std::string path = "../final_project/model/" + modelName + "/result.gltf";
		if (!loadModel(model, path.c_str())) {
			return;
		}

		// Prepare buffers for rendering
		primitiveObjects = bindModel(model);

		// Create and compile our GLSL program from the shaders
		programID = LoadShadersFromFile("../final_project/model.vert", "../final_project/model.frag");
		if (programID == 0)
		{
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

	void bindMesh(std::vector<PrimitiveObject> &primitiveObjects,
				tinygltf::Model &model, tinygltf::Mesh &mesh) {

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

			glBindVertexArray(0);
		}
	}

	void bindModelNodes(std::vector<PrimitiveObject> &primitiveObjects,
						tinygltf::Model &model,
						tinygltf::Node &node) {
		// Bind buffers for the current mesh at the node
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			bindMesh(primitiveObjects, model, model.meshes[node.mesh]);
		}

		// Recursive into children nodes
		for (size_t i = 0; i < node.children.size(); i++) {
			assert((node.children[i] >= 0) && (node.children[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[node.children[i]]);
		}
	}

	std::vector<PrimitiveObject> bindModel(tinygltf::Model &model) {
		std::vector<PrimitiveObject> primitiveObjects;

		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			assert((scene.nodes[i] >= 0) && (scene.nodes[i] < model.nodes.size()));
			bindModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}

		return primitiveObjects;
	}

	void drawMesh(const std::vector<PrimitiveObject> &primitiveObjects,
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

	void drawModelNodes(const std::vector<PrimitiveObject>& primitiveObjects,
						tinygltf::Model &model, tinygltf::Node &node) {
		// Draw the mesh at the node, and recursively do so for children nodes
		if ((node.mesh >= 0) && (node.mesh < model.meshes.size())) {
			drawMesh(primitiveObjects, model, model.meshes[node.mesh]);
		}
		for (size_t i = 0; i < node.children.size(); i++) {
			drawModelNodes(primitiveObjects, model, model.nodes[node.children[i]]);
		}
	}
	void drawModel(const std::vector<PrimitiveObject>& primitiveObjects,
				tinygltf::Model &model) {
		// Draw all nodes
		const tinygltf::Scene &scene = model.scenes[model.defaultScene];
		for (size_t i = 0; i < scene.nodes.size(); ++i) {
			drawModelNodes(primitiveObjects, model, model.nodes[scene.nodes[i]]);
		}
	}

	void render(glm::mat4 cameraMatrix, glm::mat4 modelMatrix, glm::mat4 lightSpaceMatrix, GLuint shadowMapTexture, float time) {
		glUseProgram(programID);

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
	float getModelMinY() {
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

	void cleanup() {
		glDeleteProgram(programID);
	}
};


struct ShadowMap {
	GLuint fbo;
	GLuint texture;

	GLuint shadowModelID;
	GLuint shadowProgramID;
	GLuint shadowLightSpaceID;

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
		shadowLightSpaceID =
			glGetUniformLocation(shadowProgramID, "lightSpaceMatrix");
	}

	void initialize(const glm::mat4& lightSpaceMatrix) {
		glViewport(0, 0, width, height);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glClear( GL_DEPTH_BUFFER_BIT);

		glUseProgram(shadowProgramID);
		glUniformMatrix4fv(shadowLightSpaceID, 1, GL_FALSE, &lightSpaceMatrix[0][0]);
	}

	void renderShadow(GLuint vao, GLuint vertexBuffer, GLuint indexBuffer, GLuint indexCount,const glm::mat4& modelMatrix) {
		glUniformMatrix4fv(shadowModelID, 1, GL_FALSE, &modelMatrix[0][0]);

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
	void renderModelShadow( const glm::mat4& modelMatrix, const Model model) {
		glUniformMatrix4fv(shadowModelID, 1, GL_FALSE, &modelMatrix[0][0]);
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
			int posIndex =primitive.attributes["POSITION"];
			tinygltf::Accessor posAccessor = gltfModel.accessors[posIndex];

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


void updateCameraPos() {
	float azimuth = glm::radians(viewAzimuth);
	float polar = glm::radians(viewPolar);
	float rCos = viewDistance * cos(polar);

	eye_center.x = lookat.x + rCos * cos(azimuth);
	eye_center.y = lookat.y + viewDistance * sin(polar);
	eye_center.z = lookat.z + rCos * sin(azimuth);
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
	Corridor corridors;
	corridors.initialize();

	RayTracedMirror mirror;
	mirror.triangles = corridors.getRayTracePlanes();
	mirror.mirrors = corridors.mirrors;
	mirror.initialise();
	corridors.mirrors = mirror.mirrors;
	std::cout << "[DEBUG] Total mirrors initialized: " << mirror.mirrors.size() << std::endl;
	for (size_t i = 0; i < mirror.mirrors.size(); ++i) {
		std::cout << "  - Mirror " << i
				  << " | Texture ID: " << mirror.mirrors[i].textureID
				  << " | Center: (" << mirror.mirrors[i].center.x
				  << ", " << mirror.mirrors[i].center.y
				  << ", " << mirror.mirrors[i].center.z << ")" << std::endl;
	}

	//Model pigeon
	Model spion;
	spion.initialize("spion");
	Model cowboy_pigeon;
	cowboy_pigeon.initialize("cowboy_pigeon");


	ShadowMap shadowMap(shadowMapWidth, shadowMapHeight);

	// Camera setup
    glm::mat4 viewMatrix, projectionMatrix;
	projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / windowHeight, zNear, zFar);

	// Set eye location
    updateCameraPos();

	// for mock cowboy_pgieon animation
	float cowboy_pigeonCurrY = 190.0f;
	bool incrY = false;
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
		glm::mat4 lightView = glm::lookAt(lightPosition, glm::vec3(0.0f, 0.0f, 0.0f), lightUp);
		glm::mat4 lightSpaceMatrix = lightProjection * lightView;

		glm::mat4 birdBoxModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 0.0f));

		float spionMinY = spion.getModelMinY();
		float spionScale = 0.8f;
		float spionPosY = -(spionMinY * spionScale);
		glm::mat4 spionModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(-70.0f, spionPosY, -280.0f));
		spionModelMatrix = glm::rotate(spionModelMatrix, glm::radians(145.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		spionModelMatrix = glm::rotate(spionModelMatrix, glm::radians(180.0f), glm::vec3(1.0f, 0.0f, 0.0f)); //fix pigeon being upside down
		spionModelMatrix = scale(spionModelMatrix, glm::vec3(spionScale, spionScale, spionScale));



		float cowboy_pigeonScale = 90.0f;
		glm::mat4 cowboy_pigonModelMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(85.0f, cowboy_pigeonCurrY, -350.0f));
		cowboy_pigonModelMatrix = glm::rotate(cowboy_pigonModelMatrix, glm::radians(-35.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		cowboy_pigonModelMatrix = glm::rotate(cowboy_pigonModelMatrix, glm::radians(-15.0f), glm::vec3(1.0f, 0.0f, 0.0f));
		cowboy_pigonModelMatrix = scale(cowboy_pigonModelMatrix, glm::vec3(cowboy_pigeonScale, cowboy_pigeonScale, cowboy_pigeonScale));

		shadowMap.initialize(lightSpaceMatrix);

		shadowMap.renderShadow(corridors.vertexArrayID, corridors.vertexBufferID, corridors.indexBufferID, corridors.combined_indices.size(), birdBoxModelMatrix);
		shadowMap.renderModelShadow(spionModelMatrix, spion);
		shadowMap.renderModelShadow(cowboy_pigonModelMatrix, cowboy_pigeon);

		if (updateMirror) {
			mirror.updateLight();
			mirror.updateReflection();
			updateMirror=false;
		}

		// camera view
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		//glViewport(0, 0, windowWidth, windowHeight);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		// Rendering
		viewMatrix = glm::lookAt(eye_center, lookat, up);

		glm::mat4 vp = projectionMatrix * viewMatrix;
		float time= (float)glfwGetTime();
		corridors.render(vp, birdBoxModelMatrix, lightSpaceMatrix, shadowMap.texture, mirror.mirrors[0].textureID, time);
		spion.render(vp, spionModelMatrix, lightSpaceMatrix, shadowMap.texture, time);
		cowboy_pigeon.render(vp, cowboy_pigonModelMatrix, lightSpaceMatrix, shadowMap.texture, time);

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
	spion.cleanup();
	cowboy_pigeon.cleanup();
	corridors.cleanup();

	// Close OpenGL window and terminate GLFW
	glfwTerminate();

	return 0;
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
		viewPolar = glm::clamp(viewPolar - 1.0f, -80.0f, 80.0f);

	if (key == GLFW_KEY_DOWN &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewPolar = glm::clamp(viewPolar + 1.0f, -80.0f, 80.0f);

	if (key == GLFW_KEY_LEFT &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewAzimuth -= 1.0f;

	if (key == GLFW_KEY_RIGHT &&
		(action == GLFW_REPEAT || action == GLFW_PRESS))
		viewAzimuth += 1.0f;

	if (action== GLFW_PRESS) updateMirror=true;
	updateCameraPos();
	if (key == GLFW_KEY_W && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		lightPosition.z -=lightSpeed;
	}

	if (key == GLFW_KEY_S && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		lightPosition.z += lightSpeed;
	}

	if (key == GLFW_KEY_A && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		lightIntensity.x *= 1.5f;
		lightIntensity.y *= 1.5f;
		lightIntensity.z *= 1.5f;
	}

	if (key == GLFW_KEY_D && (action == GLFW_REPEAT || action == GLFW_PRESS))
	{
		lightIntensity.x /= 1.5f;
		lightIntensity.y /= 1.5f;
		lightIntensity.z /= 1.5f;
	}
/*
	eye_center.x = glm::clamp(eye_center.x, -260.0f, 260.0f);
	eye_center.y = glm::clamp(eye_center.y, 10.0f, 500.0f);   // Keep above floor, below ceiling
	eye_center.z = glm::clamp(eye_center.z, -260.0f, 260.0f);
*/
	if (key == GLFW_KEY_SPACE && (action == GLFW_REPEAT || action == GLFW_PRESS)){
		saveDepth = true;
		updateMirror=false;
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
//	updateMirror=true;

	//std::cout << lightPosition.x << " " << lightPosition.y << " " << lightPosition.z << std::endl;
}