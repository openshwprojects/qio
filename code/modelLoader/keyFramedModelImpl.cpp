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
// keyFramedModelImpl.cpp - per vertex model animation (Quake3 md3 style)
#include "keyFramedModelImpl.h"
#include "../fileFormats/md3_file_format.h"
#include "../fileFormats/md2_file_format.h"
#include "../fileFormats/mdc_file_format.h"
#include "../fileFormats/tan_file_format.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/materialSystemAPI.h>
#include <api/staticModelCreatorAPI.h>
#include <api/colMeshBuilderAPI.h>
#include "modelLoaderLocal.h"
#include <shared/autoCmd.h>
#include <float.h>
#include <math.h>
#include <string.h>

const char *kfSurf_c::getSurfName() const {
	return name;
}
const char *kfSurf_c::getMatName() const {
	return matName;
}
//class mtrAPI_i *kfSurf_c::getMaterial() const {
//	return mat;
//}
const rIndexBuffer_c *kfSurf_c::getIBO() const {
	return &indices;
}
u32 kfSurf_c::getNumVertices() const {
	return texCoords.size();
}
u32 kfSurf_c::getNumVerts() const {
	return texCoords.size();
}
u32 kfSurf_c::getNumTriangles() const {
	return indices.getNumTriangles();
}
void kfSurf_c::copyTexCoords(void *outTC, u32 outStride) const {
	byte *p = (byte*)outTC;
	u32 numTexCoords = texCoords.size();
	const vec2_c *tc = texCoords.getArray();
	for(u32 i = 0; i < numTexCoords; i++, tc++) {
		memcpy(p,tc,sizeof(vec2_c));

		p += outStride;
	}
}
void kfSurf_c::instanceSingleFrame(void *outXYZ, u32 outStride, u32 frameNum) const {
	const kfSurfFrame_c &f = this->xyzFrames[frameNum];
	byte *p = (byte*)outXYZ;
	u32 numVerts = texCoords.size();
	const kfVert_c *in = f.verts.getArray();
	for(u32 i = 0; i < numVerts; i++, in++) {
		memcpy(p,in->xyz,sizeof(vec3_c));
		memcpy(p+12,in->normal,sizeof(vec3_c));
		p += outStride;
	}
}
void kfSurf_c::instance(void *outXYZ, u32 outStride, u32 from, u32 to, float lerp) const {
	if(lerp == 0.f) {
		instanceSingleFrame(outXYZ,outStride,from);
		return;
	} else if(lerp == 1.f) {
		instanceSingleFrame(outXYZ,outStride,to);
		return;
	}
	const kfSurfFrame_c &fromFrame = this->xyzFrames[from];	
	const kfSurfFrame_c &toFrame = this->xyzFrames[to];
	byte *p = (byte*)outXYZ;
	u32 numVerts = texCoords.size();
	const kfVert_c *fromVert = fromFrame.verts.getArray();
	const kfVert_c *toVert = toFrame.verts.getArray();
	for(u32 i = 0; i < numVerts; i++,toVert++, fromVert++) {
		((vec3_c*)p)->lerpResult(fromVert->xyz,toVert->xyz, lerp);
		vec3_c *outN = (vec3_c*)(p + 12);
		outN->lerpResult(fromVert->normal, toVert->normal, lerp);
		if(outN->lenSQ() > 1e-12f) {
			outN->normalize();
		}
		p += outStride;
	}
}

