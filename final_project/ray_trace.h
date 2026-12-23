//
// Created by Martha Blum on 27/11/2026.
//
#pragma once
#include <iostream>

#include "glad/gl.h"
#include <glm/glm.hpp>
#include <vector>
#include <algorithm>

extern glm::vec3 lightIntensity;
extern glm::vec3 lightPosition;
extern glm::vec3 eye_center;


struct Vec {        // Usage: time ./smallpt 5000 && xv image.ppm
	double x, y, z;                  // position, also color (r,g,b)
	Vec(double x_=0, double y_=0, double z_=0): x(x_),y(y_),z(z_) {}
	Vec(const glm::vec3& v): x(v.x), y(v.y), z(v.z) {}
	Vec operator+(const Vec &b) const { return Vec(x+b.x,y+b.y,z+b.z); }
	Vec operator-(const Vec &b) const { return Vec(x-b.x,y-b.y,z-b.z); }
	Vec operator*(double b) const { return Vec(x*b,y*b,z*b); }
	Vec operator/(const Vec& b) const { return Vec(x/b.x,y/b.y,z/b.z); }
	Vec mult(const Vec &b) const { return Vec(x*b.x,y*b.y,z*b.z); }
	Vec& norm(){ return *this = *this * (1/sqrt(x*x+y*y+z*z)); } //divide by it's length
	double dot(const Vec &b) const { return x*b.x+y*b.y+z*b.z; } // cross:
	double length()const { return sqrt(x*x + y*y + z*z); }
	Vec operator%(const Vec&b) const{return Vec(y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x);}
};
inline std::ostream& operator<<(std::ostream& os, const Vec& v) {
	os<<"Vec("<<v.x<<", "<<v.y<<", "<<v.z<<")";
	return os;
}

struct Ray {
    Vec o, d;
    Ray(Vec origin, Vec direction)
        : o(origin), d(direction) {}
};

enum Refl_t {DIFF,SPEC,REFR};

struct Material {
	Refl_t refl = DIFF;
	Vec emission = Vec(0, 0, 0);
	Vec colour = Vec(0.7, 0.7, 0.7);
	int textureIndex = -1; // -1 means no texture

