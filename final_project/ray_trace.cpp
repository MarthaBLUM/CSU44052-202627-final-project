//
// Created by Martha Blum on 25/11/2026.
//

#include <ray_trace.h>

/**calculates the centroid of a given triangle
 *
 * @param tri triangle to calculate centroid of
 * @return centroid of the triangle
 */
static Vec triangleCentroid(const Triangle& tri){
    return (tri.p0 + tri.p1 + tri.p2) / 3.0;
}

/** calculates vector containing minimum of each axis of the triangle
 *
 * @param tri
 * @return minimum bounds on each axis
 */
static Vec triangleBoundsMin(const Triangle& tri){
    return Vec(
        std::min({tri.p0.x, tri.p1.x, tri.p2.x}),
        std::min({tri.p0.y, tri.p1.y, tri.p2.y}),
        std::min({tri.p0.z, tri.p1.z, tri.p2.z})
    );
}
/** calculates vector containing maximum of each axis of the triangle
 *
 * @param tri
 * @return maximum bounds on each axis
 */
static Vec triangleBoundsMax(const Triangle& tri){
    return Vec(
        std::max({tri.p0.x, tri.p1.x, tri.p2.x}),
        std::max({tri.p0.y, tri.p1.y, tri.p2.y}),
        std::max({tri.p0.z, tri.p1.z, tri.p2.z})
    );
}

void addMeshToRayTracer(
    const std::vector<float>& positions,
    const std::vector<float>& uvs,
    const std::vector<unsigned int>& indices,
    int textureIndex,
    Refl_t reflectionType,
    std::vector<Triangle>& targetTriangles)
{
    for (size_t i = 0; i < indices.size(); i += 3) {
        unsigned int idx0 = indices[i];
        unsigned int idx1 = indices[i + 1];
        unsigned int idx2 = indices[i + 2];

        Vec p0(positions[idx0 * 3], positions[idx0 * 3 + 1], positions[idx0 * 3 + 2]);
        Vec p1(positions[idx1 * 3], positions[idx1 * 3 + 1], positions[idx1 * 3 + 2]);
        Vec p2(positions[idx2 * 3], positions[idx2 * 3 + 1], positions[idx2 * 3 + 2]);

        Vec uv0(uvs[idx0 * 2], uvs[idx0 * 2 + 1]);
        Vec uv1(uvs[idx1 * 2], uvs[idx1 * 2 + 1]);
        Vec uv2(uvs[idx2 * 2], uvs[idx2 * 2 + 1]);

        // Push both triangles making up the quad/polygon
        Material material{ reflectionType, Vec(0,0,0), Vec(1, 1, 1), textureIndex };   // Specular mirror

        targetTriangles.push_back(Triangle(p0, p1, p2, uv0, uv1, uv2, material ));
    }
}

/** ray triangle intersection using Möller-Trumbore Algorithm
 * updates barycentric coordinates outU and outV
 *
 * @param ray
 * @param outU
 * @param outV
 * @return 0 if the ray and triangle don't intersect, or if the intersection point is outside of the triangle boundaries
 */
double Triangle::intersect(const Ray& ray,double& outU,double& outV) const {
    Vec v0v1 = p1 - p0;
    Vec v0v2 = p2 - p0;
    const double bias = 1e-8;

    Vec pvec = ray.d % v0v2; //perpendicular to ray and edge2
    double det = v0v1.dot(pvec);
    if (det < bias) return 0; // ray is parallel/behind triangle

    double invDet = 1.0 / det;
    Vec tvec = ray.o - p0;
    double u = invDet * tvec.dot(pvec);
    if (u < 0 || u > 1) return 0;

    Vec qvec = tvec % v0v1;
    double v = invDet * ray.d.dot(qvec);
    if (v < 0 || u + v > 1) return 0;

    double t = invDet * v0v2.dot(qvec);
    if (t <= bias) return 0;

    outU=u; outV=v;
    return t;
}