bool kfModelImpl_c::load(const char *fname) {
	if(fname == 0 || fname[0] == 0) {
		return true;
	}
	this->fname = fname;
	const char *ext = G_strgetExt(fname);
	if(ext == 0) {
		g_core->RedWarning("kfModelImpl_c::load: %s has no extension\n",fname);
		return true;
	}
	if(!_stricmp(ext,"md3")) {
		return loadMD3(fname);
	} else if(!_stricmp(ext,"mdc")) {
		return loadMDC(fname);
	} else if(!_stricmp(ext,"md2")) {
		return loadMD2(fname);
	} else if(!_stricmp(ext,"tan")) {
		return loadTAN(fname);
	} else if(!_stricmp(ext,"mdr")) {
		return loadMDR(fname);
	} else {
		g_core->RedWarning("kfModelImpl_c::load: %s has unknown extension\n",fname);
	}
	return true; // error
}
bool kfModelImpl_c::loadMD3(const char *fname) {
	byte *buf;
	u32 len = g_vfs->FS_ReadFile(fname,(void**)&buf);
	if(buf == 0)
		return true;
	bool res = loadMD3(buf,len,fname);
	g_vfs->FS_FreeFile(buf);
	return res;
}
bool kfModelImpl_c::loadMD3(const byte *buf, const u32 fileLen, const char *fname) {
	const md3Header_s *h = (const md3Header_s *) buf;
	if(h->ident != MD3_IDENT) {
		g_core->RedWarning("kfModelImpl_c::loadMD3: %s has bad ident %i, should be \"IDP3\"\n",fname,h->ident);
		return true; // error
	}
	if(h->version != MD3_VERSION) {
		g_core->RedWarning("kfModelImpl_c::loadMD3: %s has bad version %i, should be %i\n",fname,h->ident,MD3_VERSION);
		return true; // error
	}
	surfs.resize(h->numSurfaces);
	kfSurf_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		const md3Surface_s *is = h->pSurf(i);
		//if(is->ident != MD3_SURF_IDENT)
		sf->name = is->name;
		u32 numIndices = is->numTriangles*3;
		u16 *indices = sf->indices.initU16(numIndices);
		const u32 *firstIndex = is->getFirstIndex();
		for(u32 j = 0; j < numIndices; j++) {
			indices[j] = firstIndex[j];
		}
		sf->texCoords.resize(is->numVerts);
		vec2_c *tc = sf->texCoords.getArray();
		for(u32 j = 0; j < is->numVerts; j++, tc++) {
			const md3St_s *st = is->getSt(j);
			tc->x = st->st[0];
			tc->y = st->st[1];
		}
		sf->xyzFrames.resize(h->numFrames);
		kfSurfFrame_c *f = sf->xyzFrames.getArray();
		const md3XyzNormal_s *xyzNormal = is->getXYZNormal(0);
		for(u32 j = 0; j < h->numFrames; j++, f++) {
			f->verts.resize(is->numVerts);
			kfVert_c *v = f->verts.getArray();
			for(u32 k = 0; k < is->numVerts; k++, v++) {
				v->xyz = xyzNormal->getPos();
				v->normal = xyzNormal->getNormal();
				xyzNormal++;
			}
		}
		for(u32 j = 0; j < is->numShaders; j++) {
			const md3Shader_s *shi = is->getShader(j);
			if(j == 0) {
				sf->matName = shi->name;
				// avoid using image directly - always prefer material
				sf->matName.stripExtension();
//				sf->mat = g_ms->registerMaterial(sf->matName);
			}
		}
	}
	frames.resize(h->numFrames);
	kfFrame_c *of = frames.getArray();
	for(u32 i = 0; i < h->numFrames; i++, of++) {
		const md3Frame_s *f = h->pFrame(i);
		of->name = f->name;
		of->bounds.fromTwoPoints(f->bounds[0],f->bounds[1]);
		of->localOrigin = f->localOrigin;
		of->radius = f->radius;
	}
	// load tags
	const md3Tag_s *tag = h->getTags();
	tagNames.resize(h->numTags);
	for(u32 j = 0; j < h->numTags; j++, tag++) {
		tagNames[j] = tag->name;
	}
	tag = h->getTags();
	tagFrames.resize(h->numFrames);
	for(u32 i = 0; i < h->numFrames; i++) {
		kfTagFrame_c &f = tagFrames[i];
		f.tags.resize(h->numTags);
		for(u32 j = 0; j < h->numTags; j++, tag++) {
			f.tags[j].axis = tag->axis;
			f.tags[j].pos = tag->origin;
		}
	}
	return false; // no error
}
bool kfModelImpl_c::loadMD2(const char *fname) {
	byte *buf;
	u32 len = g_vfs->FS_ReadFile(fname,(void**)&buf);
	if(buf == 0)
		return true;
	bool res = loadMD2(buf,len,fname);
	g_vfs->FS_FreeFile(buf);
	return res;
}
bool kfModelImpl_c::loadMD2(const byte *buf, const u32 fileLen, const char *fname) {
	const md2Header_s *h = (const md2Header_s *) buf;
	if(h->ident != MD2_IDENT) {
		g_core->RedWarning("kfModel_c::loadMD2: %s has bad ident %i, should be \"IDP2\"\n",fname,h->ident);
		return true; // error
	}
	if(h->version != MD2_VERSION) {
		g_core->RedWarning("kfModel_c::loadMD2: %s has bad version %i, should be 8\n",fname,h->version);
		return true; // error
	}
	kfSurf_c &sf = surfs.pushBack();
	if(h->numSkins) {
		const md2Skin_s *s = h->pSkin(0);
		sf.matName = s->name;
	} else {
		sf.matName = fname;
		sf.matName.stripExtension();
	}
	// decode texcoords
	sf.texCoords.resize(h->numTris*3);
	for(u32 j = 0; j < h->numTris; j++) {
		const md2Triangle_s *t = h->pTri(j);
		for(u32 k = 0; k < 3; k++) {
			const md2TexCoord_s *tc = h->pTC(t->st[k]);
			vec2_c v(tc->s,tc->t);
			v.x /= h->skinWidth;
			v.y /= h->skinHeight;
			sf.texCoords[j*3+k] = v;
		}
		sf.indices.addIndex(j*3+0);
		sf.indices.addIndex(j*3+1);
		sf.indices.addIndex(j*3+2);
	}
	// decode frames and vertices
	this->frames.resize(h->numFrames);
	sf.xyzFrames.resize(h->numFrames);
	for(u32 i = 0; i < h->numFrames; i++) {
		kfFrame_c &of = frames[i];
		const md2Frame_s *f = h->pFrame(i);
		//of.scale = f->scale;
		//of.offset = f->translate;
		vec3_c frameScale = f->scale;
		vec3_c frameTranslate = f->translate;
		of.name = f->name;

		//for(u32 j = 0; j < h->numVertices; j++) {
		//	const md2Vertex_s *v = f->pVertex(j);
		//	printf("Vert %i of %i - normalIndex %i\n",i,h->numVertices,v->normalIndex);
		//	vec3_c p(v->v[0],v->v[1],v->v[2]);
		//	

		//}
		kfSurfFrame_c &xyzFrame = sf.xyzFrames[i];
		xyzFrame.verts.resize(h->numTris*3);
		kfVert_c *ov = xyzFrame.verts.getArray();
		for(u32 j = 0; j < h->numTris; j++) {
			const md2Triangle_s *t = h->pTri(j);
			const md2Vertex_s *v[3];
			//const md2TexCoord_s *tc[3];
			for(u32 k = 0; k < 3; k++) {
				v[k] = f->pVertex(t->vertex[k]);
				//tc[k] = h->pTC(t->st[k]);
			}
			for(u32 k = 0; k < 3; k++) {
				ov[k].xyz.set(v[k]->v[0],v[k]->v[1],v[k]->v[2]);
				ov[k].xyz.scaleXYZ(frameScale);
				ov[k].xyz += frameTranslate;
			}
			vec3_c e1 = ov[1].xyz - ov[0].xyz;
			vec3_c e2 = ov[2].xyz - ov[0].xyz;
			vec3_c fn = e2.crossProduct(e1);
			if(fn.lenSQ() > 1e-12f) {
				fn.normalize();
			} else {
				fn.set(0.f, 0.f, 1.f);
			}
			ov[0].normal = fn;
			ov[1].normal = fn;
			ov[2].normal = fn;
			ov += 3;
		}
	}

	return false; // no error
}
bool kfModelImpl_c::loadMDC(const char *fname) {
	byte *buf;
	u32 len = g_vfs->FS_ReadFile(fname,(void**)&buf);
	if(buf == 0)
		return true;
	bool res = loadMDC(buf,len,fname);
	g_vfs->FS_FreeFile(buf);
	return res;
}
bool kfModelImpl_c::loadMDC(const byte *buf, const u32 fileLen, const char *fname) {
	const mdcHeader_s *h = (const mdcHeader_s *) buf;
	if(h->ident != MDC_IDENT) {
		g_core->RedWarning("kfModel_c::loadMDC: %s has bad ident %i, should be \"IDPC\"\n",fname,h->ident);
		return true; // error
	}
	if(h->version != MDC_VERSION) {
		g_core->RedWarning("kfModel_c::loadMDC: %s has bad version %i, should be %i\n",fname,h->version,MDC_VERSION);
		return true; // error
	}
	surfs.resize(h->numSurfaces);
	kfSurf_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		const mdcSurface_s *is = h->pSurf(i);
		//if(is->ident != MD3_SURF_IDENT)
		sf->name = is->name;
		u32 numIndices = is->numTriangles*3;
		u16 *indices = sf->indices.initU16(numIndices);
		const u32 *firstIndex = is->getFirstIndex();
		for(u32 j = 0; j < numIndices; j++) {
			indices[j] = firstIndex[j];
		}
		sf->texCoords.resize(is->numVerts);
		vec2_c *tc = sf->texCoords.getArray();
		for(u32 j = 0; j < is->numVerts; j++, tc++) {
			const md3St_s *st = is->getSt(j);
			tc->x = st->st[0];
			tc->y = st->st[1];
		}
		// read baseframe verts
		arraySTD_c<kfSurfFrame_c> baseFrames;
		baseFrames.resize(is->numBaseFrames > 0 ? is->numBaseFrames : 1);
		kfSurfFrame_c *f = baseFrames.getArray();
		const md3XyzNormal_s *xyzNormal = is->getXYZNormal(0);
		for(u32 j = 0; j < (u32)is->numBaseFrames; j++, f++) {
			f->verts.resize(is->numVerts);
			kfVert_c *v = f->verts.getArray();
			for(u32 k = 0; k < (u32)is->numVerts; k++, v++) {
				v->xyz = xyzNormal->getPos();
				v->normal = xyzNormal->getNormal();
				xyzNormal++;
			}
		}
		// read frames using baseFrame + indexed compressed delta frame (comp * numVerts)
		const short *frameBaseFrames = is->getFrameBaseFrames();
		const short *frameCompFrames = is->getFrameCompFrames();
		sf->xyzFrames.resize(h->numFrames);
		for(u32 j = 0; j < (u32)h->numFrames; j++) {
			short base = frameBaseFrames[j];
			short comp = frameCompFrames[j];
			if(base < 0 || base >= is->numBaseFrames) {
				base = 0;
			}
			sf->xyzFrames[j] = baseFrames[base];
			// check for no compression
			if(comp < 0 || comp >= is->numCompFrames) {
				continue;
			}
			// add compressed vertex offsets from frame `comp`
			const u32 compBaseOfs = (u32)comp * (u32)is->numVerts;
			for(u32 l = 0; l < (u32)is->numVerts; l++) {
				const mdcXyzCompressed_s *cv = is->getXYZCompressed(compBaseOfs + l);
				vec3_c ofs;
				R_MDC_DecodeXyzCompressed(cv->ofsVec,ofs);
				sf->xyzFrames[j].verts[l].xyz += ofs;
			}
		}
		for(u32 j = 0; j < (u32)is->numShaders; j++) {
			const md3Shader_s *shi = is->getShader(j);
			if(j == 0) {
				sf->matName = shi->name;
				sf->matName.stripExtension();
			}			
		}
	}
	frames.resize(h->numFrames);
	kfFrame_c *of = frames.getArray();
	for(u32 i = 0; i < (u32)h->numFrames; i++, of++) {
		const md3Frame_s *f = h->pFrame(i);
		of->name = f->name;
		of->bounds.fromTwoPoints(f->bounds[0],f->bounds[1]);
		of->localOrigin = f->localOrigin;
		of->radius = f->radius;
	}
	// load tag names and per-frame tag orientations
	if(h->numTags > 0) {
		tagNames.resize(h->numTags);
		if(h->ofsTagNames > 0 && (u32)h->ofsTagNames + (u32)h->numTags * sizeof(mdcTagName_s) <= fileLen) {
			const mdcTagName_s *tn = (const mdcTagName_s *)(buf + h->ofsTagNames);
			for(u32 j = 0; j < (u32)h->numTags; j++, tn++) {
				tagNames[j] = tn->name;
			}
		}
		tagFrames.resize(h->numFrames);
		kfTagFrame_c *ktf = tagFrames.getArray();
		for(u32 i = 0; i < (u32)h->numFrames; i++, ktf++) {
			ktf->tags.resize(h->numTags);
			const mdcTag_s *t = h->getFrameTags(i);
			for(u32 j = 0; j < h->numTags; j++, t++) {
				tagOr_c &o = ktf->tags[j];
				vec3_c a(t->angles[0]*MDC_TAG_ANGLE_SCALE,t->angles[1]*MDC_TAG_ANGLE_SCALE,t->angles[2]*MDC_TAG_ANGLE_SCALE);
				o.pos = vec3_c(t->xyz[0]*MD3_XYZ_SCALE,t->xyz[1]*MD3_XYZ_SCALE,t->xyz[2]*MD3_XYZ_SCALE);
				o.axis.fromAngles(a);
				
///				o.pos = t->xyz;

			}
		}
	}
	return false; // no error
}
bool kfModelImpl_c::loadTAN(const char *fname) {
	byte *buf;
	u32 len = g_vfs->FS_ReadFile(fname,(void**)&buf);
	if(buf == 0)
		return true;
	bool res = loadTAN(buf,len,fname);
	g_vfs->FS_FreeFile(buf);
	return res;
}
static void TAN_CopyBoundedString(char *dst, u32 dstCap, const char *src, u32 srcMax) {
	u32 len = 0;
	while(len < srcMax && len + 1 < dstCap && src[len] != 0) {
		dst[len] = src[len];
		len++;
	}
	dst[len] = 0;
}

