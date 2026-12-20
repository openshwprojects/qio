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
// skelModelXModel.cpp - Call of Duty (v14) and Call of Duty 2 (v20) XModels.
//
// An XModel is three extensionless files: "xmodel/<name>" (LOD names and
// materials), "xmodelparts/<lod>" (skeleton) and "xmodelsurfs/<lod>" (one
// surface per material). Only LOD 0 is loaded. The byte layout and validation
// are ported from aiq3 (github.com/openshwprojects/aiq3, GPL v2 or later):
// code/qcommon/cod_xmodel.c and code/renderercommon/tr_xmodel.c.
#include "skelModelImpl.h"
#include "sk_local.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <math/axis.h>
#include <math/matrix.h>
#include <math/aabb.h>
#include <shared/autoCmd.h>
#include <math.h>
#include <string.h>

namespace {

const u32 XMODEL_VERSION_COD1 = 14;
const u32 XMODEL_VERSION_COD2 = 20;
const u32 XMODEL_MAX_LODS = 4;
const u32 XMODEL_MAX_MATERIALS = 64;
const u32 XMODEL_MAX_BONES = 256;
const u32 XMODEL_MAX_INFLUENCES = 4;
const u32 XMODEL_MAX_INPUT_VERTICES = 8192;
const u32 XMODEL_MAX_INPUT_TRIANGLES = 16384;
const u32 XMODEL_MAX_NAME = 64; // MAX_QPATH in the original engines
const float XMODEL_MAX_COORD = 131072.f;

// Little-endian bounds-checked reader; any failure is sticky.
class xmReader_c {
	const byte *data;
	u32 size;
	u32 pos;
	bool failed;
public:
	xmReader_c(const byte *newData, u32 newSize) : data(newData), size(newSize), pos(0), failed(false) {
	}
	const byte *take(u32 n) {
		if(failed || data == 0 || n > size - pos) {
			failed = true;
			return 0;
		}
		const byte *p = data + pos;
		pos += n;
		return p;
	}
	u32 readU8() {
		const byte *p = take(1);
		return p ? p[0] : 0;
	}
	u32 readU16() {
		const byte *p = take(2);
		return p ? (p[0] | (p[1] << 8)) : 0;
	}
	u32 readU32() {
		const byte *p = take(4);
		return p ? (u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24)) : 0;
	}
	float readFloat() {
		union {
			u32 i;
			float f;
		} v;
		v.i = readU32();
		if((v.i & 0x7f800000u) == 0x7f800000u) {
			failed = true; // NaN or infinity
		}
		return v.f;
	}
	// Null-terminated name; rejects path traversal like the original engines.
	bool readName(str &out) {
		if(failed || data == 0 || pos >= size) {
			failed = true;
			return false;
		}
		u32 start = pos;
		while(pos < size && data[pos]) {
			pos++;
		}
		u32 len = pos - start;
		if(pos == size || len >= XMODEL_MAX_NAME) {
			failed = true;
			return false;
		}
		char tmp[XMODEL_MAX_NAME];
		memcpy(tmp, data + start, len);
		tmp[len] = 0;
		pos++;
		if(strstr(tmp, "..") || strchr(tmp, '\\') || strchr(tmp, ':')) {
			failed = true;
			return false;
		}
		out = tmp;
		return true;
	}
	bool hasFailed() const {
		return failed;
	}
	u32 getPos() const {
		return pos;
	}
	u32 getSize() const {
		return size;
	}
	bool atEnd() const {
		return !failed && pos == size;
	}
};

bool XM_IsFinite(float f) {
	union {
		float f;
		u32 i;
	} v;
	v.f = f;
	return (v.i & 0x7f800000u) != 0x7f800000u;
}
bool XM_PositionValid(const vec3_c &p) {
	for(u32 i = 0; i < 3; i++) {
		if(!XM_IsFinite(p[i]) || p[i] < -XMODEL_MAX_COORD || p[i] > XMODEL_MAX_COORD)
			return false;
	}
	return true;
}

struct xmBone_s {
	str name;
	int parent;
	// Model-space bind pose: point' = x * axis[0] + y * axis[1] + z * axis[2] + origin.
	axis_c axis;
	vec3_c origin;