Vec Triangle::getUV(double u, double v) const {
    double w = 1.0 - u - v;
    return uv0 * w +uv1 * u +uv2 * v;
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

Vec RayTracedMirror::sampleTexture(int textureIndex, const Vec& uv) const{
    if (textureIndex < 0 || textureIndex >= (int)textures.size()) {
        return Vec(1, 1, 1);
    }

    const CPUTexture& tex = textures[textureIndex];

    double u = uv.x - floor(uv.x);
    double v = uv.y - floor(uv.y);

    int x = std::min(tex.width - 1,static_cast<int>(u * tex.width)); x = x<0 ? 0 : x;
    int y = std::min(tex.height - 1, static_cast<int>((1.0 - v) * tex.height)); y = y<0 ? 0:y;
    int channels = (tex.width * tex.height > 0) ? static_cast<int>(tex.pixels.size() / (tex.width * tex.height)) : 3;
    int index = (y * tex.width + x) * channels;

    return Vec(
        tex.pixels[index] / 255.0,
        tex.pixels[index + 1] / 255.0,
        tex.pixels[index + 2] / 255.0
    );
}

bool RayTracedMirror::intersect(const Ray& ray,double& t, int& id, int& type, double& outU, double& outV) {
    const double INF=t = 1e20;
    int numSpheres = static_cast<int>(spheres.size());
    // Type 0: sphere (light)
    for (int i = 0; i < numSpheres; ++i) {
        double d = spheres[i].intersect(ray);
        if (d > 0 && d < t) {t = d;id = i;type = 0;}
    }
    intersectBVH(ray,t,id,type,outU,outV);
	return t < INF;
}
Vec RayTracedMirror::radiance(const Ray& r, int depth, unsigned short* Xi) {
    double t;
    int id = 0;
    int type = 0;
    double hitU = 0, hitV = 0;

    if (!intersect(r, t, id, type, hitU, hitV)) return Vec();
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
        const Triangle& obj = (type == 1) ? triangles[id] : modelTriangles[id];
        n = obj.normal;
        e = obj.material.emission;
        refl = obj.material.refl;

        //Interpolate UV coords
        Vec uv = obj.getUV(hitU, hitV);
        // Sample original glTF texture
        f = obj.material.colour.mult(sampleTexture(obj.material.textureIndex, uv));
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
        	double attenuation = 1.0 / dist2;
        	direct = spheres[0].e * (cosSurface * attenuation);
        }
        return e + direct.mult(f);
        //return e + direct.mult(f) + f.mult(radiance(Ray(x+nl*0.01, d), depth, Xi));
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

void RayTracedMirror::updateLight() {
    std::cout << "Update Light was called yay"<<std::endl;
    spheres[0].p = Vec(lightPosition.x,lightPosition.y,lightPosition.z);
    double scale = 1;
    spheres[0].e = Vec(lightIntensity.x * scale,lightIntensity.y * scale,lightIntensity.z * scale);
}

void RayTracedMirror::updateMirrorReflection(Mirror& mirror, const glm::vec3& eye_center) {
    Vec camOrigin(eye_center.x,eye_center.y,eye_center.z);
    const int samples=1;
    std::cout << "Update Mirror Reflection started yay"<<std::endl;

    std::cout << "Starting pixel calculations" << std::endl;
    #pragma omp parallel for schedule(dynamic, 4)
    for (int y = 0; y < mirror.textureHeight; ++y) {
        for (int x = 0; x < mirror.textureWidth; ++x) {
            int idx = (y * mirror.textureWidth + x) * 3;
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
            glm::vec3 finalColour = glm::vec3(pow(clamp(avgColour.x), 1.0/2.2), pow(clamp(avgColour.y), 1.0/2.2), pow(clamp(avgColour.z), 1.0/2.2));

           mirror.pixelBuffer[idx]     = finalColour.r;
            mirror.pixelBuffer[idx + 1] = finalColour.g;
            mirror.pixelBuffer[idx + 2] = finalColour.b;
        /*   float oldColour= mirror.pixelBuffer[idx];
            mirror.pixelBuffer[idx] = oldColour * 0.7f + finalColour.r * 0.3f;
            oldColour= mirror.pixelBuffer[idx+1];
            mirror.pixelBuffer[idx+1] = oldColour * 0.7f + finalColour.g * 0.3f;
            oldColour= mirror.pixelBuffer[idx+2];


            mirror.pixelBuffer[idx+2] = oldColour * 0.7f + finalColour.b * 0.3f;
            //mirror.pixelBuffer[idx] = finalColour;*/
        }
    }

    std::cout << "Finished pixel calculations" << std::endl;

    glBindTexture(GL_TEXTURE_2D, mirror.textureID);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // fix row alignement for rgb buffer

    glTexSubImage2D(
        GL_TEXTURE_2D, 0, 0, 0,
        mirror.textureWidth, mirror.textureHeight,
        GL_RGB, GL_FLOAT,
        mirror.pixelBuffer.data()
    );
    GLenum err = glGetError();

    if (err != GL_NO_ERROR) {
        std::cout << "Texture upload OpenGL error: "
                  << err << std::endl;
    }

    std::cout << "Mirror texture ID: " << mirror.textureID << std::endl;
    std::cout << "Centre pixel RGB: "
              << mirror.pixelBuffer[
                  ((mirror.textureHeight / 2) * mirror.textureWidth
                   + mirror.textureWidth / 2) * 3
              ] << ", "
              << mirror.pixelBuffer[
                  ((mirror.textureHeight / 2) * mirror.textureWidth
                   + mirror.textureWidth / 2) * 3 + 1
              ] << ", "
              << mirror.pixelBuffer[
                  ((mirror.textureHeight / 2) * mirror.textureWidth
                   + mirror.textureWidth / 2) * 3 + 2
              ] << std::endl;
    glBindTexture(GL_TEXTURE_2D, 0);

    std::cout << "Finished updating mirror texture" << std::endl;
}

static bool intersectHelper(const Ray& ray, const Vec& boundsMin, const Vec& boundsMax, double maxT) {
     /*float tx1 = (boundsMin.x - ray.o.x) / ray.d.x, tx2 = (boundsMax.x - ray.o.x) / ray.d.x;
    float tmin = std::min( tx1, tx2 ), tmax = std::max( tx1, tx2 );
    float ty1 = (boundsMin.y - ray.o.y) / ray.d.y, ty2 = (boundsMax.y - ray.o.y) / ray.d.y;
    tmin = std::max( tmin, std::min( ty1, ty2 ) ), tmax = std::min( tmax, std::max( ty1, ty2 ) );
    float tz1 = (boundsMin.z - ray.o.z) / ray.d.z, tz2 = (boundsMax.z - ray.o.z) / ray.d.z;
    tmin = std::max( tmin, std::min( tz1, tz2 ) ), tmax = std::min( tmax, std::max( tz1, tz2 ) );
    return tmax >= tmin && tmin < ray.t && tmax > 0;*/

   double tMin=0.0;
    double tMax=maxT;
    const double origin[3] = {ray.o.x, ray.o.y, ray.o.z};
    const double direction[3] = {ray.d.x, ray.d.y, ray.d.z};
    const double bmin[3] = { boundsMin.x, boundsMin.y, boundsMin.z };
    const double bmax[3] = { boundsMax.x, boundsMax.y, boundsMax.z };
    for (int axis = 0; axis<3; axis++) {
        if (std::abs(direction[axis]) < 1e-6) {
            if (origin[axis]< bmin[axis] || origin[axis]>bmax[axis]) return false;
        } else {
            double invD = 1.0/direction[axis];

            double t0 = (bmin[axis] - origin[axis]) * invD;
            double t1 = (bmax[axis] - origin[axis]) * invD;
            if (t0 > t1) std::swap(t0, t1);

            tMin = std::max(tMin, t0);
            tMax = std::min(tMax, t1);

            if (tMax < tMin) return false;
        }
    }
    return true;
}

void RayTracedMirror::buildBVH(){
    bvhPrimitives.clear();
    bvhNodes.clear();

    // Add static triangles
    for (int i = 0; i < (int)triangles.size(); ++i) {
        bvhPrimitives.push_back({ i, 1 });
    }

    // Add model triangles
    for (int i = 0; i < (int)modelTriangles.size(); ++i) {
        bvhPrimitives.push_back({ i, 2 });
    }

    if (bvhPrimitives.empty()) {
        std::cout << "BVH: No triangles to build." << std::endl;
        return;
    }

    buildBVHRecursive(0, (int)bvhPrimitives.size());

    std::cout << "BVH built with "
              << bvhPrimitives.size() << " triangles and "
              << bvhNodes.size() << " nodes."
              << std::endl;
}

void RayTracedMirror::updateNodeBounds(uint nodeIdx) {
    BVHNode& node = bvhNodes[nodeIdx];
    node.boundsMin = std::numeric_limits<double>::max();
    node.boundsMax = -std::numeric_limits<double>::max();
    auto getMin = [](const Vec& a, const Vec& b) {
        return Vec(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
    };
    auto getMax = [](const Vec& a, const Vec& b) {
        return Vec(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));
    };
    for (uint i = node.firstTriIdx; i<node.firstTriIdx + node.count; i++) {
        const BVHPrimitive& primitive = bvhPrimitives[i];

        const Triangle& leafTri = primitive.type == 1 ? triangles[primitive.triangleIndex] : modelTriangles[primitive.triangleIndex];
        Vec triMin = triangleBoundsMin(leafTri);
        Vec triMax = triangleBoundsMax(leafTri);
        Vec centroid = triangleCentroid(leafTri);
        node.boundsMin = getMin(node.boundsMin, triMin);
        node.boundsMax = getMax(node.boundsMax, triMax);
    }
}
int RayTracedMirror::buildBVHRecursive(int start, int end){
    int nodeIndex = (int)bvhNodes.size();
    bvhNodes.emplace_back();

    Vec boundsMin(
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::max()
    );

    Vec boundsMax(
        -std::numeric_limits<double>::max(),
        -std::numeric_limits<double>::max(),
        -std::numeric_limits<double>::max()
    );

    Vec centroidMin = boundsMin;
    Vec centroidMax = boundsMax;

    // Calculate node and centroid bounds
    for (int i = start; i < end; ++i) {

        const BVHPrimitive& primitive = bvhPrimitives[i];

        const Triangle& tri =
            primitive.type == 1
            ? triangles[primitive.triangleIndex]
            : modelTriangles[primitive.triangleIndex];

        Vec triMin = triangleBoundsMin(tri);
        Vec triMax = triangleBoundsMax(tri);
        Vec centroid = triangleCentroid(tri);

        boundsMin.x = std::min(boundsMin.x, triMin.x);
        boundsMin.y = std::min(boundsMin.y, triMin.y);
        boundsMin.z = std::min(boundsMin.z, triMin.z);

        boundsMax.x = std::max(boundsMax.x, triMax.x);
        boundsMax.y = std::max(boundsMax.y, triMax.y);
        boundsMax.z = std::max(boundsMax.z, triMax.z);

        centroidMin.x = std::min(centroidMin.x, centroid.x);
        centroidMin.y = std::min(centroidMin.y, centroid.y);
        centroidMin.z = std::min(centroidMin.z, centroid.z);

        centroidMax.x = std::max(centroidMax.x, centroid.x);
        centroidMax.y = std::max(centroidMax.y, centroid.y);
        centroidMax.z = std::max(centroidMax.z, centroid.z);
    }

    bvhNodes[nodeIndex].boundsMin = boundsMin;
    bvhNodes[nodeIndex].boundsMax = boundsMax;

    int primitiveCount = end - start;

    // Leaf node
    if (primitiveCount <= 4) {
        bvhNodes[nodeIndex].firstTriIdx = start;
        bvhNodes[nodeIndex].count = primitiveCount;
        return nodeIndex;
    }

    // Find longest centroid axis
    Vec extent = centroidMax - centroidMin;

    int axis = 0;

    if (extent.y > extent.x && extent.y > extent.z)axis = 1;
    else if (extent.z > extent.x && extent.z > extent.y)axis = 2;

    // Split around median centroid
    int middle = start + primitiveCount / 2;

    std::nth_element(
        bvhPrimitives.begin() + start,
        bvhPrimitives.begin() + middle,
        bvhPrimitives.begin() + end,
        [&](const BVHPrimitive& a, const BVHPrimitive& b){
            const Triangle& triA =a.type == 1 ? triangles[a.triangleIndex]: modelTriangles[a.triangleIndex];

            const Triangle& triB = b.type == 1 ? triangles[b.triangleIndex]: modelTriangles[b.triangleIndex];

            Vec ca = triangleCentroid(triA);
            Vec cb = triangleCentroid(triB);

            if (axis == 0) return ca.x < cb.x;
            if (axis == 1) return ca.y < cb.y;
            return ca.z < cb.z;
        }
    );

    // Build children
    int leftChild = buildBVHRecursive(start, middle);
    int rightChild = buildBVHRecursive(middle, end);

    bvhNodes[nodeIndex].left = leftChild;
    bvhNodes[nodeIndex].right = rightChild;

    return nodeIndex;
}

bool RayTracedMirror::intersectBVH(const Ray& ray,double& closestT,int& hitID,int& hitType,double& outU, double& outV){
    if (bvhNodes.empty())return false;

    bool hit = false;

    std::vector<int> stack;
    stack.push_back(0);

    while (!stack.empty()) {
        int nodeIndex = stack.back();
        stack.pop_back();

        const BVHNode& node = bvhNodes[nodeIndex];

        // Skip nodes the ray cannot hit
        if (!intersectHelper(ray,node.boundsMin,node.boundsMax,closestT)) {
            continue;
        }

        if (node.isLeaf()) {
            for (int i = node.firstTriIdx; i < node.firstTriIdx + node.count; ++i) {
                const BVHPrimitive& primitive = bvhPrimitives[i];

                const Triangle& tri =
                    primitive.type == 1
                    ? triangles[primitive.triangleIndex]
                    : modelTriangles[primitive.triangleIndex];

                double u, v;
                double d = tri.intersect(ray, u, v);

                if (d > 0 && d < closestT) {
                    closestT = d;
                    hitID = primitive.triangleIndex;
                    hitType = primitive.type;
                    outU=u; outV=v;
                    hit = true;
                }
            }
        }
        else {
            stack.push_back(node.left);
            stack.push_back(node.right);
        }
    }
    return hit;
}