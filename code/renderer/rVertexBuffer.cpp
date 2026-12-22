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
// rVertexBuffer.cpp
#include "rVertexBuffer.h"
#include "rIndexBuffer.h"
#include <math/plane.h>
#include <math/matrix.h>
#include <math/aabb.h>
#include <shared/texCoordCalc.h>
#include <api/mtrAPI.h>

void rVertexBuffer_c::calcTexCoords(const class texCoordCalc_c &tc) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		tc.calcTexCoord(v->xyz,v->tc);
	}
}
void rVertexBuffer_c::calcEnvironmentTexCoords(const vec3_c &viewerOrigin) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->calcEnvironmentTexCoords(viewerOrigin);
	}
}
void rVertexBuffer_c::calcEnvironmentTexCoordsForReferencedVertices(const class rIndexBuffer_c &ibo, const class vec3_c &viewerOrigin) {
	static arraySTD_c<byte> bVertexCalculated;
	if(this->numVerts > bVertexCalculated.size()) {
		bVertexCalculated.resize(this->numVerts);
	}
	memset(bVertexCalculated.getArray(),0,this->numVerts);
	for(u32 i = 0; i < ibo.getNumIndices(); i++) {
		u32 index = ibo[i];
		if(bVertexCalculated[index] == 0) {
			this->data[index].calcEnvironmentTexCoords(viewerOrigin);
			bVertexCalculated[index] = 1;
		}
	}
}