	void rotate(const vec3_c &in, vec3_c &out) const {
		for(u32 j = 0; j < 3; j++) {
			out[j] = in[0] * axis.mat[0][j] + in[1] * axis.mat[1][j] + in[2] * axis.mat[2][j];
		}
	}
	void transform(const vec3_c &in, vec3_c &out) const {
		rotate(in, out);
		out += origin;
	}
};

struct xmHeader_s {
	u32 version;
	u32 numLods;
	str lodNames[XMODEL_MAX_LODS];
	u32 numMaterials[XMODEL_MAX_LODS];
	arraySTD_c<str> lod0Materials;
};

// xmodel/<name>: LOD slots, collision groups, then one material list per LOD.
// CoD2 appends 24 bytes of bounds per bone, which rendering does not need.
bool XM_ReadHeader(const byte *data, u32 size, xmHeader_s &h) {
	xmReader_c r(data, size);
	h.version = r.readU16();
	if(h.version != XMODEL_VERSION_COD1 && h.version != XMODEL_VERSION_COD2)
		return false;
	u32 slots = 3;
	if(h.version == XMODEL_VERSION_COD2) {
		r.readU8();
		slots = 4;
	}
	r.take(24);
	h.numLods = 0;
	for(u32 i = 0; i < slots; i++) {
		float dist = r.readFloat();
		str name;
		if(!r.readName(name) || dist < 0.f)
			return false;
		if(name.length()) {
			h.lodNames[h.numLods] = name;
			h.numLods++;
		}
	}
	if(r.hasFailed() || h.numLods == 0)
		return false;
	r.take(4);
	u32 groups = r.readU32();
	if(groups > 256)
		return false;
	for(u32 i = 0; i < groups; i++) {
		u32 triangles = r.readU32();
		u32 remaining = r.getSize() - r.getPos();
		if(r.hasFailed() || remaining < 36 || triangles > (remaining - 36) / 48)
			return false;
		r.take(triangles * 48 + 36);
	}
	for(u32 i = 0; i < h.numLods; i++) {
		u32 count = r.readU16();
		if(count == 0 || count > XMODEL_MAX_MATERIALS)
			return false;
		h.numMaterials[i] = count;
		for(u32 j = 0; j < count; j++) {
			str name;
			if(!r.readName(name) || name.length() == 0)
				return false;
			if(i == 0) {
				if(h.version == XMODEL_VERSION_COD1) {
					// CoD1 names are images under skins/.
					if(name.length() + 6 >= XMODEL_MAX_NAME)
						return false;
					str full = "skins/";
					full.append(name);
					h.lod0Materials.push_back(full);
				} else {
					h.lod0Materials.push_back(name);
				}
			}
		}
	}
	if(r.hasFailed())
		return false;
	if(h.version == XMODEL_VERSION_COD2) {
		u32 remaining = r.getSize() - r.getPos();
		return remaining >= 24 && (remaining % 24) == 0;
	}
	return r.atEnd();
}

// xmodelparts/<lod>: root bones (identity), then children with parent index,
// local origin and a quantized quaternion (positive W), then names (CoD1 also
// bone bounds) and one flag byte per bone.
bool XM_ReadSkeleton(const byte *data, u32 size, u32 version, arraySTD_c<xmBone_s> &bones) {
	xmReader_c r(data, size);
	if(r.readU16() != version)
		return false;
	u32 children = r.readU16();
	u32 roots = r.readU16();
	u32 count = roots + children;
	if(r.hasFailed() || roots == 0 || count > XMODEL_MAX_BONES)
		return false;
	bones.resize(count);
	for(u32 i = 0; i < count; i++) {
		xmBone_s &b = bones[i];
		if(i < roots) {
			b.parent = -1;
			b.axis.identity();
			b.origin.clear();
			continue;
		}
		b.parent = r.readU8();
		if(b.parent >= int(i))
			return false;
		vec3_c localOrigin;
		for(u32 j = 0; j < 3; j++) {
			localOrigin[j] = r.readFloat();
		}
		if(!XM_PositionValid(localOrigin))
			return false;
		float q[4];
		float length = 0.f;
		for(u32 j = 0; j < 3; j++) {
			int raw = int(r.readU16());
			if(raw >= 32768)
				raw -= 65536;
			q[j] = raw / 32768.f;
			length += q[j] * q[j];
		}
		if(length > 1.001f)
			return false;
		q[3] = length < 1.f ? sqrtf(1.f - length) : 0.f;
		length = sqrtf(length + q[3] * q[3]);
		float x = q[0] / length, y = q[1] / length, z = q[2] / length, w = q[3] / length;
		axis_c local;
		local.mat[0].set(1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y));
		local.mat[1].set(2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x));
		local.mat[2].set(2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y));
		const xmBone_s &parent = bones[b.parent];
		parent.transform(localOrigin, b.origin);
		for(u32 j = 0; j < 3; j++) {
			parent.rotate(local.mat[j], b.axis.mat[j]);
		}
		if(!XM_PositionValid(b.origin))
			return false;
	}
	for(u32 i = 0; i < count; i++) {
		if(!r.readName(bones[i].name))
			return false;
		if(version == XMODEL_VERSION_COD1) {
			r.take(6 * 4); // bone bounds
		}
	}
	r.take(count); // one flag byte per bone
	return r.atEnd();
}

