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
// wavefrontOBJModelLoader.cpp
#include <shared/str.h>
#include <shared/array.h>
#include <shared/startupProfile.h>
#include <shared/textNumericParse.h>
#include <math/vec3.h>
#include <math/vec2.h>
#include "mtlFile.h"
#include "staticModelLoadHelper.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/imgAPI.h>
#include <api/mtrAPI.h>
#include <api/staticModelCreatorAPI.h>
#include <api/rAPI.h>
#include <shared/autoCvar.h>
#include <string.h>

static aCvar_c obj_verbose("obj_verbose","0");

namespace {

struct objParsedGeometry_s {
	str fname;
	u32 fileLen;
	u64 contentHash;
	bool valid;
	arraySTD_c<vec3_c> positions;
	arraySTD_c<vec2_c> texCoords;
	arraySTD_c<str> mtlLibs;
	arraySTD_c<str> rawMtlNames;
	arraySTD_c<staticModelTri_s> tris;

	objParsedGeometry_s() : fileLen(0), contentHash(0), valid(false) {}

	void reset() {
		fname.clear();
		fileLen = 0;
		contentHash = 0;
		valid = false;
		positions.clear();
		texCoords.clear();
		mtlLibs.clear();
		rawMtlNames.clear();
		tris.clear();
	}
};

static objParsedGeometry_s g_cachedObjGeometry;

static inline void OBJ_SkipInlineSpace(const char *&p, const char *end) {
	while(p < end && TextParse_IsInlineSpace(*p)) {
		p++;
	}
}

static void OBJ_ReadTokenOnLine(const char *&p, const char *lineEnd, str &out) {
	OBJ_SkipInlineSpace(p, lineEnd);
	if(p >= lineEnd) {
		out.clear();
		return;
	}
	if(*p == '"') {
		p++;
		const char *start = p;
		while(p < lineEnd && *p != '"') {
			p++;
		}
		out.setFromTo(start, p);
		if(p < lineEnd && *p == '"') {
			p++;
		}
		return;
	}
	const char *start = p;
	while(p < lineEnd && !TextParse_IsInlineSpace(*p)) {
		p++;
	}
	out.setFromTo(start, p);
}

static void OBJ_ParseBuffer(const char *fname, const char *buf, u32 fileLen, u64 contentHash, objParsedGeometry_s &outGeom) {
	QIO_PROFILE_SCOPE("OBJ.ParseBuffer", g_core->Milliseconds);
	outGeom.reset();
	outGeom.fname = fname;
	outGeom.fileLen = fileLen;
	outGeom.contentHash = contentHash;

	u32 estVerts = (fileLen / 88) + 64;
	outGeom.positions.reserve(estVerts);
	outGeom.texCoords.reserve(estVerts);
	outGeom.tris.reserve((fileLen / 260) + 64);
	outGeom.rawMtlNames.push_back(str("missingObjMaterial"));

	u32 curRawMtlIdx = 0;
	bool warnedOutOfRange = false;

	const char *p = buf;
	const char *end = buf + fileLen;

	while(p < end) {
		while(p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
			p++;
		}
		if(p >= end) {
			break;
		}

		const char *eol = (const char*)memchr(p, '\n', (size_t)(end - p));
		const char *nextLine = eol ? (eol + 1) : end;
		const char *lineEnd = eol ? eol : end;
		if(lineEnd > p && lineEnd[-1] == '\r') {
			lineEnd--;
		}

		const char c0 = p[0];
		if(c0 == '#') {
			p = nextLine;
			continue;
		}

		if(c0 == 'v') {
			const char c1 = (p + 1 < lineEnd) ? p[1] : 0;
			if(TextParse_IsInlineSpace(c1)) {
				const char *cur = p + 2;
				vec3_c pos;
				pos.x = TextParse_ParseFloatBounded(cur, lineEnd);
				pos.y = TextParse_ParseFloatBounded(cur, lineEnd);
				pos.z = TextParse_ParseFloatBounded(cur, lineEnd);
				outGeom.positions.push_back(pos);
				p = nextLine;
				continue;
			}
			if(c1 == 't' && p + 2 < lineEnd && TextParse_IsInlineSpace(p[2])) {
				const char *cur = p + 3;
				vec2_c tc;
				tc.x = TextParse_ParseFloatBounded(cur, lineEnd);
				tc.y = -TextParse_ParseFloatBounded(cur, lineEnd);
				outGeom.texCoords.push_back(tc);
				p = nextLine;
				continue;
			}
			if((c1 == 'n' || c1 == 'p') && p + 2 < lineEnd && TextParse_IsInlineSpace(p[2])) {
				p = nextLine;
				continue;
			}
		} else if(c0 == 'f' && p + 1 < lineEnd && TextParse_IsInlineSpace(p[1])) {
			u32 facePos[512];
			s32 faceTC[512];
			u32 numPoints = 0;
			bool badIndex = false;
			const s32 totalPos = (s32)outGeom.positions.size();
			const s32 totalTC = (s32)outGeom.texCoords.size();

			const char *cur = p + 2;
			for(;;) {
				OBJ_SkipInlineSpace(cur, lineEnd);
				if(cur < lineEnd && *cur == '\\' && cur + 1 == lineEnd && nextLine < end) {
					p = nextLine;
					eol = (const char*)memchr(p, '\n', (size_t)(end - p));
					nextLine = eol ? (eol + 1) : end;
					lineEnd = eol ? eol : end;
					if(lineEnd > p && lineEnd[-1] == '\r') {
						lineEnd--;
					}
					cur = p;
					continue;
				}
				if(cur >= lineEnd || *cur == '#') {
					break;
				}
				s32 rawV = TextParse_ParseSignedIntBounded(cur, lineEnd);
				s32 resolvedV = (rawV > 0) ? (rawV - 1) : ((rawV < 0) ? (totalPos + rawV) : -1);
				s32 resolvedVT = -1;

				if(cur < lineEnd && *cur == '/') {
					cur++;
					if(cur < lineEnd && *cur != '/' && !TextParse_IsInlineSpace(*cur)) {
						s32 rawVT = TextParse_ParseSignedIntBounded(cur, lineEnd);
						resolvedVT = (rawVT > 0) ? (rawVT - 1) : ((rawVT < 0) ? (totalTC + rawVT) : -1);
						if(resolvedVT < 0 || resolvedVT >= totalTC) {
							resolvedVT = -1;
						}
					}
					while(cur < lineEnd && !TextParse_IsInlineSpace(*cur)) {
						cur++;
					}
				} else {
					while(cur < lineEnd && !TextParse_IsInlineSpace(*cur)) {
						cur++;
					}
				}

				if(resolvedV < 0 || resolvedV >= totalPos) {
					badIndex = true;
				} else if(numPoints < 512) {
					facePos[numPoints] = (u32)resolvedV;
					faceTC[numPoints] = resolvedVT;
					numPoints++;
				}
			}

			if(badIndex) {
				if(!warnedOutOfRange) {
					g_core->RedWarning("MOD_LoadOBJ: vertex index out of range in %s\n", fname);
					warnedOutOfRange = true;
				}
			} else if(numPoints >= 3) {
				for(u32 i = 2; i < numPoints; i++) {
					staticModelTri_s tri;
					tri.posIdx[0] = facePos[0];
					tri.posIdx[1] = facePos[i - 1];
					tri.posIdx[2] = facePos[i];
					tri.tcIdx[0] = faceTC[0];
					tri.tcIdx[1] = faceTC[i - 1];
					tri.tcIdx[2] = faceTC[i];
					tri.rawMtlIdx = curRawMtlIdx;
					outGeom.tris.push_back(tri);
				}
			}
			p = nextLine;
			continue;
		} else if(c0 == 'u' && (lineEnd - p) >= 7 && !_strnicmp(p, "usemtl", 6) && TextParse_IsInlineSpace(p[6])) {
			const char *cur = p + 7;
			str mtlName;
			OBJ_ReadTokenOnLine(cur, lineEnd, mtlName);
			if(mtlName.length() > 0) {
				if(obj_verbose.getInt()) {
					g_core->Print("MOD_LoadOBJ: usemtl %s\n", mtlName.c_str());
				}
				curRawMtlIdx = StaticModel_FindOrAddMaterial(outGeom.rawMtlNames, mtlName.c_str());
			}
			p = nextLine;
			continue;
		} else if(c0 == 'm' && (lineEnd - p) >= 7 && !_strnicmp(p, "mtllib", 6) && TextParse_IsInlineSpace(p[6])) {
			const char *cur = p + 7;
			while(cur < lineEnd) {
				str mtlLibName;
				OBJ_ReadTokenOnLine(cur, lineEnd, mtlLibName);
				if(mtlLibName.length() == 0) {
					break;
				}
				mtlLibName.backSlashesToSlashes();
				outGeom.mtlLibs.add_unique(mtlLibName);
			}
			p = nextLine;
			continue;
		}

		p = nextLine;
	}

	outGeom.valid = true;
}

static void OBJ_ResolveMaterialName(const char *objFname, const mtlFile_c &mtlFile, const str &rawMtlName, str &outResolved) {
	const mtlEntry_s *me = mtlFile.findEntry(rawMtlName.c_str());
	if(me) {
		str mtlImageName;
		if(me->map_Ka.length()) {
			mtlImageName = me->map_Ka;
		} else if(me->map_refl.length()) {
			mtlImageName = me->map_refl;
		} else if(me->map_Kd.length()) {
			mtlImageName = me->map_Kd;
		}
		mtlImageName.backSlashesToSlashes();
		if(mtlImageName.length() > 0) {
			if(rf && rf->isMaterialOrImagePresent(mtlImageName.c_str())) {
				outResolved = mtlImageName;
			} else {
				str imageFile = objFname;
				imageFile.backSlashesToSlashes();
				imageFile.toDir();
				imageFile.append(mtlImageName);
				outResolved = imageFile;
			}
			return;
		}
	}
	outResolved = rawMtlName;
	outResolved.backSlashesToSlashes();
}

static void OBJ_StartAsyncTexturePrefetch(const char *fname, const objParsedGeometry_s &geom) {
	if(rf == 0 || g_img == 0 || geom.tris.size() == 0 || geom.mtlLibs.size() == 0) {
		return;
	}
	mtlFile_c mtlFile;
	for(u32 i = 0; i < geom.mtlLibs.size(); i++) {
		str fullPath = fname;
		fullPath.backSlashesToSlashes();
		fullPath.toDir();
		fullPath.append(geom.mtlLibs[i]);
		mtlFile.loadMTL(fullPath);
	}

	const u32 numRawMtls = geom.rawMtlNames.size();
	arraySTD_c<u32> rawMtlTriCounts;
	rawMtlTriCounts.resize(numRawMtls);
	rawMtlTriCounts.nullMemory();
	const staticModelTri_s *tris = geom.tris.getArray();
	const u32 numTris = geom.tris.size();
	for(u32 t = 0; t < numTris; t++) {
		rawMtlTriCounts[tris[t].rawMtlIdx]++;
	}

	arraySTD_c<str> prefetchNames;
	for(u32 m = 0; m < numRawMtls; m++) {
		if(rawMtlTriCounts[m] == 0) {
			continue;
		}
		str resolvedMat;
		OBJ_ResolveMaterialName(fname, mtlFile, geom.rawMtlNames[m], resolvedMat);
		if(StaticModel_IsIgnoredCollisionMaterial(resolvedMat.c_str())) {
			continue;
		}
		prefetchNames.add_unique(resolvedMat);
	}
	if(prefetchNames.size() >= 2) {
		u32 baseCount = prefetchNames.size();
		for(u32 i = 0; i < baseCount; i++) {
			str normalCandidate = prefetchNames[i];
			const char *ext = normalCandidate.getExt();
			if(ext && _stricmp(ext, "vmt")) {
				normalCandidate.stripExtension();
			}
			normalCandidate.append("_n");
			if(g_img->isImagePresent(normalCandidate.c_str())) {
				prefetchNames.push_back(normalCandidate);
			}
		}
		arraySTD_c<const char*> ptrs;
		ptrs.resize(prefetchNames.size());
		for(u32 i = 0; i < prefetchNames.size(); i++) {
			ptrs[i] = prefetchNames[i].c_str();
		}
		g_img->prefetchImages(ptrs.getArray(), ptrs.size());
	}
}

static void OBJ_EmitRenderSurfaces(const char *fname, const objParsedGeometry_s &geom, staticModelCreatorAPI_i *out) {
	QIO_PROFILE_SCOPE("OBJ.BuildRenderSurfaces", g_core->Milliseconds);
	const u32 numTris = geom.tris.size();
	if(numTris == 0 || geom.positions.size() == 0) {
		return;
	}

	mtlFile_c mtlFile;
	for(u32 i = 0; i < geom.mtlLibs.size(); i++) {
		str fullPath = fname;
		fullPath.backSlashesToSlashes();
		fullPath.toDir();
		fullPath.append(geom.mtlLibs[i]);
		if(mtlFile.loadMTL(fullPath)) {
			g_core->RedWarning("MOD_LoadOBJ: cannot load mtl file %s\n", fullPath.c_str());
		}
	}

	const u32 numRawMtls = geom.rawMtlNames.size();
	arraySTD_c<u32> rawMtlTriCounts;
	rawMtlTriCounts.resize(numRawMtls);
	rawMtlTriCounts.nullMemory();

	const staticModelTri_s *tris = geom.tris.getArray();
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
		str resolvedMat;
		OBJ_ResolveMaterialName(fname, mtlFile, geom.rawMtlNames[m], resolvedMat);
		if(StaticModel_IsIgnoredCollisionMaterial(resolvedMat.c_str())) {
			continue;
		}
		s32 groupIdx = -1;
		for(u32 g = 0; g < groupMatNames.size(); g++) {
			if(!_stricmp(groupMatNames[g].c_str(), resolvedMat.c_str())) {
				groupIdx = (s32)g;
				break;
			}
		}
		if(groupIdx < 0) {
			groupIdx = (s32)groupMatNames.size();
			groupMatNames.push_back(resolvedMat);
			groupTriCounts.push_back(0);
		}
		rawMtlToGroup[m] = groupIdx;
		groupTriCounts[(u32)groupIdx] += rawMtlTriCounts[m];
	}

