/*
============================================================================
Copyright (C) 2026 Qio Developers

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
============================================================================
*/
// staticModelLoadHelper.h - shared checksummed geometry cache, collision welding,
// and indexed per-material surface emission for static model loaders (.obj, .lwo, .ase, .3ds)
#ifndef __STATIC_MODEL_LOAD_HELPER_H__
#define __STATIC_MODEL_LOAD_HELPER_H__

#include <shared/str.h>
#include <shared/array.h>
#include <math/vec3.h>
#include <math/vec2.h>
#include <api/imgAPI.h>
#include <api/staticModelCreatorAPI.h>
#include <string.h>

struct staticModelTri_s {
	u32 posIdx[3];
	s32 tcIdx[3];
	u32 rawMtlIdx;
};

struct staticModelVertPairKey_s {
	u32 posIdx;
	s32 tcIdx;
	u32 outVertIdx;
};

inline u64 StaticModel_ComputeBytesHash64(const byte *data, u32 len) {
	u64 h = 14695981039346656037ULL;
	const u32 *words = (const u32*)data;
	u32 numWords = len >> 2;
	for(u32 i = 0; i < numWords; i++) {
		h ^= (u64)words[i];
		h *= 1099511628211ULL;
	}
	for(u32 i = (numWords << 2); i < len; i++) {
		h ^= (u64)data[i];
		h *= 1099511628211ULL;
	}
	return h;
}

inline u32 StaticModel_NextPow2(u32 v) {
	u32 p = 64;
	while(p < v) {
		p <<= 1;
	}
	return p;
}

inline bool StaticModel_IsIgnoredCollisionMaterial(const char *matName) {
	return !_stricmp(matName, "textures/common/collision") || !_stricmp(matName, "textures/common/collision_metal");
}

inline u32 StaticModel_FindOrAddMaterial(arraySTD_c<str> &list, const char *name) {
	for(u32 i = 0; i < list.size(); i++) {
		if(!_stricmp(list[i].c_str(), name)) {
			return i;
		}
	}
	u32 idx = list.size();
	list.push_back(name);
	return idx;
}

inline void StaticModel_EmitWeldedCollisionMesh(
	const arraySTD_c<vec3_c> &positions,
	const arraySTD_c<staticModelTri_s> &trisArr,
	staticModelCreatorAPI_i *out)
{
	const u32 numTris = trisArr.size();
	const u32 numRawPos = positions.size();
	if(numTris == 0 || numRawPos == 0) {
		return;
	}

	arraySTD_c<u32> posRemap;
	posRemap.resize(numRawPos);
	memset(posRemap.getArray(), 0xFF, numRawPos * sizeof(u32));

	u32 hashSize = StaticModel_NextPow2(numRawPos * 2 + 16);
	u32 hashMask = hashSize - 1;
	arraySTD_c<s32> hashBuckets;
	hashBuckets.resize(hashSize);
	memset(hashBuckets.getArray(), 0xFF, hashSize * sizeof(s32));

	arraySTD_c<vec3_c> weldedVerts;
	weldedVerts.reserve(numRawPos < numTris ? numRawPos : (numTris + 16));

	const vec3_c *rawPos = positions.getArray();
	const staticModelTri_s *tris = trisArr.getArray();

	out->resizeIndices(numTris * 3);

	for(u32 t = 0; t < numTris; t++) {
		const staticModelTri_s &tri = tris[t];
		for(u32 k = 0; k < 3; k++) {
			u32 rawIdx = tri.posIdx[k];
			u32 mapped = posRemap[rawIdx];
			if(mapped == 0xFFFFFFFFu) {
				const vec3_c &v = rawPos[rawIdx];
				const u32 *bits = (const u32*)&v.x;
				u32 h = (bits[0] * 73856093u) ^ (bits[1] * 19349663u) ^ (bits[2] * 83492791u);
				u32 slot = h & hashMask;
				for(;;) {
					s32 existing = hashBuckets[slot];
					if(existing < 0) {
						mapped = weldedVerts.size();
						weldedVerts.push_back(v);
						hashBuckets[slot] = (s32)mapped;
						break;
					}
					const u32 *ebits = (const u32*)&weldedVerts[(u32)existing].x;
					if(ebits[0] == bits[0] && ebits[1] == bits[1] && ebits[2] == bits[2]) {
						mapped = (u32)existing;
						break;
					}
					slot = (slot + 1) & hashMask;
				}
				posRemap[rawIdx] = mapped;
			}
			out->setIndex(t * 3 + k, mapped);
		}
	}

	const u32 numWelded = weldedVerts.size();
	out->resizeVerts(numWelded);
	for(u32 i = 0; i < numWelded; i++) {
		out->setVertexPos(i, weldedVerts[i]);
	}
	out->recalcBoundingBoxes();
}