// Vertex range and primary influence collected before the weight array size is known.
struct xmVertexWeights_s {
	u32 firstWeight;
	u32 numWeights;
	u32 bone;
	vec3_c local;
	float weight;
};

class xmSurfaceBuilder_c {
	const arraySTD_c<xmBone_s> &bones;
	arraySTD_c<float> sums;
	arraySTD_c<vec3_c> positions;
public:
	arraySTD_c<skelVert_s> verts;
	arraySTD_c<skelWeight_s> weights;
	arraySTD_c<u16> indices;

	xmSurfaceBuilder_c(const arraySTD_c<xmBone_s> &newBones) : bones(newBones) {
	}
	void beginVertices(u32 numVerts) {
		verts.resize(numVerts);
		sums.resize(numVerts);
		positions.resize(numVerts);
		weights.clear();
	}
	// Primary influence; the normal is stored in model space.
	bool setPrimary(u32 v, u32 bone, const vec3_c &local, float weight, const vec3_c &normal, const vec2_c &st, u32 numWeights) {
		if(bone >= bones.size() || !XM_PositionValid(local) || weight < 0.f || weight > 1.f)
			return false;
		skelVert_s &out = verts[v];
		out.tc = st;
		out.firstWeight = u16(weights.size());
		out.numWeights = u16(numWeights);
		out.t.clear();
		const xmBone_s &b = bones[bone];
		vec3_c world;
		if(b.parent < 0) {
			world = local;
			out.n = normal;
		} else {
			b.transform(local, world);
			b.rotate(normal, out.n);
		}
		out.n.normalize();
		positions[v] = world * weight;
		sums[v] = weight;
		skelWeight_s w;
		w.boneIndex = short(bone);
		w.weight = weight;
		w.ofs = local;
		weights.push_back(w);
		return true;
	}
	bool addSecondary(u32 v, u32 bone, const vec3_c &local, float weight) {
		if(bone >= bones.size() || !XM_PositionValid(local) || weight < 0.f || weight > 1.f)
			return false;
		vec3_c world;
		bones[bone].transform(local, world);
		positions[v] += world * weight;
		sums[v] += weight;
		skelWeight_s w;
		w.boneIndex = short(bone);
		w.weight = weight;
		w.ofs = local;
		weights.push_back(w);
		return true;
	}
	// Weights must sum to one (within source rounding); normalize them exactly.
	bool finishVertex(u32 v) {
		float sum = sums[v];
		if(!XM_IsFinite(sum) || fabsf(sum - 1.f) > 0.0001f)
			return false;
		vec3_c pos = positions[v] * (1.f / sum);
		if(!XM_PositionValid(pos))
			return false;
		const skelVert_s &out = verts[v];
		for(u32 j = 0; j < out.numWeights; j++) {
			weights[out.firstWeight + j].weight /= sum;
		}
		return true;
	}
};

bool XM_ReadNormal(xmReader_c &r, vec3_c &normal) {
	for(u32 j = 0; j < 3; j++) {
		normal[j] = r.readFloat();
		if(normal[j] < -2.f || normal[j] > 2.f)
			return false;
	}
	return normal.dotProduct(normal) >= 0.000001f;
}

