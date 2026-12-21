/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbStageEvaluator.cpp - shared material stage evaluation, deform handling, and uniform/permutation builder
#include "rbStageEvaluator.h"
#include <api/mtrAPI.h>
#include <api/mtrStageAPI.h>
#include <api/textureAPI.h>
#include <api/cubeMapAPI.h>
#include <api/rLightAPI.h>
#include <api/rAPI.h>

aCvar_c rb_showTris("rb_showTris", "0");
aCvar_c rb_showNormals("rb_showNormals", "0");
aCvar_c rb_showNormalColors("rb_showNormalColors", "0");
aCvar_c rb_gpuTexGens("rb_gpuTexGens", "1");
aCvar_c rb_useReliefMapping("rb_useReliefMapping", "1");
aCvar_c rb_shadowMapBlur("rb_shadowMapBlur", "1");
aCvar_c rb_forceBlur("rb_forceBlur", "0");
aCvar_c rb_forceBloom("rb_forceBloom", "0");
aCvar_c rb_blurScale("rb_blurScale", "0.2");
aCvar_c rb_ignoreLightmaps("rb_ignoreLightmaps", "0");
aCvar_c rb_ignoreBumpMaps("rb_ignoreBumpMaps", "0");
aCvar_c rb_ignoreHeightMaps("rb_ignoreHeightMaps", "0");
aCvar_c rb_ignoreDeluxeMaps("rb_ignoreDeluxeMaps", "0");
aCvar_c rb_ignoreSpecularMaps("rb_ignoreSpecularMaps", "0");
aCvar_c rb_showLightMaps("rb_showLightMaps", "0");
aCvar_c rb_showDeluxeMaps("rb_showDeluxeMaps", "0");
aCvar_c rb_showBumpMaps("rb_showBumpMaps", "0");
aCvar_c rb_showHeightMaps("rb_showHeightMaps", "0");
aCvar_c rb_showSpecularMaps("rb_showSpecularMaps", "0");
aCvar_c rb_forceTwoSided("rb_forceTwoSided", "0");
aCvar_c rb_ignoreAutoSprite("rb_ignoreAutoSprite", "0");
aCvar_c rb_ignoreDoom3AlphaTest("rb_ignoreDoom3AlphaTest", "0");
aCvar_c rb_skipMirrorMaterials("rb_skipMirrorMaterials", "0");
aCvar_c rb_skipMaterialsWithCubeMaps("rb_skipMaterialsWithCubeMaps", "0");
aCvar_c rb_skipStagesWithoutBlendFunc("rb_skipStagesWithoutBlendFunc", "0");
aCvar_c rb_skipStagesWithBlendFunc("rb_skipStagesWithBlendFunc", "0");
aCvar_c rb_wireframeLightmapStages("rb_wireframeLightmapStages", "0");
aCvar_c rb_wireframeColormapLightmappedStages("rb_wireframeColormapLightmappedStages", "0");
aCvar_c rb_wireframeSkyBoxCubeMapStages("rb_wireframeSkyBoxCubeMapStages", "0");
aCvar_c rb_wireframeEditorImageStages("rb_wireframeEditorImageStages", "0");
aCvar_c rb_showSpotLightShadows("rb_showSpotLightShadows", "0");
aCvar_c rb_showPointLightShadows("rb_showPointLightShadows", "0");
aCvar_c rb_showSplits("rb_showSplits", "0");
aCvar_c rb_skipSpecular("rb_skipSpecular", "0");
aCvar_c rb_dynamicLighting_ignoreAngleFactor("rb_dynamicLighting_ignoreAngleFactor", "0");
aCvar_c rb_dynamicLighting_ignoreDistanceFactor("rb_dynamicLighting_ignoreDistanceFactor", "0");
aCvar_c rb_forceSunShadowMapSize("rb_forceSunShadowMapSize", "-1");
aCvar_c rb_printFrameTriCounts("rb_printFrameTriCounts", "0");
aCvar_c rb_printFrameVertCounts("rb_printFrameVertCounts", "0");
aCvar_c rb_ignoreDrawCalls3D("rb_ignoreDrawCalls3D", "0");
aCvar_c rb_showShadowVolumes("rb_showShadowVolumes", "0");

static textureAPI_i *RB_GetStageTexture(const rbSharedState_c &state, const mtrStageAPI_i *stage) {
	if (stage == 0) {
		return 0;
	}
	if (state.forcedMaterialFrameNum == -1) {
		return stage->getTexture(state.timeNowSeconds);
	}
	return stage->getTextureForFrameNum((u32)state.forcedMaterialFrameNum);
}

static void RB_ResolveStageAlphaFunc(const rbSharedState_c &state, const mtrStageAPI_i *s, alphaFunc_e &outFunc, float &outVal) {
	outFunc = s->getAlphaFunc();
	outVal = 0.f;
	if (outFunc == AF_D3_ALPHATEST) {
		if (rb_ignoreDoom3AlphaTest.getInt()) {
			outFunc = AF_NONE;
		} else {
			outVal = s->evaluateAlphaTestValue(&state.materialVarList);
		}
	} else if (outFunc == AF_GE128 || outFunc == AF_LT128) {
		outVal = 0.5f;
	}
}

