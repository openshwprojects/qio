// Compare the optional SAT internal-object optimization without changing hull
// construction or QIO's GJK/polyhedral-clipping collision path.
#include <btBulletCollisionCommon.h>
#include <BulletCollision/CollisionShapes/btConvexPolyhedron.h>
#include <BulletCollision/CollisionShapes/btTriangleShape.h>
#include <LinearMath/btGeometryUtil.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <string>
#include <algorithm>

struct HullInput {
    std::string name;
    btAlignedObjectArray<btVector3> points;
};

static void Require(bool condition, const char *message) {
    if (!condition) { fprintf(stderr, "%s\n", message); exit(1); }
}

static unsigned int FloatBits(btScalar value) {
    unsigned int bits;
    Require(sizeof(value) == sizeof(bits), "Test requires single-precision Bullet");
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Non-cryptographic checksum of initialized fields only: padding, optional
// internal bounds and pointers are intentionally excluded.
struct FieldHash {
    unsigned __int64 hash;
    FieldHash() : hash(14695981039346656037ui64) {}
    void add(unsigned int value) {
        for (int i = 0; i != 4; ++i) {
            hash ^= (value >> (i * 8)) & 255;
            hash *= 1099511628211ui64;
        }
    }
    void vec(const btVector3& v) {
        add(FloatBits(v.x())); add(FloatBits(v.y())); add(FloatBits(v.z()));
    }
};

static void WriteFeatures(FILE *out, const HullInput& input, const btConvexHullShape& shape) {
    const btConvexPolyhedron *poly = shape.getConvexPolyhedron();
    Require(poly != 0, "Polyhedral features must still exist");
    FieldHash vertices, faces, edges, center;
    for (int i = 0; i < poly->m_vertices.size(); ++i) vertices.vec(poly->m_vertices[i]);
    for (int i = 0; i < poly->m_faces.size(); ++i) {
        const btFace& f = poly->m_faces[i];
        faces.add(f.m_indices.size());
        for (int j = 0; j < f.m_indices.size(); ++j) {
            Require(f.m_indices[j] >= 0 && f.m_indices[j] < poly->m_vertices.size(), "Invalid face connectivity");
            faces.add(f.m_indices[j]);
        }
        for (int j = 0; j != 4; ++j) faces.add(FloatBits(f.m_plane[j]));
    }
    for (int i = 0; i < poly->m_uniqueEdges.size(); ++i) edges.vec(poly->m_uniqueEdges[i]);
    center.vec(poly->m_localCenter);
    fprintf(out, "hull\t%s\t%d\t%d\t%d\t%016I64x\t%016I64x\t%016I64x\t%016I64x\n",
        input.name.c_str(), poly->m_vertices.size(), poly->m_faces.size(), poly->m_uniqueEdges.size(),
        vertices.hash, faces.hash, edges.hash, center.hash);
}

static void AddBox(std::vector<HullInput>& inputs, const char *name, const btVector3& extents,
                   const btVector3& offset, const btQuaternion& rotation) {
    HullInput input;
    input.name = name;
    for (int i = 0; i != 8; ++i) {
        btVector3 p((i & 1) ? extents.x() : -extents.x(),
                    (i & 2) ? extents.y() : -extents.y(),
                    (i & 4) ? extents.z() : -extents.z());
        input.points.push_back(quatRotate(rotation, p) + offset);
    }
    inputs.push_back(input);
}

static void AddSyntheticInputs(std::vector<HullInput>& inputs) {
    const btQuaternion identity(0, 0, 0, 1);
    AddBox(inputs, "cube", btVector3(1,1,1), btVector3(0,0,0), identity);
    AddBox(inputs, "thin", btVector3(8,0.015f,3), btVector3(0,0,0), identity);
    AddBox(inputs, "translated", btVector3(2,3,4), btVector3(350,-420,80), identity);
    AddBox(inputs, "rotated", btVector3(2,0.5f,1), btVector3(0,0,0), btQuaternion(btVector3(1,2,3).normalized(),0.71f));
    HullInput tetra;
    tetra.name = "tetrahedron";
    tetra.points.push_back(btVector3(0,0,2)); tetra.points.push_back(btVector3(-1,-1,0));
    tetra.points.push_back(btVector3(1,-1,0)); tetra.points.push_back(btVector3(0,1,0));
    inputs.push_back(tetra);
    HullInput prism;
    prism.name = "32-sided-prism";
    for (int i = 0; i != 32; ++i) {
        btScalar a = SIMD_2_PI * btScalar(i) / btScalar(32);
        prism.points.push_back(btVector3(btCos(a)*3,btSin(a)*3,-1));
        prism.points.push_back(btVector3(btCos(a)*3,btSin(a)*3,1));
    }
    inputs.push_back(prism);
    HullInput duplicates = inputs[0];
    duplicates.name = "duplicated-and-interior-vertices";
    for (int i = 0; i != 8; ++i) duplicates.points.push_back(inputs[0].points[i]);
    duplicates.points.push_back(btVector3(0,0,0));
    inputs.push_back(duplicates);
}

static void ReadExact(FILE *file, void *target, size_t count) {
    Require(fread(target, 1, count, file) == count, "Truncated plane fixture");
}

static void ReadPlaneFixture(std::vector<HullInput>& inputs, const char *path) {
    FILE *file = fopen(path, "rb");
    Require(file != 0, "Cannot open plane fixture");
    char magic[8]; ReadExact(file, magic, 8);
    Require(memcmp(magic, "QIOPLN1\0", 8) == 0, "Invalid plane fixture");
    unsigned int count; ReadExact(file, &count, sizeof(count));
    Require(count < 1000000, "Invalid fixture brush count");
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int brush, numPlanes;
        ReadExact(file, &brush, sizeof(brush)); ReadExact(file, &numPlanes, sizeof(numPlanes));
        Require(numPlanes >= 4 && numPlanes < 4096, "Invalid fixture plane count");
        btAlignedObjectArray<btVector3> planes;
        for (unsigned int j = 0; j < numPlanes; ++j) {
            float p[4]; ReadExact(file, p, sizeof(p));
            btVector3 plane(p[0],p[1],p[2]);
            plane[3] = -p[3]; // same Q3-to-Bullet plane convention as the game
            planes.push_back(plane);
        }
        HullInput input;
        char suffix[40]; sprintf(suffix, ":brush-%u", brush);
        input.name = std::string(path) + suffix;
        btGeometryUtil::getVerticesFromPlaneEquations(planes, input.points);
        for (int j = 0; j < input.points.size(); ++j) input.points[j] *= btScalar(0.01905);
        // The game's factory returns null for empty plane intersections. They
        // have no polyhedron to initialize; retain a count in the test log.
        if (input.points.size() == 0) {
            fprintf(stderr, "Empty plane intersection: %s\n", input.name.c_str());
            continue;
        }
        inputs.push_back(input);
    }
    Require(fgetc(file) == EOF, "Unexpected fixture trailing bytes");
    fclose(file);
}

