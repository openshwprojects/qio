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
// bspTerrainPatch.h - helpers shared by renderer and collision code for
// MoHAA-style BSP terrain patches (mohTerrainPatch_s, MOH_TERRAIN lump).
//
// Each patch is a 512x512 square made of 9x9 height samples (64 units apart),
// split into two root triangles. Every root triangle is the root of a binary
// triangle tree (bintree) 6 levels deep; the full resolution has 64 leaf
// triangles per root (128 per patch). Each internal bintree node has a packed
// u16 in mohTerrainPatch_s::vertFlags: low 11 bits are the node variance
// (height error used for LOD), the top 4 bits are node flags.
#ifndef __BSPTERRAINPATCH_H__
#define __BSPTERRAINPATCH_H__

#include <math/vec3.h>
#include <fileformats/bspFileFormat.h>

// patch flags (mohTerrainPatch_s::flags)
#define BSPTERRAIN_PATCH_FLIP			0x40
// root triangles use the NE-SW diagonal instead of the NW-SE one
#define BSPTERRAIN_PATCH_NEIGHBOR		0x80

// bintree node flags (top 4 bits of mohTerrainPatch_s::vertFlags)
// right child of this node is a hole (not drawn, not solid)
#define BSPTERRAIN_NODE_RIGHT_HOLE		1
// left child of this node is a hole
#define BSPTERRAIN_NODE_LEFT_HOLE		2
// never split this node because of LOD
#define BSPTERRAIN_NODE_NO_LOD_SPLIT	4
// always split this node (set for nodes with hole children)
#define BSPTERRAIN_NODE_ALWAYS_SPLIT	8

// 6 bintree levels below the root, 63 internal nodes per root triangle
#define BSPTERRAIN_MAX_LOD				6
#define BSPTERRAIN_NUM_NODES			63
#define BSPTERRAIN_GRID_SIZE			9
#define BSPTERRAIN_GRID_VERTS			(BSPTERRAIN_GRID_SIZE*BSPTERRAIN_GRID_SIZE)
#define BSPTERRAIN_CELL_SIZE			64.f
#define BSPTERRAIN_PATCH_SIZE			512.f