void RB_FillCommonUniforms(const rbSharedState_c &state, rbUniformBuffer_s &u) {
	memcpy(u.mvpMatrix, (const float *)state.mvpMatrix, sizeof(float) * 16);
	memcpy(u.modelViewMatrix, (const float *)state.modelViewMatrix, sizeof(float) * 16);
	memcpy(u.entityMatrix, (const float *)state.entityMatrix, sizeof(float) * 16);
	memcpy(u.entityRotationMatrix, (const float *)state.entityRotationMatrix, sizeof(float) * 16);

	matrix_c ident;
	ident.identity();
	memcpy(u.texMatrix0, (const float *)ident, sizeof(float) * 16);

	u.viewOrigin[0] = state.camOriginEntitySpace.x;
	u.viewOrigin[1] = state.camOriginEntitySpace.y;
	u.viewOrigin[2] = state.camOriginEntitySpace.z;
	u.viewOrigin[3] = state.timeNowSeconds;

	memcpy(u.materialColor, state.lastSurfaceColor.toPointer(), sizeof(float) * 4);

	u.alphaClipParams[0] = (float)AF_NONE;
	u.alphaClipParams[1] = 0.f;
	u.alphaClipParams[2] = rb_blurScale.getFloat();
	u.alphaClipParams[3] = state.averageScreenLuminance;

	if (state.bClipPlaneEnabled) {
		u.clipPlane[0] = state.clipPlane.norm.x;
		u.clipPlane[1] = state.clipPlane.norm.y;
		u.clipPlane[2] = state.clipPlane.norm.z;
		u.clipPlane[3] = state.clipPlane.dist;
	}

	u.blendBoxMins[0] = state.blendMapBounds.mins.x;
	u.blendBoxMins[1] = state.blendMapBounds.mins.y;
	u.blendBoxMins[2] = state.blendMapBounds.mins.z;
	u.blendBoxMins[3] = (float)state.viewPortWidth;

	u.blendBoxMaxs[0] = state.blendMapBounds.maxs.x;
	u.blendBoxMaxs[1] = state.blendMapBounds.maxs.y;
	u.blendBoxMaxs[2] = state.blendMapBounds.maxs.z;
	u.blendBoxMaxs[3] = (float)state.viewPortHeight;

	u.shadowLod0Mins[0] = state.sunShadowBounds[0].mins.x;
	u.shadowLod0Mins[1] = state.sunShadowBounds[0].mins.y;
	u.shadowLod0Mins[2] = state.sunShadowBounds[0].mins.z;
	u.shadowLod0Maxs[0] = state.sunShadowBounds[0].maxs.x;
	u.shadowLod0Maxs[1] = state.sunShadowBounds[0].maxs.y;
	u.shadowLod0Maxs[2] = state.sunShadowBounds[0].maxs.z;

	u.shadowLod1Mins[0] = state.sunShadowBounds[1].mins.x;
	u.shadowLod1Mins[1] = state.sunShadowBounds[1].mins.y;
	u.shadowLod1Mins[2] = state.sunShadowBounds[1].mins.z;
	u.shadowLod1Maxs[0] = state.sunShadowBounds[1].maxs.x;
	u.shadowLod1Maxs[1] = state.sunShadowBounds[1].maxs.y;
	u.shadowLod1Maxs[2] = state.sunShadowBounds[1].maxs.z;
}

static void RB_SyncPermToUniforms(const rbShaderPermutation_s &perm, rbUniformBuffer_s &u) {
	u.permFlags[0] = perm.flags;
	u.permFlags[1] = (u32)perm.reliefMappingMode;
	u.permFlags[2] = (u32)perm.cubeMapMode;
	u.permFlags[3] = (u32)perm.postProcessMode;
}

bool RB_ApplyMaterialDeforms(const rbSharedState_c &state, const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, rVertexBuffer_c &outDeformedVerts, rIndexBuffer_c &outDeformedIndices) {
	if (state.lastMat == 0 || !state.lastMat->hasDeforms() || rb_ignoreAutoSprite.getInt()) {
		return false;
	}
	if (!state.lastMat->hasDeformOfType(DEFORM_AUTOSPRITE)) {
		return false;
	}
	if (verts.size() > indices.getNumIndices()) {
		u32 firstIndex = indices.getMinIndex();
		u32 maxIndex = indices.getMaxIndex() + 1;
		if (maxIndex > verts.size()) {
			maxIndex = verts.size();
		}
		if (maxIndex <= firstIndex) {
			return false;
		}
		u32 count = maxIndex - firstIndex;
		outDeformedVerts.resize(count);
		for (u32 i = 0; i < count; i++) {
			outDeformedVerts[i] = verts[firstIndex + i];
		}
	} else {
		outDeformedVerts = verts;
	}
	vec3_c left = state.camMatrixInEntitySpace.getLeft();
	vec3_c up = state.camMatrixInEntitySpace.getUp();
	if (outDeformedVerts.applyDeformAutoSprite(left, up) == false) {
		u32 numQuads = outDeformedVerts.size() / 4;
		if (numQuads == 0) {
			return false;
		}
		u16 *pIndices = outDeformedIndices.initU16(numQuads * 6);
		for (u32 i = 0; i < numQuads * 4; i += 4) {
			u32 base = 6 * (i >> 2);
			pIndices[base + 0] = (u16)i;
			pIndices[base + 1] = (u16)(i + 1);
			pIndices[base + 2] = (u16)(i + 2);
			pIndices[base + 3] = (u16)i;
			pIndices[base + 4] = (u16)(i + 2);
			pIndices[base + 5] = (u16)(i + 3);
		}
		return true;
	}
	return false;
}

