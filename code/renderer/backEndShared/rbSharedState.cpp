/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbSharedState.cpp - shared camera, transform, clip-space, shadow, and material backend state
#include "rbSharedState.h"
#include <api/mtrAPI.h>
#include <api/rLightAPI.h>
#include <api/materialSystemAPI.h>

void RB_ConvertProjectionMatrix(const matrix_c &glProj, matrix_c &outProj, rbClipSpaceStyle_e style, u32 vpWidth, u32 vpHeight) {
	outProj = glProj;
	if (style == RB_CLIP_OPENGL) {
		return;
	}
	float *m = (float *)outProj;
	if (style == RB_CLIP_VULKAN) {
		// Flip NDC Y (Vulkan Y points down) and remap Z from [-w, +w] to [0, +w]
		for (u32 col = 0; col < 4; col++) {
			float y = m[col * 4 + 1];
			float z = m[col * 4 + 2];
			float w = m[col * 4 + 3];
			m[col * 4 + 1] = -y;
			m[col * 4 + 2] = 0.5f * z + 0.5f * w;
		}
		return;
	}
	// Direct3D 9 / 10 / 11 and Metal: remap Z from [-w, +w] to [0, +w]
	for (u32 col = 0; col < 4; col++) {
		float z = m[col * 4 + 2];
		float w = m[col * 4 + 3];
		m[col * 4 + 2] = 0.5f * z + 0.5f * w;
	}
	if (style == RB_CLIP_D3D9 && vpWidth > 0 && vpHeight > 0) {
		// D3D9 half-texel screen offset: shift NDC by (-1/vpW, +1/vpH)
		const float invW = 1.0f / (float)vpWidth;
		const float invH = 1.0f / (float)vpHeight;
		for (u32 col = 0; col < 4; col++) {
			float w = m[col * 4 + 3];
			m[col * 4 + 0] -= invW * w;
			m[col * 4 + 1] += invH * w;
		}
	}
}

void RB_BuildShadowLookupMatrix(const matrix_c &lightProj, const matrix_c &lightView, const matrix_c &entityMat, bool lightProjAlreadyZeroToOneZ, matrix_c &outShadowMat) {
	// Convert light clip-space (x in [-1, 1], y in [-1, 1] with y up) to top-left texture UV [0, 1] and depth [0, 1]:
	// u =  0.5 * x + 0.5 * w
	// v = -0.5 * y + 0.5 * w
	// z = lightProjAlreadyZeroToOneZ ? z : (0.5 * z + 0.5 * w)
	const float zScale = lightProjAlreadyZeroToOneZ ? 1.0f : 0.5f;
	const float zBias = lightProjAlreadyZeroToOneZ ? 0.0f : 0.5f;
	matrix_c bias(
		0.5f,  0.0f,   0.0f,   0.5f,
		0.0f, -0.5f,   0.0f,   0.5f,
		0.0f,  0.0f,   zScale, zBias,
		0.0f,  0.0f,   0.0f,   1.0f
	);
	outShadowMat = bias * lightProj * lightView * entityMat;
}

rbSharedState_c::rbSharedState_c() {
	initDefaults(RB_CLIP_D3D10_11_METAL, 640, 480);
}

void rbSharedState_c::initDefaults(rbClipSpaceStyle_e style, u32 winW, u32 winH) {
	clipStyle = style;
	viewPortWidth = winW ? winW : 640;
	viewPortHeight = winH ? winH : 480;
	usingWorldSpace = true;
	is2D = false;

	worldModelMatrix.identity();
	projectionMatrix.identity();
	apiProjectionMatrix.identity();
	entityMatrix.identity();
	entityRotationMatrix.identity();
	entityMatrixInverse.identity();
	modelViewMatrix.identity();
	mvpMatrix.identity();
	camMatrixInEntitySpace.identity();
	savedCameraView.identity();
	savedCameraProjection.identity();

	viewAxis.identity();
	camOriginWorldSpace.zero();
	camOriginEntitySpace.zero();
	entityAxis.identity();
	entityOrigin.zero();

	lastMat = 0;
	lastLightmap = 0;
	lastDeluxemap = 0;
	lastBlendMap = 0;
	blendMapBounds.clear();

	lastSurfaceColor.setFullBright();
	bHasVertexColors = false;
	bindVertexColors = false;

	timeNowSeconds = 0.f;
	forcedMaterialFrameNum = -1;
	curDrawCallSort = DCS_OPAQUE;
	r_shadows = 0;

	isMirror = false;
	bRendererMirrorThisFrame = false;
	portalDepth = 0;

	bClipPlaneEnabled = false;

	bDrawingSky = false;
	bDrawOnlyOnDepthBuffer = false;
	bDrawEditorImageStages = false;
	bSkipStaticEnvCubeMapStages = false;

	curLight = 0;
	curCubeMapSide = -1;
	curShadowMapW = 512;
	curShadowMapH = 512;

	bDrawingSunShadowMapPass = false;
	shadowMapLOD = -1;
	bHasSunLight = false;
	sunColor.set(1.f, 1.f, 1.f);
	sunDirection.set(0.f, 0.f, 1.f);
	sunLightBounds.clear();
	sunMinShadow = 0.f;
	for (u32 i = 0; i < 3; i++) {
		sunShadowBounds[i].clear();
		sunLightView[i].identity();
		sunLightProjection[i].identity();
		bSunLodDrawnThisFrame[i] = false;
	}

	averageScreenLuminance = 0.5f;
	lastStageShininess = 32.f;
	counters.clear();
}

