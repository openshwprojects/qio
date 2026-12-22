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
// lwoLoader.cpp
#include <shared/array.h>
#include <shared/str.h>
#include <shared/readStream.h>
#include <shared/autoCvar.h>
#include <math/aabb.h>
#include <math/vec3.h>
#include <math/vec2.h>
#include <api/coreAPI.h>
#include <api/staticModelCreatorAPI.h>
#include "staticModelLoadHelper.h"

#define LWO_IDENT (('M'<<24) + ('R'<<16) + ('O'<<8) + 'F')
#define LWO_LWO2 (('2'<<24) + ('O'<<16) + ('W'<<8) + 'L')
#define LWO_TAGS (('S'<<24) + ('G'<<16) + ('A'<<8) + 'T')
#define LWO_LAYR (('R'<<24) + ('Y'<<16) + ('A'<<8) + 'L')
#define LWO_POINTS (('S'<<24) + ('T'<<16) + ('N'<<8) + 'P')
#define LWO_BBOX (('X'<<24) + ('O'<<16) + ('B'<<8) + 'B')
#define LWO_POLS (('S'<<24) + ('L'<<16) + ('O'<<8) + 'P')
#define LWO_FACE (('E'<<24) + ('C'<<16) + ('A'<<8) + 'F')
#define LWO_PTAG (('G'<<24) + ('A'<<16) + ('T'<<8) + 'P')
#define LWO_SURF (('F'<<24) + ('R'<<16) + ('U'<<8) + 'S')
#define LWO_VMAP (('P'<<24) + ('A'<<16) + ('M'<<8) + 'V')
#define LWO_VMAD (('D'<<24) + ('A'<<16) + ('M'<<8) + 'V')
#define LWO_TXUV (('V'<<24) + ('U'<<16) + ('X'<<8) + 'T')

static aCvar_c lwo_verbose("lwo_verbose", "0");

namespace {

static void LWO_ReadLWOName(class readStream_c &r, str &out) {
	r.readByteString(out);
	if(r.getPos() & 1) {
		r.skipBytes(1);
	}
}

#define SWAP16(x) ( (((x) & 0xff) << 8) | ((unsigned short)(x) >> 8) )
#define SWAP32(x) ( ((x) << 24) | \
         (((x) << 8) & 0x00ff0000) | \
         (((x) >> 8) & 0x0000ff00) | \
         (((u32)(x)) >> 24) )

static inline s32 LWO_SwapS32(s32 i) {
	return (s32)SWAP32((u32)i);
}
static inline s16 LWO_SwapS16(s16 i) {
	return (s16)SWAP16((u16)i);
}
static inline u32 LWO_ReadLWOVertIndex(class readStream_c &r) {
	int i = (unsigned char)r.readChar();
	int ret;
	if(i == 0xff) {
		i += ((unsigned char)r.readChar() << 8);
		i += ((unsigned char)r.readChar() << 16);
		i += ((unsigned char)r.readChar() << 24);
		ret = LWO_SwapS32(i) & 0x00FFFFFF;
	} else {
		i += ((unsigned char)r.readChar() << 8);
		ret = (u16)LWO_SwapS16((s16)i);
	}
	return (u32)ret;
}

struct lwoTag_s {
	u32 polyNum;
	u32 tagNum;
};
struct lwoVMap_s {
	u32 vertNum;
	float tc[2];
};
struct lwoVMad_s {
	u32 vertNum;
	u32 polyNum;
	float tc[2];
};
struct lwoVMadHashEntry_s {
	u32 polyNum;
	u32 vertNum;
	s32 tcIdx;
};

#define LWO_MAX_POLYGON_VERTICES 16
struct lwoPoly_s {
	u32 flags;
	u32 numVerts;
	u32 vertices[LWO_MAX_POLYGON_VERTICES];
};

struct lwoParsedGeometry_s {
	str fname;
	u32 fileLen;
	u64 contentHash;
	bool valid;
	arraySTD_c<vec3_c> positions;
	arraySTD_c<vec2_c> texCoords;
	arraySTD_c<str> rawMtlNames;
	arraySTD_c<staticModelTri_s> tris;

	lwoParsedGeometry_s() : fileLen(0), contentHash(0), valid(false) {}

