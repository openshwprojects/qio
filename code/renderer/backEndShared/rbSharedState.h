/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbSharedState.h - shared camera, transform, clip-space, shadow, and material backend state
#ifndef __RB_SHARED_STATE_H__
#define __RB_SHARED_STATE_H__

#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include <shared/typedefs.h>
#include <shared/fcolor4.h>
#include <shared/cullType.h>
#include <shared/ast_input.h>
#include <math/vec3.h>
#include <math/axis.h>
#include <math/aabb.h>
#include <math/plane.h>
#include <math/matrix.h>
#include <renderer/drawCallSort.h>
#include <api/rbAPI.h>

enum rbClipSpaceStyle_e {
	RB_CLIP_OPENGL = 0,       // Z in [-1, 1], Y up
	RB_CLIP_D3D9,             // Z in [0, 1],  Y up, half-pixel viewport offset
	RB_CLIP_D3D10_11_METAL,   // Z in [0, 1],  Y up
	RB_CLIP_VULKAN            // Z in [0, 1],  Y down (Y negated)
};

struct rbFrameCounters_s {
	u32 c_materialDrawCalls;
	u32 c_inputVerts;
	u32 c_inputTris;
	u32 c_totalVerts;
	u32 c_totalTris;
	u32 c_totalVertsVBO;
	u32 c_totalTrisVBO;
	u32 c_gpuIndexBuffers;
	u32 c_cpuIndexBuffers;

	void clear() {
		memset(this, 0, sizeof(*this));
	}
};

// Convert OpenGL-style projection matrix (z_ndc in [-1, 1], y up) into target API clip space
void RB_ConvertProjectionMatrix(const matrix_c &glProj, matrix_c &outProj, rbClipSpaceStyle_e style, u32 vpWidth, u32 vpHeight);

// Build shadow-map lookup matrix mapping entity-space vertex -> [0, 1] UV (top-left origin) and [0, 1] depth
void RB_BuildShadowLookupMatrix(const matrix_c &lightProjGL, const matrix_c &lightView, const matrix_c &entityMat, bool lightProjAlreadyZeroToOneZ, matrix_c &outShadowMat);

class rbSharedState_c {
public:
	rbClipSpaceStyle_e clipStyle;
	u32 viewPortWidth;
	u32 viewPortHeight;

	bool usingWorldSpace;
	bool is2D;

	matrix_c worldModelMatrix;      // camera view matrix (in GL camera space)
	matrix_c projectionMatrix;      // raw GL-style projection matrix
	matrix_c apiProjectionMatrix;   // converted to target API clip space
	matrix_c entityMatrix;          // model-to-world matrix
	matrix_c entityRotationMatrix;  // rotation-only model matrix
	matrix_c entityMatrixInverse;   // world-to-model matrix
	matrix_c modelViewMatrix;       // worldModelMatrix * entityMatrix
	matrix_c mvpMatrix;             // apiProjectionMatrix * modelViewMatrix
	matrix_c camMatrixInEntitySpace;

	matrix_c savedCameraView;
	matrix_c savedCameraProjection;

	axis_c viewAxis;
	vec3_c camOriginWorldSpace;
	vec3_c camOriginEntitySpace;
	axis_c entityAxis;
	vec3_c entityOrigin;

	class mtrAPI_i *lastMat;
	class textureAPI_i *lastLightmap;
	class textureAPI_i *lastDeluxemap;
	class textureAPI_i *lastBlendMap;
	aabb blendMapBounds;

	fcolor4_c lastSurfaceColor;
	bool bHasVertexColors;
	bool bindVertexColors;

	float timeNowSeconds;
	int forcedMaterialFrameNum;
	drawCallSort_e curDrawCallSort;
	int r_shadows;

	bool isMirror;
	bool bRendererMirrorThisFrame;
	u32 portalDepth;

	bool bClipPlaneEnabled;
	plane_c clipPlane;

	bool bDrawingSky;
	bool bDrawOnlyOnDepthBuffer;
	bool bDrawEditorImageStages;
	bool bSkipStaticEnvCubeMapStages;

	const class rLightAPI_i *curLight;
	int curCubeMapSide;
	u32 curShadowMapW;
	u32 curShadowMapH;

	bool bDrawingSunShadowMapPass;
	int shadowMapLOD;
	bool bHasSunLight;
	vec3_c sunColor;
	vec3_c sunDirection;
	aabb sunLightBounds;
	float sunMinShadow;
	aabb sunShadowBounds[3];
	matrix_c sunLightView[3];
	matrix_c sunLightProjection[3]; // stored from setupOrthogonalProjectionRH ([0, 1] Z)
	bool bSunLodDrawnThisFrame[3];

	astInput_c materialVarList;
	float averageScreenLuminance;
	float lastStageShininess;

	rbFrameCounters_s counters;

	rbSharedState_c();

	void initDefaults(rbClipSpaceStyle_e style, u32 winW, u32 winH);
	void beginFrame(class materialSystemAPI_i *ms);
	void endFrameReset();

	void setViewPortSize(u32 newW, u32 newH);
	void recomputeMVP();

	void setup2DView(u32 winW, u32 winH);
	void setup3DView(const vec3_c &newCamPos, const axis_c &newCamAxis);
	void setupProjection3D(const struct projDef_s *pd);

	void setupWorldSpace();
	void setupEntitySpace(const axis_c &axis, const vec3_c &origin);
	void setupEntitySpace2(const vec3_c &angles, const vec3_c &origin);

	void setMaterial(class mtrAPI_i *mat, class textureAPI_i *lightmap, class textureAPI_i *deluxemap, bool ignoreLightmaps);
	void unbindMaterialState();

	void setColor4(const float *rgba);
	void setIsMirror(bool newBIsMirror);
	void setPortalClipPlane(const plane_c &pl, bool bEnabled);

	void beginSunShadowPass(int lod, u32 shadowSize);
	void beginPointOrSpotShadowPass(int cubeSide);
	void restoreCameraAfterShadowPass(u32 winW, u32 winH);

	cullType_e resolveCullType(cullType_e requestedCull, bool forceTwoSided) const;
};

#endif // __RB_SHARED_STATE_H__
