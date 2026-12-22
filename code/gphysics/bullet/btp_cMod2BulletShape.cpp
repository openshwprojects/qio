/*
============================================================================
Copyright (C) 2013 V.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it 
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

Qio source code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software Foundation,
Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA,
or simply visit <http://www.gnu.org/licenses/>.
============================================================================
*/
// btp_cMod2BulletShape.cpp
#include "btp_headers.h"
#include "btp_convert.h"
#include "btp_cMod2BulletShape.h"
#include <api/coreAPI.h>
#include <api/cmAPI.h>
#include <api/vfsAPI.h>
#include <shared/cmSurface.h>
#include <shared/array.h>
#include <shared/str.h>
#include <shared/startupProfile.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#endif

// brush converting
static btAlignedObjectArray<btVector3> planeEquations;
static void BT_AddBrushPlane(const float q3Plane[4]) {
	btVector3 planeEq;
	planeEq.setValue(q3Plane[0],q3Plane[1],q3Plane[2]);
	planeEq[3] = q3Plane[3];
	planeEquations.push_back(planeEq);
}
void BT_ConvertVerticesArrayFromQioToBullet(btAlignedObjectArray<btVector3> &vertices) {
	for(int i = 0; i < vertices.size(); i++) {
		vertices[i] *= QIO_TO_BULLET;
	}
}
btConvexHullShape *BT_ConvexHullShapeFromVerticesArray(const btAlignedObjectArray<btVector3> &vertices, bool deferPolyhedralFeatures) {
	if(vertices.size() == 0)
		return 0;
	// this creates an internal copy of the vertices
	btConvexHullShape *shape = new btConvexHullShape(&(vertices[0].getX()),vertices.size());

	if(deferPolyhedralFeatures) {
		// Same features, built by the first getConvexPolyhedron() call. Large
		// maps have tens of thousands of world brushes, few of which are ever
		// touched by another polyhedral shape.
		shape->deferPolyhedralFeatures();
	} else {
		shape->initializePolyhedralFeatures();
	}
	return shape;
}
btConvexHullShape *BT_CModelHullToConvex(const cmHull_i *h, const vec3_c *ofs, const vec3_c *pScale, bool deferPolyhedralFeatures) {
	planeEquations.clear();
	h->iterateSidePlanes(BT_AddBrushPlane);
	// convert plane equations -> vertex cloud
	btAlignedObjectArray<btVector3> vertices;
	btGeometryUtil::getVerticesFromPlaneEquations(planeEquations,vertices);
	if(ofs) {
		for(int i = 0; i < vertices.size(); i++) {
			vertices[i] -= btVector3(ofs->floatPtr());
		}
	}
	if(pScale) {
		for(int i = 0; i < vertices.size(); i++) {
			vertices[i].m_floats[0] *= pScale->getX();
			vertices[i].m_floats[1] *= pScale->getY();
			vertices[i].m_floats[2] *= pScale->getZ();
		}
	}
	BT_ConvertVerticesArrayFromQioToBullet(vertices);
	btConvexHullShape *shape = BT_ConvexHullShapeFromVerticesArray(vertices,deferPolyhedralFeatures);
	return shape;
}
btConvexHullShape *BT_CModelTriMeshToConvex(const class cmTriMesh_i *triMesh, const vec3_c *ofs, const vec3_c *pScale) {
	btAlignedObjectArray<btVector3> vertices;
	vertices.resize(triMesh->getNumVerts());
	for(u32 i = 0; i < triMesh->getNumVerts(); i++) {
		vec3_c p = triMesh->getVerts()[i];
		if(pScale) {
			p.scaleXYZ(*pScale);
		}
		if(ofs) {
			p -= *ofs;
		}
		vertices[i] = (p*QIO_TO_BULLET).floatPtr();
	}
	if(vertices.size() == 0) {
		g_core->RedWarning("BT_CModelTriMeshToConvex: mesh %s has 0 vertices\n",triMesh->getName());
		return 0;
	}
	btConvexHullShape *shape = new btConvexHullShape(&(vertices[0].getX()),vertices.size());
	return shape;
}