// CoD1 v14: triangle strips, then vertices with their primary influence,
// then the secondary influences of every vertex.
bool XM_ReadSurfaceV14(xmReader_c &r, xmSurfaceBuilder_c &s) {
	if(r.readU8() > 2)
		return false;
	u32 numVerts = r.readU16();
	u32 numTriangles = r.readU16();
	u32 numStrips = r.readU16();
	u32 defaultBone = r.readU16();
	if(numVerts == 0 || numVerts > XMODEL_MAX_INPUT_VERTICES || numTriangles == 0 ||
		numTriangles > XMODEL_MAX_INPUT_TRIANGLES || numStrips == 0)
		return false;
	u32 expectedAdditional = 0, expectedSingle = 0;
	if(defaultBone == 65535) {
		expectedAdditional = r.readU16();
		expectedSingle = r.readU16();
	}
	// Strips keep the authored (Quake 3) clockwise winding.
	s.indices.resize(numTriangles * 3);
	u32 tri = 0;
	for(u32 strip = 0; strip < numStrips; strip++) {
		u32 n = r.readU8();
		if(n < 3)
			return false;
		u32 a = r.readU16();
		u32 b = r.readU16();
		if(a >= numVerts || b >= numVerts)
			return false;
		for(u32 j = 2; j < n; j++) {
			u32 c = r.readU16();
			if(r.hasFailed() || c >= numVerts)
				return false;
			if(a != b && b != c && a != c) {
				if(tri == numTriangles)
					return false;
				s.indices[tri * 3 + 0] = u16((j & 1) ? b : a);
				s.indices[tri * 3 + 1] = u16((j & 1) ? a : b);
				s.indices[tri * 3 + 2] = u16(c);
				tri++;
			}
			a = b;
			b = c;
		}
	}
	if(tri != numTriangles)
		return false;
	s.beginVertices(numVerts);
	arraySTD_c<u32> additionalCounts;
	additionalCounts.resize(numVerts);
	u32 totalAdditional = 0, singleVertices = 0;
	for(u32 i = 0; i < numVerts; i++) {
		vec3_c normal;
		if(!XM_ReadNormal(r, normal))
			return false;
		vec2_c st;
		st.x = r.readFloat();
		st.y = r.readFloat();
		u32 additional = 0;
		u32 bone = defaultBone;
		if(defaultBone == 65535) {
			additional = r.readU16();
			bone = r.readU16();
		}
		if(additional >= XMODEL_MAX_INFLUENCES)
			return false;
		vec3_c local;
		for(u32 j = 0; j < 3; j++) {
			local[j] = r.readFloat();
		}
		float weight = additional ? r.readFloat() : 1.f;
		if(r.hasFailed())
			return false;
		// Secondary weights follow all vertices; reserve their slots now.
		if(!s.setPrimary(i, bone, local, weight, normal, st, additional + 1))
			return false;
		for(u32 j = 0; j < additional; j++) {
			s.weights.push_back(skelWeight_s());
		}
		additionalCounts[i] = additional;
		totalAdditional += additional;
		if(additional == 0)
			singleVertices++;
	}
	if(defaultBone == 65535 && (totalAdditional != expectedAdditional || singleVertices != expectedSingle))
		return false;
	for(u32 i = 0; i < numVerts; i++) {
		const skelVert_s &v = s.verts[i];
		for(u32 j = 1; j < v.numWeights; j++) {
			u32 bone = r.readU16();
			vec3_c local;
			for(u32 k = 0; k < 3; k++) {
				local[k] = r.readFloat();
			}
			float weight = r.readFloat();
			if(r.hasFailed())
				return false;
			// addSecondary appends; place the weight in this vertex's reserved slot.
			u32 slot = v.firstWeight + j;
			u32 appended = s.weights.size();
			if(!s.addSecondary(i, bone, local, weight))
				return false;
			s.weights[slot] = s.weights[appended];
			s.weights.resize(appended);
		}
		if(!s.finishVertex(i))
			return false;
	}
	return !r.hasFailed();
}

