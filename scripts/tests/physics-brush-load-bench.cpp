// Static world-brush physics load: stage timing and deferred-feature checks.
//
// Replays btp_staticMapLoader.cpp's per-brush pipeline on a QIOPLN1 plane
// fixture (see extract-bsp-brush-planes.py): plane->vertex conversion, unit
// scaling, btConvexHullShape construction, polyhedral features and one static
// btRigidBody per brush in a dynamics world configured like btp_world.cpp.
//
// Usage: physics-brush-load-bench <eager|deferred|breakdown|verify> <fixture.planes>
//   eager      load with initializePolyhedralFeatures() (previous behaviour)
//   deferred   load with deferPolyhedralFeatures() (current world brushes)
//   breakdown  eager load, then time the parts of feature initialization
//   verify     deferred features/contacts/simulation must match eager exactly
#include <btBulletDynamicsCommon.h>
#include <BulletCollision/CollisionShapes/btConvexPolyhedron.h>
#include <LinearMath/btGeometryUtil.h>
#include <LinearMath/btConvexHullComputer.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static void Require(bool condition, const char *message) {
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
static void ReadExact(FILE *file, void *target, size_t count) {
    Require(fread(target, 1, count, file) == count, "Truncated plane fixture");
}

struct Brush {
    unsigned int number;
    btAlignedObjectArray<btVector3> planes;
};

static void ReadPlaneFixture(std::vector<Brush>& brushes, const char *path) {
    FILE *file = fopen(path, "rb");
    Require(file != 0, "Cannot open plane fixture");
    char magic[8]; ReadExact(file, magic, 8);
    Require(memcmp(magic, "QIOPLN1\0", 8) == 0, "Invalid plane fixture");
    unsigned int count; ReadExact(file, &count, sizeof(count));
    Require(count < 1000000, "Invalid fixture brush count");
    brushes.resize(count);
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int numPlanes;
        ReadExact(file, &brushes[i].number, sizeof(unsigned int));
        ReadExact(file, &numPlanes, sizeof(numPlanes));
        Require(numPlanes >= 4 && numPlanes < 4096, "Invalid fixture plane count");
        for (unsigned int j = 0; j < numPlanes; ++j) {
            float p[4]; ReadExact(file, p, sizeof(p));
            btVector3 plane(p[0], p[1], p[2]);
            plane[3] = -p[3]; // BT_AddBrushPlane: Q3 Ax+By+Cz-D=0
            brushes[i].planes.push_back(plane);
        }
    }
    Require(fgetc(file) == EOF, "Unexpected fixture trailing bytes");
    fclose(file);
}

// Production conversion (BT_ConvertWorldBrush + BT_ConvertVerticesArrayFromQioToBullet).
static void BrushVertices(const Brush& brush, btAlignedObjectArray<btVector3>& vertices) {
    btGeometryUtil::getVerticesFromPlaneEquations(brush.planes, vertices);
    for (int j = 0; j < vertices.size(); ++j) vertices[j] *= btScalar(0.01905);
}

// Production BT_ConvexHullShapeFromVerticesArray.
static btConvexHullShape *HullShape(const btAlignedObjectArray<btVector3>& vertices, bool deferred) {
    if (vertices.size() == 0) return 0;
    btConvexHullShape *shape = new btConvexHullShape(&(vertices[0].getX()), vertices.size());
    if (deferred) shape->deferPolyhedralFeatures();
    else shape->initializePolyhedralFeatures();
    return shape;
}

// Reads the pending flag without resolving it.
struct FeatureProbe : public btPolyhedralConvexShape {
    static bool pending(const btPolyhedralConvexShape *shape) {
        return static_cast<const FeatureProbe*>(shape)->m_deferredPolyhedralFeatures;
    }
    static const btConvexPolyhedron *raw(const btPolyhedralConvexShape *shape) {
        return static_cast<const FeatureProbe*>(shape)->m_polyhedron;
    }
};