bool kfModelImpl_c::loadTAN(const byte *buf, const u32 fileLen, const char *fname) {
	if(buf == 0 || fileLen < sizeof(tanHeader_s)) {
		g_core->RedWarning("kfModel_c::loadTAN: %s is too small (%u bytes)\n", fname, fileLen);
		return true;
	}
	const tanHeader_s *h = (const tanHeader_s *)buf;
	if(h->ident != TAN_IDENT) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has bad ident %i, should be \"TAN \"\n", fname, h->ident);
		return true;
	}
	if(h->version != TAN_VERSION) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has bad version %i, should be %i\n", fname, h->version, TAN_VERSION);
		return true;
	}
	if(h->ofsEnd < (int)sizeof(tanHeader_s) || (u32)h->ofsEnd > fileLen) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has invalid ofsEnd %i (fileLen %u)\n", fname, h->ofsEnd, fileLen);
		return true;
	}
	const u32 endBytes = (u32)h->ofsEnd;
	if(h->numFrames < 1 || h->numFrames > 65536) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has invalid numFrames %i\n", fname, h->numFrames);
		return true;
	}
	if(h->numSurfaces < 0 || h->numSurfaces > 128) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has invalid numSurfaces %i\n", fname, h->numSurfaces);
		return true;
	}
	if(h->numTags < 0 || h->numTags > TAN_MAX_TAGS) {
		g_core->RedWarning("kfModel_c::loadTAN: %s has invalid numTags %i (max %i)\n", fname, h->numTags, TAN_MAX_TAGS);
		return true;
	}
	if(h->ofsFrames < (int)sizeof(tanHeader_s) ||
		(u32)h->ofsFrames > endBytes ||
		(u32)h->numFrames > (endBytes - (u32)h->ofsFrames) / (u32)sizeof(tanFrame_s)) {
		g_core->RedWarning("kfModel_c::loadTAN: %s frames table out of bounds\n", fname);
		return true;
	}

	this->fname = fname;
	frames.resize(h->numFrames);
	kfFrame_c *of = frames.getArray();
	for(int i = 0; i < h->numFrames; i++, of++) {
		const tanFrame_s *f = h->pFrame((u32)i);
		of->name = va("tan_frame_%i", i);
		of->bounds.fromTwoPoints(f->bounds[0], f->bounds[1]);
		of->localOrigin = f->offset;
		of->scale = f->scale;
		of->radius = f->radius;
	}

	if(_finite(h->totaltime) && h->totaltime > 1e-5f) {
		this->frameTime = h->totaltime / (float)h->numFrames;
	} else {
		const tanFrame_s *f0 = h->pFrame(0);
		if(_finite(f0->frametime) && f0->frametime > 1e-5f) {
			this->frameTime = f0->frametime;
		} else {
			this->frameTime = 0.05f;
		}
	}

	if(h->numSurfaces > 0 && (h->ofsSurfaces < (int)sizeof(tanHeader_s) || (u32)h->ofsSurfaces >= endBytes)) {
		g_core->RedWarning("kfModel_c::loadTAN: %s ofsSurfaces %i out of bounds\n", fname, h->ofsSurfaces);
		frames.clear();
		return true;
	}

	surfs.resize(h->numSurfaces);
	u32 surfOfs = (u32)h->ofsSurfaces;
	for(int i = 0; i < h->numSurfaces; i++) {
		if(surfOfs > endBytes || endBytes - surfOfs < sizeof(tanSurface_s)) {
			g_core->RedWarning("kfModel_c::loadTAN: %s surface %i header out of bounds\n", fname, i);
			surfs.clear();
			frames.clear();
			return true;
		}
		const tanSurface_s *is = (const tanSurface_s *)(buf + surfOfs);
		if(is->ofsEnd < (int)sizeof(tanSurface_s) || (u32)is->ofsEnd > endBytes - surfOfs) {
			g_core->RedWarning("kfModel_c::loadTAN: %s surface %i ofsEnd %i out of bounds\n", fname, i, is->ofsEnd);
			surfs.clear();
			frames.clear();
			return true;
		}
		const u32 surfSize = (u32)is->ofsEnd;
		if(is->numFrames != h->numFrames) {
			g_core->RedWarning("kfModel_c::loadTAN: %s surface %i numFrames %i != header numFrames %i\n",
				fname, i, is->numFrames, h->numFrames);
			surfs.clear();
			frames.clear();
			return true;
		}
		if(is->numVerts < 0 || is->numVerts > 65535 || is->numTriangles < 0 || is->numTriangles > 131072) {
			g_core->RedWarning("kfModel_c::loadTAN: %s surface %i invalid counts (%i verts, %i tris)\n",
				fname, i, is->numVerts, is->numTriangles);
			surfs.clear();
			frames.clear();
			return true;
		}
		u32 numIndices = (u32)(is->numTriangles * 3);
		if(numIndices > 0) {
			if(is->ofsTriangles < (int)sizeof(tanSurface_s) ||
				(u32)is->ofsTriangles > surfSize ||
				numIndices > (surfSize - (u32)is->ofsTriangles) / (u32)sizeof(u32)) {
				g_core->RedWarning("kfModel_c::loadTAN: %s surface %i triangles out of bounds\n", fname, i);
				surfs.clear();
				frames.clear();
				return true;
			}
		}
		if(is->numVerts > 0) {
			if(is->ofsSt < (int)sizeof(tanSurface_s) ||
				(u32)is->ofsSt > surfSize ||
				(u32)is->numVerts > (surfSize - (u32)is->ofsSt) / (u32)sizeof(tanSt_s)) {
				g_core->RedWarning("kfModel_c::loadTAN: %s surface %i texcoords out of bounds\n", fname, i);
				surfs.clear();
				frames.clear();
				return true;
			}
			u32 totalXyzNormals = (u32)is->numVerts * (u32)h->numFrames;
			if(is->ofsXyzNormals < (int)sizeof(tanSurface_s) ||
				(u32)is->ofsXyzNormals > surfSize ||
				totalXyzNormals > (surfSize - (u32)is->ofsXyzNormals) / (u32)sizeof(tanXyzNormal_s)) {
				g_core->RedWarning("kfModel_c::loadTAN: %s surface %i xyzNormals out of bounds\n", fname, i);
				surfs.clear();
				frames.clear();
				return true;
			}
		}

		kfSurf_c &sf = surfs[i];
		char surfName[65];
		TAN_CopyBoundedString(surfName, sizeof(surfName), is->name, 64);
		sf.name = surfName;
		sf.matName = surfName;

		u16 *indices = sf.indices.initU16(numIndices);
		const u32 *firstIndex = is->getFirstIndex();
		for(u32 j = 0; j < numIndices; j++) {
			if(firstIndex[j] >= (u32)is->numVerts) {
				g_core->RedWarning("kfModel_c::loadTAN: %s surface %i index %u >= numVerts %i\n",
					fname, i, firstIndex[j], is->numVerts);
				surfs.clear();
				frames.clear();
				return true;
			}
			indices[j] = (u16)firstIndex[j];
		}

		sf.texCoords.resize(is->numVerts);
		vec2_c *tc = sf.texCoords.getArray();
		for(int j = 0; j < is->numVerts; j++, tc++) {
			const tanSt_s *st = is->getSt((u32)j);
			tc->x = st->st[0];
			tc->y = st->st[1];
		}

		sf.xyzFrames.resize(h->numFrames);
		kfSurfFrame_c *f = sf.xyzFrames.getArray();
		const tanXyzNormal_s *xyzNormal = is->getXYZNormal(0);
		for(int j = 0; j < h->numFrames; j++, f++) {
			f->verts.resize(is->numVerts);
			const kfFrame_c &kf = frames[j];
			kfVert_c *v = f->verts.getArray();
			for(int k = 0; k < is->numVerts; k++, v++, xyzNormal++) {
				vec3_c rawPos = xyzNormal->getRawPos();
				v->xyz.set(
					rawPos.x * kf.scale.x + kf.localOrigin.x,
					rawPos.y * kf.scale.y + kf.localOrigin.y,
					rawPos.z * kf.scale.z + kf.localOrigin.z);
				v->normal = xyzNormal->getNormal();
			}
		}

		surfOfs += surfSize;
	}

	// Load per-tag name + per-frame tanTagData_s orientation blocks
	tagNames.resize(h->numTags);
	tagFrames.resize(h->numFrames);
	for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
		tagFrames[fIdx].tags.resize(h->numTags);
	}
	u32 tagBlockBytes = (u32)sizeof(tanTag_s) + (u32)h->numFrames * (u32)sizeof(tanTagData_s);
	for(int tIdx = 0; tIdx < h->numTags; tIdx++) {
		int tagOfs = h->ofsTags[tIdx];
		if(tagOfs < (int)sizeof(tanHeader_s) ||
			(u32)tagOfs > endBytes ||
			tagBlockBytes > endBytes - (u32)tagOfs) {
			g_core->RedWarning("kfModel_c::loadTAN: %s tag %i offset %i out of bounds\n", fname, tIdx, tagOfs);
			surfs.clear();
			frames.clear();
			tagNames.clear();
			tagFrames.clear();
			return true;
		}
		const tanTag_s *tg = h->pTag((u32)tIdx);
		char tagName[65];
		TAN_CopyBoundedString(tagName, sizeof(tagName), tg->name, 64);
		tagNames[tIdx] = tagName;
		for(int fIdx = 0; fIdx < h->numFrames; fIdx++) {
			const tanTagData_s *td = h->pTagData((u32)tIdx, (u32)fIdx);
			tagOr_c &outTag = tagFrames[fIdx].tags[tIdx];
			outTag.pos = td->origin;
			outTag.axis = td->axis;
		}
	}
	return false; // no error
}
kfModelImpl_c *KF_LoadKeyFramedModel(const char *fname) {
	if(g_vfs->FS_FileExists(fname)==false) {
		g_core->RedWarning("KF_LoadKeyFramedModel: file %s does not exist\n",fname);
		return 0;
	}
	kfModelImpl_c *ret = new kfModelImpl_c;
	if(ret->load(fname)) {
		delete ret;
		return 0;
	}
	return ret;
}
kfModelAPI_i *KF_LoadKeyFramedModelAPI(const char *fname) {
	return KF_LoadKeyFramedModel(fname);
}

