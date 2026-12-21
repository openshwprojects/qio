/*
============================================================================
Copyright (C) 2026 Qio contributors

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
// skelModelMDR.cpp - Raven Software .mdr (MD4 / RDM5 v2) skeletal model & animation loader.
// Supports both compressed (ofsFrames < 0, 24-byte mdrCompBone_s) and raw/uncompressed
// (ofsFrames >= 0, 48-byte mdrBone_s) bone frames, LOD 0 weighted surfaces, bone tags,
// companion *_default.skin material resolution, and baked keyframed assembly for Q3 $player.

#include "skelModelImpl.h"
#include "skelAnimImpl.h"
#include "keyFramedModelImpl.h"
#include "sk_local.h"
#include <fileFormats/mdr_file_format.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <math/aabb.h>
#include <math/matrix.h>
#include <math/quat.h>
#include <shared/autoCmd.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

const u32 MDR_MAX_SURFACES_PER_LOD = 64;
const u32 MDR_MAX_VERTS_PER_SURF = 32768;
const u32 MDR_MAX_TRIS_PER_SURF = 65535;
const u32 MDR_MAX_TAGS = 256;

bool MDR_IsFiniteFloat(float f) {
	return _finite(f) != 0;
}

bool MDR_IsFiniteMatrix3x4(const float m[3][4]) {
	for(u32 r = 0; r < 3; r++) {
		for(u32 c = 0; c < 4; c++) {
			if(!MDR_IsFiniteFloat(m[r][c]) || fabsf(m[r][c]) > 262144.f)
				return false;
		}
	}
	return true;
}

void MDR_CopyBoundedString(char *dst, u32 dstCap, const char *src, u32 srcMax) {
	u32 len = 0;
	while(len < srcMax && len + 1 < dstCap && src[len] != 0) {
		dst[len] = src[len];
		len++;
	}
	dst[len] = 0;
}

void MDR_Matrix3x4ToQioMatrix(const float m[3][4], matrix_c &outMat) {
	vec3_c col0(m[0][0], m[1][0], m[2][0]);
	vec3_c col1(m[0][1], m[1][1], m[2][1]);
	vec3_c col2(m[0][2], m[1][2], m[2][2]);
	vec3_c org(m[0][3], m[1][3], m[2][3]);
	outMat.fromVectorsFLUAndOrigin(col0, col1, col2, org);
}

bool MDR_ValidateHeader(const byte *fileData, u32 fileLen, const char *fname, const mdrHeader_s *&outHeader) {
	outHeader = 0;
	if(fileData == 0 || fileLen < sizeof(mdrHeader_s)) {
		g_core->RedWarning("MDR file %s is too small (%u bytes)\n", fname, fileLen);
		return true;
	}
	const mdrHeader_s *h = (const mdrHeader_s *)fileData;
	if(h->ident != MDR_IDENT) {
		g_core->RedWarning("MDR file %s has bad ident (expected RDM5)\n", fname);
		return true;
	}
	if(h->version != MDR_VERSION) {
		g_core->RedWarning("MDR file %s has bad version %i (expected %i)\n", fname, h->version, MDR_VERSION);
		return true;
	}
	if(h->ofsEnd < (int)sizeof(mdrHeader_s) || (u32)h->ofsEnd > fileLen) {
		g_core->RedWarning("MDR file %s has invalid ofsEnd %i (fileLen %u)\n", fname, h->ofsEnd, fileLen);
		return true;
	}
	const u32 endBytes = (u32)h->ofsEnd;
	if(h->numFrames < 1 || h->numFrames > 65536) {
		g_core->RedWarning("MDR file %s has invalid numFrames %i\n", fname, h->numFrames);
		return true;
	}
	if(h->numBones < 1 || h->numBones > MDR_MAX_BONES) {
		g_core->RedWarning("MDR file %s has invalid numBones %i\n", fname, h->numBones);
		return true;
	}
	if(h->numLODs < 1 || h->numLODs > 16) {
		g_core->RedWarning("MDR file %s has invalid numLODs %i\n", fname, h->numLODs);
		return true;
	}
	if(h->ofsLODs < (int)sizeof(mdrHeader_s) || (u32)h->ofsLODs + sizeof(mdrLOD_s) > endBytes) {
		g_core->RedWarning("MDR file %s has out-of-bounds ofsLODs %i\n", fname, h->ofsLODs);
		return true;
	}
	if(h->numTags < 0 || (u32)h->numTags > MDR_MAX_TAGS) {
		g_core->RedWarning("MDR file %s has invalid numTags %i\n", fname, h->numTags);
		return true;
	}
	if(h->numTags > 0) {
		if(h->ofsTags < (int)sizeof(mdrHeader_s) ||
			(u32)h->ofsTags > endBytes ||
			(u32)h->numTags * sizeof(mdrTag_s) > endBytes - (u32)h->ofsTags) {
			g_core->RedWarning("MDR file %s has out-of-bounds tags table\n", fname);
			return true;
		}
		const mdrTag_s *tags = (const mdrTag_s *)(fileData + h->ofsTags);
		for(int t = 0; t < h->numTags; t++) {
			if(tags[t].boneIndex < 0 || tags[t].boneIndex >= h->numBones) {
				g_core->RedWarning("MDR file %s tag %i references invalid boneIndex %i (numBones %i)\n",
					fname, t, tags[t].boneIndex, h->numBones);
				return true;
			}
		}
	}

	// Validate frame table (compressed when ofsFrames < 0, raw uncompressed when ofsFrames >= 0)
	if(h->ofsFrames < 0) {
		if(h->ofsFrames == (-2147483647 - 1)) {
			g_core->RedWarning("MDR file %s has overflowed ofsFrames\n", fname);
			return true;
		}
		u32 compOfs = (u32)(-h->ofsFrames);
		u32 stride = (u32)sizeof(mdrCompFrameHeader_s) + (u32)h->numBones * (u32)sizeof(mdrCompBone_s);
		if(compOfs < sizeof(mdrHeader_s) || compOfs > endBytes ||
			(u32)h->numFrames > (endBytes - compOfs) / stride) {
			g_core->RedWarning("MDR file %s compressed frames exceed file bounds\n", fname);
			return true;
		}
	} else {
		u32 rawOfs = (u32)h->ofsFrames;
		u32 stride = (u32)sizeof(mdrFrameHeader_s) + (u32)h->numBones * (u32)sizeof(mdrBone_s);
		if(rawOfs < sizeof(mdrHeader_s) || rawOfs > endBytes ||
			(u32)h->numFrames > (endBytes - rawOfs) / stride) {
			g_core->RedWarning("MDR file %s raw frames exceed file bounds\n", fname);
			return true;
		}
	}

	outHeader = h;
	return false;
}

void MDR_BuildBoneDefs(const mdrHeader_s *h, boneDefArray_c &outBones) {
	const byte *base = (const byte *)h;
	outBones.resize(h->numBones);
	for(int i = 0; i < h->numBones; i++) {
		char tmpName[32];
		sprintf(tmpName, "mdr_bone_%i", i);
		outBones[i].nameIndex = SK_RegisterString(tmpName);
		outBones[i].parentIndex = -1; // MDR bone matrices are directly in model space
	}
	if(h->numTags > 0) {
		const mdrTag_s *tags = (const mdrTag_s *)(base + h->ofsTags);
		for(int t = 0; t < h->numTags; t++) {
			char tagName[MDR_TAG_NAME_LEN + 1];
			MDR_CopyBoundedString(tagName, sizeof(tagName), tags[t].name, MDR_TAG_NAME_LEN);
			if(tagName[0] != 0) {
				outBones[tags[t].boneIndex].nameIndex = SK_RegisterString(tagName);
			}
		}
	}
}

bool MDR_ExtractFrameInfoAndBones(const mdrHeader_s *h, u32 frameIndex, const boneDefArray_c &bones,
	boneOrArray_c &outBonesABS, aabb *outBounds, vec3_c *outLocalOrigin, float *outRadius, str *outFrameName) {
	if(frameIndex >= (u32)h->numFrames)
		return true;
	const byte *base = (const byte *)h;
	outBonesABS.resize(h->numBones);

	if(h->ofsFrames < 0) {
		u32 compOfs = (u32)(-h->ofsFrames);
		u32 stride = (u32)sizeof(mdrCompFrameHeader_s) + (u32)h->numBones * (u32)sizeof(mdrCompBone_s);
		const mdrCompFrameHeader_s *cf = (const mdrCompFrameHeader_s *)(base + compOfs + frameIndex * stride);
		if(outBounds) {
			outBounds->fromTwoPoints(cf->bounds[0], cf->bounds[1]);
		}
		if(outLocalOrigin) {
			*outLocalOrigin = cf->localOrigin;
		}
		if(outRadius) {
			*outRadius = cf->radius;
		}
		if(outFrameName) {
			char fn[32];
			sprintf(fn, "mdr_frame_%u", frameIndex);
			*outFrameName = fn;
		}
		for(int b = 0; b < h->numBones; b++) {
			float mat3x4[3][4];
			MDR_UncompressBoneMatrix(mat3x4, cf->pCompBone(b)->comp);
			if(!MDR_IsFiniteMatrix3x4(mat3x4))
				return true;
			MDR_Matrix3x4ToQioMatrix(mat3x4, outBonesABS[b].mat);
			outBonesABS[b].boneName = bones[b].nameIndex;
		}
	} else {
		u32 rawOfs = (u32)h->ofsFrames;
		u32 stride = (u32)sizeof(mdrFrameHeader_s) + (u32)h->numBones * (u32)sizeof(mdrBone_s);
		const mdrFrameHeader_s *rf = (const mdrFrameHeader_s *)(base + rawOfs + frameIndex * stride);
		if(outBounds) {
			outBounds->fromTwoPoints(rf->bounds[0], rf->bounds[1]);
		}
		if(outLocalOrigin) {
			*outLocalOrigin = rf->localOrigin;
		}
		if(outRadius) {
			*outRadius = rf->radius;
		}
		if(outFrameName) {
			char fn[20];
			MDR_CopyBoundedString(fn, sizeof(fn), rf->name, 16);
			if(fn[0] == 0) {
				sprintf(fn, "mdr_frame_%u", frameIndex);
			}
			*outFrameName = fn;
		}
		for(int b = 0; b < h->numBones; b++) {
			const mdrBone_s *rb = rf->pBone(b);
			if(!MDR_IsFiniteMatrix3x4(rb->matrix))
				return true;
			MDR_Matrix3x4ToQioMatrix(rb->matrix, outBonesABS[b].mat);
			outBonesABS[b].boneName = bones[b].nameIndex;
		}
	}
	return false;
}

bool MDR_ValidateLod0(const mdrHeader_s *h, const char *fname) {
	const byte *base = (const byte *)h;
	const u32 endBytes = (u32)h->ofsEnd;
	const u32 lodOfs = (u32)h->ofsLODs;
	const mdrLOD_s *lod0 = (const mdrLOD_s *)(base + lodOfs);

	if(lod0->numSurfaces < 0 || (u32)lod0->numSurfaces > MDR_MAX_SURFACES_PER_LOD) {
		g_core->RedWarning("MDR file %s LOD 0 has invalid numSurfaces %i\n", fname, lod0->numSurfaces);
		return true;
	}
	if(lod0->ofsEnd < (int)sizeof(mdrLOD_s) || (u32)lod0->ofsEnd > endBytes - lodOfs) {
		g_core->RedWarning("MDR file %s LOD 0 has out-of-bounds ofsEnd %i\n", fname, lod0->ofsEnd);
		return true;
	}
	if(lod0->numSurfaces == 0) {
		return false;
	}
	if(lod0->ofsSurfaces < (int)sizeof(mdrLOD_s) || (u32)lod0->ofsSurfaces > (u32)lod0->ofsEnd) {
		g_core->RedWarning("MDR file %s LOD 0 has invalid ofsSurfaces %i\n", fname, lod0->ofsSurfaces);
		return true;
	}

	u32 surfRelOfs = (u32)lod0->ofsSurfaces;
	const u32 lodEnd = (u32)lod0->ofsEnd;

	for(int sIdx = 0; sIdx < lod0->numSurfaces; sIdx++) {
		if(surfRelOfs > lodEnd || lodEnd - surfRelOfs < sizeof(mdrSurface_s)) {
			g_core->RedWarning("MDR file %s surface %i header out of bounds\n", fname, sIdx);
			return true;
		}
		const mdrSurface_s *sf = (const mdrSurface_s *)((const byte *)lod0 + surfRelOfs);
		if(sf->ofsEnd < (int)sizeof(mdrSurface_s) || (u32)sf->ofsEnd > lodEnd - surfRelOfs) {
			g_core->RedWarning("MDR file %s surface %i ofsEnd %i out of bounds\n", fname, sIdx, sf->ofsEnd);
			return true;
		}
		const u32 surfSize = (u32)sf->ofsEnd;
		if(sf->numVerts < 0 || (u32)sf->numVerts > MDR_MAX_VERTS_PER_SURF ||
			sf->numTriangles < 0 || (u32)sf->numTriangles > MDR_MAX_TRIS_PER_SURF) {
			g_core->RedWarning("MDR file %s surface %i invalid geometry counts (%i verts, %i tris)\n",
				fname, sIdx, sf->numVerts, sf->numTriangles);
			return true;
		}

		// Triangles
		if(sf->numTriangles > 0) {
			if(sf->ofsTriangles < (int)sizeof(mdrSurface_s) ||
				(u32)sf->ofsTriangles > surfSize ||
				(u32)sf->numTriangles * sizeof(mdrTriangle_s) > surfSize - (u32)sf->ofsTriangles) {
				g_core->RedWarning("MDR file %s surface %i triangles exceed surface bounds\n", fname, sIdx);
				return true;
			}
		}

		// Variable-length weighted vertices
		if(sf->numVerts > 0) {
			if(sf->ofsVerts < (int)sizeof(mdrSurface_s) || (u32)sf->ofsVerts > surfSize) {
				g_core->RedWarning("MDR file %s surface %i ofsVerts out of bounds\n", fname, sIdx);
				return true;
			}
		}

		// Pass 1: validate variable-length vertex stream & count total weights
		u32 totalWeights = 0;
		u32 vRelOfs = (u32)sf->ofsVerts;
		for(int j = 0; j < sf->numVerts; j++) {
			if(vRelOfs > surfSize || surfSize - vRelOfs < sizeof(mdrVertex_s)) {
				g_core->RedWarning("MDR file %s surface %i vertex %i truncated\n", fname, sIdx, j);
				return true;
			}
			const mdrVertex_s *iv = (const mdrVertex_s *)((const byte *)sf + vRelOfs);
			if(iv->numWeights < 1 || iv->numWeights > MDR_MAX_BONES) {
				g_core->RedWarning("MDR file %s surface %i vertex %i invalid numWeights %i\n",
					fname, sIdx, j, iv->numWeights);
				return true;
			}
			u32 vBytes = (u32)sizeof(mdrVertex_s) + (u32)iv->numWeights * (u32)sizeof(mdrWeight_s);
			if(vBytes > surfSize - vRelOfs) {
				g_core->RedWarning("MDR file %s surface %i vertex %i weights exceed surface bounds\n", fname, sIdx, j);
				return true;
			}
			for(int k = 0; k < iv->numWeights; k++) {
				const mdrWeight_s *wi = iv->pWeight(k);
				if(wi->boneIndex < 0 || wi->boneIndex >= h->numBones) {
					g_core->RedWarning("MDR file %s surface %i vertex %i boneIndex %i out of range (numBones %i)\n",
						fname, sIdx, j, wi->boneIndex, h->numBones);
					return true;
				}
				if(!MDR_IsFiniteFloat(wi->boneWeight) ||
					!MDR_IsFiniteFloat(wi->offset[0]) ||
					!MDR_IsFiniteFloat(wi->offset[1]) ||
					!MDR_IsFiniteFloat(wi->offset[2])) {
					g_core->RedWarning("MDR file %s surface %i vertex %i non-finite weight\n", fname, sIdx, j);
					return true;
				}
			}
			totalWeights += (u32)iv->numWeights;
			vRelOfs += vBytes;
		}

		// Store surface name, indices, verts, and normalized weights
		// Note: skelSurfIMPL_c::surfName is friend-accessible only inside skelModelIMPL_c;
		// we return surfName via a parallel array or friend method, or populate inside skelModelIMPL_c::loadMDR.
		surfRelOfs += surfSize;
		(void)totalWeights;
	}
	return false;
}

} // namespace

bool skelModelIMPL_c::loadMDR(const char *fname) {
	this->name = fname;
	byte *fileData = 0;
	u32 fileLen = g_vfs->FS_ReadFile(fname, (void **)&fileData);
	if(fileData == 0) {
		return true;
	}
	bool err = loadMDR(fileData, fileLen, fname);
	g_vfs->FS_FreeFile(fileData);
	return err;
}

bool skelModelIMPL_c::loadMDR(const byte *fileData, u32 fileLen, const char *fname) {
	this->name = fname;
	const mdrHeader_s *h = 0;
	if(MDR_ValidateHeader(fileData, fileLen, fname, h)) {
		return true;
	}

	// Validate LOD 0 structure first
	if(MDR_ValidateLod0(h, fname)) {
		return true;
	}

	const mdrLOD_s *lod0 = (const mdrLOD_s *)(fileData + h->ofsLODs);
	this->surfs.resize(lod0->numSurfaces);
	u32 surfRelOfs = (u32)lod0->ofsSurfaces;

	for(int sIdx = 0; sIdx < lod0->numSurfaces; sIdx++) {
		const mdrSurface_s *sf = (const mdrSurface_s *)((const byte *)lod0 + surfRelOfs);
		skelSurfIMPL_c &out = this->surfs[sIdx];

		char surfName[MDR_PATH_LEN + 1];
		char shaderName[MDR_PATH_LEN + 1];
		MDR_CopyBoundedString(surfName, sizeof(surfName), sf->name, MDR_PATH_LEN);
		MDR_CopyBoundedString(shaderName, sizeof(shaderName), sf->shader, MDR_PATH_LEN);
		out.surfName = surfName;
		out.matName = shaderName;

		out.indices.resize(sf->numTriangles * 3);
		for(int t = 0; t < sf->numTriangles; t++) {
			const mdrTriangle_s *tri = sf->pTri(t);
			for(int c = 0; c < 3; c++) {
				if(tri->indexes[c] < 0 || tri->indexes[c] >= sf->numVerts) {
					g_core->RedWarning("MDR file %s surface %i triangle %i index %i out of range (numVerts %i)\n",
						fname, sIdx, t, tri->indexes[c], sf->numVerts);
					this->surfs.clear();
					return true;
				}
				out.indices[t * 3 + c] = (u16)tri->indexes[c];
			}
		}

		u32 totalWeights = 0;
		const mdrVertex_s *iv = sf->pFirstVert();
		for(int j = 0; j < sf->numVerts; j++) {
			totalWeights += (u32)iv->numWeights;
			iv = iv->pNextVert();
		}

		out.verts.resize(sf->numVerts);
		out.weights.resize(totalWeights);
		u32 weightCursor = 0;
		iv = sf->pFirstVert();
		for(int j = 0; j < sf->numVerts; j++) {
			skelVert_s &ov = out.verts[j];
			ov.n = iv->normal;
			ov.tc = iv->texCoords;
			ov.t.clear();
			ov.firstWeight = (u16)weightCursor;
			ov.numWeights = (u16)iv->numWeights;

			float wSum = 0.f;
			for(int k = 0; k < iv->numWeights; k++) {
				const mdrWeight_s *wi = iv->pWeight(k);
				skelWeight_s &ow = out.weights[weightCursor + k];
				ow.boneIndex = (short)wi->boneIndex;
				ow.weight = wi->boneWeight;
				ow.ofs = wi->offset;
				wSum += wi->boneWeight;
			}
			if(wSum > 1e-5f && fabsf(wSum - 1.f) > 1e-4f) {
				float invSum = 1.f / wSum;
				for(int k = 0; k < iv->numWeights; k++) {
					out.weights[weightCursor + k].weight *= invSum;
				}
			}
			weightCursor += (u32)iv->numWeights;
			iv = iv->pNextVert();
		}

		surfRelOfs += (u32)sf->ofsEnd;
	}

	MDR_BuildBoneDefs(h, this->bones);
	if(MDR_ExtractFrameInfoAndBones(h, 0, this->bones, this->baseFrameABS, 0, 0, 0, 0)) {
		g_core->RedWarning("MDR file %s failed to decode bind-pose frame 0\n", fname);
		this->surfs.clear();
		this->bones.clear();
		this->baseFrameABS.clear();
		return true;
	}

	SK_ApplyDefaultSkinMaterials(fname, this->surfs);
	SK_PrecalcSurfaceTBN(this->surfs, this->baseFrameABS, true);
	return false;
}

bool skelAnimGeneric_c::loadMDRAnim(const char *fname) {
	byte *fileData = 0;
	u32 fileLen = g_vfs->FS_ReadFile(fname, (void **)&fileData);
	if(fileData == 0) {
		return true;
	}
	bool err = loadMDRAnim(fileData, fileLen, fname);
	g_vfs->FS_FreeFile(fileData);
	return err;
}

bool skelAnimGeneric_c::loadMDRAnim(const byte *fileData, u32 fileLen, const char *fname) {
	const mdrHeader_s *h = 0;
	if(MDR_ValidateHeader(fileData, fileLen, fname, h)) {
		return true;
	}

	this->animFileName = fname;
	this->frameTime = 0.05f; // 20 FPS default Q3/EF frame interval
	MDR_BuildBoneDefs(h, this->bones);

	this->frames.resize(h->numFrames);
	boneOrArray_c frameABS;
	for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
		skelFrame_c &of = this->frames[fIdx];
		if(MDR_ExtractFrameInfoAndBones(h, (u32)fIdx, this->bones, frameABS, &of.bounds, 0, 0, 0)) {
			g_core->RedWarning("MDR anim %s failed to decode frame %i\n", fname, fIdx);
			return true;
		}
		of.bones.resize(h->numBones);
		for(int b = 0; b < h->numBones; b++) {
			// Ensure orthonormal rotation basis before quaternion conversion
			matrix_c rotMat = frameABS[b].mat;
			vec3_c fAxis = rotMat.getForward();
			vec3_c lAxis = rotMat.getLeft();
			vec3_c uAxis = rotMat.getUp();
			fAxis.normalize();
			lAxis -= fAxis * lAxis.dotProduct(fAxis);
			lAxis.normalize();
			vec3_c cr = fAxis.crossProduct(lAxis);
			if(cr.dotProduct(uAxis) < 0.f) {
				cr *= -1.f;
			}
			cr.normalize();
			matrix_c cleanMat;
			cleanMat.fromVectorsFLUAndOrigin(fAxis, lAxis, cr, rotMat.getOrigin());
			quat_c q = cleanMat.getQuat();
			q.normalize();
			of.bones[b].setQuat(q);
			of.bones[b].setVec3(rotMat.getOrigin());
		}
	}

	this->totalTime = this->frameTime * this->frames.size();
	this->frameRate = 1.f / this->frameTime;
	return false;
}

bool kfModelImpl_c::loadMDR(const char *fname) {
	byte *buf = 0;
	u32 len = g_vfs->FS_ReadFile(fname, (void **)&buf);
	if(buf == 0) {
		return true;
	}
	bool res = loadMDR(buf, len, fname);
	g_vfs->FS_FreeFile(buf);
	return res;
}

bool kfModelImpl_c::loadMDR(const byte *buf, const u32 fileLen, const char *inFname) {
	const mdrHeader_s *h = 0;
	if(MDR_ValidateHeader(buf, fileLen, inFname, h)) {
		return true;
	}
	if(MDR_ValidateLod0(h, inFname)) {
		return true;
	}

	this->fname = inFname;
	this->frameTime = 0.05f;

	boneDefArray_c boneDefs;
	MDR_BuildBoneDefs(h, boneDefs);

	arraySTD_c<boneOrArray_c> allFramesBones;
	allFramesBones.resize(h->numFrames);
	this->frames.resize(h->numFrames);
	for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
		kfFrame_c &kf = this->frames[fIdx];
		if(MDR_ExtractFrameInfoAndBones(h, (u32)fIdx, boneDefs, allFramesBones[fIdx],
			&kf.bounds, &kf.localOrigin, &kf.radius, &kf.name)) {
			return true;
		}
	}

	// Resolve default skin surface map if present
	arraySTD_c<str> skinSurfs, skinMats;
	SK_ParseSkinSurfaceMap(inFname, skinSurfs, skinMats);

	const mdrLOD_s *lod0 = (const mdrLOD_s *)(buf + h->ofsLODs);
	this->surfs.resize(lod0->numSurfaces);
	u32 surfRelOfs = (u32)lod0->ofsSurfaces;

	for(int sIdx = 0; sIdx < lod0->numSurfaces; sIdx++) {
		const mdrSurface_s *is = (const mdrSurface_s *)((const byte *)lod0 + surfRelOfs);
		kfSurf_c &sf = this->surfs[sIdx];

		char surfName[MDR_PATH_LEN + 1];
		char shaderName[MDR_PATH_LEN + 1];
		MDR_CopyBoundedString(surfName, sizeof(surfName), is->name, MDR_PATH_LEN);
		MDR_CopyBoundedString(shaderName, sizeof(shaderName), is->shader, MDR_PATH_LEN);
		sf.name = surfName;
		sf.matName = shaderName;
		if(sf.matName.length() == 0) {
			for(u32 m = 0; m < skinSurfs.size(); m++) {
				if(!_stricmp(skinSurfs[m], sf.name)) {
					sf.matName = skinMats[m];
					break;
				}
			}
			if(sf.matName.length() == 0) {
				sf.matName = sf.name;
			}
		}

		u32 numIndices = (u32)(is->numTriangles * 3);
		u16 *indices = sf.indices.initU16(numIndices);
		for(int t = 0; t < is->numTriangles; t++) {
			const mdrTriangle_s *tri = is->pTri(t);
			for(int c = 0; c < 3; c++) {
				if(tri->indexes[c] < 0 || tri->indexes[c] >= is->numVerts)
					return true;
				indices[t * 3 + c] = (u16)tri->indexes[c];
			}
		}

		sf.texCoords.resize(is->numVerts);
		const mdrVertex_s *iv = is->pFirstVert();
		for(int j = 0; j < is->numVerts; j++) {
			sf.texCoords[j].set(iv->texCoords[0], iv->texCoords[1]);
			iv = iv->pNextVert();
		}

		sf.xyzFrames.resize(h->numFrames);
		for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
			const boneOrArray_c &pose = allFramesBones[fIdx];
			kfSurfFrame_c &outFrame = sf.xyzFrames[fIdx];
			outFrame.verts.resize(is->numVerts);
			iv = is->pFirstVert();
			for(int j = 0; j < is->numVerts; j++) {
				vec3_c pos(0.f, 0.f, 0.f);
				vec3_c nrm(0.f, 0.f, 0.f);
				for(int k = 0; k < iv->numWeights; k++) {
					const mdrWeight_s *wi = iv->pWeight(k);
					const matrix_c &bm = pose[wi->boneIndex].mat;
					vec3_c tp, tn;
					bm.transformPoint(vec3_c(wi->offset), tp);
					bm.transformNormal(vec3_c(iv->normal), tn);
					pos += tp * wi->boneWeight;
					nrm += tn * wi->boneWeight;
				}
				nrm.normalize();
				outFrame.verts[j].xyz = pos;
				outFrame.verts[j].normal = nrm;
				iv = iv->pNextVert();
			}
		}

		surfRelOfs += (u32)is->ofsEnd;
	}

	// Populate per-frame tags from mdrTag_s bone matrices
	this->tagNames.clear();
	this->tagFrames.clear();
	if(h->numTags > 0) {
		const mdrTag_s *tags = (const mdrTag_s *)(buf + h->ofsTags);
		this->tagNames.resize(h->numTags);
		for(int t = 0; t < h->numTags; t++) {
			char tagName[MDR_TAG_NAME_LEN + 1];
			MDR_CopyBoundedString(tagName, sizeof(tagName), tags[t].name, MDR_TAG_NAME_LEN);
			this->tagNames[t] = tagName;
		}
		this->tagFrames.resize(h->numFrames);
		for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
			const boneOrArray_c &pose = allFramesBones[fIdx];
			this->tagFrames[fIdx].tags.resize(h->numTags);
			for(int t = 0; t < h->numTags; t++) {
				const matrix_c &bm = pose[tags[t].boneIndex].mat;
				tagOr_c &to = this->tagFrames[fIdx].tags[t];
				to.pos = bm.getOrigin();
				to.axis = bm.getAxis();
			}
		}
	}

	return false;
}

// Self-test helper verifying synthetic raw/uncompressed (ofsFrames >= 0) MDR v2 loading.
static bool MDR_RunRawFrameSelfTest() {
	const u32 hdrSize = sizeof(mdrHeader_s);
	const u32 frameSize = sizeof(mdrFrameHeader_s) + sizeof(mdrBone_s);
	const u32 vertBytes = 3 * (sizeof(mdrVertex_s) + sizeof(mdrWeight_s));
	const u32 triBytes = sizeof(mdrTriangle_s);
	const u32 surfBytes = sizeof(mdrSurface_s) + vertBytes + triBytes;
	const u32 lodBytes = sizeof(mdrLOD_s) + surfBytes;
	const u32 tagBytes = sizeof(mdrTag_s);
	const u32 totalBytes = hdrSize + frameSize + lodBytes + tagBytes;

	arraySTD_c<byte> buf;
	buf.resize(totalBytes);
	memset(buf.getArray(), 0, totalBytes);
	byte *raw = buf.getArray();

	mdrHeader_s *h = (mdrHeader_s *)raw;
	h->ident = MDR_IDENT;
	h->version = MDR_VERSION;
	strcpy(h->name, "synthetic_raw.mdr");
	h->numFrames = 1;
	h->numBones = 1;
	h->ofsFrames = (int)hdrSize; // >= 0 => raw uncompressed mdrFrameHeader_s!
	h->numLODs = 1;
	h->ofsLODs = (int)(hdrSize + frameSize);
	h->numTags = 1;
	h->ofsTags = (int)(hdrSize + frameSize + lodBytes);
	h->ofsEnd = (int)totalBytes;

	mdrFrameHeader_s *fh = (mdrFrameHeader_s *)(raw + h->ofsFrames);
	fh->bounds[0][0] = -16.f; fh->bounds[0][1] = -16.f; fh->bounds[0][2] = 0.f;
	fh->bounds[1][0] = 16.f;  fh->bounds[1][1] = 16.f;  fh->bounds[1][2] = 32.f;
	fh->radius = 32.f;
	strcpy(fh->name, "raw_bind");
	mdrBone_s *b0 = (mdrBone_s *)((byte *)fh + sizeof(mdrFrameHeader_s));
	b0->matrix[0][0] = 1.f; b0->matrix[0][3] = 4.f;
	b0->matrix[1][1] = 1.f; b0->matrix[1][3] = 8.f;
	b0->matrix[2][2] = 1.f; b0->matrix[2][3] = 12.f;

	mdrLOD_s *lod = (mdrLOD_s *)(raw + h->ofsLODs);
	lod->numSurfaces = 1;
	lod->ofsSurfaces = sizeof(mdrLOD_s);
	lod->ofsEnd = lodBytes;

	mdrSurface_s *sf = (mdrSurface_s *)((byte *)lod + lod->ofsSurfaces);
	sf->ident = MDR_IDENT;
	strcpy(sf->name, "raw_surf");
	strcpy(sf->shader, "textures/common/white");
	sf->ofsHeader = (int)(raw - (byte *)sf);
	sf->numVerts = 3;
	sf->ofsVerts = sizeof(mdrSurface_s);
	sf->numTriangles = 1;
	sf->ofsTriangles = sizeof(mdrSurface_s) + vertBytes;
	sf->ofsEnd = surfBytes;

	byte *vp = (byte *)sf + sf->ofsVerts;
	const float triCoords[3][3] = { { 0.f, 0.f, 0.f }, { 10.f, 0.f, 0.f }, { 0.f, 10.f, 0.f } };
	for(u32 i = 0; i < 3; i++) {
		mdrVertex_s *mv = (mdrVertex_s *)vp;
		mv->normal[2] = 1.f;
		mv->texCoords[0] = (i == 1) ? 1.f : 0.f;
		mv->texCoords[1] = (i == 2) ? 1.f : 0.f;
		mv->numWeights = 1;
		mdrWeight_s *mw = (mdrWeight_s *)(vp + sizeof(mdrVertex_s));
		mw->boneIndex = 0;
		mw->boneWeight = 1.f;
		mw->offset[0] = triCoords[i][0];
		mw->offset[1] = triCoords[i][1];
		mw->offset[2] = triCoords[i][2];
		vp += sizeof(mdrVertex_s) + sizeof(mdrWeight_s);
	}
	mdrTriangle_s *tr = (mdrTriangle_s *)((byte *)sf + sf->ofsTriangles);
	tr->indexes[0] = 0; tr->indexes[1] = 1; tr->indexes[2] = 2;

	mdrTag_s *tg = (mdrTag_s *)(raw + h->ofsTags);
	tg->boneIndex = 0;
	strcpy(tg->name, "tag_torso");

	skelModelIMPL_c skel;
	skelAnimGeneric_c anim;
	if(skel.loadMDR(raw, totalBytes, "synthetic_raw.mdr") ||
		anim.loadMDRAnim(raw, totalBytes, "synthetic_raw.mdr")) {
		return true;
	}
	const skelModelAPI_i *api = &skel;
	if(api->getNumBones() != 1 || api->getNumSurfs() != 1 ||
		api->getTotalVertexCount() != 3 || api->getTotalTriangleCount() != 1 ||
		api->getLocalBoneIndexForBoneName("tag_torso") != 0) {
		return true;
	}
	vec3_c p0;
	api->getBaseFrameABS()[0].mat.transformPoint(api->getSurface(0)->getWeights()[0].ofs, p0);
	if(fabsf(p0.x - 4.f) > 1e-3f || fabsf(p0.y - 8.f) > 1e-3f || fabsf(p0.z - 12.f) > 1e-3f) {
		return true;
	}
	return false;
}

// "mdrTest [filter]": validates raw & compressed MDR v2 support and loads every mounted models/**/*.mdr.
static void MDR_TestModels_f() {
	const char *filter = g_core->Argc() > 1 ? g_core->Argv(1) : "";
	if(MDR_RunRawFrameSelfTest()) {
		g_core->RedWarning("mdrTest: FAILED synthetic raw-frame (ofsFrames >= 0) self-test\n");
		return;
	}

	int numFiles = 0;
	char **files = g_vfs->FS_ListFiles("models", ".mdr", &numFiles);
	u32 tried = 0, loaded = 0, animLoaded = 0, shownFailures = 0;
	u32 totalBones = 0, totalSurfs = 0, totalVerts = 0, totalTris = 0, totalFrames = 0;

	for(int i = 0; i < numFiles; i++) {
		const char *rel = files[i];
		if(rel == 0 || rel[0] == 0)
			continue;
		str fname = "models/";
		fname.append(rel);
		if(filter[0] && !strstr(fname.c_str(), filter))
			continue;

		tried++;
		skelModelIMPL_c *m = new skelModelIMPL_c;
		if(m->loadMDR(fname)) {
			if(shownFailures < 20) {
				g_core->Print("mdrTest: FAILED mesh %s\n", fname.c_str());
			}
			shownFailures++;
			delete m;
			continue;
		}
		loaded++;
		const skelModelAPI_i *api = m;
		totalBones += api->getNumBones();
		totalSurfs += api->getNumSurfs();
		totalVerts += api->getTotalVertexCount();
		totalTris += api->getTotalTriangleCount();

		skelAnimGeneric_c *anim = new skelAnimGeneric_c;
		u32 nFrames = 0;
		if(!anim->loadMDRAnim(fname)) {
			animLoaded++;
			const skelAnimAPI_i *aApi = anim;
			nFrames = aApi->getNumFrames();
			totalFrames += nFrames;
		}
		delete anim;

		const boneOrArray_c &pose = api->getBaseFrameABS();
		aabb bb;
		bb.clear();
		for(u32 s = 0; s < api->getNumSurfs(); s++) {
			const skelSurfaceAPI_i *sf = api->getSurface(s);
			const skelVert_s *v = sf->getVerts();
			const skelWeight_s *w = sf->getWeights();
			for(u32 j = 0; j < sf->getNumVerts(); j++, v++) {
				vec3_c p(0.f, 0.f, 0.f);
				for(u32 k = 0; k < v->numWeights; k++) {
					const skelWeight_s &wk = w[v->firstWeight + k];
					vec3_c q;
					pose[wk.boneIndex].mat.transformPoint(wk.ofs, q);
					p += q * wk.weight;
				}
				bb.addPoint(p);
			}
		}
		vec3_c sizes = bb.getSizes();
		if(tried <= 5 || (filter[0] && tried <= 50)) {
			const char *mat0 = api->getNumSurfs() ? api->getSurface(0)->getMatName() : "";
			g_core->Print("mdrTest: %s bones %u surfs %u verts %u tris %u frames %u mat0 '%s' size %.1f x %.1f x %.1f\n",
				fname.c_str(), api->getNumBones(), api->getNumSurfs(), api->getTotalVertexCount(),
				api->getTotalTriangleCount(), nFrames, mat0, sizes[0], sizes[1], sizes[2]);
		}
		delete m;
	}

	if(files) {
		g_vfs->FS_FreeFileList(files);
	}
	g_core->Print("mdrTest: raw self-test PASS; %u of %u meshes loaded (%u anims), %u failed; bones %u surfs %u verts %u tris %u frames %u\n",
		loaded, tried, animLoaded, tried - loaded, totalBones, totalSurfs, totalVerts, totalTris, totalFrames);
}
static aCmd_c mdr_testModels("mdrTest", MDR_TestModels_f);