void RB_EvaluateDepthPassDraw(const rbSharedState_c &state, const rVertexBuffer_c &verts, rbEvaluatedStage_s &outDesc) {
	outDesc.clear();
	outDesc.selectedVerts = &verts;
	outDesc.perm.shaderType = RB_SHADER_DEPTH_PASS;
	RB_FillCommonUniforms(state, outDesc.uniforms);

	if (state.lastMat) {
		if (!state.lastMat->hasStageWithoutCustomProgram()) {
			outDesc.skipStage = true;
			return;
		}
		if (state.bSkipStaticEnvCubeMapStages && state.lastMat->hasOnlyStagesOfType(ST_ENV_CUBEMAP)) {
			outDesc.skipStage = true;
			return;
		}
	}

	if (state.bRendererMirrorThisFrame) {
		if (state.lastMat && state.lastMat->isMirrorMaterial()) {
			outDesc.colorMask[0] = outDesc.colorMask[1] = outDesc.colorMask[2] = outDesc.colorMask[3] = false;
		} else {
			outDesc.colorMask[0] = outDesc.colorMask[1] = outDesc.colorMask[2] = outDesc.colorMask[3] = true;
			outDesc.uniforms.materialColor[0] = 0.f;
			outDesc.uniforms.materialColor[1] = 0.f;
			outDesc.uniforms.materialColor[2] = 0.f;
			outDesc.uniforms.materialColor[3] = 0.f;
		}
	} else {
		outDesc.colorMask[0] = outDesc.colorMask[1] = outDesc.colorMask[2] = outDesc.colorMask[3] = false;
	}

	outDesc.depthWrite = true;
	if (state.lastMat && state.lastMat->getPolygonOffset()) {
		outDesc.polygonOffsetFactor = -1.f;
		outDesc.polygonOffsetUnits = -2.f;
	}

	if (state.lastMat) {
		const mtrStageAPI_i *alphaStage = state.lastMat->getFirstStageWithAlphaFunc();
		if (alphaStage) {
			RB_ResolveStageAlphaFunc(state, alphaStage, outDesc.alphaFunc, outDesc.alphaFuncValue);
			outDesc.textures[RB_TEXSLOT_COLORMAP] = alphaStage->getTexture(0.f);
			if (outDesc.alphaFunc != AF_NONE && outDesc.textures[RB_TEXSLOT_COLORMAP]) {
				outDesc.perm.flags |= RBPF_HAS_ALPHAFUNC;
				outDesc.uniforms.alphaClipParams[0] = (float)outDesc.alphaFunc;
				outDesc.uniforms.alphaClipParams[1] = outDesc.alphaFuncValue;
			}
		}
	}

	if (state.curCubeMapSide >= 0 || state.bDrawingSunShadowMapPass) {
		if (state.lastMat && state.lastMat->getCullType() == CT_TWO_SIDED) {
			outDesc.cullType = CT_TWO_SIDED;
		} else {
			outDesc.cullType = state.resolveCullType(CT_BACK_SIDED, false);
		}
	} else {
		cullType_e baseCull = state.lastMat ? state.lastMat->getCullType() : CT_FRONT_SIDED;
		outDesc.cullType = state.resolveCullType(baseCull, rb_forceTwoSided.getInt() != 0);
	}

	if (state.bClipPlaneEnabled) {
		outDesc.perm.flags |= RBPF_HAS_CLIP_PLANE;
	}
	RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
}