namespace {
	enum {
		QIO_BVH_CACHE_MAGIC = 0x48564251u, // 'QBVH'
		QIO_BVH_CACHE_VERSION = 1,
		QIO_BVH_DISK_CACHE_MIN_TRIS = 256
	};

	struct qioBvhCacheHeader_s {
		u32 magic;
		u32 version;
		u32 bulletVersion;
		u32 sizeofPtr;
		u32 sizeofBvh;
		u32 numVerts;
		u32 numIndices;
		u32 payloadBytes;
		u32 payloadChecksum;
	};

	struct btCachedBvhEntry_s {
		unsigned __int64 hash64;
		void *alignedBuffer;
		btOptimizedBvh *bvh;
	};

	static arraySTD_c<btCachedBvhEntry_s> g_cachedBvhs;

	static unsigned __int64 BT_HashBytesFNV1a64(const void *data, size_t len, unsigned __int64 h) {
		const unsigned char *p = (const unsigned char *)data;
		const unsigned char *end = p + len;
		while(p < end) {
			h ^= (unsigned __int64)(*p++);
			h *= 1099511628211ULL;
		}
		return h;
	}

	static u32 BT_HashBytesFNV1a32(const void *data, size_t len) {
		u32 h = 2166136261u;
		const unsigned char *p = (const unsigned char *)data;
		const unsigned char *end = p + len;
		while(p < end) {
			h ^= (u32)(*p++);
			h *= 16777619u;
		}
		return h;
	}

	static unsigned __int64 BT_ComputeGeometryHash64(const vec3_c *scaledVerts, u32 numVerts, const u32 *indices, u32 numIndices) {
		unsigned __int64 h = 14695981039346656037ULL;
		u32 meta[4];
		meta[0] = (u32)BT_BULLET_VERSION;
		meta[1] = (u32)sizeof(btOptimizedBvh);
		meta[2] = numVerts;
		meta[3] = numIndices;
		h = BT_HashBytesFNV1a64(meta, sizeof(meta), h);
		h = BT_HashBytesFNV1a64(scaledVerts, (size_t)numVerts * sizeof(vec3_c), h);
		h = BT_HashBytesFNV1a64(indices, (size_t)numIndices * sizeof(u32), h);
		return h;
	}

	static void BT_ComputeScaledMeshPremadeAabb(btTriangleIndexVertexArray *mesh, const vec3_c *scaledVerts, u32 numVerts) {
		if(numVerts == 0)
			return;
		float minX = scaledVerts[0].x, minY = scaledVerts[0].y, minZ = scaledVerts[0].z;
		float maxX = minX, maxY = minY, maxZ = minZ;
		for(u32 i = 1; i < numVerts; i++) {
			const vec3_c &v = scaledVerts[i];
			if(v.x < minX) minX = v.x; else if(v.x > maxX) maxX = v.x;
			if(v.y < minY) minY = v.y; else if(v.y > maxY) maxY = v.y;
			if(v.z < minZ) minZ = v.z; else if(v.z > maxZ) maxZ = v.z;
		}
		mesh->setPremadeAabb(btVector3(minX, minY, minZ), btVector3(maxX, maxY, maxZ));
	}

	static btOptimizedBvh *BT_FindInMemoryCachedBvh(unsigned __int64 hash64) {
		for(u32 i = 0; i < g_cachedBvhs.size(); i++) {
			if(g_cachedBvhs[i].hash64 == hash64) {
				return g_cachedBvhs[i].bvh;
			}
		}
		return 0;
	}

	static bool g_bvhCacheDirReady = false;

	static void BT_EnsureBvhCacheDir() {
		if(g_bvhCacheDirReady)
			return;
#ifdef _WIN32
		_mkdir("bvhcache");
#else
		mkdir("bvhcache", 0755);
#endif
		g_bvhCacheDirReady = true;
	}