struct ContactSample {
    btVector3 normal;
    btVector3 positionA;
    btVector3 positionB;
    btScalar distance;
};

static bool ContactLess(const ContactSample& a, const ContactSample& b) {
    const btScalar av[] = { a.distance, a.normal.x(), a.normal.y(), a.normal.z(), a.positionA.x(),
        a.positionA.y(), a.positionA.z(), a.positionB.x(), a.positionB.y(), a.positionB.z() };
    const btScalar bv[] = { b.distance, b.normal.x(), b.normal.y(), b.normal.z(), b.positionA.x(),
        b.positionA.y(), b.positionA.z(), b.positionB.x(), b.positionB.y(), b.positionB.z() };
    for (int i = 0; i != 10; ++i) { if (av[i] < bv[i]) return true; if (av[i] > bv[i]) return false; }
    return false;
}

static int TestContacts(FILE *out, int caseNumber, btCollisionShape *a, btCollisionShape *b,
                        const btTransform& transformA, const btTransform& transformB, bool sat) {
    static btDefaultCollisionConfiguration config;
    static btCollisionDispatcher dispatcher(&config);
    static btDbvtBroadphase broadphase;
    static btCollisionWorld world(&dispatcher, &broadphase, &config);
    static bool checkedDefault = false;
    if (!checkedDefault) {
        Require(!world.getDispatchInfo().m_enableSatConvex, "Unexpected default SAT configuration");
        checkedDefault = true;
    }
    world.getDispatchInfo().m_enableSatConvex = sat;
    btCollisionObject objectA, objectB;
    objectA.setCollisionShape(a); objectA.setWorldTransform(transformA);
    objectB.setCollisionShape(b); objectB.setWorldTransform(transformB);
    // Both must participate even for a world-brush/static-fixture comparison.
    objectA.setCollisionFlags(0); objectB.setCollisionFlags(0);
    world.addCollisionObject(&objectA); world.addCollisionObject(&objectB);
    world.performDiscreteCollisionDetection();
    btAlignedObjectArray<ContactSample> contacts;
    for (int i = 0; i < dispatcher.getNumManifolds(); ++i) {
        btPersistentManifold *m = dispatcher.getManifoldByIndexInternal(i);
        for (int j = 0; j < m->getNumContacts(); ++j) {
            const btManifoldPoint& p = m->getContactPoint(j);
            ContactSample sample;
            sample.normal = p.m_normalWorldOnB;
            sample.positionA = p.getPositionWorldOnA(); sample.positionB = p.getPositionWorldOnB();
            sample.distance = p.getDistance(); contacts.push_back(sample);
        }
    }
    contacts.quickSort(ContactLess);
    fprintf(out, "pair\t%d\t%d\t%u\n", sat ? 1 : 0, caseNumber, unsigned(contacts.size()));
    for (int i = 0; i < contacts.size(); ++i) {
        const ContactSample& p = contacts[i];
        fprintf(out, "contact\t%d\t%d\t%08x\t%08x\t%08x\t%08x\t%08x\t%08x\t%08x\t%08x\t%08x\t%08x\n",
            sat ? 1 : 0, caseNumber, FloatBits(p.distance), FloatBits(p.normal.x()), FloatBits(p.normal.y()),
            FloatBits(p.normal.z()), FloatBits(p.positionA.x()), FloatBits(p.positionA.y()), FloatBits(p.positionA.z()),
            FloatBits(p.positionB.x()), FloatBits(p.positionB.y()), FloatBits(p.positionB.z()));
    }
    world.removeCollisionObject(&objectB); world.removeCollisionObject(&objectA);
    return int(contacts.size());
}