void RB_Evaluate3DStage(rbSharedState_c &state, rAPI_i *rfAPI, u32 stageIndex, bool gpuTexGenSupported, float activeShadowMapSize, const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, rVertexBuffer_c &scratchVerts, rbEvaluatedStage_s &outDesc) {
	outDesc.clear();
	outDesc.selectedVerts = &verts;
	RB_FillCommonUniforms(state, outDesc.uniforms);

	if (state.bDrawingSky) {
		outDesc.minDepth = 1.f;
		outDesc.maxDepth = 1.f;
	}
	if (state.curDrawCallSort == DCS_BLEND_AFTER_LIGHTING) {
		outDesc.disableStencilTest = true;
	}
	if (state.bClipPlaneEnabled) {
		outDesc.perm.flags |= RBPF_HAS_CLIP_PLANE;
	}

	mtrAPI_i *mat = state.lastMat;
	if (mat == 0) {
		outDesc.cullType = state.resolveCullType(CT_FRONT_SIDED, rb_forceTwoSided.getInt() != 0);
		if (state.curLight) {
			outDesc.blend.src = BM_ONE;
			outDesc.blend.dst = BM_ONE;
			outDesc.depthWrite = false;
		}
		outDesc.perm.shaderType = RB_SHADER_GENERIC;
		outDesc.perm.flags |= RBPF_HAS_MATERIAL_COLOR;
		RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
		return;
	}

	if (rb_skipMirrorMaterials.getInt() && mat->isMirrorMaterial()) {
		outDesc.skipStage = true;
		return;
	}
	if (rb_skipMaterialsWithCubeMaps.getInt() && mat->hasStageWithCubeMap()) {
		outDesc.skipStage = true;
		return;
	}

	outDesc.cullType = state.resolveCullType(mat->getCullType(), rb_forceTwoSided.getInt() != 0);
	if (mat->getPolygonOffset()) {
		outDesc.polygonOffsetFactor = -1.f;
		outDesc.polygonOffsetUnits = -2.f;
	} else if (state.portalDepth > 0) {
		outDesc.polygonOffsetFactor = -0.5f;
		outDesc.polygonOffsetUnits = -1.f;
	}

	const u32 numMatStages = mat->getNumStages();
	if (stageIndex >= numMatStages) {
		outDesc.skipStage = true;
		return;
	}
	const mtrStageAPI_i *s = mat->getStage(stageIndex);
	if (s == 0) {
		outDesc.skipStage = true;
		return;
	}

	stageType_e stageType = s->getStageType();
	if (rb_wireframeLightmapStages.getInt() && stageType == ST_LIGHTMAP) outDesc.forceWireframeOverlay = true;
	if (rb_wireframeColormapLightmappedStages.getInt() && stageType == ST_COLORMAP_LIGHTMAPPED) outDesc.forceWireframeOverlay = true;
	if (rb_wireframeSkyBoxCubeMapStages.getInt() && stageType == ST_CUBEMAP_SKYBOX) outDesc.forceWireframeOverlay = true;
	if (rb_wireframeEditorImageStages.getInt() && stageType == ST_EDITORIMAGE) outDesc.forceWireframeOverlay = true;

	if (stageType == ST_EDITORIMAGE && !state.bDrawEditorImageStages) {
		outDesc.skipStage = true;
		return;
	}
	if (s->hasIFCondition() && !s->conditionMet(&state.materialVarList)) {
		outDesc.skipStage = true;
		return;
	}
	if (rb_skipStagesWithoutBlendFunc.getInt() && !s->getBlendDef().isNonZero()) {
		outDesc.skipStage = true;
		return;
	}
	if (rb_skipStagesWithBlendFunc.getInt() && s->getBlendDef().isNonZero()) {
		outDesc.skipStage = true;
		return;
	}
	if (mat->hasBlendFunc() && mat->hasStageWithoutBlendFunc() && state.curLight) {
		if (numMatStages - 1 != stageIndex) {
			outDesc.skipStage = true;
			return;
		}
	}
	if (s->isUsingCustomProgram()) {
		outDesc.skipStage = true;
		return;
	}

	bool bHasBumpHeightMap = false;
	const mtrStageAPI_i *bumpMap = 0;
	if (!rb_ignoreBumpMaps.getInt()) {
		bumpMap = s->getBumpMap();
		if (bumpMap == 0) {
			bumpMap = s->getBumpHeightMap();
			if (bumpMap) {
				bHasBumpHeightMap = true;
			}
		}
	}
	const mtrStageAPI_i *blendChannelRed = s->getBlendChannelRed();
	const mtrStageAPI_i *blendChannelGreen = s->getBlendChannelGreen();
	const mtrStageAPI_i *blendChannelBlue = s->getBlendChannelBlue();

	const mtrStageAPI_i *specularMap = rb_ignoreSpecularMaps.getInt() ? 0 : s->getSpecularMap();
	if (specularMap) {
		state.lastStageShininess = specularMap->evaluateShininess(&state.materialVarList);
	}
	const mtrStageAPI_i *heightMap = rb_ignoreHeightMaps.getInt() ? 0 : s->getHeightMap();
	textureAPI_i *deluxeMap = rb_ignoreDeluxeMaps.getInt() ? 0 : state.lastDeluxemap;

	if (rb_showBumpMaps.getInt() && bumpMap) {
		s = bumpMap;
		bumpMap = 0;
		heightMap = 0;
	} else if (rb_showHeightMaps.getInt() && heightMap) {
		s = heightMap;
		heightMap = 0;
		bumpMap = 0;
	}
	if (rb_showSpecularMaps.getInt() && specularMap) {
		s = specularMap;
		specularMap = 0;
	}

	cubeMapAPI_i *cubeMap = 0;
	if (stageType == ST_ENV_CUBEMAP) {
		if (state.bSkipStaticEnvCubeMapStages) {
			outDesc.skipStage = true;
			return;
		}
		if (rfAPI) {
			vec3_c center;
			verts.getCenter(indices, center);
			cubeMap = rfAPI->getNearestEnvCubeMapImage(center);
		}
		stageType = ST_CUBEMAP_REFLECTION;
	} else {
		cubeMap = s->getCubeMap();
	}
	outDesc.cubeMap = cubeMap;

	RB_ResolveStageAlphaFunc(state, s, outDesc.alphaFunc, outDesc.alphaFuncValue);
	if (outDesc.alphaFunc != AF_NONE) {
		outDesc.perm.flags |= RBPF_HAS_ALPHAFUNC;
		outDesc.uniforms.alphaClipParams[0] = (float)outDesc.alphaFunc;
		outDesc.uniforms.alphaClipParams[1] = outDesc.alphaFuncValue;
	}

	if (state.curLight == 0) {
		outDesc.blend = s->getBlendDef();
		outDesc.depthWrite = s->getDepthWrite();
	} else {
		outDesc.blend.src = BM_ONE;
		outDesc.blend.dst = BM_ONE;
		outDesc.depthWrite = false;
	}

	outDesc.colorMask[0] = !s->getColorMaskRed();
	outDesc.colorMask[1] = !s->getColorMaskGreen();
	outDesc.colorMask[2] = !s->getColorMaskBlue();
	outDesc.colorMask[3] = !s->getColorMaskAlpha();

	if (s->hasTexMods()) {
		matrix_c texMat;
		s->applyTexMods(texMat, state.timeNowSeconds, &state.materialVarList);
		memcpy(outDesc.uniforms.texMatrix0, (const float *)texMat, sizeof(float) * 16);
	}

	// Resolve texture slots matching gl_main.cpp
	bool soloLightmapCoords = false;
	if (rb_showLightMaps.getInt() && state.lastLightmap) {
		bumpMap = 0;
		heightMap = 0;
		deluxeMap = 0;
		outDesc.textures[RB_TEXSLOT_COLORMAP] = state.lastLightmap;
		soloLightmapCoords = true;
	} else if (rb_showDeluxeMaps.getInt() && state.lastDeluxemap) {
		bumpMap = 0;
		heightMap = 0;
		outDesc.textures[RB_TEXSLOT_COLORMAP] = state.lastDeluxemap;
		soloLightmapCoords = true;
	} else if (stageType == ST_BLENDMAP) {
		outDesc.textures[RB_TEXSLOT_COLORMAP] = state.lastBlendMap ? state.lastBlendMap : RB_GetStageTexture(state, s);
		outDesc.textures[RB_TEXSLOT_LIGHTMAP] = RB_GetStageTexture(state, blendChannelRed);
		outDesc.textures[RB_TEXSLOT_BUMPMAP] = RB_GetStageTexture(state, blendChannelGreen);
		outDesc.textures[RB_TEXSLOT_HEIGHTMAP] = RB_GetStageTexture(state, blendChannelBlue);
	} else if (stageType == ST_COLORMAP_LIGHTMAPPED) {
		outDesc.textures[RB_TEXSLOT_COLORMAP] = RB_GetStageTexture(state, s);
		outDesc.textures[RB_TEXSLOT_LIGHTMAP] = state.lastLightmap;
	} else if (stageType == ST_LIGHTMAP) {
		outDesc.textures[RB_TEXSLOT_COLORMAP] = state.lastLightmap;
		soloLightmapCoords = true;
	} else {
		outDesc.textures[RB_TEXSLOT_COLORMAP] = RB_GetStageTexture(state, s);
	}

	if (stageType != ST_BLENDMAP) {
		if (bumpMap && (state.curLight || deluxeMap)) {
			outDesc.textures[RB_TEXSLOT_BUMPMAP] = bumpMap->getTexture(state.timeNowSeconds);
		}
		if (heightMap) {
			outDesc.textures[RB_TEXSLOT_HEIGHTMAP] = heightMap->getTexture(state.timeNowSeconds);
		}
		if (deluxeMap) {
			outDesc.textures[RB_TEXSLOT_DELUXEMAP] = deluxeMap;
		}
		if (state.curLight && specularMap) {
			outDesc.textures[RB_TEXSLOT_SPECULARMAP] = specularMap->getTexture(state.timeNowSeconds);
		}
	}

	// TexGen environment (GPU when supported, CPU fallback otherwise)
	bool canUseGpuTexGen = gpuTexGenSupported && (rb_gpuTexGens.getInt() != 0);
	if (s->hasTexGen() && s->getTexGen() == TCG_ENVIRONMENT) {
		if (canUseGpuTexGen) {
			outDesc.perm.flags |= RBPF_HAS_TEXGEN_ENV;
		} else {
			scratchVerts = verts;
			if (indices.getNumIndices() < verts.size()) {
				scratchVerts.calcEnvironmentTexCoordsForReferencedVertices(indices, state.camOriginEntitySpace);
			} else {
				scratchVerts.calcEnvironmentTexCoords(state.camOriginEntitySpace);
			}
			outDesc.selectedVerts = &scratchVerts;
		}
	}

	// Evaluate rgbGen & alphaGen directly into uniform materialColor + vertex color flag (zero CPU VBO copy!)
	bool useVertexColors = false;
	if (!state.bDrawEditorImageStages && !state.bDrawingSky && state.lastSurfaceColor.isFullBright() && state.curLight == 0) {
		useVertexColors = (state.lastLightmap == 0);
	}
	fcolor4_c stageColor = state.lastSurfaceColor;
	const rgbGen_e rgbGen = s->getRGBGenType();
	const alphaGen_e alphaGen = s->getAlphaGenType();

	if (rgbGen == RGBGEN_IDENTITY || rgbGen == RGBGEN_IDENTITYLIGHTING) {
		useVertexColors = (alphaGen == ALPHAGEN_VERTEX);
	} else if (rgbGen == RGBGEN_VERTEX || rgbGen == RGBGEN_EXACTVERTEX) {
		useVertexColors = true;
	} else if (rgbGen == RGBGEN_WAVE) {
		float val = s->getRGBGenWaveValue(state.timeNowSeconds * 0.001f);
		stageColor.set(stageColor[0] * val, stageColor[1] * val, stageColor[2] * val, stageColor[3]);
		useVertexColors = false;
	} else if (rgbGen == RGBGEN_CONST) {
		vec3_c col;
		s->getRGBGenConstantColor3f(col);
		stageColor.set(stageColor[0] * col.x, stageColor[1] * col.y, stageColor[2] * col.z, stageColor[3]);
		useVertexColors = false;
	} else if (rgbGen == RGBGEN_AST) {
		vec3_c col;
		s->evaluateRGBGen(&state.materialVarList, col);
		stageColor.set(stageColor[0] * col.x, stageColor[1] * col.y, stageColor[2] * col.z, stageColor[3]);
		useVertexColors = false;
	} else if (state.bHasVertexColors && state.lastLightmap == 0 && state.curLight == 0) {
		useVertexColors = true;
	}

	if (alphaGen == ALPHAGEN_AST) {
		float a = s->evaluateAlphaGen(&state.materialVarList);
		stageColor.setA(a);
	} else if (alphaGen == ALPHAGEN_VERTEX) {
		useVertexColors = true;
	}

	memcpy(outDesc.uniforms.materialColor, stageColor.toPointer(), sizeof(float) * 4);
	if (!stageColor.isFullBright()) {
		outDesc.perm.flags |= RBPF_HAS_MATERIAL_COLOR;
	}
	if (useVertexColors) {
		outDesc.perm.flags |= RBPF_HAS_VERTEX_COLORS;
	}

	// Populate light / sunlight / shadow uniforms
	if (state.bHasSunLight) {
		vec3_c dirLocal = state.sunDirection;
		if (!state.usingWorldSpace) {
			state.entityMatrixInverse.transformNormal(state.sunDirection, dirLocal);
		}
		outDesc.uniforms.sunDirection[0] = dirLocal.x;
		outDesc.uniforms.sunDirection[1] = dirLocal.y;
		outDesc.uniforms.sunDirection[2] = dirLocal.z;
		outDesc.uniforms.sunDirection[3] = state.sunMinShadow;

		outDesc.uniforms.sunColor[0] = state.sunColor.x;
		outDesc.uniforms.sunColor[1] = state.sunColor.y;
		outDesc.uniforms.sunColor[2] = state.sunColor.z;
		outDesc.uniforms.sunColor[3] = activeShadowMapSize > 0.f ? activeShadowMapSize : 1024.f;
	}

	if (state.curLight) {
		const rLightAPI_i *L = state.curLight;
		vec3_c lightLocal = L->getOrigin();
		if (!state.usingWorldSpace) {
			state.entityMatrixInverse.transformPoint(L->getOrigin(), lightLocal);
		}
		outDesc.uniforms.lightOriginRadius[0] = lightLocal.x;
		outDesc.uniforms.lightOriginRadius[1] = lightLocal.y;
		outDesc.uniforms.lightOriginRadius[2] = lightLocal.z;
		outDesc.uniforms.lightOriginRadius[3] = L->getRadius();

		vec3_c spotDirLocal = L->getSpotLightDir();
		if (!state.usingWorldSpace) {
			state.entityMatrixInverse.transformNormal(L->getSpotLightDir(), spotDirLocal);
		}
		outDesc.uniforms.lightDirSpotCos[0] = spotDirLocal.x;
		outDesc.uniforms.lightDirSpotCos[1] = spotDirLocal.y;
		outDesc.uniforms.lightDirSpotCos[2] = spotDirLocal.z;
		outDesc.uniforms.lightDirSpotCos[3] = L->getSpotLightMaxCos();

		vec3_c lCol = L->isColoured() ? L->getColor() : vec3_c(1.f, 1.f, 1.f);
		outDesc.uniforms.lightColorShininess[0] = lCol.x;
		outDesc.uniforms.lightColorShininess[1] = lCol.y;
		outDesc.uniforms.lightColorShininess[2] = lCol.z;
		outDesc.uniforms.lightColorShininess[3] = state.lastStageShininess;
		outDesc.uniforms.sunColor[3] = activeShadowMapSize > 0.f ? activeShadowMapSize : 512.f;

		if (state.r_shadows == 2) {
			if (L->isSpotLight()) {
				matrix_c sm;
				RB_BuildShadowLookupMatrix(L->getSMLightProj(), L->getSpotLightView(), state.entityMatrix, false, sm);
				memcpy(outDesc.uniforms.shadowMatrix0, (const float *)sm, sizeof(float) * 16);
			} else {
				float *smDst[6] = {
					outDesc.uniforms.shadowMatrix0, outDesc.uniforms.shadowMatrix1,
					outDesc.uniforms.shadowMatrix2, outDesc.uniforms.shadowMatrix3,
					outDesc.uniforms.shadowMatrix4, outDesc.uniforms.shadowMatrix5
				};
				for (u32 side = 0; side < 6; side++) {
					matrix_c sm;
					RB_BuildShadowLookupMatrix(L->getSMLightProj(), L->getSMSideView(side), state.entityMatrix, false, sm);
					memcpy(smDst[side], (const float *)sm, sizeof(float) * 16);
				}
			}
		}
	} else if (state.bHasSunLight && state.r_shadows == 2) {
		float *smDst[3] = {
			outDesc.uniforms.shadowMatrix0,
			outDesc.uniforms.shadowMatrix1,
			outDesc.uniforms.shadowMatrix2
		};
		for (u32 lod = 0; lod < 3; lod++) {
			if (lod == 0 || state.bSunLodDrawnThisFrame[lod]) {
				matrix_c sm;
				RB_BuildShadowLookupMatrix(state.sunLightProjection[lod], state.sunLightView[lod], state.entityMatrix, true, sm);
				memcpy(smDst[lod], (const float *)sm, sizeof(float) * 16);
			}
		}
	}

	// Select shader type and permutation flags
	if (rb_showNormalColors.getInt()) {
		outDesc.perm.shaderType = RB_SHADER_SHOW_NORMALS;
		outDesc.alphaFunc = AF_NONE;
		RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
		return;
	}

	if (stageType == ST_CUBEMAP_SKYBOX) {
		outDesc.perm.shaderType = RB_SHADER_CUBEMAP;
		outDesc.perm.cubeMapMode = RBCUBE_SKYBOX;
	} else if (stageType == ST_CUBEMAP_REFLECTION) {
		outDesc.perm.shaderType = RB_SHADER_CUBEMAP;
		outDesc.perm.cubeMapMode = RBCUBE_REFLECTION;
	} else if (stageType == ST_BLENDMAP) {
		outDesc.perm.shaderType = RB_SHADER_BLENDMAP;
		if (state.lastBlendMap) {
			outDesc.perm.flags |= RBPF_HAS_BLEND_BOX;
		}
	} else if (state.curLight) {
		outDesc.perm.shaderType = RB_SHADER_PER_PIXEL_LIGHTING;
		const rLightAPI_i *L = state.curLight;
		if (state.r_shadows == 2) {
			if (L->isSpotLight()) {
				outDesc.perm.flags |= RBPF_SPOT_SHADOW_MAP;
				if (rb_showSpotLightShadows.getInt()) outDesc.perm.flags |= RBPF_SHOW_SPOT_SHADOWS;
			} else {
				outDesc.perm.flags |= RBPF_POINT_SHADOW_MAP;
				if (rb_showPointLightShadows.getInt()) outDesc.perm.flags |= RBPF_SHOW_POINT_SHADOWS;
			}
		}
		if (outDesc.textures[RB_TEXSLOT_BUMPMAP]) outDesc.perm.flags |= RBPF_HAS_BUMP_MAP;
		if (bHasBumpHeightMap) outDesc.perm.flags |= RBPF_HAS_BUMP_HEIGHT_MAP;
		if (outDesc.textures[RB_TEXSLOT_HEIGHTMAP]) outDesc.perm.flags |= RBPF_HAS_HEIGHT_MAP;
		if (outDesc.textures[RB_TEXSLOT_SPECULARMAP] && !rb_skipSpecular.getInt()) outDesc.perm.flags |= RBPF_HAS_SPECULAR_MAP;
		outDesc.perm.reliefMappingMode = rb_useReliefMapping.getInt();
		if (rb_dynamicLighting_ignoreAngleFactor.getInt()) outDesc.perm.flags |= RBPF_IGNORE_ANGLE_FACTOR;
		if (rb_dynamicLighting_ignoreDistanceFactor.getInt()) outDesc.perm.flags |= RBPF_IGNORE_DIST_FACTOR;
		if (L->getLightType() == LT_SPOTLIGHT) outDesc.perm.flags |= RBPF_IS_SPOTLIGHT;
		if (rb_shadowMapBlur.getInt()) outDesc.perm.flags |= RBPF_ENABLE_SHADOW_BLUR;
		if (outDesc.cullType == CT_TWO_SIDED) outDesc.perm.flags |= RBPF_IS_TWO_SIDED;
		if (L->isColoured()) outDesc.perm.flags |= RBPF_HAS_LIGHT_COLOR;
	} else if (cubeMap) {
		outDesc.perm.shaderType = RB_SHADER_CUBEMAP;
		outDesc.perm.cubeMapMode = RBCUBE_STATIC_STAGE;
	} else {
		outDesc.perm.shaderType = RB_SHADER_GENERIC;
		if (soloLightmapCoords) {
			outDesc.perm.flags |= RBPF_ONLY_LIGHTMAP;
		} else if (stageType == ST_COLORMAP_LIGHTMAPPED && outDesc.textures[RB_TEXSLOT_LIGHTMAP]) {
			outDesc.perm.flags |= RBPF_HAS_LIGHTMAP;
		}
		if (outDesc.textures[RB_TEXSLOT_HEIGHTMAP]) outDesc.perm.flags |= RBPF_HAS_HEIGHT_MAP;
		if (outDesc.textures[RB_TEXSLOT_BUMPMAP]) outDesc.perm.flags |= RBPF_HAS_BUMP_MAP;
		if (outDesc.textures[RB_TEXSLOT_DELUXEMAP]) outDesc.perm.flags |= RBPF_HAS_DELUXEMAP;
		outDesc.perm.reliefMappingMode = rb_useReliefMapping.getInt();

		if (state.bHasSunLight && !mat->isPortalMaterial()) {
			outDesc.perm.flags |= RBPF_HAS_SUNLIGHT;
			if (state.r_shadows == 2 && state.bSunLodDrawnThisFrame[0]) {
				outDesc.perm.flags |= RBPF_HAS_DIR_SHADOW_MAP;
				if (state.bSunLodDrawnThisFrame[1]) outDesc.perm.flags |= RBPF_HAS_SHADOW_LOD1;
				if (state.bSunLodDrawnThisFrame[2]) outDesc.perm.flags |= RBPF_HAS_SHADOW_LOD2;
			}
			if (state.sunMinShadow > 0.f) {
				outDesc.perm.flags |= RBPF_HAS_MIN_SHADOW;
			}
		}
		if (rb_shadowMapBlur.getInt()) outDesc.perm.flags |= RBPF_ENABLE_SHADOW_BLUR;
		if (rb_showSplits.getInt()) outDesc.perm.flags |= RBPF_SHOW_SPLITS;
	}

	RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
}