	static btOptimizedBvh *BT_TryLoadDiskCachedBvh(const char *cachePath, unsigned __int64 hash64, u32 numVerts, u32 numIndices) {
		FILE *fp = fopen(cachePath, "rb");
		if(fp == 0)
			return 0;
		qioBvhCacheHeader_s hdr;
		if(fread(&hdr, sizeof(hdr), 1, fp) != 1) {
			fclose(fp);
			return 0;
		}
		if(hdr.magic != QIO_BVH_CACHE_MAGIC ||
			hdr.version != QIO_BVH_CACHE_VERSION ||
			hdr.bulletVersion != (u32)BT_BULLET_VERSION ||
			hdr.sizeofPtr != (u32)sizeof(void*) ||
			hdr.sizeofBvh != (u32)sizeof(btOptimizedBvh) ||
			hdr.numVerts != numVerts ||
			hdr.numIndices != numIndices ||
			hdr.payloadBytes < (u32)sizeof(btOptimizedBvh) ||
			hdr.payloadBytes > 256u * 1024u * 1024u) {
			fclose(fp);
			return 0;
		}
		void *alignedBuf = btAlignedAlloc(hdr.payloadBytes, 16);
		if(alignedBuf == 0) {
			fclose(fp);
			return 0;
		}
		const size_t nRead = fread(alignedBuf, 1, hdr.payloadBytes, fp);
		fclose(fp);
		if(nRead != hdr.payloadBytes || BT_HashBytesFNV1a32(alignedBuf, hdr.payloadBytes) != hdr.payloadChecksum) {
			btAlignedFree(alignedBuf);
			return 0;
		}

		btOptimizedBvh *bvh = btOptimizedBvh::deSerializeInPlace(alignedBuf, hdr.payloadBytes, false);
		if(bvh == 0) {
			btAlignedFree(alignedBuf);
			return 0;
		}
		btCachedBvhEntry_s &entry = g_cachedBvhs.pushBack();
		entry.hash64 = hash64;
		entry.alignedBuffer = alignedBuf;
		entry.bvh = bvh;
		return bvh;
	}

	static void BT_SaveDiskCachedBvh(const char *cachePath, unsigned __int64 hash64, u32 numVerts, u32 numIndices, const btOptimizedBvh *builtBvh) {
		if(builtBvh == 0)
			return;
		const unsigned serBytes = builtBvh->calculateSerializeBufferSize();
		if(serBytes < sizeof(btOptimizedBvh))
			return;
		void *alignedSerBuf = btAlignedAlloc(serBytes, 16);
		if(alignedSerBuf == 0)
			return;
		memset(alignedSerBuf, 0, serBytes);
		if(!builtBvh->serializeInPlace(alignedSerBuf, serBytes, false)) {
			btAlignedFree(alignedSerBuf);
			return;
		}

		BT_EnsureBvhCacheDir();
		qioBvhCacheHeader_s hdr;
		hdr.magic = QIO_BVH_CACHE_MAGIC;
		hdr.version = QIO_BVH_CACHE_VERSION;
		hdr.bulletVersion = (u32)BT_BULLET_VERSION;
		hdr.sizeofPtr = (u32)sizeof(void*);
		hdr.sizeofBvh = (u32)sizeof(btOptimizedBvh);
		hdr.numVerts = numVerts;
		hdr.numIndices = numIndices;
		hdr.payloadBytes = (u32)serBytes;
		hdr.payloadChecksum = BT_HashBytesFNV1a32(alignedSerBuf, serBytes);

		char tmpPath[256];
#ifdef _WIN32
		_snprintf(tmpPath, sizeof(tmpPath), "%s.%u.tmp", cachePath, (unsigned int)GetCurrentProcessId());
#else
		snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", cachePath);
#endif
		tmpPath[sizeof(tmpPath) - 1] = 0;
		FILE *fp = fopen(tmpPath, "wb");
		if(fp) {
			bool ok = (fwrite(&hdr, sizeof(hdr), 1, fp) == 1) &&
				(fwrite(alignedSerBuf, 1, serBytes, fp) == serBytes);
			fclose(fp);
			if(ok) {
#ifdef _WIN32
				if(!MoveFileExA(tmpPath, cachePath, MOVEFILE_REPLACE_EXISTING)) {
					remove(tmpPath);
				}
#else
				rename(tmpPath, cachePath);
#endif
			} else {
				remove(tmpPath);
			}
		}

		// Promote the serialized buffer directly into the in-memory BVH cache for 0 ms map reloads.
		btOptimizedBvh *memBvh = btOptimizedBvh::deSerializeInPlace(alignedSerBuf, serBytes, false);
		if(memBvh) {
			btCachedBvhEntry_s &entry = g_cachedBvhs.pushBack();
			entry.hash64 = hash64;
			entry.alignedBuffer = alignedSerBuf;
			entry.bvh = memBvh;
		} else {
			btAlignedFree(alignedSerBuf);
		}
	}

