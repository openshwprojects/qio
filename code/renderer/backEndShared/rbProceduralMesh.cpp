/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbProceduralMesh.cpp - shared procedural debug & helper geometry builders
#include "rbProceduralMesh.h"
#include <math/math.h>

void RB_BuildBoxMesh(const float *halfSizes, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices) {
	const float hx = halfSizes[0];
	const float hy = halfSizes[1];
	const float hz = halfSizes[2];

	outVerts.resize(24);
	u16 *idx = outIndices.initU16(36);

	static const float faceNormals[6][3] = {
		{ 1, 0, 0 }, { -1, 0, 0 },
		{ 0, 1, 0 }, { 0, -1, 0 },
		{ 0, 0, 1 }, { 0, 0, -1 }
	};
	const float corners[6][4][3] = {
		{ { hx, -hy, -hz }, { hx,  hy, -hz }, { hx,  hy,  hz }, { hx, -hy,  hz } },
		{ { -hx,  hy, -hz }, { -hx, -hy, -hz }, { -hx, -hy,  hz }, { -hx,  hy,  hz } },
		{ {  hx,  hy, -hz }, { -hx,  hy, -hz }, { -hx,  hy,  hz }, {  hx,  hy,  hz } },
		{ { -hx, -hy, -hz }, {  hx, -hy, -hz }, {  hx, -hy,  hz }, { -hx, -hy,  hz } },
		{ { -hx, -hy,  hz }, {  hx, -hy,  hz }, {  hx,  hy,  hz }, { -hx,  hy,  hz } },
		{ { -hx,  hy, -hz }, {  hx,  hy, -hz }, {  hx, -hy, -hz }, { -hx, -hy, -hz } }
	};
	static const float uvs[4][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };

	for (u32 f = 0; f < 6; f++) {
		u32 base = f * 4;
		for (u32 c = 0; c < 4; c++) {
			rVert_c &v = outVerts[base + c];
			v.xyz.set(corners[f][c][0], corners[f][c][1], corners[f][c][2]);
			v.normal.set(faceNormals[f][0], faceNormals[f][1], faceNormals[f][2]);
			v.tc.set(uvs[c][0], uvs[c][1]);
			v.lc.set(0.f, 0.f);
			v.setRGBA(255, 255, 255, 255);
		}
		idx[f * 6 + 0] = (u16)(base + 0);
		idx[f * 6 + 1] = (u16)(base + 1);
		idx[f * 6 + 2] = (u16)(base + 2);
		idx[f * 6 + 3] = (u16)(base + 0);
		idx[f * 6 + 4] = (u16)(base + 2);
		idx[f * 6 + 5] = (u16)(base + 3);
	}
}

struct rbCachedUnitSphere_s {
	u32 slices;
	u32 stacks;
	arraySTD_c<vec3_c> unitNormals;
	rVertexBuffer_c verts;
	rIndexBuffer_c indices;

	rbCachedUnitSphere_s() : slices(0), stacks(0) {}
};

void RB_GetTransformedSphereMesh(const vec3_c &center, float radius, u32 slices, u32 stacks, const rVertexBuffer_c **outVerts, const rIndexBuffer_c **outIndices) {
	if (slices < 4) slices = 4;
	if (stacks < 4) stacks = 4;

	static rbCachedUnitSphere_s s_cache;
	if (s_cache.slices != slices || s_cache.stacks != stacks) {
		s_cache.slices = slices;
		s_cache.stacks = stacks;

		const u32 ringStride = slices + 1;
		const u32 numVerts = (stacks + 1) * ringStride;
		s_cache.unitNormals.resize(numVerts);
		s_cache.verts.resize(numVerts);
		u16 *idx = s_cache.indices.initU16(stacks * slices * 6);

		arraySTD_c<float> cosTheta;
		arraySTD_c<float> sinTheta;
		cosTheta.resize(ringStride);
		sinTheta.resize(ringStride);
		for (u32 sl = 0; sl <= slices; sl++) {
			float theta = ((float)sl / (float)slices) * 2.0f * (float)M_PI;
			cosTheta[sl] = (float)cos(theta);
			sinTheta[sl] = (float)sin(theta);
		}

		u32 vi = 0;
		for (u32 st = 0; st <= stacks; st++) {
			float vFrac = (float)st / (float)stacks;
			float phi = vFrac * (float)M_PI;
			float sinPhi = (float)sin(phi);
			float cosPhi = (float)cos(phi);

			for (u32 sl = 0; sl <= slices; sl++) {
				float uFrac = (float)sl / (float)slices;
				vec3_c n(sinPhi * cosTheta[sl], sinPhi * sinTheta[sl], cosPhi);
				s_cache.unitNormals[vi] = n;
				rVert_c &v = s_cache.verts[vi++];
				v.normal = n;
				v.xyz = n;
				v.tc.set(uFrac, vFrac);
				v.lc.set(0.f, 0.f);
				v.setRGBA(255, 255, 255, 255);
			}
		}

		u32 ii = 0;
		for (u32 st = 0; st < stacks; st++) {
			for (u32 sl = 0; sl < slices; sl++) {
				u16 i0 = (u16)(st * ringStride + sl);
				u16 i1 = (u16)(i0 + 1);
				u16 i2 = (u16)((st + 1) * ringStride + sl);
				u16 i3 = (u16)(i2 + 1);

				idx[ii++] = i0;
				idx[ii++] = i2;
				idx[ii++] = i1;
				idx[ii++] = i1;
				idx[ii++] = i2;
				idx[ii++] = i3;
			}
		}
	}

	const u32 numVerts = s_cache.unitNormals.size();
	const vec3_c *normals = s_cache.unitNormals.getArray();
	rVert_c *verts = s_cache.verts.getArray();
	for (u32 i = 0; i < numVerts; i++) {
		verts[i].xyz.set(
			center.x + normals[i].x * radius,
			center.y + normals[i].y * radius,
			center.z + normals[i].z * radius);
	}

	if (outVerts) *outVerts = &s_cache.verts;
	if (outIndices) *outIndices = &s_cache.indices;
}