	//------ Constructor -------//
	Material(Refl_t r, Vec e, Vec c, int texIndex) :
	refl(r), emission(e), colour(c), textureIndex(texIndex) {}
};
 struct Triangle {
	Vec p0, p1, p2;
 	Vec normal;
 	Vec uv0, uv1, uv2;
 	Material material;

 	//------ Constructors -------//
 	Triangle(Vec a, Vec b, Vec c_, Vec t0, Vec t1, Vec t2, const Material& mat)
		: p0(a), p1(b), p2(c_), uv0(t0), uv1(t1), uv2(t2), material(mat) {
 		Vec edge1 = p1 - p0;
 		Vec edge2 = p2 - p0;
 		normal = (edge1 % edge2).norm();
 	}
 	//untextured constructor
 	Triangle(Vec a, Vec b, Vec c_, const Material& mat)
		: p0(a), p1(b), p2(c_), uv0(0,0), uv1(0,0), uv2(0,0), material(mat) {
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
 	double intersect(const Ray& ray,double& outU,double& outV) const ;
 	Vec getUV(double u, double v) const;
 };

struct Sphere {
    double rad;
    Vec p, e, c;
    Refl_t refl;

    Sphere(double radius,Vec position,Vec emission,Vec colour,Refl_t material)
        : rad(radius), p(position),
          e(emission), c(colour), refl(material) {}

    double intersect(const Ray& ray) const ;
};
struct BVHPrimitive {
	int triangleIndex;
	int type; // 1 = static triangle, 2 = model triangle
};

struct BVHNode {
	Vec boundsMin; // Range of coords inside this node (inclodes children)
	Vec boundsMax;

	int left=-1 ;
	int right= -1;

	uint firstTriIdx = 0;
	uint count = 0;

	bool isLeaf() const { return left == -1 && right == -1;}
};

bool intersect(const Ray& ray,double& t, int& id, int& type);
inline double clamp(double x) {return x < 0 ? 0 : x > 1 ? 1 : x;}
inline int toInt(double x) {return int(pow(clamp(x), 1.0 / 2.2) * 255 + 0.5);}
inline double smoothstep(double edge0, double edge1, double x) {
	double t = clamp((x - edge0) / (edge1 - edge0));
	return t * t * (3.0 - 2.0 * t);
}

struct Mirror {
        Vec p0, p1, p2, p3;
        Vec center;
        Vec normal;
        Vec u, v;

        double width;
        double height;
    	int textureWidth = 80;
    	int textureHeight = 80;
    	GLuint textureID;
    	std::vector<float> pixelBuffer;

        Mirror(Vec a, Vec b, Vec c, Vec d)
            : p0(a), p1(b), p2(c), p3(d) {
            center = (p0 + p1 + p2 + p3) * 0.25;
            u = (p1 - p0).norm();
            v = (p3 - p0).norm();
            normal = (u % v).norm();
            width = (p1 - p0).dot(u);
            height = (p3 - p0).dot(v);
        }

	void setPoints(const glm::vec3& m0, const glm::vec3& m1, const glm::vec3& m2, const glm::vec3& m3) {
        	p0 = Vec(m0.x, m0.y, m0.z);
        	p1 = Vec(m1.x, m1.y, m1.z);
        	p2 = Vec(m2.x, m2.y, m2.z);
        	p3 = Vec(m3.x, m3.y, m3.z);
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
    	void initialise() ;
    };
inline std::ostream& operator<<(std::ostream& os, const Mirror& m) {
	os<<"Mirror("<<m.p0<<", "<<m.p1<<", "<<m.p2<<", "<<m.p3<<")";
	return os;
}

struct CPUTexture {
	int width;
	int height;
	std::vector<unsigned char> pixels;
};

struct RayTracedMirror {
    std::vector<Triangle> triangles;
    std::vector<Triangle> modelTriangles;
    std::vector<Mirror> mirrors;
	std::vector<Sphere> spheres;
	std::vector<CPUTexture> textures;
	// BVH data
	std::vector<BVHPrimitive> bvhPrimitives;
	std::vector<BVHNode> bvhNodes;

	int buildBVHRecursive(int start, int end);
	void buildBVH();
	bool intersectBVH(const Ray& ray, double& closestT, int& hitID,int& hitType, double& outU, double& outV, double maxDist = 1500.0f) const;

	//------- Setters -------//
	void setMirrors(const std::vector<Mirror>& newMirrors) {mirrors=newMirrors;}
	void setTriangles(const std::vector<Triangle>& newTriangles){triangles=newTriangles;}
	void setModelTriangles(const std::vector<Triangle>& newTriangles){modelTriangles=newTriangles;}
	void setSpheres(const std::vector<Sphere>& newSpherees){spheres=newSpherees;}
	void addMirror(const Mirror& mirror){mirrors.push_back(mirror);}
	void addTriangle(const Triangle& triangle){triangles.push_back(triangle);}
	void addModelTriangle(const Triangle& triangle){modelTriangles.push_back(triangle);}
	void addSphere(const Sphere& sphere){spheres.push_back(sphere);}

    bool intersect(const Ray& ray,double& t, int& id, int& type, double& outU, double& outV) ;
    Vec radiance(const Ray& r, int depth, unsigned short* Xi, const glm::vec3& spotlightDir) ;

    void initialise() {
    	buildBVH();
        for (Mirror& m: mirrors) m.initialise();
    }

	Vec sampleTexture(int textureIndex, const Vec& uv) const;
    void updateLight() ;

    void updateMirrorReflection(Mirror& mirror, const glm::vec3& spotlightDir) ;

	void updateReflection(const glm::vec3& spotlightDir) {
	    for (Mirror &m: mirrors) updateMirrorReflection(m,spotlightDir);
    }

    void cleanup() {
    	for (Mirror& m : mirrors)
		 glDeleteTextures(1, &m.textureID);
    }
};
void addMeshToRayTracer(
	const std::vector<float>& positions,
	const std::vector<float>& uvs,
	const std::vector<unsigned int>& indices,
	int textureIndex,
	Refl_t reflectionType,
	std::vector<Triangle>& targetTriangles) ;