static void ExerciseContacts(FILE *out, const std::vector<HullInput>& inputs) {
    int totalContacts = 0, caseNumber = 0;
    for (int sat = 0; sat != 2; ++sat) {
        // Center map-derived hulls before the pair tests; feature tests and
        // benchmarks above preserve their original world coordinates.
        for (size_t index = 0; index < inputs.size(); index += (index < 7 ? 1 : 47)) {
            const HullInput& input = inputs[index];
            btVector3 lo(FLT_MAX,FLT_MAX,FLT_MAX), hi(-FLT_MAX,-FLT_MAX,-FLT_MAX);
            for (int j = 0; j < input.points.size(); ++j) { lo.setMin(input.points[j]); hi.setMax(input.points[j]); }
            const btVector3 center = (lo + hi) * btScalar(0.5);
            btAlignedObjectArray<btVector3> centered;
            for (int j = 0; j < input.points.size(); ++j) centered.push_back(input.points[j] - center);
            btConvexHullShape a(&centered[0].getX(), centered.size());
            a.initializePolyhedralFeatures();
            btConvexHullShape b(&centered[0].getX(), centered.size());
            b.initializePolyhedralFeatures();
            btBoxShape box(btVector3(1,1,1));
            btTriangleShape triangle(btVector3(-8,-8,0),btVector3(8,-8,0),btVector3(0,8,0));
            btSphereShape sphere(btScalar(0.7));
            btCollisionShape *others[] = { &b, &box, &triangle, &sphere };
            for (int other = 0; other != 4; ++other) {
                for (int pose = 0; pose != 4; ++pose) {
                    btTransform ta, tb; ta.setIdentity(); tb.setIdentity();
                    if (pose == 1) tb.setOrigin(btVector3((hi.x()-lo.x())*btScalar(0.75),0,0));
                    if (pose == 2) { tb.setRotation(btQuaternion(btVector3(1,2,3).normalized(),0.31f)); tb.setOrigin(btVector3(0.1f,0.2f,0.1f)); }
                    if (pose == 3) tb.setOrigin(btVector3(10000,10000,10000));
                    const int count = TestContacts(out, caseNumber++, &a, others[other], ta, tb, sat != 0);
                    if (pose == 3) Require(count == 0, "Separated bodies must not collide");
                    totalContacts += count;
                }
            }
        }
    }
    Require(totalContacts > 100, "Contact suite did not exercise sufficient collisions");
    fprintf(stderr, "Contact cases: %d; contact points: %d\n", caseNumber, totalContacts);
}

int main(int argc, char **argv) {
    Require(argc >= 3, "Usage: bullet-polyhedron-test.exe features.tsv metrics.tsv [brush-planes.bin ...]");
    std::vector<HullInput> inputs;
    AddSyntheticInputs(inputs);
    for (int i = 3; i < argc; ++i) ReadPlaneFixture(inputs, argv[i]);
    FILE *features = fopen(argv[1], "wb"); FILE *metrics = fopen(argv[2], "wb");
    Require(features != 0 && metrics != 0, "Cannot create test output");
    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    __int64 totalTicks = 0;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const HullInput& input = inputs[i];
        btConvexHullShape shape(&input.points[0].getX(), input.points.size());
        QueryPerformanceCounter(&start);
        Require(shape.initializePolyhedralFeatures(), "Feature initialization failed");
        QueryPerformanceCounter(&end);
        totalTicks += end.QuadPart - start.QuadPart;
        WriteFeatures(features, input, shape);
        fprintf(metrics, "hull\t%s\t%.6f\n", input.name.c_str(),
            double(end.QuadPart-start.QuadPart)*1000.0/double(frequency.QuadPart));
    }
    ExerciseContacts(features, inputs);
    fprintf(metrics, "total\t%u\t%.6f\n", unsigned(inputs.size()), double(totalTicks)*1000.0/double(frequency.QuadPart));
    fclose(features); fclose(metrics);
    fprintf(stderr, "Validated %u hulls; initializePolyhedralFeatures: %.3f ms; SAT internal objects: %d\n",
        unsigned(inputs.size()), double(totalTicks)*1000.0/double(frequency.QuadPart), BT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS);
    return 0;
}