	void reset() {
		fname.clear();
		fileLen = 0;
		contentHash = 0;
		valid = false;
		positions.clear();
		texCoords.clear();
		rawMtlNames.clear();
		tris.clear();
	}
};

static lwoParsedGeometry_s g_cachedLwoGeometry;

static bool LWO_ParseStream(const char *fname, readStream_c &r, u64 contentHash, lwoParsedGeometry_s &outGeom) {
	outGeom.reset();
	int ident = r.readS32();
	if(ident != LWO_IDENT) {
		g_core->RedWarning("MOD_LoadLWO: %s has bad ident\n", fname);
		return true;
	}
	u32 streamLen = r.getTotalLen();
	u32 fileDataLen = r.swReadU32();
	if(streamLen != fileDataLen + 8) {
		g_core->RedWarning("MOD_LoadLWO: WARNING : %s has bad filelen (%i, should be %i)\n", fname, fileDataLen, streamLen - 8);
	}
	int id = r.readS32();
	if(id != LWO_LWO2) {
		g_core->RedWarning("MOD_LoadLWO: %s has bad second ident (LWO2 expected)\n", fname);
		return true;
	}

	arraySTD_c<lwoTag_s> tags;
	arraySTD_c<lwoVMap_s> vMaps;
	arraySTD_c<lwoVMad_s> vMads;
	arraySTD_c<lwoPoly_s> polys;

	while(r.isAtEOF() == false) {
		int secIdent = r.readS32();
		u32 secLen = r.swReadU32();
		u32 secDataEndPos = r.getPos() + secLen;
		if(secDataEndPos > streamLen) {
			secDataEndPos = streamLen;
		}
		if(secIdent == LWO_TAGS) {
			while(r.getPos() < secDataEndPos) {
				str tagName;
				LWO_ReadLWOName(r, tagName);
				tagName.backSlashesToSlashes();
				outGeom.rawMtlNames.push_back(tagName);
			}
		} else if(secIdent == LWO_POINTS) {
			if(outGeom.positions.size()) {
				g_core->Print("MOD_LoadLWO: LWO_POINTS section found more than once! Part of model geometry might be missing in %s\n", fname);
			}
			u32 numPoints = secLen / 12;
			outGeom.positions.resize(numPoints);
			for(u32 i = 0; i < numPoints; i++) {
				r.swReadVec3(outGeom.positions[i]);
				// swap YZ - the same thing is done by Doom3
				outGeom.positions[i].swapYZ();
			}
		} else if(secIdent == LWO_POLS) {
			int faceIdent = r.readS32();
			if(faceIdent != LWO_FACE) {
				g_core->Print("MOD_LoadLWO: expected FACE ident in %s at %i\n", fname, r.getPos() - 4);
			}
			polys.reserve((secLen / 8) + 16);
			while(r.getPos() < secDataEndPos) {
				u32 numVerts = r.swReadU16();
				u32 flags = (0xFC00 & numVerts) >> 10;
				numVerts = 0x03FF & numVerts;
				if(numVerts >= LWO_MAX_POLYGON_VERTICES) {
					g_core->Print("MOD_LoadLWO: LWO_MAX_POLYGON_VERTICES (%i) exceeded (%i) in model %s\n",
						LWO_MAX_POLYGON_VERTICES, numVerts, fname);
					return true;
				}
				lwoPoly_s newPoly;
				newPoly.numVerts = numVerts;
				newPoly.flags = flags;
				for(u32 i = 0; i < numVerts; i++) {
					newPoly.vertices[i] = LWO_ReadLWOVertIndex(r);
				}
				polys.push_back(newPoly);
			}
		} else if(secIdent == LWO_PTAG) {
			int tagID = r.readS32();
			if(tagID == LWO_SURF) {
				tags.reserve(tags.size() + (secLen / 4) + 16);
				while(r.getPos() < secDataEndPos) {
					lwoTag_s nt;
					nt.polyNum = LWO_ReadLWOVertIndex(r);
					nt.tagNum = r.swReadU16();
					tags.push_back(nt);
				}
			}
		} else if(secIdent == LWO_VMAP) {
			int mapID = r.readS32();
			int numDim = r.swReadU16();
			str mapName;
			LWO_ReadLWOName(r, mapName);
			if(mapID == LWO_TXUV && numDim == 2) {
				vMaps.reserve(vMaps.size() + ((secDataEndPos - r.getPos()) / 10) + 16);
				while(r.getPos() < secDataEndPos) {
					lwoVMap_s newMap;
					newMap.vertNum = LWO_ReadLWOVertIndex(r);
					newMap.tc[0] = r.swReadFloat();
					newMap.tc[1] = -r.swReadFloat();
					vMaps.push_back(newMap);
				}
			}
		} else if(secIdent == LWO_VMAD) {
			int mapID = r.readS32();
			int numDim = r.swReadU16();
			str mapName;
			LWO_ReadLWOName(r, mapName);
			if(mapID == LWO_TXUV && numDim == 2) {
				vMads.reserve(vMads.size() + ((secDataEndPos - r.getPos()) / 12) + 16);
				while(r.getPos() < secDataEndPos) {
					lwoVMad_s newMad;
					newMad.vertNum = LWO_ReadLWOVertIndex(r);
					newMad.polyNum = LWO_ReadLWOVertIndex(r);
					newMad.tc[0] = r.swReadFloat();
					newMad.tc[1] = -r.swReadFloat();
					vMads.push_back(newMad);
				}
			}
		}
		// LWO2 IFF chunks are 2-byte aligned
		if(secDataEndPos & 1) {
			secDataEndPos++;
			if(secDataEndPos > streamLen) {
				secDataEndPos = streamLen;
			}
		}
		r.setPos(secDataEndPos);
	}

	const u32 numPoints = outGeom.positions.size();
	if(numPoints == 0 || tags.size() == 0) {
		outGeom.fname = fname;
		outGeom.fileLen = streamLen;
		outGeom.contentHash = contentHash;
		outGeom.valid = true;
		return false;
	}

	u32 fallbackMtlIdx = 0;
	if(outGeom.rawMtlNames.size() == 0) {
		outGeom.rawMtlNames.push_back(str("defaultMaterial"));
	} else {
		fallbackMtlIdx = outGeom.rawMtlNames.size();
		outGeom.rawMtlNames.push_back(str("defaultMaterial"));
	}

	outGeom.texCoords.reserve(vMaps.size() + vMads.size() + 16);

	// O(|vMaps|) flat index: vertNum -> texCoord index (first-match semantics)
	arraySTD_c<s32> pointTCIdx;
	pointTCIdx.resize(numPoints);
	memset(pointTCIdx.getArray(), 0xFF, numPoints * sizeof(s32));
	const lwoVMap_s *vMapArr = vMaps.getArray();
	for(u32 i = 0; i < vMaps.size(); i++) {
		u32 vn = vMapArr[i].vertNum;
		if(vn < numPoints && pointTCIdx[vn] < 0) {
			s32 tcIdx = (s32)outGeom.texCoords.size();
			outGeom.texCoords.push_back(vec2_c(vMapArr[i].tc[0], vMapArr[i].tc[1]));
			pointTCIdx[vn] = tcIdx;
		}
	}

	// O(|vMads|) open-addressed hash table: (polyNum, vertNum) -> texCoord index (first-match semantics)
	arraySTD_c<lwoVMadHashEntry_s> vMadHash;
	u32 vMadHashMask = 0;
	const bool hasVMads = (vMads.size() > 0);
	if(hasVMads) {
		u32 cap = StaticModel_NextPow2(vMads.size() * 2 + 16);
		vMadHashMask = cap - 1;
		vMadHash.resize(cap);
		for(u32 i = 0; i < cap; i++) {
			vMadHash[i].polyNum = 0xFFFFFFFFu;
		}
		const lwoVMad_s *vMadArr = vMads.getArray();
		for(u32 i = 0; i < vMads.size(); i++) {
			u32 pn = vMadArr[i].polyNum;
			u32 vn = vMadArr[i].vertNum;
			u32 slot = ((pn * 2654435761u) ^ (vn * 2246822519u)) & vMadHashMask;
			for(;;) {
				lwoVMadHashEntry_s &e = vMadHash[slot];
				if(e.polyNum == 0xFFFFFFFFu) {
					s32 tcIdx = (s32)outGeom.texCoords.size();
					outGeom.texCoords.push_back(vec2_c(vMadArr[i].tc[0], vMadArr[i].tc[1]));
					e.polyNum = pn;
					e.vertNum = vn;
					e.tcIdx = tcIdx;
					break;
				}
				if(e.polyNum == pn && e.vertNum == vn) {
					break; // preserve first-match
				}
				slot = (slot + 1) & vMadHashMask;
			}
		}
	}

	outGeom.tris.reserve(tags.size());
	const lwoTag_s *t = tags.getArray();
	for(u32 i = 0; i < tags.size(); i++, t++) {
		if(t->polyNum >= polys.size()) {
			g_core->Print("MOD_LoadLWO: t->polyNum >= polys.size() ! (%i >= %i) in model %s, skipping polygon\n",
				t->polyNum, polys.size(), fname);
			continue;
		}
		const lwoPoly_s &p = polys[t->polyNum];
		if(p.numVerts != 3) {
			if(lwo_verbose.getInt()) {
				g_core->RedWarning("MOD_LoadLWO: poly %i has %i vertices - ignoring (model file %s)\n", t->polyNum, p.numVerts, fname);
			}
			continue;
		}
		staticModelTri_s tri;
		tri.rawMtlIdx = (t->tagNum < fallbackMtlIdx) ? t->tagNum : fallbackMtlIdx;
		for(u32 j = 0; j < 3; j++) {
			u32 vertNum = p.vertices[j];
			if(vertNum >= numPoints) {
				g_core->RedWarning("MOD_LoadLWO: point index %i out of range <0,%i) (vertex %i, model %s)\n", vertNum, numPoints, j, fname);
				return true;
			}
			tri.posIdx[j] = vertNum;
			s32 tcIdx = -1;
			if(hasVMads) {
				u32 slot = ((t->polyNum * 2654435761u) ^ (vertNum * 2246822519u)) & vMadHashMask;
				for(;;) {
					const lwoVMadHashEntry_s &e = vMadHash[slot];
					if(e.polyNum == 0xFFFFFFFFu) {
						break;
					}
					if(e.polyNum == t->polyNum && e.vertNum == vertNum) {
						tcIdx = e.tcIdx;
						break;
					}
					slot = (slot + 1) & vMadHashMask;
				}
			}
			if(tcIdx < 0) {
				tcIdx = pointTCIdx[vertNum];
			}
			tri.tcIdx[j] = tcIdx;
		}
		outGeom.tris.push_back(tri);
	}

	outGeom.fname = fname;
	outGeom.fileLen = streamLen;
	outGeom.contentHash = contentHash;
	outGeom.valid = true;
	return false;
}

} // namespace