//bool KF_HasKeyFramedModelExt(const char *fname) {
//	const char *ext = G_strgetExt(fname);
//	if(ext == 0)
//		return false;
//	if(!stricmp(ext,"md3")) {
//		return true;
//	}
//	if(!stricmp(ext,"md2")) {
//		return true;
//	}
//	return false;
//}

// copies first frame of already loaded keyframed model to static model creator
static bool MOD_KeyFramedModelToStatic(kfModelImpl_c &kf, staticModelCreatorAPI_i *out);
bool MOD_LoadStaticTAN(const char *fname, staticModelCreatorAPI_i *out) {
	if(out == 0) {
		return true;
	}
	kfModelImpl_c kf;
	if(kf.loadTAN(fname)) {
		return true;
	}
	return MOD_KeyFramedModelToStatic(kf,out);
}
// RTCW .mdc (compressed md3) as static model (first frame), used for collision of item models
bool MOD_LoadStaticMDC(const char *fname, staticModelCreatorAPI_i *out) {
	if(out == 0) {
		return true;
	}
	kfModelImpl_c kf;
	if(kf.loadMDC(fname)) {
		return true;
	}
	return MOD_KeyFramedModelToStatic(kf,out);
}
static bool MOD_KeyFramedModelToStatic(kfModelImpl_c &kf, staticModelCreatorAPI_i *out) {
	if(kf.frames.size() == 0) {
		return true;
	}
	if(out->hasPerSurfaceFunctionsImplemented()) {
		out->setNumSurfs(kf.surfs.size());
		for(u32 i = 0; i < kf.surfs.size(); i++) {
			const kfSurf_c &sf = kf.surfs[i];
			const kfSurfFrame_c &f0 = sf.xyzFrames[0];
			out->resizeSurfaceVerts(i, sf.texCoords.size());
			for(u32 j = 0; j < sf.texCoords.size(); j++) {
				out->setSurfaceVert(i, j, f0.verts[j].xyz, sf.texCoords[j]);
			}
			const u16 *idx16 = sf.indices.getU16Ptr();
			arraySTD_c<u32> idx32;
			idx32.resize(sf.indices.getNumIndices());
			for(u32 k = 0; k < idx32.size(); k++) {
				idx32[k] = idx16[k];
			}
			out->setSurfaceIndicesU32(i, idx32.size(), idx32.getArray());
			out->setSurfaceMaterial(i, sf.matName);
		}
	} else {
		colMeshBuilderAPI_i *cmOut = dynamic_cast<colMeshBuilderAPI_i*>(out);
		arraySTD_c<vec3_c> vertsXYZ;
		for(u32 i = 0; i < kf.surfs.size(); i++) {
			const kfSurf_c &sf = kf.surfs[i];
			const kfSurfFrame_c &f0 = sf.xyzFrames[0];
			const u16 *idx16 = sf.indices.getU16Ptr();
			if(cmOut && idx16 && f0.verts.size() > 0) {
				vertsXYZ.resize(f0.verts.size());
				for(u32 v = 0; v < f0.verts.size(); v++) {
					vertsXYZ[v] = f0.verts[v].xyz;
				}
				cmOut->addMesh(&vertsXYZ[0].x, sizeof(vec3_c), vertsXYZ.size(), idx16, false, sf.indices.getNumIndices());
			} else {
				u32 numTris = sf.indices.getNumIndices() / 3;
				for(u32 t = 0; t < numTris; t++) {
					u16 i0 = idx16[t * 3 + 0];
					u16 i1 = idx16[t * 3 + 1];
					u16 i2 = idx16[t * 3 + 2];
					simpleVert_s v0, v1, v2;
					v0.xyz = f0.verts[i0].xyz;
					v0.tc = sf.texCoords[i0];
					v1.xyz = f0.verts[i1].xyz;
					v1.tc = sf.texCoords[i1];
					v2.xyz = f0.verts[i2].xyz;
					v2.tc = sf.texCoords[i2];
					out->addTriangle(sf.matName, v0, v1, v2);
				}
			}
		}
	}
	out->recalcBoundingBoxes();
	return false;
}