void RB_Evaluate2DStage(const rbSharedState_c &state, u32 stageIndex, rbEvaluatedStage_s &outDesc) {
	outDesc.clear();
	outDesc.perm.shaderType = RB_SHADER_2D;
	outDesc.cullType = CT_TWO_SIDED;
	outDesc.depthWrite = false;
	RB_FillCommonUniforms(state, outDesc.uniforms);

	if (state.lastMat == 0) {
		outDesc.perm.flags |= RBPF_HAS_MATERIAL_COLOR;
		RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
		return;
	}
	if (stageIndex >= state.lastMat->getNumStages()) {
		outDesc.skipStage = true;
		return;
	}
	const mtrStageAPI_i *s = state.lastMat->getStage(stageIndex);
	if (s == 0) {
		outDesc.skipStage = true;
		return;
	}

	outDesc.blend.src = BM_SRC_ALPHA;
	outDesc.blend.dst = BM_ONE_MINUS_SRC_ALPHA;

	RB_ResolveStageAlphaFunc(state, s, outDesc.alphaFunc, outDesc.alphaFuncValue);
	if (outDesc.alphaFunc != AF_NONE) {
		outDesc.perm.flags |= RBPF_HAS_ALPHAFUNC;
		outDesc.uniforms.alphaClipParams[0] = (float)outDesc.alphaFunc;
		outDesc.uniforms.alphaClipParams[1] = outDesc.alphaFuncValue;
	}

	fcolor4_c col = state.lastSurfaceColor;
	if (s->getAlphaGenType() == ALPHAGEN_AST) {
		col.setA(s->evaluateAlphaGen(&state.materialVarList));
	}
	memcpy(outDesc.uniforms.materialColor, col.toPointer(), sizeof(float) * 4);
	outDesc.perm.flags |= RBPF_HAS_MATERIAL_COLOR;

	if (s->hasTexMods()) {
		matrix_c texMat;
		s->applyTexMods(texMat, state.timeNowSeconds, &state.materialVarList);
		memcpy(outDesc.uniforms.texMatrix0, (const float *)texMat, sizeof(float) * 16);
	}

	outDesc.textures[RB_TEXSLOT_COLORMAP] = s->getTexture(state.timeNowSeconds);
	RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
}

