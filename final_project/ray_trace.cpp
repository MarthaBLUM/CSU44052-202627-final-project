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

void addMeshToRayTracer(const std::vector<float>& positions,const std::vector<float>& uvs,const std::vector<unsigned int>& indices,
    int textureIndex,Refl_t reflectionType,std::vector<Triangle>& targetTriangles){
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

        Material material{ reflectionType, Vec(0,0,0), Vec(1, 1, 1), textureIndex };   // Specular mirror
        targetTriangles.emplace_back(p0, p1, p2, uv0, uv1, uv2, material );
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
Vec RayTracedMirror::radiance(const Ray& r, int depth, unsigned short* Xi, const glm::vec3& spotlightDir) {
    double t;
    int id = 0;
    int type = 0;
    double hitU = 0, hitV = 0;

    if (!intersect(r, t, id, type, hitU, hitV)) return {};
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

    if (++depth > 3) {
        if (erand48(Xi) < p) f = f * (1.0 / p);
        else return e;
    }
    if (refl == DIFF) {// Diffuse reflection
        const Sphere& light = spheres[0];
        const int shadowSamples = 4; // to keep FPS>=1
        Vec direct(0, 0, 0);
        for (int s=0; s<shadowSamples; s++) {
            double theta=2*M_PI*erand48(Xi), r2=erand48(Xi), z = 2.0 * erand48(Xi) - 1.0; // 1 = up, 0=middle, -1=down
            double rad = light.rad * cbrt(r2);
            // x^2 + y^2 + z^2 = 1 <=> sqrt(x^2+y^2) = sqrt(1-z^2)
            double xyRadius = sqrt(1.0 - z * z);
            Vec samplePos = light.p + Vec( //convert into cartesian coords
                rad *xyRadius* cos(theta),
                rad * z,
                rad * xyRadius* sin(theta)
            );
            Vec toLight = samplePos -x;
            double dist2 = toLight.dot(toLight);
            double dist = sqrt(dist2);
            if (dist<=1e-6) continue;
            Vec wi = toLight * (1.0 / dist);
            Vec negSpotDir = spotlightDir*-1.0f;
            double cosAngle = wi.dot(negSpotDir);
            double innerCutoff = std::cos(30.0 * M_PI / 180.0);
            double outerCutoff = std::cos(45.0 * M_PI / 180.0);
            double spotFactor = smoothstep(outerCutoff, innerCutoff, cosAngle);
            if (spotFactor <= 0.0) continue;
            // check if surface faces the light
            double cosSurface = std::max(0.0, nl.dot(wi));
            if (cosSurface<=0.0) continue;
            // Fire ray to check for shadows
            Ray shadowRay(x + nl * 0.05, wi);
            double hitT = dist - 1e-4;
            int hitId = -1, hitType = -1;
            double hitU=0.0,hitV=0.0;
            bool blocked = intersectBVH(shadowRay,hitT, hitId, hitType, hitU, hitV);

            // add contribution if not in shadow
            if (!blocked) { // Match fragment shader: irradiance = lightIntensity * exposure / (4 * PI * r^2)
                // and Lambertian BRDF = baseColor / PI
                double attenuation = 1.0 / (4.0 * M_PI * std::max(dist2, 1e-4));
                direct = direct + light.e * ((cosSurface * attenuation * spotFactor) / M_PI);
            }
        }
        if (shadowSamples>0) direct = direct*(1.0/shadowSamples);
        return e + direct.mult(f);
    }
    if (refl == SPEC) { // Specular reflection
        Vec d = r.d - n * 2 * n.dot(r.d);
        return e + f.mult(radiance(Ray(x+nl*0.01,d), depth, Xi, spotlightDir));
    }
    // Refraction
    Ray reflRay(x, r.d - n * 2 * n.dot(r.d));
    bool into = n.dot(nl) > 0;
    double nc = 1;
    double nt = 1.5;
    double nnt = into ? nc/nt : nt/nc;
    double ddn = r.d.dot(nl);
    double cos2t;
    if ((cos2t = 1 - nnt*nnt*(1-ddn*ddn)) < 0) return e + f.mult(radiance(reflRay, depth, Xi, spotlightDir));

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

    if (depth > 2) return e + f.mult(erand48(Xi) < P ? radiance(reflRay, depth, Xi,spotlightDir)*RP : radiance(Ray(x,tdir), depth, Xi, spotlightDir)*TP);

    return e + f.mult(radiance(reflRay, depth, Xi,spotlightDir)*Re + radiance(Ray(x,tdir), depth, Xi,spotlightDir)*Tr);
}

void RayTracedMirror::updateLight() {
    spheres[0].p = Vec(lightPosition.x,lightPosition.y,lightPosition.z);
    double exposure = 10.0;
    spheres[0].e = Vec(lightIntensity.x * exposure,lightIntensity.y * exposure,lightIntensity.z * exposure);
}

void RayTracedMirror::updateMirrorReflection(Mirror& mirror, const glm::vec3& spotlightDir) {
    Vec camOrigin(eye_center.x,eye_center.y,eye_center.z);
    const int samples=3;
    #pragma omp parallel for schedule(static)
    for (int y = 0; y < mirror.textureHeight; ++y) {
        for (int x = 0; x < mirror.textureWidth; ++x) {
            int idx = (y * mirror.textureWidth + x) * 3;
            Vec accumColor;
            unsigned short Xi[3] = { // Random generator
            	(unsigned short)(idx * 127 + 17),
				(unsigned short)(idx * 73 + 31),
				(unsigned short)(idx * 199 + 47)
			}; //Shoot rays and average the colours
            for (int s = 0; s < samples; ++s) {
                // Find random position on mirror
                double xn = (x + erand48(Xi)) / mirror.textureWidth;
                double yn = (y + erand48(Xi)) / mirror.textureHeight;
                Vec pixelWorldPos = mirror.getPoint(xn, yn);
                Vec incomingDir = (pixelWorldPos - camOrigin).norm();
				Vec N = mirror.normal;
                if (N.dot(camOrigin - pixelWorldPos)<0) N=N*-1;
                Vec reflectedDir = (incomingDir - N * (2.0 * incomingDir.dot(N))).norm();
                Vec rayOrigin = pixelWorldPos +N * 0.01; // Move origin away from mirror surface to avoid hitting it again immediately
                Ray reflectedRay(rayOrigin, reflectedDir);

                accumColor = accumColor + radiance(reflectedRay, 0, Xi,spotlightDir);
            }

            Vec avgColour = accumColor *(1.0/samples); // Average the colours of the samples
           
            mirror.pixelBuffer[idx]     = static_cast<float>(std::max(0.0, avgColour.x));
            mirror.pixelBuffer[idx + 1] = static_cast<float>(std::max(0.0, avgColour.y));
            mirror.pixelBuffer[idx + 2] = static_cast<float>(std::max(0.0, avgColour.z));
        }
    }

    glBindTexture(GL_TEXTURE_2D, mirror.textureID);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // fix row alignment for rgb buffer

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

    glBindTexture(GL_TEXTURE_2D, 0);
}

/** check if a ray intersects an Axis Aligned Bounding Box (AABB)
 *  => checks if the box of a BVH node is hit by the ray
 * @param ray
 * @param boundsMin
 * @param boundsMax
 * @param maxT
 * @return
 */
static bool intersectAABB(const Ray& ray, const Vec& boundsMin, const Vec& boundsMax, double maxT) {
    double tMin=0.0;
    double tMax=maxT;
    const double origin[3] = {ray.o.x, ray.o.y, ray.o.z};
    const double direction[3] = {ray.d.x, ray.d.y, ray.d.z};
    // Min and Max coords of the bounding box
    const double bmin[3] = { boundsMin.x, boundsMin.y, boundsMin.z };
    const double bmax[3] = { boundsMax.x, boundsMax.y, boundsMax.z };
    for (int axis = 0; axis<3; axis++) { // check it intersects the bounding box
        if (std::abs(direction[axis]) < 1e-6) {
            if (origin[axis]< bmin[axis] || origin[axis]>bmax[axis]) return false;
        } else {
            double invD = 1.0/direction[axis];
            // P(t) = O + t*D <=> t = (P(t) - O) * 1/D
            double t0 = (bmin[axis] - origin[axis]) * invD; // entry
            double t1 = (bmax[axis] - origin[axis]) * invD; // exit
            if (t0 > t1) std::swap(t0, t1);

            tMin = std::max(tMin, t0);
            tMax = std::min(tMax, t1);

            if (tMax < tMin) return false; // No overlap => missed the box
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
}

/** Store all triangles in BVH, stores them in bounding boxes to avoid
 * checking if every triangle is hit
 *
 * @param start
 * @param end
 * @return
 */
int RayTracedMirror::buildBVHRecursive(int start, int end){
    int nodeIndex = (int)bvhNodes.size();
    bvhNodes.emplace_back();

    Vec boundsMin(std::numeric_limits<double>::max());
    Vec boundsMax(-std::numeric_limits<double>::max());
    Vec centroidMin = boundsMin;
    Vec centroidMax = boundsMax;

    auto getMin = [](const Vec& a, const Vec& b) {
        return Vec(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
    };
    auto getMax = [](const Vec& a, const Vec& b) {
        return Vec(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));
    };
    // Calculate node and centroid bounds
    for (int i = start; i < end; ++i) {
        const BVHPrimitive& primitive = bvhPrimitives[i];

        const Triangle& tri =
            primitive.type == 1 // Type 1 = regular triangle, Type 2 = model triangle
            ? triangles[primitive.triangleIndex]
            : modelTriangles[primitive.triangleIndex];

        Vec triMin = triangleBoundsMin(tri);
        Vec triMax = triangleBoundsMax(tri);
        Vec centroid = triangleCentroid(tri);

        boundsMin= getMin(boundsMin, triMin);
        boundsMax = getMax(boundsMax, triMax);
        centroidMax = getMax(centroidMax, centroid);
        centroidMin = getMin(centroidMin, centroid);
    }

    bvhNodes[nodeIndex].boundsMin = boundsMin;
    bvhNodes[nodeIndex].boundsMax = boundsMax;

    int primitiveCount = end - start;

    // Leaf node
    if (primitiveCount <= 5) {
        bvhNodes[nodeIndex].firstTriIdx = start;
        bvhNodes[nodeIndex].count = primitiveCount;
        return nodeIndex;
    }

    // Find most spread out centroid axis, to create less overlap
    // and divide triangles in 2 groups
    Vec extent = centroidMax - centroidMin;

    int axis = 0; // x axis
    if (extent.y > extent.x && extent.y > extent.z)axis = 1; // y axis
    else if (extent.z > extent.x && extent.z > extent.y)axis = 2; // z axis

    // Split around median centroid
    int middle = start + primitiveCount / 2;

    std::nth_element( // place median element at middle without sorting, first half is smaller
        bvhPrimitives.begin() + start,
        bvhPrimitives.begin() + middle,
        bvhPrimitives.begin() + end,
        [&](const BVHPrimitive& a, const BVHPrimitive& b){ // compare centroid position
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

/**True if at least one triangle was hit by the ray
 * Uses DFS as it requires less memory and tends to be faster, searches one path at a time
 * and gets a real distance closestT faster, skipping unhit boxes earlier
 * @param ray
 * @param closestT
 * @param hitID
 * @param hitType
 * @param outU
 * @param outV
 * @param maxDist
 * @return
 */
bool RayTracedMirror::intersectBVH(const Ray& ray,double& closestT,int& hitID,int& hitType,double& outU, double& outV, const double maxDist )const{
    if (bvhNodes.empty())return false;
    bool hit = false;

    int stack[64];int stackPtr = 0;
    stack[stackPtr++]=0;

    while (stackPtr>0) { // depth first search
        int nodeIndex = stack[--stackPtr];
        const BVHNode& node = bvhNodes[nodeIndex];

        // Skip nodes the ray cannot hit or is farther than closesT
        if (!intersectAABB(ray,node.boundsMin,node.boundsMax,closestT)) {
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
                if (d>=maxDist || d<=0.0) continue;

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
            stack[stackPtr++] = node.left;
            stack[stackPtr++] = node.right;
        }
    }
    return hit;
}