// CoD2 v20: D3D vertices (normal, color, uv, binormal, tangent) with inline
// influences (8/16-bit weights summing to 65536), then a triangle list.
bool XM_ReadSurfaceV20(xmReader_c &r, xmSurfaceBuilder_c &s) {
	if(r.readU8() > 2)
		return false;
	u32 numVerts = r.readU16();
	u32 numTriangles = r.readU16();
	u32 defaultBone = r.readU16();
	if(numVerts == 0 || numVerts > XMODEL_MAX_INPUT_VERTICES || numTriangles == 0 ||
		numTriangles > XMODEL_MAX_INPUT_TRIANGLES)
		return false;
	u32 expectedAdditional = 0;
	if(defaultBone == 65535) {
		expectedAdditional = r.readU16();
	}
	s.beginVertices(numVerts);
	u32 totalAdditional = 0;
	for(u32 i = 0; i < numVerts; i++) {
		vec3_c normal;
		if(!XM_ReadNormal(r, normal))
			return false;
		r.take(4); // BGRA color
		vec2_c st;
		st.x = r.readFloat();
		st.y = r.readFloat();
		r.take(6 * 4); // binormal and tangent
		u32 additional = 0;
		u32 bone = defaultBone;
		if(defaultBone == 65535) {
			additional = r.readU8();
			bone = r.readU16();
		}
		if(additional >= XMODEL_MAX_INFLUENCES)
			return false;
		vec3_c local;
		for(u32 j = 0; j < 3; j++) {
			local[j] = r.readFloat();
		}
		float weight = additional ? float(r.readU8() << 8) * (1.f / 65536.f) : 1.f;
		if(r.hasFailed())
			return false;
		if(!s.setPrimary(i, bone, local, weight, normal, st, additional + 1))
			return false;
		for(u32 j = 0; j < additional; j++) {
			u32 secBone = r.readU16();
			vec3_c secLocal;
			for(u32 k = 0; k < 3; k++) {
				secLocal[k] = r.readFloat();
			}
			float secWeight = float(r.readU16()) * (1.f / 65536.f);
			if(r.hasFailed() || !s.addSecondary(i, secBone, secLocal, secWeight))
				return false;
		}
		totalAdditional += additional;
		if(!s.finishVertex(i))
			return false;
	}
	if(defaultBone == 65535 && totalAdditional != expectedAdditional)
		return false;
	s.indices.resize(numTriangles * 3);
	for(u32 i = 0; i < numTriangles * 3; i++) {
		u32 index = r.readU16();
		if(r.hasFailed() || index >= numVerts)
			return false;
		s.indices[i] = u16(index);
	}
	return !r.hasFailed();
}

// Frees a VFS file on scope exit.
class xmFile_c {
	byte *data;
	u32 size;
public:
	xmFile_c() : data(0), size(0) {
	}
	~xmFile_c() {
		if(data) {
			g_vfs->FS_FreeFile(data);
		}
	}
	bool load(const char *fname) {
		size = g_vfs->FS_ReadFile(fname, (void**)&data);
		return data != 0;
	}
	const byte *getData() const {
		return data;
	}
	u32 getSize() const {
		return size;
	}
};

} // namespace

bool XM_IsXModelName(const char *fname) {
	return fname && !_strnicmp(fname, "xmodel/", 7) && fname[7];
}

bool skelModelIMPL_c::loadXModel(const char *fname) {
	this->name = fname;
	if(!XM_IsXModelName(fname))
		return true;
	xmFile_c modelFile;
	if(!modelFile.load(fname))
		return true; // cannot open file
	xmHeader_s header;
	if(!XM_ReadHeader(modelFile.getData(), modelFile.getSize(), header)) {
		g_core->RedWarning("XModel %s has an unsupported or invalid header\n", fname);
		return true;
	}
	str partsName = "xmodelparts/";
	partsName.append(header.lodNames[0]);
	xmFile_c partsFile;
	arraySTD_c<xmBone_s> xmBones;
	if(!partsFile.load(partsName) ||
		!XM_ReadSkeleton(partsFile.getData(), partsFile.getSize(), header.version, xmBones)) {
		g_core->RedWarning("XModel %s: missing or invalid skeleton %s\n", fname, partsName.c_str());
		return true;
	}
	str surfsName = "xmodelsurfs/";
	surfsName.append(header.lodNames[0]);
	xmFile_c surfsFile;
	if(!surfsFile.load(surfsName)) {
		g_core->RedWarning("XModel %s: missing surfaces %s\n", fname, surfsName.c_str());
		return true;
	}
	xmReader_c r(surfsFile.getData(), surfsFile.getSize());
	u32 numSurfaces = header.numMaterials[0];
	if(r.readU16() != header.version || r.readU16() != numSurfaces) {
		g_core->RedWarning("XModel %s: surfaces %s do not match the model\n", fname, surfsName.c_str());
		return true;
	}
	this->surfs.resize(numSurfaces);
	for(u32 i = 0; i < numSurfaces; i++) {
		xmSurfaceBuilder_c builder(xmBones);
		bool ok;
		if(header.version == XMODEL_VERSION_COD2) {
			ok = XM_ReadSurfaceV20(r, builder);
		} else {
			ok = XM_ReadSurfaceV14(r, builder);
		}
		if(!ok) {
			g_core->RedWarning("XModel %s: invalid surface %i in %s\n", fname, i, surfsName.c_str());
			this->surfs.clear();
			return true;
		}
		skelSurfIMPL_c &out = this->surfs[i];
		// CoD surfaces are identified by their material only.
		out.matName = header.lod0Materials[i];
		out.surfName = header.lod0Materials[i];
		out.verts = builder.verts;
		out.weights = builder.weights;
		out.indices = builder.indices;
	}
	if(!r.atEnd()) {
		g_core->RedWarning("XModel %s: unexpected data after surfaces in %s\n", fname, surfsName.c_str());
		this->surfs.clear();
		return true;
	}
	this->bones.resize(xmBones.size());
	this->baseFrameABS.resize(xmBones.size());
	for(u32 i = 0; i < xmBones.size(); i++) {
		const xmBone_s &in = xmBones[i];
		boneDef_s &def = this->bones[i];
		def.nameIndex = SK_RegisterString(in.name);
		def.parentIndex = in.parent;
		boneOr_s &bindPose = this->baseFrameABS[i];
		bindPose.mat.fromAxisAndOrigin(in.axis, in.origin);
		bindPose.boneName = def.nameIndex;
	}
	return false;
}