inline float BSPT_NodeVariance(const mohTerrainPatch_s &p, u32 root, u32 node) {
	return float(p.vertFlags[root][node] & 0x7FF);
}
inline u32 BSPT_NodeFlags(const mohTerrainPatch_s &p, u32 root, u32 node) {
	return (u32(p.vertFlags[root][node]) >> 12) & 0xF;
}
// grid index of sample (column x along +X, row y along +Y)
inline u32 BSPT_GridIndex(u32 x, u32 y) {
	return y * BSPTERRAIN_GRID_SIZE + x;
}
inline u32 BSPT_GridX(u32 index) {
	return index % BSPTERRAIN_GRID_SIZE;
}
inline u32 BSPT_GridY(u32 index) {
	return index / BSPTERRAIN_GRID_SIZE;
}
// grid index halfway between two grid samples (midpoint of a bintree hypotenuse)
inline u32 BSPT_GridMidpoint(u32 a, u32 b) {
	return BSPT_GridIndex((BSPT_GridX(a)+BSPT_GridX(b))/2,(BSPT_GridY(a)+BSPT_GridY(b))/2);
}
inline vec3_c BSPT_GridPos(const mohTerrainPatch_s &p, u32 index) {
	u32 x = BSPT_GridX(index);
	u32 y = BSPT_GridY(index);
	return vec3_c(
		float(int(p.x) * 64) + float(x) * BSPTERRAIN_CELL_SIZE,
		float(int(p.y) * 64) + float(y) * BSPTERRAIN_CELL_SIZE,
		float(p.baseZ) + float(p.heightmap[y][x]) * 2.f);
}
// Root bintree triangles of a patch.
// Triangle points are { hypotenuse end 0, hypotenuse end 1, apex }.
// The edge (pt[1],pt[2]) is the "left" leg and (pt[2],pt[0]) the "right" leg.
// Neighbours are encoded as (patchIndex*2 + rootIndex), -1 if there is none.
struct bspTerrainRoot_s {
	u32 pt[3];
	int leftNeighbor;
	int rightNeighbor;
};
// returns encoded root triangle of patch 'patchNum' that touches its
// edge 'dir' (0 = south, 1 = west, 2 = north, 3 = east)
inline int BSPT_RootTouchingEdge(const mohTerrainPatch_s *patches, u32 numPatches, int patchNum, u32 dir) {
	if(patchNum < 0 || u32(patchNum) >= numPatches)
		return -1;
	bool bNeighborFlag = (patches[patchNum].flags & BSPTERRAIN_PATCH_NEIGHBOR) != 0;
	switch(dir) {
		case 0:
			return patchNum*2;
		case 1:
			return patchNum*2 + (bNeighborFlag ? 0 : 1);
		case 2:
			return patchNum*2 + 1;
		case 3:
			return patchNum*2 + (bNeighborFlag ? 1 : 0);
	}
	return -1;
}
inline void BSPT_GetRootTriangles(const mohTerrainPatch_s *patches, u32 numPatches, u32 patchNum, bspTerrainRoot_s out[2]) {
	const mohTerrainPatch_s &p = patches[patchNum];
	const u32 i00 = BSPT_GridIndex(0,0);
	const u32 i10 = BSPT_GridIndex(8,0);
	const u32 i01 = BSPT_GridIndex(0,8);
	const u32 i11 = BSPT_GridIndex(8,8);
	bool bFlip = (p.flags & BSPTERRAIN_PATCH_FLIP) != 0;
	if((p.flags & BSPTERRAIN_PATCH_NEIGHBOR) == 0) {
		// diagonal from (0,0) to (8,8)
		out[0].pt[0] = bFlip ? i00 : i11;
		out[0].pt[1] = bFlip ? i11 : i00;
		out[0].pt[2] = i01;
		out[0].leftNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.west,1);
		out[0].rightNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.north,2);
		out[1].pt[0] = bFlip ? i11 : i00;
		out[1].pt[1] = bFlip ? i00 : i11;
		out[1].pt[2] = i10;
		out[1].leftNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.east,3);
		out[1].rightNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.south,0);
	} else {
		// diagonal from (8,0) to (0,8)
		out[0].pt[0] = bFlip ? i01 : i10;
		out[0].pt[1] = bFlip ? i10 : i01;
		out[0].pt[2] = i11;
		out[0].leftNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.north,2);
		out[0].rightNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.east,3);
		out[1].pt[0] = bFlip ? i10 : i01;
		out[1].pt[1] = bFlip ? i01 : i10;
		out[1].pt[2] = i00;
		out[1].leftNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.south,0);
		out[1].rightNeighbor = BSPT_RootTouchingEdge(patches,numPatches,p.west,1);
	}
}
// Calls cb(i0,i1,i2) (grid indices) for every solid triangle of the
// patch at full resolution. Nodes are split unless they are leaves, holes,
// flat (zero variance) or marked to never split. Splits do not propagate to
// neighbouring patches here, which is fine for collision meshes.
template<typename CALLBACK>
void BSPT_IterateFullResTriangles_r(const mohTerrainPatch_s &p, u32 root, u32 node, u32 lod,
									u32 p0, u32 p1, u32 p2, bool bSolid, CALLBACK &cb) {
	bool bSplit = false;
	u32 flags = 0;
	if(lod < BSPTERRAIN_MAX_LOD) {
		flags = BSPT_NodeFlags(p,root,node);
		if(flags & BSPTERRAIN_NODE_ALWAYS_SPLIT) {
			bSplit = true;
		} else if(bSolid && BSPT_NodeVariance(p,root,node) != 0.f && (flags & BSPTERRAIN_NODE_NO_LOD_SPLIT) == 0) {
			bSplit = true;
		}
	}
	if(bSplit == false) {
		if(bSolid) {
			cb(p0,p1,p2);
		}
		return;
	}
	u32 mid = BSPT_GridMidpoint(p0,p1);
	bool bLeftSolid = (flags & BSPTERRAIN_NODE_LEFT_HOLE) == 0;
	bool bRightSolid = (flags & BSPTERRAIN_NODE_RIGHT_HOLE) == 0;
	BSPT_IterateFullResTriangles_r(p,root,node*2+1,lod+1,p1,p2,mid,bLeftSolid,cb);
	BSPT_IterateFullResTriangles_r(p,root,node*2+2,lod+1,p2,p0,mid,bRightSolid,cb);
}
template<typename CALLBACK>
void BSPT_IterateFullResTriangles(const mohTerrainPatch_s *patches, u32 numPatches, u32 patchNum, CALLBACK &cb) {
	bspTerrainRoot_s roots[2];
	BSPT_GetRootTriangles(patches,numPatches,patchNum,roots);
	for(u32 r = 0; r < 2; r++) {
		BSPT_IterateFullResTriangles_r(patches[patchNum],r,0,0,roots[r].pt[0],roots[r].pt[1],roots[r].pt[2],true,cb);
	}
}

#endif // __BSPTERRAINPATCH_H__