void rVertexBuffer_c::scaleTexCoords(float scale) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->tc *= scale;
	}
}
void rVertexBuffer_c::scaleXYZ(float scaleX, float scaleY, float scaleZ) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->xyz.scaleXYZ(scaleX,scaleY,scaleZ);
	}
}
void rVertexBuffer_c::scaleXYZ(float scale) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->xyz *= scale;
	}
}
void rVertexBuffer_c::setVertexColorsToConstValue(byte val) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->color[0] = v->color[1] = v->color[2] = v->color[3] = val;
	}
}
void rVertexBuffer_c::setVertexColorsToConstValues(byte *rgbVals) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->color[0] = rgbVals[0];
		v->color[1] = rgbVals[1];
		v->color[2] = rgbVals[2];
	}
}
void rVertexBuffer_c::setVertexAlphaToConstValue(byte val) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		v->color[3] = val;
	}
}
void rVertexBuffer_c::transform(const class matrix_c &mat) {
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		mat.transformPoint(v->xyz);
		mat.transformNormal(v->normal);
	}
}
void rVertexBuffer_c::addToBounds(class aabb &bb) const {
	const rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		bb.addPoint(v->xyz);
	}
}
bool rVertexBuffer_c::applyDeformAutoSprite(const vec3_c &leftDir, const vec3_c &upDir) {
	if(numVerts % 4)
		return true; // error
	for(u32 i = 0; i < numVerts; i+=4) {
		// find the midpoint
		rVert_c *v = &data[i];

		vec3_c mid;
		mid[0] = 0.25 * (v->xyz[0] + (v+1)->xyz[0] + (v+2)->xyz[0] + (v+3)->xyz[0]);
		mid[1] = 0.25 * (v->xyz[1] + (v+1)->xyz[1] + (v+2)->xyz[1] + (v+3)->xyz[1]);
		mid[2] = 0.25 * (v->xyz[2] + (v+1)->xyz[2] + (v+2)->xyz[2] + (v+3)->xyz[2]);

		vec3_c delta = v->xyz - mid;
		float radius = delta.len() * 0.707;		// / sqrt(2)

		vec3_c left = leftDir * radius;
		vec3_c up = upDir * radius;

		v[0].xyz = mid + left + up;
		v[0].tc[0] = 0;
		v[0].tc[1] = 0;
		v[1].xyz = mid - left + up;
		v[1].tc[0] = 1;
		v[1].tc[1] = 0;
		v[2].xyz = mid - left - up;
		v[2].tc[0] = 1;
		v[2].tc[1] = 1;
		v[3].xyz = mid + left - up;
		v[3].tc[0] = 0;
		v[3].tc[1] = 1;
	}
	return false; // no error
}
bool rVertexBuffer_c::applyDeformArray(const class deformArrayAPI_i *deforms, float timeNowSeconds) {
	if(deforms == 0 || this->numVerts == 0) {
		return false;
	}
	bool applied = false;
	const u32 numDeforms = deforms->getNumDeforms();
	for(u32 d = 0; d < numDeforms; d++) {
		const deformType_e dt = deforms->getDeformType(d);
		if(dt == DEFORM_WAVE) {
			const float spread = deforms->getDeformWaveSpread(d);
			rVert_c *v = this->getArray();
			for(u32 i = 0; i < this->numVerts; i++, v++) {
				float off = (v->xyz.x + v->xyz.y + v->xyz.z) * spread;
				float scale = deforms->evaluateDeformWave(d, timeNowSeconds, off);
				v->xyz += v->normal * scale;
			}
			applied = true;
		} else if(dt == DEFORM_MOVE) {
			vec3_c moveOfs(0.f, 0.f, 0.f);
			deforms->evaluateDeformMove(d, timeNowSeconds, &moveOfs.x);
			rVert_c *v = this->getArray();
			for(u32 i = 0; i < this->numVerts; i++, v++) {
				v->xyz += moveOfs;
			}
			applied = true;
		}
	}
	return applied;
}
void rVertexBuffer_c::calcPortalAlpha(const class vec3_c &viewerOriginEntitySpace, float portalRange, byte r, byte g, byte b) {
	const float invRange = (portalRange > 0.001f) ? (1.0f / portalRange) : (1.0f / 256.0f);
	rVert_c *v = this->getArray();
	for(u32 i = 0; i < this->numVerts; i++, v++) {
		float dist = (v->xyz - viewerOriginEntitySpace).len();
		float a = dist * invRange;
		if(a < 0.f) {
			a = 0.f;
		} else if(a > 1.f) {
			a = 1.f;
		}
		v->color[0] = r;
		v->color[1] = g;
		v->color[2] = b;
		v->color[3] = (byte)(a * 255.f + 0.5f);
	}
}
bool rVertexBuffer_c::getPlane(class plane_c &pl) const {
	if(size() < 3)
		return true; // error
	const rVert_c *v = this->getArray();
	pl.fromThreePoints(v[0].xyz,v[1].xyz,v[2].xyz);
	for(u32 i = 0; i < size(); i++, v++) {
		float d = pl.distance(v->xyz);
		if(abs(d) > 0.1f) {
			return true; // error
		}
	}
	return false;
}
bool rVertexBuffer_c::getPlane(const class rIndexBuffer_c &ibo, class plane_c &pl) const {
	if(ibo.getNumIndices() < 3)
		return true; // error
	bool planeOK = false;
	const rVert_c *v = this->getArray();
	for(u32 i = 2; i < ibo.getNumIndices(); i++) {
		u32 i0 = ibo[i-2];
		u32 i1 = ibo[i-1];
		u32 i2 = ibo[i];
		if(pl.fromThreePoints(v[i0].xyz,v[i1].xyz,v[i2].xyz)==false) {
			planeOK = true;
			break;
		}
	}
	if(planeOK == false) {
		// all of the planes were denegarate
		// this should never happen...
		return true; // error
	}
	for(u32 i = 0; i < ibo.getNumIndices(); i++) {
		u32 index = ibo[i];
		float d = pl.distance(v[index].xyz);
		if(abs(d) > 0.1f) {
			return true; // error
		}
	}
	return false;
}
static u32 RB_NextVertexVisitStamp(arraySTD_c<u32> &stamps, u32 requiredVerts) {
	static u32 s_curStamp = 0;
	if(requiredVerts > stamps.size()) {
		u32 oldSize = stamps.size();
		stamps.resize(requiredVerts);
		memset(stamps.getArray() + oldSize, 0, (requiredVerts - oldSize) * sizeof(u32));
	}
	s_curStamp++;
	if(s_curStamp == 0) {
		memset(stamps.getArray(), 0, stamps.size() * sizeof(u32));
		s_curStamp = 1;
	}
	return s_curStamp;
}

void rVertexBuffer_c::getCenter(const class rIndexBuffer_c &ibo, class vec3_c &out) const {
	const u32 numIdx = ibo.getNumIndices();
	if(numIdx == 0 || this->numVerts == 0) {
		out.set(0,0,0);
		return;
	}
	static arraySTD_c<u32> vertexSeenStamp;
	const u32 stamp = RB_NextVertexVisitStamp(vertexSeenStamp, this->numVerts);
	u32 *seen = vertexSeenStamp.getArray();

	u32 numUniqueVertices = 0;
	double cX = 0;
	double cY = 0;
	double cZ = 0;
	const rVert_c *v = this->getArray();
	const u16 *idx16 = ibo.getU16Ptr();
	if(idx16) {
		for(u32 i = 0; i < numIdx; i++) {
			u32 index = idx16[i];
			if(seen[index] != stamp) {
				const vec3_c &p = v[index].xyz;
				cX += p.x;
				cY += p.y;
				cZ += p.z;
				seen[index] = stamp;
				numUniqueVertices++;
			}
		}
	} else {
		const u32 *idx32 = ibo.getU32Ptr();
		if(idx32 == 0) {
			out.set(0,0,0);
			return;
		}
		for(u32 i = 0; i < numIdx; i++) {
			u32 index = idx32[i];
			if(seen[index] != stamp) {
				const vec3_c &p = v[index].xyz;
				cX += p.x;
				cY += p.y;
				cZ += p.z;
				seen[index] = stamp;
				numUniqueVertices++;
			}
		}
	}
	if(numUniqueVertices == 0) {
		out.set(0,0,0);
		return;
	}
	const double invCount = 1.0 / double(numUniqueVertices);
	out.set((float)(cX * invCount), (float)(cY * invCount), (float)(cZ * invCount));
}