void RB_EvaluateSimple3DDraw(const rbSharedState_c &state, textureAPI_i *singleTex, rbShaderType_e shaderType, rbEvaluatedStage_s &outDesc) {
	outDesc.clear();
	outDesc.perm.shaderType = shaderType;
	outDesc.cullType = CT_TWO_SIDED;
	outDesc.depthWrite = true;
	if (state.bDrawingSky) {
		outDesc.minDepth = 1.f;
		outDesc.maxDepth = 1.f;
	}
	RB_FillCommonUniforms(state, outDesc.uniforms);
	outDesc.textures[RB_TEXSLOT_COLORMAP] = singleTex;
	outDesc.perm.flags |= RBPF_HAS_MATERIAL_COLOR;
	if (state.bClipPlaneEnabled) {
		outDesc.perm.flags |= RBPF_HAS_CLIP_PLANE;
	}
	RB_SyncPermToUniforms(outDesc.perm, outDesc.uniforms);
}

bool RB_AreTangentsNeededForMaterial(const mtrAPI_i *mat) {
	if (mat == 0) {
		return false;
	}
	if (mat->hasStageOfType(ST_SPECULARMAP)) return true;
	if (mat->hasStageOfType(ST_BUMPMAP)) return true;
	if (mat->hasStageOfType(ST_BUMPHEIGHTMAP)) return true;
	if (mat->hasStageOfType(ST_HEIGHTMAP)) return true;
	return false;
}
