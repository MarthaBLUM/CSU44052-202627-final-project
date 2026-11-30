//
// Created by Martha Blum on 27/11/2026.
//
#pragma once
#include <iostream>

#include "glad/gl.h"
#include <glm/glm.hpp>

extern glm::vec3 lightIntensity;
extern glm::vec3 lightPosition;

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
 	double intersect(const Ray& ray,double& outU,double& outV) const ;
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
bool intersect(const Ray& ray,double& t, int& id, int& type);
double clamp(double x) ;
int toInt(double x) ;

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

        Vec getPoint(double x, double y) const {
            return center+ u * ((x - 0.5) * width)+ v * ((y - 0.5) * height);
        }
    	void initialise() ;
    };

struct RayTracedMirror {
    std::vector<Triangle> triangles;
    std::vector<Mirror> mirrors;
	std::vector<Sphere> spheres;

	void setMirrors(std::vector<Mirror>& newMirrors) {mirrors=newMirrors;}
	void setTriangles(std::vector<Triangle>& newTriangles){triangles=newTriangles;}
	void setSpheres(std::vector<Sphere>& newSpherees){spheres=newSpherees;}
	void addSphere(const Sphere& sphere){spheres.push_back(sphere);}
    bool intersect(const Ray& ray,double& t, int& id, int& type) ;
    Vec radiance(const Ray& r, int depth, unsigned short* Xi) ;

    void initialise() {
        for (Mirror& m: mirrors) m.initialise();
    }

    void updateLight() ;

    void updateMirrorReflection(Mirror& mirror, const glm::vec3& eye_center) ;
	void updateReflection(const glm::vec3& eye_center) {
	    for (Mirror &m: mirrors) updateMirrorReflection(m, eye_center);
    }

    void cleanup() {
    	for (Mirror& m : mirrors)
		 glDeleteTextures(1, &m.textureID);
    }
};