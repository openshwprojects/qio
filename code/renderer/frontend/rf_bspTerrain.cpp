/*
============================================================================
Copyright (C) 2026 V.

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
// rf_bspTerrain.cpp - BSP terrain patches with stitched level of detail
#include "rf_local.h"
#include "rf_drawCall.h"
#include "rf_bspTerrain.h"
#include <shared/bspTerrainPatch.h>
#include <shared/autoCvar.h>
#include <shared/trace.h>
#include <api/coreAPI.h>
#include <api/mtrAPI.h>
#include <api/materialSystemAPI.h>
#include <math/math.h>
#include <float.h>

static aCvar_c rf_bspTerrain_skip("rf_bspTerrain_skip","0");
// screen space error in pixels (at 640 width), like MoHAA "ter_error"
static aCvar_c rf_bspTerrain_error("rf_bspTerrain_error","4");
// maximum bintree depth used for view dependent splits (0..6)
static aCvar_c rf_bspTerrain_maxLOD("rf_bspTerrain_maxLOD","6");
// triangle pool size (internal nodes and leaves)
static aCvar_c rf_bspTerrain_maxTris("rf_bspTerrain_maxTris","131072");
// 1 = always draw full resolution
static aCvar_c rf_bspTerrain_fullRes("rf_bspTerrain_fullRes","0");
// retessellate when camera moved further than this
static aCvar_c rf_bspTerrain_moveThreshold("rf_bspTerrain_moveThreshold","16");
static aCvar_c rf_bspTerrain_lock("rf_bspTerrain_lock","0");
static aCvar_c rf_bspTerrain_printStats("rf_bspTerrain_printStats","0");
static aCvar_c rf_bspTerrain_showTris("rf_bspTerrain_showTris","0");

bspTerrain_c::bspTerrain_c() {
	numTris = 0;
	maxTris = 0;
	bOutOfTris = false;
	lastLODFactor = -1.f;
	lastLODViewCount = 0xFFFFFFFF;
	lastPVSStamp = 0;
	bLODValid = false;
	c_lastTessellationTris = 0;
	c_lastDrawnTris = 0;
	lastTessellationTime = 0.f;
}
bspTerrain_c::~bspTerrain_c() {
	for(u32 i = 0; i < batches.size(); i++) {
		delete batches[i];
	}
	batches.clear();
}
static void BSPT_GetTexCoordCorners(const mohTerrainPatch_s &p, vec2_c out[2][2]) {
	// texCoords are stored as [x][y][st] for the four patch corners
	const float *tc = p.texCoords;
	float sMin = tc[0], tMin = tc[1];
	for(u32 i = 0; i < 4; i++) {
		if(tc[i*2+0] < sMin)
			sMin = tc[i*2+0];
		if(tc[i*2+1] < tMin)
			tMin = tc[i*2+1];
	}
	// keep texture coordinates small (better precision), like MoHAA does
	sMin = floor(sMin);
	tMin = floor(tMin);
	for(u32 x = 0; x < 2; x++) {
		for(u32 y = 0; y < 2; y++) {
			out[x][y].set(tc[(x*2+y)*2+0] - sMin, tc[(x*2+y)*2+1] - tMin);
		}
	}
}
bool bspTerrain_c::init(const mohTerrainPatch_s *in, u32 numPatches, const arraySTD_c<class mtrAPI_i*> &materials,
						const arraySTD_c<class textureAPI_i*> &lightmaps) {
	srcPatches.resize(numPatches);
	if(numPatches) {
		memcpy(srcPatches.getArray(),in,numPatches*sizeof(mohTerrainPatch_s));
	}
	patches.resize(numPatches);
	for(u32 i = 0; i < numPatches; i++) {
		bspTerrainPatch_c &p = patches[i];
		const mohTerrainPatch_s &src = srcPatches[i];
		p.pvsStamp = 0;
		p.bVisible = false;
		p.bounds.clear();
		for(u32 j = 0; j < BSPTERRAIN_GRID_VERTS; j++) {
			p.bounds.addPoint(BSPT_GridPos(src,j));
		}
		// find (or create) batch for material and lightmap
		mtrAPI_i *mat = 0;
		if(src.shader < materials.size()) {
			mat = materials[src.shader];
		}
		if(mat == 0) {
			mat = g_ms->registerMaterial("noMaterial");
		}
		textureAPI_i *lightmap = 0;
		if(src.lightmap >= 0 && u32(src.lightmap) < lightmaps.size()) {
			lightmap = lightmaps[src.lightmap];
		}
		bspTerrainBatch_c *b = 0;
		for(u32 j = 0; j < batches.size(); j++) {
			if(batches[j]->mat == mat && batches[j]->lightmap == lightmap) {
				b = batches[j];
				p.batch = j;
				break;
			}
		}
		if(b == 0) {
			b = new bspTerrainBatch_c;
			b->mat = mat;
			b->lightmap = lightmap;
			p.batch = batches.size();
			batches.push_back(b);
		}
		p.firstVert = b->verts.size();
		b->patches.push_back(i);
		// add 9x9 vertices
		vec2_c tcCorners[2][2];
		BSPT_GetTexCoordCorners(src,tcCorners);
		// lightmap block of (lmapScale*8+1) texels starting at lmCoords inside a 128x128 lightmap
		float lmS = (float(src.lmCoords[0]) + 0.5f) / 128.f;
		float lmT = (float(src.lmCoords[1]) + 0.5f) / 128.f;
		float lmSize = float(src.scale * 8) / 128.f;
		b->verts.resize(p.firstVert + BSPTERRAIN_GRID_VERTS);
		for(u32 y = 0; y < BSPTERRAIN_GRID_SIZE; y++) {
			for(u32 x = 0; x < BSPTERRAIN_GRID_SIZE; x++) {
				u32 gi = BSPT_GridIndex(x,y);
				rVert_c &v = b->verts[p.firstVert + gi];
				float fx = float(x) / 8.f;
				float fy = float(y) / 8.f;
				v.xyz = BSPT_GridPos(src,gi);
				// bilinear interpolation of corner texture coordinates
				vec2_c tcY0 = tcCorners[0][0] * (1.f - fx) + tcCorners[1][0] * fx;
				vec2_c tcY1 = tcCorners[0][1] * (1.f - fx) + tcCorners[1][1] * fx;
				v.tc = tcY0 * (1.f - fy) + tcY1 * fy;
				v.lc.set(lmS + lmSize * fx, lmT + lmSize * fy);
				// normal from height differences
				u32 x0 = x > 0 ? x - 1 : x;
				u32 x1 = x < 8 ? x + 1 : x;
				u32 y0 = y > 0 ? y - 1 : y;
				u32 y1 = y < 8 ? y + 1 : y;
				float dzdx = (float(src.heightmap[y][x1]) - float(src.heightmap[y][x0])) * 2.f / (float(x1 - x0) * BSPTERRAIN_CELL_SIZE);
				float dzdy = (float(src.heightmap[y1][x]) - float(src.heightmap[y0][x])) * 2.f / (float(y1 - y0) * BSPTERRAIN_CELL_SIZE);
				v.normal.set(-dzdx,-dzdy,1.f);
				v.normal.normalize();
				v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
			}
		}
	}
	for(u32 i = 0; i < batches.size(); i++) {
		bspTerrainBatch_c *b = batches[i];
		// materials with CPU effects (deforms, some texgens) need CPU side vertices
		b->bUseGPUBuffers = (RF_MaterialNeedsCPU(b->mat) == false);
		if(b->bUseGPUBuffers) {
			b->verts.uploadToGPU();
		}
	}
	u32 wantTris = rf_bspTerrain_maxTris.getInt();
	if(wantTris < numPatches * 8)
		wantTris = numPatches * 8;
	tris.resize(wantTris);
	maxTris = wantTris;
	bLODValid = false;
	g_core->Print("bspTerrain_c::init: %i patches in %i batches\n",numPatches,batches.size());
	return false;
}
int bspTerrain_c::allocTri() {
	if(numTris >= maxTris) {
		bOutOfTris = true;
		return -1;
	}
	return numTris++;
}
void bspTerrain_c::setupRoots() {
	numTris = 0;
	bOutOfTris = false;
	for(u32 i = 0; i < patches.size(); i++) {
		bspTerrainRoot_s roots[2];
		BSPT_GetRootTriangles(srcPatches.getArray(),srcPatches.size(),i,roots);
		for(u32 r = 0; r < 2; r++) {
			int t = allocTri();
			// root triangles are always tris[patch*2+root], neighbours are encoded the same way
			bspTerrainTri_s &tri = tris[t];
			tri.pt[0] = roots[r].pt[0];
			tri.pt[1] = roots[r].pt[1];
			tri.pt[2] = roots[r].pt[2];
			tri.lod = 0;
			tri.node = 0;
			tri.root = r;
			tri.bSolid = true;
			tri.patch = i;
			tri.left = roots[r].leftNeighbor;
			tri.right = roots[r].rightNeighbor;
			tri.base = i*2 + (r ^ 1);
			tri.leftChild = -1;
			tri.rightChild = -1;
		}
	}
}
float bspTerrain_c::getLODFactor() const {
	float fovX = rf_camera.getProjDef().fovX;
	if(fovX < 1.f)
		fovX = 1.f;
	float error = rf_bspTerrain_error.getFloat();
	if(error < 0.1f)
		error = 0.1f;
	// variance (height error in world units) projected to screen pixels at 640 width
	return 320.f / (tan(DEG2RAD(fovX) * 0.5f) * error);
}
bool bspTerrain_c::needsSplit(const bspTerrainTri_s &t, const vec3_c &eye, float lodFactor) const {
	if(t.lod >= BSPTERRAIN_MAX_LOD)
		return false;
	const mohTerrainPatch_s &src = srcPatches[t.patch];
	u32 flags = BSPT_NodeFlags(src,t.root,t.node);
	if(flags & BSPTERRAIN_NODE_ALWAYS_SPLIT)
		return true;
	if(t.bSolid == false)
		return false;
	float variance = BSPT_NodeVariance(src,t.root,t.node);
	if(variance == 0.f)
		return false;
	if(flags & BSPTERRAIN_NODE_NO_LOD_SPLIT)
		return false;
	if(t.lod >= rf_bspTerrain_maxLOD.getInt())
		return false;
	if(rf_bspTerrain_fullRes.getInt())
		return true;
	// distance to the middle of the hypotenuse
	vec3_c mid = (BSPT_GridPos(src,t.pt[0]) + BSPT_GridPos(src,t.pt[1])) * 0.5f;
	float distSQ = mid.distSQ(eye);
	float maxDist = variance * lodFactor;
	return distSQ < maxDist * maxDist;
}
static inline void BSPT_ReplaceNeighbor(bspTerrainTri_s *tris, int n, int oldTri, int newTri) {
	if(n < 0)
		return;
	bspTerrainTri_s &nt = tris[n];
	if(nt.base == oldTri) {
		nt.base = newTri;
	} else if(nt.left == oldTri) {
		nt.left = newTri;
	} else if(nt.right == oldTri) {
		nt.right = newTri;
	}
}
// splits a single triangle (without its base neighbour)
void bspTerrain_c::splitNode(int t) {
	int l = allocTri();
	int r = allocTri();
	if(l < 0 || r < 0) {
		// pool is full; triangles allocated here are leaked until the next tessellation
		return;
	}
	bspTerrainTri_s *T = tris.getArray();
	bspTerrainTri_s &tri = T[t];
	u32 flags = 0;
	if(tri.lod < BSPTERRAIN_MAX_LOD) {
		flags = BSPT_NodeFlags(srcPatches[tri.patch],tri.root,tri.node);
	}
	byte mid = BSPT_GridMidpoint(tri.pt[0],tri.pt[1]);

	bspTerrainTri_s &L = T[l];
	L.pt[0] = tri.pt[1];
	L.pt[1] = tri.pt[2];
	L.pt[2] = mid;
	L.lod = tri.lod + 1;
	L.node = tri.node * 2 + 1;
	L.root = tri.root;
	L.patch = tri.patch;
	L.bSolid = (flags & BSPTERRAIN_NODE_LEFT_HOLE) == 0;
	L.base = tri.left;
	L.left = r;
	L.right = -1;
	L.leftChild = -1;
	L.rightChild = -1;

	bspTerrainTri_s &R = T[r];
	R.pt[0] = tri.pt[2];
	R.pt[1] = tri.pt[0];
	R.pt[2] = mid;
	R.lod = tri.lod + 1;
	R.node = tri.node * 2 + 2;
	R.root = tri.root;
	R.patch = tri.patch;
	R.bSolid = (flags & BSPTERRAIN_NODE_RIGHT_HOLE) == 0;
	R.base = tri.right;
	R.left = -1;
	R.right = l;
	R.leftChild = -1;
	R.rightChild = -1;

	// neighbours across our legs now border our children
	BSPT_ReplaceNeighbor(T,tri.left,t,l);
	BSPT_ReplaceNeighbor(T,tri.right,t,r);

	tri.leftChild = l;
	tri.rightChild = r;
}
// splits triangle together with its base neighbour (forcing the base to split
// first if it is coarser), so no cracks appear (the "diamond" rule)
void bspTerrain_c::split(int t) {
	if(tris[t].leftChild >= 0)
		return; // already split
	int b = tris[t].base;
	if(b >= 0 && tris[b].base != t) {
		split(b);
		if(bOutOfTris)
			return;
		b = tris[t].base;
	}
	splitNode(t);
	if(bOutOfTris)
		return;
	if(b >= 0) {
		if(tris[b].leftChild < 0) {
			splitNode(b);
			if(bOutOfTris)
				return;
		}
		bspTerrainTri_s *T = tris.getArray();
		int l = T[t].leftChild;
		int r = T[t].rightChild;
		int bl = T[b].leftChild;
		int br = T[b].rightChild;
		T[l].right = br;
		T[r].left = bl;
		T[bl].right = r;
		T[br].left = l;
	}
}
void bspTerrain_c::tessellate_r(int t, const vec3_c &eye, float lodFactor) {
	if(bOutOfTris)
		return;
	if(tris[t].leftChild < 0) {
		if(needsSplit(tris[t],eye,lodFactor) == false)
			return;
		split(t);
		if(tris[t].leftChild < 0)
			return;
	}
	// read children after split (tris array is not reallocated, but be safe)
	int l = tris[t].leftChild;
	int r = tris[t].rightChild;
	tessellate_r(l,eye,lodFactor);
	tessellate_r(r,eye,lodFactor);
}
bool bspTerrain_c::isPatchVisible(const bspTerrainPatch_c &p) const {
	// pvsStamp is set from the leaves of the current PVS; 0 stamp means "no PVS data" (draw everything)
	if(lastPVSStamp != 0 && p.pvsStamp != lastPVSStamp)
		return false;
	return true;
}
void bspTerrain_c::tessellate(const vec3_c &eye) {
	setupRoots();
	float lodFactor = getLODFactor();
	for(u32 i = 0; i < patches.size(); i++) {
		bspTerrainPatch_c &p = patches[i];
		p.bVisible = isPatchVisible(p);
		if(p.bVisible == false)
			continue;
		tessellate_r(i*2+0,eye,lodFactor);
		tessellate_r(i*2+1,eye,lodFactor);
	}
	if(bOutOfTris) {
		g_core->RedWarning("bspTerrain_c::tessellate: triangle pool exhausted (%i), increase rf_bspTerrain_maxTris\n",maxTris);
	}
	c_lastTessellationTris = numTris;
}
void bspTerrain_c::appendLeafTris_r(int t, bspTerrainBatch_c *b, u32 firstVert) {
	const bspTerrainTri_s &tri = tris[t];
	if(tri.leftChild >= 0) {
		appendLeafTris_r(tri.leftChild,b,firstVert);
		appendLeafTris_r(tri.rightChild,b,firstVert);
		return;
	}
	if(tri.bSolid == false)
		return;
	b->indices.push_back(firstVert + tri.pt[0]);
	b->indices.push_back(firstVert + tri.pt[1]);
	b->indices.push_back(firstVert + tri.pt[2]);
	c_lastDrawnTris++;
}
void bspTerrain_c::rebuildIndices() {
	c_lastDrawnTris = 0;
	for(u32 i = 0; i < batches.size(); i++) {
		bspTerrainBatch_c *b = batches[i];
		b->indices.setNullCount();
		for(u32 j = 0; j < b->patches.size(); j++) {
			u32 pn = b->patches[j];
			const bspTerrainPatch_c &p = patches[pn];
			if(p.bVisible == false)
				continue;
			appendLeafTris_r(pn*2+0,b,p.firstVert);
			appendLeafTris_r(pn*2+1,b,p.firstVert);
		}
		if(b->bUseGPUBuffers && b->indices.getNumIndices()) {
			b->indices.reUploadToGPU();
		}
	}
}
void bspTerrain_c::addDrawCalls() {
	if(rf_bspTerrain_skip.getInt())
		return;
	// level of detail is selected once per frame, by the main view
	// (mirrors, portals and shadow map passes reuse it)
	if(rf_camera.getPortalDepth() == 0 && lastLODViewCount != rf_draw3DViewCount && rf_bspTerrain_lock.getInt() == 0) {
		lastLODViewCount = rf_draw3DViewCount;
		const vec3_c &eye = rf_camera.getOrigin();
		float lodFactor = getLODFactor();
		float moveThreshold = rf_bspTerrain_moveThreshold.getFloat();
		static int lastFullRes = -1, lastMaxLOD = -1;
		bool bChanged = (bLODValid == false)
			|| eye.distSQ(lastLODOrigin) > moveThreshold * moveThreshold
			|| fabs(lodFactor - lastLODFactor) > 0.001f * lastLODFactor
			|| lastFullRes != rf_bspTerrain_fullRes.getInt()
			|| lastMaxLOD != rf_bspTerrain_maxLOD.getInt();
		// PVS change
		if(bChanged == false) {
			for(u32 i = 0; i < patches.size(); i++) {
				if(patches[i].bVisible != isPatchVisible(patches[i])) {
					bChanged = true;
					break;
				}
			}
		}
		if(bChanged) {
			int startTime = g_core->Milliseconds();
			tessellate(eye);
			rebuildIndices();
			lastTessellationTime = float(g_core->Milliseconds() - startTime);
			lastLODOrigin = eye;
			lastLODFactor = lodFactor;
			lastFullRes = rf_bspTerrain_fullRes.getInt();
			lastMaxLOD = rf_bspTerrain_maxLOD.getInt();
			bLODValid = true;
			if(rf_bspTerrain_printStats.getInt()) {
				printStats();
			}
		}
	}
	for(u32 i = 0; i < batches.size(); i++) {
		bspTerrainBatch_c *b = batches[i];
		if(b->indices.getNumIndices() == 0)
			continue;
		RF_AddDrawCall(&b->verts,&b->indices,b->mat,b->lightmap,b->mat->getSort(),true);
	}
}
void bspTerrain_c::printStats() const {
	g_core->Print("bspTerrain: %i patches, %i bintree nodes (pool %i), %i drawn triangles, %.0f ms\n",
		patches.size(),c_lastTessellationTris,maxTris,c_lastDrawnTris,lastTessellationTime);
}
void bspTerrain_c::getBounds(class aabb &out) const {
	out.clear();
	for(u32 i = 0; i < patches.size(); i++) {
		out.addBox(patches[i].bounds);
	}
}
struct bsptTraceCallback_s {
	trace_c *tr;
	const mohTerrainPatch_s *patch;
	bool bHit;
	void operator()(u32 i0, u32 i1, u32 i2) {
		if(tr->clipByTriangle(BSPT_GridPos(*patch,i0),BSPT_GridPos(*patch,i1),BSPT_GridPos(*patch,i2),true)) {
			bHit = true;
		}
	}
};
// traces against full resolution terrain (independent of the current LOD)
bool bspTerrain_c::traceRay(class trace_c &tr) {
	if(patches.size() == 0)
		return false;
	bool bHit = false;
	for(u32 i = 0; i < patches.size(); i++) {
		if(tr.getTraceBounds().intersect(patches[i].bounds) == false)
			continue;
		bsptTraceCallback_s cb;
		cb.tr = &tr;
		cb.patch = &srcPatches[i];
		cb.bHit = false;
		BSPT_IterateFullResTriangles(srcPatches.getArray(),srcPatches.size(),i,cb);
		if(cb.bHit)
			bHit = true;
	}
	return bHit;
}
