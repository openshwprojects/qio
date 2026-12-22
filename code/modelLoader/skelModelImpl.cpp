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
#include "skelModelImpl.h"
#include "skelAnimImpl.h"
#include <shared/autoCmd.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <shared/parser.h>
#include <shared/hashTableTemplate.h>
#include <shared/stringHashTable.h>
#include <shared/extraSurfEdgesData.h>
#include <fileFormats/actorX_file_format.h>
#include <fileFormats/mdm_file_format.h>
#include <fileFormats/mds_file_format.h>
#include <fileFormats/md5r_file_format.h>
#include <fileFormats/skab_file_format.h>
#include <fileFormats/skd_file_format.h>
#include <math/quat.h>
#include <shared/fileStreamHelper.h> // boneOrArray_c

static stringRegister_c sk_boneNames;

u32 SK_RegisterString(const char *s) {
	return sk_boneNames.registerString(s);
}
const char *SK_GetString(u32 idx) {
	return sk_boneNames.getString(idx);
}

skelSurfIMPL_c::skelSurfIMPL_c() {
	edgesData = 0;
}
skelSurfIMPL_c::~skelSurfIMPL_c() {
	if(edgesData) {
		delete edgesData;
	}
}
bool skelSurfIMPL_c::compareWeights(u32 wi0, u32 wi1) const {
	const skelWeight_s &w0 = weights[wi0];
	const skelWeight_s &w1 = weights[wi1];
	//if(abs(w0.weight-w1.weight) > 0.0001f)
	if(w0.weight != w1.weight)
		return false;
	if(w0.boneIndex != w1.boneIndex)
		return false;
	if(w0.ofs.compare(w1.ofs)==false)
		return false;
	return true;
}
bool skelSurfIMPL_c::compareVertexWeights(u32 i0, u32 i1) const {
	const skelVert_s &v0 = verts[i0];
	const skelVert_s &v1 = verts[i1];
	if(v0.numWeights != v1.numWeights)
		return false;
	for(u32 i = 0; i < v1.numWeights; i++) {
		if(compareWeights(v0.firstWeight + i, v1.firstWeight + i) == false) {
			return false;
		}
	}
	return true;
}
void skelSurfIMPL_c::calcEqualPointsMapping(arraySTD_c<u16> &mapping) {
	const u32 numVerts = verts.size();
	mapping.resize(numVerts);
	if(numVerts == 0) {
		return;
	}
	u32 hashSize = 64;
	while(hashSize < numVerts * 2) {
		hashSize <<= 1;
	}
	const u32 hashMask = hashSize - 1;
	arraySTD_c<int> hashHeads;
	hashHeads.resize(hashSize);
	hashHeads.setMemory(0xff); // -1
	arraySTD_c<int> hashNext;
	hashNext.resize(numVerts);

	const skelVert_s *vArr = verts.getArray();
	const skelWeight_s *wArr = weights.getArray();
	for(u32 i = 0; i < numVerts; i++) {
		const skelVert_s &v = vArr[i];
		u32 h = (u32)v.numWeights * 2654435761u;
		if(v.numWeights > 0) {
			const skelWeight_s &w0 = wArr[v.firstWeight];
			const u32 *ofsBits = (const u32 *)&w0.ofs.x;
			const u32 wBits = *(const u32 *)&w0.weight;
			h ^= ((u32)(u16)w0.boneIndex * 2246822519u) ^
				(ofsBits[0] * 73856093u) ^ (ofsBits[1] * 19349663u) ^ (ofsBits[2] * 83492791u) ^ wBits;
		}
		h &= hashMask;

		int matched = -1;
		for(int cur = hashHeads[h]; cur >= 0; cur = hashNext[cur]) {
			if(compareVertexWeights((u32)cur, i)) {
				if(matched < 0 || cur < matched) {
					matched = cur;
				}
			}
		}
		if(matched >= 0) {
			mapping[i] = (u16)matched;
			hashNext[i] = -1;
		} else {
			mapping[i] = (u16)i;
			hashNext[i] = hashHeads[h];
			hashHeads[h] = (int)i;
		}
	}
}
u32 skelSurfIMPL_c::addVertex(const class texturedVertex_c &a) {
	skelVert_s &v = verts.pushBack();
	v.firstWeight = weights.size();
	v.numWeights = 1;
	skelWeight_s &w = weights.pushBack();
	w.boneIndex = 0;
	w.ofs = a.xyz;
	w.weight = 1.f;
	v.tc = a.st;
	return verts.size()-1;
}
void skelSurfIMPL_c::addTriangle(const class texturedVertex_c &a, const class texturedVertex_c &b, const class texturedVertex_c &c) {
	indices.push_back(addVertex(a));
	indices.push_back(addVertex(b));
	indices.push_back(addVertex(c));
}
void skelSurfIMPL_c::calcEdges() {
	arraySTD_c<u16> mapping;
	calcEqualPointsMapping(mapping);
	u32 triNum = 0;
	if(edgesData) {
		delete edgesData;
	}
	edgesData = new extraSurfEdgesData_s;
	edgesData->reserveEdges(indices.size());
	for(u32 i = 0; i < indices.size(); i+=3, triNum++) {
		u32 i0 = indices[i+0];
		u32 i1 = indices[i+1];
		u32 i2 = indices[i+2];
		i0 = mapping[i0];
		i1 = mapping[i1];
		i2 = mapping[i2];
		edgesData->addEdge(triNum,i0,i1);
		edgesData->addEdge(triNum,i1,i2);
		edgesData->addEdge(triNum,i2,i0);
	}
	g_core->Print("skelSurfIMPL_c::calcEdges: %i edges (%i unmatched) from %i triangles\n",edgesData->edges.size(),
		(edgesData->edges.size()-edgesData->c_matchedEdges),indices.size()/3);
}

skelModelIMPL_c::skelModelIMPL_c() {
	curScale.set(1.f,1.f,1.f);
}
skelModelIMPL_c::~skelModelIMPL_c() {
	bones.clear();
	baseFrameABS.clear();
	surfs.clear();
	g_core->Print("Freeing skelModel %s\n",this->name.c_str());
}
void skelModelIMPL_c::addChildrenOf(arraySTD_c<u32> &list, const char *baseBoneName) const {
	int baseBoneIndex = getLocalBoneIndexForBoneName(baseBoneName);
	if(baseBoneIndex == -1)
		return;
	for(u32 i = 0; i < bones.size(); i++) {
		int p = i;
		while(p != -1) {
			if(p == baseBoneIndex) {
				list.add_unique(i);
				break;
			}
			p = bones[p].parentIndex;
		}
	}
}
void skelModelIMPL_c::addTorsoBoneIndices(arraySTD_c<u32> &out) const {
	for(u32 i = 0; i < bones.size(); i++) {
		if(bones[i].flags==0) {
			out.add_unique(i);
		}
	}
}
void skelModelIMPL_c::appendSkelModel(const skelModelAPI_i *s) {
	const skelModelIMPL_c *os = dynamic_cast<const skelModelIMPL_c*>(s);
	arraySTD_c<u32> mapping;
	mapping.resize(os->bones.size());
	for(u32 i = 0; i < os->bones.size(); i++) {
		const boneDef_s &bd = os->bones[i];
		int existing = bones.getLocalBoneIndexForBoneName(bd.nameIndex);
		if(existing != -1) {
			mapping[i] = existing;
			if(bones[existing].parentIndex == -1) {
				if(bd.parentIndex != -1) {
					u16 parentName = os->bones[bd.parentIndex].nameIndex;
					bones[existing].parentIndex = bones.getLocalBoneIndexForBoneName(parentName);
				}
			}
		} else {
			mapping[i] = bones.size();
			boneDef_s newBone;
			newBone.flags = bd.flags;
			newBone.nameIndex = bd.nameIndex;
			if(bd.parentIndex == -1) {
				newBone.parentIndex = -1;
			} else {
				u16 parentName = os->bones[bd.parentIndex].nameIndex;
				newBone.parentIndex = bones.getLocalBoneIndexForBoneName(parentName);
			}
			bones.push_back(bd);
		}
	}
	for(u32 i = 0; i < os->surfs.size(); i++) {
		skelSurfIMPL_c &ns = surfs.pushBack();
		ns = os->surfs[i];
		for(u32 j = 0; j < ns.weights.size(); j++) {
			skelWeight_s &w = ns.weights[j];
			w.boneIndex = mapping[w.boneIndex];
		}
	}
	// TODO: merge baseframe

}
void skelModelIMPL_c::printBoneNames() const {
	for(u32 i = 0; i < bones.size(); i++) {
		g_core->Print("%i/%i: %s (%i)\n",i,bones.size(),SK_GetString(bones[i].nameIndex),bones[i].nameIndex);
	}
}
void skelModelIMPL_c::scaleXYZ(float scale) {
	baseFrameABS.scale(scale);
	skelSurfIMPL_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		sf->scaleXYZ(scale);
	}
	curScale *= scale;
}
void skelModelIMPL_c::swapYZ() {
	skelSurfIMPL_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		//sf->swapYZ();
	}
}
void skelModelIMPL_c::swapIndexes() {
	skelSurfIMPL_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		sf->swapIndexes();
	}
}
void skelModelIMPL_c::translateY(float ofs) {

}
void skelModelIMPL_c::multTexCoordsY(float f) {

}
void skelModelIMPL_c::multTexCoordsXY(float f) {

}
void skelModelIMPL_c::translateXYZ(const class vec3_c &ofs) {

}
void skelModelIMPL_c::transform(const class matrix_c &mat) {

}
void skelModelIMPL_c::getCurrentBounds(class aabb &out) {

}
void skelModelIMPL_c::setAllSurfsMaterial(const char *newMatName) {
	skelSurfIMPL_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++) {
		sf->setMaterial(newMatName);
	}
}
void skelModelIMPL_c::setSurfsMaterial(const u32 *surfIndexes, u32 numSurfIndexes, const char *newMatName) {
	for(u32 i = 0; i < numSurfIndexes; i++) {
		u32 sfNum = surfIndexes[i];
		surfs[sfNum].setMaterial(newMatName);
	}
}
void skelModelIMPL_c::recalcEdges() {
	skelSurfIMPL_c *sf = surfs.getArray();
	for(u32 i = 0; i < surfs.size(); i++, sf++) {
		sf->calcEdges();
	}
}