void rbSharedState_c::beginFrame(materialSystemAPI_i *ms) {
	if (ms) {
		materialVarList.setTableList(ms->getTablesAPI());
	}
	materialVarList.setVariable("time", timeNowSeconds);
	unbindMaterialState();
}

void rbSharedState_c::endFrameReset() {
	bRendererMirrorThisFrame = false;
	for (u32 i = 0; i < 3; i++) {
		bSunLodDrawnThisFrame[i] = false;
	}
	counters.clear();
}

void rbSharedState_c::setViewPortSize(u32 newW, u32 newH) {
	viewPortWidth = newW ? newW : 1;
	viewPortHeight = newH ? newH : 1;
	recomputeMVP();
}

void rbSharedState_c::recomputeMVP() {
	// Note: sunLightProjection uses setupOrthogonalProjectionRH which already maps Z into [0, 1].
	if (bDrawingSunShadowMapPass) {
		apiProjectionMatrix = projectionMatrix;
		if (clipStyle == RB_CLIP_VULKAN) {
			float *m = (float *)apiProjectionMatrix;
			for (u32 col = 0; col < 4; col++) {
				m[col * 4 + 1] = -m[col * 4 + 1];
			}
		}
	} else {
		RB_ConvertProjectionMatrix(projectionMatrix, apiProjectionMatrix, clipStyle, viewPortWidth, viewPortHeight);
	}
	modelViewMatrix = worldModelMatrix * entityMatrix;
	mvpMatrix = apiProjectionMatrix * modelViewMatrix;
}

void rbSharedState_c::setup2DView(u32 winW, u32 winH) {
	is2D = true;
	bClipPlaneEnabled = false;
	setIsMirror(false);

	viewPortWidth = winW ? winW : 1;
	viewPortHeight = winH ? winH : 1;

	projectionMatrix.setupProjectionOrtho(0.f, (float)viewPortWidth, (float)viewPortHeight, 0.f, 0.f, 1.f);
	worldModelMatrix.identity();
	entityMatrix.identity();
	entityRotationMatrix.identity();
	entityMatrixInverse.identity();
	usingWorldSpace = true;

	recomputeMVP();
}

void rbSharedState_c::setup3DView(const vec3_c &newCamPos, const axis_c &newCamAxis) {
	is2D = false;
	camOriginWorldSpace = newCamPos;
	viewAxis = newCamAxis;

	worldModelMatrix.invFromAxisAndVector(newCamAxis, newCamPos);
	worldModelMatrix.toGL();

	setupWorldSpace();
}

void rbSharedState_c::setupProjection3D(const projDef_s *pd) {
	if (pd == 0) {
		return;
	}
	projectionMatrix.setupProjection(pd->fovX, pd->fovY, pd->zNear, pd->zFar);
	recomputeMVP();
}

void rbSharedState_c::setupWorldSpace() {
	camMatrixInEntitySpace.fromAxisAndOrigin(viewAxis, camOriginWorldSpace);
	camOriginEntitySpace = camOriginWorldSpace;
	entityAxis.identity();
	entityOrigin.zero();
	entityMatrix.identity();
	entityRotationMatrix.identity();
	entityMatrixInverse.identity();
	usingWorldSpace = true;
	recomputeMVP();
}

void rbSharedState_c::setupEntitySpace(const axis_c &axis, const vec3_c &origin) {
	entityAxis = axis;
	entityOrigin = origin;

	entityMatrix.fromAxisAndOrigin(axis, origin);
	entityRotationMatrix.fromAxisAndOrigin(axis, vec3_c(0.f, 0.f, 0.f));
	entityMatrixInverse = entityMatrix.getInversed();

	camMatrixInEntitySpace.fromAxisAndOrigin(viewAxis, camOriginWorldSpace);
	camMatrixInEntitySpace = entityMatrixInverse * camMatrixInEntitySpace;
	entityMatrixInverse.transformPoint(camOriginWorldSpace, camOriginEntitySpace);

	usingWorldSpace = false;
	recomputeMVP();
}

void rbSharedState_c::setupEntitySpace2(const vec3_c &angles, const vec3_c &origin) {
	axis_c ax;
	ax.fromAngles(angles);
	setupEntitySpace(ax, origin);
}