void RB_BuildSphereMesh(const vec3_c &center, float radius, u32 slices, u32 stacks, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices) {
	const rVertexBuffer_c *cachedV = 0;
	const rIndexBuffer_c *cachedI = 0;
	RB_GetTransformedSphereMesh(center, radius, slices, stacks, &cachedV, &cachedI);
	outVerts.resize(cachedV->size());
	memcpy(outVerts.getArray(), cachedV->getArray(), cachedV->size() * sizeof(rVert_c));
	u16 *idx = outIndices.initU16(cachedI->getNumIndices());
	memcpy(idx, cachedI->getU16Ptr(), cachedI->getNumIndices() * sizeof(u16));
}

void RB_BuildCapsuleZMesh(const float *xyz, float h, float w, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices) {
	const u32 slices = 12;
	const u32 hemiStacks = 6;
	const u32 totalRings = hemiStacks * 2 + 2;
	const u32 ringStride = slices + 1;
	const vec3_c baseCenter(xyz[0], xyz[1], xyz[2]);
	const float halfH = h * 0.5f;

	outVerts.resize(totalRings * ringStride);
	u16 *idx = outIndices.initU16((totalRings - 1) * slices * 6);

	u32 vi = 0;
	for (u32 r = 0; r < totalRings; r++) {
		float phi;
		float zOffset;
		if (r <= hemiStacks) {
			phi = ((float)r / (float)hemiStacks) * (0.5f * (float)M_PI);
			zOffset = halfH;
		} else {
			u32 br = r - (hemiStacks + 1);
			phi = (0.5f * (float)M_PI) + ((float)br / (float)hemiStacks) * (0.5f * (float)M_PI);
			zOffset = -halfH;
		}
		float sinPhi = (float)sin(phi);
		float cosPhi = (float)cos(phi);

		for (u32 sl = 0; sl <= slices; sl++) {
			float uFrac = (float)sl / (float)slices;
			float theta = uFrac * 2.0f * (float)M_PI;
			float nx = sinPhi * (float)cos(theta);
			float ny = sinPhi * (float)sin(theta);
			float nz = cosPhi;

			rVert_c &v = outVerts[vi++];
			v.normal.set(nx, ny, nz);
			v.xyz.set(baseCenter.x + nx * w, baseCenter.y + ny * w, baseCenter.z + zOffset + nz * w);
			v.tc.set(uFrac, (float)r / (float)(totalRings - 1));
			v.lc.set(0.f, 0.f);
			v.setRGBA(255, 255, 255, 255);
		}
	}

	u32 ii = 0;
	for (u32 r = 0; r < totalRings - 1; r++) {
		for (u32 sl = 0; sl < slices; sl++) {
			u16 i0 = (u16)(r * ringStride + sl);
			u16 i1 = (u16)(i0 + 1);
			u16 i2 = (u16)((r + 1) * ringStride + sl);
			u16 i3 = (u16)(i2 + 1);

			idx[ii++] = i0;
			idx[ii++] = i2;
			idx[ii++] = i1;
			idx[ii++] = i1;
			idx[ii++] = i2;
			idx[ii++] = i3;
		}
	}
}

