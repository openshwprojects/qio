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
// skelModelMDS.cpp - Return to Castle Wolfenstein .mds (MDSW v4) skeletal mesh & animation loader.

#include "skelModelImpl.h"
#include "skelAnimImpl.h"
#include "sk_local.h"
#include <fileFormats/mds_file_format.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <math/aabb.h>
#include <math/matrix.h>
#include <math/quat.h>
#include <shared/autoCmd.h>
#include <float.h>
#include <math.h>
#include <string.h>

namespace {

bool MDS_IsFiniteFloat(float f) {
	return _finite(f) != 0;
}

void MDS_CopyBoundedString(char *dst, u32 dstCap, const char *src, u32 srcMax) {
	u32 len = 0;
	while(len < srcMax && len + 1 < dstCap && src[len] != 0) {
		dst[len] = src[len];
		len++;
	}
	dst[len] = 0;
}

void MDS_ComputeBoneRecursive(const mdsHeader_t *h, const mdsFrame_t *f, int boneIndex,
	const boneDefArray_c &bones, byte computed[MDS_MAX_BONES], boneOrArray_c &outFrameABS) {
	if(boneIndex < 0 || boneIndex >= h->numBones || computed[boneIndex])
		return;

	const mdsBoneInfo_t *bd = h->pBone((u32)boneIndex);
	if(bd->parent >= 0 && !computed[bd->parent]) {
		MDS_ComputeBoneRecursive(h, f, bd->parent, bones, computed, outFrameABS);
	}

	const mdsBoneFrameCompressed_t *bi = f->pBone((u32)boneIndex);
	vec3_c offsetAngles = bi->getOfsAngles();
	matrix_c matRot;
	matRot.fromAngles(offsetAngles);
	vec3_c point(bd->parentDist, 0.f, 0.f);
	matRot.transformPoint(point);

	vec3_c parentOrigin;
	if(bd->parent < 0) {
		parentOrigin = f->parentOffset;
	} else {
		parentOrigin = outFrameABS[bd->parent].mat.getOrigin();
	}
	point += parentOrigin;

	vec3_c angles = bi->getAngles();
	matrix_c rollMatrix;
	rollMatrix.setupXRotation(angles[ROLL]);
	matrix_c yawMatrix;
	yawMatrix.setupZRotation(angles[YAW]);
	matrix_c pitchMatrix;
	pitchMatrix.setupYRotation(angles[PITCH]);

	matrix_c rotMatrix = yawMatrix * pitchMatrix * rollMatrix;
	rotMatrix.inverse();

	boneOr_s &bor = outFrameABS[boneIndex];
	bor.boneName = bones[boneIndex].nameIndex;
	bor.mat = rotMatrix;
	bor.mat.setOrigin(point);
	computed[boneIndex] = 1;
}

} // namespace