struct Clock {
    LARGE_INTEGER frequency;
    Clock() { QueryPerformanceFrequency(&frequency); }
    __int64 now() const { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
    double ms(__int64 ticks) const { return double(ticks) * 1000.0 / double(frequency.QuadPart); }
};

struct World {
    btDbvtBroadphase broadphase;
    btDefaultCollisionConfiguration configuration;
    btCollisionDispatcher dispatcher;
    btSequentialImpulseConstraintSolver solver;
    btDiscreteDynamicsWorld world;
    World() : dispatcher(&configuration), world(&dispatcher, &broadphase, &solver, &configuration) {
        world.setGravity(btVector3(0, 0, btScalar(-800 * 0.01905))); // QIO gravity in Bullet units
        world.getSolverInfo().m_splitImpulse = true;
    }
};

static int Load(const char *mode, const std::vector<Brush>& brushes, bool breakdown) {
    const bool deferred = strcmp(mode, "deferred") == 0;
    World w;
    Clock clock;
    __int64 tVertices = 0, tShape = 0, tBody = 0;
    unsigned __int64 planes = 0, rawVertices = 0;
    unsigned int empty = 0;
    btAlignedObjectArray<btConvexHullShape*> shapes;
    btAlignedObjectArray<btRigidBody*> bodies;
    const __int64 total0 = clock.now();
    for (size_t i = 0; i < brushes.size(); ++i) {
        planes += brushes[i].planes.size();
        __int64 t0 = clock.now();
        btAlignedObjectArray<btVector3> vertices;
        BrushVertices(brushes[i], vertices);
        __int64 t1 = clock.now();
        tVertices += t1 - t0;
        rawVertices += vertices.size();
        btConvexHullShape *shape = HullShape(vertices, deferred);
        __int64 t2 = clock.now();
        tShape += t2 - t1;
        if (shape) shapes.push_back(shape); else ++empty;
        btRigidBody *body = new btRigidBody(0, 0, shape, btVector3(0, 0, 0));
        w.world.addRigidBody(body);
        bodies.push_back(body);
        tBody += clock.now() - t2;
    }
    const __int64 total1 = clock.now();
    printf("mode\t%s\nbrushes\t%u\nempty\t%u\nplanes\t%I64u\nrawVertices\t%I64u\n",
        mode, unsigned(brushes.size()), empty, planes, rawVertices);
    printf("ms.vertices\t%.1f\nms.shapeAndFeatures\t%.1f\nms.body\t%.1f\nms.total\t%.1f\n",
        clock.ms(tVertices), clock.ms(tShape), clock.ms(tBody), clock.ms(total1 - total0));

    if (breakdown) {
        // Parts of initializePolyhedralFeatures on the same inputs: hull
        // computation from raw/unique points and btConvexPolyhedron::initialize.
        __int64 tHull = 0, tHullUnique = 0, tInitialize = 0;
        unsigned __int64 hullVertices = 0, hullFaces = 0;
        for (int i = 0; i < shapes.size(); ++i) {
            const btConvexHullShape *shape = shapes[i];
            const btConvexPolyhedron *poly = shape->getConvexPolyhedron();
            hullVertices += poly->m_vertices.size();
            hullFaces += poly->m_faces.size();
            __int64 t0 = clock.now();
            btConvexHullComputer hull;
            hull.compute(&shape->getUnscaledPoints()[0].getX(), sizeof(btVector3), shape->getNumPoints(), 0.f, 0.f);
            __int64 t1 = clock.now();
            tHull += t1 - t0;
            btConvexHullComputer hullUnique;
            hullUnique.compute(&poly->m_vertices[0].getX(), sizeof(btVector3), poly->m_vertices.size(), 0.f, 0.f);
            __int64 t2 = clock.now();
            tHullUnique += t2 - t1;
            btConvexPolyhedron copy;
            copy.m_vertices = poly->m_vertices;
            copy.m_faces = poly->m_faces;
            copy.initialize();
            tInitialize += clock.now() - t2;
        }
        printf("hullVertices\t%I64u\nhullFaces\t%I64u\n", hullVertices, hullFaces);
        printf("ms.breakdown.hullRawPoints\t%.1f\nms.breakdown.hullUniquePoints\t%.1f\nms.breakdown.polyInitialize\t%.1f\n",
            clock.ms(tHull), clock.ms(tHullUnique), clock.ms(tInitialize));
    }
    if (deferred) {
        unsigned int pending = 0;
        for (int i = 0; i < shapes.size(); ++i) pending += FeatureProbe::pending(shapes[i]) ? 1 : 0;
        // A static-only world creates no collision pairs, so stepping it must not build features.
        w.world.stepSimulation(btScalar(1) / btScalar(60), 1, btScalar(1) / btScalar(60));
        unsigned int pendingAfterStep = 0;
        for (int i = 0; i < shapes.size(); ++i) pendingAfterStep += FeatureProbe::pending(shapes[i]) ? 1 : 0;
        printf("pendingAfterLoad\t%u\npendingAfterStaticStep\t%u\n", pending, pendingAfterStep);
        Require(pending == unsigned(shapes.size()) && pendingAfterStep == pending, "Deferred features were built early");
    }
    const __int64 free0 = clock.now();
    for (int i = 0; i < bodies.size(); ++i) { w.world.removeRigidBody(bodies[i]); delete bodies[i]; }
    for (int i = 0; i < shapes.size(); ++i) delete shapes[i];
    printf("ms.free\t%.1f\n", clock.ms(clock.now() - free0));
    return 0;
}

static bool SameBits(const void *a, const void *b, size_t size) { return memcmp(a, b, size) == 0; }

static void RequireSamePolyhedron(const btConvexPolyhedron& a, const btConvexPolyhedron& b) {
    Require(a.m_vertices.size() == b.m_vertices.size(), "vertex count differs");
    Require(a.m_faces.size() == b.m_faces.size(), "face count differs");
    Require(a.m_uniqueEdges.size() == b.m_uniqueEdges.size(), "edge count differs");
    for (int i = 0; i < a.m_vertices.size(); ++i)
        Require(SameBits(&a.m_vertices[i], &b.m_vertices[i], sizeof(btScalar) * 3), "vertex differs");
    for (int i = 0; i < a.m_uniqueEdges.size(); ++i)
        Require(SameBits(&a.m_uniqueEdges[i], &b.m_uniqueEdges[i], sizeof(btScalar) * 3), "edge differs");
    for (int i = 0; i < a.m_faces.size(); ++i) {
        const btFace& fa = a.m_faces[i];
        const btFace& fb = b.m_faces[i];
        Require(fa.m_indices.size() == fb.m_indices.size(), "face size differs");
        for (int j = 0; j < fa.m_indices.size(); ++j) Require(fa.m_indices[j] == fb.m_indices[j], "face index differs");
        Require(SameBits(fa.m_plane, fb.m_plane, sizeof(fa.m_plane)), "face plane differs");
    }
    Require(SameBits(&a.m_localCenter, &b.m_localCenter, sizeof(btScalar) * 3), "local center differs");
#ifdef TEST_INTERNAL_OBJECTS
    // Only computed (and otherwise left uninitialized) with SAT internal objects.
    Require(SameBits(&a.m_extents, &b.m_extents, sizeof(btScalar) * 3), "extents differ");
    Require(SameBits(&a.m_radius, &b.m_radius, sizeof(a.m_radius)), "radius differs");
    Require(SameBits(&a.mC, &b.mC, sizeof(btScalar) * 3) && SameBits(&a.mE, &b.mE, sizeof(btScalar) * 3), "internal box differs");
#endif
}

struct ContactSet {
    btAlignedObjectArray<btScalar> values;
};

// One narrowphase pass in a collision world; returns every contact's raw values.
static void Contacts(btCollisionShape *brush, btCollisionShape *other, const btTransform& otherPose, ContactSet& out) {
    btDefaultCollisionConfiguration configuration;
    btCollisionDispatcher dispatcher(&configuration);
    btDbvtBroadphase broadphase;
    btCollisionWorld world(&dispatcher, &broadphase, &configuration);
    btCollisionObject a, b;
    a.setCollisionShape(brush);
    b.setCollisionShape(other); b.setWorldTransform(otherPose);
    world.addCollisionObject(&a); world.addCollisionObject(&b);
    world.performDiscreteCollisionDetection();
    for (int i = 0; i < dispatcher.getNumManifolds(); ++i) {
        btPersistentManifold *m = dispatcher.getManifoldByIndexInternal(i);
        for (int j = 0; j < m->getNumContacts(); ++j) {
            const btManifoldPoint& p = m->getContactPoint(j);
            out.values.push_back(p.getDistance());
            for (int k = 0; k < 3; ++k) {
                out.values.push_back(p.m_normalWorldOnB[k]);
                out.values.push_back(p.m_positionWorldOnA[k]);
                out.values.push_back(p.m_positionWorldOnB[k]);
            }
        }
    }
    world.removeCollisionObject(&b); world.removeCollisionObject(&a);
}

static void RequireSameContacts(const ContactSet& a, const ContactSet& b) {
    Require(a.values.size() == b.values.size(), "contact count differs");
    for (int i = 0; i < a.values.size(); ++i) Require(SameBits(&a.values[i], &b.values[i], sizeof(btScalar)), "contact differs");
}

// Drops a dynamic hull on the brush and returns its transform after 90 steps.
static btTransform Drop(btCollisionShape *brush, btConvexHullShape *falling, const btVector3& start) {
    World w;
    btRigidBody ground(0, 0, brush, btVector3(0, 0, 0));
    w.world.addRigidBody(&ground);
    btVector3 inertia(0, 0, 0);
    falling->calculateLocalInertia(1, inertia);
    btTransform pose; pose.setIdentity(); pose.setOrigin(start);
    pose.setRotation(btQuaternion(btVector3(1, 2, 3).normalized(), btScalar(0.3)));
    btDefaultMotionState motion(pose);
    btRigidBody body(btRigidBody::btRigidBodyConstructionInfo(1, &motion, falling, inertia));
    w.world.addRigidBody(&body);
    for (int i = 0; i < 90; ++i) w.world.stepSimulation(btScalar(1) / btScalar(60), 1, btScalar(1) / btScalar(60));
    btTransform result = body.getWorldTransform();
    w.world.removeRigidBody(&body);
    w.world.removeRigidBody(&ground);
    return result;
}

static int Verify(const std::vector<Brush>& brushes) {
    // A crate-like hull with eager features, as BT_CModelHullToConvex creates.
    btAlignedObjectArray<btVector3> cratePoints;
    for (int i = 0; i != 8; ++i)
        cratePoints.push_back(btVector3((i & 1) ? 0.3f : -0.3f, (i & 2) ? 0.2f : -0.2f, (i & 4) ? 0.25f : -0.25f));
    btConvexHullShape *crate = HullShape(cratePoints, false);
    btBoxShape box(btVector3(0.3f, 0.2f, 0.25f));       // polyhedral, no features
    btSphereShape sphere(0.3f);                         // not polyhedral
    btCapsuleShapeZ capsule(0.3f, 1.0f);                // player shape type
    btCollisionShape *others[] = { crate, &box, &sphere, &capsule };
    const char *otherNames[] = { "hull", "box", "sphere", "capsule" };

    unsigned int features = 0, contactCases = 0, contactsWithPoints = 0, drops = 0;
    unsigned int builtByCase[4] = { 0, 0, 0, 0 };
    for (size_t i = 0; i < brushes.size(); ++i) {
        btAlignedObjectArray<btVector3> vertices;
        BrushVertices(brushes[i], vertices);
        if (vertices.size() == 0) continue;
        btConvexHullShape *eager = HullShape(vertices, false);
        btConvexHullShape *lazy = HullShape(vertices, true);
        Require(FeatureProbe::pending(lazy) && FeatureProbe::raw(lazy) == 0, "deferred shape built features early");
        Require(SameBits(eager->getUnscaledPoints(), lazy->getUnscaledPoints(), sizeof(btVector3) * eager->getNumPoints()), "points differ");
        btVector3 lo, hi, lo2, hi2;
        btTransform identity; identity.setIdentity();
        eager->getAabb(identity, lo, hi); lazy->getAabb(identity, lo2, hi2);
        Require(SameBits(&lo, &lo2, sizeof(btScalar) * 3) && SameBits(&hi, &hi2, sizeof(btScalar) * 3), "AABB differs");

        const bool sampled = (i % 23) == 0;
        if (sampled) {
            // Contacts through btConvexConvexAlgorithm decide when the lazy
            // build happens; check each shape class against fresh brush pairs.
            const btVector3 center = (lo + hi) * btScalar(0.5);
            btTransform pose; pose.setIdentity();
            pose.setOrigin(btVector3(center.x(), center.y(), hi.z() + btScalar(0.2)));
            pose.setRotation(btQuaternion(btVector3(0.2f, 0.1f, 1).normalized(), btScalar(0.4)));
            for (int o = 0; o != 4; ++o) {
                btConvexHullShape *eagerBrush = HullShape(vertices, false);
                btConvexHullShape *lazyBrush = HullShape(vertices, true);
                ContactSet ce, cl;
                Contacts(eagerBrush, others[o], pose, ce);
                Contacts(lazyBrush, others[o], pose, cl);
                RequireSameContacts(ce, cl);
                if (!FeatureProbe::pending(lazyBrush)) ++builtByCase[o];
                if (ce.values.size()) ++contactsWithPoints;
                ++contactCases;
                delete eagerBrush; delete lazyBrush;
            }
            // Full solver path: a dynamic hull settling on the brush.
            if ((i % 230) == 0) {
                btConvexHullShape *eagerBrush = HullShape(vertices, false);
                btConvexHullShape *lazyBrush = HullShape(vertices, true);
                const btVector3 start(center.x(), center.y(), hi.z() + btScalar(0.5));
                btTransform te = Drop(eagerBrush, crate, start);
                btTransform tl = Drop(lazyBrush, crate, start);
                Require(SameBits(&te.getOrigin(), &tl.getOrigin(), sizeof(btScalar) * 3), "simulated position differs");
                btQuaternion qe = te.getRotation(), ql = tl.getRotation();
                Require(SameBits(&qe, &ql, sizeof(btScalar) * 4), "simulated rotation differs");
                ++drops;
                delete eagerBrush; delete lazyBrush;
            }
        }

        // Resolving the deferred request yields bit-identical features.
        RequireSamePolyhedron(*eager->getConvexPolyhedron(), *lazy->getConvexPolyhedron());
        Require(!FeatureProbe::pending(lazy), "deferred flag not cleared");
        // A later explicit build replaces the features without leaking (Vodin's fix).
        const btConvexPolyhedron *before = lazy->getConvexPolyhedron();
        lazy->initializePolyhedralFeatures();
        Require(lazy->getConvexPolyhedron() != 0, "re-initialization failed");
        (void)before;
        RequireSamePolyhedron(*eager->getConvexPolyhedron(), *lazy->getConvexPolyhedron());
        ++features;
        delete eager; delete lazy;
    }
    printf("verifiedFeatureSets\t%u\ncontactCases\t%u\ncontactCasesWithPoints\t%u\nsimulatedDrops\t%u\n",
        features, contactCases, contactsWithPoints, drops);
    for (int o = 0; o != 4; ++o) printf("lazyBuildsTriggeredBy.%s\t%u\n", otherNames[o], builtByCase[o]);
    // Capsules and spheres are not polyhedral: they must never trigger a build.
    Require(builtByCase[2] == 0 && builtByCase[3] == 0, "non-polyhedral contact built brush features");
    Require(builtByCase[0] != 0, "polyhedral hull contact did not build brush features");
    delete crate;
    printf("PASS\n");
    return 0;
}

int main(int argc, char **argv) {
    Require(argc == 3, "usage: physics-brush-load-bench <eager|deferred|breakdown|verify> <fixture.planes>");
    std::vector<Brush> brushes;
    ReadPlaneFixture(brushes, argv[2]);
    if (strcmp(argv[1], "verify") == 0) return Verify(brushes);
    if (strcmp(argv[1], "breakdown") == 0) return Load("eager", brushes, true);
    Require(strcmp(argv[1], "eager") == 0 || strcmp(argv[1], "deferred") == 0, "unknown mode");
    return Load(argv[1], brushes, false);
}