void RB_BuildWindingMesh(const vec3_c *p, const vec2_c *tc, u32 numPoints, u32 posStride, u32 tcStride, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices) {
	if (numPoints < 3 || p == 0) {
		outVerts.resize(0);
		outIndices.initU16(0);
		return;
	}
	outVerts.resize(numPoints);
	const byte *posBytes = (const byte *)p;
	const byte *tcBytes = (const byte *)tc;
	for (u32 i = 0; i < numPoints; i++) {
		rVert_c &v = outVerts[i];
		v.xyz = *(const vec3_c *)(posBytes + i * posStride);
		v.normal.set(0.f, 0.f, 1.f);
		if (tcBytes) {
			v.tc = *(const vec2_c *)(tcBytes + i * tcStride);
		} else {
			v.tc.set(0.f, 0.f);
		}
		v.lc.set(0.f, 0.f);
		v.setRGBA(255, 255, 255, 255);
	}

	const u32 numTris = numPoints - 2;
	u16 *idx = outIndices.initU16(numTris * 3);
	for (u32 t = 0; t < numTris; t++) {
		idx[t * 3 + 0] = 0;
		idx[t * 3 + 1] = (u16)(t + 1);
		idx[t * 3 + 2] = (u16)(t + 2);
	}
}

static void RB_PushLine(arraySTD_c<rVert_c> &out, const vec3_c &a, const vec3_c &b) {
	rVert_c &va = out.pushBack();
	va.xyz = a;
	va.normal.set(0.f, 0.f, 1.f);
	va.tc.set(0.f, 0.f);
	va.lc.set(0.f, 0.f);
	va.setRGBA(255, 255, 255, 255);

	rVert_c &vb = out.pushBack();
	vb.xyz = b;
	vb.normal.set(0.f, 0.f, 1.f);
	vb.tc.set(0.f, 0.f);
	vb.lc.set(0.f, 0.f);
	vb.setRGBA(255, 255, 255, 255);
}

void RB_BuildAABBLines(const aabb &bb, arraySTD_c<rVert_c> &outLineVerts) {
	outLineVerts.clear();
	outLineVerts.reserve(24);
	vec3_c corners[8];
	for (u32 i = 0; i < 8; i++) {
		corners[i] = bb.getPoint(i);
	}
	// bottom quad
	RB_PushLine(outLineVerts, corners[0], corners[1]);
	RB_PushLine(outLineVerts, corners[0], corners[2]);
	RB_PushLine(outLineVerts, corners[2], corners[3]);
	RB_PushLine(outLineVerts, corners[3], corners[1]);
	// top quad
	RB_PushLine(outLineVerts, corners[4], corners[5]);
	RB_PushLine(outLineVerts, corners[4], corners[6]);
	RB_PushLine(outLineVerts, corners[6], corners[7]);
	RB_PushLine(outLineVerts, corners[7], corners[5]);
	// vertical edges
	RB_PushLine(outLineVerts, corners[0], corners[4]);
	RB_PushLine(outLineVerts, corners[1], corners[5]);
	RB_PushLine(outLineVerts, corners[2], corners[6]);
	RB_PushLine(outLineVerts, corners[3], corners[7]);
}

void RB_BuildNormalDebugLines(const rVertexBuffer_c &verts, float normalLen, arraySTD_c<rVert_c> &outLineVerts) {
	outLineVerts.clear();
	outLineVerts.reserve(verts.size() * 2);
	for (u32 i = 0; i < verts.size(); i++) {
		const rVert_c &v = verts[i];
		RB_PushLine(outLineVerts, v.xyz, v.xyz + v.normal * normalLen);
	}
}

void RB_BuildFullScreenQuad2D(float width, float height, bool flipV, r2dVert_s outVerts[4], u16 outIndices[6]) {
	const float vTop = flipV ? 1.0f : 0.0f;
	const float vBot = flipV ? 0.0f : 1.0f;
	outVerts[0].pos.set(0.f, 0.f, 0.f);
	outVerts[0].texCoords.set(0.f, vTop);
	outVerts[1].pos.set(0.f, height, 0.f);
	outVerts[1].texCoords.set(0.f, vBot);
	outVerts[2].pos.set(width, height, 0.f);
	outVerts[2].texCoords.set(1.f, vBot);
	outVerts[3].pos.set(width, 0.f, 0.f);
	outVerts[3].texCoords.set(1.f, vTop);

	outIndices[0] = 0;
	outIndices[1] = 1;
	outIndices[2] = 2;
	outIndices[3] = 0;
	outIndices[4] = 2;
	outIndices[5] = 3;
}