static bool TAN_RunSyntheticV2SelfTest() {
	const u32 numFrames = 2;
	const u32 numVerts = 3;
	const u32 numTris = 1;
	const u32 numTags = 1;

	u32 ofsFrames = (u32)sizeof(tanHeader_s);
	u32 ofsSurfaces = ofsFrames + numFrames * (u32)sizeof(tanFrame_s);
	u32 surfOfsTris = (u32)sizeof(tanSurface_s);
	u32 surfOfsSt = surfOfsTris + numTris * 3 * (u32)sizeof(u32);
	u32 surfOfsXyz = surfOfsSt + numVerts * (u32)sizeof(tanSt_s);
	u32 surfSize = surfOfsXyz + numFrames * numVerts * (u32)sizeof(tanXyzNormal_s);
	u32 ofsTag0 = ofsSurfaces + surfSize;
	u32 totalBytes = ofsTag0 + (u32)sizeof(tanTag_s) + numFrames * (u32)sizeof(tanTagData_s);

	arraySTD_c<byte> buf;
	buf.resize(totalBytes);
	memset(buf.getArray(), 0, totalBytes);

	tanHeader_s *h = (tanHeader_s *)buf.getArray();
	h->ident = TAN_IDENT;
	h->version = TAN_VERSION;
	strcpy(h->name, "models/fakk/synthetic_sword.tan");
	h->numFrames = (int)numFrames;
	h->numTags = (int)numTags;
	h->numSurfaces = 1;
	h->totaltime = 0.2f;
	h->ofsFrames = (int)ofsFrames;
	h->ofsSurfaces = (int)ofsSurfaces;
	h->ofsTags[0] = (int)ofsTag0;
	h->ofsEnd = (int)totalBytes;

	tanFrame_s *frames = (tanFrame_s *)(buf.getArray() + ofsFrames);
	frames[0].bounds[0][0] = 0.f; frames[0].bounds[0][1] = 10.f; frames[0].bounds[0][2] = 15.f;
	frames[0].bounds[1][0] = 10.f; frames[0].bounds[1][1] = 30.f; frames[0].bounds[1][2] = 15.f;
	frames[0].scale[0] = 0.25f; frames[0].scale[1] = 0.5f; frames[0].scale[2] = 1.0f;
	frames[0].offset[0] = -10.f; frames[0].offset[1] = -20.f; frames[0].offset[2] = 5.f;
	frames[0].radius = 25.f;
	frames[0].frametime = 0.1f;

	frames[1] = frames[0];
	frames[1].offset[0] = -6.f; frames[1].offset[1] = -18.f; frames[1].offset[2] = 9.f;

	tanSurface_s *sf = (tanSurface_s *)(buf.getArray() + ofsSurfaces);
	sf->ident = TAN_IDENT;
	strcpy(sf->name, "models/fakk/sword_blade");
	sf->numFrames = (int)numFrames;
	sf->numVerts = (int)numVerts;
	sf->numTriangles = (int)numTris;
	sf->ofsTriangles = (int)surfOfsTris;
	sf->ofsSt = (int)surfOfsSt;
	sf->ofsXyzNormals = (int)surfOfsXyz;
	sf->ofsEnd = (int)surfSize;

	u32 *tris = (u32 *)((byte *)sf + surfOfsTris);
	tris[0] = 0; tris[1] = 1; tris[2] = 2;

	tanSt_s *sts = (tanSt_s *)((byte *)sf + surfOfsSt);
	sts[0].st[0] = 0.f; sts[0].st[1] = 0.f;
	sts[1].st[0] = 1.f; sts[1].st[1] = 0.f;
	sts[2].st[0] = 0.f; sts[2].st[1] = 1.f;

	tanXyzNormal_s *verts = (tanXyzNormal_s *)((byte *)sf + surfOfsXyz);
	const unsigned short rawCoords[3][3] = {
		{ 40, 60, 10 },
		{ 80, 60, 10 },
		{ 40, 100, 10 }
	};
	for(u32 f = 0; f < numFrames; f++) {
		for(u32 v = 0; v < numVerts; v++) {
			tanXyzNormal_s &dst = verts[f * numVerts + v];
			dst.xyz[0] = rawCoords[v][0];
			dst.xyz[1] = rawCoords[v][1];
			dst.xyz[2] = rawCoords[v][2];
			dst.normal = 0; // lng=0, lat=0 -> (0, 0, +1)
		}
	}

	tanTag_s *tag0 = (tanTag_s *)(buf.getArray() + ofsTag0);
	strcpy(tag0->name, "tag_weapon");
	tanTagData_s *tagData = (tanTagData_s *)(buf.getArray() + ofsTag0 + sizeof(tanTag_s));
	tagData[0].origin[0] = 1.f; tagData[0].origin[1] = 2.f; tagData[0].origin[2] = 3.f;
	tagData[0].axis[0][0] = 1.f; tagData[0].axis[1][1] = 1.f; tagData[0].axis[2][2] = 1.f;
	tagData[1].origin[0] = 7.f; tagData[1].origin[1] = 8.f; tagData[1].origin[2] = 9.f;
	tagData[1].axis[0][1] = 1.f; tagData[1].axis[1][0] = -1.f; tagData[1].axis[2][2] = 1.f;

	kfModelImpl_c model;
	if(model.loadTAN(buf.getArray(), buf.size(), "synthetic_sword.tan")) {
		return true;
	}
	if(model.getNumFrames() != 2 || model.getNumSurfaces() != 1 || model.getNumTags() != 1) {
		return true;
	}
	if(fabsf(model.getFrameTime() - 0.1f) > 1e-5f) {
		return true;
	}
	if(_stricmp(model.getSurfAPI(0)->getMatName(), "models/fakk/sword_blade") != 0) {
		return true;
	}
	const kfVert_c &v0f0 = model.surfs[0].xyzFrames[0].verts[0];
	const kfVert_c &v0f1 = model.surfs[0].xyzFrames[1].verts[0];
	if(v0f0.xyz.dist(vec3_c(0.f, 10.f, 15.f)) > 1e-3f ||
		v0f0.normal.dist(vec3_c(0.f, 0.f, 1.f)) > 1e-3f ||
		v0f1.xyz.dist(vec3_c(4.f, 12.f, 19.f)) > 1e-3f) {
		return true;
	}
	if(model.getTagIndexForName("tag_weapon") != 0) {
		return true;
	}
	const tagOr_c *t0 = model.getTagOrientation("tag_weapon", 0);
	const tagOr_c *t1 = model.getTagOrientation("tag_weapon", 1);
	if(t0 == 0 || t1 == 0 ||
		t0->pos.dist(vec3_c(1.f, 2.f, 3.f)) > 1e-4f ||
		t1->pos.dist(vec3_c(7.f, 8.f, 9.f)) > 1e-4f) {
		return true;
	}

	// Verify negative version check rejects bad version cleanly
	h->version = 1;
	kfModelImpl_c badVerModel;
	if(!badVerModel.loadTAN(buf.getArray(), buf.size(), "bad_version.tan")) {
		return true;
	}
	return false;
}