void CalcTriangleTN(const vec3_c &v0xyz, const vec3_c &v1xyz, const vec3_c &v2xyz,
					const vec2_c &v0tc, const vec2_c &v1tc, const vec2_c &v2tc, vec3_c &normal, vec3_c &tangent) {
	// normal part
	vec3_c edge0 = v2xyz - v0xyz;
	vec3_c edge1 = v1xyz - v0xyz;
	normal = edge0.crossProduct(edge1);

	vec2_c st0 = v2tc - v0tc;
	vec2_c st1 = v1tc - v0tc;

	float denom = (st0.getX() * st1.getY() - st1.getX() * st0.getY());
	if(fabsf(denom) < 1e-8f) {
		tangent = edge0;
		if(tangent.lenSQ() > 1e-12f) {
			tangent.normalize();
		} else {
			tangent.set(1.f, 0.f, 0.f);
		}
		return;
	}
	float coef = 1.f / denom;

	tangent.setX(coef * ((edge0.getX() * st1.getY())  + (edge1.getX() * -st0.getY())));
	tangent.setY(coef * ((edge0.getY() * st1.getY())  + (edge1.getY() * -st0.getY())));
	tangent.setZ(coef * ((edge0.getZ() * st1.getY())  + (edge1.getZ() * -st0.getY())));
}

static void SK_TrimSkinToken(const char *begin, const char *end, str &out) {
	while(begin < end && (*begin == ' ' || *begin == '\t' || *begin == '\r' || *begin == '\n')) {
		begin++;
	}
	while(end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
		end--;
	}
	if(end - begin >= 2 && *begin == '"' && end[-1] == '"') {
		begin++;
		end--;
	}
	out.setFromTo(begin, end);
}

static bool SK_ParseSkinFileText(const char *skinPath, arraySTD_c<str> &outSurfNames, arraySTD_c<str> &outMatNames) {
	byte *raw = 0;
	u32 len = g_vfs->FS_ReadFile(skinPath, (void **)&raw);
	if(raw == 0) {
		return false;
	}
	const char *cur = (const char *)raw;
	const char *eof = cur + len;
	while(cur < eof) {
		const char *lineEnd = cur;
		while(lineEnd < eof && *lineEnd != '\n') {
			lineEnd++;
		}
		const char *effEnd = lineEnd;
		for(const char *p = cur; p + 1 < lineEnd; p++) {
			if(p[0] == '/' && p[1] == '/') {
				effEnd = p;
				break;
			}
		}
		const char *comma = 0;
		for(const char *p = cur; p < effEnd; p++) {
			if(*p == ',') {
				comma = p;
				break;
			}
		}
		if(comma != 0) {
			str surfName, matName;
			SK_TrimSkinToken(cur, comma, surfName);
			SK_TrimSkinToken(comma + 1, effEnd, matName);
			if(surfName.length() > 0 &&
				_strnicmp(surfName.c_str(), "tag_", 4) != 0 &&
				_strnicmp(surfName.c_str(), "md3_", 4) != 0) {
				if(matName.length() == 0 || !_stricmp(matName.c_str(), "*off")) {
					matName = "textures/common/caulk";
				}
				outSurfNames.push_back(surfName);
				outMatNames.push_back(matName);
			}
		}
		cur = (lineEnd < eof) ? (lineEnd + 1) : eof;
	}
	g_vfs->FS_FreeFile(raw);
	return outSurfNames.size() > 0;
}

bool SK_ParseSkinSurfaceMap(const char *modelFileName, arraySTD_c<str> &outSurfNames, arraySTD_c<str> &outMatNames) {
	outSurfNames.clear();
	outMatNames.clear();
	if(modelFileName == 0 || modelFileName[0] == 0 || g_vfs == 0) {
		return false;
	}
	str stemSkin = modelFileName;
	stemSkin.stripExtension();
	stemSkin.append("_default.skin");
	if(SK_ParseSkinFileText(stemSkin.c_str(), outSurfNames, outMatNames)) {
		return true;
	}
	str dirSkin = modelFileName;
	dirSkin.toDir();
	dirSkin.append("default.skin");
	if(SK_ParseSkinFileText(dirSkin.c_str(), outSurfNames, outMatNames)) {
		return true;
	}
	return false;
}

void SK_ApplyDefaultSkinMaterials(const char *modelFileName, arraySTD_c<skelSurfIMPL_c> &surfs) {
	bool needSkin = false;
	for(u32 i = 0; i < surfs.size(); i++) {
		if(surfs[i].matName.length() == 0) {
			needSkin = true;
			break;
		}
	}
	if(!needSkin) {
		return;
	}
	arraySTD_c<str> skinSurfs, skinMats;
	SK_ParseSkinSurfaceMap(modelFileName, skinSurfs, skinMats);
	for(u32 i = 0; i < surfs.size(); i++) {
		skelSurfIMPL_c &sf = surfs[i];
		if(sf.matName.length() != 0) {
			continue;
		}
		for(u32 j = 0; j < skinSurfs.size(); j++) {
			if(!_stricmp(skinSurfs[j].c_str(), sf.surfName.c_str())) {
				sf.matName = skinMats[j];
				break;
			}
		}
		if(sf.matName.length() == 0) {
			sf.matName = sf.surfName;
		}
	}
}