bool MDS_ValidateHeaderAndBuildBoneDefs(const byte *fileData, u32 fileLen, const char *fname,
	const mdsHeader_t *&outHeader, boneDefArray_c &outBones) {
	outHeader = 0;
	if(fileData == 0 || fileLen < sizeof(mdsHeader_t)) {
		g_core->RedWarning("MDS file %s is too small (%u bytes)\n", fname, fileLen);
		return true;
	}
	const mdsHeader_t *h = (const mdsHeader_t *)fileData;
	if(h->ident != MDS_IDENT) {
		g_core->RedWarning("MDS file %s header has bad ident (expected MDSW)\n", fname);
		return true;
	}
	if(h->version != MDS_VERSION) {
		g_core->RedWarning("MDS file %s has bad version %i, should be %i\n", fname, h->version, MDS_VERSION);
		return true;
	}
	if(h->ofsEnd < (int)sizeof(mdsHeader_t) || (u32)h->ofsEnd > fileLen) {
		g_core->RedWarning("MDS file %s has invalid ofsEnd %i (fileLen %u)\n", fname, h->ofsEnd, fileLen);
		return true;
	}
	const u32 endBytes = (u32)h->ofsEnd;
	if(h->numFrames < 1 || h->numFrames > 65536) {
		g_core->RedWarning("MDS file %s has invalid numFrames %i\n", fname, h->numFrames);
		return true;
	}
	if(h->numBones < 1 || h->numBones > MDS_MAX_BONES) {
		g_core->RedWarning("MDS file %s has invalid numBones %i\n", fname, h->numBones);
		return true;
	}
	if(h->numSurfaces < 0 || h->numSurfaces > MDS_MAX_SURFACES * 2) {
		g_core->RedWarning("MDS file %s has invalid numSurfaces %i\n", fname, h->numSurfaces);
		return true;
	}
	if(h->numTags < 0 || h->numTags > MDS_MAX_TAGS * 2) {
		g_core->RedWarning("MDS file %s has invalid numTags %i\n", fname, h->numTags);
		return true;
	}
	if(h->ofsBones < (int)sizeof(mdsHeader_t) ||
		(u32)h->ofsBones > endBytes ||
		(u32)h->numBones * sizeof(mdsBoneInfo_t) > endBytes - (u32)h->ofsBones) {
		g_core->RedWarning("MDS file %s bone info table out of bounds\n", fname);
		return true;
	}
	u32 frameStride = (u32)sizeof(mdsFrame_t) + (u32)h->numBones * (u32)sizeof(mdsBoneFrameCompressed_t);
	if(h->ofsFrames < (int)sizeof(mdsHeader_t) ||
		(u32)h->ofsFrames > endBytes ||
		(u32)h->numFrames > (endBytes - (u32)h->ofsFrames) / frameStride) {
		g_core->RedWarning("MDS file %s frames table out of bounds\n", fname);
		return true;
	}
	if(h->numTags > 0) {
		if(h->ofsTags < (int)sizeof(mdsHeader_t) ||
			(u32)h->ofsTags > endBytes ||
			(u32)h->numTags * sizeof(mdsTag_t) > endBytes - (u32)h->ofsTags) {
			g_core->RedWarning("MDS file %s tags table out of bounds\n", fname);
			return true;
		}
		for(int t = 0; t < h->numTags; t++) {
			const mdsTag_t *tg = h->pTag((u32)t);
			if(tg->boneIndex < 0 || tg->boneIndex >= h->numBones) {
				g_core->RedWarning("MDS file %s tag %i has invalid boneIndex %i\n", fname, t, tg->boneIndex);
				return true;
			}
		}
	}

	outBones.resize(h->numBones);
	for(int i = 0; i < h->numBones; i++) {
		const mdsBoneInfo_t *bi = h->pBone((u32)i);
		if(bi->parent < -1 || bi->parent >= h->numBones || bi->parent == i || !MDS_IsFiniteFloat(bi->parentDist)) {
			g_core->RedWarning("MDS file %s bone %i has invalid parent %i\n", fname, i, bi->parent);
			return true;
		}
		char bName[65];
		MDS_CopyBoundedString(bName, sizeof(bName), bi->name, 64);
		outBones[i].nameIndex = SK_RegisterString(bName);
		outBones[i].parentIndex = bi->parent;
	}
	// Verify bone hierarchy is acyclic
	for(int i = 0; i < h->numBones; i++) {
		int cur = outBones[i].parentIndex;
		int steps = 0;
		while(cur != -1) {
			steps++;
			if(steps > h->numBones) {
				g_core->RedWarning("MDS file %s has cyclic bone hierarchy at bone %i\n", fname, i);
				return true;
			}
			cur = outBones[cur].parentIndex;
		}
	}
	// Ensure tag names are registered on their target bones if a bone had an empty name
	for(int t = 0; t < h->numTags; t++) {
		const mdsTag_t *tg = h->pTag((u32)t);
		char tName[65];
		MDS_CopyBoundedString(tName, sizeof(tName), tg->name, 64);
		if(tName[0] != 0) {
			const char *curName = SK_GetString(outBones[tg->boneIndex].nameIndex);
			if(curName == 0 || curName[0] == 0) {
				outBones[tg->boneIndex].nameIndex = SK_RegisterString(tName);
			}
		}
	}

	outHeader = h;
	return false;
}