static void TAN_TestModels_f() {
	const char *filter = (g_core->Argc() >= 2) ? g_core->Argv(1) : 0;
	bool selfErr = TAN_RunSyntheticV2SelfTest();
	if(selfErr) {
		g_core->RedWarning("tanTest: synthetic TAN v2 self-test FAILED\n");
	} else {
		g_core->Print("tanTest: synthetic TAN v2 self-test PASS (scale+offset xyz, lat/lng normals, matName, per-frame tags)\n");
	}

	int numFiles = 0;
	char **names = g_vfs->FS_ListFiles("models", ".tan", &numFiles);
	u32 okCount = 0;
	u32 failCount = 0;
	for(int i = 0; i < numFiles; i++) {
		str fullPath = "models/";
		fullPath.append(names[i]);
		if(filter && filter[0] && strstr(fullPath.c_str(), filter) == 0) {
			continue;
		}
		kfModelImpl_c kf;
		if(kf.loadTAN(fullPath.c_str())) {
			g_core->RedWarning("tanTest: FAILED %s\n", fullPath.c_str());
			failCount++;
		} else {
			okCount++;
		}
	}
	if(names) {
		g_vfs->FS_FreeFileList(names);
	}
	g_core->Print("tanTest: selfTest=%s, VFS .tan files loaded=%u, failed=%u (total found=%i)\n",
		selfErr ? "FAIL" : "PASS", okCount, failCount, numFiles);
}

static aCmd_c tan_testModelsCmd("tanTest", TAN_TestModels_f);