	static btBvhTriangleMeshShape *BT_CreateBvhShapeCached(const vec3_c *scaledVerts, u32 numVerts, const u32 *indices, u32 numIndices) {
		const u32 numTris = numIndices / 3;
		btTriangleIndexVertexArray *mesh = new btTriangleIndexVertexArray;

		btIndexedMesh subMesh;
		subMesh.m_numTriangles = numTris;
		subMesh.m_numVertices = numVerts;
		subMesh.m_vertexStride = sizeof(vec3_c);
		subMesh.m_vertexType = PHY_FLOAT;
		subMesh.m_vertexBase = (const byte*)scaledVerts;
		subMesh.m_indexType = PHY_INTEGER;
		subMesh.m_triangleIndexBase = (const byte*)indices;
		subMesh.m_triangleIndexStride = sizeof(int)*3;
		mesh->addIndexedMesh(subMesh);

		// Compute local AABB in one linear pass over unique vertices instead of Bullet's 6 brute-force triangle scans.
		BT_ComputeScaledMeshPremadeAabb(mesh, scaledVerts, numVerts);

		if(numTris < QIO_BVH_DISK_CACHE_MIN_TRIS) {
			return new btBvhTriangleMeshShape(mesh, true, true);
		}

		QIO_PROFILE_SCOPE("Bullet.StaticTriMeshBVH", g_core->Milliseconds);
		const unsigned __int64 hash64 = BT_ComputeGeometryHash64(scaledVerts, numVerts, indices, numIndices);

		btOptimizedBvh *cachedBvh = BT_FindInMemoryCachedBvh(hash64);
		char cachePath[128];
		sprintf(cachePath, "bvhcache/%08x%08x.bvh", (u32)(hash64 >> 32), (u32)(hash64 & 0xFFFFFFFFu));
		if(cachedBvh == 0) {
			cachedBvh = BT_TryLoadDiskCachedBvh(cachePath, hash64, numVerts, numIndices);
		}
		if(cachedBvh != 0) {
			btBvhTriangleMeshShape *shape = new btBvhTriangleMeshShape(mesh, true, false);
			shape->setOptimizedBvh(cachedBvh);
			return shape;
		}

		if(numTris > 1024) {
			g_core->Print("BT_CreateBvhShapeCached: building BVH for static mesh (%i tris, %i verts)...\n", numTris, numVerts);
		}
		btBvhTriangleMeshShape *shape = new btBvhTriangleMeshShape(mesh, true, true);
		BT_SaveDiskCachedBvh(cachePath, hash64, numVerts, numIndices, shape->getOptimizedBvh());
		return shape;
	}
}

void BT_ShutdownCachedBvhs() {
	for(u32 i = 0; i < g_cachedBvhs.size(); i++) {
		if(g_cachedBvhs[i].bvh) {
			g_cachedBvhs[i].bvh->~btOptimizedBvh();
		}
		if(g_cachedBvhs[i].alignedBuffer) {
			btAlignedFree(g_cachedBvhs[i].alignedBuffer);
		}
	}
	g_cachedBvhs.clear();
}

btBvhTriangleMeshShape *BT_CMSurfaceToBHV(const class cmSurface_c *sf) {
	if(sf->getNumIndices() == 0 || sf->getNumVerts() == 0) {
		g_core->RedWarning("BT_CMSurfaceToBHV: ignoring empty mesh\n");
		return 0;
	}
	sf->prepareScaledVerts(QIO_TO_BULLET);
	return BT_CreateBvhShapeCached(sf->getScaledVerts(), sf->getNumVerts(), sf->getIndices(), sf->getNumIndices());
}