inline void StaticModel_EmitCoalescedRenderSurfaces(
	const arraySTD_c<vec3_c> &positionsArr,
	const arraySTD_c<vec2_c> &texCoordsArr,
	const arraySTD_c<staticModelTri_s> &trisArr,
	const arraySTD_c<str> &groupMatNames,
	const arraySTD_c<u32> &groupTriCounts,
	const arraySTD_c<s32> &rawMtlToGroup,
	staticModelCreatorAPI_i *out,
	bool prefetchTextures = true)
{
	const u32 numTris = trisArr.size();
	const u32 numGroups = groupMatNames.size();
	if(numTris == 0 || positionsArr.size() == 0 || numGroups == 0) {
		return;
	}

	if(prefetchTextures && g_img && numGroups >= 2) {
		arraySTD_c<str> prefetchNames;
		prefetchNames.reserve(numGroups * 2);
		for(u32 g = 0; g < numGroups; g++) {
			prefetchNames.push_back(groupMatNames[g]);
			str normalCandidate = groupMatNames[g];
			const char *ext = normalCandidate.getExt();
			if(ext && _stricmp(ext, "vmt")) {
				normalCandidate.stripExtension();
			}
			normalCandidate.append("_n");
			if(g_img->isImagePresent(normalCandidate.c_str())) {
				prefetchNames.push_back(normalCandidate);
			}
		}
		arraySTD_c<const char*> prefetchPtrs;
		prefetchPtrs.resize(prefetchNames.size());
		for(u32 i = 0; i < prefetchNames.size(); i++) {
			prefetchPtrs[i] = prefetchNames[i].c_str();
		}
		g_img->prefetchImages(prefetchPtrs.getArray(), prefetchPtrs.size());
	}

	const vec3_c *positions = positionsArr.getArray();
	const vec2_c *texCoords = texCoordsArr.getArray();
	const staticModelTri_s *tris = trisArr.getArray();
	const vec2_c zeroTC(0.0f, 0.0f);

	if(!out->hasPerSurfaceFunctionsImplemented()) {
		for(u32 t = 0; t < numTris; t++) {
			const staticModelTri_s &tri = tris[t];
			s32 g = rawMtlToGroup[tri.rawMtlIdx];
			if(g < 0) {
				continue;
			}
			simpleVert_s v0, v1, v2;
			v0.xyz = positions[tri.posIdx[0]];
			v1.xyz = positions[tri.posIdx[1]];
			v2.xyz = positions[tri.posIdx[2]];
			v0.tc = (tri.tcIdx[0] >= 0) ? texCoords[tri.tcIdx[0]] : zeroTC;
			v1.tc = (tri.tcIdx[1] >= 0) ? texCoords[tri.tcIdx[1]] : zeroTC;
			v2.tc = (tri.tcIdx[2] >= 0) ? texCoords[tri.tcIdx[2]] : zeroTC;
			out->addTriangle(groupMatNames[(u32)g].c_str(), v0, v1, v2);
		}
		return;
	}

	arraySTD_c<u32> groupOffsets;
	groupOffsets.resize(numGroups + 1);
	groupOffsets[0] = 0;
	for(u32 g = 0; g < numGroups; g++) {
		groupOffsets[g + 1] = groupOffsets[g] + groupTriCounts[g];
	}
	arraySTD_c<u32> writeCursor = groupOffsets;
	arraySTD_c<u32> sortedTriIndices;
	sortedTriIndices.resize(groupOffsets[numGroups]);
	for(u32 t = 0; t < numTris; t++) {
		s32 g = rawMtlToGroup[tris[t].rawMtlIdx];
		if(g >= 0) {
			sortedTriIndices[writeCursor[(u32)g]++] = t;
		}
	}

	out->setNumSurfs(numGroups);

	arraySTD_c<staticModelVertPairKey_s> hashTable;
	arraySTD_c<u32> surfPosIndices;
	arraySTD_c<s32> surfTCIndices;
	arraySTD_c<u32> surfIndices;
	arraySTD_c<u32> builtSurfGroupIdx;
	builtSurfGroupIdx.reserve(numGroups);

	u32 outSurfIdx = 0;
	for(u32 g = 0; g < numGroups; g++) {
		const u32 triBegin = groupOffsets[g];
		const u32 triEnd = groupOffsets[g + 1];
		const u32 triCount = triEnd - triBegin;
		if(triCount == 0) {
			continue;
		}

		const u32 maxCornerVerts = triCount * 3;
		const u32 hashCap = StaticModel_NextPow2(maxCornerVerts * 2 + 16);
		const u32 hashMask = hashCap - 1;
		if(hashTable.size() < hashCap) {
			hashTable.resize(hashCap);
		}
		for(u32 i = 0; i < hashCap; i++) {
			hashTable[i].posIdx = 0xFFFFFFFFu;
		}

		surfPosIndices.clear();
		surfTCIndices.clear();
		surfPosIndices.reserve(maxCornerVerts);
		surfTCIndices.reserve(maxCornerVerts);
		surfIndices.resize(maxCornerVerts);

		u32 *idxOut = surfIndices.getArray();
		for(u32 ti = triBegin; ti < triEnd; ti++) {
			const staticModelTri_s &tri = tris[sortedTriIndices[ti]];
			for(u32 k = 0; k < 3; k++) {
				const u32 pIdx = tri.posIdx[k];
				const s32 tIdx = tri.tcIdx[k];
				u32 h = (pIdx * 2654435761u) ^ ((u32)(tIdx + 2) * 2246822519u);
				u32 slot = h & hashMask;
				u32 vOut;
				for(;;) {
					staticModelVertPairKey_s &entry = hashTable[slot];
					if(entry.posIdx == 0xFFFFFFFFu) {
						vOut = surfPosIndices.size();
						entry.posIdx = pIdx;
						entry.tcIdx = tIdx;
						entry.outVertIdx = vOut;
						surfPosIndices.push_back(pIdx);
						surfTCIndices.push_back(tIdx);
						break;
					}
					if(entry.posIdx == pIdx && entry.tcIdx == tIdx) {
						vOut = entry.outVertIdx;
						break;
					}
					slot = (slot + 1) & hashMask;
				}
				*idxOut++ = vOut;
			}
		}

		const u32 numSurfVerts = surfPosIndices.size();
		out->resizeSurfaceVerts(outSurfIdx, numSurfVerts);
		for(u32 v = 0; v < numSurfVerts; v++) {
			const vec3_c &xyz = positions[surfPosIndices[v]];
			const vec2_c &st = (surfTCIndices[v] >= 0) ? texCoords[surfTCIndices[v]] : zeroTC;
			out->setSurfaceVert(outSurfIdx, v, &xyz.x, &st.x);
		}
		out->setSurfaceIndicesU32(outSurfIdx, maxCornerVerts, surfIndices.getArray());
		builtSurfGroupIdx.push_back(g);
		outSurfIdx++;
	}

	if(outSurfIdx < numGroups) {
		out->setNumSurfs(outSurfIdx);
	}
	out->recalcBoundingBoxes();

	for(u32 s = 0; s < outSurfIdx; s++) {
		out->setSurfaceMaterial(s, groupMatNames[builtSurfGroupIdx[s]].c_str());
	}
}

