/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbStageEvaluator.h - shared material stage evaluation, deform handling, and uniform/permutation builder
#ifndef __RB_STAGE_EVALUATOR_H__
#define __RB_STAGE_EVALUATOR_H__

#include "rbUniformData.h"
#include "rbSharedState.h"
#include <shared/autoCvar.h>
#include <materialSystem/mat_public.h>
#include <renderer/rVertexBuffer.h>
#include <renderer/rIndexBuffer.h>

extern aCvar_c rb_showTris;
extern aCvar_c rb_showNormals;
extern aCvar_c rb_showNormalColors;
extern aCvar_c rb_gpuTexGens;
extern aCvar_c rb_useReliefMapping;
extern aCvar_c rb_shadowMapBlur;
extern aCvar_c rb_forceBlur;
extern aCvar_c rb_forceBloom;
extern aCvar_c rb_blurScale;
extern aCvar_c rb_ignoreLightmaps;
extern aCvar_c rb_ignoreBumpMaps;
extern aCvar_c rb_ignoreHeightMaps;
extern aCvar_c rb_ignoreDeluxeMaps;
extern aCvar_c rb_ignoreSpecularMaps;
extern aCvar_c rb_showLightMaps;
extern aCvar_c rb_showDeluxeMaps;
extern aCvar_c rb_showBumpMaps;
extern aCvar_c rb_showHeightMaps;
extern aCvar_c rb_showSpecularMaps;
extern aCvar_c rb_forceTwoSided;
extern aCvar_c rb_ignoreAutoSprite;
extern aCvar_c rb_ignoreDoom3AlphaTest;
extern aCvar_c rb_skipMirrorMaterials;
extern aCvar_c rb_skipMaterialsWithCubeMaps;
extern aCvar_c rb_skipStagesWithoutBlendFunc;
extern aCvar_c rb_skipStagesWithBlendFunc;
extern aCvar_c rb_wireframeLightmapStages;
extern aCvar_c rb_wireframeColormapLightmappedStages;
extern aCvar_c rb_wireframeSkyBoxCubeMapStages;
extern aCvar_c rb_wireframeEditorImageStages;
extern aCvar_c rb_showSpotLightShadows;
extern aCvar_c rb_showPointLightShadows;
extern aCvar_c rb_showSplits;
extern aCvar_c rb_skipSpecular;
extern aCvar_c rb_dynamicLighting_ignoreAngleFactor;
extern aCvar_c rb_dynamicLighting_ignoreDistanceFactor;
extern aCvar_c rb_forceSunShadowMapSize;
extern aCvar_c rb_printFrameTriCounts;
extern aCvar_c rb_printFrameVertCounts;
extern aCvar_c rb_ignoreDrawCalls3D;
extern aCvar_c rb_showShadowVolumes;

struct rbEvaluatedStage_s {
	bool skipStage;
	bool forceWireframeOverlay;
	bool depthWrite;
	bool colorMask[4]; // true = write enabled (RGBA)
	float polygonOffsetFactor;
	float polygonOffsetUnits;
	float minDepth;
	float maxDepth;
	bool disableStencilTest;

	cullType_e cullType;
	blendDef_s blend;
	alphaFunc_e alphaFunc;
	float alphaFuncValue;

	class textureAPI_i *textures[RB_NUM_TEXSLOTS];
	class cubeMapAPI_i *cubeMap;

	const rVertexBuffer_c *selectedVerts;
	rbShaderPermutation_s perm;
	rbUniformBuffer_s uniforms;

	rbEvaluatedStage_s() {
		clear();
	}
	void clear() {
		skipStage = false;
		forceWireframeOverlay = false;
		depthWrite = true;
		colorMask[0] = colorMask[1] = colorMask[2] = colorMask[3] = true;
		polygonOffsetFactor = 0.f;
		polygonOffsetUnits = 0.f;
		minDepth = 0.f;
		maxDepth = 1.f;
		disableStencilTest = false;
		cullType = CT_FRONT_SIDED;
		blend.src = BM_NOT_SET;
		blend.dst = BM_NOT_SET;
		alphaFunc = AF_NONE;
		alphaFuncValue = 0.f;
		memset(textures, 0, sizeof(textures));
		cubeMap = 0;
		selectedVerts = 0;
		perm.clear();
		uniforms.clear();
	}
};

// Populate common transform/camera/clip-plane fields of rbUniformBuffer_s from rbSharedState_c
void RB_FillCommonUniforms(const rbSharedState_c &state, rbUniformBuffer_s &u);

// Apply DEFORM_AUTOSPRITE if needed. Returns true if outDeformedVerts / outDeformedIndices should replace verts / indices.
bool RB_ApplyMaterialDeforms(const rbSharedState_c &state, const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, rVertexBuffer_c &outDeformedVerts, rIndexBuffer_c &outDeformedIndices);

// Evaluate depth/shadow-map draw call
void RB_EvaluateDepthPassDraw(const rbSharedState_c &state, const rVertexBuffer_c &verts, rbEvaluatedStage_s &outDesc);

// Evaluate one stage of a 3D drawElements call (or untextured/default draw if state.lastMat == 0 and stageIndex == 0)
void RB_Evaluate3DStage(rbSharedState_c &state, class rAPI_i *rfAPI, u32 stageIndex, bool gpuTexGenSupported, float activeShadowMapSize, const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, rVertexBuffer_c &scratchVerts, rbEvaluatedStage_s &outDesc);

// Evaluate one stage of a 2D draw2D call (or untextured 2D draw if state.lastMat == 0 and stageIndex == 0)
void RB_Evaluate2DStage(const rbSharedState_c &state, u32 stageIndex, rbEvaluatedStage_s &outDesc);

// Build single-texture or constant-color debug draw descriptor
void RB_EvaluateSimple3DDraw(const rbSharedState_c &state, class textureAPI_i *singleTex, rbShaderType_e shaderType, rbEvaluatedStage_s &outDesc);

// Returns true if material requires tangent/binormal calculation
bool RB_AreTangentsNeededForMaterial(const class mtrAPI_i *mat);

// Collect unique shader permutations needed by all currently allocated materials for loading-screen prewarm
void RB_CollectPrewarmPermutations(const rbSharedState_c &state, class materialSystemAPI_i *ms, bool gpuTexGenSupported, arraySTD_c<rbShaderPermutation_s> &outPerms);

#endif // __RB_STAGE_EVALUATOR_H__