void SK_PrecalcSurfaceTBN(arraySTD_c<skelSurfIMPL_c> &surfs, const boneOrArray_c &baseFrameABS, bool keepExistingLocalNormals) {
	if(baseFrameABS.size() == 0) {
		return;
	}
	boneOrArray_c inv = baseFrameABS.getInversed();
	for(u32 i = 0; i < surfs.size(); i++) {
		skelSurfIMPL_c &sf = surfs[i];
		if(sf.verts.size() == 0) {
			continue;
		}
		arraySTD_c<vec3_c> positions;
		arraySTD_c<vec3_c> accumNormals;
		positions.resize(sf.verts.size());
		accumNormals.resize(sf.verts.size());
		for(u32 j = 0; j < sf.verts.size(); j++) {
			skelVert_s &v = sf.verts[j];
			if(!keepExistingLocalNormals) {
				v.n.zero();
			}
			v.t.zero();
			positions[j].zero();
			accumNormals[j].zero();
			for(u32 k = 0; k < v.numWeights; k++) {
				const skelWeight_s &w = sf.weights[v.firstWeight + k];
				if(w.boneIndex >= 0 && (u32)w.boneIndex < baseFrameABS.size()) {
					vec3_c p;
					baseFrameABS[w.boneIndex].mat.transformPoint(w.ofs, p);
					positions[j] += p * w.weight;
				}
			}
		}
		for(u32 j = 0; j + 2 < sf.indices.size(); j += 3) {
			u32 i0 = sf.indices[j + 0];
			u32 i1 = sf.indices[j + 1];
			u32 i2 = sf.indices[j + 2];
			if(i0 >= sf.verts.size() || i1 >= sf.verts.size() || i2 >= sf.verts.size()) {
				continue;
			}
			vec3_c triN, triT;
			CalcTriangleTN(positions[i0], positions[i1], positions[i2],
				sf.verts[i0].tc, sf.verts[i1].tc, sf.verts[i2].tc, triN, triT);
			accumNormals[i0] += triN;
			accumNormals[i1] += triN;
			accumNormals[i2] += triN;
			sf.verts[i0].t += triT;
			sf.verts[i1].t += triT;
			sf.verts[i2].t += triT;
		}
		for(u32 j = 0; j < sf.verts.size(); j++) {
			skelVert_s &v = sf.verts[j];
			int firstBone = (v.numWeights > 0) ? sf.weights[v.firstWeight].boneIndex : -1;
			if(v.t.lenSQ() > 1e-12f) {
				v.t.normalize();
			} else {
				v.t.set(1.f, 0.f, 0.f);
			}
			if(firstBone >= 0 && (u32)firstBone < inv.size()) {
				inv[firstBone].mat.transformNormal(v.t);
				if(v.t.lenSQ() > 1e-12f) {
					v.t.normalize();
				}
			}
			if(!keepExistingLocalNormals || v.n.lenSQ() < 1e-6f) {
				v.n = accumNormals[j];
				if(v.n.lenSQ() > 1e-12f) {
					v.n.normalize();
				} else {
					v.n.set(0.f, 0.f, 1.f);
				}
				if(firstBone >= 0 && (u32)firstBone < inv.size()) {
					inv[firstBone].mat.transformNormal(v.n);
				}
			}
			if(v.n.lenSQ() > 1e-12f) {
				v.n.normalize();
			}
		}
	}
}
skelSurfIMPL_c *skelModelIMPL_c::registerSurface(const char *matName) {
	for(u32 i = 0; i < surfs.size(); i++) {
		if(stricmp(surfs[i].matName,matName)==0)
			return &surfs[i];
	}
	skelSurfIMPL_c ns ;
	ns.setMaterial(matName);
	surfs.push_back(ns);
	return &surfs[surfs.size()-1];
}
bool skelModelIMPL_c::writeMD5Mesh(const char *fname) {
	fileStreamHelper_c f;
	writeStreamAPI_i *w = &f;

	f.beginWriting(fname);
	w->writeText("MD5Version 10\n");
	w->writeText("commandline \"\"\n");
	w->writeText("\n");

	w->writeText("numJoints %i\n",bones.size());
	w->writeText("numMeshes %i\n",surfs.size());

	w->writeText("\n");
	w->writeText("joints {\n");
	for(u32 i = 0; i < bones.size(); i++) {
		const boneDef_s &b = bones[i];
		const char *boneName = SK_GetString(b.nameIndex);
		const char *parentName;
		if(b.parentIndex == -1)
			parentName = "";
		else
			parentName = SK_GetString(bones[b.parentIndex].nameIndex);
		vec3_c v;
		quat_c q;
		if(baseFrameABS.size()) {
			q = baseFrameABS[i].mat.getQuat();
			v = baseFrameABS[i].mat.getOrigin();
		} else {
			q.identity();
			v.clear();
		}
		if(q.getW() > 0)
			q.negate();
		w->writeText("\t\"%s\"\t%i ( %f %f %f ) ( %f %f %f )		// %s\n",
			boneName,b.parentIndex,v.x,v.y,v.z,q.x,q.y,q.z,parentName);
	}
	w->writeText("}\n");
	w->writeText("\n");
	for(u32 i = 0; i < surfs.size(); i++) {
		const skelSurfIMPL_c &sf = surfs[i];
		w->writeText("mesh {\n");
		w->writeText("\tshader \"%s\"\n",sf.matName.c_str());
		w->writeText("\n");
		w->writeText("\tnumverts %i\n",sf.verts.size());
		for(u32 j = 0; j < sf.verts.size(); j++) {
			const skelVert_s &v = sf.verts[j];
			w->writeText("\tvert %i ( %f %f ) %i %i\n",
				j,v.tc[0],v.tc[1],v.firstWeight,v.numWeights);
		}
		w->writeText("\n");
		w->writeText("\tnumtris %i\n",sf.indices.size()/3);
		for(u32 j = 0; j < sf.indices.size(); j += 3) {
			w->writeText("\ttri %i %i %i %i\n",
				j/3,sf.indices[j+0],sf.indices[j+1],sf.indices[j+2]);
		}
		w->writeText("\n");
		w->writeText("\tnumweights %i\n",sf.weights.size());
		for(u32 j = 0; j < sf.weights.size(); j ++) {
			const skelWeight_s &sw = sf.weights[j];
			w->writeText("\tweight %i %i %f ( %f %f %f )\n",
				j,sw.boneIndex,sw.weight,sw.ofs.x,sw.ofs.y,sw.ofs.z);
		}

		w->writeText("}\n");
		w->writeText("\n");
	}
	g_core->Print("Wrote %i bones %i surfs to %s\n",bones.size(),surfs.size(),fname);
	return false;
}
bool skelModelIMPL_c::loadMD5Mesh(const char *fname) {
	// md5mesh files are a raw text files, so setup the parsing
	parser_c p;
	if(p.openFile(fname) == true) {
		g_core->RedWarning("skelModelIMPL_c::loadMD5Mesh: cannot open %s\n",fname);
		return true;
	}

	if(p.atWord("MD5Version")==false) {
		g_core->RedWarning("skelModelIMPL_c::loadMD5Mesh: expected \"MD5Version\" string at the beggining of the file, found %s, in file %s\n",
			p.getToken(),fname);
		return true; // error
	}
	u32 version = p.getInteger();
	if(version != 10) {
		g_core->RedWarning("skelModelIMPL_c::loadMD5Mesh: bad MD5Version %i, expected %i, in file %s\n",version,10,fname);
		return true; // error
	}
	u32 numMeshesParsed = 0;
	while(p.atEOF() == false) {
		if(p.atWord("commandline")) {
			const char *commandLine = p.getToken();

		} else if(p.atWord("numJoints")) {
			u32 i = p.getInteger();
			this->bones.resize(i);
			this->baseFrameABS.resize(i);
		} else if(p.atWord("numMeshes")) {
			u32 i = p.getInteger();
			this->surfs.resize(i);
		} else if(p.atWord("joints")) {
			if(p.atWord("{") == false) {
				g_core->RedWarning("Expected '{' to follow \"joints\", found %s in file %s at line %i\n",p.getToken(),fname,p.getCurrentLineNumber());
				return true; // error
			}
			boneDef_s *b = this->bones.getArray();
			boneOr_s *bfb = this->baseFrameABS.getArray();
			for(u32 i = 0; i < bones.size(); i++, b++, bfb++) {
				const char *s = p.getToken();
				b->nameIndex = SK_RegisterString(s);
				b->parentIndex = p.getInteger();
				vec3_c pos;
				quat_c quat;
				p.getFloatMat_braced(pos,3);
				p.getFloatMat_braced(quat,3); // fourth component, 'W', can be automatically computed
				quat.calcW();
				bfb->mat.fromQuatAndOrigin(quat,pos);
			}
			b = this->bones.getArray();
			//for(u32 i = 0; i < bones.size(); i++, b++) {
			//	if(b->parentIndex != -1) {
			//		b->parentName = bones[b->parentIndex].nameIndex;
			//	} else {
			//		b->parentName = SKEL_INDEX_WORLDBONE;
			//	}
			//}
			if(p.atWord("}") == false) {
				g_core->RedWarning("Expected '}' after \"joints\" block, found %s in file %s at line %i\n",p.getToken(),fname,p.getCurrentLineNumber());
				return true; // error
			}
		} else if(p.atWord("mesh")) {
			if(p.atWord("{") == false) {
				g_core->RedWarning("Expected '{' to follow \"mesh\", found %s in file %s at line %i\n",p.getToken(),fname,p.getCurrentLineNumber());
				return true; // error
			}

			skelSurfIMPL_c &sf = this->surfs[numMeshesParsed];

			if(p.atWord("shader")) {
				sf.matName = p.getToken();
			} else {
				sf.matName = ("nomaterial");
			}

			//
			//		VERTICES
			//
			if(p.atWord("numVerts") == false) {
				g_core->RedWarning("Expected \"numVerts\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}

			u32 numVerts = p.getInteger();

			sf.verts.resize(numVerts);

			skelVert_s *v = sf.verts.getArray();
			for(u32 i = 0; i < numVerts; i++, v++) {
				if(p.atWord("vert") == false) {
					g_core->RedWarning("Expected \"vert\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				u32 checkIndex = p.getInteger();
				if(checkIndex != i) {
					g_core->RedWarning("Expected vertex index %i at line %i of %s, found %s\n",i,p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				if(p.getFloatMat_braced(v->tc,2)) {
					g_core->RedWarning("Failed to read 2d textcoord vector at line %i of %s\n",p.getCurrentLineNumber(),fname);
					return true; // error
				}
				v->firstWeight = p.getInteger();
				v->numWeights = p.getInteger();
			}
		

			//
			//		TRIANGLES
			//
			if(p.atWord("numtris") == false) {
				g_core->RedWarning("Expected \"numtris\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}

			u32 numTris = p.getInteger();
			u32 numIndexes = numTris * 3;
			sf.indices.resize(numIndexes);
			u32 triNum = 0;
			for(u32 i = 0; i < numIndexes; i+=3, triNum++) {
				// 	tri 0 2 1 0
				if(p.atWord("tri") == false) {
					g_core->RedWarning("Expected \"tri\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				u32 checkIndex = p.getInteger();
				if(checkIndex != triNum) {
					g_core->RedWarning("Expected triangle index %i at line %i of %s, found %s\n",triNum,p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				// read triangle indices
				sf.indices[i+0] = p.getInteger();
				sf.indices[i+1] = p.getInteger();
				sf.indices[i+2] = p.getInteger();
			}

			//
			//		WEIGHTS
			//
			if(p.atWord("numweights") == false) {
				g_core->RedWarning("Expected \"numweights\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}

			u32 numFileWeights = p.getInteger();
			sf.weights.resize(numFileWeights);
			skelWeight_s *w = sf.weights.getArray();
			for(u32 i = 0; i < numFileWeights; i++, w++) {
				// weight 0 42 0.883179605 ( 2.3967983723 0.3203794658 -2.0581412315 )
				if(p.atWord("weight") == false) {
					g_core->RedWarning("Expected \"weight\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				u32 checkIndex = p.getInteger();
				if(checkIndex != i) {
					g_core->RedWarning("Expected triangle index %i at line %i of %s, found %s\n",triNum,p.getCurrentLineNumber(),fname,p.getToken());
					return true; // error
				}
				w->boneIndex = p.getInteger();
//			w->boneName = this->bones[w->boneIndex].nameIndex;
				w->weight = p.getFloat();
				p.getFloatMat_braced(w->ofs,3);
			}
		
			numMeshesParsed++;

			if(p.atWord("}") == false) {
				g_core->RedWarning("Expected '}' after \"mesh\" block, found %s in file %s at line %i\n",p.getToken(),fname,p.getCurrentLineNumber());
				return true; // error
			}
		} else {
			g_core->RedWarning("Unknown token %s in md5mesh file %s\n",p.getToken(),fname);
		}
	}

	// precalc TBN
	for(u32 i = 0; i < surfs.size(); i++) {
		skelSurfIMPL_c &sf = surfs[i];
		arraySTD_c<vec3_c> positions;
		positions.resize(sf.verts.size());
		// calc positions
		for(u32 j = 0; j < sf.verts.size(); j++) {
			skelVert_s &v = sf.verts[j];
			v.n.zero();
			v.t.zero();
			vec3_c &xyz = positions[j];
			for(u32 k = 0; k < v.numWeights; k++) {
				const skelWeight_s &w = sf.weights[v.firstWeight+k];
				vec3_c p;
				baseFrameABS[w.boneIndex].mat.transformPoint(w.ofs,p);
				xyz += p * w.weight;
			}
		}
		// calc tbn
		for(u32 j = 0; j < sf.indices.size(); j+=3) {
			u32 i0 = sf.indices[j+0];
			u32 i1 = sf.indices[j+1];
			u32 i2 = sf.indices[j+2];
			const vec3_c &pA = positions[i0];
			const vec3_c &pB = positions[i1];
			const vec3_c &pC = positions[i2];
			skelVert_s &vA = sf.verts[i0];
			skelVert_s &vB = sf.verts[i1];
			skelVert_s &vC = sf.verts[i2];
			vec3_c n, t;
			CalcTriangleTN(pA,pB,pC,vA.tc,vB.tc,vC.tc,n,t);
			vA.n += n;
			vB.n += n;
			vC.n += n;
			vA.t += t;
			vB.t += t;
			vC.t += t;
		}
		//arraySTD_c<matrix_c> mats;
		//mats.resize(baseFrameABS.size());
		//for(u32 i = 0; i < mats.size(); i++) {
		//	matrix_c &m = mats[i];
		//	const boneOr_s &o = baseFrameABS[i];
		//	m.fromQuatAndOrigin(b
		//}
		boneOrArray_c inv = baseFrameABS.getInversed();
		// calc locals
		for(u32 j = 0; j < sf.verts.size(); j++) {
			skelVert_s &v = sf.verts[j];
			v.t.normalize();
			v.n.normalize();
			const skelWeight_s &fw = sf.weights[v.firstWeight];
			const matrix_c &im = inv[fw.boneIndex].mat;
			im.transformNormal(v.t);
			im.transformNormal(v.n);
		}
	}
	this->name = fname;

	if(0) {
		str testWrite = fname;
		testWrite.stripExtension();
		testWrite.append("_rewritten.md5mesh");
		writeMD5Mesh(testWrite);
	}
	return false; // no error
}
struct smdLink_s {
	int bone;
	float weight;
};

struct smdSurfaceWelder_s {
	arraySTD_c<int> hashHeads;
	arraySTD_c<int> hashNext;
	arraySTD_c<u32> vertHashes;

	void ensureCapacity(u32 numVerts) {
		if(hashHeads.size() == 0) {
			hashHeads.resize(4096);
			hashHeads.setMemory(0xff);
			return;
		}
		if(numVerts * 2 <= hashHeads.size()) {
			return;
		}
		u32 newSize = hashHeads.size() * 2;
		hashHeads.resize(newSize);
		hashHeads.setMemory(0xff);
		const u32 mask = newSize - 1;
		for(u32 i = 0; i < vertHashes.size(); i++) {
			u32 bucket = vertHashes[i] & mask;
			hashNext[i] = hashHeads[bucket];
			hashHeads[bucket] = (int)i;
		}
	}
};

static inline u32 SMD_HashFloatBits(u32 h, float f) {
	u32 bits = (f == 0.0f) ? 0u : *(const u32 *)&f;
	h ^= bits;
	h *= 16777619u;
	return h;
}


bool skelModelIMPL_c::loadSMD(const char *fname) {
	this->name = fname;

	// .smd files are a raw text files, so setup the parsing
	parser_c p;
	p.openFile(fname);

	if(p.atWord("version")==false) {
		g_core->Print("skelModel_c::loadSMD: expected \"version\" string at the beggining of the file, found %s, in file %s\n",
			p.getToken(),fname);
		return true; // error
	}
	u32 version = p.getInteger();
	if(version != 1) {
		g_core->Print("skelModel_c::loadSMD: bad version %i, expected %i, in file %s\n",version,1,fname);
		return true; // error
	}
	boneOrArray_c baseFrameInv;
	u32 numNodesParsed = 0;
	while(p.atEOF()==false) {
		if(p.atWord("nodes")) {
			while(p.atWord("end") == false && p.atEOF() == false) {
				u32 checkIndex = p.getInteger();
				if(checkIndex != numNodesParsed) {
					g_core->Print("Expected node index %i at line %i of %s, found %s\n",numNodesParsed,p.getCurrentLineNumber(),fname,p.getToken());
				}
				str nodeName = p.getToken();
				int parentIndex = p.getInteger();

				boneDef_s b;
				b.nameIndex = SK_RegisterString(nodeName);
				b.parentIndex = parentIndex;

				numNodesParsed++;

				this->bones.push_back(b);
			}
			g_core->Print("%i smd nodes (bones) loaded\n",this->bones.size());
		} else if(p.atWord("skeleton") && p.atEOF() == false) {
			bool stop = false;
			boneOrArray_c baseFrameRelative;
			while(stop == false) {
				if(p.atWord("time") == false) {
					g_core->Print("Expected \"time\" to follow \"skeleton\" at line %i of %s, found %s\n",p.getCurrentLineNumber(),fname,p.getToken());
					return true;
				}
				atTimeToken:
				float timeVal = p.getFloat();
				baseFrameRelative.resize(this->bones.size());
				while(1) {
					// <int|bone ID> <float|PosX PosY PosZ> <float|RotX RotY RotZ>
					u32 id = p.getInteger();
					vec3_c pos;
					p.getFloatMat(pos,3);
					vec3_c rot;
					p.getFloatMat(rot,3);
					if(timeVal == 0) {
						vec3_c angles( RAD2DEG(rot.y), RAD2DEG(rot.z), RAD2DEG(rot.x) );
					//	angles *= -1;
						baseFrameRelative[id].mat.fromAnglesAndOrigin(angles,pos);
					}
					if(p.atWord("time")) {
						goto atTimeToken; 
					} else if(p.atWord("end")) {
						stop = true;
						break;
					}
				}
			}
			baseFrameABS = baseFrameRelative;
			baseFrameABS.localBonesToAbsBones(&bones,0);
			baseFrameInv = baseFrameABS;
			baseFrameInv.inverse();
		} else if(p.atWord("triangles")) {
			arraySTD_c<smdSurfaceWelder_s> welders;
			arraySTD_c<smdLink_s> links;
			arraySTD_c<skelWeight_s> candWeights;
			links.reserve(16);
			candWeights.reserve(16);
			str lastMatName;
			int curSurfIdx = -1;
			u32 numIgnoredLowWeights = 0;
			const u32 numInvBones = baseFrameInv.size();

			while(p.atWord("end") == false && p.atEOF() == false) {
				const char *matTok = p.getToken();
				if(curSurfIdx < 0 || _stricmp(lastMatName.c_str(), matTok) != 0) {
					lastMatName = matTok;
					skelSurfIMPL_c *regSf = this->registerSurface(lastMatName.c_str());
					curSurfIdx = (int)(regSf - this->surfs.getArray());
					if((u32)curSurfIdx >= welders.size()) {
						welders.resize(this->surfs.size());
					}
					if(this->surfs[curSurfIdx].verts.size() + 3 > 65535 || this->surfs[curSurfIdx].weights.size() + 48 > 65535) {
						skelSurfIMPL_c &cont = this->surfs.pushBack();
						cont.matName = lastMatName;
						cont.surfName = lastMatName;
						curSurfIdx = (int)this->surfs.size() - 1;
						welders.resize(this->surfs.size());
					}
				} else if(this->surfs[curSurfIdx].verts.size() + 3 > 65535 || this->surfs[curSurfIdx].weights.size() + 48 > 65535) {
					skelSurfIMPL_c &cont = this->surfs.pushBack();
					cont.matName = lastMatName;
					cont.surfName = lastMatName;
					curSurfIdx = (int)this->surfs.size() - 1;
					welders.resize(this->surfs.size());
				}

				skelSurfIMPL_c *sf = &this->surfs[curSurfIdx];
				u16 triVertIdx[3];

				for(u32 i = 0; i < 3; i++) {
					int parentBone = p.getInteger();
					vec3_c pos;
					p.getFloatMat(pos,3);
					vec3_c norm;
					p.getFloatMat(norm,3);
					vec2_c tc;
					p.getFloatMat(tc,2);

					links.clear();
					float linksWSum = 0.f;
					if(p.isAtEOL() == false) {
						u32 parsedLinks = (u32)p.getInteger();
						for(u32 l = 0; l < parsedLinks; l++) {
							smdLink_s link;
							link.bone = p.getInteger();
							link.weight = p.getFloat();
							linksWSum += link.weight;
							links.push_back(link);
						}
					}
					if(links.size() == 0) {
						smdLink_s missing;
						missing.weight = 1.f;
						missing.bone = parentBone;
						links.push_back(missing);
					} else if(fabs(linksWSum - 1.f) > 0.05f) {
						smdLink_s missing;
						missing.weight = 1.f - linksWSum;
						missing.bone = parentBone;
						links.push_back(missing);
					}

					candWeights.clear();
					for(u32 l = 0; l < links.size(); l++) {
						if(links[l].weight < 0.0001f) {
							numIgnoredLowWeights++;
							continue;
						}
						int boneIndex = links[l].bone;
						if(boneIndex < 0 || (u32)boneIndex >= numInvBones) {
							boneIndex = 0;
						}
						vec3_c posLocal = pos;
						if(numInvBones > 0) {
							baseFrameInv[boneIndex].mat.transformPoint(posLocal);
						}
						skelWeight_s sw;
						sw.boneIndex = (short)boneIndex;
						sw.ofs = posLocal;
						sw.weight = links[l].weight;
						candWeights.push_back(sw);
					}
					if(candWeights.size() == 0) {
						int boneIndex = parentBone;
						if(boneIndex < 0 || (u32)boneIndex >= numInvBones) {
							boneIndex = 0;
						}
						vec3_c posLocal = pos;
						if(numInvBones > 0) {
							baseFrameInv[boneIndex].mat.transformPoint(posLocal);
						}
						skelWeight_s sw;
						sw.boneIndex = (short)boneIndex;
						sw.ofs = posLocal;
						sw.weight = 1.f;
						candWeights.push_back(sw);
					}

					if(sf->weights.size() + candWeights.size() > 65535 && i == 0) {
						skelSurfIMPL_c &cont = this->surfs.pushBack();
						cont.matName = lastMatName;
						cont.surfName = lastMatName;
						curSurfIdx = (int)this->surfs.size() - 1;
						welders.resize(this->surfs.size());
						sf = &this->surfs[curSurfIdx];
					}

					smdSurfaceWelder_s &curWelder = welders[curSurfIdx];
					int normBone = candWeights[0].boneIndex;
					vec3_c normLocal = norm;
					if(numInvBones > 0) {
						baseFrameInv[normBone].mat.transformNormal(norm, normLocal);
					}

					u32 h = 2166136261u;
					h = SMD_HashFloatBits(h, tc.x);
					h = SMD_HashFloatBits(h, tc.y);
					h = SMD_HashFloatBits(h, normLocal.x);
					h = SMD_HashFloatBits(h, normLocal.y);
					h = SMD_HashFloatBits(h, normLocal.z);
					h ^= candWeights.size();
					h *= 16777619u;
					for(u32 w = 0; w < candWeights.size(); w++) {
						const skelWeight_s &cw = candWeights[w];
						h ^= (u32)(u16)cw.boneIndex;
						h *= 16777619u;
						h = SMD_HashFloatBits(h, cw.weight);
						h = SMD_HashFloatBits(h, cw.ofs.x);
						h = SMD_HashFloatBits(h, cw.ofs.y);
						h = SMD_HashFloatBits(h, cw.ofs.z);
					}

					curWelder.ensureCapacity(sf->verts.size() + 1);
					const u32 bucketMask = curWelder.hashHeads.size() - 1;
					const u32 bucket = h & bucketMask;
					int matchedVert = -1;
					const skelVert_s *vArr = sf->verts.getArray();
					const skelWeight_s *wArr = sf->weights.getArray();
					const u32 numCW = candWeights.size();

					for(int cur = curWelder.hashHeads[bucket]; cur >= 0; cur = curWelder.hashNext[cur]) {
						if(curWelder.vertHashes[cur] != h)
							continue;
						const skelVert_s &ev = vArr[cur];
						if(ev.numWeights != numCW)
							continue;
						if(ev.tc.x != tc.x || ev.tc.y != tc.y)
							continue;
						if(ev.n.x != normLocal.x || ev.n.y != normLocal.y || ev.n.z != normLocal.z)
							continue;
						bool weightsEq = true;
						const skelWeight_s *ew = wArr + ev.firstWeight;
						for(u32 w = 0; w < numCW; w++) {
							const skelWeight_s &cw = candWeights[w];
							if(ew[w].boneIndex != cw.boneIndex || ew[w].weight != cw.weight ||
								ew[w].ofs.x != cw.ofs.x || ew[w].ofs.y != cw.ofs.y || ew[w].ofs.z != cw.ofs.z) {
								weightsEq = false;
								break;
							}
						}
						if(weightsEq) {
							matchedVert = cur;
							break;
						}
					}

					if(matchedVert >= 0) {
						triVertIdx[i] = (u16)matchedVert;
					} else {
						u16 newVertIdx = (u16)sf->verts.size();
						skelVert_s &ov = sf->verts.pushBack();
						ov.tc = tc;
						ov.n = normLocal;
						ov.firstWeight = (u16)sf->weights.size();
						ov.numWeights = (u16)numCW;
						for(u32 w = 0; w < numCW; w++) {
							sf->weights.push_back(candWeights[w]);
						}
						curWelder.hashNext.push_back(curWelder.hashHeads[bucket]);
						curWelder.vertHashes.push_back(h);
						curWelder.hashHeads[bucket] = (int)newVertIdx;
						triVertIdx[i] = newVertIdx;
					}
				}

				sf->indices.push_back(triVertIdx[2]);
				sf->indices.push_back(triVertIdx[1]);
				sf->indices.push_back(triVertIdx[0]);
			}
			if(numIgnoredLowWeights > 0) {
				g_core->Print("skelModel_c::loadSMD: ignored %u near-zero bone weights in %s\n", numIgnoredLowWeights, fname);
			}
		} else {
			g_core->Print("Unknown token %s in smd file %s\n",p.getToken(),fname);
		}
	}
	for(u32 i = 0; i < bones.size(); i++) {
		baseFrameABS[i].boneName = bones[i].nameIndex;
	}
	g_core->Print("SMD file %s has %i surfaces\n",fname,surfs.size());
	return false;
}

bool skelModelIMPL_c::loadMD5R(const char *fname) {
	this->name = fname;
	parser_c p;
	p.openFile(fname);

	this->name = fname;

	u32 memSize = 0;
	u32 MD5RVersion = 0;
	
	md5rArray_c<md5rVertexBuffer_c> vertexBuffers;
	md5rArray_c<md5rIndexBuffer_c> indexBuffers;
	md5rArray_c<md5rMesh_c> meshes;
	md5rSilhouetteEdgesArray_c silhouetteEdges;

	while(p.atEOF() == false) {
		if(p.atWord("MemSize")) {
			memSize = p.getInteger();
		} else if(p.atWord("MD5RVersion")) {
			MD5RVersion = p.getInteger();
		} else if(p.atWord_dontNeedWS("Joint")) {
			if(p.atWord_dontNeedWS("[")) {

			}
			const char *s = p.getToken("]");
			u32 numJoints = atoi(s);
			if(p.atWord_dontNeedWS("]")) {

			}
			g_core->RedWarning("skelModel_c::loadMD5R: %i joints\n",numJoints);
			if(p.atWord_dontNeedWS("{") == false) {
				g_core->RedWarning("skelModel_c::loadMD5R: expected '{' at the beginning of Joints block at line %i of %s, found %s\n",
					p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}
			bones.resize(numJoints);
			baseFrameABS.resize(numJoints);
			boneDef_s *b = this->bones.getArray();
			boneOr_s *bfb = this->baseFrameABS.getArray();
			for(u32 i = 0; i < numJoints; i++, b++, bfb++) {
				// "origin" -1  0 0 0  -0.5 -0.5 -0.5
				// boneName, parentIndex, ofs, quatXYZ
				const char *s = p.getToken();
				g_core->Print("MD5R joint name: %s\n",s);
				b->nameIndex = SK_RegisterString(s);
				b->parentIndex = p.getInteger();
				vec3_c pos;
				quat_c quat;
				p.getFloatMat(pos,3);
				p.getFloatMat(quat,3); // fourth component, 'W', can be automatically computed
				quat.calcW();
				bfb->mat.fromQuatAndOrigin(quat,pos);
			}
			if(p.atWord_dontNeedWS("}") == false) {
				g_core->RedWarning("skelModel_c::loadMD5R: expected '}' after the Joints block at line %i of %s, found %s\n",
					p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("VertexBuffer")) {
			if(vertexBuffers.parse(p)) {
				g_core->RedWarning("skelModel_c::loadMD5R: failed to parse VertexBufferArray. Cannot load %s\n",fname);
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("LevelOfDetail")) {
			if(p.atWord_dontNeedWS("[")) {
			}
			const char *s = p.getToken("]");
			u32 numLODs = atoi(s);
			if(p.atWord_dontNeedWS("]")) {

			}
			if(p.atWord_dontNeedWS("{") == false) {
				g_core->RedWarning("skelModel_c::loadMD5R: expected '{' at the beginning of LevelOfDetail block at line %i of %s, found %s\n",
					p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}
			for(u32 i = 0; i < numLODs; i++) {
				p.getFloat();
			}
			if(p.atWord_dontNeedWS("}") == false) {
				g_core->RedWarning("skelModel_c::loadMD5R: expected '}' after the VertexBffers block at line %i of %s, found %s\n",
					p.getCurrentLineNumber(),fname,p.getToken());
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("IndexBuffer")) {
			if(indexBuffers.parse(p)) {
				g_core->RedWarning("skelModel_c::loadMD5R: failed to parse IndexBufferArray. Cannot load %s\n",fname);
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("SilhouetteEdge")) {
			if(silhouetteEdges.parse(p)) {	
				g_core->RedWarning("skelModel_c::loadMD5R: failed to parse SilhouetteEdges. Cannot load %s\n",fname);
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("Mesh")) {
			if(meshes.parse(p)) {
				g_core->RedWarning("skelModel_c::loadMD5R: failed to parse MeshArray. Cannot load %s\n",fname);
				return true; // error
			}
		} else if(p.atWord_dontNeedWS("Bounds")) {
			break;
		}
	}

	surfs.resize(meshes.size());
	for(u32 i = 0; i < meshes.size(); i++) {
		const md5rMesh_c &in = meshes[i];
		skelSurfIMPL_c &sf = surfs[i];
		sf.setMaterial(in.getMatName());
		for(u32 j = 0; j < in.getNumPrimBatches(); j++) {
			const md5rPrimBatch_c &b = in.getPrimBatch(j);
			const md5rVertexBuffer_c &verts = vertexBuffers[in.getDrawBuffers(0)];
			const md5rIndexBuffer_c &indices = indexBuffers[in.getDrawBuffers(1)];
			for(u32 k = 0; k < b.DrawIndexedTriList[3]; k++) {
				u32 i0 = indices.getIndex(k*3+0+b.DrawIndexedTriList[2]);
				u32 i1 = indices.getIndex(k*3+1+b.DrawIndexedTriList[2]);
				u32 i2 = indices.getIndex(k*3+2+b.DrawIndexedTriList[2]);
				if(i0 >= verts.size()) {
					continue;
				}
				if(i1 >= verts.size()) {
					continue;
				}
				if(i2 >= verts.size()) {
					continue;
				}
				texturedVertex_c v0, v1,v2;
				verts.getVertex(i0,v0);
				verts.getVertex(i1,v1);
				verts.getVertex(i2,v2);
				sf.addTriangle(v0,v1,v2);
			}
		}
	}
	return false;
}
bool skelModelIMPL_c::loadSKB(const char *fname) {
	this->name = fname;

	byte *fileData;
	// load raw file data from disk
	u32 fileLen = g_vfs->FS_ReadFile(fname,(void**)&fileData);
	if(fileData == 0) {
		return true; // cannot open file
	}

	skbHeader_s *h = (skbHeader_s *) fileData;
	
	if(h->ident != SKB_IDENT) {
		g_core->RedWarning("SKB file %s header has bad ident\n",fname);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	if(h->version != SKB_VERSION && h->version != SKB_VERSION_EF2) {
		g_core->RedWarning("SKB file %s header has bad version %i - should be %i or %i\n",fname,h->version,SKB_VERSION,SKB_VERSION_EF2);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	this->name = fname;

	this->bones.resize(h->numBones);
	for(int i = 0; i < h->numBones; i++) {
		const skbBone_s *ib = h->pBone(i);
		boneDef_s *ob = &this->bones[i];
		ob->nameIndex = SK_RegisterString(ib->name);
		ob->parentIndex = ib->parent;
		ob->flags = ib->flags;
	}

	this->surfs.resize(h->numSurfaces);
	for(int i = 0; i < h->numSurfaces; i++) {
		const skbSurface_s *is = h->pSurf(i);
		skelSurfIMPL_c *os = &this->surfs[i];
		if(is->ident != SKB_IDENT) {
			g_core->RedWarning("skb file %s surface %i (%s) has bad ident.\n",fname,i,is->name);
			g_vfs->FS_FreeFile(fileData);
			return true;
		}

		//g_core->RedWarning("SF name: %s\n",is->name);
		os->surfName = is->name;

		if(is->numTriangles == 0) {
			g_core->RedWarning("skb file %s surface %i (%s) has 0 triangles.\n",fname,i,is->name);
		} else {
			os->indices.resize(is->numTriangles*3);
			const u32 *inIndices = is->pIndices();
#if 1
			for(u32 j = 0; j < os->indices.size(); j++) {
				os->indices[j] = inIndices[j];
			}
#else
			memcpy(&os->indices[0],inIndices,is->numTriangles*sizeof(u32)*3);
#endif
		}

		os->verts.resize(is->numVerts);
		u32 needWeights = 0;
		const skbVertex_s *vi = is->pVerts();
		for(int j = 0; j < is->numVerts; j++) {
			needWeights += vi->numWeights;
			vi = vi->getNextVert();
		}
		os->weights.resize(needWeights);

		u32 weightOfs = 0;
		vi = is->pVerts();
		for(int j = 0; j < is->numVerts; j++) {
			skelVert_s *vo = &os->verts[j];
			
			vo->tc = vi->texCoords;
			vo->n = vi->normal;

			vo->firstWeight = weightOfs;
			vo->numWeights = vi->numWeights;
			weightOfs += vi->numWeights;
			for(int k = 0; k < vi->numWeights; k++) {
				skelWeight_s *wo = &os->weights[vo->firstWeight+k];
				const skbWeight_s *wi = vi->pWeight(k);

				wo->ofs = wi->offset;
				wo->weight = wi->boneWeight;
				wo->boneIndex = wi->boneIndex;
			}

			vi = vi->getNextVert();
		}
	}

	// read baseframe (only for SKB 4 models - elite force)
	//if(h->version == SKB_VERSION_EF2) {
	//	const skbHeader4_s *h4 = (const skbHeader4_s*)h;
	//	const skaBone_s *b = (const skaBone_s*)(((byte*)h)+h4->ofsBaseFrame);
	//	u32 end = h4->ofsBaseFrame + sizeof(skaBone_s)*h->numBones;
	//	assert(end==h4->ofsEnd);
	//	for(u32 i = 0; i < h->numBones; i++, b++) {

	//	}
	//}
	g_vfs->FS_FreeFile(fileData);

	return false;
}
bool skelModelIMPL_c::loadSKD(const char *fname) {
	this->name = fname;

	byte *fileData;
	// load raw file data from disk
	u32 fileLen = g_vfs->FS_ReadFile(fname,(void**)&fileData);
	if(fileData == 0) {
		return true; // cannot open file
	}

	skdHeader_s *h = (skdHeader_s *) fileData;
	
	if(h->ident != SKD_IDENT) {
		g_core->RedWarning("SKD file %s header has bad ident\n",fname);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	if(h->version != SKD_VERSION && h->version != SKD_VERSION_SH) {
		g_core->RedWarning("SKD file %s header has bad version %i - should be %i or %i\n",fname,h->version,SKD_VERSION,SKD_VERSION_SH);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	this->name = fname;

	this->bones.resize(h->numBones);
	for(int i = 0; i < h->numBones; i++) {
		const skdBone_s *ib = h->pBone(i);
		boneDef_s *ob = &this->bones[i];
		ob->nameIndex = SK_RegisterString(ib->name);
		ob->parentIndex = h->boneNumForName(ib->parent);
	}

	this->surfs.resize(h->numSurfaces);
	for(int i = 0; i < h->numSurfaces; i++) {
		const skdSurface_s *is = h->pSurf(i);
		skelSurfIMPL_c *os = &this->surfs[i];
		if(is->ident != SKD_SURFACE_IDENT) {
			g_core->RedWarning("skd file %s surface %i (%s) has bad ident.\n",fname,i,is->name);
			g_vfs->FS_FreeFile(fileData);
			return true;
		}

		//g_core->RedWarning("SF name: %s\n",is->name);
		os->surfName = is->name;

		if(is->numTriangles == 0) {
			g_core->RedWarning("skd file %s surface %i (%s) has 0 triangles.\n",fname,i,is->name);
		} else {
			os->indices.resize(is->numTriangles*3);
			const u32 *inIndices = is->pIndices();
#if 1
			for(u32 j = 0; j < os->indices.size(); j++) {
				os->indices[j] = inIndices[j];
			}
#else
			memcpy(&os->indices[0],inIndices,is->numTriangles*sizeof(u32)*3);
#endif
		}

		os->verts.resize(is->numVerts);
		u32 needWeights = 0;
		const skdVertex_s *vi = is->pVerts();
		for(int j = 0; j < is->numVerts; j++) {
			needWeights += vi->numWeights;
			vi = vi->getNextVert();
		}
		os->weights.resize(needWeights);

		u32 weightOfs = 0;
		vi = is->pVerts();
		for(int j = 0; j < is->numVerts; j++) {
			skelVert_s *vo = &os->verts[j];
			
			vo->tc = vi->texCoords;
			vo->n = vi->normal;

			vo->firstWeight = weightOfs;
			vo->numWeights = vi->numWeights;
			weightOfs += vi->numWeights;
			for(int k = 0; k < vi->numWeights; k++) {
				skelWeight_s *wo = &os->weights[vo->firstWeight+k];
				const skdWeight_s *wi = vi->pWeight(k);

				wo->ofs = wi->offset;
				wo->weight = wi->boneWeight;
				wo->boneIndex = wi->boneIndex;
			}

			vi = vi->getNextVert();
		}
	}

	// read baseframe (only for SKD 4 models - elite force)
	//if(h->version == SKD_VERSION_EF2) {
	//	const skdHeader4_s *h4 = (const skdHeader4_s*)h;
	//	const skaBone_s *b = (const skaBone_s*)(((byte*)h)+h4->ofsBaseFrame);
	//	u32 end = h4->ofsBaseFrame + sizeof(skaBone_s)*h->numBones;
	//	assert(end==h4->ofsEnd);
	//	for(u32 i = 0; i < h->numBones; i++, b++) {

	//	}
	//}
	g_vfs->FS_FreeFile(fileData);

	return false;
}
bool skelModelIMPL_c::loadMDM(const char *fname) {
	this->name = fname;

	byte *fileData;
	// load raw file data from disk
	u32 fileLen = g_vfs->FS_ReadFile(fname,(void**)&fileData);
	if(fileData == 0) {
		return true; // cannot open file
	}
	const mdmHeader_t *h = (const mdmHeader_t *)fileData;
	if(h->ident != MDM_IDENT) {
		g_core->RedWarning("MDM file %s header has bad ident\n",fname);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}
	if(h->version != MDM_VERSION) {
		g_core->RedWarning("MDM file %s has bad version %i, should be %i\n",fname,h->version,MDM_VERSION);
		g_vfs->FS_FreeFile(fileData);
		return true;
	}

	this->surfs.resize(h->numSurfaces);
	skelSurfIMPL_c *s = this->surfs.getArray();
	for(u32 i = 0; i < h->numSurfaces; i++, s++) {
		const mdmSurface_t *sf = h->pSurface(i);

		s->surfName = sf->name;
		s->matName = sf->shader;

		s->indices.resize(sf->numTriangles*3);
		for(u32 j = 0; j < sf->numTriangles; j++) {
			const mdmTriangle_t *tri = sf->pTri(j);
			s->indices[j*3+0] = tri->indexes[0];
			s->indices[j*3+1] = tri->indexes[1];
			s->indices[j*3+2] = tri->indexes[2];
		}

		const mdmVertex_t *iv = sf->pFirstVert();
		s->verts.resize(sf->numVerts);
		skelVert_s *v = s->verts.getArray();
		for(u32 j = 0; j < sf->numVerts; j++, v++) {
			v->n = iv->normal;
			v->tc = iv->texCoords;
			v->numWeights = (iv->numWeights);
			v->firstWeight = s->weights.size();
			s->weights.resize(v->firstWeight + v->numWeights);
			skelWeight_s *w = &s->weights[v->firstWeight];
			for(u32 k = 0; k < iv->numWeights; k++, w++) {
				const mdmWeight_t *wi = iv->pWeight(k);
				w->boneIndex = wi->boneIndex;
				w->ofs = wi->offset;
				w->weight = wi->boneWeight;
			}
			iv = iv->pNextVert();
		}
	}

	//
	// There is NO bone data in mdm files!
	//
	//this->bones.resize(h->numBones);
	//boneData_s *b = this->bones.getArray();
	//for(u32 i = 0; i < h->numBones; i++, b++) {
	//	const mdmBoneInfo_t *bi = h->pBone(i);

	//	b->name = SK_RegisterString(bi->name);
	//	b->channelIndex[CHANNEL_POS] = SK_RegisterPOSChannelForBone(bi->name);
	//	b->channelIndex[CHANNEL_ROT] = SK_RegisterROTChannelForBone(bi->name);
	//	b->parentIndex = bi->parent;
	//}

	this->name = fname;
	g_vfs->FS_FreeFile(fileData);
	return false;
}
bool skelModelIMPL_c::loadPSK(const char *fname) {	
	this->name = fname;

	byte *fileData;
	// load raw file data from disk
	u32 fileLen = g_vfs->FS_ReadFile(fname,(void**)&fileData);
	if(fileData == 0) {
		return true; // cannot open file
	}
	
	const axChunkHeader_t *h = (const axChunkHeader_t*)fileData;
	if(h->hasIdent(PSK_IDENT_HEADER)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong ident %s, should be %s\n",fname,h->ident,PSK_IDENT_HEADER);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *s;

	s = h->getNextHeader();
	if(s->hasIdent(PSK_IDENT_POINTS)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_POINTS);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axPoint_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axPoint_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *pSection = s;
	u32 numPoints = s->numData;
	arraySTD_c<vec3_c> points;
	points.resize(numPoints);
	vec3_c *p = points.getArray();
	for(u32 i = 0; i < numPoints; i++, p++) {
		const axPoint_t *pi = s->getPoint(i);
		p->set(pi->point[0],pi->point[1],pi->point[2]);
	}
	s = s->getNextHeader();
	if(s->hasIdent(PSK_IDENT_VERTS)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_VERTS);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axVertex_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axVertex_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *vertSection = s;
	u32 numVerts = s->numData;

	for(u32 i = 0; i < numVerts; i++) {
		const axVertex_t *vi = s->getVertex(i);
		if(vi->pointIndex < 0 || vi->pointIndex >= numPoints) {
			g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has vertex with point index %i out of range <0,%i)\n",fname,vi->pointIndex,numPoints);
			g_vfs->FS_FreeFile(fileData);
			return true; // error
		}
	}
	s = s->getNextHeader();
	if(s->hasIdent(PSK_IDENT_FACES)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_FACES);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axTriangle_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axTriangle_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *triSection = s;
	u32 numTris = s->numData;
	for(u32 i = 0; i < numTris; i++) {
		const axTriangle_t *ti = s->getTri(i);
		for(u32 j = 0; j < 3; j++) {
			if(ti->indexes[j] >= numVerts) {
				g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has triangle with vertex index %i (%i) out of range <0,%i)\n",fname,ti->indexes[j],j,numVerts);
				g_vfs->FS_FreeFile(fileData);
				return true; // error
			}
		}
	}
	s = s->getNextHeader();
	if(s->hasIdent(PSK_IDENT_MATS)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_MATS);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axMaterial_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axMaterial_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *matSection = s;
	u32 numMaterials = s->numData;
	if(0) {
		for(u32 i = 0; i < numMaterials; i++) {
			const axMaterial_t *ti = s->getMat(i);
			g_core->RedWarning("Mat %i name %s\n",i,ti->name);
		}
	}
	s = s->getNextHeader();
	if(s->hasIdent(PSK_IDENT_REFS)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_REFS);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axReferenceBone_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axReferenceBone_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	u32 nj = s->numData;
	this->bones.resize(nj);
	this->baseFrameABS.resize(nj);
	boneOrArray_c baseFrameRelative;
	baseFrameRelative.resize(nj);
	for(u32 i = 0; i < nj; i++) {
		const axReferenceBone_t *bi = s->getBone(i);
		if(0) {
			g_core->RedWarning("Bone %i name %s\n",i,bi->name);
		}

		bones[i].nameIndex = SK_RegisterString(bi->name);
		bones[i].parentIndex = bi->parentIndex;
		if(i == 0)
			bones[i].parentIndex--;

		const axBone_t *or = &bi->bone;
		quat_c q;
		q = or->quat;
		if(i == 0) {
			// negate y only
			//q.setY(-q.getY());
		} else {
			// negate x,y,z
			q.conjugate();
		}
		vec3_c pos = or->position;
		baseFrameRelative[i].mat.fromQuatAndOrigin(q,pos);
		baseFrameRelative[i].boneName = bones[i].nameIndex;
	}
	baseFrameABS = baseFrameRelative;
	baseFrameABS.localBonesToAbsBones(&bones,0);
	boneOrArray_c baseFrameABSInverse = baseFrameABS.getInversed();
	
	s = s->getNextHeader();
	if(s->hasIdent(PSK_IDENT_WEIGHTS)==false) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section ident %s, should be %s\n",fname,s->ident,PSK_IDENT_WEIGHTS);
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	if(s->dataSize != sizeof(axBoneWeight_t)) {
		g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has wrong internal section dataSize %i, should be %i\n",fname,s->dataSize,sizeof(axBoneWeight_t));
		g_vfs->FS_FreeFile(fileData);
		return true; // error
	}
	const axChunkHeader_t *wSection = s;
	u32 numBoneWeights = s->numData;
	for(u32 i = 0; i < numBoneWeights; i++) {
		const axBoneWeight_t *wi = s->getWeight(i);
		if(wi->pointIndex >= numPoints) {
			g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has boneWeight with point index %i out of range <0,%i)\n",fname,wi->pointIndex,numPoints);
			g_vfs->FS_FreeFile(fileData);
			return true; // error
		}		
		if(wi->boneIndex >= nj) {
			g_core->RedWarning("skelModelIMPL_c::loadPSK: psk file %s has boneWeight with bone index %i out of range <0,%i)\n",fname,wi->boneIndex,nj);
			g_vfs->FS_FreeFile(fileData);
			return true; // error
		}		
	}
	surfs.resize(numMaterials);
	for(u32 i = 0; i < numMaterials; i++) {
		const axMaterial_t *ti = matSection->getMat(i);
		surfs[i].matName = ti->name;
		surfs[i].surfName = ti->name;
	}
	for(u32 i = 0; i < numTris; i++) {
		const axTriangle_t *ti = triSection->getTri(i);
		const axMaterial_t *mat = matSection->getMat(ti->materialIndex);
		skelSurfIMPL_c &sf = surfs[ti->materialIndex];
		const axVertex_t *v[3];

		// load vertex info
		arraySTD_c<const axBoneWeight_t*> weights[3];
		for(u32 j = 0; j < 3; j++) {
			v[j] = vertSection->getVertex(ti->indexes[j]);
			wSection->getPointWeights(v[j]->pointIndex,weights[j]);
		}
	
		vec3_c pointsABS[3];
		// convert it to our CSkelVert
		skelVert_s tri[3];
		for(u32 j = 0; j < 3; j++) {
			skelVert_s &ov = tri[j];

			ov.tc = v[j]->st;

			if(weights[0].size() == 0 && weights[0].size() == 0 && weights[0].size() == 0) {
				// this is for PSKX loading (static models psk - no weights...)
				vec3_c pXYZ = points[v[j]->pointIndex];
				ov.firstWeight = sf.weights.size();
				ov.numWeights = 1;
				skelWeight_s w;
				w.boneIndex = 0;
//			w.boneName = 0;
				w.ofs = pXYZ;
				w.weight = 1.f;
				sf.weights.push_back(w);
				pointsABS[j] = pXYZ;
			} else {
				ov.firstWeight = sf.weights.size();
				ov.numWeights = weights[j].size();
				sf.weights.resize(ov.firstWeight+weights[j].size());
				for(u32 k = 0; k < weights[j].size(); k++)
				{
					skelWeight_s &w = sf.weights[ov.firstWeight+k];
					const axBoneWeight_t *wi = weights[j][k];
					w.boneIndex = wi->boneIndex;
				///	w.boneName = bones[wi->boneIndex].nameIndex;
					w.weight = wi->weight;
					const axPoint_t *wPoint = pSection->getPoint(wi->pointIndex);
					pointsABS[j] = wPoint->point;
					const matrix_c &m = baseFrameABSInverse[w.boneIndex].mat;
					m.transformPoint(pointsABS[j],w.ofs);
				}
			}
		}
		vec3_c n, t;
		CalcTriangleTN(pointsABS[0],pointsABS[1],pointsABS[2],tri[0].tc,tri[1].tc,tri[2].tc,n,t);
		for(u32 j = 0; j < 3; j++) {
			skelWeight_s &w = sf.weights[tri[j].firstWeight];
			if(w.boneIndex < baseFrameABSInverse.size()) {
				const matrix_c &m = baseFrameABSInverse[w.boneIndex].mat;
				m.transformNormal(n,tri[j].n);
				m.transformNormal(t,tri[j].t);
			} else {
				tri[j].n = n;
				tri[j].t = t;
			}
		}
		// add to model
		sf.indices.push_back(sf.verts.size());
		sf.verts.push_back(tri[0]);
		sf.indices.push_back(sf.verts.size());
		sf.verts.push_back(tri[1]);
		sf.indices.push_back(sf.verts.size());
		sf.verts.push_back(tri[2]);
	}

	g_vfs->FS_FreeFile(fileData);

	return false; // no error
}