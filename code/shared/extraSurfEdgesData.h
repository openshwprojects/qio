/*
============================================================================
Copyright (C) 2012 V.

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
// extraSurfEdgesData.h - surface edges data for shadow volumes generation
#ifndef __EXTRASURFEDGESDATA_H__
#define __EXTRASURFEDGESDATA_H__

struct rEdge16_s {
	u16 verts[2];
	u16 tris[2];

	inline bool isMatched() const {
		return (tris[0] != tris[1]);
	}
};

struct extraSurfEdgesData_s {
	arraySTD_c<rEdge16_s> edges;
	u32 c_matchedEdges;
	arraySTD_c<int> hashHeads;
	arraySTD_c<int> hashNext;

	extraSurfEdgesData_s() {
		c_matchedEdges = 0;
	}
	void reserveEdges(u32 expectedEdges) {
		u32 hashSize = 64;
		while(hashSize < expectedEdges) {
			hashSize <<= 1;
		}
		hashHeads.resize(hashSize);
		hashHeads.setMemory(0xff); // -1
		hashNext.reserve(expectedEdges);
		edges.reserve(expectedEdges);
	}
	void rebuildEdgeHash(u32 newHashSize) {
		hashHeads.resize(newHashSize);
		hashHeads.setMemory(0xff);
		hashNext.resize(edges.size());
		u32 mask = newHashSize - 1;
		const rEdge16_s *arr = edges.getArray();
		for(u32 idx = 0; idx < edges.size(); idx++) {
			u32 v0 = arr[idx].verts[0];
			u32 v1 = arr[idx].verts[1];
			u32 lo = (v0 < v1) ? v0 : v1;
			u32 hi = (v0 < v1) ? v1 : v0;
			u32 h = ((lo * 73856093u) ^ (hi * 19349663u)) & mask;
			hashNext[idx] = hashHeads[h];
			hashHeads[h] = (int)idx;
		}
	}
	void addEdge(u32 triNum, u32 v0, u32 v1) {
		if(hashHeads.size() == 0) {
			reserveEdges(256);
		} else if(edges.size() >= hashHeads.size()) {
			rebuildEdgeHash(hashHeads.size() << 1);
		}
		u32 mask = hashHeads.size() - 1;
		u32 lo = (v0 < v1) ? v0 : v1;
		u32 hi = (v0 < v1) ? v1 : v0;
		u32 h = ((lo * 73856093u) ^ (hi * 19349663u)) & mask;

		for(int cur = hashHeads[h]; cur >= 0; cur = hashNext[cur]) {
			rEdge16_s &e = edges[cur];
			if(e.tris[0] != e.tris[1])
				continue; // already matched
			if((e.verts[0] == v0 && e.verts[1] == v1) || (e.verts[0] == v1 && e.verts[1] == v0)) {
				e.tris[1] = (u16)triNum;
				c_matchedEdges++;
				return;
			}
		}
		int newIdx = (int)edges.size();
		rEdge16_s &newEdge = edges.pushBack();
		newEdge.verts[0] = (u16)v0;
		newEdge.verts[1] = (u16)v1;
		newEdge.tris[0] = newEdge.tris[1] = (u16)triNum;
		hashNext.push_back(hashHeads[h]);
		hashHeads[h] = newIdx;
	}
	u32 getNumUnmatchedEdges() const {
		return edges.size() - c_matchedEdges;
	}
	const rEdge16_s *getArray() const {
		return edges.getArray();
	}
	u32 size() const {
		return edges.size();
	}
};

#endif // __EXTRASURFEDGESDATA_H__
