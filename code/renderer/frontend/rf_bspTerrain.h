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
// rf_bspTerrain.h - BSP terrain patches (MoHAA MOH_TERRAIN lump) with
// view dependent level of detail. Every patch is a pair of binary triangle
// trees; triangles are split depending on their height error (variance)
// and distance to the camera. A triangle is never split alone: the triangle
// sharing its hypotenuse (its "base", possibly in a neighbouring patch) is
// split together with it, so there are no T-junctions between LOD levels
// or between patches (the terrain is stitched).
#ifndef __RF_BSPTERRAIN_H__
#define __RF_BSPTERRAIN_H__

#include "../rVertexBuffer.h"
#include "../rIndexBuffer.h"
#include <shared/array.h>
#include <math/aabb.h>
#include <fileformats/bspFileFormat.h>

// one batch is drawn with a single drawcall; patches are grouped by material and lightmap
class bspTerrainBatch_c {
friend class bspTerrain_c;
	class mtrAPI_i *mat;
	class textureAPI_i *lightmap;
	rVertexBuffer_c verts;
	rIndexBuffer_c indices;
	arraySTD_c<u32> patches;
	bool bUseGPUBuffers;
public:
	bspTerrainBatch_c() {
		mat = 0;
		lightmap = 0;
		bUseGPUBuffers = false;
	}
};
class bspTerrainPatch_c {
friend class bspTerrain_c;
	aabb bounds;
	u32 batch;
	// index of the first of 81 vertices of this patch in batch vertex buffer
	u32 firstVert;
	// bsp vis stamp (set from leaves in the current PVS)
	u32 pvsStamp;
	// true if the patch was drawn by the last index buffers rebuild
	bool bVisible;
};
// binary triangle tree node
struct bspTerrainTri_s {
	// grid indices <0,81) in the patch heightmap: hypotenuse end, hypotenuse end, apex
	byte pt[3];
	byte lod;
	// node index in the patch variance tree (heap order, valid only for lod < BSPTERRAIN_MAX_LOD)
	byte node;
	byte root;
	// false for terrain holes
	bool bSolid;
	u16 patch;
	// neighbours across the left leg (pt[1],pt[2]), right leg (pt[2],pt[0]) and hypotenuse (pt[0],pt[1])
	int left;
	int right;
	int base;
	int leftChild;
	int rightChild;
};
class bspTerrain_c {
	// raw patch data from the bsp file
	arraySTD_c<mohTerrainPatch_s> srcPatches;
	arraySTD_c<bspTerrainPatch_c> patches;
	arraySTD_c<bspTerrainBatch_c*> batches;
	arraySTD_c<bspTerrainTri_s> tris;
	u32 numTris;
	u32 maxTris;
	bool bOutOfTris;
	// state used for the last tessellation
	vec3_c lastLODOrigin;
	vec3_c lastLODForward;
	float lastLODFactor;
	u32 lastLODViewCount;
	u32 lastPVSStamp;
	bool bLODValid;
	// for profiling and debugging
	u32 c_lastTessellationTris;
	u32 c_lastDrawnTris;
	float lastTessellationTime;

	int allocTri();
	void setupRoots();
	float getLODFactor() const;
	bool needsSplit(const bspTerrainTri_s &t, const vec3_c &eye, float lodFactor) const;
	void splitNode(int t);
	void split(int t);
	void tessellate_r(int t, const vec3_c &eye, float lodFactor);
	void tessellate(const vec3_c &eye);
	void appendLeafTris_r(int t, bspTerrainBatch_c *b, u32 firstVert);
	void rebuildIndices();
	bool isPatchVisible(const bspTerrainPatch_c &p) const;
public:
	bspTerrain_c();
	~bspTerrain_c();

	// materials and lightmaps are indexed by mohTerrainPatch_s::shader and lightmap
	bool init(const mohTerrainPatch_s *in, u32 numPatches, const arraySTD_c<class mtrAPI_i*> &materials,
		const arraySTD_c<class textureAPI_i*> &lightmaps);
	void setPatchPVSStamp(u32 patchNum, u32 stamp) {
		if(patchNum < patches.size())
			patches[patchNum].pvsStamp = stamp;
	}
	void setCurrentPVSStamp(u32 stamp) {
		lastPVSStamp = stamp;
	}
	u32 getNumPatches() const {
		return patches.size();
	}
	void addDrawCalls();
	bool traceRay(class trace_c &tr);
	void getBounds(class aabb &out) const;
	void printStats() const;
};

#endif // __RF_BSPTERRAIN_H__