bool MDS_BuildFrameBonesABS(const mdsHeader_t *h, u32 fileLen, u32 frameNum,
	const boneDefArray_c &bones, boneOrArray_c &outFrameABS) {
	(void)fileLen;
	if(h == 0 || frameNum >= (u32)h->numFrames)
		return true;

	const mdsFrame_t *f = h->pFrame(frameNum);
	if(!MDS_IsFiniteFloat(f->parentOffset[0]) ||
		!MDS_IsFiniteFloat(f->parentOffset[1]) ||
		!MDS_IsFiniteFloat(f->parentOffset[2])) {
		return true;
	}

	outFrameABS.resize(h->numBones);
	byte computed[MDS_MAX_BONES];
	memset(computed, 0, sizeof(computed));
	for(int b = 0; b < h->numBones; b++) {
		MDS_ComputeBoneRecursive(h, f, b, bones, computed, outFrameABS);
	}
	return false;
}

bool skelModelIMPL_c::loadMDS(const char *fname) {
	this->name = fname;

	byte *fileData = 0;
	u32 fileLen = g_vfs->FS_ReadFile(fname, (void **)&fileData);
	if(fileData == 0) {
		return true;
	}

	const mdsHeader_t *h = 0;
	if(MDS_ValidateHeaderAndBuildBoneDefs(fileData, fileLen, fname, h, this->bones)) {
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	const u32 endBytes = (u32)h->ofsEnd;
	if(h->numSurfaces > 0 && (h->ofsSurfaces < (int)sizeof(mdsHeader_t) || (u32)h->ofsSurfaces >= endBytes)) {
		g_core->RedWarning("MDS file %s has out-of-bounds ofsSurfaces %i\n", fname, h->ofsSurfaces);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	this->surfs.resize(h->numSurfaces);
	u32 surfOfs = (u32)h->ofsSurfaces;
	for(int i = 0; i < h->numSurfaces; i++) {
		if(surfOfs > endBytes || endBytes - surfOfs < sizeof(mdsSurface_t)) {
			g_core->RedWarning("MDS file %s surface %i header out of bounds\n", fname, i);
			this->surfs.clear();
			g_vfs->FS_FreeFile(fileData);
			return true;
		}
		const mdsSurface_t *sf = (const mdsSurface_t *)(fileData + surfOfs);
		if(sf->ofsEnd < (int)sizeof(mdsSurface_t) || (u32)sf->ofsEnd > endBytes - surfOfs) {
			g_core->RedWarning("MDS file %s surface %i ofsEnd %i out of bounds\n", fname, i, sf->ofsEnd);
			this->surfs.clear();
			g_vfs->FS_FreeFile(fileData);
			return true;
		}
		const u32 surfSize = (u32)sf->ofsEnd;
		if(sf->numVerts < 0 || sf->numVerts > MDS_MAX_VERTS * 2 ||
			sf->numTriangles < 0 || sf->numTriangles > MDS_MAX_TRIANGLES * 2) {
			g_core->RedWarning("MDS file %s surface %i invalid counts (%i verts, %i tris)\n",
				fname, i, sf->numVerts, sf->numTriangles);
			this->surfs.clear();
			g_vfs->FS_FreeFile(fileData);
			return true;
		}

		skelSurfIMPL_c &s = this->surfs[i];
		char surfName[65];
		char shaderName[65];
		MDS_CopyBoundedString(surfName, sizeof(surfName), sf->name, 64);
		MDS_CopyBoundedString(shaderName, sizeof(shaderName), sf->shader, 64);
		s.surfName = surfName;
		s.matName = shaderName;

		if(sf->numTriangles > 0) {
			if(sf->ofsTriangles < (int)sizeof(mdsSurface_t) ||
				(u32)sf->ofsTriangles > surfSize ||
				(u32)sf->numTriangles * sizeof(mdsTriangle_t) > surfSize - (u32)sf->ofsTriangles) {
				g_core->RedWarning("MDS file %s surface %i triangles out of bounds\n", fname, i);
				this->surfs.clear();
				g_vfs->FS_FreeFile(fileData);
				return true;
			}
		}
		s.indices.resize(sf->numTriangles * 3);
		for(int j = 0; j < sf->numTriangles; j++) {
			const mdsTriangle_t *tri = sf->pTri((u32)j);
			for(int c = 0; c < 3; c++) {
				if(tri->indexes[c] < 0 || tri->indexes[c] >= sf->numVerts) {
					g_core->RedWarning("MDS file %s surface %i triangle %i index %i out of range\n",
						fname, i, j, tri->indexes[c]);
					this->surfs.clear();
					g_vfs->FS_FreeFile(fileData);
					return true;
				}
				s.indices[j * 3 + c] = (u16)tri->indexes[c];
			}
		}

		if(sf->numVerts > 0 && (sf->ofsVerts < (int)sizeof(mdsSurface_t) || (u32)sf->ofsVerts > surfSize)) {
			g_core->RedWarning("MDS file %s surface %i ofsVerts out of bounds\n", fname, i);
			this->surfs.clear();
			g_vfs->FS_FreeFile(fileData);
			return true;
		}

		u32 totalWeights = 0;
		u32 vRelOfs = (u32)sf->ofsVerts;
		for(int j = 0; j < sf->numVerts; j++) {
			if(vRelOfs > surfSize || surfSize - vRelOfs < sizeof(mdsVertex_t)) {
				g_core->RedWarning("MDS file %s surface %i vertex %i truncated\n", fname, i, j);
				this->surfs.clear();
				g_vfs->FS_FreeFile(fileData);
				return true;
			}
			const mdsVertex_t *iv = (const mdsVertex_t *)((const byte *)sf + vRelOfs);
			if(iv->numWeights < 1 || iv->numWeights > MDS_MAX_BONES) {
				g_core->RedWarning("MDS file %s surface %i vertex %i invalid numWeights %i\n",
					fname, i, j, iv->numWeights);
				this->surfs.clear();
				g_vfs->FS_FreeFile(fileData);
				return true;
			}
			u32 vBytes = (u32)sizeof(mdsVertex_t) + (u32)iv->numWeights * (u32)sizeof(mdsWeight_t);
			if(vBytes > surfSize - vRelOfs) {
				g_core->RedWarning("MDS file %s surface %i vertex %i weights out of bounds\n", fname, i, j);
				this->surfs.clear();
				g_vfs->FS_FreeFile(fileData);
				return true;
			}
			for(int k = 0; k < iv->numWeights; k++) {
				const mdsWeight_t *wi = iv->pWeight((u32)k);
				if(wi->boneIndex < 0 || wi->boneIndex >= h->numBones) {
					g_core->RedWarning("MDS file %s surface %i vertex %i boneIndex %i out of range\n",
						fname, i, j, wi->boneIndex);
					this->surfs.clear();
					g_vfs->FS_FreeFile(fileData);
					return true;
				}
			}
			totalWeights += (u32)iv->numWeights;
			vRelOfs += vBytes;
		}

		s.verts.resize(sf->numVerts);
		s.weights.resize(totalWeights);
		u32 weightCursor = 0;
		const mdsVertex_t *iv = sf->pFirstVert();
		for(int j = 0; j < sf->numVerts; j++) {
			skelVert_s &v = s.verts[j];
			v.n = iv->normal;
			v.tc = iv->texCoords;
			v.t.clear();
			v.firstWeight = (u16)weightCursor;
			v.numWeights = (u16)iv->numWeights;

			float wSum = 0.f;
			for(int k = 0; k < iv->numWeights; k++) {
				const mdsWeight_t *wi = iv->pWeight((u32)k);
				skelWeight_s &w = s.weights[weightCursor + k];
				w.boneIndex = (short)wi->boneIndex;
				w.ofs = wi->offset;
				w.weight = wi->boneWeight;
				wSum += wi->boneWeight;
			}
			if(wSum > 1e-5f && fabsf(wSum - 1.f) > 1e-4f) {
				float invSum = 1.f / wSum;
				for(int k = 0; k < iv->numWeights; k++) {
					s.weights[weightCursor + k].weight *= invSum;
				}
			}
			weightCursor += (u32)iv->numWeights;
			iv = iv->pNextVert();
		}

		surfOfs += surfSize;
	}

	if(MDS_BuildFrameBonesABS(h, fileLen, 0, this->bones, this->baseFrameABS)) {
		g_core->RedWarning("MDS file %s failed to build base frame skeleton\n", fname);
		this->surfs.clear();
		this->bones.clear();
		this->baseFrameABS.clear();
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	g_vfs->FS_FreeFile(fileData);

	SK_ApplyDefaultSkinMaterials(fname, this->surfs);
	SK_PrecalcSurfaceTBN(this->surfs, this->baseFrameABS, true);
	return false;
}

bool skelAnimGeneric_c::loadMDSAnim(const char *fname) {
	byte *fileData = 0;
	u32 fileLen = g_vfs->FS_ReadFile(fname, (void **)&fileData);
	if(fileData == 0) {
		return true;
	}

	const mdsHeader_t *h = 0;
	if(MDS_ValidateHeaderAndBuildBoneDefs(fileData, fileLen, fname, h, this->bones)) {
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	this->animFileName = fname;
	this->frameTime = 0.05f; // 20 FPS default (wolfAnim.cfg overrides per sub-animation)
	this->frames.resize(h->numFrames);

	boneOrArray_c frameABS;
	boneOrArray_c frameRel;
	for(int i = 0; i < h->numFrames; i++) {
		if(MDS_BuildFrameBonesABS(h, fileLen, (u32)i, this->bones, frameABS)) {
			g_core->RedWarning("MDS anim %s failed to decode frame %i\n", fname, i);
			g_vfs->FS_FreeFile(fileData);
			return true;
		}
		frameRel.absBonesToLocalBones(&this->bones, &frameABS);

		skelFrame_c &of = this->frames[i];
		const mdsFrame_t *mf = h->pFrame((u32)i);
		of.bounds.fromTwoPoints(mf->bounds[0], mf->bounds[1]);
		of.bones.resize(h->numBones);
		const boneOr_s *bRelOr = frameRel.getArray();
		for(int j = 0; j < h->numBones; j++, bRelOr++) {
			quat_c q = bRelOr->mat.getQuat();
			q.normalize();
			of.bones[j].setQuat(q);
			of.bones[j].setVec3(bRelOr->mat.getOrigin());
		}
	}

	this->totalTime = this->frameTime * this->frames.size();
	this->frameRate = 1.f / this->frameTime;
	g_vfs->FS_FreeFile(fileData);
	return false;
}

// "mdsTest [filter]": loads every mounted models/**/*.mds mesh and skeletal animation.
static void MDS_TestModels_f() {
	const char *filter = g_core->Argc() > 1 ? g_core->Argv(1) : "";
	int numFiles = 0;
	char **files = g_vfs->FS_ListFiles("models", ".mds", &numFiles);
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
		if(m->loadMDS(fname)) {
			if(shownFailures < 20) {
				g_core->Print("mdsTest: FAILED mesh %s\n", fname.c_str());
			}
			shownFailures++;
			delete m;
			continue;
		}
		const skelModelAPI_i *api = m;
		if(api->getNumBones() == 0) {
			g_core->Print("mdsTest: FAILED %s (0 bones exposed)\n", fname.c_str());
			shownFailures++;
			delete m;
			continue;
		}
		loaded++;
		totalBones += api->getNumBones();
		totalSurfs += api->getNumSurfs();
		totalVerts += api->getTotalVertexCount();
		totalTris += api->getTotalTriangleCount();

		skelAnimGeneric_c *anim = new skelAnimGeneric_c;
		u32 nFrames = 0;
		if(!anim->loadMDSAnim(fname)) {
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
			int headBone = api->getLocalBoneIndexForBoneName("tag_head");
			g_core->Print("mdsTest: %s bones %u surfs %u verts %u tris %u frames %u tag_head %i mat0 '%s' size %.1f x %.1f x %.1f\n",
				fname.c_str(), api->getNumBones(), api->getNumSurfs(), api->getTotalVertexCount(),
				api->getTotalTriangleCount(), nFrames, headBone, mat0, sizes[0], sizes[1], sizes[2]);
		}
		delete m;
	}

	if(files) {
		g_vfs->FS_FreeFileList(files);
	}
	g_core->Print("mdsTest: %u of %u meshes loaded (%u anims), %u failed; bones %u surfs %u verts %u tris %u frames %u\n",
		loaded, tried, animLoaded, tried - loaded, totalBones, totalSurfs, totalVerts, totalTris, totalFrames);
}
static aCmd_c mds_testModels("mdsTest", MDS_TestModels_f);