void rbSharedState_c::setMaterial(mtrAPI_i *mat, textureAPI_i *lightmap, textureAPI_i *deluxemap, bool ignoreLightmaps) {
	lastMat = mat;
	lastLightmap = ignoreLightmaps ? 0 : lightmap;
	lastDeluxemap = deluxemap;
	if (lastMat != 0 && lastMat->getSunParms() && lastMat->hasMinShadow()) {
		sunMinShadow = lastMat->getMinShadow(&materialVarList);
	}
}

void rbSharedState_c::unbindMaterialState() {
	lastMat = 0;
	lastLightmap = 0;
	lastDeluxemap = 0;
	lastBlendMap = 0;
}

void rbSharedState_c::setColor4(const float *rgba) {
	if (rgba == 0) {
		lastSurfaceColor.setFullBright();
	} else {
		lastSurfaceColor.fromColor4f(rgba);
	}
}

void rbSharedState_c::setIsMirror(bool newBIsMirror) {
	if (newBIsMirror == isMirror) {
		return;
	}
	if (isMirror) {
		bRendererMirrorThisFrame = true;
	}
	isMirror = newBIsMirror;
}

void rbSharedState_c::setPortalClipPlane(const plane_c &pl, bool bEnabled) {
	// Match gl_main.cpp: (-pl.norm.x, -pl.norm.y, -pl.norm.z, -pl.dist) >= 0 in world space
	clipPlane.norm = -pl.norm;
	clipPlane.dist = -pl.dist;
	bClipPlaneEnabled = bEnabled;
}

void rbSharedState_c::beginSunShadowPass(int lod, u32 shadowSize) {
	if (!bDrawingSunShadowMapPass) {
		savedCameraProjection = projectionMatrix;
		savedCameraView = worldModelMatrix;
	}
	int clampedLod = (lod < 0) ? 0 : ((lod > 2) ? 2 : lod);
	matrix_c tempView;
	tempView.setupLookAtRH(camOriginWorldSpace, -sunDirection, worldModelMatrix.getForward());

	aabb bb = sunLightBounds;
	aabb cropBounds;
	for (u32 i = 0; i < 8; i++) {
		vec3_c p = bb.getPoint(i);
		float p2[4] = { p.x, p.y, p.z, 1.f };
		float transf[4];
		tempView.transformVec4(p2, transf);
		if (transf[3] != 0.f) {
			transf[0] /= transf[3];
			transf[1] /= transf[3];
			transf[2] /= transf[3];
		}
		cropBounds.addPoint(transf);
	}

	matrix_c tempProjection;
	tempProjection.setupOrthogonalProjectionRH(
		cropBounds.mins[0], cropBounds.maxs[0],
		cropBounds.mins[1], cropBounds.maxs[1],
		-cropBounds.maxs[2], -cropBounds.mins[2]);

	sunLightView[clampedLod] = tempView;
	sunLightProjection[clampedLod] = tempProjection;
	bSunLodDrawnThisFrame[clampedLod] = true;

	bDrawingSunShadowMapPass = true;
	shadowMapLOD = clampedLod;
	viewPortWidth = shadowSize;
	viewPortHeight = shadowSize;
	worldModelMatrix = tempView;
	projectionMatrix = tempProjection;
	recomputeMVP();
}

void rbSharedState_c::beginPointOrSpotShadowPass(int cubeSide) {
	if (curCubeMapSide == -1) {
		savedCameraProjection = projectionMatrix;
		savedCameraView = worldModelMatrix;
	}
	curCubeMapSide = cubeSide;
	viewPortWidth = curShadowMapW;
	viewPortHeight = curShadowMapH;
	if (curLight) {
		if (curLight->isSpotLight()) {
			worldModelMatrix = curLight->getSpotLightView();
			projectionMatrix = curLight->getSMLightProj();
		} else {
			worldModelMatrix = curLight->getSMSideView((u32)cubeSide);
			projectionMatrix = curLight->getSMLightProj();
		}
	}
	recomputeMVP();
}

void rbSharedState_c::restoreCameraAfterShadowPass(u32 winW, u32 winH) {
	bDrawingSunShadowMapPass = false;
	shadowMapLOD = -1;
	curCubeMapSide = -1;
	viewPortWidth = winW ? winW : 1;
	viewPortHeight = winH ? winH : 1;
	projectionMatrix = savedCameraProjection;
	worldModelMatrix = savedCameraView;
	recomputeMVP();
}

cullType_e rbSharedState_c::resolveCullType(cullType_e requestedCull, bool forceTwoSided) const {
	if (forceTwoSided || requestedCull == CT_TWO_SIDED) {
		return CT_TWO_SIDED;
	}
	if (portalDepth % 2 == 1) {
		return (requestedCull == CT_BACK_SIDED) ? CT_FRONT_SIDED : CT_BACK_SIDED;
	}
	return requestedCull;
}