// "xmodelTest [filter]": loads every xmodel/* whose name contains filter and
// prints failures, totals and bind-pose sizes. Works on dedicated servers.
static void XM_TestXModels_f() {
	const char *filter = g_core->Argc() > 1 ? g_core->Argv(1) : "";
	int numFiles = 0;
	char **files = g_vfs->FS_ListFiles("xmodel", "", &numFiles);
	u32 tried = 0, loaded = 0, shownFailures = 0;
	u32 totalBones = 0, totalSurfs = 0, totalVerts = 0, totalTris = 0, totalWeights = 0;
	float largest = 0.f;
	str largestName;
	for(int i = 0; i < numFiles; i++) {
		const char *base = files[i];
		if(base[0] == 0 || base[strlen(base) - 1] == '/' || strchr(base, '/'))
			continue;
		if(filter[0] && !strstr(base, filter))
			continue;
		str fname = "xmodel/";
		fname.append(base);
		tried++;
		skelModelIMPL_c *m = new skelModelIMPL_c;
		if(m->loadXModel(fname)) {
			if(shownFailures < 20) {
				g_core->Print("xmodelTest: FAILED %s\n", fname.c_str());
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
		// Bind-pose bounds with the renderer's skinning formula.
		const boneOrArray_c &pose = api->getBaseFrameABS();
		aabb bb;
		bb.clear();
		for(u32 s = 0; s < api->getNumSurfs(); s++) {
			const skelSurfaceAPI_i *sf = api->getSurface(s);
			const skelVert_s *v = sf->getVerts();
			const skelWeight_s *w = sf->getWeights();
			totalWeights += sf->getNumWeights();
			for(u32 j = 0; j < sf->getNumVerts(); j++, v++) {
				vec3_c p(0, 0, 0);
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
		float extent = sizes[0] > sizes[1] ? sizes[0] : sizes[1];
		if(sizes[2] > extent)
			extent = sizes[2];
		if(tried <= 3 || (filter[0] && tried <= 50)) {
			g_core->Print("xmodelTest: %s bones %i surfs %i verts %i tris %i size %.1f x %.1f x %.1f\n",
				fname.c_str(), api->getNumBones(), api->getNumSurfs(), api->getTotalVertexCount(),
				api->getTotalTriangleCount(), sizes[0], sizes[1], sizes[2]);
		}
		if(extent > largest) {
			largest = extent;
			largestName = fname;
		}
		delete m;
	}
	g_vfs->FS_FreeFileList(files);
	g_core->Print("xmodelTest: %i of %i loaded, %i failed; bones %i surfaces %i verts %i weights %i tris %i; largest %s (%.1f)\n",
		loaded, tried, tried - loaded, totalBones, totalSurfs, totalVerts, totalWeights, totalTris,
		largestName.c_str(), largest);
}
static aCmd_c xm_testXModels("xmodelTest", XM_TestXModels_f);