btBvhTriangleMeshShape *BT_CModelTriMeshToBHV(const class cmTriMesh_i *triMesh) {
	if(triMesh->getNumIndices() == 0 || triMesh->getNumVerts() == 0) {
		g_core->RedWarning("BT_CModelTriMeshToBHV: ignoring empty mesh\n");
		return 0;
	}
	triMesh->precacheScaledVerts(QIO_TO_BULLET);
	return BT_CreateBvhShapeCached(triMesh->getScaledVerts(), triMesh->getNumVerts(), triMesh->getIndices(), triMesh->getNumIndices());
}

void BT_AddCModelToCompoundShape(btCompoundShape *compound, const class btTransform &localTrans, const class cMod_i *cmodel) {
	if(cmodel->isHull()) {
		const cmHull_i *h = cmodel->getHull();
		btConvexHullShape *shape = BT_CModelHullToConvex(h,0,0,false);
		compound->addChildShape(localTrans,shape);
	} else if(cmodel->isCompound()) {
		const cmCompound_i *cmCompound = cmodel->getCompound();
		for(u32 i = 0; i < cmCompound->getNumSubShapes(); i++) {
			const cMod_i *sub = cmCompound->getSubShapeN(i);
			BT_AddCModelToCompoundShape(compound,localTrans,sub);
		}
	}
}
btCollisionShape *BT_CModelToBulletCollisionShape(const class cMod_i *cModel, bool bIsStatic, class vec3_c *extraCenterOfMassOffset, const vec3_c *pScale) {
	if(cModel->isCompound()) {
		const cmCompound_i *cmCompound = cModel->getCompound();
		u32 numSubShapes = cmCompound->getNumSubShapes();
		if(numSubShapes == 1) {
			return BT_CModelToBulletCollisionShape(cmCompound->getSubShapeN(0),bIsStatic,extraCenterOfMassOffset,pScale);
		}
		btCompoundShape *btCompound = new btCompoundShape;
		for(u32 i = 0; i < numSubShapes; i++) {
			const cMod_i *cmSubModel = cmCompound->getSubShapeN(i);
			btCollisionShape *btSubmodel = BT_CModelToBulletCollisionShape(cmSubModel,bIsStatic,extraCenterOfMassOffset,pScale);
			if(btSubmodel == 0)
				continue;
			btTransform id;
			id.setIdentity();
			btCompound->addChildShape(id,btSubmodel);
		}
		return btCompound;
	} else if(cModel->isHull()) {
		return BT_CModelHullToConvex(cModel->getHull(),extraCenterOfMassOffset,pScale,bIsStatic);
	} else if(cModel->isTriMesh()) {
		if(bIsStatic) {
			return BT_CModelTriMeshToBHV(cModel->getTriMesh());
		} else {
			return BT_CModelTriMeshToConvex(cModel->getTriMesh(),extraCenterOfMassOffset,pScale);
		}
	} else if(cModel->isBBExts()) {
		aabb bb;
		cModel->getBounds(bb);
		vec3_c sizes = bb.getSizes();
		btBoxShape *box = new btBoxShape(btVector3(sizes.x*QIO_TO_BULLET*0.5f,sizes.y*QIO_TO_BULLET*0.5f,sizes.z*QIO_TO_BULLET*0.5f));
		return box;
	} else if(cModel->isBBMinsMaxs()) {
		aabb bb;
		cModel->getBounds(bb);
		vec3_c sizes = bb.getSizes();
		btBoxShape *box = new btBoxShape(btVector3(sizes.x*QIO_TO_BULLET*0.5f,sizes.y*QIO_TO_BULLET*0.5f,sizes.z*QIO_TO_BULLET*0.5f));
		return box;
	} else {
		g_core->RedWarning("BT_CModelToBulletCollisionShape: cModel %s has unsupported type\n",cModel->getName());
	}
	return 0;
}
