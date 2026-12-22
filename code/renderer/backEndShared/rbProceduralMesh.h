/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbProceduralMesh.h - shared procedural debug & helper geometry builders
#ifndef __RB_PROCEDURAL_MESH_H__
#define __RB_PROCEDURAL_MESH_H__

#include <shared/typedefs.h>
#include <shared/array.h>
#include <shared/r2dVert.h>
#include <math/vec3.h>
#include <math/vec2.h>
#include <math/aabb.h>
#include <renderer/rVertexBuffer.h>
#include <renderer/rIndexBuffer.h>

void RB_BuildBoxMesh(const float *halfSizes, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices);
void RB_BuildSphereMesh(const vec3_c &center, float radius, u32 slices, u32 stacks, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices);
void RB_GetTransformedSphereMesh(const vec3_c &center, float radius, u32 slices, u32 stacks, const rVertexBuffer_c **outVerts, const rIndexBuffer_c **outIndices);
void RB_BuildCapsuleZMesh(const float *xyz, float h, float w, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices);
void RB_BuildWindingMesh(const vec3_c *p, const vec2_c *tc, u32 numPoints, u32 posStride, u32 tcStride, rVertexBuffer_c &outVerts, rIndexBuffer_c &outIndices);
void RB_BuildAABBLines(const aabb &bb, arraySTD_c<rVert_c> &outLineVerts);
void RB_BuildNormalDebugLines(const rVertexBuffer_c &verts, float normalLen, arraySTD_c<rVert_c> &outLineVerts);
void RB_BuildFullScreenQuad2D(float width, float height, bool flipV, r2dVert_s outVerts[4], u16 outIndices[6]);

#endif // __RB_PROCEDURAL_MESH_H__