void rVertexBuffer_c::getReferencedPoints(rVertexBuffer_c &out, const class rIndexBuffer_c &ibo) const {
	const u32 numIdx = ibo.getNumIndices();
	if(numIdx == 0 || this->numVerts == 0) {
		out.numVerts = 0;
		return;
	}
	static arraySTD_c<u32> vertexSeenStamp;
	const u32 stamp = RB_NextVertexVisitStamp(vertexSeenStamp, this->numVerts);
	u32 *seen = vertexSeenStamp.getArray();

	out.numVerts = 0;
	const rVert_c *v = this->getArray();
	const u16 *idx16 = ibo.getU16Ptr();
	if(idx16) {
		for(u32 i = 0; i < numIdx; i++) {
			u32 index = idx16[i];
			if(seen[index] != stamp) {
				out.push_back(v[index]);
				seen[index] = stamp;
			}
		}
	} else {
		const u32 *idx32 = ibo.getU32Ptr();
		if(idx32 == 0) {
			return;
		}
		for(u32 i = 0; i < numIdx; i++) {
			u32 index = idx32[i];
			if(seen[index] != stamp) {
				out.push_back(v[index]);
				seen[index] = stamp;
			}
		}
	}
}
#include <shared/calcTBN.h>
void rVertexBuffer_c::calcTBNForIndices(const class rIndexBuffer_c &indices, arraySTD_c<plane_c> *trianglePlanes) {
	if(indices.getNumIndices() == 0)
		return;
	plane_c *pl;
	if(trianglePlanes) {
		trianglePlanes->resize(indices.getNumTriangles());
		pl = trianglePlanes->getArray();
	} else {
		pl = 0;
	}
	vec3_c newNorm, newTan, newBin;
	rVert_c *rVerts = this->data.getArray();
	if(rVerts == 0) {
		g_core->RedWarning("rVertexBuffer_c::calcTBNForIndices: NULL vertices\n");
		return;
	}
	const u32 numIdx = indices.getNumIndices();
	const u16 *idx16 = indices.getU16Ptr();
	if(idx16) {
		for(u32 i = 0; i + 2 < numIdx; i += 3) {
			rVert_c &v0 = rVerts[idx16[i+0]];
			rVert_c &v1 = rVerts[idx16[i+1]];
			rVert_c &v2 = rVerts[idx16[i+2]];
			R_CalcTBN(v0.xyz,v1.xyz,v2.xyz,v0.tc,v1.tc,v2.tc,newNorm,newTan,newBin);
			if(pl) {
				pl->fromPointAndNormal(v0.xyz,newNorm);
				pl++;
			}
			v0.normal += newNorm; v0.tan += newTan; v0.bin += newBin;
			v1.normal += newNorm; v1.tan += newTan; v1.bin += newBin;
			v2.normal += newNorm; v2.tan += newTan; v2.bin += newBin;
		}
	} else {
		const u32 *idx32 = indices.getU32Ptr();
		if(idx32 == 0)
			return;
		for(u32 i = 0; i + 2 < numIdx; i += 3) {
			rVert_c &v0 = rVerts[idx32[i+0]];
			rVert_c &v1 = rVerts[idx32[i+1]];
			rVert_c &v2 = rVerts[idx32[i+2]];
			R_CalcTBN(v0.xyz,v1.xyz,v2.xyz,v0.tc,v1.tc,v2.tc,newNorm,newTan,newBin);
			if(pl) {
				pl->fromPointAndNormal(v0.xyz,newNorm);
				pl++;
			}
			v0.normal += newNorm; v0.tan += newTan; v0.bin += newBin;
			v1.normal += newNorm; v1.tan += newTan; v1.bin += newBin;
			v2.normal += newNorm; v2.tan += newTan; v2.bin += newBin;
		}
	}
}