// Direct render emission when rawMtlNames are already final resolved material names (e.g. LWO, ASE, 3DS).
inline void StaticModel_EmitDirectRenderSurfaces(
	const arraySTD_c<vec3_c> &positions,
	const arraySTD_c<vec2_c> &texCoords,
	const arraySTD_c<staticModelTri_s> &trisArr,
	const arraySTD_c<str> &rawMtlNames,
	staticModelCreatorAPI_i *out,
	bool prefetchTextures = false)
{
	const u32 numTris = trisArr.size();
	const u32 numRawMtls = rawMtlNames.size();
	if(numTris == 0 || positions.size() == 0 || numRawMtls == 0) {
		return;
	}

	arraySTD_c<u32> rawMtlTriCounts;
	rawMtlTriCounts.resize(numRawMtls);
	rawMtlTriCounts.nullMemory();
	const staticModelTri_s *tris = trisArr.getArray();
	for(u32 t = 0; t < numTris; t++) {
		rawMtlTriCounts[tris[t].rawMtlIdx]++;
	}

	arraySTD_c<s32> rawMtlToGroup;
	rawMtlToGroup.resize(numRawMtls);
	for(u32 i = 0; i < numRawMtls; i++) {
		rawMtlToGroup[i] = -1;
	}

	arraySTD_c<str> groupMatNames;
	arraySTD_c<u32> groupTriCounts;
	for(u32 m = 0; m < numRawMtls; m++) {
		if(rawMtlTriCounts[m] == 0) {
			continue;
		}
		const str &matName = rawMtlNames[m];
		if(StaticModel_IsIgnoredCollisionMaterial(matName.c_str())) {
			continue;
		}
		s32 groupIdx = -1;
		for(u32 g = 0; g < groupMatNames.size(); g++) {
			if(!_stricmp(groupMatNames[g].c_str(), matName.c_str())) {
				groupIdx = (s32)g;
				break;
			}
		}
		if(groupIdx < 0) {
			groupIdx = (s32)groupMatNames.size();
			groupMatNames.push_back(matName);
			groupTriCounts.push_back(0);
		}
		rawMtlToGroup[m] = groupIdx;
		groupTriCounts[(u32)groupIdx] += rawMtlTriCounts[m];
	}

	StaticModel_EmitCoalescedRenderSurfaces(
		positions, texCoords, trisArr,
		groupMatNames, groupTriCounts, rawMtlToGroup,
		out, prefetchTextures);
}

#endif // __STATIC_MODEL_LOAD_HELPER_H__