	StaticModel_EmitCoalescedRenderSurfaces(
		geom.positions, geom.texCoords, geom.tris,
		groupMatNames, groupTriCounts, rawMtlToGroup,
		out, true);
}

} // namespace

bool MOD_LoadOBJ(const char *fname, staticModelCreatorAPI_i *out) {
	if(fname == 0 || fname[0] == 0 || out == 0 || g_vfs == 0) {
		return true;
	}
	QIO_PROFILE_SCOPE("MOD_LoadOBJ", g_core->Milliseconds);

	byte *rawBuf = 0;
	u32 fileLen = 0;
	{
		QIO_PROFILE_SCOPE("OBJ.ReadFile", g_core->Milliseconds);
		fileLen = g_vfs->FS_ReadFile(fname, (void**)&rawBuf);
	}
	if(rawBuf == 0) {
		g_core->RedWarning("MOD_LoadOBJ: cannot open %s\n", fname);
		return true;
	}

	str normalizedName = fname;
	normalizedName.backSlashesToSlashes();
	u64 contentHash = StaticModel_ComputeBytesHash64(rawBuf, fileLen);

	if(!g_cachedObjGeometry.valid ||
		g_cachedObjGeometry.fileLen != fileLen ||
		g_cachedObjGeometry.contentHash != contentHash ||
		_stricmp(g_cachedObjGeometry.fname.c_str(), normalizedName.c_str()) != 0) {
		OBJ_ParseBuffer(normalizedName.c_str(), (const char*)rawBuf, fileLen, contentHash, g_cachedObjGeometry);
	}
	g_vfs->FS_FreeFile(rawBuf);

	if(!out->hasPerSurfaceFunctionsImplemented()) {
		QIO_PROFILE_SCOPE("OBJ.BuildCollisionMesh", g_core->Milliseconds);
		OBJ_StartAsyncTexturePrefetch(normalizedName.c_str(), g_cachedObjGeometry);
		StaticModel_EmitWeldedCollisionMesh(g_cachedObjGeometry.positions, g_cachedObjGeometry.tris, out);
	} else {
		OBJ_EmitRenderSurfaces(normalizedName.c_str(), g_cachedObjGeometry, out);
	}
	return false;
}