bool MOD_LoadLWO(const char *fname, class staticModelCreatorAPI_i *out) {
	if(fname == 0 || fname[0] == 0 || out == 0) {
		return true;
	}
	readStream_c r;
	if(r.loadFromFile(fname)) {
		g_core->RedWarning("MOD_LoadLWO: cannot open %s\n", fname);
		return true;
	}

	str normalizedName = fname;
	normalizedName.backSlashesToSlashes();
	const u32 fileLen = r.getTotalLen();
	const u64 contentHash = StaticModel_ComputeBytesHash64((const byte*)r.getDataPtr(), fileLen);

	if(!g_cachedLwoGeometry.valid ||
		g_cachedLwoGeometry.fileLen != fileLen ||
		g_cachedLwoGeometry.contentHash != contentHash ||
		_stricmp(g_cachedLwoGeometry.fname.c_str(), normalizedName.c_str()) != 0) {
		if(LWO_ParseStream(normalizedName.c_str(), r, contentHash, g_cachedLwoGeometry)) {
			g_cachedLwoGeometry.reset();
			return true;
		}
	}

	if(!out->hasPerSurfaceFunctionsImplemented()) {
		StaticModel_EmitWeldedCollisionMesh(g_cachedLwoGeometry.positions, g_cachedLwoGeometry.tris, out);
	} else {
		StaticModel_EmitDirectRenderSurfaces(
			g_cachedLwoGeometry.positions,
			g_cachedLwoGeometry.texCoords,
			g_cachedLwoGeometry.tris,
			g_cachedLwoGeometry.rawMtlNames,
			out,
			true);
	}
	return false;
}
