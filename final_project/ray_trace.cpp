//
// Created by Martha Blum on 25/11/2026.
//

#include <ray_trace.h>



/** ray triangle intersection for the models and
 *
 * @param ray
 * @param outU
 * @param outV
 * @return 0 if the ray and triangle don't intersect, or if the intersection point is outside of the triangle boundaries
 */
double Triangle::intersect(const Ray& ray,double& outU,double& outV) const {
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



double clamp(double x) {return x < 0 ? 0 : x > 1 ? 1 : x;}
int toInt(double x) {return int(pow(clamp(x), 1.0 / 2.2) * 255 + 0.5);}


double Sphere::intersect(const Ray& ray) const {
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




void Mirror::initialise() {
    pixelBuffer.assign(textureWidth * textureHeight * 3, 0.0f); //multiply by 3 for RGB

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


bool RayTracedMirror::intersect(const Ray& ray,double& t, int& id, int& type) {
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
Vec RayTracedMirror::radiance(const Ray& r, int depth, unsigned short* Xi) {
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

void RayTracedMirror::updateLight(const glm::vec3& lightPosition, const glm::vec3& lightIntensity) {
    spheres[0].p = Vec(lightPosition.x,lightPosition.y,lightPosition.z);
    double scale = 0.005;
    spheres[0].e = Vec(lightIntensity.x * scale,lightIntensity.y * scale,lightIntensity.z * scale);
}

void RayTracedMirror::updateMirrorReflection(Mirror& mirror, const glm::vec3& eye_center) {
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


            float oldColour= mirror.pixelBuffer[idx];
            mirror.pixelBuffer[idx] = oldColour * 0.7f + finalColour.r * 0.3f;
            oldColour= mirror.pixelBuffer[idx+1];
            mirror.pixelBuffer[idx+1] = oldColour * 0.7f + finalColour.g * 0.3f;
            oldColour= mirror.pixelBuffer[idx+2];
            mirror.pixelBuffer[idx+2] = oldColour * 0.7f + finalColour.b * 0.3f;
            //mirror.pixelBuffer[idx] = finalColour;
        }
    }

    glBindTexture(GL_TEXTURE_2D, mirror.textureID);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // fix row alignement for rgb buffer
    glTexSubImage2D(
        GL_TEXTURE_2D, 0, 0, 0,
        mirror.textureWidth, mirror.textureHeight,
        GL_RGB, GL_FLOAT,
        mirror.pixelBuffer.data()
    );
    glBindTexture(GL_TEXTURE_2D, 0);
}
